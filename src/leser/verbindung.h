#pragma once
#include <Arduino.h>

// UART zum Tipper (include/uart_protokoll.h). Alle Funktionen nur aus loop() aufrufen.
void verbindung_init();
// Ping alle 2 s, schickt die Konfiguration, wenn der Tipper (neu gestartet) noch keine hat
void verbindung_loop();
// Nach dem Speichern der Einstellungen: Konfiguration beim nächsten verbindung_loop() neu schicken
void verbindung_konfig_neu();

// Tipper antwortet auf Pings
bool tipper_antwortet();
// Tipper antwortet und ist von der Fremdkasse als Tastatur angenommen
bool tipper_bereit();
String tipper_firmware();

// Code tippen lassen. Wartet, bis der Tipper fertig ist. Kein zweiter Versuch: ginge nur die Antwort
// verloren, stünde der Code sonst doppelt in der Kasse. fehler bekommt den Grund.
bool tipper_tippen(const String &code, String &fehler);

// Firmware-Image (Datei ab Position 0) an den Tipper übertragen (Befehle U/D/E). Blockiert etwa eine Minute;
// fortschritt bekommt nach jedem Block 0–100 (auch zum Weiterführen der LED). Nach Erfolg startet der Tipper neu.
bool tipper_firmware_senden(Stream &datei, size_t groesse, const String &md5, void (*fortschritt)(uint8_t), String &fehler);
