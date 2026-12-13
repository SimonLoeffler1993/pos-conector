/**
 * POS-Connector – Leser
 *
 * Der Handscanner hängt am nativen USB-Port (OTG, USB-Host). Jeder Scan geht an den Connector:
 * Skiservice- und Verleih-Etiketten werden über die API zu Artikelnummern der Fremdkasse aufgelöst,
 * alle anderen Codes unverändert durchgereicht. Vorgänge kommen auch direkt aus dem Center (fernauftrag.h),
 * dafür braucht es keinen Handscanner. Eingegeben werden sie vom Tipper (zweiter ESP32 am
 * USB der Fremdkasse), mit dem der Leser per UART verbunden ist.
 *
 * Verkabelung:
 *   Handscanner → USB (OTG, native Buchse; für Funk-Dongles USB-OTG-Lötbrücke schließen)
 *   GPIO17 (TX) → GPIO18 (RX) des Tippers, GPIO18 (RX) ← GPIO17 (TX) des Tippers, GND ↔ GND
 *   COM-Port (UART-Chip) nur zum Flashen und für das serielle Log. Nie beide USB-Buchsen am PC!
 */
#include <Arduino.h>
#include <WiFi.h>
#include "scanner.h"
#include "led.h"
#include "wlan.h"
#include "health.h"
#include "verbindung.h"
#include "connector.h"
#include "einstellungen.h"
#include "tipperupdate.h"
#include "update.h"
#include "fernauftrag.h"

// loop() ruft die API auf, bei https mit TLS-Handshake: die standardmäßigen 8 KB Stack sind dafür knapp
SET_LOOP_TASK_STACK_SIZE(16 * 1024);

void setup() {
    Serial.begin(115200);
    delay(500);
    led_init();
    led_set_color(255, 0, 0);
    verbindung_init();
    scanner_init();
    wlan_init();
    health_init();
    fernauftrag_init();
    Serial.printf("[LESER] POS-Connector Leser %s gestartet\n", FIRMWARE_VERSION);
}

void loop() {
    static uint32_t letzte_blinkfolge = millis() - 3000;
    static bool     status_led_gesetzt = false;
    static bool     scanner_vorher = scanner_connected;

    bool einrichtung = wlan_einrichtungsmodus();
    bool wlan_ok     = WiFi.status() == WL_CONNECTED;
    bool api_ok      = health_api_ok();
    bool ota         = wlan_ota_laeuft() || tipperupdate_laeuft() || update_laeuft();
    bool registriert = health_registrierung() == "ja";
    bool tipper_ok   = tipper_bereit();
    // Im Betrieb ohne Handscanner ist der fehlende Scanner kein Fehler
    bool handscanner_ok = scanner_connected || einstellungen_laden().ohneHandscanner;
    bool alles_ok    = handscanner_ok && wlan_ok && server_konfiguriert() && api_ok && registriert && tipper_ok && !ota;

    // USB-Scanner ein- oder ausgesteckt: gleich beim Backend melden
    if (scanner_connected != scanner_vorher) {
        scanner_vorher = scanner_connected;
        health_jetzt_pruefen();
    }

    // Alle 3 Sekunden den dringendsten Zustand anblinken. Der fehlende Handscanner kommt zuletzt: einrichten und
    // im Center registrieren geht auch ohne ihn, Rot würde diese Schritte sonst verdecken
    if (millis() - letzte_blinkfolge > 3000) {
        status_led_gesetzt = false;
        if (ota)                        led_blink_white_twice_start();
        else if (!tipper_ok)            led_blink_yellow_twice_start();
        else if (einrichtung)           led_blink_blue_twice_slow_start();
        else if (!wlan_ok)              led_blink_green_twice_start();
        else if (!server_konfiguriert()) led_blink_orange_twice_start();
        else if (!api_ok)               led_blink_purple_twice_start();
        else if (!registriert)          led_blink_cyan_twice_start();
        else if (!handscanner_ok)       led_blink_red_twice_start();
        letzte_blinkfolge = millis();
    }
    if (alles_ok && led_blink_done() && !status_led_gesetzt) {
        led_set_color(0, 255, 0);
        status_led_gesetzt = true;
    }
    led_update();

    verbindung_loop();
    tipperupdate_loop();

    // Gescannten Code aus der Warteschlange verarbeiten
    char code[256];
    if (scan_queue != NULL && xQueueReceive(scan_queue, code, 0) == pdTRUE) {
        Serial.printf("[SCAN] Code: %s\n", code);
        status_led_gesetzt = false;
        if (ota) {
            Serial.println("[SCAN] Update läuft – Code nicht verarbeitet.");
            led_blink_red_twice_start_fast();
        } else {
            String meldung;
            bool ok = connector_verarbeiten(code, "", meldung);
            ok ? led_blink_green_twice_start() : led_blink_red_twice_start_fast();
            if (!ok) health_jetzt_pruefen();
        }
    }

    // Aus dem Center gesendeter Vorgang: wird genauso eingegeben, auch nur hier, also nie gleichzeitig mit einem Scan
    Fernauftrag auftrag;
    if (fernauftrag_holen(auftrag)) {
        status_led_gesetzt = false;
        bool   ok = false;
        String meldung;
        if (ota)                               meldung = "Update läuft, nichts eingegeben";
        else if (fernauftrag_veraltet(auftrag)) meldung = "Der POS-Connector war zu lange beschäftigt, nichts eingegeben";
        else                                   ok = connector_verarbeiten(auftrag.code, auftrag.id, meldung);
        fernauftrag_fertig(auftrag, ok, meldung);
        ok ? led_blink_green_twice_start() : led_blink_red_twice_start_fast();
        if (!ok) health_jetzt_pruefen();
    }

    scanner_loop();
}
