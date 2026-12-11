#include "update.h"
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <MD5Builder.h>
#include <Update.h>
#include "api_client.h"
#include "health.h"
#include "tipperupdate.h"
#include "verbindung.h"
#include "zertifikate.h"

// Ordner mit manifest.json, leser_firmware.bin, leser_littlefs.bin und tipper_firmware.bin
// (GitHub Pages, siehe tools/release.py pages). Fest eingebaut: die API stößt das Update nur an
// und kann keine andere Quelle vorgeben
#ifndef FIRMWARE_BASIS_URL
#define FIRMWARE_BASIS_URL "https://simonloeffler1993.github.io/pos-conector/firmware"
#endif

static const uint16_t TIMEOUT_MS = 15000;
// Übertragung an den Tipper (ca. eine Minute) plus Neustart und Bestätigung
static const uint32_t TIPPER_FRIST_MS = 5 * 60000;

enum Zustand { NICHTS, PRUEFE, LAEDT, AKTUELL, FEHLGESCHLAGEN };

static volatile Zustand zustand = NICHTS;
static char             fehler_text[160] = "";
static SemaphoreHandle_t fehler_sperre = xSemaphoreCreateMutex();

static void setze(Zustand neu, const String &fehler = "") {
    xSemaphoreTake(fehler_sperre, portMAX_DELAY);
    strlcpy(fehler_text, fehler.c_str(), sizeof(fehler_text));
    xSemaphoreGive(fehler_sperre);
    zustand = neu;
    Serial.printf("[UPDATE] %s %s\n", update_status(), fehler.c_str());
    // Gleich melden, damit das Center den Stand sofort zeigt
    health_jetzt_pruefen();
}

// GET auf eine Datei im Firmware-Ordner. Leerer Text = HTTP 200, sonst der Fehler
static String oeffnen(ApiAnfrage &anfrage, const char *datei) {
    String url = String(FIRMWARE_BASIS_URL) + "/" + datei;
    if (!anfrage.begin_url(url, TIMEOUT_MS, GITHUB_WURZELN)) return String(datei) + ": ungültige Adresse";
    int code = anfrage.http.GET();
    if (code == 200) return "";
    return String(datei) + ": " + (code < 0 ? anfrage.fehler(code) : "HTTP " + String(code));
}

// Liest genau groesse Bytes aus der Verbindung und gibt sie an schreiben weiter. Bricht ab, wenn
// TIMEOUT_MS lang nichts kommt (sonst würde eine hängende Verbindung sehr lange warten)
template <typename F>
static bool uebertragen(WiFiClient &strom, size_t groesse, F schreiben) {
    static uint8_t puffer[4096];
    size_t   offen   = groesse;
    uint32_t zuletzt = millis();
    while (offen > 0) {
        size_t da = strom.available();
        if (da > 0) {
            int gelesen = strom.read(puffer, min(min(da, sizeof(puffer)), offen));
            if (gelesen <= 0) return false;
            if (!schreiben(puffer, (size_t)gelesen)) return false;
            offen  -= gelesen;
            zuletzt = millis();
        } else if (!strom.connected() || millis() - zuletzt > TIMEOUT_MS) {
            return false;
        } else {
            delay(10);
        }
    }
    return true;
}

struct Teil {
    const char *datei;
    size_t      groesse;
    const char *md5;
};

static bool teil_lesen(JsonVariantConst angaben, Teil &teil) {
    teil.datei   = angaben["datei"] | "";
    teil.groesse = angaben["groesse"] | 0;
    teil.md5     = angaben["md5"] | "";
    return *teil.datei && teil.groesse > 0 && strlen(teil.md5) == 32;
}

static String groesse_pruefen(ApiAnfrage &anfrage, const Teil &teil) {
    // Passiert kurz nach einem Release, solange GitHub Pages Manifest und Datei noch unterschiedlich ausliefert
    if (anfrage.http.getSize() != (int)teil.groesse) return String(teil.datei) + ": Größe passt nicht zum Manifest";
    return "";
}

// Lädt eine Datei in den anderen App-Slot (U_FLASH) oder das Dateisystem (U_SPIFFS). Leerer Text = Erfolg
static String installieren(JsonVariantConst angaben, int ziel) {
    Teil teil;
    if (!teil_lesen(angaben, teil)) return "Manifest ohne Angaben für das Selbst-Update";

    ApiAnfrage anfrage;
    String fehler = oeffnen(anfrage, teil.datei);
    if (fehler.isEmpty()) fehler = groesse_pruefen(anfrage, teil);
    if (fehler.isEmpty()) {
        if (!Update.begin(teil.groesse, ziel)) {
            fehler = String(teil.datei) + ": " + Update.errorString();
        } else {
            Update.setMD5(teil.md5);
            bool ok = uebertragen(*anfrage.http.getStreamPtr(), teil.groesse,
                                  [](uint8_t *daten, size_t n) { return Update.write(daten, n) == n; });
            if (!ok) {
                fehler = String(teil.datei) + ": " + (Update.hasError() ? Update.errorString() : "Verbindung abgebrochen");
                Update.abort();
            } else if (!Update.end()) {
                // Prüft Länge und MD5, bei U_FLASH wird erst hier auf den neuen Slot umgeschaltet
                fehler = String(teil.datei) + ": " + Update.errorString();
            }
        }
    }
    anfrage.http.end();
    return fehler;
}

// Lädt die Tipper-Firmware nach LittleFS, prüft MD5 und lässt sie von loop() per UART übertragen.
// Wartet, bis der Tipper mit der neuen Version antwortet. Leerer Text = Erfolg
static String tipper_aktualisieren(JsonVariantConst angaben, const char *version) {
    Teil teil;
    if (!teil_lesen(angaben, teil)) return "Manifest ohne Angaben für den Tipper";
    if (!tipperupdate_reservieren()) return "Es läuft schon ein Tipper-Update";

    String fehler;
    {
        ApiAnfrage anfrage;
        fehler = oeffnen(anfrage, teil.datei);
        if (fehler.isEmpty()) fehler = groesse_pruefen(anfrage, teil);
        if (fehler.isEmpty()) {
            File datei = LittleFS.open(tipperupdate_datei(), "w");
            MD5Builder md5;
            md5.begin();
            if (!datei) {
                fehler = String(teil.datei) + ": nicht speicherbar";
            } else {
                bool ok = uebertragen(*anfrage.http.getStreamPtr(), teil.groesse, [&](uint8_t *daten, size_t n) {
                    md5.add(daten, n);
                    return datei.write(daten, n) == n;
                });
                datei.close();
                md5.calculate();
                if (!ok)                                       fehler = String(teil.datei) + ": Download abgebrochen oder Speicher voll";
                else if (!md5.toString().equalsIgnoreCase(teil.md5)) fehler = String(teil.datei) + ": MD5 passt nicht";
            }
        }
        anfrage.http.end();
    }
    if (!fehler.isEmpty()) {
        tipperupdate_freigeben();
        return fehler;
    }
    if (!tipperupdate_vormerken(teil.groesse, teil.md5, fehler)) return fehler;

    // Übertragen wird in loop() (UART gehört loop()); hier nur warten
    uint32_t start = millis();
    while (tipperupdate_laeuft() && millis() - start < TIPPER_FRIST_MS) delay(500);
    if (tipperupdate_laeuft()) return "Tipper-Update dauert zu lange";
    if (tipperupdate_status() != "ok") return "Tipper: " + tipperupdate_fehler();
    if (tipper_firmware() != version) return "Tipper läuft weiter mit " + tipper_firmware();
    return "";
}

static String ausfuehren() {
    JsonDocument manifest;
    {
        ApiAnfrage anfrage;
        String fehler = oeffnen(anfrage, "manifest.json");
        if (fehler.isEmpty() && deserializeJson(manifest, anfrage.http.getString())) {
            fehler = "manifest.json: nicht lesbar";
        }
        anfrage.http.end();
        if (!fehler.isEmpty()) return fehler;
    }

    const char *version = manifest["version"] | "";
    if (!*version) return "manifest.json: keine Version";
    // Die Versionen (pc-<Datum>-<sha>) lassen sich nicht ordnen: auf Pages liegt immer die neueste,
    // jede andere als die eigene wird installiert. Leser und Tipper werden immer zusammen gebaut
    bool leser_neu  = strcmp(version, FIRMWARE_VERSION) != 0;
    bool tipper_neu = tipper_firmware() != version;
    if (!leser_neu && !tipper_neu) return "";
    if (tipper_neu && !tipper_antwortet()) return "Tipper antwortet nicht, Leser und Tipper werden zusammen aktualisiert";

    setze(LAEDT);
    // Zuerst der Tipper: schlägt er fehl, bleibt der Leser auf der alten, zum Tipper passenden Version
    if (tipper_neu) {
        Serial.printf("[UPDATE] Tipper %s -> %s\n", tipper_firmware().c_str(), version);
        String fehler = tipper_aktualisieren(manifest["ota"]["tipper"], version);
        if (!fehler.isEmpty()) return fehler;
    }
    if (!leser_neu) return "";

    Serial.printf("[UPDATE] Leser %s -> %s\n", FIRMWARE_VERSION, version);
    // Zuerst die Web-Oberfläche: schlägt danach die Firmware fehl, läuft die alte mit neuer Oberfläche weiter
    LittleFS.end();
    String fehler = installieren(manifest["ota"]["littlefs"], U_SPIFFS);
    LittleFS.begin();
    if (!fehler.isEmpty()) return fehler;

    fehler = installieren(manifest["ota"]["firmware"], U_FLASH);
    if (!fehler.isEmpty()) return fehler;

    Serial.println("[UPDATE] installiert, Neustart");
    delay(1500);
    ESP.restart();
    return "";
}

static void update_task_fn(void *) {
    String fehler = ausfuehren();
    setze(fehler.isEmpty() ? AKTUELL : FEHLGESCHLAGEN, fehler);
    vTaskDelete(nullptr);
}

void update_anfordern() {
    if (update_laeuft()) return;
    if (tipperupdate_laeuft()) {
        setze(FEHLGESCHLAGEN, "Es läuft schon ein Tipper-Update über die Web-Oberfläche");
        return;
    }
    setze(PRUEFE);
    // Eigener Task: der Download dauert bis zu einigen Minuten, Health-Check und LED laufen weiter.
    // 16 KB Stack wegen des TLS-Handshakes
    if (xTaskCreatePinnedToCore(update_task_fn, "update", 16 * 1024, nullptr, 1, nullptr, 0) != pdPASS) {
        setze(FEHLGESCHLAGEN, "Zu wenig Speicher für das Update");
    }
}

bool update_laeuft() {
    return zustand == PRUEFE || zustand == LAEDT;
}

const char *update_status() {
    switch (zustand) {
        case PRUEFE:         return "pruefe";
        case LAEDT:          return "laedt";
        case AKTUELL:        return "aktuell";
        case FEHLGESCHLAGEN: return "fehlgeschlagen";
        default:             return "";
    }
}

String update_fehler() {
    xSemaphoreTake(fehler_sperre, portMAX_DELAY);
    String text = fehler_text;
    xSemaphoreGive(fehler_sperre);
    return text;
}
