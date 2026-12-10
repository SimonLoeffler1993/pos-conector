/**
 * POS-Connector – Tipper
 *
 * Hängt mit dem nativen USB-Port (OTG) an der Fremdkasse und meldet sich dort als Tastatur.
 * Tippt die Codes, die der Leser über UART schickt (Protokoll: include/uart_protokoll.h).
 * Kein WLAN, keine eigenen Einstellungen: die Tipp-Einstellungen schickt der Leser.
 *
 * Verkabelung:
 *   USB (OTG, native Buchse) → Fremdkasse
 *   GPIO17 (TX) → GPIO18 (RX) des Lesers, GPIO18 (RX) ← GPIO17 (TX) des Lesers, GND ↔ GND
 *   COM-Port (UART-Chip) nur zum Flashen und für das serielle Log
 *
 * LED: grün = bereit, orange = von der Kasse nicht als Tastatur angenommen,
 *      lila = kein Ping vom Leser, kurz weiß = Code getippt, kurz rot = Fehler,
 *      weiß = Firmware-Update über den Leser läuft
 *
 * Firmware-Update: kommt vom Leser über dieselbe UART-Leitung (fernupdate.cpp), mit Rollback.
 */
#include <Arduino.h>
#include "uart_protokoll.h"
#include "tastatur.h"
#include "led.h"
#include "fernupdate.h"

#ifndef FIRMWARE_VERSION
#define FIRMWARE_VERSION "dev"
#endif

static HardwareSerial &leser = Serial1;
static TippEinstellungen einstellungen;
static bool     konfig_erhalten = false;
static uint32_t letzter_ping_ms = 0;
static bool     ping_je         = false;

static void antworten(const String &zeile) {
    leser.print(zeile);
    leser.print('\n');
}

static bool nur_ziffern(const String &s) {
    if (!s.length()) return false;
    for (size_t i = 0; i < s.length(); i++) {
        if (!isDigit(s[i])) return false;
    }
    return true;
}

static bool druckbar(const String &s) {
    for (size_t i = 0; i < s.length(); i++) {
        if (s[i] < 0x20 || s[i] > 0x7E) return false;
    }
    return true;
}

// "layout=de;zeichen_ms=8;code_ms=50;ende=enter"
static void konfig_uebernehmen(const String &text) {
    TippEinstellungen neu = einstellungen;
    int start = 0;
    while (start < (int)text.length()) {
        int ende = text.indexOf(';', start);
        if (ende < 0) ende = text.length();
        String paar = text.substring(start, ende);
        int gleich = paar.indexOf('=');
        if (gleich > 0) {
            String schluessel = paar.substring(0, gleich);
            String wert = paar.substring(gleich + 1);
            if (schluessel == "layout") neu.deutsch = wert != "us";
            else if (schluessel == "zeichen_ms") neu.zeichen_ms = constrain(wert.toInt(), 2, 200);
            else if (schluessel == "code_ms") neu.code_ms = constrain(wert.toInt(), 0, 2000);
            else if (schluessel == "ende") neu.ende = wert == "tab" ? ENDE_TAB : wert == "keins" ? ENDE_KEINS : ENDE_ENTER;
        }
        start = ende + 1;
    }
    einstellungen = neu;
    konfig_erhalten = true;
    Serial.printf("[TIPPER] Konfiguration: layout=%s zeichen_ms=%u code_ms=%u ende=%d\n",
                  neu.deutsch ? "de" : "us", neu.zeichen_ms, neu.code_ms, (int)neu.ende);
}

static void zeile_verarbeiten(const String &zeile) {
    // "<B> <nr>[ <nutzlast>]"
    if (zeile.length() < 3 || zeile[1] != ' ') return;
    char befehl = zeile[0];
    int leer = zeile.indexOf(' ', 2);
    String nr = leer < 0 ? zeile.substring(2) : zeile.substring(2, leer);
    String nutzlast = leer < 0 ? "" : zeile.substring(leer + 1);
    if (!nur_ziffern(nr) || !druckbar(nutzlast)) return;  // Störung auf der Leitung: nichts tun

    switch (befehl) {
        case 'P':
            letzter_ping_ms = millis();
            ping_je = true;
            fernupdate_ping_erhalten();
            antworten("OK " + nr + " usb=" + (tastatur_bereit() ? "1" : "0") + " konfig=" + (konfig_erhalten ? "1" : "0") +
                      " update=" + (fernupdate_laeuft() ? "1" : "0") + " fw=" + FIRMWARE_VERSION);
            break;
        case 'U':
        case 'D':
        case 'E':
        case 'A': {
            String grund;
            bool neustart = false;
            bool ok = fernupdate_befehl(befehl, nutzlast, grund, neustart);
            antworten(ok ? "OK " + nr : "FEHLER " + nr + " " + grund);
            if (neustart) {
                leser.flush();
                delay(200);
                ESP.restart();
            }
            break;
        }
        case 'K':
            konfig_uebernehmen(nutzlast);
            antworten("OK " + nr);
            break;
        case 'T': {
            if (!nutzlast.length()) {
                antworten("FEHLER " + nr + " leer");
                return;
            }
            if (fernupdate_laeuft()) {
                antworten("FEHLER " + nr + " update");
                return;
            }
            String fehler;
            if (tastatur_tippen(nutzlast, einstellungen, fehler)) {
                Serial.printf("[TIPPER] Getippt: %s\n", nutzlast.c_str());
                led_blitz(255, 255, 255);
                antworten("OK " + nr);
            } else {
                Serial.printf("[TIPPER] Nicht getippt (%s): %s\n", fehler.c_str(), nutzlast.c_str());
                led_blitz(255, 0, 0);
                antworten("FEHLER " + nr + " " + fehler);
            }
            break;
        }
        default:
            break;
    }
}

void setup() {
    Serial.begin(115200);
    led_init();
    led_farbe(160, 0, 255);
    leser.setRxBufferSize(1024);
    leser.begin(UART_BAUD, SERIAL_8N1, UART_PIN_RX, UART_PIN_TX);
    tastatur_init();
    fernupdate_init();
    Serial.printf("\n[TIPPER] POS-Connector Tipper %s gestartet\n", FIRMWARE_VERSION);
}

void loop() {
    static String zeile;
    static bool   ueberlang = false;
    while (leser.available()) {
        char c = (char)leser.read();
        if (c == '\r') continue;
        if (c == '\n') {
            if (!ueberlang) zeile_verarbeiten(zeile);
            zeile = "";
            ueberlang = false;
        } else if (zeile.length() < UART_MAX_ZEILE) {
            zeile += c;
        } else {
            ueberlang = true;  // zu lange Zeile wird verworfen
        }
    }

    fernupdate_loop();
    bool leser_da = ping_je && millis() - letzter_ping_ms < PING_VERLOREN_MS;
    if (fernupdate_laeuft()) led_farbe(255, 255, 255);
    else if (!leser_da) led_farbe(160, 0, 255);
    else if (!tastatur_bereit()) led_farbe(255, 80, 0);
    else led_farbe(0, 255, 0);
    led_update();
    delay(1);
}
