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
