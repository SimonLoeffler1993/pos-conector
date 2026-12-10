#include "tipperupdate.h"
#include <LittleFS.h>
#include <MD5Builder.h>
#include "uart_protokoll.h"
#include "verbindung.h"
#include "scanner.h"
#include "led.h"

static const char  *DATEI      = "/tipper.bin";
static const size_t APP_SLOT   = 0x640000;  // partitions.csv: app0/app1
static const size_t KENNUNG_MAX = 32;

// Upload (async_tcp-Task)
static File       upload;
static MD5Builder upload_md5;
static bool       upload_kopf_ok   = false;
static bool       upload_kennung   = false;
static bool       upload_fehler    = false;
static size_t     upload_groesse   = 0;
static char       upload_rest[KENNUNG_MAX];  // Ende des vorigen Teils, falls die Kennung über die Grenze geht
static size_t     upload_rest_laenge = 0;

// Vorgemerktes Update, ausgeführt in loop()
static volatile bool anstehend = false;
static volatile bool laeuft    = false;
static size_t        groesse   = 0;
static char          md5[33]   = "";

// Für /status (Puffer statt String: wird aus einem anderen Task gelesen)
static char             status[16]  = "";
static volatile uint8_t prozent     = 0;
static char             fehler[96]  = "";

static String kennung() {
    // Zur Laufzeit zusammengesetzt, damit die Leser-Firmware selbst sie nicht enthält
    return String(TIPPER_KENNUNG_A) + TIPPER_KENNUNG_B;
}

static void status_setzen(const char *neu, const String &grund = "") {
    strlcpy(status, neu, sizeof(status));
    strlcpy(fehler, grund.c_str(), sizeof(fehler));
}

void tipperupdate_upload(size_t index, const uint8_t *daten, size_t laenge, bool ende) {
    if (!index) {
        if (upload) upload.close();
        upload_md5.begin();
        upload_kopf_ok = laenge > 0 && daten[0] == 0xE9;  // ESP-Image beginnt mit 0xE9
        upload_kennung = false;
        upload_fehler = false;
        upload_groesse = 0;
        upload_rest_laenge = 0;
        if (!anstehend && !laeuft) {
            LittleFS.remove(DATEI);
            upload = LittleFS.open(DATEI, "w");
        }
        if (!upload) upload_fehler = true;
    }
    if (!upload_fehler && laenge) {
        upload_groesse += laenge;
        if (upload_groesse > APP_SLOT || upload.write(daten, laenge) != laenge) {
            upload_fehler = true;
        } else {
            upload_md5.add((uint8_t *)daten, laenge);
            if (!upload_kennung) {
                String nadel = kennung();
                // Rest des vorigen Teils + Anfang dieses Teils, dann dieser Teil selbst
                char grenze[KENNUNG_MAX * 2];
                size_t vorne = min(laenge, KENNUNG_MAX);
                memcpy(grenze, upload_rest, upload_rest_laenge);
                memcpy(grenze + upload_rest_laenge, daten, vorne);
                upload_kennung = memmem(grenze, upload_rest_laenge + vorne, nadel.c_str(), nadel.length()) ||
                                 memmem(daten, laenge, nadel.c_str(), nadel.length());
                upload_rest_laenge = min(laenge, nadel.length() - 1);
                memcpy(upload_rest, daten + laenge - upload_rest_laenge, upload_rest_laenge);
            }
        }
    }
    if (ende && upload) {
        upload.close();
        upload_md5.calculate();
    }
}

bool tipperupdate_annehmen(String &grund) {
    if (anstehend || laeuft)      grund = "Es läuft schon ein Tipper-Update";
    else if (upload_fehler)       grund = "Datei zu groß oder nicht speicherbar";
    else if (!upload_kopf_ok)     grund = "Keine ESP32-Firmware";
    else if (!upload_kennung)     grund = "Keine Tipper-Firmware (tipper_firmware.bin wählen)";
    else                          grund = "";
    if (grund.length()) {
        if (!anstehend && !laeuft) LittleFS.remove(DATEI);
        return false;
    }
    groesse = upload_groesse;
    strlcpy(md5, upload_md5.toString().c_str(), sizeof(md5));
    prozent = 0;
    status_setzen("laedt");
    anstehend = true;
    Serial.printf("[TIPPER-UPDATE] Datei angenommen: %u Bytes, MD5 %s\n", (unsigned)groesse, md5);
    return true;
}

static void fortschritt(uint8_t p) {
    prozent = p;
    if (led_blink_done()) led_blink_white_twice_start();
    led_update();
}

void tipperupdate_loop() {
    if (!anstehend) return;
    anstehend = false;
    laeuft = true;
    String fw_vorher = tipper_firmware();
    String grund;
    bool ok = false;

    File datei = LittleFS.open(DATEI, "r");
    if (!datei || datei.size() != groesse) {
        grund = "Datei fehlt";
    } else {
        Serial.println("[TIPPER-UPDATE] Übertrage...");
        uint32_t start = millis();
        ok = tipper_firmware_senden(datei, groesse, md5, fortschritt, grund);
        Serial.printf("[TIPPER-UPDATE] Übertragung %s nach %lu s\n", ok ? "fertig" : "fehlgeschlagen", (millis() - start) / 1000);
    }
    if (datei) datei.close();
    LittleFS.remove(DATEI);

    // Tipper startet neu: warten, bis die neue Version auf Pings antwortet (das bestätigt sie dort auch)
    if (ok) {
        uint32_t start = millis();
        while (!tipper_antwortet() && millis() - start < 30000) {
            verbindung_loop();
            fortschritt(100);
            delay(10);
        }
        if (!tipper_antwortet()) {
            ok = false;
            grund = "Tipper meldet sich nach dem Neustart nicht, er kehrt nach 60 s zur vorherigen Version zurück";
        } else if (tipper_firmware() == fw_vorher) {
            grund = "Tipper läuft weiter mit " + fw_vorher;
        }
    }

    status_setzen(ok ? "ok" : "fehlgeschlagen", grund);
    Serial.printf("[TIPPER-UPDATE] %s %s\n", ok ? "Erfolgreich, Tipper" : "Fehlgeschlagen:",
                  ok ? tipper_firmware().c_str() : grund.c_str());
    // Was während des Updates gescannt wurde, ist veraltet: nicht nachträglich eintippen
    if (scan_queue) xQueueReset(scan_queue);
    laeuft = false;
}

bool tipperupdate_laeuft() {
    return anstehend || laeuft;
}

String tipperupdate_status() { return String(status); }
uint8_t tipperupdate_prozent() { return prozent; }
String tipperupdate_fehler() { return String(fehler); }
