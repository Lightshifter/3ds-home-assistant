# HA Remote 3DS - Lightshifter

[![QR code for FBI Remote Install](qr/fbi-cia.png)](https://github.com/Lightshifter/3ds-home-assistant/releases/download/v1.0/Lightshifter-HA-Remote-3DS-v1.0.cia)

**Install on your 3DS:** in FBI choose *Remote Install*, then *Scan QR Code*, and scan the code above. Or download [Lightshifter-HA-Remote-3DS-v1.0.cia](https://github.com/Lightshifter/3ds-home-assistant/releases/download/v1.0/Lightshifter-HA-Remote-3DS-v1.0.cia) from the [v1.0 release](https://github.com/Lightshifter/3ds-home-assistant/releases/tag/v1.0) and install it with FBI.

A Home Assistant remote for the New Nintendo 3DS. Control your lights, switches and scenes from the touchscreen.

- **Version:** 1.0
- **Title ID:** `000400000F3B7300`
- **Console:** New Nintendo 3DS only. Confirmed working on a New Nintendo 3DS XL.
- **Author:** Lightshifter
- **License:** MIT

## Setup

Nothing personal is built into the app. Each user enters their own Home Assistant address and token on the SD card.

1. Install the CIA and open HA Remote 3DS once, then close it.
2. On the SD card, edit sdmc:/3ds/ha-remote/config.txt (a template is in [config.example.txt](config.example.txt)):

~~~ini
host=homeassistant.local
port=8123
token=YOUR_LONG_LIVED_TOKEN
~~~

3. Set host to your Home Assistant address and replace the token placeholder with your own token (Home Assistant: Profile > Security > Long-lived access tokens).
4. Return to the app and tap REFRESH (Y).

The token stays on your SD card and is never part of the app. The app uses plain HTTP on your local network.

## Screenshots

![HA Remote 3DS](screenshots/screenshot.png)
![Setup screen](screenshots/setup.png)

Screenshots are rendered from the app with sample data.

---

Standalone Home Assistant remote for New Nintendo 3DS.

## Setup

1. Install HA-Remote-3DS.cia with FBI and open HA Remote 3DS once.
2. On the SD card, edit sdmc:/3ds/ha-remote/config.txt:

~~~ini
host=homeassistant.local
port=8123
token=YOUR_LONG_LIVED_TOKEN
~~~

3. Replace the token placeholder with a token from Home Assistant: Profile > Security > Long-lived access tokens.
4. Return to the app and tap REFRESH (Y).

The console and Home Assistant must be on the same local network. This app uses plain HTTP. If the hostname cannot be found, use EDIT HOST to enter the server's local IP address. Editing the host preserves the saved token.

To show only selected devices in a chosen order, add an optional line:

    entities=light.living_room,switch.fan,scene.movie_night

## Controls

- Tap a tile to toggle a light or switch, or activate a scene.
- Use the filter tabs or press X to switch between All, Lights, Switches and Scenes.
- L/R or PREV/NEXT changes pages.
- D-pad selects a tile and A activates it.
- Y reloads the configuration and refreshes devices.
- SELECT edits the host.
- START exits.

Devices refresh automatically every five seconds. The token is read only from the SD card and is not embedded in the app.

## Build

    make clean all
    make screenshots-host
    python3 verify_cia.py

make screenshots-host runs the app logic on a computer against a simulated Home Assistant server and saves screenshots.

## Third-party notices

The app code is MIT licensed (see LICENSE). It is built with devkitARM and libctru (zlib license). The bitmap fonts are rasterised from Barlow (and, where used, Rajdhani or Marcellus), which are licensed under the SIL Open Font License 1.1; see licenses/OFL-1.1.txt.

## Disclaimer

Unofficial homebrew, use at your own risk. Not affiliated with Nintendo.
