# POS-Connector

Mit dem POS-Connector lassen sich Skiservice-Aufträge und Saisonverleihe aus der Skiservice-App an einer **fremden Kasse** abkassieren. Er besteht aus zwei ESP32-S3 N16R8 zwischen Handscanner und Kasse.

```
Handscanner ──USB──▶ ESP „Leser“ ──UART──▶ ESP „Tipper“ ──USB (Tastatur)──▶ Fremdkasse
                        │
                        └──WLAN──▶ Skiservice-API
```

- **Leser:** Der Handscanner hängt am nativen USB-Port des Lesers (USB-Host). Scannt man ein Etikett der Skiservice-App, fragt der Leser die API nach allen Positionen des Auftrags bzw. Verleihs samt ihren Artikelnummern in der Fremdkasse.
- **Tipper:** Er meldet sich an der Fremdkasse als USB-Tastatur und gibt jede Artikelnummer ein wie ein Handscanner, also Code und danach Enter.
- **Direkt aus dem Center:** Aufträge und Verleihe lassen sich auch ohne Scannen an die Fremdkasse senden, siehe „Aus dem Center senden“. Ein Handscanner ist dann gar nicht nötig.
- **Andere Codes**, etwa die EAN eines Verkaufsartikels, reicht der Leser unverändert durch. Das geht auch ohne WLAN, der Scanner bleibt also für alles nutzbar.

Zwei Chips braucht es, weil der ESP32-S3 nur einen USB-OTG-Port hat: Der Leser braucht ihn als Host, der Tipper als Gerät.

## Installation mit dem Webflasher

Am einfachsten im Browser (Chrome oder Edge am Computer): **https://simonloeffler1993.github.io/pos-conector/**

1. Gerät wählen: **Leser** oder **Tipper**. Jeder ESP wird einzeln über seinen **COM-Port** (UART) verbunden, nicht über den nativen USB-Port. Wird er nicht erkannt, beim Verbinden den BOOT-Taster gedrückt halten.
2. **Neuinstallation** löscht alles. Beim Leser kann man WLAN, Server-Adresse, Name und Geräteschlüssel gleich mitgeben. Ohne WLAN öffnet er danach das WLAN `PosConnector-Config` (Passwort `12345678`, Einrichtung unter `http://192.168.4.1`).
3. **Update** ersetzt nur die Firmware, beim Leser auch die Web-Oberfläche. Einstellungen und Registrierung bleiben erhalten.
4. Der Webflasher zeigt die **Chip-ID**. Mit ihr wird der Leser im Center registriert (siehe unten). Nach einer Neuinstallation ist auch die Registrierung weg: im Center aufheben und neu registrieren.

Das Center öffnet den Webflasher mit vorbelegter Server-Adresse über den Link „Webflasher“ in der Karte POS-Connectoren. Später aktualisiert sich der Connector über das Center selbst, siehe „Firmware über das Center aktualisieren“.

## Einrichtung in der Skiservice-App

1. **Artikelnummern eintragen.** Im Center unter Verwalten → Preise das Feld „Artikelnummer Fremdkasse“ ausfüllen:
   - bei jeder Skiservice-Leistung, auch bei der Bindungs-Leistung, sie gilt für jeden beauftragten Bindungscheck;
   - bei jedem Saisonverleihpreis.

   Erlaubt sind Ziffern, Buchstaben ohne Umlaute und Zeichen, aber keine Leerzeichen.

   Jeder Ski ist fest mit der beim Anlegen gewählten Leistung verknüpft (eine Leistung, viele Ski), ein Bindungscheck mit der damals gültigen Bindungs-Leistung. Umbenennen einer Leistung ändert die Zuordnung also nicht. Ski aus der Zeit vor dieser Verknüpfung wurden einmalig über ihren Namen zugeordnet; wo das nicht eindeutig ging, zeigt der Bearbeiten-Dialog des Ski „Keine Leistung zugeordnet“ und man wählt sie dort aus.
2. **Geräteschlüssel anlegen.** Unter Verwalten → Geräte einen Schlüssel mit dem Bereich **POS-Connector** anlegen. Ein Hardware-Scanner-Schlüssel reicht nicht, weil der Connector Vorgänge bezahlt setzen kann.
3. **Connector registrieren (Pflicht).** Der Connector tippt in die Fremdkasse und kann Vorgänge bezahlt setzen. Deshalb löst er Etiketten erst auf, wenn er im Center registriert ist, **immer, auch während der Übergangszeit ohne Schlüsselpflicht.** Den eingeschalteten Leser zeigt das Center unter Verwalten → Hardware-Geräte → POS-Connectoren als „nicht registriert“, spätestens nach 30 s.
   - **Ein Handscanner ist dafür nicht nötig**, er kann später angeschlossen werden.
   - Ist der Knopf „Registrieren“ grau, steht der Grund darunter. Meldet der Leser keine Chip-ID, läuft darauf noch ältere Firmware: zuerst `leser_firmware.bin` und `leser_littlefs.bin` über seine Web-Oberfläche hochladen oder mit dem Webflasher ein Update machen.
   - Die **Chip-ID** dort mit der in der Web-Oberfläche des Lesers vergleichen, dann „Registrieren“.
   - Mit seiner nächsten Meldung bekommt der Leser einmalig ein eigenes Token und speichert es. Das Token geht nur an dieselbe Absender-Adresse, höchstens 10 Minuten lang.
   - Danach zeigt das Center „registriert“, die LED hört auf, türkis zu blinken.
   - Unter „Verwalten“ kann man ihn dort sperren oder die **Registrierung aufheben**, auch wenn er nicht verbunden ist. Danach verwirft der Leser sein Token und muss neu registriert werden.
   - Nicht mehr erreichbare Connectoren lassen sich **löschen**, auch wenn sie nie registriert waren.
   - „Alles zurücksetzen“ löscht das Token ebenfalls.
4. **Optional einstellen.** Unter Verwalten → Einstellungen → Fremdkasse (POS-Connector):
   - **Ersatz-Artikelnummer:** gilt für Positionen ohne eigene Nummer. Ist sie leer, wird ein Vorgang mit nicht zugeordneten Positionen gar nicht eingegeben.
   - **Sperre bei erneutem Scan** (Standard 30 s): Ein zweiter Scan desselben Vorgangs innerhalb dieser Zeit wird nicht noch einmal eingegeben.

## Ablauf eines Scans

1. Der Leser schickt den Code an `POST /api/v1/posconnector/aufloesen`.
2. Die API antwortet mit den Positionen des **ganzen** Auftrags bzw. Verleihs. Gleiche Artikelnummern sind dabei zu einer Menge zusammengefasst.
3. **Gründe, warum nichts eingegeben wird** (die LED blinkt dann schnell rot, den Grund zeigt die Web-Oberfläche unter „Letzter Vorgang“):
   - Der Vorgang ist schon bezahlt oder steht auf einer Quittung.
   - Keine einzige Position hat eine Artikelnummer.
   - Der Vorgang wurde gerade schon eingegeben (Sperre).
4. Der Tipper gibt alle Codes ein. **Positionen ohne Artikelnummer werden übersprungen**: Die Web-Oberfläche zeigt sie als Hinweis, und der Leser schickt sie bei der Rückmeldung mit, sodass sie im Verlauf des Vorgangs stehen. Je nach Einstellung wird eine Menge von 3 als dreimal derselbe Code eingegeben oder als `3*4711`.
5. Danach meldet der Leser `POST /api/v1/posconnector/uebergeben`. Was die App dann vermerkt, stellt man je Connector **im Center** (Verwalten → Hardware-Geräte → POS-Connectoren, „Nach dem Scannen“) **oder in der Web-Oberfläche des Lesers** ein. Beide zeigen denselben Wert, es gilt die letzte Änderung. Eine Änderung im Center wirkt sofort, der Leser zeigt sie nach spätestens 30 s:

| Einstellung | Wirkung in der Skiservice-App |
|---|---|
| Nichts vermerken | keine |
| Nur im Verlauf vermerken (Standard) | Ereignis „An Fremdkasse übergeben“ |
| Als abgeholt markieren | zusätzlich abgeholt (Verleih: unterwegs) |
| Als bezahlt und abgeholt markieren | zusätzlich bezahlt, ohne Quittung |

**Grenzen:**
- Die Fremdkasse rechnet mit **ihren eigenen** Artikelpreisen. Manuell geänderte Preise und Auftragsrabatte aus der Skiservice-App kommen dort nicht an.
- „Bezahlt“ gilt, sobald alles eingegeben ist, auch wenn der Bon in der Kasse danach noch abgebrochen wird. Das gilt auch, wenn Positionen ohne Artikelnummer übersprungen wurden: Die kassiert die Fremdkasse nicht.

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

## Aus dem Center senden

Im Center steht bei Aufträgen und Verleihen (Detailseite und Liste) der Knopf „An Fremdkasse senden“. Nötig ist das Recht „Kasse bedienen“ und ein registrierter, verbundener Connector. Der Dialog zeigt vorher, welche Artikelnummern eingegeben werden. **Getippt wird dort, wo an der Fremdkasse gerade der Cursor steht**, also vorher das richtige Eingabefeld öffnen.

- Der Leser fragt dauernd bei `POST /api/v1/posconnector/warten` nach (die API antwortet, sobald etwas da ist, sonst nach 20 s leer). Danach läuft alles wie beim Scan: auflösen, Sperre, eingeben, Vermerk. Das Ergebnis geht mit `POST /api/v1/posconnector/ergebnis` zurück und erscheint im Dialog.
- **Nie doppelt, nie verspätet:** Ein Vorgang wird höchstens einmal ausgeliefert. Holt der Leser ihn nicht innerhalb von 10 s ab, verfällt er. Fehlt die Rückmeldung, zeigt das Center „Ergebnis unbekannt“, dann an der Kasse nachsehen.

**Betrieb ohne Handscanner:** Je Connector einstellbar, im Center (Verwalten → Hardware-Geräte, Menü „Verwalten“) oder in der Web-Oberfläche des Lesers, es gilt die letzte Änderung. Der fehlende Scanner gilt dann nicht mehr als Fehler: Die LED leuchtet grün statt rot zu blinken, `/health` meldet ok. Ein angesteckter Scanner funktioniert trotzdem. Leser und Tipper braucht es weiterhin beide.

## LED

Treffen mehrere Zustände zu, zeigt der Leser den obersten aus der Tabelle.

| Leser | Bedeutung |
|---|---|
| weiß blinkend | Firmware-Update, Firmware-Upload oder Tipper-Update läuft |
| gelb blinkend | Tipper antwortet nicht oder ist von der Kasse nicht angenommen |
| blau blinkend | Einrichtungsmodus (Access Point) |
| grün blinkend | kein WLAN |
| orange blinkend | keine Server-Adresse |
| lila blinkend | API nicht erreichbar |
| türkis blinkend | nicht im Center registriert (oder gesperrt): Etiketten werden nicht aufgelöst |
| rot blinkend | kein Handscanner, sonst ist alles bereit (nicht im Betrieb ohne Handscanner) |
| dauerhaft grün | bereit |
| nach einem Scan oder einem Vorgang aus dem Center 2× grün / schnell rot | eingegeben / nicht eingegeben |

| Tipper | Bedeutung |
|---|---|
| grün | bereit |
| orange | von der Kasse nicht als Tastatur angenommen |
| lila | kein Ping vom Leser (UART-Kabel?) |
| kurz weiß / rot | Code getippt / Fehler |
| weiß | Firmware-Update über den Leser läuft |

## Web-Oberfläche des Lesers

Ohne WLAN-Daten öffnet der Leser den Access Point `PosConnector-Config` (Passwort `12345678`), die Oberfläche liegt dann unter `http://192.168.4.1`. Ist das WLAN beim Start nur nicht erreichbar, versucht er es weiter und öffnet zusätzlich den Access Point.

Die Oberfläche zeigt:
- Status: Handscanner, Tipper, WLAN, API, Firmware, freier Speicher
- den letzten Vorgang mit Positionen und fehlenden Artikelnummern
- die Einstellungen:
  - Fremdkasse: Vermerk nach dem Scannen und Betrieb ohne Handscanner (beides auch im Center), Tastaturlayout der Kasse (DE/US), Pausen, Endtaste, Menge, Start-/Endcode
  - Skiservice-App: Server-Adresse, Name, Geräteschlüssel
  - WLAN

Unter „Testen, Update, Zurücksetzen“:
- **Code verarbeiten** wie gescannt. Der Code wird wirklich in der Kasse eingegeben.
- **Firmware und Web-Oberfläche hochladen** (OTA).
- **Tipper-Firmware übertragen**, siehe „Tipper aktualisieren“.
- **Alles zurücksetzen.**

## Firmware über das Center aktualisieren

Im Center unter Verwalten → Hardware-Geräte → POS-Connectoren beim Connector „Firmware aktualisieren“. Das geht auch ohne Registrierung, aber nur, wenn der Tipper an der Kasse bereit ist. Der Leser erfährt es mit seiner nächsten Meldung (spätestens nach 30 s) und lädt dann selbst von GitHub Pages (`https://simonloeffler1993.github.io/pos-conector/firmware/manifest.json`, fest eingebaut, die API kann keine andere Quelle vorgeben):

1. Hat der Tipper eine andere Version, lädt der Leser `tipper_firmware.bin` (Größe und MD5 aus dem Manifest, dazu die Tipper-Kennung) und überträgt sie wie unten beschrieben. Schlägt das fehl, bleibt auch der Leser auf seiner Version.
2. Danach installiert er `leser_littlefs.bin` und `leser_firmware.bin` und startet neu.

Während des Updates blinkt die LED weiß und Scans werden verworfen. Den Stand zeigen das Center und die Web-Oberfläche. Dafür muss einmalig im GitHub-Repo unter Settings → Pages als Quelle „GitHub Actions“ eingestellt sein. Ältere Firmware ohne diese Funktion wird ein letztes Mal von Hand über die Web-Oberfläche aktualisiert.

## Tipper von Hand aktualisieren

Der Tipper hängt mit seiner nativen USB-Buchse an der Kasse, seine COM-Buchse ist im Betrieb nicht erreichbar. Deshalb läuft sein Update über den Leser, **über dieselbe UART-Leitung, an der Verkabelung ändert sich nichts.**

1. In der Web-Oberfläche des Lesers unter „Testen, Update, Zurücksetzen“ die Datei `tipper_firmware.bin` (aus dem Release oder `.pio/build/tipper/firmware.bin`) wählen und „An Tipper übertragen“.
2. Der Leser prüft die Datei: ESP-Image, höchstens so groß wie ein App-Slot, enthält die Tipper-Kennung `POSCONNECTOR-TIPPER-FW`. Die Leser-Firmware wird so abgelehnt.
3. Er überträgt sie in Blöcken mit je 192 Byte (Befehle `U`/`D`/`E`, `include/uart_protokoll.h`), etwa eine Minute. Blöcke werden bei fehlender Antwort wiederholt. Beide LEDs leuchten bzw. blinken weiß, Scans werden verworfen.
4. Der Tipper schreibt in den freien OTA-Slot, prüft die MD5 und startet neu. Die neue Version gilt erst als gültig, wenn sie den ersten Ping des Lesers beantwortet. Kommt binnen 60 s keiner, startet der Tipper wieder mit der vorherigen Version (Rollback).

Einmalig braucht der Tipper eine Firmware mit dieser Funktion über seine COM-Buchse (`pio run -e tipper -t upload`). Bricht die Übertragung ab, läuft der Tipper mit der alten Firmware weiter.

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
  - `verbindung.cpp`: UART, auch die Übertragung der Tipper-Firmware
  - `tipperupdate.cpp`: Upload und Prüfung der Tipper-Firmware, Ablauf des Updates
  - `wlan.cpp`: Web-Server
  - `health.cpp`: Meldung an die API alle 30 s, Registrierungs-Token, Update-Anforderung
  - `fernauftrag.cpp`: Vorgänge aus dem Center abholen und Ergebnis melden
  - `update.cpp`: Selbst-Update von GitHub Pages (erst Tipper, dann Leser)
- `src/tipper/`:
  - `tastatur.cpp`: TinyUSB-Tastatur
  - `main.cpp`: UART-Befehle
  - `fernupdate.cpp`: Firmware-Update vom Leser, Rollback

**Releases:** Bei jedem Push auf `main`/`master` baut der GitHub-Workflow beide Firmwares und legt ein Release an (`tools/release.py`):
- `leser_vollstaendig.bin` und `tipper_vollstaendig.bin` für die Neuinstallation ab `0x0`
- die Einzelteile für Updates
- `<env>_manifest.json` mit Offsets und dem Block `ota` (Größe + MD5)

Danach veröffentlicht er auf GitHub Pages den Webflasher (`webflasher/index.html`) und `firmware/` mit allen Teilen beider Geräte (`tools/release.py pages`). Das `manifest.json` dort lesen beide: der Webflasher die Blöcke `leser`/`tipper` (Teile mit Offsets für Neuinstallation und Update, `wcfg` für die Einrichtung), das Selbst-Update des Lesers den Block `ota`.

**GitHub Pages einmalig einrichten:**
- Settings → Pages → Source: „GitHub Actions“. Solange das fehlt, bricht der Schritt `configure-pages` ab.
- `main` als Standard-Branch: Das Environment `github-pages` lässt nur ihn deployen.
- Danach läuft der Workflow bei jedem Push auf `main` oder von Hand im Actions-Tab über „Run workflow“.
