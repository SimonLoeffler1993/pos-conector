# POS-Connector

Mit dem POS-Connector lassen sich Skiservice-Aufträge und Saisonverleihe aus der Skiservice-App an einer **fremden Kasse** abkassieren. Er besteht aus zwei ESP32-S3 N16R8 zwischen Handscanner und Kasse.

```
Handscanner ──USB──▶ ESP „Leser“ ──UART──▶ ESP „Tipper“ ──USB (Tastatur)──▶ Fremdkasse
                        │
                        └──WLAN──▶ Skiservice-API
```

- **Leser:** Der Handscanner hängt am nativen USB-Port des Lesers (USB-Host). Scannt man ein Etikett der Skiservice-App, fragt der Leser die API nach allen Positionen des Auftrags bzw. Verleihs samt ihren Artikelnummern in der Fremdkasse.
- **Tipper:** Er meldet sich an der Fremdkasse als USB-Tastatur und gibt jede Artikelnummer ein wie ein Handscanner, also Code und danach Enter.
- **Andere Codes**, etwa die EAN eines Verkaufsartikels, reicht der Leser unverändert durch. Das geht auch ohne WLAN, der Scanner bleibt also für alles nutzbar.

Zwei Chips braucht es, weil der ESP32-S3 nur einen USB-OTG-Port hat: Der Leser braucht ihn als Host, der Tipper als Gerät.

## Einrichtung in der Skiservice-App

1. **Artikelnummern eintragen.** Im Center unter Verwalten → Preise das Feld „Artikelnummer Fremdkasse“ ausfüllen:
   - bei jeder Skiservice-Leistung, auch bei der Bindungs-Leistung, sie gilt für jeden beauftragten Bindungscheck;
   - bei jedem Saisonverleihpreis.

   Erlaubt sind Ziffern, Buchstaben ohne Umlaute und Zeichen, aber keine Leerzeichen.

   Jeder Ski ist fest mit der beim Anlegen gewählten Leistung verknüpft (eine Leistung, viele Ski), ein Bindungscheck mit der damals gültigen Bindungs-Leistung. Umbenennen einer Leistung ändert die Zuordnung also nicht. Ski aus der Zeit vor dieser Verknüpfung wurden einmalig über ihren Namen zugeordnet; wo das nicht eindeutig ging, zeigt der Bearbeiten-Dialog des Ski „Keine Leistung zugeordnet“ und man wählt sie dort aus.
2. **Geräteschlüssel anlegen.** Unter Verwalten → Geräte einen Schlüssel mit dem Bereich **POS-Connector** anlegen. Ein Hardware-Scanner-Schlüssel reicht nicht, weil der Connector Vorgänge bezahlt setzen kann.
3. **Optional einstellen.** Unter Verwalten → Einstellungen → Fremdkasse (POS-Connector):
   - **Ersatz-Artikelnummer:** gilt für Positionen ohne eigene Nummer. Ist sie leer, wird ein Vorgang mit nicht zugeordneten Positionen gar nicht eingegeben.
   - **Sperre bei erneutem Scan** (Standard 30 s): Ein zweiter Scan desselben Vorgangs innerhalb dieser Zeit wird nicht noch einmal eingegeben.

## Ablauf eines Scans

1. Der Leser schickt den Code an `POST /api/v1/posconnector/aufloesen`.
2. Die API antwortet mit den Positionen des **ganzen** Auftrags bzw. Verleihs. Gleiche Artikelnummern sind dabei zu einer Menge zusammengefasst.
3. **Gründe, warum nichts eingegeben wird** (die LED blinkt dann schnell rot, den Grund zeigt die Web-Oberfläche unter „Letzter Vorgang“):
   - Der Vorgang ist schon bezahlt oder steht auf einer Quittung.
   - Eine Position hat keine Artikelnummer.
   - Der Vorgang wurde gerade schon eingegeben (Sperre).
4. Der Tipper gibt alle Codes ein. Je nach Einstellung wird eine Menge von 3 als dreimal derselbe Code eingegeben oder als `3*4711`.
5. Danach meldet der Leser `POST /api/v1/posconnector/uebergeben`. Was die App dann vermerkt, stellt man in der Web-Oberfläche des Lesers ein:

| Einstellung | Wirkung in der Skiservice-App |
|---|---|
| Nichts vermerken | keine |
| Nur im Verlauf vermerken (Standard) | Ereignis „An Fremdkasse übergeben“ |
| Als abgeholt markieren | zusätzlich abgeholt (Verleih: unterwegs) |
| Als bezahlt und abgeholt markieren | zusätzlich bezahlt, ohne Quittung |

**Grenzen:**
- Die Fremdkasse rechnet mit **ihren eigenen** Artikelpreisen. Manuell geänderte Preise und Auftragsrabatte aus der Skiservice-App kommen dort nicht an.
- „Bezahlt“ gilt, sobald alles eingegeben ist, auch wenn der Bon in der Kasse danach noch abgebrochen wird.

## Verkabelung

| Leser | Tipper |
|---|---|
| GPIO17 (TX) | GPIO18 (RX) |
| GPIO18 (RX) | GPIO17 (TX) |
| GND | GND |

- **Leser:** Der Handscanner kommt an die native USB-Buchse (OTG). Für Funk-Dongles muss am DevKit die USB-OTG-Lötbrücke geschlossen sein, damit 5 V anliegen. Der Handscanner muss auf **deutsches** Tastaturlayout eingestellt sein.
- **Tipper:** Seine native USB-Buchse (OTG) geht an die Fremdkasse. Darüber wird er auch versorgt.
- Den Leser versorgt man über seine COM-Buchse, z.B. mit einem USB-Netzteil.
- Die COM-Buchsen (UART-Chip) dienen zum Flashen und für das serielle Log. Nie beide Buchsen eines ESP gleichzeitig an einen PC anschließen.

## LED

| Leser | Bedeutung |
|---|---|
| weiß blinkend | Firmware-Upload läuft |
| rot blinkend | kein Handscanner |
| gelb blinkend | Tipper antwortet nicht oder ist von der Kasse nicht angenommen |
| blau blinkend | Einrichtungsmodus (Access Point) |
| grün blinkend | kein WLAN |
| orange blinkend | keine Server-Adresse |
| lila blinkend | API nicht erreichbar |
| dauerhaft grün | bereit |
| nach einem Scan 2× grün / schnell rot | eingegeben / nicht eingegeben |

| Tipper | Bedeutung |
|---|---|
| grün | bereit |
| orange | von der Kasse nicht als Tastatur angenommen |
| lila | kein Ping vom Leser (UART-Kabel?) |
| kurz weiß / rot | Code getippt / Fehler |

## Web-Oberfläche des Lesers

Ohne WLAN-Daten öffnet der Leser den Access Point `PosConnector-Config` (Passwort `12345678`), die Oberfläche liegt dann unter `http://192.168.4.1`. Ist das WLAN beim Start nur nicht erreichbar, versucht er es weiter und öffnet zusätzlich den Access Point.

Die Oberfläche zeigt:
- Status: Handscanner, Tipper, WLAN, API, Firmware
- den letzten Vorgang mit Positionen und fehlenden Artikelnummern
- die Einstellungen:
  - Fremdkasse: Rückmeldung, Tastaturlayout der Kasse (DE/US), Pausen, Endtaste, Menge, Start-/Endcode
  - Skiservice-App: Server-Adresse, Name, Geräteschlüssel
  - WLAN

Unter „Testen, Update, Zurücksetzen“:
- **Code verarbeiten** wie gescannt. Der Code wird wirklich in der Kasse eingegeben.
- **Firmware und Web-Oberfläche hochladen** (OTA).
- **Alles zurücksetzen.**

## Entwicklung

```bash
pio run -e leser                 # bauen
pio run -e leser -t upload       # flashen (COM-Port)
pio run -e leser -t uploadfs     # Web-Oberfläche aus data/ (nach Änderungen an data/index.html)
pio run -e tipper -t upload
pio device monitor               # serielles Log, 115200 Baud
```

**Aufbau:**
- `include/uart_protokoll.h`: UART-Protokoll zwischen Leser und Tipper.
- `include/tastenbelegung.h`: Tastaturbelegungen DE/US. Der Leser übersetzt damit Tastendrücke in Zeichen, der Tipper Zeichen in Tastendrücke.
- `src/leser/`:
  - `scanner.cpp`: USB-Host-HID, aus dem `scanner_project`
  - `connector.cpp`: Auflösen, Tippen, Rückmeldung
  - `verbindung.cpp`: UART
  - `wlan.cpp`: Web-Server
  - `health.cpp`: Meldung an die API alle 30 s
- `src/tipper/`:
  - `tastatur.cpp`: TinyUSB-Tastatur
  - `main.cpp`: UART-Befehle

**Releases:** Bei jedem Push auf `main`/`master` baut der GitHub-Workflow beide Firmwares und legt ein Release an (`tools/release.py`):
- `leser_vollstaendig.bin` und `tipper_vollstaendig.bin` für die Neuinstallation ab `0x0`
- die Einzelteile für Updates
