#include "einstellungen.h"
#include <Preferences.h>
#include <ArduinoJson.h>
#include <esp_partition.h>

static const char *NAMENSRAUM = "posconnector";

// Server-Adresse vereinheitlichen: ohne "/" am Ende und ohne API-Pfad
static String server_bereinigen(String url) {
    url.trim();
    int api = url.indexOf("/api/");
    if (api >= 0) url = url.substring(0, api);
    while (url.endsWith("/")) url.remove(url.length() - 1);
    return url;
}

static String auswahl(const String &wert, std::initializer_list<const char *> erlaubt, const char *standard) {
    for (const char *w : erlaubt) {
        if (wert == w) return wert;
    }
    return standard;
}

// Codes gibt der Tipper als Tastatur ein: nur druckbares ASCII
static String druckbar(String wert) {
    wert.trim();
    String ergebnis;
    for (size_t i = 0; i < wert.length() && ergebnis.length() < 64; i++) {
        if (wert[i] >= 0x20 && wert[i] <= 0x7E) ergebnis += wert[i];
    }
    return ergebnis;
}

static AppConfig bereinigen(AppConfig cfg) {
    cfg.serverUrl    = server_bereinigen(cfg.serverUrl);
    cfg.rueckmeldung = auswahl(cfg.rueckmeldung, {"keine", "verlauf", "abgeholt", "bezahlt_abgeholt"}, "verlauf");
    cfg.layout       = auswahl(cfg.layout, {"de", "us"}, "de");
    cfg.ende         = auswahl(cfg.ende, {"enter", "tab", "keins"}, "enter");
    cfg.zeichenMs    = constrain(cfg.zeichenMs, 2, 200);
    cfg.codeMs       = constrain(cfg.codeMs, 0, 2000);
    cfg.mengeTrenner = druckbar(cfg.mengeTrenner);
    if (!cfg.mengeTrenner.length()) cfg.mengeTrenner = "*";
    cfg.startCode    = druckbar(cfg.startCode);
    cfg.endCode      = druckbar(cfg.endCode);
    return cfg;
}

// Zwischenspeicher, damit loop() nicht bei jedem Durchlauf das NVS liest
static AppConfig cache;
static bool cache_gueltig = false;
// Webserver, loop() und Health-Task lesen gleichzeitig
static SemaphoreHandle_t sperre = nullptr;

struct Sperre {
    Sperre()  { if (sperre) xSemaphoreTake(sperre, portMAX_DELAY); }
    ~Sperre() { if (sperre) xSemaphoreGive(sperre); }
};

AppConfig einstellungen_laden() {
    Sperre s;
    if (cache_gueltig) return cache;
    AppConfig cfg;
    Preferences prefs;
    prefs.begin(NAMENSRAUM, true);
    // NVS-Schlüssel höchstens 15 Zeichen
    cfg.ssid          = prefs.getString("ssid", "");
    cfg.password      = prefs.getString("password", "");
    cfg.serverUrl     = prefs.getString("server_url", "");
    cfg.name          = prefs.getString("name", "");
    cfg.apiSchluessel = prefs.getString("api_schluessel", "");
    cfg.rueckmeldung  = prefs.getString("rueckmeldung", cfg.rueckmeldung);
    cfg.layout        = prefs.getString("layout", cfg.layout);
    cfg.zeichenMs     = prefs.getInt("zeichen_ms", cfg.zeichenMs);
    cfg.codeMs        = prefs.getInt("code_ms", cfg.codeMs);
    cfg.ende          = prefs.getString("ende", cfg.ende);
    cfg.mengePraefix  = prefs.getBool("menge_praefix", cfg.mengePraefix);
    cfg.mengeTrenner  = prefs.getString("menge_trenner", cfg.mengeTrenner);
    cfg.startCode     = prefs.getString("start_code", "");
    cfg.endCode       = prefs.getString("end_code", "");
    prefs.end();
    cache = bereinigen(cfg);
    cache_gueltig = true;
    return cache;
}

void einstellungen_speichern(const AppConfig &roh) {
    AppConfig cfg = bereinigen(roh);
    Sperre s;
    Preferences prefs;
    prefs.begin(NAMENSRAUM, false);
    prefs.putString("ssid", cfg.ssid);
    prefs.putString("password", cfg.password);
    prefs.putString("server_url", cfg.serverUrl);
    prefs.putString("name", cfg.name);
    prefs.putString("api_schluessel", cfg.apiSchluessel);
    prefs.putString("rueckmeldung", cfg.rueckmeldung);
    prefs.putString("layout", cfg.layout);
    prefs.putInt("zeichen_ms", cfg.zeichenMs);
    prefs.putInt("code_ms", cfg.codeMs);
    prefs.putString("ende", cfg.ende);
    prefs.putBool("menge_praefix", cfg.mengePraefix);
    prefs.putString("menge_trenner", cfg.mengeTrenner);
    prefs.putString("start_code", cfg.startCode);
    prefs.putString("end_code", cfg.endCode);
    prefs.end();
    cache_gueltig = false;
}

void einstellungen_loeschen() {
    Sperre s;
    Preferences prefs;
    prefs.begin(NAMENSRAUM, false);
    prefs.clear();
    prefs.end();
    cache_gueltig = false;
}

// Einrichtung aus einem Webflasher übernehmen: Partition "wcfg" enthält "WCFG" + JSON + \0.
// Danach wird sie gelöscht, damit ein Neustart später geänderte Einstellungen nicht überschreibt.
static void webflasher_einrichtung_uebernehmen() {
    const esp_partition_t *teil = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, (esp_partition_subtype_t)0x40, "wcfg");
    if (!teil) return;

    const size_t groesse = 4096;
    char *puffer = (char *)malloc(groesse + 1);
    if (!puffer) return;
    bool gelesen = esp_partition_read(teil, 0, puffer, groesse) == ESP_OK;
    puffer[groesse] = '\0';

    if (gelesen && memcmp(puffer, "WCFG", 4) == 0) {
        JsonDocument doc;
        if (!deserializeJson(doc, puffer + 4)) {
            AppConfig cfg = einstellungen_laden();
            if (doc["ssid"].is<const char *>())           cfg.ssid          = doc["ssid"].as<String>();
            if (doc["password"].is<const char *>())       cfg.password      = doc["password"].as<String>();
            if (doc["server_url"].is<const char *>())     cfg.serverUrl     = doc["server_url"].as<String>();
            if (doc["name"].is<const char *>())           cfg.name          = doc["name"].as<String>();
            if (doc["api_schluessel"].is<const char *>()) cfg.apiSchluessel = doc["api_schluessel"].as<String>();
            einstellungen_speichern(cfg);
            Serial.println("[CONFIG] Einrichtung aus dem Webflasher übernommen");
        } else {
            Serial.println("[CONFIG] Einrichtung aus dem Webflasher ungültig");
        }
        esp_partition_erase_range(teil, 0, teil->size);
    }
    free(puffer);
}

void einstellungen_init() {
    if (!sperre) sperre = xSemaphoreCreateMutex();
    webflasher_einrichtung_uebernehmen();
}

bool wlan_konfiguriert() {
    return einstellungen_laden().ssid.length() > 0;
}

bool server_konfiguriert() {
    return einstellungen_laden().serverUrl.length() > 0;
}

String api_url(const char *pfad) {
    return einstellungen_laden().serverUrl + pfad;
}

String tipper_konfig(const AppConfig &cfg) {
    return "layout=" + cfg.layout + ";zeichen_ms=" + String(cfg.zeichenMs) + ";code_ms=" + String(cfg.codeMs) +
           ";ende=" + cfg.ende;
}
