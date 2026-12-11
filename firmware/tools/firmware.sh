#!/usr/bin/env bash
# Builds and flashes the firmware. The VS Code tasks (.vscode/tasks.json) run
# this, with the variables below set at the top of that file; from a shell,
# set them in the environment:
#
#   REMOTE_SHIELD=universal_remote DONGLE_MODE=y tools/firmware.sh build remote
#
# Usage: firmware.sh build|flash remote|dongle|reset-remote|reset-dongle
#        firmware.sh build all
#
#   remote        the remote, configured by the variables below
#   dongle        the USB dongle the remote connects through in dongle mode
#   reset-remote  settings_reset for the remote, which clears its bonds
#   reset-dongle  settings_reset for the dongle
#   all           (build only) every remote revision both ways, the dongle and
#                 both settings_resets, without USB logging
#
# Variables:
#   REMOTE_SHIELD  universal_remote (rev 1) or universal_remote_rev2
#                  (default universal_remote_rev2)
#   DONGLE_MODE    y: the remote connects to the host through the dongle
#                  (the dongle-mode snippet); n: on its own (default n).
#                  Flash reset-remote and reset-dongle before switching.
#   USB_LOGGING    y: log over USB (the zmk-usb-logging snippet), to the
#                  remote's own USB port, or the dongle's (default n)
#
# Each configuration builds in a directory of its own under zmk/app/build, so
# switching between them doesn't rebuild from scratch.

set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
west="$root/.venv/bin/west"
# Build steps that run `python3` themselves, such as ZMK Studio's nanopb
# generator on the dongle (which needs the venv's protobuf package), get the
# venv's.
export PATH="$root/.venv/bin:$PATH"

REMOTE_SHIELD=${REMOTE_SHIELD:-universal_remote_rev2}
DONGLE_MODE=${DONGLE_MODE:-n}
USB_LOGGING=${USB_LOGGING:-n}

REMOTE_BOARD="nice_nano//zmk"
REMOTE_UF2_BOARD_ID="nRF52840-nicenano"
DONGLE_BOARD="nrf52840_mdk_usb_dongle"
# The Board-ID line of INFO_UF2.TXT on the dongle's bootloader drive.
DONGLE_UF2_BOARD_ID="nRF52840-MDK-USB-DONGLE"

usage() {
    sed -n '8,16p' "$0" | sed 's/^# \{0,1\}//' >&2
    exit 2
}

yes_no() { # name value
    case "$2" in
    y | n) ;;
    *)
        echo "error: $1 must be y or n, not '$2'" >&2
        exit 2
        ;;
    esac
}

yes_no DONGLE_MODE "$DONGLE_MODE"
yes_no USB_LOGGING "$USB_LOGGING"
case "$REMOTE_SHIELD" in
universal_remote | universal_remote_rev[0-9]*) ;;
*)
    echo "error: REMOTE_SHIELD must be universal_remote or universal_remote_rev<n>, not '$REMOTE_SHIELD'" >&2
    exit 2
    ;;
esac

# Sets board, shield, dir (relative to zmk/app), snippets and uf2_board_id for
# a target, with the given dongle mode and logging.
configure() { # target dongle_mode usb_logging
    local target=$1 dongle_mode=$2 usb_logging=$3
    snippets=()
    case "$target" in
    remote)
        board=$REMOTE_BOARD
        shield=$REMOTE_SHIELD
        dir=build/$REMOTE_SHIELD
        uf2_board_id=$REMOTE_UF2_BOARD_ID
        if [ "$dongle_mode" = y ]; then
            snippets+=(dongle-mode)
            dir+=_dongle_mode
        fi
        ;;
    dongle)
        board=$DONGLE_BOARD
        shield=universal_remote_dongle
        dir=build/universal_remote_dongle
        uf2_board_id=$DONGLE_UF2_BOARD_ID
        snippets+=(studio-rpc-usb-uart)
        ;;
    reset-remote)
        board=$REMOTE_BOARD
        shield=settings_reset
        dir=build/settings_reset
        uf2_board_id=$REMOTE_UF2_BOARD_ID
        ;;
    reset-dongle)
        board=$DONGLE_BOARD
        shield=settings_reset
        dir=build/settings_reset_dongle
        uf2_board_id=$DONGLE_UF2_BOARD_ID
        ;;
    *) usage ;;
    esac

    if [ "$usb_logging" = y ] && [[ "$target" != reset-* ]]; then
        snippets+=(zmk-usb-logging)
        dir+=_logging
    fi
}

build() { # target dongle_mode usb_logging
    configure "$@"
    echo "== Building $shield for $board${snippets[*]:+ with ${snippets[*]}} in zmk/app/$dir"

    local snippet_args=()
    for s in "${snippets[@]}"; do
        snippet_args+=(-S "$s")
    done

    (
        cd "$root/zmk/app"
        "$west" build -p auto -d "$dir" -b "$board" "${snippet_args[@]}" -- \
            -DSHIELD="$shield" \
            -DZMK_CONFIG="$root/config" \
            -DZMK_EXTRA_MODULES="$root;$root/zephyr-dt-lvgl;$root/zmk-ir;$root/zmk-pointing-acceleration"
    )
}

flash() { # target
    configure "$1" "$DONGLE_MODE" "$USB_LOGGING"
    "$root/tools/flash_uf2.sh" "$root/zmk/app/$dir/zephyr/zmk.uf2" "$uf2_board_id"
}

[ $# -eq 2 ] || usage
action=$1
target=$2

case "$action" in
build)
    "$root/tools/apply_patches.sh"
    if [ "$target" = all ]; then
        for shield in universal_remote universal_remote_rev2; do
            for mode in n y; do
                REMOTE_SHIELD=$shield build remote "$mode" n
            done
        done
        build dongle n n
        build reset-remote n n
        build reset-dongle n n
    else
        build "$target" "$DONGLE_MODE" "$USB_LOGGING"
    fi
    ;;
flash)
    flash "$target"
    ;;
*) usage ;;
esac
