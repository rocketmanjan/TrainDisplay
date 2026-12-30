# TrainDisplay

A small desk departure board for German public transport (DB trains, S-/U-Bahn, tram, bus),
inspired by catch.it. Runs on the LilyGO T-Display S3 (default) or the ESP32 "Cheap Yellow Display".

## Parts

**LilyGO T-Display S3** (ESP32-S3, 1.9" 320×170 LCD, two buttons, USB-C) — about €20. Or:

| Part | Notes | Price |
|---|---|---|
| **ESP32-2432S028R** ("Cheap Yellow Display", CYD) | ESP32 + 2.8" 320×240 color TFT, all on one board. AliExpress / Amazon. | €12–18 |
| USB cable + 5 V USB power supply | Micro-USB (or USB-C on the 2-USB variant). Any phone charger works. | – |
| Case (optional) | Search Printables / Thingiverse for "CYD case" or "ESP32-2432S028 case". | – |

No soldering or wiring required.

## Flash the firmware

```sh
pio run -e tdisplay-s3 -t upload  # LilyGO T-Display S3 (default)
pio run -e cyd -t upload        # standard CYD (one micro-USB port)
pio run -e cyd2usb -t upload    # CYD with two USB ports (micro-USB + USB-C)
pio device monitor              # serial log, 115200 baud
```

If colors look inverted or the screen stays white, try the other environment.
If the image is upside down, switch `-DDISPLAY_ROTATION` between 1 and 3 in `platformio.ini`.

On Linux, your user needs serial port access: `sudo usermod -aG uucp $USER` (Arch) or `dialout` (Debian/Ubuntu), then log in again.

## Setup

1. Power it on. The screen shows **"Join Wi-Fi TrainDisplay-Setup"**.
2. Connect your phone to that network; a portal opens (otherwise go to `192.168.4.1`). Choose your home Wi-Fi.
3. The display shows its address. Open **http://traindisplay.local** (or the IP shown).
4. Search your station, tap it. Departures appear within seconds.

## Features

- Real-time departures with countdown in minutes (clock time if > 60 min)
- Official line colors, delays in orange, cancellations struck through
- Up to 8 saved stations; switch with the buttons (T-Display S3: BOOT = previous, KEY = next)
- Long press on either button: screen off / on
- Filters per station:
  - transport type (ICE, RE, S-Bahn, U-Bahn, Bus, …)
  - lines and directions, picked from current departures or added by hand
  - exclusions: a line, a destination, or a line to a destination
  - platforms, e.g. `1,2`
  - walking time: hides departures you can no longer reach
- Night mode: screen off between configurable hours (a button press wakes it for a minute)
- Brightness control, settings stored in flash, "Reset Wi-Fi" in the web UI
- Firmware updates over Wi-Fi from your own server (see below)

## Firmware updates (OTA)

The device can fetch new firmware from a folder you host, optionally protected with HTTP
basic auth. That is handy when the board sits on someone else's desk.

1. Publish a build (needs a clean, committed working tree; the version comes from `git describe`):

   ```sh
   tools/publish.sh tdisplay-s3                              # -> release/tdisplay-s3.bin + .txt
   tools/publish.sh tdisplay-s3 user@server:/srv/traindisplay/  # same, then upload with scp
   ```

   Tag releases (`git tag v1.2`) for readable versions like `v1.2` instead of a commit hash.

2. Serve the folder, e.g. with nginx:

   ```nginx
   location /traindisplay/ {
       alias /srv/traindisplay/;
       auth_basic "TrainDisplay";
       auth_basic_user_file /etc/nginx/traindisplay.htpasswd;  # htpasswd -c ... friend
   }
   ```

3. In the web UI under **Firmware updates**, enter the folder URL
   (`https://example.org/traindisplay`), user, and password.

The device reads `<board>.txt` and installs `<board>.bin` if the version differs from its own.
It checks once a day after 03:00, on **Save & check now**, or when you hold both buttons for 2 s.
The file names contain the board (`tdisplay-s3`, `cyd`, …), so a device never installs firmware
built for different hardware. If an installed firmware reports a version different from the
`.txt` file, the daily check won't reinstall it in a loop.

Caveats:

- Use HTTPS with a Let's Encrypt certificate. The device validates the server certificate
  against the ISRG roots built into the firmware (`src/ca_roots.h`: X1, X2, YE, YR; valid
  until 2035–2045), so only your server can send firmware or receive the password. To move
  to a certificate from another CA, first publish a firmware that includes its root.
  Plain `http://` works too, but sends the password readably and can't verify the server.
- A firmware that crashes on boot can only be fixed over USB, so try every build on your own
  board first.

## Data source

Uses the free, community-run [Transitous](https://transitous.org) API (MOTIS 2, `/api/v6/stoptimes`), which covers
all of Germany (DELFI data incl. real-time) and much of Europe. The old `v6.db.transport.rest`
service has been shut down.

Transitous [usage policy](https://transitous.org/api/): non-commercial, light use, and a
`User-Agent` with a way to contact you — enter your e-mail or website under **Advanced → Your
contact** in the web UI. The display refreshes once per minute (countdown updates locally).
Transport types are filtered by the server (`mode=`); lines, destinations and platforms
are filtered on the device, as the API has no parameters for them.
Data attribution: https://transitous.org/sources/

## Code layout

- `src/main.cpp` – Wi-Fi setup, time sync, fetch/redraw loop, night mode
- `src/api.cpp` – Transitous client (streams JSON with a filter to save RAM)
- `src/ui.cpp` – display rendering (TFT_eSPI, flicker-free row sprites)
- `src/web.cpp` – configuration web page + JSON API
- `src/config.cpp` – settings persisted in NVS
- `src/ota.cpp` – firmware updates from the configured update URL
- `tools/version.py` – sets `FW_VERSION` from git at build time; `tools/publish.sh` – release build

## Ideas for later

- Touch screen (XPT2046 on the CYD) to switch stations
- "Virtual stop": merge departures from several stations
- Proper umlaut rendering with a smooth (.vlw) font in LittleFS (currently transliterated: ü → ue)

## License

MIT, see [LICENSE](LICENSE).
