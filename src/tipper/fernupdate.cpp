#include "fernupdate.h"
#include <Update.h>
#include <esp_ota_ops.h>
#include <mbedtls/base64.h>
#include "uart_protokoll.h"

// Kennung im Image: der Leser prüft hochgeladene Dateien darauf, damit nie die Leser-Firmware auf dem Tipper landet
extern "C" __attribute__((used)) const char POSCONNECTOR_KENNUNG[] = TIPPER_KENNUNG_A TIPPER_KENNUNG_B;

// Arduino bestätigt eine neue Version sonst sofort beim Start; wir erst nach dem ersten Ping vom Leser
extern "C" bool verifyRollbackLater() {
    return true;
}

static bool     laeuft          = false;
static size_t   gesamt          = 0;
static size_t   geschrieben     = 0;
static size_t   letzter_offset  = 0;   // Anfang des zuletzt geschriebenen Blocks
static bool     muss_pruefen    = false;
static uint32_t start_ms        = 0;

void fernupdate_init() {
    // Einmal lesen, sonst entfernt der Linker die Kennung (--gc-sections)
    (void)*(volatile const char *)POSCONNECTOR_KENNUNG;
    esp_ota_img_states_t zustand;
    const esp_partition_t *aktiv = esp_ota_get_running_partition();
    if (esp_ota_get_state_partition(aktiv, &zustand) == ESP_OK && zustand == ESP_OTA_IMG_PENDING_VERIFY) {
        muss_pruefen = true;
        start_ms = millis();
        Serial.println("[UPDATE] Neue Version, wartet auf den ersten Ping vom Leser");
    }
}

void fernupdate_ping_erhalten() {
    if (!muss_pruefen) return;
    muss_pruefen = false;
    esp_ota_mark_app_valid_cancel_rollback();
    Serial.println("[UPDATE] Neue Version bestätigt");
}

void fernupdate_loop() {
    if (muss_pruefen && millis() - start_ms > UPDATE_PRUEFFRIST_MS) {
        Serial.println("[UPDATE] Kein Ping vom Leser, zurück zur vorherigen Version");
        delay(100);
        esp_ota_mark_app_invalid_rollback_and_reboot();
    }
}

bool fernupdate_laeuft() {
    return laeuft;
}

static void abbrechen() {
    if (laeuft) Update.abort();
    laeuft = false;
}

bool fernupdate_befehl(char befehl, const String &nutzlast, String &grund, bool &neustart) {
    neustart = false;
    switch (befehl) {
        case 'U': {
            // "<groesse> <md5>"
            int leer = nutzlast.indexOf(' ');
            size_t groesse = leer > 0 ? (size_t)nutzlast.substring(0, leer).toInt() : 0;
            String md5 = leer > 0 ? nutzlast.substring(leer + 1) : "";
            if (!groesse || md5.length() != 32) {
                grund = "parameter";
                return false;
            }
            abbrechen();
            if (!Update.begin(groesse, U_FLASH)) {
                grund = "begin_" + String(Update.getError());
                return false;
            }
            Update.setMD5(md5.c_str());
            laeuft = true;
            gesamt = groesse;
            geschrieben = 0;
            letzter_offset = 0;
            Serial.printf("[UPDATE] Beginnt: %u Bytes\n", (unsigned)groesse);
            return true;
        }
        case 'D': {
            if (!laeuft) {
                grund = "kein_update";
                return false;
            }
            int leer = nutzlast.indexOf(' ');
            if (leer <= 0) {
                grund = "parameter";
                return false;
            }
            size_t offset = (size_t)nutzlast.substring(0, leer).toInt();
            // Wiederholung des letzten Blocks, dessen OK verloren ging
            if (geschrieben > 0 && offset == letzter_offset) return true;
            if (offset != geschrieben) {
                grund = "offset " + String(geschrieben);
                return false;
            }
            uint8_t daten[UPDATE_BLOCK];
            size_t laenge = 0;
            const char *b64 = nutzlast.c_str() + leer + 1;
            if (mbedtls_base64_decode(daten, sizeof(daten), &laenge, (const unsigned char *)b64, strlen(b64)) != 0 ||
                !laenge || geschrieben + laenge > gesamt) {
                grund = "daten";
                return false;
            }
            if (Update.write(daten, laenge) != laenge) {
                grund = "schreiben_" + String(Update.getError());
                abbrechen();
                return false;
            }
            letzter_offset = geschrieben;
            geschrieben += laenge;
            return true;
        }
        case 'E': {
            if (!laeuft) {
                grund = "kein_update";
                return false;
            }
            if (geschrieben != gesamt) {
                grund = "unvollstaendig " + String(geschrieben);
                return false;
            }
            laeuft = false;
            if (!Update.end()) {
                grund = Update.getError() == UPDATE_ERROR_MD5 ? "md5" : "ende_" + String(Update.getError());
                Serial.printf("[UPDATE] Fehlgeschlagen: %s\n", grund.c_str());
                return false;
            }
            Serial.println("[UPDATE] Fertig, starte neu");
            neustart = true;
            return true;
        }
        case 'A':
            abbrechen();
            Serial.println("[UPDATE] Abgebrochen");
            return true;
        default:
            grund = "unbekannt";
            return false;
    }
}
