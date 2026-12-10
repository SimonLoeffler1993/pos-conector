#pragma once
// Tastaturbelegungen DE (QWERTZ) und US für HID-Keycodes, nur Zeichen aus druckbarem ASCII.
// Der Leser übersetzt damit die Tastendrücke des Handscanners in Zeichen, der Tipper umgekehrt
// die Zeichen in Tastendrücke für die Fremdkasse. Tottasten (^ ´ `) fehlen bewusst: sie ergeben erst
// mit der nächsten Taste ein Zeichen und würden Codes verfälschen.
#include <stdint.h>
#include <stddef.h>

// Modifier im HID-Report (Byte 0)
#define TASTE_SHIFT 0x02  // linke Umschalttaste
#define TASTE_ALTGR 0x40  // rechte Alt-Taste (AltGr)

#define TASTE_ENTER 0x28
#define TASTE_TAB   0x2B

struct Taste {
    char    zeichen;
    uint8_t keycode;
    uint8_t modifier;
};

// Buchstaben, Ziffern und Leerzeichen sind (bis auf y/z) in beiden Belegungen gleich
#define TASTEN_GEMEINSAM(Y, Z)                                                                 \
    {'a', 0x04, 0}, {'b', 0x05, 0}, {'c', 0x06, 0}, {'d', 0x07, 0}, {'e', 0x08, 0},             \
    {'f', 0x09, 0}, {'g', 0x0A, 0}, {'h', 0x0B, 0}, {'i', 0x0C, 0}, {'j', 0x0D, 0},             \
    {'k', 0x0E, 0}, {'l', 0x0F, 0}, {'m', 0x10, 0}, {'n', 0x11, 0}, {'o', 0x12, 0},             \
    {'p', 0x13, 0}, {'q', 0x14, 0}, {'r', 0x15, 0}, {'s', 0x16, 0}, {'t', 0x17, 0},             \
    {'u', 0x18, 0}, {'v', 0x19, 0}, {'w', 0x1A, 0}, {'x', 0x1B, 0}, {'y', Y, 0}, {'z', Z, 0},   \
    {'A', 0x04, TASTE_SHIFT}, {'B', 0x05, TASTE_SHIFT}, {'C', 0x06, TASTE_SHIFT},               \
    {'D', 0x07, TASTE_SHIFT}, {'E', 0x08, TASTE_SHIFT}, {'F', 0x09, TASTE_SHIFT},               \
    {'G', 0x0A, TASTE_SHIFT}, {'H', 0x0B, TASTE_SHIFT}, {'I', 0x0C, TASTE_SHIFT},               \
    {'J', 0x0D, TASTE_SHIFT}, {'K', 0x0E, TASTE_SHIFT}, {'L', 0x0F, TASTE_SHIFT},               \
    {'M', 0x10, TASTE_SHIFT}, {'N', 0x11, TASTE_SHIFT}, {'O', 0x12, TASTE_SHIFT},               \
    {'P', 0x13, TASTE_SHIFT}, {'Q', 0x14, TASTE_SHIFT}, {'R', 0x15, TASTE_SHIFT},               \
    {'S', 0x16, TASTE_SHIFT}, {'T', 0x17, TASTE_SHIFT}, {'U', 0x18, TASTE_SHIFT},               \
    {'V', 0x19, TASTE_SHIFT}, {'W', 0x1A, TASTE_SHIFT}, {'X', 0x1B, TASTE_SHIFT},               \
    {'Y', Y, TASTE_SHIFT}, {'Z', Z, TASTE_SHIFT},                                               \
    {'1', 0x1E, 0}, {'2', 0x1F, 0}, {'3', 0x20, 0}, {'4', 0x21, 0}, {'5', 0x22, 0},             \
    {'6', 0x23, 0}, {'7', 0x24, 0}, {'8', 0x25, 0}, {'9', 0x26, 0}, {'0', 0x27, 0},             \
    {' ', 0x2C, 0}

static const Taste TASTEN_DE[] = {
    TASTEN_GEMEINSAM(0x1D, 0x1C),
    {'!', 0x1E, TASTE_SHIFT}, {'"', 0x1F, TASTE_SHIFT}, {'$', 0x21, TASTE_SHIFT},
    {'%', 0x22, TASTE_SHIFT}, {'&', 0x23, TASTE_SHIFT}, {'/', 0x24, TASTE_SHIFT},
    {'(', 0x25, TASTE_SHIFT}, {')', 0x26, TASTE_SHIFT}, {'=', 0x27, TASTE_SHIFT},
    {'{', 0x24, TASTE_ALTGR}, {'[', 0x25, TASTE_ALTGR}, {']', 0x26, TASTE_ALTGR},
    {'}', 0x27, TASTE_ALTGR}, {'@', 0x14, TASTE_ALTGR},
    {'?', 0x2D, TASTE_SHIFT}, {'\\', 0x2D, TASTE_ALTGR},
    {'+', 0x30, 0}, {'*', 0x30, TASTE_SHIFT}, {'~', 0x30, TASTE_ALTGR},
    {'#', 0x32, 0}, {'\'', 0x32, TASTE_SHIFT},
    {',', 0x36, 0}, {';', 0x36, TASTE_SHIFT},
    {'.', 0x37, 0}, {':', 0x37, TASTE_SHIFT},
    {'-', 0x38, 0}, {'_', 0x38, TASTE_SHIFT},
    {'<', 0x64, 0}, {'>', 0x64, TASTE_SHIFT}, {'|', 0x64, TASTE_ALTGR},
};

static const Taste TASTEN_US[] = {
    TASTEN_GEMEINSAM(0x1C, 0x1D),
    {'!', 0x1E, TASTE_SHIFT}, {'@', 0x1F, TASTE_SHIFT}, {'#', 0x20, TASTE_SHIFT},
    {'$', 0x21, TASTE_SHIFT}, {'%', 0x22, TASTE_SHIFT}, {'^', 0x23, TASTE_SHIFT},
    {'&', 0x24, TASTE_SHIFT}, {'*', 0x25, TASTE_SHIFT}, {'(', 0x26, TASTE_SHIFT},
    {')', 0x27, TASTE_SHIFT},
    {'-', 0x2D, 0}, {'_', 0x2D, TASTE_SHIFT}, {'=', 0x2E, 0}, {'+', 0x2E, TASTE_SHIFT},
    {'[', 0x2F, 0}, {'{', 0x2F, TASTE_SHIFT}, {']', 0x30, 0}, {'}', 0x30, TASTE_SHIFT},
    {'\\', 0x31, 0}, {'|', 0x31, TASTE_SHIFT}, {';', 0x33, 0}, {':', 0x33, TASTE_SHIFT},
    {'\'', 0x34, 0}, {'"', 0x34, TASTE_SHIFT}, {'`', 0x35, 0}, {'~', 0x35, TASTE_SHIFT},
    {',', 0x36, 0}, {'<', 0x36, TASTE_SHIFT}, {'.', 0x37, 0}, {'>', 0x37, TASTE_SHIFT},
    {'/', 0x38, 0}, {'?', 0x38, TASTE_SHIFT},
};

#undef TASTEN_GEMEINSAM

struct Belegung {
    const Taste *tasten;
    size_t       anzahl;
};

inline Belegung belegung(bool deutsch) {
    if (deutsch) return {TASTEN_DE, sizeof(TASTEN_DE) / sizeof(TASTEN_DE[0])};
    return {TASTEN_US, sizeof(TASTEN_US) / sizeof(TASTEN_US[0])};
}

// Tipper: Taste zu einem Zeichen, nullptr wenn es in der Belegung nicht vorkommt
inline const Taste *taste_fuer_zeichen(bool deutsch, char zeichen) {
    Belegung b = belegung(deutsch);
    for (size_t i = 0; i < b.anzahl; i++) {
        if (b.tasten[i].zeichen == zeichen) return &b.tasten[i];
    }
    return nullptr;
}

// Leser: Zeichen zu einem Tastendruck, 0 wenn unbekannt.
// Nur Umschalt- und AltGr zählen, die Seite der Umschalttaste (links/rechts) ist egal.
inline char zeichen_fuer_taste(bool deutsch, uint8_t keycode, uint8_t modifier) {
    // ISO-Tastaturen melden # und ' teils als 0x31 statt 0x32
    if (deutsch && keycode == 0x31) keycode = 0x32;
    uint8_t mod = 0;
    if (modifier & 0x22) mod |= TASTE_SHIFT;
    if (modifier & TASTE_ALTGR) mod |= TASTE_ALTGR;
    Belegung b = belegung(deutsch);
    for (size_t i = 0; i < b.anzahl; i++) {
        if (b.tasten[i].keycode == keycode && b.tasten[i].modifier == mod) return b.tasten[i].zeichen;
    }
    return 0;
}
