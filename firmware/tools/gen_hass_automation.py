#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11,<3.15"
# dependencies = ["pyyaml"]
# ///
"""Prints a Home Assistant automation that handles every remote button, to
start editing from.

    uv run tools/gen_hass_automation.py home_assistant/bthome_buttons.yaml \\
        [--address XX:XX:XX:XX:XX:XX] [--variables-only] > universal_remote.yaml

The automation has one BTHome event trigger for the remote. Its variables
section is the only part that holds button numbers and event types: it turns
each press into remote_button (the button's id), remote_press (tap or
long_press) and remote_action ("<id>.<press>"). Each choose branch matches
remote_action and only writes to the system log; replace those actions with
real ones. Presses no branch handles are logged by the default branch.

When the buttons file changes, run with --variables-only and paste the output
over the automation's variables section; the branches you wrote stay as they
are. Add a branch for a new button yourself.

The buttons file is checked against bthome-buttons and bthome-button-numbers
in the UI devicetree, and the zmk,behavior-bthome-button keys in the keymap,
first, so it cannot drift from what the remote sends.
"""

import argparse
import json
import re
import sys
from pathlib import Path

import yaml

SHIELD = Path(__file__).resolve().parent.parent / "boards/shields/universal_remote"
UI_DTSI = SHIELD / "universal_remote_ui.dtsi"
KEYMAP = SHIELD / "universal_remote.keymap"

PRESSES = {"tap": "tapped", "long_press": "long pressed"}
DIMMER_EVENTS = {"rotate_right", "rotate_left"}


def dtsi_property(text: str, name: str) -> str:
    match = re.search(rf"\b{re.escape(name)}\s*=(.*?);", text, re.DOTALL)
    if match is None:
        sys.exit(f"{UI_DTSI}: no {name} property")
    # Drop the // comments between the groups of cells.
    return re.sub(r"//[^\n]*", "", match.group(1))


def keymap_buttons() -> dict[str, int]:
    """The button number of each zmk,behavior-bthome-button key, by node label."""
    text = re.sub(r"//[^\n]*", "", KEYMAP.read_text())
    keys = {}
    for match in re.finditer(r"(\w+)\s*:\s*[\w,@-]+\s*\{([^{}]*)\}", text):
        body = match.group(2)
        if not re.search(r'compatible\s*=\s*"zmk,behavior-bthome-button"', body):
            continue
        number = re.search(r"button-number\s*=\s*<\s*(0x[0-9a-fA-F]+|\d+)\s*>", body)
        if number is None:
            sys.exit(f"{KEYMAP}: {match.group(1)} has no button-number")
        keys[match.group(1)] = int(number.group(1), 0)
    return keys


def check_against_dtsi(buttons: list[dict]) -> None:
    text = UI_DTSI.read_text()
    widgets = re.findall(r"&(\w+)", dtsi_property(text, "bthome-buttons"))
    numbers = [int(n, 0) for n in re.findall(r"\b(?:0x[0-9a-fA-F]+|\d+)\b",
                                             dtsi_property(text, "bthome-button-numbers"))]
    if len(widgets) != len(numbers):
        sys.exit(f"{UI_DTSI}: bthome-buttons and bthome-button-numbers differ in length")

    expected = dict(zip(widgets, numbers))
    for id_, number in keymap_buttons().items():
        if id_ in expected:
            sys.exit(f"{KEYMAP}: {id_} is also in bthome-buttons")
        expected[id_] = number

    listed = {button["id"]: button["steps"] for button in buttons}
    if listed != expected:
        for id_ in sorted(expected.keys() - listed.keys()):
            print(f"missing from the buttons file: {id_} (steps {expected[id_]})", file=sys.stderr)
        for id_ in sorted(listed.keys() - expected.keys()):
            print(f"not in bthome-buttons: {id_}", file=sys.stderr)
        for id_ in sorted(listed.keys() & expected.keys()):
            if listed[id_] != expected[id_]:
                print(f"{id_}: steps {listed[id_]} here, {expected[id_]} in the devicetree",
                      file=sys.stderr)
        sys.exit(f"The buttons file does not match {UI_DTSI}")


def check_events(buttons: list[dict]) -> dict[str, str]:
    """The press each dimmer event type means, which every button shares."""
    presses = buttons[0]["events"]
    if set(presses) != set(PRESSES):
        sys.exit(f"{buttons[0]['id']}: events must list exactly {', '.join(PRESSES)}")
    if set(presses.values()) - DIMMER_EVENTS:
        sys.exit(f"{buttons[0]['id']}: events must be {' or '.join(sorted(DIMMER_EVENTS))}")
    if len(set(presses.values())) != len(presses):
        sys.exit(f"{buttons[0]['id']}: each press needs its own event type")
    for button in buttons:
        if button["events"] != presses:
            sys.exit(f"{button['id']}: events differ from {buttons[0]['id']}'s; "
                     "every button must use the same event for each press")

    seen: dict[int, str] = {}
    for button in buttons:
        if button["steps"] in seen:
            sys.exit(f"{button['id']} has the same steps as {seen[button['steps']]}")
        seen[button["steps"]] = button["id"]
    return {event_type: press for press, event_type in presses.items()}


def quote(value: str) -> str:
    # A JSON string is a valid double-quoted YAML scalar.
    return json.dumps(value, ensure_ascii=False)


def scalar(value: str) -> str:
    """value bare if YAML reads it back as the same string, else quoted."""
    return value if yaml.safe_load(value) == value else quote(value)


STEPS = "trigger.event.data.get('event_properties', {}).get('steps', -1)"
EVENT_TYPE = "trigger.event.data.get('event_type', '')"


def variables(buttons: list[dict], presses: dict[str, str], source: str) -> list[str]:
    lines = [
        f"# Variables generated from {source}: the only part of the automation that holds",
        "# button numbers. When the buttons change, paste the output of",
        "# tools/gen_hass_automation.py --variables-only over this whole section.",
        "variables:",
        "  remote_buttons:",
    ]
    lines += [f"    {quote(str(button['steps']))}: {scalar(button['id'])}" for button in buttons]
    lines.append("  remote_presses:")
    lines += [f"    {event_type}: {press}" for event_type, press in presses.items()]
    lines += [
        "  remote_button: >-",
        f"    {{{{ remote_buttons.get({STEPS} | string, 'unknown') }}}}",
        "  remote_press: >-",
        f"    {{{{ remote_presses.get({EVENT_TYPE}, 'unknown') }}}}",
        "  remote_action: \"{{ remote_button }}.{{ remote_press }}\"",
        "# End of the generated variables section.",
    ]
    return lines


def automation(buttons: list[dict], presses: dict[str, str], address: str, source: str) -> str:
    lines = [
        f"# Generated by tools/gen_hass_automation.py from {source}.",
        "# Each choose branch only logs the press; replace its action with the real one.",
        "# Placeholder entries use warning level so they are visible in Settings > System > Logs.",
        "# Only the variables section holds button numbers: regenerate it with --variables-only.",
        "alias: Universal remote",
        "description: Touchscreen buttons and keys on the living room universal remote, sent over BTHome.",
        # Presses can arrive faster than slower actions finish.
        "mode: queued",
        "max: 10",
        "triggers:",
        "  - trigger: event",
        "    event_type: bthome_ble_event",
        "    event_data:",
        f"      address: {quote(address)}",
        *variables(buttons, presses, source),
        "conditions: []",
        "actions:",
        "  - choose:",
    ]
    for button in buttons:
        name = f"{button['screen']} / {button['label']}"
        for press in PRESSES:
            # Home Assistant drops YAML comments when it saves, so the target
            # goes in the message.
            message = f"{name} {PRESSES[press]}: {button['target']}"
            lines += [
                f"      - alias: {quote(f'{name} {PRESSES[press]}')}",
                "        conditions:",
                f"          - \"{{{{ remote_action == '{button['id']}.{press}' }}}}\"",
                "        sequence:",
                "          - action: system_log.write",
                "            data:",
                "              level: warning",
                "              logger: universal_remote",
                f"              message: {quote(message)}",
            ]
    lines += [
        "    default:",
        "      - action: system_log.write",
        "        data:",
        "          level: warning",
        "          logger: universal_remote",
        "          message: >-",
        "            Unhandled remote press {{ remote_action }}",
        f"            (event {{{{ {EVENT_TYPE} }}}}, steps {{{{ {STEPS} }}}})",
    ]

    return "\n".join(lines) + "\n"


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("buttons", type=Path, help="the buttons file, home_assistant/bthome_buttons.yaml")
    parser.add_argument("--address", default="XX:XX:XX:XX:XX:XX",
                        help="the remote's Bluetooth address, as Home Assistant shows it")
    parser.add_argument("--variables-only", action="store_true",
                        help="print only the variables section, to paste over an existing automation's")
    args = parser.parse_args()

    buttons = yaml.safe_load(args.buttons.read_text())["buttons"]
    presses = check_events(buttons)
    check_against_dtsi(buttons)
    source = args.buttons.as_posix()
    if args.variables_only:
        sys.stdout.write("\n".join(variables(buttons, presses, source)) + "\n")
    else:
        sys.stdout.write(automation(buttons, presses, args.address.upper(), source))


if __name__ == "__main__":
    main()
