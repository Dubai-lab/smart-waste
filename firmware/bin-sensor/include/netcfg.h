#pragma once
// Saved WiFi networks (kept in flash, survive power-off and firmware updates) and the connect logic.
// The bin tries every saved network it can see, strongest first, then the ones it cannot see
// (a phone hotspot often hides until someone opens its settings screen).
#include <Arduino.h>
#include <WiFi.h>
#include <Preferences.h>

const int MAX_NETS = 6;
const uint32_t WIFI_TRY_MS = 15000;        // per visible network
const uint32_t WIFI_TRY_HIDDEN_MS = 8000;  // per saved network that did not show up in the scan

struct Net { String ssid, pass; };

inline int loadNets(Net *out) {
  Preferences p;
  int n = 0;
  if (p.begin("wifi", true)) {
    n = min((int)p.getInt("n", 0), MAX_NETS);
    for (int i = 0; i < n; i++) {
      out[i].ssid = p.getString(("s" + String(i)).c_str(), "");
      out[i].pass = p.getString(("p" + String(i)).c_str(), "");
    }
    p.end();
  }
  return n;
}

inline void saveNets(const Net *nets, int n) {
  Preferences p;
  p.begin("wifi", false);
  p.putInt("n", n);
  for (int i = 0; i < n; i++) {
    p.putString(("s" + String(i)).c_str(), nets[i].ssid);
    p.putString(("p" + String(i)).c_str(), nets[i].pass);
  }
  p.end();
}

/** Adds or updates a network and puts it first in the list. */
inline void addNet(const String &ssid, const String &pass) {
  Net nets[MAX_NETS + 1];
  int n = loadNets(nets);
  Net out[MAX_NETS];
  int m = 0;
  out[m++] = {ssid, pass};
  for (int i = 0; i < n && m < MAX_NETS; i++) if (nets[i].ssid != ssid) out[m++] = nets[i];
  saveNets(out, m);
}

inline void forgetNet(const String &ssid) {
  Net nets[MAX_NETS];
  int n = loadNets(nets), m = 0;
  for (int i = 0; i < n; i++) if (nets[i].ssid != ssid) nets[m++] = nets[i];
  saveNets(nets, m);
}

/** Adds the networks written in secrets.h once (a network removed on the setup page stays removed). */
inline void seedNets(const char *const *ssids, const char *const *passes, int count) {
  String sig;
  for (int i = 0; i < count; i++) { sig += ssids[i]; sig += '\n'; }
  Preferences p;
  p.begin("wifi", false);
  String old = p.getString("seed", "");
  p.end();
  if (old == sig) return;
  Net nets[MAX_NETS];
  int n = loadNets(nets);
  for (int i = 0; i < count; i++) {        // appended after the networks added on the setup page
    bool have = false;
    for (int j = 0; j < n; j++) if (nets[j].ssid == ssids[i]) have = true;
    if (!have && n < MAX_NETS) nets[n++] = {ssids[i], passes[i]};
  }
  saveNets(nets, n);
  p.begin("wifi", false);
  p.putString("seed", sig);
  p.end();
}

inline bool tryNet(const Net &net, uint32_t timeoutMs) {
  Serial.printf("WiFi: trying \"%s\"...\n", net.ssid.c_str());
  WiFi.disconnect(true, true);              // drop any half-open state left from the last attempt
  delay(100);
  WiFi.begin(net.ssid.c_str(), net.pass.c_str());
  uint32_t t0 = millis();
  while (millis() - t0 < timeoutMs) {
    wl_status_t s = WiFi.status();
    if (s == WL_CONNECTED) { Serial.printf("WiFi: connected to \"%s\" (%d dBm)\n", net.ssid.c_str(), WiFi.RSSI()); return true; }
    if (s == WL_CONNECT_FAILED && millis() - t0 > 4000) break;   // usually a wrong password
    delay(200);
  }
  Serial.printf("WiFi: \"%s\" failed (status %d)\n", net.ssid.c_str(), (int)WiFi.status());
  return false;
}

/** Connects to the best saved network. Returns false if none worked. */
inline bool connectKnown(String *lastError = nullptr) {
  WiFi.persistent(false);                  // our list lives in "wifi"; don't let the WiFi driver keep its own copy
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  Net nets[MAX_NETS];
  int n = loadNets(nets);
  if (n == 0) { if (lastError) *lastError = "No WiFi network saved yet."; return false; }

  int found = WiFi.scanNetworks(false, true);
  int rssi[MAX_NETS];
  for (int i = 0; i < n; i++) {
    rssi[i] = -1000;
    for (int k = 0; k < found; k++) if (WiFi.SSID(k) == nets[i].ssid) rssi[i] = max(rssi[i], (int)WiFi.RSSI(k));
  }
  WiFi.scanDelete();
  int order[MAX_NETS];
  for (int i = 0; i < n; i++) order[i] = i;
  for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++) if (rssi[order[j]] > rssi[order[i]]) { int t = order[i]; order[i] = order[j]; order[j] = t; }

  String failed;
  for (int i = 0; i < n; i++) {
    const Net &net = nets[order[i]];
    bool seen = rssi[order[i]] > -1000;
    if (tryNet(net, seen ? WIFI_TRY_MS : WIFI_TRY_HIDDEN_MS)) return true;
    failed += failed.length() ? ", " : "";
    failed += "\"" + net.ssid + "\"" + (seen ? " (wrong password?)" : " (not found)");
  }
  if (lastError) *lastError = "Could not connect to " + failed + ".";
  return false;
}
