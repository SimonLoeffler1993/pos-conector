#include "wlan.h"
#include "scanner.h"
#include "einstellungen.h"
#include "health.h"
#include "verbindung.h"
#include "connector.h"
#include "tipperupdate.h"
#include "update.h"
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <LittleFS.h>
#include <ArduinoJson.h>
#include <Update.h>
#include "api_client.h"

static AsyncWebServer server(80);
static volatile bool ota_laeuft = false;

bool wlan_ota_laeuft() {
    return ota_laeuft;
}

static String param(AsyncWebServerRequest *request, const char *name) {
    return request->hasParam(name, true) ? request->getParam(name, true)->value() : String();
}

// Server-Adresse, Name, Schlüssel und Connector-Einstellungen aus einem Formular übernehmen (nur vorhandene Felder)
static void felder_uebernehmen(AsyncWebServerRequest *request, AppConfig &cfg) {
    if (request->hasParam("server_url", true)) cfg.serverUrl = param(request, "server_url");
    if (request->hasParam("name", true))       cfg.name      = param(request, "name");
    // Geräteschlüssel: leeres Feld = unverändert, "Schlüssel entfernen" löscht ihn
    if (request->hasParam("api_schluessel", true)) {
        String schluessel = param(request, "api_schluessel");
        schluessel.trim();
        if (schluessel.length()) cfg.apiSchluessel = schluessel;
    }
    if (request->hasParam("api_schluessel_loeschen", true)) cfg.apiSchluessel = "";

    if (request->hasParam("rueckmeldung", true)) cfg.rueckmeldung = param(request, "rueckmeldung");
    if (request->hasParam("handscanner", true))  cfg.ohneHandscanner = param(request, "handscanner") == "ohne";
    if (request->hasParam("layout", true))       cfg.layout       = param(request, "layout");
    if (request->hasParam("zeichen_ms", true))   cfg.zeichenMs    = param(request, "zeichen_ms").toInt();
    if (request->hasParam("code_ms", true))      cfg.codeMs       = param(request, "code_ms").toInt();
    if (request->hasParam("ende", true))         cfg.ende         = param(request, "ende");
    if (request->hasParam("menge_modus", true))  cfg.mengePraefix = param(request, "menge_modus") == "praefix";
    if (request->hasParam("menge_trenner", true)) cfg.mengeTrenner = param(request, "menge_trenner");
    if (request->hasParam("start_code", true))   cfg.startCode    = param(request, "start_code");
    if (request->hasParam("end_code", true))     cfg.endCode      = param(request, "end_code");
}

static void antwort_json(AsyncWebServerRequest *request, int status, JsonDocument &doc) {
    String json;
    serializeJson(doc, json);
    request->send(status, "application/json", json);
}

static void registerRoutes() {
    // /status – alles für die Web-Oberfläche (der Geräteschlüssel selbst wird nie ausgegeben)
    server.on("/status", HTTP_GET, [](AsyncWebServerRequest *request) {
        AppConfig cfg = einstellungen_laden();
        bool verbunden = WiFi.status() == WL_CONNECTED;
        JsonDocument doc;
        doc["firmware"]    = FIRMWARE_VERSION;
        doc["uptime_ms"]   = millis();
        // Niedrigster freier Speicher seit dem Start: https-Verbindungen brauchen viel davon
        doc["heap_frei"]   = ESP.getFreeHeap();
        doc["heap_min"]    = ESP.getMinFreeHeap();
        doc["ap_modus"]    = WiFi.getMode() != WIFI_STA;
        doc["usb_scanner"] = scanner_connected;
        JsonObject wlan = doc["wlan"].to<JsonObject>();
        wlan["ssid"]      = cfg.ssid;
        wlan["verbunden"] = verbunden;
        wlan["rssi"]      = verbunden ? WiFi.RSSI() : 0;
        wlan["ip"]        = verbunden ? WiFi.localIP().toString() : WiFi.softAPIP().toString();
        JsonObject api = doc["api"].to<JsonObject>();
        api["server_url"]         = cfg.serverUrl;
        api["name"]               = cfg.name;
        api["schluessel_gesetzt"] = cfg.apiSchluessel.length() > 0;
        api["ok"]                 = health_api_ok();
        api["http_code"]          = health_http_code();
        api["vor_s"]              = health_vor_sekunden();
        api["chip_id"]            = WiFi.macAddress();
        api["registrierung"]      = health_registrierung();
        JsonObject su = doc["selbst_update"].to<JsonObject>();
        su["status"] = update_status();
        su["fehler"] = update_fehler();
        JsonObject tipper = doc["tipper"].to<JsonObject>();
        tipper["antwortet"] = tipper_antwortet();
        tipper["bereit"]    = tipper_bereit();
        tipper["firmware"]  = tipper_firmware();
        tipper["update_status"]  = tipperupdate_status();
        tipper["update_prozent"] = tipperupdate_prozent();
        tipper["update_fehler"]  = tipperupdate_fehler();
        JsonObject e = doc["einstellungen"].to<JsonObject>();
        e["rueckmeldung"]  = cfg.rueckmeldung;
        e["handscanner"]   = cfg.ohneHandscanner ? "ohne" : "mit";
        e["layout"]        = cfg.layout;
        e["zeichen_ms"]    = cfg.zeichenMs;
        e["code_ms"]       = cfg.codeMs;
        e["ende"]          = cfg.ende;
        e["menge_modus"]   = cfg.mengePraefix ? "praefix" : "wiederholen";
        e["menge_trenner"] = cfg.mengeTrenner;
        e["start_code"]    = cfg.startCode;
        e["end_code"]      = cfg.endCode;
        JsonDocument letzter;
        if (!deserializeJson(letzter, connector_letzter_vorgang())) doc["letzter"] = letzter;
        antwort_json(request, 200, doc);
    });

    // /health – kurz für Monitoring: 200 wenn alles bereit, sonst 503
    server.on("/health", HTTP_GET, [](AsyncWebServerRequest *request) {
        bool ok = WiFi.status() == WL_CONNECTED && (scanner_connected || einstellungen_laden().ohneHandscanner) &&
                  health_api_ok() && tipper_bereit();
        JsonDocument doc;
        doc["status"]      = ok ? "ok" : "fehler";
        doc["firmware"]    = FIRMWARE_VERSION;
        doc["usb_scanner"] = scanner_connected;
        doc["api_ok"]      = health_api_ok();
        doc["tipper"]      = tipper_bereit();
        antwort_json(request, ok ? 200 : 503, doc);
    });

    // /save – WLAN (und im Einrichtungsmodus Server, Name, Schlüssel) speichern, danach Neustart
    server.on("/save", HTTP_POST, [](AsyncWebServerRequest *request) {
        if (!request->hasParam("ssid", true) || !request->hasParam("password", true)) {
            request->send(400, "text/plain", "Fehlende Parameter");
            return;
        }
        AppConfig cfg = einstellungen_laden();
        cfg.ssid     = param(request, "ssid");
        cfg.password = param(request, "password");
        felder_uebernehmen(request, cfg);
        einstellungen_speichern(cfg);
        request->send(200, "text/html", "<meta charset=utf-8><h2>Gespeichert! Der POS-Connector startet neu...</h2>");
        delay(1500);
        ESP.restart();
    });

    // /einstellungen – Server und Connector-Einstellungen speichern, ohne Neustart
    server.on("/einstellungen", HTTP_POST, [](AsyncWebServerRequest *request) {
        AppConfig cfg = einstellungen_laden();
        felder_uebernehmen(request, cfg);
        einstellungen_speichern(cfg);
        verbindung_konfig_neu();
        health_jetzt_pruefen();
        request->redirect("/?gespeichert=1");
    });

    // /testapi – Erreichbarkeit der API und Geräteschlüssel prüfen
    server.on("/testapi", HTTP_GET, [](AsyncWebServerRequest *request) {
        JsonDocument ergebnis;
        if (!server_konfiguriert()) {
            ergebnis["ok"] = false;
            ergebnis["meldung"] = "Keine Server-Adresse eingetragen";
            antwort_json(request, 200, ergebnis);
            return;
        }
        ApiAnfrage api;
        api.begin("/api/v1/health", 3000);
        int code = api.http.GET();
        String grund = code < 0 ? api.fehler(code) : "";
        api.http.end();
        ergebnis["ok"] = code == 200;
        ergebnis["http_code"] = code;
        ergebnis["meldung"] = code == 200 ? "API erreichbar" : code > 0 ? "API antwortet mit Fehler" : "Keine Verbindung: " + grund;

        if (code == 200) {
            if (!einstellungen_laden().apiSchluessel.length()) {
                ergebnis["meldung"] = "API erreichbar, aber kein Geräteschlüssel eingetragen";
            } else {
                ApiAnfrage pruefung;
                pruefung.begin("/api/v1/auth/geraet", 3000);
                int code_schluessel = pruefung.http.GET();
                String antwort = code_schluessel > 0 ? pruefung.http.getString() : "";
                pruefung.http.end();
                JsonDocument geraet;
                if (code_schluessel == 200 && !deserializeJson(geraet, antwort)) {
                    String bereich = geraet["bereich"] | "";
                    String name = geraet["name"] | "";
                    if (bereich == "posconnector") {
                        ergebnis["meldung"] = "API erreichbar, Geräteschlüssel „" + name + "“ gültig";
                    } else {
                        ergebnis["ok"] = false;
                        ergebnis["meldung"] = "Geräteschlüssel „" + name + "“ gehört zum Bereich " + bereich +
                                              ", nötig ist ein Schlüssel für POS-Connector";
                    }
                } else {
                    ergebnis["ok"] = false;
                    ergebnis["http_code"] = code_schluessel;
                    ergebnis["meldung"] = "API erreichbar, aber der Geräteschlüssel ist ungültig oder gesperrt";
                }
            }
        }
        antwort_json(request, 200, ergebnis);
    });

    // /testcode – Code so verarbeiten, als wäre er gescannt worden (Etikett-URL oder beliebiger Code)
    server.on("/testcode", HTTP_POST, [](AsyncWebServerRequest *request) {
        String code = param(request, "code");
        code.trim();
        JsonDocument doc;
        if (!code.length() || code.length() > 255 || scan_queue == NULL) {
            doc["ok"] = false;
            doc["meldung"] = "Bitte einen Code eingeben";
        } else {
            char buf[256];
            strlcpy(buf, code.c_str(), sizeof(buf));
            doc["ok"] = xQueueSend(scan_queue, buf, 0) == pdTRUE;
            doc["meldung"] = doc["ok"] ? "Wird verarbeitet, Ergebnis unter „Letzter Vorgang“" : "Warteschlange voll";
        }
        antwort_json(request, 200, doc);
    });

    // /update – OTA (POST): Firmware, mit ?fs=1 das LittleFS-Image. Einstellungen im NVS bleiben.
    server.on("/update", HTTP_POST, [](AsyncWebServerRequest *request) {
        ota_laeuft = false;
        if (Update.hasError()) {
            request->send(500, "text/plain", "Update fehlgeschlagen!");
        } else {
            request->send(200, "text/plain", "Update erfolgreich! Der POS-Connector startet neu...");
            delay(1000);
            ESP.restart();
        }
    }, [](AsyncWebServerRequest *request, String filename, size_t index, uint8_t *data, size_t len, bool final) {
        if (!index) {
            ota_laeuft = true;
            int ziel = request->hasParam("fs") ? U_SPIFFS : U_FLASH;
            Serial.printf("Update gestartet: %s (%s)\n", filename.c_str(), ziel == U_SPIFFS ? "Dateisystem" : "Firmware");
            if (ziel == U_SPIFFS) LittleFS.end();
            if (!Update.begin(UPDATE_SIZE_UNKNOWN, ziel)) Update.printError(Serial);
        }
        if (Update.isRunning() && Update.write(data, len) != len) Update.printError(Serial);
        if (final) {
            if (Update.end(true)) Serial.printf("Update erfolgreich: %u Bytes\n", index + len);
            else Update.printError(Serial);
        }
    });

    // /tipper-update – Tipper-Firmware (tipper_firmware.bin) hochladen; loop() überträgt sie danach per UART
    server.on("/tipper-update", HTTP_POST, [](AsyncWebServerRequest *request) {
        String grund;
        if (tipperupdate_annehmen(grund)) {
            request->send(200, "text/plain", "Datei angenommen, wird an den Tipper übertragen…");
        } else {
            request->send(400, "text/plain", grund);
        }
    }, [](AsyncWebServerRequest *request, String filename, size_t index, uint8_t *data, size_t len, bool final) {
        tipperupdate_upload(index, data, len, final);
    });

    // /reset – alle Einstellungen löschen, Neustart in den Einrichtungsmodus
    server.on("/reset", HTTP_POST, [](AsyncWebServerRequest *request) {
        einstellungen_loeschen();
        request->send(200, "text/html", "<meta charset=utf-8><h2>Einstellungen gelöscht, der POS-Connector startet neu...</h2>");
        delay(1000);
        ESP.restart();
    });

    server.serveStatic("/", LittleFS, "/").setDefaultFile("index.html");
    server.begin();
}

static bool connectWiFi() {
    AppConfig cfg = einstellungen_laden();
    if (cfg.ssid.isEmpty()) return false;

    Serial.printf("Verbinde mit: %s\n", cfg.ssid.c_str());
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin(cfg.ssid.c_str(), cfg.password.c_str());
    for (int versuche = 0; WiFi.status() != WL_CONNECTED && versuche < 20; versuche++) {
        delay(500);
        Serial.print(".");
    }
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("\nVerbindung fehlgeschlagen.");
        return false;
    }
    Serial.printf("\nVerbunden! IP: %s\n", WiFi.localIP().toString().c_str());
    return true;
}

// Ohne WLAN-Daten nur Access Point. Ist das WLAN beim Start nur nicht erreichbar (z.B. Router startet neu),
// versucht er es weiter und öffnet zusätzlich den Access Point: Fremdcodes werden ohnehin weitergereicht.
static void startAccessPoint(bool weiter_versuchen) {
    WiFi.mode(weiter_versuchen ? WIFI_AP_STA : WIFI_AP);
    WiFi.softAP("PosConnector-Config", "12345678");
    Serial.printf("AP gestartet. IP: %s\n", WiFi.softAPIP().toString().c_str());
    if (weiter_versuchen) {
        AppConfig cfg = einstellungen_laden();
        WiFi.begin(cfg.ssid.c_str(), cfg.password.c_str());
    }
}

bool wlan_einrichtungsmodus() {
    return WiFi.getMode() == WIFI_AP;
}

void wlan_init() {
    if (!LittleFS.begin()) Serial.println("LittleFS Mount Failed (Web-Oberfläche fehlt, uploadfs nötig)");
    einstellungen_init();
    if (!connectWiFi()) startAccessPoint(wlan_konfiguriert());
    registerRoutes();
}
