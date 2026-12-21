#pragma once

// Keymap layer numbers, shared by universal_remote.keymap, which defines the
// layers in this order, and the devicetree.

#define LAYER_MAIN 0
#define LAYER_MOUSE 1

// The key position src/touchpad.c holds down while the Touchpad screen is
// shown. It is the last position of the matrix transform
// (universal_remote.dtsi): a matrix cell with no switch, so only the touchpad
// presses it. Its binding in universal_remote.keymap turns LAYER_MOUSE on.
// A key press rather than a direct layer change, so it reaches the keymap
// wherever that runs: on the remote, or on the dongle in dongle mode.
#define KEY_TOUCHPAD_SCREEN 11

// Key positions the UI's buttons press (src/ui_keys.c), so a touchscreen
// button can send what the keymap binds there, such as an IR code (a
// universal-remote,remote-key node in universal_remote.keymap). Like
// KEY_TOUCHPAD_SCREEN, they are matrix cells with no switch, after the
// switches in the matrix transform (universal_remote.dtsi), and they reach
// the keymap wherever it runs. The TV screen's Input tile:
#define KEY_TV_INPUT 12

// Keys whose IR codes the remote sends itself (src/remote_keys.c; the
// universal-remote,remote-key nodes in universal_remote.keymap), so they
// work without the dongle in dongle mode. The keymap binds &none here.
#define KEY_IR_VOL_UP 6
#define KEY_IR_VOL_DOWN 8
#define KEY_IR_POWER 10
