#include "fernauftrag.h"
#include <WiFi.h>
#include <ArduinoJson.h>
#include "api_client.h"
#include "einstellungen.h"
#include "health.h"
#include "tipperupdate.h"
#include "update.h"

// Die API hält die Anfrage bis zu 20 s offen (WARTEN_SEKUNDEN), das Timeout muss darüber liegen
static const uint16_t WARTEN_TIMEOUT_MS     = 28000;
static const uint16_t VERBINDEN_TIMEOUT_MS  = 5000;
static const uint16_t ERGEBNIS_TIMEOUT_MS   = 5000;
static const uint32_t VERALTET_MS           = 15000;
// Danach gilt das Ergebnis in der API ohnehin als unbekannt (EINGEBEN_FRIST)
static const uint32_t EINGEBEN_TIMEOUT_MS   = 170000;

struct Ergebnis {
    char id[41];
    bool ok;
    char meldung[400];
};

static QueueHandle_t eingang    = nullptr;
static QueueHandle_t ergebnisse = nullptr;

static bool bereit() {
    return WiFi.status() == WL_CONNECTED && server_konfiguriert() && health_registrierung() == "ja" &&
           !update_laeuft() && !tipperupdate_laeuft();
}

// Wartet auf einen Vorgang. false = keiner gekommen; pause_ms = so lange bis zur nächsten Anfrage warten
static bool warten(Fernauftrag &auftrag, uint32_t &pause_ms) {
    uint32_t start = millis();
    ApiAnfrage api;
    api.begin("/api/v1/posconnector/warten", WARTEN_TIMEOUT_MS);
    api.http.setConnectTimeout(VERBINDEN_TIMEOUT_MS);
    int status = api.http.POST("");
    String text = status == 200 ? api.http.getString() : "";
    api.http.end();

    if (status != 200) {
        // 404: die API kennt das Senden noch nicht
        pause_ms = status == 404 ? 60000 : 5000;
        return false;
    }
    // Sofort leer beantwortet (z.B. Anfrage ersetzt): nicht im Kreis fragen
    pause_ms = millis() - start < 1000 ? 1000 : 0;

    JsonDocument antwort;
    if (deserializeJson(antwort, text)) return false;
    const char *id   = antwort["auftrag_id"] | "";
    const char *code = antwort["code"] | "";
    if (!id[0] || !code[0]) return false;
    strlcpy(auftrag.id, id, sizeof(auftrag.id));
    strlcpy(auftrag.code, code, sizeof(auftrag.code));
    auftrag.zeit_ms = millis();
    return true;
}

static void melden(const Ergebnis &ergebnis) {
    JsonDocument doc;
    doc["auftrag_id"] = ergebnis.id;
    doc["ok"]         = ergebnis.ok;
    doc["meldung"]    = ergebnis.meldung;
    String body;
    serializeJson(doc, body);
    for (int versuch = 1; versuch <= 3; versuch++) {
        ApiAnfrage api;
        api.begin("/api/v1/posconnector/ergebnis", ERGEBNIS_TIMEOUT_MS);
        api.http.addHeader("Content-Type", "application/json");
        int status = api.http.POST(body);
        api.http.end();
        if (status == 200 || status == 404) return;
        // Text nicht angenommen (z.B. abgeschnittener Umlaut aus einer Fehlermeldung): das Ergebnis selbst ist wichtiger
        if (status == 400 || status == 422) {
            doc["meldung"] = ergebnis.ok ? "Eingegeben" : "Nicht vollständig eingegeben, siehe Web-Oberfläche des Lesers";
            body = "";
            serializeJson(doc, body);
        }
        Serial.printf("[CENTER] Ergebnis nicht gemeldet (Versuch %d): HTTP %d\n", versuch, status);
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

static void fernauftrag_task(void *) {
    for (;;) {
        if (!bereit()) {
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }
        Fernauftrag auftrag;
        uint32_t pause_ms = 0;
        if (!warten(auftrag, pause_ms)) {
            vTaskDelay(pdMS_TO_TICKS(pause_ms + 10));
            continue;
        }
        Serial.printf("[CENTER] Vorgang erhalten: %s\n", auftrag.code);
        // Verspätetes Ergebnis eines früheren Vorgangs verwerfen
        xQueueReset(ergebnisse);
        xQueueSend(eingang, &auftrag, portMAX_DELAY);

        uint32_t start = millis();
        Ergebnis ergebnis;
        while (millis() - start < EINGEBEN_TIMEOUT_MS) {
            if (xQueueReceive(ergebnisse, &ergebnis, pdMS_TO_TICKS(1000)) == pdTRUE && strcmp(ergebnis.id, auftrag.id) == 0) {
                melden(ergebnis);
                break;
            }
        }
    }
}

void fernauftrag_init() {
    if (eingang) return;
    eingang    = xQueueCreate(1, sizeof(Fernauftrag));
    ergebnisse = xQueueCreate(1, sizeof(Ergebnis));
    // Stack wie der Health-Task: der TLS-Handshake braucht einige KB
    xTaskCreatePinnedToCore(fernauftrag_task, "fernauftrag", 10240, nullptr, 1, nullptr, 0);
}

bool fernauftrag_holen(Fernauftrag &auftrag) {
    return eingang && xQueueReceive(eingang, &auftrag, 0) == pdTRUE;
}

bool fernauftrag_veraltet(const Fernauftrag &auftrag) {
    return millis() - auftrag.zeit_ms > VERALTET_MS;
}

void fernauftrag_fertig(const Fernauftrag &auftrag, bool ok, const String &meldung) {
    Ergebnis ergebnis;
    strlcpy(ergebnis.id, auftrag.id, sizeof(ergebnis.id));
    ergebnis.ok = ok;
    // Nicht mitten in einem Umlaut abschneiden, die API nimmt nur gültiges UTF-8 an
    size_t ende = min((size_t)meldung.length(), sizeof(ergebnis.meldung) - 1);
    if (ende < meldung.length()) {
        while (ende > 0 && ((uint8_t)meldung[ende] & 0xC0) == 0x80) ende--;
    }
    memcpy(ergebnis.meldung, meldung.c_str(), ende);
    ergebnis.meldung[ende] = '\0';
    xQueueOverwrite(ergebnisse, &ergebnis);
}
