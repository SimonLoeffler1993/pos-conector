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
// Codes enthalten nur druckbares ASCII (0x20–0x7E). Zeilen, die nicht so aussehen, ignoriert der Tipper
// (kein Tippen bei Störungen auf der Leitung).

#define UART_BAUD     115200
#define UART_PIN_TX   17
#define UART_PIN_RX   18
#define UART_MAX_ZEILE 300

#define PING_INTERVALL_MS   2000
// So lange ohne Ping hält der Tipper den Leser für getrennt
#define PING_VERLOREN_MS    6000
