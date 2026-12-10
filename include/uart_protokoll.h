#pragma once
// UART zwischen Leser und Tipper. Verkabelung über Kreuz: TX des einen an RX des anderen, dazu GND.
// Textzeilen "<Befehl> <nr>[ <nutzlast>]\n", nr = fortlaufende Nummer des Lesers.
// Der Tipper antwortet auf jede gültige Zeile mit "OK <nr>[ <zusatz>]" oder "FEHLER <nr> <grund>".
//
//   P <nr>                Ping (alle 2 s). Antwort: OK <nr> usb=1|0 konfig=1|0
//                         usb    = von der Fremdkasse als Tastatur angenommen
//                         konfig = seit dem Start eine Konfiguration erhalten, sonst schickt der Leser sie
//   K <nr> <schluessel=wert;...>   Konfiguration: layout=de|us;zeichen_ms=<n>;code_ms=<n>;ende=enter|tab|keins
//   T <nr> <code>         Code tippen, danach die Endtaste. OK erst, wenn er fertig getippt ist.
//
// Firmware-Update des Tippers (OTA in den freien App-Slot, die Verkabelung bleibt dieselbe):
//   U <nr> <groesse> <md5>  Update beginnen (md5 = 32 Hex-Zeichen des Images). Danach lehnt der Tipper T ab.
//   D <nr> <offset> <b64>   Block mit bis zu UPDATE_BLOCK Byte, Base64. Nur offset = bisher geschrieben wird
//                           geschrieben; ein schon geschriebener Block (verlorenes OK) wird wieder mit OK
//                           bestätigt, sonst FEHLER <nr> offset <ist>.
//   E <nr>                  Update abschließen (MD5-Prüfung). Nach OK startet der Tipper neu.
//   A <nr>                  Update abbrechen.
// Eine neue Version gilt erst als gültig, wenn sie den ersten Ping beantwortet hat. Kommt binnen
// UPDATE_PRUEFFRIST_MS keiner, startet der Tipper wieder mit der vorherigen Version (Rollback).
// Der Ping meldet zusätzlich update=1, solange ein Update läuft.
//
// Codes enthalten nur druckbares ASCII (0x20–0x7E). Zeilen, die nicht so aussehen, ignoriert der Tipper
// (kein Tippen bei Störungen auf der Leitung).

#define UART_BAUD     115200
#define UART_PIN_TX   17
#define UART_PIN_RX   18
#define UART_MAX_ZEILE 300

// Rohbytes je D-Zeile: 192 Byte = 256 Zeichen Base64, passt mit Kopf in UART_MAX_ZEILE
#define UPDATE_BLOCK          192
#define UPDATE_PRUEFFRIST_MS  60000
// Kennung "POSCONNECTOR-TIPPER-FW" im Tipper-Image; der Leser nimmt nur Dateien an, die sie enthalten.
// In zwei Hälften, damit der Leser sie zur Laufzeit zusammensetzt und seine eigene Firmware sie nicht enthält.
#define TIPPER_KENNUNG_A      "POSCONNECTOR-"
#define TIPPER_KENNUNG_B      "TIPPER-FW"

#define PING_INTERVALL_MS   2000
// So lange ohne Ping hält der Tipper den Leser für getrennt
#define PING_VERLOREN_MS    6000
