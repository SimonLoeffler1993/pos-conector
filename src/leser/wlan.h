#pragma once
#include <Arduino.h>

// WLAN verbinden (sonst Access Point "PosConnector-Config") und Web-Oberfläche starten
void wlan_init();
// Nur Access Point, weil keine WLAN-Daten eingetragen sind
bool wlan_einrichtungsmodus();
// Firmware-Upload über die Web-Oberfläche läuft
bool wlan_ota_laeuft();
