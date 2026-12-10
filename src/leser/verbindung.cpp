#include "verbindung.h"
#include "uart_protokoll.h"
#include "einstellungen.h"
#include <mbedtls/base64.h>

static HardwareSerial &tipper = Serial1;
static uint32_t nummer = 0;
static volatile bool antwortet = false;
static volatile bool usb_ok = false;
static volatile bool konfig_neu = true;
static uint32_t letzter_ping_ms = 0;
// Fester Puffer statt String: die Web-Oberfläche liest ihn aus einem anderen Task
static char firmware[40] = "";

void verbindung_init() {
    tipper.setRxBufferSize(1024);
    tipper.begin(UART_BAUD, SERIAL_8N1, UART_PIN_RX, UART_PIN_TX);
}

void verbindung_konfig_neu() {
    konfig_neu = true;
}

bool tipper_antwortet() { return antwortet; }
bool tipper_bereit()    { return antwortet && usb_ok; }
String tipper_firmware() { return String(firmware); }

// Wert zu "schluessel=" aus einer Antwort wie "OK 5 usb=1 konfig=0"
static String wert(const String &antwort, const char *schluessel) {
    String suche = String(" ") + schluessel + "=";
    int start = antwort.indexOf(suche);
    if (start < 0) return "";
    start += suche.length();
    int ende = antwort.indexOf(' ', start);
    return ende < 0 ? antwort.substring(start) : antwort.substring(start, ende);
}

// Schickt einen Befehl und wartet auf "OK <nr>" bzw. "FEHLER <nr>". Ältere, verspätete Antworten werden übersprungen.
static bool befehl(char art, const String &nutzlast, uint32_t timeout_ms, String &antwort) {
    while (tipper.available()) tipper.read();  // Reste verwerfen
    uint32_t nr = ++nummer;
    String zeile = String(art) + " " + String(nr);
    if (nutzlast.length()) zeile += " " + nutzlast;
    tipper.print(zeile);
    tipper.print('\n');

    String ok = "OK " + String(nr);
    String fehler = "FEHLER " + String(nr);
    String gelesen;
    uint32_t start = millis();
    while (millis() - start < timeout_ms) {
        while (tipper.available()) {
            char c = (char)tipper.read();
            if (c == '\r') continue;
            if (c != '\n') {
                if (gelesen.length() < UART_MAX_ZEILE) gelesen += c;
                continue;
            }
            if (gelesen == ok || gelesen.startsWith(ok + " ")) {
                antwort = gelesen;
                return true;
            }
            if (gelesen.startsWith(fehler)) {
                antwort = gelesen.substring(fehler.length());
                antwort.trim();
                return false;
            }
            gelesen = "";
        }
        delay(1);
    }
    antwort = "keine_antwort";
    return false;
}

static void ping() {
    String antwort;
    bool ok = befehl('P', "", 500, antwort);
    if (ok != antwortet) Serial.printf("[TIPPER] %s\n", ok ? "antwortet" : "antwortet NICHT");
    antwortet = ok;
    if (!ok) {
        usb_ok = false;
        return;
    }
    bool usb = wert(antwort, "usb") == "1";
    if (usb != usb_ok) Serial.printf("[TIPPER] Fremdkasse %s\n", usb ? "verbunden" : "nicht verbunden");
    usb_ok = usb;
    strlcpy(firmware, wert(antwort, "fw").c_str(), sizeof(firmware));
    if (wert(antwort, "konfig") != "1") konfig_neu = true;
}

void verbindung_loop() {
    if (konfig_neu && antwortet) {
        String antwort;
        if (befehl('K', tipper_konfig(einstellungen_laden()), 500, antwort)) {
            konfig_neu = false;
            Serial.println("[TIPPER] Konfiguration gesendet");
        }
    }
    if (millis() - letzter_ping_ms >= PING_INTERVALL_MS) {
        letzter_ping_ms = millis();
        ping();
    }
}

bool tipper_tippen(const String &code, String &fehler) {
    if (konfig_neu) verbindung_loop();
    AppConfig cfg = einstellungen_laden();
    // Je Zeichen bis zu vier Reports (mit Modifier) mit Pause, dazu Endtaste und Pause nach dem Code
    uint32_t timeout = (code.length() + 1) * 4 * (cfg.zeichenMs + 5) + cfg.codeMs + 2000;
    String antwort;
    if (befehl('T', code, timeout, antwort)) return true;
    fehler = antwort;
    if (antwort == "keine_antwort") antwortet = false;
    return false;
}

// Einen Befehl bis zu "versuche"-mal schicken. Nur für Befehle, die der Tipper doppelt verträgt (U, D, E, A).
static bool befehl_wiederholt(char art, const String &nutzlast, uint32_t timeout_ms, int versuche, String &antwort) {
    for (int i = 0; i < versuche; i++) {
        if (befehl(art, nutzlast, timeout_ms, antwort)) return true;
        if (antwort != "keine_antwort") return false;  // klare Ablehnung: nicht wiederholen
    }
    return false;
}

bool tipper_firmware_senden(Stream &datei, size_t groesse, const String &md5, void (*fortschritt)(uint8_t), String &fehler) {
    String antwort;
    if (!befehl_wiederholt('U', String(groesse) + " " + md5, 3000, 3, antwort)) {
        fehler = "Tipper nimmt das Update nicht an: " + antwort;
        return false;
    }

    uint8_t block[UPDATE_BLOCK];
    unsigned char b64[UPDATE_BLOCK * 4 / 3 + 8];
    size_t offset = 0;
    while (offset < groesse) {
        size_t laenge = datei.readBytes((char *)block, min((size_t)UPDATE_BLOCK, groesse - offset));
        if (!laenge) {
            fehler = "Datei nicht lesbar";
            break;
        }
        size_t b64_laenge = 0;
        mbedtls_base64_encode(b64, sizeof(b64), &b64_laenge, block, laenge);
        String zeile = String(offset) + " " + String((const char *)b64).substring(0, b64_laenge);
        if (!befehl_wiederholt('D', zeile, 1000, 5, antwort)) {
            fehler = "Block bei " + String(offset) + ": " + antwort;
            break;
        }
        offset += laenge;
        if (fortschritt) fortschritt(offset * 100 / groesse);
    }

    if (offset < groesse) {
        befehl('A', "", 500, antwort);
        return false;
    }
    // E nicht wiederholen: ging nur das OK verloren, startet der Tipper schon neu. Ob die neue Version läuft,
    // zeigt danach der Ping (fw=).
    if (!befehl('E', "", 5000, antwort) && antwort != "keine_antwort") {
        fehler = antwort == "md5" ? "Prüfsumme falsch, Übertragung gestört" : "Abschluss fehlgeschlagen: " + antwort;
        befehl('A', "", 500, antwort);
        return false;
    }
    // Tipper startet neu: bis zur nächsten Antwort gilt er als getrennt, Konfiguration neu schicken
    antwortet = false;
    usb_ok = false;
    konfig_neu = true;
    firmware[0] = '\0';
    return true;
}
