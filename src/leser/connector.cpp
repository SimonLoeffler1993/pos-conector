#include "connector.h"
#include <WiFi.h>
#include <vector>
#include <ArduinoJson.h>
#include "api_client.h"
#include "einstellungen.h"
#include "verbindung.h"

static const uint16_t TIMEOUT_MS = 5000;

// Zuletzt übergebene Vorgänge für die Doppelscan-Sperre
struct Uebergeben {
    char     art = 0;  // 's' = service, 'v' = verleih
    int      id = 0;
    uint32_t zeit_ms = 0;
};
static Uebergeben zuletzt[8];
static uint8_t zuletzt_pos = 0;

// Letzter Vorgang für die Web-Oberfläche, geschützt: die Oberfläche liest aus einem anderen Task
static String letzter = "{}";
static SemaphoreHandle_t sperre = nullptr;

static void letzter_setzen(JsonDocument &doc) {
    doc["vor_ms"] = millis();
    String json;
    serializeJson(doc, json);
    if (!sperre) sperre = xSemaphoreCreateMutex();
    xSemaphoreTake(sperre, portMAX_DELAY);
    letzter = json;
    xSemaphoreGive(sperre);
}

String connector_letzter_vorgang() {
    if (!sperre) return "{}";
    xSemaphoreTake(sperre, portMAX_DELAY);
    String kopie = letzter;
    xSemaphoreGive(sperre);
    return kopie;
}

// Kurzcode vom Barcode-Etikett: SKS-<auftrag>[-<ski>] bzw. SKV-<verleih>[-<material>]
// (wie skiserviceapi/app/services/etikettcode.py), Groß-/Kleinschreibung egal
static bool ist_kurzcode(const String &code) {
    String gross = code;
    gross.toUpperCase();
    if (!gross.startsWith("SKS-") && !gross.startsWith("SKV-")) return false;
    bool ziffer = false;
    int trenner = 0;
    for (unsigned int i = 4; i < gross.length(); i++) {
        char c = gross[i];
        if (c >= '0' && c <= '9') {
            ziffer = true;
        } else if (c == '-' && ziffer && ++trenner <= 1) {
            ziffer = false;
        } else {
            return false;
        }
    }
    return ziffer;
}

static bool ist_etikett(const String &code) {
    return code.indexOf("/skiservice/anzeigen/") >= 0 || code.indexOf("/saisonverleih/anzeigen/") >= 0 ||
           ist_kurzcode(code);
}

static bool gesperrt(char art, int id, uint32_t sperre_ms) {
    for (const Uebergeben &u : zuletzt) {
        if (u.art == art && u.id == id && millis() - u.zeit_ms < sperre_ms) return true;
    }
    return false;
}

static void merken(char art, int id) {
    zuletzt[zuletzt_pos].art = art;
    zuletzt[zuletzt_pos].id = id;
    zuletzt[zuletzt_pos].zeit_ms = millis();
    zuletzt_pos = (zuletzt_pos + 1) % (sizeof(zuletzt) / sizeof(zuletzt[0]));
}

static bool durchreichen(const String &code, String &meldung) {
    JsonDocument doc;
    doc["art"]  = "fremd";
    doc["code"] = code;
    String fehler;
    bool ok = tipper_bereit() && tipper_tippen(code, fehler);
    if (!tipper_bereit() && fehler.isEmpty()) fehler = tipper_antwortet() ? "Fremdkasse nicht verbunden" : "Tipper antwortet nicht";
    doc["ok"] = ok;
    if (!ok) doc["fehler"] = fehler;
    letzter_setzen(doc);
    meldung = ok ? "Durchgereicht" : fehler;
    Serial.printf("[CONNECTOR] Fremdcode %s: %s\n", ok ? "durchgereicht" : "NICHT durchgereicht", ok ? code.c_str() : fehler.c_str());
    return ok;
}

// POST /api/v1/posconnector/aufloesen, false bei Verbindungs- oder HTTP-Fehler
static bool aufloesen(const String &code, JsonDocument &antwort, String &fehler) {
    JsonDocument anfrage;
    anfrage["code"] = code;
    String body;
    serializeJson(anfrage, body);

    ApiAnfrage api;
    api.begin("/api/v1/posconnector/aufloesen", TIMEOUT_MS);
    api.http.addHeader("Content-Type", "application/json");
    int status = api.http.POST(body);
    String text = status > 0 ? api.http.getString() : api.fehler(status);
    api.http.end();

    if (status == 403 && text.indexOf("posconnector_nicht_registriert") >= 0) {
        fehler = "Nicht im Center registriert (Verwalten → Hardware-Geräte)";
        return false;
    }
    if (status == 401 || status == 403) {
        fehler = "Geräteschlüssel fehlt oder ist ungültig (HTTP " + String(status) + ")";
        return false;
    }
    if (status != 200) {
        fehler = "API: HTTP " + String(status) + " " + text.substring(0, 120);
        return false;
    }
    if (deserializeJson(antwort, text)) {
        fehler = "Unerwartete Antwort der API";
        return false;
    }
    return true;
}

static void uebergeben(const String &art, int id, const String &rueckmeldung, const char *auftrag_id, JsonArrayConst uebersprungen, JsonDocument &doc) {
    JsonDocument anfrage;
    anfrage["art"]           = art;
    anfrage["vorgang_id"]    = id;
    anfrage["rueckmeldung"]  = rueckmeldung;
    anfrage["uebersprungen"] = uebersprungen;
    if (auftrag_id[0]) anfrage["auftrag_id"] = auftrag_id;
    String body;
    serializeJson(anfrage, body);

    ApiAnfrage api;
    api.begin("/api/v1/posconnector/uebergeben", TIMEOUT_MS);
    api.http.addHeader("Content-Type", "application/json");
    int status = api.http.POST(body);
    String text = status > 0 ? api.http.getString() : api.fehler(status);
    api.http.end();

    if (status == 200) {
        JsonDocument antwort;
        if (!deserializeJson(antwort, text)) doc["rueckmeldung"] = antwort["message"] | "gemeldet";
    } else {
        // Eingegeben ist eingegeben: nur vermerken, in der App muss es dann von Hand nachgetragen werden
        doc["rueckmeldung_fehler"] = "HTTP " + String(status) + " " + text.substring(0, 120);
        Serial.printf("[CONNECTOR] Rückmeldung fehlgeschlagen: HTTP %d %s\n", status, text.c_str());
    }
}

static bool etikett(const String &code, const char *auftrag_id, String &meldung) {
    AppConfig cfg = einstellungen_laden();
    JsonDocument doc;
    doc["code"] = code;
    if (auftrag_id[0]) doc["vom_center"] = true;
    auto fehlschlag = [&](const String &grund) {
        doc["ok"] = false;
        doc["fehler"] = grund;
        meldung = grund;
        letzter_setzen(doc);
        Serial.printf("[CONNECTOR] Nicht eingegeben: %s\n", grund.c_str());
        return false;
    };

    if (WiFi.status() != WL_CONNECTED) return fehlschlag("Kein WLAN");
    if (!server_konfiguriert()) return fehlschlag("Keine Server-Adresse eingetragen");
    if (!tipper_bereit()) return fehlschlag(tipper_antwortet() ? "Fremdkasse nicht verbunden" : "Tipper antwortet nicht");

    JsonDocument antwort;
    String fehler;
    if (!aufloesen(code, antwort, fehler)) return fehlschlag(fehler);

    String art = antwort["art"] | "fremd";
    // Sieht aus wie ein Etikett, ist aber keins (z.B. fremde URL): wie jeden anderen Code behandeln
    if (art == "fremd") {
        if (auftrag_id[0]) return fehlschlag("Vorgang nicht erkannt");
        return durchreichen(code, meldung);
    }

    int id = antwort["vorgang_id"] | 0;
    doc["art"]   = art;
    doc["id"]    = id;
    doc["name"]  = antwort["name"] | "";
    doc["kunde"] = antwort["kunde"] | "";
    doc["positionen"] = antwort["positionen"];
    doc["fehlend"]    = antwort["fehlend"];

    if (antwort["fehler"].is<const char *>()) return fehlschlag(antwort["fehler"].as<String>());
    if (antwort["bezahlt"] | false) return fehlschlag("Schon bezahlt");
    // Positionen ohne Artikelnummer werden übersprungen; ganz ohne Artikelnummer gibt es nichts einzugeben
    size_t uebersprungen = antwort["fehlend"].size();
    if (antwort["positionen"].size() == 0 && uebersprungen > 0)
        return fehlschlag("Keine Position mit Artikelnummer: " + antwort["fehlend"][0].as<String>() +
                          (uebersprungen > 1 ? " und weitere" : ""));
    char kennung = art == "service" ? 's' : 'v';
    uint32_t sperre_ms = (uint32_t)(antwort["sperre_sekunden"] | 30) * 1000;
    if (gesperrt(kennung, id, sperre_ms)) return fehlschlag("Gerade schon eingegeben (Sperre " + String(sperre_ms / 1000) + " s)");

    // Alle Codes in der Reihenfolge der Positionen
    std::vector<String> codes;
    if (cfg.startCode.length()) codes.push_back(cfg.startCode);
    for (JsonObject position : antwort["positionen"].as<JsonArray>()) {
        String nummer = position["artikelnummer"] | "";
        int menge = max(1, (int)(position["menge"] | 1));
        if (!nummer.length()) continue;
        if (cfg.mengePraefix && menge > 1) {
            codes.push_back(String(menge) + cfg.mengeTrenner + nummer);
        } else {
            for (int i = 0; i < menge; i++) codes.push_back(nummer);
        }
    }
    if (cfg.endCode.length()) codes.push_back(cfg.endCode);

    size_t getippt = 0;
    for (const String &c : codes) {
        String tippfehler;
        if (!tipper_tippen(c, tippfehler)) {
            doc["getippt"] = getippt;
            doc["codes"] = codes.size();
            // Teilweise eingegeben: trotzdem sperren, sonst kommt beim nächsten Scan alles doppelt
            if (getippt > 0) merken(kennung, id);
            return fehlschlag("Abgebrochen nach " + String(getippt) + " von " + String(codes.size()) + " Codes: " + tippfehler);
        }
        getippt++;
    }
    merken(kennung, id);
    doc["getippt"] = getippt;
    doc["codes"]   = codes.size();
    doc["ok"]      = true;
    Serial.printf("[CONNECTOR] %s %d: %u Codes eingegeben, %u Positionen ohne Artikelnummer übersprungen\n",
                  art.c_str(), id, (unsigned)getippt, (unsigned)uebersprungen);

    // Immer melden, auch bei "keine": maßgeblich ist der Wert im Center, er kann gerade geändert worden sein
    uebergeben(art, id, cfg.rueckmeldung, auftrag_id, antwort["fehlend"].as<JsonArrayConst>(), doc);
    letzter_setzen(doc);
    meldung = String(getippt) + (getippt == 1 ? " Code eingegeben" : " Codes eingegeben");
    if (doc["rueckmeldung_fehler"].is<const char *>())
        meldung += ", aber in der Skiservice-App nicht vermerkt: " + doc["rueckmeldung_fehler"].as<String>();
    return true;
}

bool connector_verarbeiten(const char *roh, const char *auftrag_id, String &meldung) {
    String code(roh);
    code.trim();
    if (!code.length()) return false;
    return ist_etikett(code) || auftrag_id[0] ? etikett(code, auftrag_id, meldung) : durchreichen(code, meldung);
}
