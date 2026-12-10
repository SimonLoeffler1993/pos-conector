#include "led.h"
#include <Arduino.h>
#include <FastLED.h>

#define LED_PIN 48

static CRGB     led[1];
static CRGB     grundfarbe = CRGB::Black;
static uint32_t blitz_bis  = 0;

void led_init() {
    FastLED.addLeds<WS2812, LED_PIN, GRB>(led, 1);
    FastLED.setBrightness(50);
}

void led_farbe(uint8_t r, uint8_t g, uint8_t b) {
    CRGB neu(r, g, b);
    if (neu == grundfarbe) return;
    grundfarbe = neu;
    if (!blitz_bis) {
        led[0] = grundfarbe;
        FastLED.show();
    }
}

void led_blitz(uint8_t r, uint8_t g, uint8_t b) {
    led[0] = CRGB(r, g, b);
    FastLED.show();
    blitz_bis = millis() + 120;
    if (!blitz_bis) blitz_bis = 1;
}

void led_update() {
    if (blitz_bis && (int32_t)(millis() - blitz_bis) >= 0) {
        blitz_bis = 0;
        led[0] = grundfarbe;
        FastLED.show();
    }
}
