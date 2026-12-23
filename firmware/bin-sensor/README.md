# Smart bin sensor (ESP32 + AJ-SR04M)

The bin wakes up, measures how far the waste is from the probe, sends the reading to the API over WiFi and goes back to sleep. The website (**Bin sensors**) shows the fill level. At 90 % the system files a "bin full" report on its own.

## WiFi: adding or changing a network (no USB needed)

The bin keeps a list of up to 6 WiFi networks and tries every one it can see, strongest first.

To add a network (a new hotspot, home WiFi, campus WiFi):

1. Switch the bin **off and on**. For the next 30 seconds it shows its own WiFi network, **SmartBin-Setup**. The network also appears on its own whenever the bin cannot reach any saved network.
2. On your phone, join **SmartBin-Setup**, password **smartbin**. A setup page opens. If it does not, go to http://192.168.4.1 in the browser.
3. Choose the network, type its password and tap **Save and connect**.
4. About a minute later the website shows a new reading ("Last seen: just now").

You can remove old networks on the same page. If you type a wrong password, SmartBin-Setup comes back within a minute so you can fix it.

**The WiFi must be 2.4 GHz.** The ESP32 cannot join 5 GHz networks (for example a "-5G" network).

**iPhone hotspot:** in Personal Hotspot, turn on **Maximize Compatibility**, and keep that screen open while the bin connects. An iPhone hides its hotspot after about 90 seconds when nothing is connected.

## How often it reports

Set it on the website: **Bin sensors** → click the calibration text → **Report interval**.

- **30 minutes** is the normal setting.
- **10 seconds** or **1 minute** are for presentations and testing. At these settings the bin stays awake and the battery runs down within hours.

A sleeping bin picks up a new interval at its next report.

Other timing rules:

- On a low battery (below 3.4 V), the bin reports at most once an hour.
- After a failed report it retries after 5, 10, 20 … minutes, never later than the normal interval.

## If the website says "Offline"

1. **Battery.** Charge it through the TP4056 USB port. A flat battery is the most common cause. The bin starts again by itself once the battery is charged.
2. **WiFi.** Is the saved hotspot switched on and within range? If you changed the hotspot name or password, add it again (see above).
3. **Restart.** Switch the bin off and on and watch for SmartBin-Setup. If you can see it, the ESP32 is working.

If the website says **"No echo · check the probe"**, the bin is online but the probe gets no echo back. Check these:

- The probe must point straight down into the bin.
- Its cable must be plugged in firmly.
- The waste must be **at least 20 cm** below the probe. The probe cannot measure anything closer than that.

## Firmware updates over WiFi (developer)

1. Change the code and raise `FW_VERSION` in `platformio.ini`.
2. Build and publish:
   ```
   cd firmware/bin-sensor && pio run -e esp32dev
   cd ../.. && node scripts/fw-publish.mjs
   ```
3. Each bin downloads the new version at its next report, checks it and restarts into it.

The firmware image goes to the private storage bucket `firmware`. It contains the WiFi passwords and the device key from `secrets.h`, so never commit it.

**Test a new version on the bench over USB before you publish it.** A broken version that cannot reach WiFi can only be fixed over USB.

## USB (first install or recovery)

```
cp include/secrets.example.h include/secrets.h   # fill in WiFi + DEVICE_KEY (from the website: Add sensor)
pio run -e esp32dev -t upload                     # upload_speed 115200
pio run -e sensor-test -t upload                  # live distance/battery print-out for wiring checks
```

## Wiring

TRIG → IO5. ECHO → IO18 through a 1 k / 2 k divider. Battery → IO34 through two equal resistors. The sensor is powered with 5 V from the MT3608, which is fed by the TP4056 and the Li-ion cell.
