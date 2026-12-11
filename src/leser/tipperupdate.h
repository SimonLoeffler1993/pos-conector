#pragma once
#include <Arduino.h>

// Firmware-Update des Tippers: Upload über die Web-Oberfläche nach LittleFS (/tipper.bin),
// danach überträgt loop() die Datei per UART (verbindung.cpp: tipper_firmware_senden).

// Upload-Teile aus dem Web-Server (async). Prüft Image-Kopf, Größe und Tipper-Kennung und bildet die MD5.
void tipperupdate_upload(size_t index, const uint8_t *daten, size_t laenge, bool ende);
// Nach dem Upload: true = angenommen und vorgemerkt, sonst grund
bool tipperupdate_annehmen(String &grund);

// Selbst-Update (update.cpp): Datei herunterladen statt hochladen.
// reservieren() sperrt Uploads über die Web-Oberfläche, false = es läuft schon ein Tipper-Update.
bool tipperupdate_reservieren();
void tipperupdate_freigeben();
// Pfad in LittleFS, in den der Download geschrieben wird
const char *tipperupdate_datei();
// Prüft die heruntergeladene Datei (ESP-Image, Größe, Tipper-Kennung) und merkt sie für loop() vor.
// md5 kommt aus dem Manifest und wurde beim Download schon geprüft
bool tipperupdate_vormerken(size_t groesse, const String &md5, String &grund);

// Aus loop(): vorgemerktes Update ausführen (blockiert ca. eine Minute)
void tipperupdate_loop();
// Upload oder Übertragung läuft: keine Scans verarbeiten
bool tipperupdate_laeuft();

// Für /status: "" | "laedt" | "ok" | "fehlgeschlagen"
String tipperupdate_status();
uint8_t tipperupdate_prozent();
String tipperupdate_fehler();
