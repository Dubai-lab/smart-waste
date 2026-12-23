#pragma once
// Setup page: the bin opens its own WiFi "SmartBin-Setup" (password smartbin). Join it with a phone,
// a page opens (or browse to http://192.168.4.1) where you add or remove WiFi networks.
#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <esp_task_wdt.h>
#include "netcfg.h"

static const char *AP_NAME = "SmartBin-Setup";
static const char *AP_PASS = "smartbin";

inline String esc(const String &s) {
  String o;
  for (char c : s) {
    if (c == '&') o += "&amp;"; else if (c == '<') o += "&lt;"; else if (c == '>') o += "&gt;";
    else if (c == '"') o += "&quot;"; else if (c == '\'') o += "&#39;"; else o += c;
  }
  return o;
}

/**
 * Runs the setup page. Returns true when a network was saved (the caller should then try to connect).
 * Closes after idleMs with no phone joined, or after maxMs in total.
 */
inline bool runPortal(uint32_t idleMs, uint32_t maxMs, const String &status, const String &message) {
  Serial.printf("Setup page: join WiFi \"%s\" (password %s), then open http://192.168.4.1\n", AP_NAME, AP_PASS);
  WiFi.disconnect(true, true);
  WiFi.mode(WIFI_AP_STA);
  int found = WiFi.scanNetworks(false, false);
  String options;
  for (int k = 0; k < found; k++) {
    String s = WiFi.SSID(k);
    if (s.length() && options.indexOf(">" + esc(s) + "<") < 0) options += "<option>" + esc(s) + "</option>";
  }
  WiFi.scanDelete();
  WiFi.softAP(AP_NAME, AP_PASS);
  delay(200);
  DNSServer dns;
  dns.start(53, "*", WiFi.softAPIP());
  WebServer server(80);
  bool saved = false, done = false;

  auto page = [&](const String &note) {
    Net nets[MAX_NETS];
    int n = loadNets(nets);
    String h = F("<!doctype html><html><head><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'>"
      "<title>Smart bin setup</title><style>body{font-family:sans-serif;max-width:480px;margin:auto;padding:16px;color:#123}"
      "h1{color:#0F766E;font-size:22px}input,select,button{font-size:17px;padding:10px;width:100%;box-sizing:border-box;margin:4px 0 10px}"
      "button{background:#0D9488;color:#fff;border:0;border-radius:8px}.box{background:#f1f5f9;border-radius:8px;padding:10px;margin:10px 0}"
      ".net{display:flex;justify-content:space-between;align-items:center;border-bottom:1px solid #ddd;padding:6px 0}"
      ".net button{width:auto;background:#b91c1c;margin:0;padding:6px 12px;font-size:14px}.warn{background:#fef3c7}</style></head><body>"
      "<h1>Smart bin WiFi setup</h1>");
    if (note.length()) h += "<div class='box warn'>" + esc(note) + "</div>";
    h += "<div class=box>" + esc(status) + "</div>";
    h += F("<h3>Add a WiFi network</h3><form method=post action=/save>"
      "<label>Network name</label><input name=ssid list=nets required maxlength=32 autocapitalize=none autocorrect=off placeholder='Tap to pick or type'>"
      "<datalist id=nets>");
    h += options;
    h += F("</datalist><label>Password</label><input name=pass type=password maxlength=63 autocapitalize=none autocorrect=off>"
      "<button>Save and connect</button></form>"
      "<p style='font-size:14px'>2.4 GHz only. iPhone hotspot: turn on <b>Maximize Compatibility</b> and keep the hotspot screen open while the bin connects.</p>"
      "<h3>Saved networks</h3>");
    if (n == 0) h += "<p>None yet.</p>";
    for (int i = 0; i < n; i++)
      h += "<div class=net><span>" + esc(nets[i].ssid) + "</span><form method=post action=/forget><input type=hidden name=ssid value=\"" + esc(nets[i].ssid) +
           "\"><button>Remove</button></form></div>";
    h += F("<form method=post action=/done><button style='background:#334155;margin-top:16px'>Close setup and connect</button></form></body></html>");
    server.send(200, "text/html", h);
  };
  auto home = [&]() { server.sendHeader("Location", "http://192.168.4.1/"); server.send(302, "text/plain", ""); };

  server.on("/", HTTP_GET, [&]() { page(message); });
  server.on("/save", HTTP_POST, [&]() {
    String ssid = server.arg("ssid"), pass = server.arg("pass");
    ssid.trim();
    if (!ssid.length()) { page("Type a network name."); return; }
    if (pass.length() && pass.length() < 8) { page("A WiFi password has at least 8 characters."); return; }
    addNet(ssid, pass);
    server.send(200, "text/html", "<!doctype html><meta name=viewport content='width=device-width,initial-scale=1'><body style='font-family:sans-serif;padding:16px'>"
      "<h2>Saved \"" + esc(ssid) + "\"</h2><p>The bin now connects to it and sends a reading. Check the website in about a minute.</p>"
      "<p>If the password is wrong, \"" + esc(String(AP_NAME)) + "\" appears again within a minute: join it and fix the password.</p></body>");
    saved = done = true;
  });
  server.on("/forget", HTTP_POST, [&]() { forgetNet(server.arg("ssid")); page("Removed."); });
  server.on("/done", HTTP_POST, [&]() { server.send(200, "text/plain", "Closing setup. The bin will now connect."); done = true; });
  server.onNotFound(home);   // phones probe /generate_204, /hotspot-detect.html ... → show the setup page

  server.begin();
  uint32_t t0 = millis(), lastSeen = millis();
  while (!done && millis() - t0 < maxMs) {
    dns.processNextRequest();
    server.handleClient();
    if (WiFi.softAPgetStationNum() > 0) lastSeen = millis();
    if (millis() - lastSeen > idleMs) break;
    esp_task_wdt_reset();
    delay(5);
  }
  uint32_t t1 = millis();
  while (millis() - t1 < 800) { server.handleClient(); delay(5); }   // let the last page reach the phone
  server.stop();
  dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  Serial.println(saved ? "Setup page: network saved" : "Setup page closed");
  return saved;
}
