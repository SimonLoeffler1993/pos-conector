#pragma once
#include <Arduino.h>

// Aus dem Center gesendete Vorgänge: ein eigener Task wartet per Long-Poll auf POST /api/v1/posconnector/warten,
// loop() gibt sie wie einen Scan ein, danach meldet der Task das Ergebnis (POST /api/v1/posconnector/ergebnis).
// Wiederholt wird nur die Ergebnis-Meldung, nie das Eingeben.
struct Fernauftrag {
    char     id[41];
    // Wie vom Etikett gescannt, z.B. "/skiservice/anzeigen/12"
    char     code[128];
    uint32_t zeit_ms;
};

void fernauftrag_init();
// In loop(): true, wenn ein Vorgang wartet. Danach muss fernauftrag_fertig() folgen
bool fernauftrag_holen(Fernauftrag &auftrag);
// Zu alt zum Eingeben: an der Kasse rechnet niemand mehr damit
bool fernauftrag_veraltet(const Fernauftrag &auftrag);
void fernauftrag_fertig(const Fernauftrag &auftrag, bool ok, const String &meldung);
