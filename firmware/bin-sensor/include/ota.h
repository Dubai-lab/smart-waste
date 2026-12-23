#pragma once
// Over-the-air update: the API says "update": true when a newer firmware was published
// (node scripts/fw-publish.mjs); the bin downloads it over HTTPS, checks it and restarts into it.
#include <Arduino.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Update.h>
#include "root_cas.h"

inline bool otaUpdate(const char *url, const char *deviceKey) {
  Serial.println("OTA: downloading new firmware...");
  WiFiClientSecure tls;
  tls.setCACert(ROOT_CAS);
  HTTPClient http;
  http.setTimeout(65000);
  http.setConnectTimeout(15000);
  if (!http.begin(tls, url)) return false;
  http.addHeader("X-Device-Key", deviceKey);
  int code = http.GET();
  int len = http.getSize();
  if (code != 200 || len <= 0) { Serial.printf("OTA: HTTP %d, size %d\n", code, len); http.end(); return false; }
  if (!Update.begin(len)) { Serial.printf("OTA: no room (%s)\n", Update.errorString()); http.end(); return false; }
  size_t written = Update.writeStream(*http.getStreamPtr());
  http.end();
  if (written != (size_t)len || !Update.end(true)) {   // end() checks the image before it is made bootable
    Serial.printf("OTA: failed after %u of %d bytes (%s)\n", (unsigned)written, len, Update.errorString());
    Update.abort();
    return false;
  }
  Serial.println("OTA: done, restarting into the new firmware");
  Serial.flush();
  delay(200);
  ESP.restart();
  return true;
}
