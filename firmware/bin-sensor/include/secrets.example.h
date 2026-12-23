#pragma once
// Copy this file to secrets.h (same folder) and fill it in. secrets.h is not committed.
// These networks are saved into the bin once. After that, add or remove networks from a phone:
// join the bin's WiFi "SmartBin-Setup" (password smartbin) — it opens when the bin is switched on
// and whenever it cannot reach any saved network.

// Must be 2.4 GHz (iPhone hotspot: turn on "Maximize Compatibility"). Up to three; 2 and 3 are optional.
#define WIFI_SSID "your-hotspot-name"
#define WIFI_PASS "your-hotspot-password"
// #define WIFI_SSID2 "home-wifi-2G"
// #define WIFI_PASS2 "home-wifi-password"
// #define WIFI_SSID3 "campus-wifi"
// #define WIFI_PASS3 "campus-wifi-password"

// From the web dashboard: Bin sensors → Add sensor. Shown only once.
#define DEVICE_KEY "paste-the-device-key-here"
