#include "health.h"
#include "einstellungen.h"
#include <WiFi.h>
#include <ArduinoJson.h>
#include "api_client.h"
#include "scanner.h"
#include "verbindung.h"
#include "update.h"

static const uint32_t INTERVALL_OK_MS     = 30000;
static const uint32_t INTERVALL_FEHLER_MS = 10000;
static const uint16_t TIMEOUT_MS          = 3000;

static volatile bool     api_ok             = false;
static volatile int      letzter_http_code  = 0;
static volatile uint32_t letzte_pruefung_ms = 0;
static volatile bool     schon_geprueft     = false;
static TaskHandle_t      health_task        = nullptr;
// Registrierung im Center laut letzter Antwort: "ja", "gesperrt", "nein" oder "" (noch nicht gemeldet)
static char              registrierung[12]  = "";

// Meldet den POS-Connector beim Backend an und prüft dabei API und Datenbank
static void pruefen() {
    AppConfig cfg = einstellungen_laden();
    JsonDocument meldung;
    meldung["name"]        = cfg.name.length() ? cfg.name : String("POS-Connector");
    meldung["firmware"]    = FIRMWARE_VERSION;
    meldung["ip"]          = WiFi.localIP().toString();
    meldung["usb_scanner"] = scanner_connected;
    meldung["chip_id"]     = WiFi.macAddress();
    meldung["tipper"]      = tipper_bereit();
    meldung["tipper_firmware"] = tipper_firmware();
    meldung["update_faehig"]   = true;
    meldung["update_status"]   = update_status();
    meldung["update_fehler"]   = update_fehler();
    String rueckmeldung;
    bool   rueckmeldung_neu;
    rueckmeldung_stand(rueckmeldung, rueckmeldung_neu);
    meldung["rueckmeldung"]           = rueckmeldung;
    meldung["rueckmeldung_geaendert"] = rueckmeldung_neu;
    bool ohne_scanner, ohne_scanner_neu;
    ohne_scanner_stand(ohne_scanner, ohne_scanner_neu);
    meldung["ohne_handscanner"]           = ohne_scanner;
    meldung["ohne_handscanner_geaendert"] = ohne_scanner_neu;
    meldung["senden_faehig"]              = true;
    String body;
    serializeJson(meldung, body);

    ApiAnfrage api;
    api.begin("/api/v1/posconnector/melden", TIMEOUT_MS);
    api.http.addHeader("Content-Type", "application/json");
    int code = api.http.POST(body);
    String grund = code < 0 ? api.fehler(code) : "";
    String text  = code == 200 ? api.http.getString() : "";
    api.http.end();

    bool ok = code == 200;
    // "update": true = im Center wurde ein Firmware-Update angestoßen
    bool update_gewuenscht = false;
    if (ok) {
        JsonDocument antwort;
        if (!deserializeJson(antwort, text)) {
            update_gewuenscht = antwort["update"] | false;
            const char *stand = antwort["registriert"] | "nein";
            // Registrierung entfernt oder Token unbekannt: verwerfen, dann erscheint er im Center wieder als neu
            if (strcmp(stand, "nein") == 0 && pos_token().length()) {
                Serial.println("[REGISTRIERUNG] Token im Center nicht (mehr) bekannt, verworfen");
                pos_token_setzen("");
            }
            // Nur bei registrierten: was nach dem Eingeben vermerkt wird, im Center oder hier eingestellt
            const char *gueltig = antwort["rueckmeldung"] | "";
            if (gueltig[0]) rueckmeldung_vom_center(rueckmeldung, gueltig);
            if (antwort["ohne_handscanner"].is<bool>()) ohne_scanner_vom_center(ohne_scanner, antwort["ohne_handscanner"].as<bool>());
            const char *neu = antwort["registrierung"] | "";
            if (strncmp(neu, "pk_", 3) == 0) {
                pos_token_setzen(neu);
                Serial.println("[REGISTRIERUNG] Token aus dem Center gespeichert");
                // Gleich noch einmal melden: das bestätigt die Registrierung im Center
                xTaskNotifyGive(xTaskGetCurrentTaskHandle());
                stand = "nein";
            }
            if (strcmp(registrierung, stand) != 0) Serial.printf("[REGISTRIERUNG] %s\n", stand);
            strlcpy(registrierung, stand, sizeof(registrierung));
        }
    }
    if (ok != api_ok || !schon_geprueft) {
        Serial.printf("[HEALTH] API %s (HTTP %d) %s\n", ok ? "erreichbar" : "NICHT erreichbar", code,
                      code == 401 || code == 403 ? "Geräteschlüssel fehlt oder ist ungültig" : grund.c_str());
    }
    api_ok             = ok;
    letzter_http_code  = code;
    letzte_pruefung_ms = millis();
    schon_geprueft     = true;
    if (update_gewuenscht) update_anfordern();
}

// Läuft getrennt von loop(), damit ein langsamer Server weder Scans noch die LED blockiert
static void health_task_fn(void *) {
    for (;;) {
        if (WiFi.status() == WL_CONNECTED && server_konfiguriert()) {
            pruefen();
        } else {
            api_ok = false;
        }
        uint32_t warten = api_ok ? INTERVALL_OK_MS : INTERVALL_FEHLER_MS;
        // Wartet das Intervall ab oder bis health_jetzt_pruefen() weckt
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(warten));
    }
}

void health_init() {
    if (health_task) return;
    // Mehr Stack als für reines HTTP: der TLS-Handshake (mbedTLS) braucht zusätzlich einige KB
    xTaskCreatePinnedToCore(health_task_fn, "health", 10240, nullptr, 1, &health_task, 0);
}

void health_jetzt_pruefen() {
    if (health_task) xTaskNotifyGive(health_task);
}

String health_registrierung() {
    return String(registrierung);
}

bool health_api_ok() {
    return api_ok;
}

int health_http_code() {
    return letzter_http_code;
}

long health_vor_sekunden() {
    if (!schon_geprueft) return -1;
    return (long)((millis() - letzte_pruefung_ms) / 1000);
}
