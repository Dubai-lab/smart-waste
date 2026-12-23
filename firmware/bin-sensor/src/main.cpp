// Bin fill sensor: wake → measure → send to the Smart Waste API → sleep until the next report.
//
// - WiFi: tries every saved network (strongest first). If none works it opens its own WiFi
//   "SmartBin-Setup" (password smartbin) for 2 minutes so a phone can add a network: see portal.h.
//   The same setup page also opens for 30 s each time the bin is switched on.
// - Report interval comes from the website (Bin sensors → calibration). Under 5 minutes the bin
//   stays awake (presentation mode); otherwise it deep-sleeps between reports.
// - After a failure it retries after 5, 10, 20 ... minutes instead of waiting a full interval.
// - Firmware updates come over WiFi (ota.h): publish with `node scripts/fw-publish.mjs`.
// Setup: copy include/secrets.example.h to include/secrets.h and fill it in.
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <esp_task_wdt.h>
#include "sensor.h"
#include "root_cas.h"
#include "netcfg.h"
#include "portal.h"
#include "ota.h"
#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "Missing include/secrets.h: copy include/secrets.example.h to include/secrets.h and fill it in"
#endif

#ifndef FW_VERSION
#define FW_VERSION 0
#endif
#define API_BASE "https://smart-waste-api-ycn6.onrender.com/iot"

const uint32_t DEFAULT_INTERVAL_S = 1800;   // until the website says otherwise
const uint32_t AWAKE_BELOW_S = 300;         // intervals shorter than this keep the bin awake
const uint32_t LOW_BATT_INTERVAL_S = 3600;  // at least this long between reports on a low battery
const float LOW_BATT_V = 3.4f;
const float AWAKE_STOP_V = 3.3f;            // presentation mode ends below this to save the battery
const uint16_t HTTP_TIMEOUT_MS = 65000;     // the free API server can take ~50 s to wake up (max 65535)
const uint32_t WATCHDOG_MS = 300000;        // restart if anything hangs for 5 minutes

// Networks written in secrets.h are added to the saved list once.
static const char *const SEED_SSIDS[] = {
#ifdef WIFI_SSID
  WIFI_SSID,
#endif
#ifdef WIFI_SSID2
  WIFI_SSID2,
#endif
#ifdef WIFI_SSID3
  WIFI_SSID3,
#endif
  ""};
static const char *const SEED_PASSES[] = {
#ifdef WIFI_SSID
  WIFI_PASS,
#endif
#ifdef WIFI_SSID2
  WIFI_PASS2,
#endif
#ifdef WIFI_SSID3
  WIFI_PASS3,
#endif
  ""};

RTC_DATA_ATTR uint32_t bootCount = 0;   // these survive deep sleep
RTC_DATA_ATTR uint32_t failCount = 0;
RTC_DATA_ATTR uint32_t otaFails = 0;    // stop retrying a broken download until the bin is switched off and on

uint32_t intervalS = DEFAULT_INTERVAL_S;
float lastDistance = -1, lastBattery = 0;

uint32_t loadInterval() {
  Preferences p;
  uint32_t v = DEFAULT_INTERVAL_S;
  if (p.begin("cfg", true)) { v = p.getUInt("iv", DEFAULT_INTERVAL_S); p.end(); }
  return constrain(v, 10u, 86400u);
}

void saveInterval(uint32_t v) {
  Preferences p;
  p.begin("cfg", false);
  p.putUInt("iv", v);
  p.end();
}

String everyText(uint32_t s) {
  return s < 60 ? String(s) + " s" : s < 3600 ? String(s / 60) + " min" : String(s / 3600.0f, 1) + " h";
}

String statusText() {
  String s = "Firmware v" + String(FW_VERSION) + " · distance ";
  s += lastDistance < 0 ? String("no echo") : String(lastDistance, 1) + " cm";
  s += " · battery " + (lastBattery < 1 ? String("USB power") : String(lastBattery, 2) + " V");
  s += " · reports every " + everyText(intervalS);
  return s;
}

float measure() {
  // The AJ-SR04M can miss its first pings after a wake-up, so keep trying for up to 5 s.
  float d = -1;
  uint32_t t0 = millis();
  while (d < 0 && millis() - t0 < 5000) d = readDistance(7);
  return d;
}

bool lowBattery(float v) { return v > 1.0f && v < LOW_BATT_V; }   // under 1 V = no battery (USB power)

/** Sends one reading. Applies the interval the API returns and installs a firmware update if offered. */
bool report(float distance, float battery) {
  esp_task_wdt_reset();
  WiFiClientSecure tls;
  tls.setCACert(ROOT_CAS);
  HTTPClient http;
  http.setTimeout(HTTP_TIMEOUT_MS);
  http.setConnectTimeout(15000);
  if (!http.begin(tls, API_BASE "/readings")) return false;
  http.addHeader("Content-Type", "application/json");
  http.addHeader("X-Device-Key", DEVICE_KEY);
  char body[128];
  char dist[16];
  if (distance < 0) strcpy(dist, "null"); else snprintf(dist, sizeof dist, "%.1f", distance);
  snprintf(body, sizeof body, "{\"distance_cm\":%s,\"battery_v\":%.2f,\"rssi\":%d,\"fw\":%d}", dist, battery, WiFi.RSSI(), FW_VERSION);
  int code = http.POST(body);
  String resp = code > 0 ? http.getString() : "";
  http.end();
  if (code != 200) {
    Serial.printf("API failed (%d): %s\n", code, code > 0 ? resp.c_str() : HTTPClient::errorToString(code).c_str());
    return false;
  }
  Serial.printf("API 200: %s\n", resp.c_str());
  int i = resp.indexOf("\"interval_s\":");
  if (i >= 0) {
    long v = resp.substring(i + 13).toInt();
    if (v >= 10 && v <= 86400 && (uint32_t)v != intervalS) { intervalS = v; saveInterval(v); Serial.printf("New interval: %s\n", everyText(v).c_str()); }
  }
  if (resp.indexOf("\"update\":true") >= 0 && otaFails < 3) {
    esp_task_wdt_reset();
    if (!otaUpdate(API_BASE "/firmware", DEVICE_KEY)) otaFails++;   // restarts on success
  }
  return true;
}

/** Connects to a saved network; if none works, opens the setup page (up to 3 rounds of fixes). */
bool goOnline(bool allowPortal) {
  esp_task_wdt_reset();
  String err;
  if (connectKnown(&err)) return true;
  Serial.println(err);
  if (!allowPortal) return false;
  for (int round = 0; round < 3; round++) {
    if (!runPortal(120000, 600000, statusText(), err)) return false;
    if (connectKnown(&err)) return true;
  }
  return false;
}

void goToSleep(uint32_t seconds) {
  Serial.printf("Sleeping %s\n", everyText(seconds).c_str());
  Serial.flush();
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  digitalWrite(PIN_TRIG, LOW);
  esp_sleep_enable_timer_wakeup((uint64_t)seconds * 1000000ULL);
  esp_deep_sleep_start();
}

uint32_t sleepSeconds() {
  if (failCount > 0) {   // retry sooner: 5, 10, 20, 40 ... min, never longer than the normal interval
    uint32_t retry = 300u << std::min<uint32_t>(failCount - 1, 4);
    return std::min<uint32_t>(retry, std::max<uint32_t>(intervalS, 300));
  }
  uint32_t s = std::max<uint32_t>(intervalS, 60);
  if (lowBattery(lastBattery) && s < LOW_BATT_INTERVAL_S) s = LOW_BATT_INTERVAL_S;
  return s;
}

bool awakeMode() { return intervalS < AWAKE_BELOW_S && !(lastBattery > 1.0f && lastBattery < AWAKE_STOP_V); }

void setup() {
  Serial.begin(115200);
  delay(200);
  esp_task_wdt_config_t wdt = {.timeout_ms = WATCHDOG_MS, .idle_core_mask = 0, .trigger_panic = true};
  if (esp_task_wdt_reconfigure(&wdt) != ESP_OK) esp_task_wdt_init(&wdt);
  esp_task_wdt_add(NULL);

  bootCount++;
  sensorBegin();
  delay(500);                         // the AJ-SR04M needs a moment after power-up before its first ping
  seedNets(SEED_SSIDS, SEED_PASSES, sizeof(SEED_SSIDS) / sizeof(SEED_SSIDS[0]) - 1);
  intervalS = loadInterval();

  lastDistance = measure();
  lastBattery = readBattery();
  esp_reset_reason_t why = esp_reset_reason();
  Serial.printf("\nSmart bin v%d · wake #%lu (reset %d) · distance %.1f cm · battery %.2f V · every %s\n", FW_VERSION,
                (unsigned long)bootCount, (int)why, lastDistance, lastBattery, everyText(intervalS).c_str());

  // Just switched on: give a phone 30 s to join the setup page (stays open while a phone is connected).
  if (why == ESP_RST_POWERON || why == ESP_RST_EXT)
    runPortal(30000, 600000, statusText(), "The bin was just switched on. Add a WiFi network here, or close this page.");

  bool ok = goOnline(true) && report(lastDistance, lastBattery);
  failCount = ok ? 0 : failCount + 1;
  if (ok && awakeMode()) return;      // presentation mode: loop() takes over
  goToSleep(sleepSeconds());
}

// Only reached in presentation mode (interval under 5 minutes): stay awake and report every interval.
void loop() {
  static uint32_t last = millis();
  static int misses = 0;
  esp_task_wdt_reset();
  if (millis() - last < intervalS * 1000UL) { delay(50); return; }
  last = millis();

  lastDistance = measure();
  lastBattery = readBattery();
  Serial.printf("\ndistance %.1f cm · battery %.2f V\n", lastDistance, lastBattery);
  bool online = WiFi.status() == WL_CONNECTED || goOnline(misses >= 2);
  bool ok = online && report(lastDistance, lastBattery);
  misses = ok ? 0 : misses + 1;
  if (misses >= 4) { failCount = 1; goToSleep(sleepSeconds()); }   // give up for a while and retry from a fresh start
  if (!awakeMode()) { failCount = 0; goToSleep(sleepSeconds()); }  // the website asked for a longer interval, or the battery is low
}
