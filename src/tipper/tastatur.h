#pragma once
#include <Arduino.h>

enum Endtaste { ENDE_ENTER, ENDE_TAB, ENDE_KEINS };

struct TippEinstellungen {
    bool     deutsch     = true;   // Tastaturlayout der Fremdkasse
    uint16_t zeichen_ms  = 8;      // Pause nach jedem Tastendruck bzw. Loslassen
    uint16_t code_ms     = 50;     // Pause nach jedem Code (nach der Endtaste)
    Endtaste ende        = ENDE_ENTER;
};

void tastatur_init();
// Von der Fremdkasse als Tastatur angenommen (USB eingerichtet und nicht im Ruhezustand)
bool tastatur_bereit();
// Tippt den Code samt Endtaste. Gibt false zurück und den Grund in fehler, wenn ein Zeichen
// in der Belegung fehlt (dann wird gar nichts getippt) oder die Kasse nicht verbunden ist.
bool tastatur_tippen(const String &code, const TippEinstellungen &e, String &fehler);
