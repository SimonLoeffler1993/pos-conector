#pragma once
#include <Arduino.h>

// Firmware-Update über den Leser (Befehle U/D/E/A, siehe include/uart_protokoll.h)

// Beim Start: läuft eine frisch eingespielte Version, die noch bestätigt werden muss?
void fernupdate_init();
// Erster gültiger Ping vom Leser: neue Version gilt als gültig
void fernupdate_ping_erhalten();
// Prüffrist ohne Ping abgelaufen → zurück zur vorherigen Version
void fernupdate_loop();
bool fernupdate_laeuft();

// Verarbeitet U/D/E/A. Gibt die Antwort ohne "OK <nr>" / "FEHLER <nr>" zurück: ok = true → OK.
// neustart wird true, wenn der Tipper nach dem Senden der Antwort neu starten soll.
bool fernupdate_befehl(char befehl, const String &nutzlast, String &grund, bool &neustart);
