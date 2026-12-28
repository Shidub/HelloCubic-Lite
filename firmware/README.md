# OpenCube

Replacement firmware for the GeekMagic HelloCubic-Lite, written from scratch.

![Screens](screens.png)

> **Do not install this yet.** The first real cube it was installed on went dark: no screen and
> no web page. The cause is not known. The same file starts normally in an emulator, so the
> emulator cannot be relied on. Recovery may need a serial adapter wired inside the cube.

## What it does

- Screens: weather and clock, big clock, 4-day forecast, moon/sun/air quality, timer,
  up to four values of your own, and pictures (JPG, GIF). They can rotate.
- Timer, Pomodoro and three alarms. The cube has no speaker, so they flash the screen.
- Messages, values, brightness and screen changes over HTTP or MQTT, with Home Assistant discovery.
- Weather from open-meteo.com with no API key. Daylight saving follows your location.
- Night mode, a password for the settings page, and firmware updates from the browser.

Your WiFi details and pictures from the factory firmware are picked up automatically.

## Install

1. Keep a copy of the factory file, `Cube-V7.1.24/FW-Cube-V7.1.24.bin`.
2. Open the cube's address in a browser and add `/update`.
3. Choose `dist/OpenCube-1.0.0.bin.gz` (or the larger `.bin`), press Update, and leave the cube
   plugged in until it restarts. "Update Success! Rebooting..." means the file was accepted.
4. The cube shows its new address. Open it and set your city, then a password.

To go back, open Firmware on the settings page and install the factory file.

## If something goes wrong

- **The old page is still there.** Browsers keep the factory pages for up to an hour, so open the
  address in a private window. If it is still the factory page, the upload was cut off and nothing
  was installed: unplug the cube, plug it back in, show a screen without a GIF, and try again
  close to the router.
- **It does not join your WiFi, or you forgot the password.** Unplug it within 10 seconds of
  starting, twice. The third start opens the network `OpenCube-XXXX` with password `cubeXXXX`
  (the same four characters). Join it and open http://192.168.4.1. The same thing happens by
  itself if the firmware crashes three times while starting, and you can install a file there.
- **The screen stays black.** Look for the `OpenCube-XXXX` network, or try http://opencube.local.
- **Neither appears.** The cube needs a 3.3 V USB-serial adapter wired to the ESP8266 inside. Hold
  GPIO0 to ground while powering it on, then write the factory file:
  `esptool --port PORT write_flash 0x0 FW-Cube-V7.1.24.bin`

## Control it from other programs

Every change needs the header `X-OpenCube: 1`. With a password set, add `-u admin:PASSWORD`.
Traffic is not encrypted, so keep the cube on a network you trust.

```sh
curl -H 'X-OpenCube: 1' http://opencube.local/api/notify -d '{"title":"Laundry","text":"Finished","color":"#3fa9f5","seconds":20}'
curl -H 'X-OpenCube: 1' http://opencube.local/api/values -d '[{"label":"Solar","value":3.2,"unit":"kW","color":"#3ddc84"}]'
```

| HTTP `POST /api/…` | MQTT `opencube/cmd/…` | Body |
|---|---|---|
| `notify` | `notify` | `title`, `text`, `color`, `seconds`; MQTT also takes plain text |
| `values` | `values` | list of up to 4 `label`, `value`, `unit`, `color` |
| `face` | `face` | HTTP `{"face":"clock"}`, MQTT `clock` (`weather clock forecast sky timer values photos`) |
| `brightness` | `brightness` | HTTP `{"percent":50}`, MQTT `50` |
| `timer` | `timer` | `action`: `start` (with `seconds`), `pomodoro`, `pause`, `resume`, `reset`, `dismiss` |
| `config` | | any setting shown by `GET /api/state` |

None of these except `config` writes to flash, so automations can call them often.
MQTT topics start with the device name, `opencube` by default.

## Hardware

Read out of the factory V7.1.24 binary by disassembly:

| | |
|---|---|
| Chip | ESP8266, 4 MB flash, filesystem 0x100000–0x3FA000 (LittleFS) |
| Screen | ST7789 240×240, SPI mode 3, clock GPIO14, data GPIO13 |
| Control | DC GPIO0, reset GPIO2, chip select GPIO15 (held low) |
| Backlight | GPIO5, PWM 1 kHz, active low |
| Orientation | MADCTL 0x40: mirrored, because you look at it through a prism |

## Build and test

Linux x86-64 with Python 3.9+ and git. Compiler and libraries are pinned and downloaded once.

```sh
python3 build.py        # dist/OpenCube-<version>.bin
python3 build.py test   # drawing and timer checks, plus screenshots
python3 build.py emu    # whole firmware in an emulator, end to end
```

`src/faces.cpp` holds the screens. Images over 508 KB are rejected, since old and new
firmware must fit side by side during an update.

## Third-party parts

ESP8266 Arduino core (LGPL 2.1+), AnimatedGIF (Apache 2.0), ArduinoJson (MIT), PubSubClient (MIT),
TJpgDec by ChaN via Bodmer's TJpg_Decoder (own permissive licence, BSD), Inter font (SIL OFL 1.1).
Weather data by Open-Meteo.com (CC BY 4.0).
