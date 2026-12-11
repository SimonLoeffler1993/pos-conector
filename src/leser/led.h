#pragma once
#include <Arduino.h>

void led_init();
void led_set_color(uint8_t r, uint8_t g, uint8_t b);
void led_off();
void led_update();
void led_blink_red_twice_start();
void led_blink_blue_twice_slow_start();
void led_blink_orange_twice_start(); 
void led_blink_purple_twice_start();  // API nicht erreichbar (Healthcheck)
void led_blink_white_twice_start();   // OTA-Update läuft
void led_blink_yellow_twice_start();  // Tipper fehlt oder nicht an der Kasse angenommen
void led_blink_cyan_twice_start();    // nicht im Center registriert
void led_blink_green_twice_start();
void led_blink_red_twice_start_fast();
bool led_blink_done();