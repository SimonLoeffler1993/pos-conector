#pragma once
#include <Arduino.h>

// Verarbeitet einen gescannten Code (aus loop()):
// - Skiservice- bzw. Verleih-Etikett: Positionen bei der API auflösen, vom Tipper eingeben lassen,
//   danach der API melden (POST /api/v1/posconnector/uebergeben)
// - alles andere: unverändert an den Tipper durchreichen (auch ohne WLAN)
// Gibt true zurück, wenn alles eingegeben wurde.
bool connector_verarbeiten(const char *code);

// Ergebnis des letzten Vorgangs als JSON für die Web-Oberfläche
String connector_letzter_vorgang();
