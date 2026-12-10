#pragma once
#include <stdint.h>

void led_init();
void led_farbe(uint8_t r, uint8_t g, uint8_t b);
// Kurz aufleuchten (z.B. nach jedem getippten Code), danach wieder die Grundfarbe
void led_blitz(uint8_t r, uint8_t g, uint8_t b);
void led_update();
