# ZMK Universal Remote

A simple remote for a living-room HTPC. Off-the-shelf remotes tend to feel cheap and lack the simple navigation people now expect from a streaming box. This remote has only the basic buttons a streaming box remote has: a D-pad, back, home and media controls. A touchscreen adds Home Assistant controls and a touchpad.

This repository contains the PCB, the 3D-printable case and the [ZMK](https://zmk.dev/) firmware. To build the case, see the [assembly guide](docs/ASSEMBLY.md).

![Universal remote case render](docs/images/remote.png)

## Features

- **Streaming-box layout:** a 5-way D-pad plus six buttons for navigation and media, and nothing else.
- **Quiet buttons:** Alps **SKPMAME010** tactile switches give soft feedback instead of loud clicks.
- **Touchscreen:** a 1.9" 170×320 capacitive touch LCD (Waveshare, ST7789V2 / CST816S) with a tabbed LVGL UI.
- **Home Assistant control over BTHome:** touchscreen buttons send BTHome advertisements, which ESPHome Bluetooth proxies pick up. Taps and long presses are separate events.
- **Home Assistant states on screen:** the remote also listens for BTHome, so an ESP32 running ESPHome can send it values, such as the thermostat setpoint.
- **Touchpad and air mouse:** the Touchpad screen moves the PC's pointer, and so does tilting the remote (gyroscope).
- **Optional USB dongle:** a makerdiary nRF52840 MDK USB Dongle in the PC connects the remote quickly. Without it, the remote pairs with the PC directly.
- **Infrared TX and RX:** two IR LEDs (wide and narrow beam) for TVs and other devices, and a TSOP38238 receiver to learn codes from existing remotes.
- **Light sleep:** when idle, the screen, touch and light sensor lose power but Bluetooth stays connected, so the button that wakes the remote isn't lost. Deep sleep (`CONFIG_ZMK_SLEEP=y`) is still available.
- **Wake on motion:** an MPU6050 accelerometer wakes the remote when you pick it up.
- **Backlight:** adjustable, off when idle, and dimmed in a dark room by an ambient light sensor (the brightness you set is the maximum; the More screen turns auto brightness off).
- **Battery:** a flat LiPo up to 30 × 57 × 5 mm including its protection board and leads (for example a 503050 cell), charged over USB-C at about 200 mA, with charge status in the status bar.
- **Current:** about 80 µA idle with Bluetooth connected and motion wake on; 15 mA or more when active, depending on brightness.

> **Note:** The touchscreen UI and its Home Assistant controls (scenes, lights, climate, vacuums) are built for my own home. If you build this remote, expect to customize the screens and automations for your setup. The physical buttons are general-purpose.

## Touchscreen interface

| Home: scenes | TV | TV › Mouse: touchpad |
|:---:|:---:|:---:|
| <img src="docs/images/ui_home.png" width="200" alt="Home screen with Watch TV, Lights on and Lights off scenes"> | <img src="docs/images/ui_tv.png" width="200" alt="TV screen with Mouse, Input, Mute, media keys, Jellyfin and YouTube"> | <img src="docs/images/ui_touchpad.png" width="200" alt="Mouse screen with a touchpad area, Back and a Tilt toggle"> |

## Repository layout

| Path | Contents |
|---|---|
| [`board/`](board/) | KiCad schematic and PCB |
| [`case/`](case/) | 3D-printable case (SolidCraft model) |
| [`docs/`](docs/) | [Assembly guide](docs/ASSEMBLY.md) and images |
| [`firmware/`](firmware/) | ZMK shield, custom drivers and Home Assistant tooling |

## Hardware

The PCB is a KiCad project, designed to be assembled by hand (stencil and hot plate). Main parts:

- Raytac MDBT50Q-1MV2 (nRF52840) module at the tip, with a 32.768 kHz crystal
- USB-C receptacle (GCT USB4105) with USBLC6 ESD protection
- MCP73831 Li-ion charger (about 200 mA) with load sharing, and its STAT output read by the firmware for the charge icons
- XC6206 3.3 V LDO, always on, and a TPS22917 load switch for the switched VCC rail (display, touch, light sensor), cut in sleep
- Lite-On LTR-303ALS-01 ambient light sensor, behind a small window above the display
- 11 × Alps SKPMAME010 tactile switches in a diode matrix, plus a reset button on the back
- Waveshare 1.9" touch LCD (on a header)
- GY-521 MPU6050 accelerometer module (on a header)
- 2 × 3 mm IR LEDs (wide and narrow beam) on the front of the tip, driven by Si2302 MOSFETs, and a TSOP38238 IR receiver on the back
- Flat LiPo battery, soldered to pads at the bottom of the board
- 2.54 mm SWD header

The module comes blank. Flash the nice!nano's Adafruit UF2 bootloader to it once over SWD; after that, firmware updates go over USB like on a nice!nano (double-tap reset for the bootloader drive).

> **Important:** Before you fit the GY-521 accelerometer module, desolder its power LED and its I2C pull-up resistors. The module stays powered during sleep, and with these parts left on, the sleep current is too high.

## Case

The case is modelled in SolidCraft ([`case/universal_remote_case.sc`](case/universal_remote_case.sc)), around the board model in [`case/universal_remote_board.sc`](case/universal_remote_board.sc). It prints in PETG, with clear resin windows:

- a cover and a slide-on back plate, held by two M3 screws into heat-set inserts at the tail and the four M2 display screws;
- printed caps and a one-piece hinged D-pad, glued to spring parts inside the cover;
- a clear IR window at the tip and a clear plug over the IR receiver on the back.

**See [docs/ASSEMBLY.md](docs/ASSEMBLY.md) for printing and assembly.**

## Firmware

The firmware is a ZMK shield (`universal_remote`) for the `nice_nano//zmk` board. It also uses these modules:

- [zephyr-dt-lvgl](https://github.com/dmhuisma/zephyr-dt-lvgl): touchscreen UI defined in devicetree
- [zmk-ir](https://github.com/tadakado/zmk-ir): IR transmit and receive

The custom code in `firmware/src/` covers BTHome broadcasts and the BTHome observer, the touchpad, the motion pointer, wake-on-motion sleep, display brightness with auto dimming and the charge icons. `firmware/drivers/` holds the light sensor driver.

Build targets are listed in [`firmware/build.yaml`](firmware/build.yaml). Local builds and flashing go through [`firmware/tools/firmware.sh`](firmware/tools/firmware.sh), which the VS Code tasks in [`firmware/.vscode/tasks.json`](firmware/.vscode/tasks.json) run. Variables at the top of `tasks.json` choose what gets built:

- `DONGLE_MODE`: `y` builds the remote to connect through the USB dongle (the `dongle-mode` snippet in [`firmware/snippets/`](firmware/snippets/)); `n` builds it to connect to the PC on its own. The dongle is the `universal_remote_dongle` shield, built with *Build: dongle*. In dongle mode the keymap runs on the dongle.
- `USB_LOGGING`: `y` adds logging over USB.

Before you switch between dongle mode and standalone, flash `settings_reset` to the remote and the dongle to clear old Bluetooth bonds.

### Home Assistant

[`firmware/home_assistant/`](firmware/home_assistant/) has the button list, a script that generates a starter automation, and an example ESPHome config that sends Home Assistant states to the remote. See its [README](firmware/home_assistant/README.md).
