#pragma once
#include <Arduino.h>

struct AppConfig {
    String ssid;
    String password;
    // Adresse des Backends ohne Pfad, z.B. http://192.168.1.10:8000
    String serverUrl;
    // Name des POS-Connectors, erscheint im Verlauf der Skiservice-App
    String name;
    // Geräteschlüssel "POS-Connector" aus dem Center (Verwalten → Geräte), geht als X-Geraete-Schluessel mit
    String apiSchluessel;

    // Was die Skiservice-App nach dem Eingeben vermerkt: keine | verlauf | abgeholt | bezahlt_abgeholt.
    // Auch im Center einstellbar, abgeglichen über /melden (siehe rueckmeldung_stand)
    String rueckmeldung = "verlauf";
    // Betrieb ohne Handscanner: Vorgänge kommen nur aus dem Center, der fehlende Scanner ist kein Fehler.
    // Ebenso im Center einstellbar (siehe ohne_scanner_stand)
    bool   ohneHandscanner = false;
    // Tastaturlayout der Fremdkasse: de | us
    String layout = "de";
    int    zeichenMs = 8;
    int    codeMs = 50;
    // Taste nach jedem Code: enter | tab | keins
    String ende = "enter";
    // true = Menge als Präfix (z.B. "3*4711"), false = Code so oft eingeben wie die Menge
    bool   mengePraefix = false;
    String mengeTrenner = "*";
    // Optional vor dem ersten bzw. nach dem letzten Code eines Vorgangs
    String startCode;
    String endCode;
};

// Einstellungen liegen im NVS (Preferences), damit ein Firmware- oder Dateisystem-Update sie nicht löscht
void einstellungen_init();
AppConfig einstellungen_laden();
void einstellungen_speichern(const AppConfig &cfg);
void einstellungen_loeschen();

// Registrierungs-Token pk_… aus dem Center (einmalig mit der Antwort auf /melden), geht als
// X-Posconnector-Token an die eigene API. Eigener NVS-Schlüssel, damit Speichern der Einstellungen es nicht berührt
String pos_token();
void pos_token_setzen(const String &token);

// Vermerk nach dem Eingeben für die Meldung ans Center. geaendert = hier geändert, vom Center noch nicht übernommen
void rueckmeldung_stand(String &wert, bool &geaendert);
// Gültigen Wert aus der Antwort übernehmen. Wurde er seit dem Senden hier noch einmal geändert, gilt das weiter
void rueckmeldung_vom_center(const String &gesendet, const String &gueltig);
// Dasselbe für den Betrieb ohne Handscanner
void ohne_scanner_stand(bool &wert, bool &geaendert);
void ohne_scanner_vom_center(bool gesendet, bool gueltig);

bool wlan_konfiguriert();
bool server_konfiguriert();
// Server-Adresse + Pfad, z.B. api_url("/api/v1/health")
String api_url(const char *pfad);
// Konfigurationszeile für den Tipper (UART-Befehl K)
String tipper_konfig(const AppConfig &cfg);
