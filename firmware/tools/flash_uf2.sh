#!/usr/bin/env bash
# Copy a UF2 image onto a mounted UF2 bootloader drive (no west/CMake involved).
# Usage: flash_uf2.sh <file.uf2> [board-id] [timeout-seconds]
set -euo pipefail

uf2="${1:?usage: flash_uf2.sh <file.uf2> [board-id] [timeout-seconds]}"
board_id="${2:-nRF52840-nicenano}"
timeout="${3:-60}"

[[ -f "$uf2" ]] || { echo "error: $uf2 not found (build first)" >&2; exit 1; }

find_drive() {
    local info
    for info in /run/media/"$USER"/*/INFO_UF2.TXT /media/"$USER"/*/INFO_UF2.TXT; do
        [[ -f "$info" ]] && grep -q "Board-ID: $board_id" "$info" && { dirname "$info"; return 0; }
    done
    return 1
}

drive=""
for ((i = 0; i < timeout; i++)); do
    drive="$(find_drive)" && break
    ((i == 0)) && echo "Waiting for $board_id bootloader drive (double-tap reset)..."
    sleep 1
done
if [[ -z "$drive" ]]; then
    echo "error: no $board_id drive mounted after ${timeout}s" >&2
    for info in /run/media/"$USER"/*/INFO_UF2.TXT /media/"$USER"/*/INFO_UF2.TXT; do
        [[ -f "$info" ]] && echo "  found $(dirname "$info"): $(grep -m1 '^Board-ID:' "$info" || echo 'no Board-ID')" >&2
    done
    exit 1
fi

echo "Copying $(basename "$uf2") -> $drive"
cp "$uf2" "$drive/"
# The board reboots as soon as the image is written, so sync may fail; that's fine.
sync "$drive" 2>/dev/null || true
echo "Done."
