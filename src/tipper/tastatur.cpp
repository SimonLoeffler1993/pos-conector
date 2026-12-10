#include "tastatur.h"
#include <USB.h>
#include <USBHIDKeyboard.h>
#include "tastenbelegung.h"

static USBHIDKeyboard tastatur;
static volatile bool usb_eingerichtet = false;
static volatile bool usb_ruht         = false;

static void usb_ereignis(void *, esp_event_base_t basis, int32_t id, void *) {
    if (basis != ARDUINO_USB_EVENTS) return;
    switch (id) {
        case ARDUINO_USB_STARTED_EVENT: usb_eingerichtet = true;  usb_ruht = false; break;
        case ARDUINO_USB_STOPPED_EVENT: usb_eingerichtet = false; break;
        case ARDUINO_USB_SUSPEND_EVENT: usb_ruht = true;  break;
        case ARDUINO_USB_RESUME_EVENT:  usb_ruht = false; break;
        default: break;
    }
}

void tastatur_init() {
    USB.onEvent(usb_ereignis);
    USB.manufacturerName("Skiservice");
    USB.productName("POS-Connector");
    tastatur.begin();
    USB.begin();
}

bool tastatur_bereit() {
    return usb_eingerichtet && !usb_ruht;
}

static void taste(uint8_t keycode, uint8_t modifier, uint16_t pause_ms) {
    KeyReport bericht = {};
    // Erst nur den Modifier, manche Kassen verpassen ihn sonst beim ersten Zeichen
    if (modifier) {
        bericht.modifiers = modifier;
        tastatur.sendReport(&bericht);
        delay(pause_ms);
    }
    bericht.keys[0] = keycode;
    tastatur.sendReport(&bericht);
    delay(pause_ms);
    // Loslassen, sonst würden zwei gleiche Zeichen hintereinander als ein Tastendruck gelten
    bericht.keys[0] = 0;
    tastatur.sendReport(&bericht);
    if (modifier) {
        delay(pause_ms);
        bericht.modifiers = 0;
        tastatur.sendReport(&bericht);
    }
    delay(pause_ms);
}

bool tastatur_tippen(const String &code, const TippEinstellungen &e, String &fehler) {
    if (!tastatur_bereit()) {
        fehler = "kasse_nicht_verbunden";
        return false;
    }
    // Erst alles prüfen: ein halb getippter Code wäre in der Kasse schlimmer als keiner
    for (size_t i = 0; i < code.length(); i++) {
        if (!taste_fuer_zeichen(e.deutsch, code[i])) {
            fehler = String("zeichen_unbekannt ") + code[i];
            return false;
        }
    }
    uint16_t pause = max<uint16_t>(e.zeichen_ms, 2);
    for (size_t i = 0; i < code.length(); i++) {
        const Taste *t = taste_fuer_zeichen(e.deutsch, code[i]);
        taste(t->keycode, t->modifier, pause);
    }
    if (e.ende == ENDE_ENTER) taste(TASTE_ENTER, 0, pause);
    else if (e.ende == ENDE_TAB) taste(TASTE_TAB, 0, pause);
    delay(e.code_ms);
    return true;
}
