# ZMK Universal Remote

A simple remote for a living-room HTPC. Off-the-shelf remotes tend to feel cheap and lack the simple navigation people now expect from a streaming box. This remote has only the basic buttons a streaming box remote has: a D-pad, back, home and media controls. A touchscreen adds Home Assistant controls and a touchpad.

This repository contains the PCB, the 3D-printable case and the [ZMK](https://zmk.dev/) firmware.

![Universal remote case render](docs/images/remote.png)

## Features

- **Streaming-box button layout:** a 5-way D-pad plus six buttons for navigation and media. There are no rows of rarely used buttons.
- **Quiet, soft-feeling buttons:** the remote uses Alps **SKPMAME010** tactile switches, which give soft tactile feedback instead of the loud clicks of cheaper remotes.
- **Touchscreen:** a 1.9" 170×320 capacitive touch LCD (Waveshare, ST7789V2 / CST816S) with a tabbed UI built with LVGL.
- **Home Assistant control over BTHome:** touchscreen buttons send BTHome Bluetooth advertisements, which nearby ESPHome Bluetooth proxies pick up. Taps and long presses are separate events.
- **Home Assistant states on screen (BTHome observer):** the remote also listens for BTHome advertisements, so it can show values from Home Assistant. An ESP32 running ESPHome reads Home Assistant states and broadcasts them as BTHome. The Climate screen uses this to show the thermostat's setpoint between its - and + keys.
- **Touchpad and air mouse:** the Touchpad screen controls the PC's mouse pointer. On that screen, tilting the remote also moves the pointer, using the gyroscope.
- **USB dongle connection:** optionally, a USB dongle (makerdiary nRF52840 MDK USB Dongle) plugged into the PC connects to the remote quickly and easily. The remote can still be built to connect to the PC on its own.
- **Infrared TX and RX:** two IR LEDs (wide and narrow beam) control TVs and other devices that aren't part of the smart home. A TSOP38238 receiver can learn codes from existing remotes.
- **Light sleep:** when idle, the remote cuts power to the screen, touch and light sensor as deep sleep does, but stays connected over Bluetooth, so the button that wakes it is sent at once. Deep sleep (System OFF) is still available with `CONFIG_ZMK_SLEEP=y`, at the cost of losing that first button.
- **Wake on motion:** an MPU6050 accelerometer wakes the remote from sleep when you pick it up, so you don't need to press a button first.
- **Display backlight:** adjustable brightness, and the backlight turns off when the remote is idle.
- **Auto brightness:** an ambient light sensor dims the screen in a dark room. The brightness you set is the brightest it gets, and a tap on the More screen turns auto brightness off.
- **Rechargeable battery:** the case has room for a flat LiPo up to 34 × 57 × 4.3 mm. It charges over the board's own USB-C port at about 200 mA, and the status bar shows while it is charging or charged.
- **Sleep current:** 80 uA in idle with BLE still connected (deep sleep withoud BLE would be lower), with accelerometer motion wake enabled.
- **Active current:** >= 15 mA, depending on screen brightness

> **Note:** The touchscreen UI and its Home Assistant controls (scenes, lights, climate, vacuums) are built for my own home. If you build this remote, expect to customize the screens and automations for your setup. The physical buttons are general-purpose.

## Touchscreen interface

| Home: scenes | TV | TV › Mouse: touchpad |
|:---:|:---:|:---:|
| <img src="docs/images/ui_home.png" width="200" alt="Home screen with Watch TV, Lights on and Lights off scenes"> | <img src="docs/images/ui_tv.png" width="200" alt="TV screen with Mouse, Input, Mute, media keys, Jellyfin and YouTube"> | <img src="docs/images/ui_touchpad.png" width="200" alt="Mouse screen with a touchpad area, Back and a Tilt toggle"> |

## Repository layout

| Path | Contents |
|---|---|
| [`board/`](board/) | KiCad schematic and PCB |
| [`case/`](case/) | 3D-printable case (SolidCraft model and 3MF exports) |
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

The case is modeled in SolidCraft ([`case/universal_remote_case.sc`](case/universal_remote_case.sc)), around the board model in [`case/universal_remote_board.sc`](case/universal_remote_board.sc). It is a two-part shell held by the display's M2 screws and two M3 screws into heat-set inserts at the bottom end. It has separate printed button caps and D-pad segments, a clear IR window at the tip, and clear plugs for the IR receiver window on the back and the light sensor window on the front.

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

[`firmware/home_assistant/bthome_buttons.yaml`](firmware/home_assistant/bthome_buttons.yaml) lists every button the remote sends and the BTHome event each one fires. To generate a starter automation to edit:

```sh
cd firmware
uv run tools/gen_hass_automation.py home_assistant/bthome_buttons.yaml --address XX:XX:XX:XX:XX:XX
```

To watch the remote's advertisements live while you debug, use `tools/bthome_monitor.py`.

#### Showing Home Assistant states on the remote

Values go the other way too: an ESP32 running ESPHome reads states from Home Assistant's API and broadcasts them as BTHome advertisements, and the remote's BTHome observer (`firmware/src/bthome_observer.c`) picks them up. [`firmware/home_assistant/esphome_bthome_states.yaml`](firmware/home_assistant/esphome_bthome_states.yaml) is an example ESPHome config for this. It sends the thermostat's setpoint, which the Climate screen shows. To set it up:

1. Merge the example into your ESP32's ESPHome config, and point its `homeassistant` sensor at your entity. Leave BTHome encryption off: the observer doesn't decrypt.
2. Find the ESP32's Bluetooth address with `tools/bthome_monitor.py`. Put it in the `hvac_esp` node (`universal-remote,bthome-device`) in [`universal_remote_ui.dtsi`](firmware/boards/shields/universal_remote/universal_remote_ui.dtsi).
3. Show each value with a `universal-remote,bthome-label` node, which names the device, the BTHome object ID and the label to write to. To use a value any other way, subscribe to it from C with `BTHOME_OBSERVER_SUBSCRIBE` ([`firmware/include/bthome_observer.h`](firmware/include/bthome_observer.h)).

Give each state its own BTHome object type. An immediate update carries only the value that changed, so two values of the same type can't be told apart. The ESP32 advertises at most once a second. A change made elsewhere, such as from a phone, can take about 10 s to show, because the remote only listens in short windows between its bursts of continuous listening. If the ESP32 goes unheard for `stale-after-ms` (60 s by default), the labels show `--` until it is heard again.
