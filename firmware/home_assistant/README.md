# Home Assistant

## Buttons

[`bthome_buttons.yaml`](bthome_buttons.yaml) lists every button the remote sends and the BTHome event each one fires. To generate a starter automation to edit:

```sh
cd firmware
uv run tools/gen_hass_automation.py home_assistant/bthome_buttons.yaml --address XX:XX:XX:XX:XX:XX
```

To watch the remote's advertisements live while you debug, use [`tools/bthome_monitor.py`](../tools/bthome_monitor.py).

## Showing Home Assistant states on the remote

Values go the other way too: an ESP32 running ESPHome reads states from Home Assistant's API and broadcasts them as BTHome advertisements, and the remote's BTHome observer ([`src/bthome_observer.c`](../src/bthome_observer.c)) picks them up. [`esphome_bthome_states.yaml`](esphome_bthome_states.yaml) is an example ESPHome config for this. It sends the thermostat's setpoint, which the Climate screen shows. To set it up:

1. Merge the example into your ESP32's ESPHome config, and point its `homeassistant` sensor at your entity. Leave BTHome encryption off: the observer doesn't decrypt.
2. Find the ESP32's Bluetooth address with `tools/bthome_monitor.py`. Put it in the `hvac_esp` node (`universal-remote,bthome-device`) in [`universal_remote_ui.dtsi`](../boards/shields/universal_remote/universal_remote_ui.dtsi).
3. Show each value with a `universal-remote,bthome-label` node, which names the device, the BTHome object ID and the label to write to. To use a value any other way, subscribe to it from C with `BTHOME_OBSERVER_SUBSCRIBE` ([`include/bthome_observer.h`](../include/bthome_observer.h)).

Give each state its own BTHome object type. An immediate update carries only the value that changed, so two values of the same type can't be told apart. The ESP32 advertises at most once a second. A change made elsewhere, such as from a phone, can take about 10 s to show, because the remote only listens in short windows between its bursts of continuous listening. If the ESP32 goes unheard for `stale-after-ms` (60 s by default), the labels show `--` until it is heard again.
