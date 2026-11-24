#!/usr/bin/env bash
set -euo pipefail
ulimit -c 0
cd "$(dirname "$0")/.."
out=$(mktemp -d /tmp/pad2-menu-flow.XXXXXXXX)
trap 'rm -rf "$out"' EXIT

# As in render-shelf.sh, compile the firmware source in a temporary host TU.
# Replace the firmware-only adapters and redirect physical scanout to host RAM.
python3 -I - "$out" <<'PY'
from pathlib import Path
import sys
s = Path('storage/Pad2ManagedMenu.h').read_text()
def cut(start, end, replacement=''):
    global s
    a = s.index(start)
    b = s.index(end, a)
    s = s[:a] + replacement + s[b:]
power = Path('storage/Pad2PowerActions.h').read_text()
labels = power[power.index('#define PAD2_POWER_ACTION_COUNT'):power.index('STATIC EFI_STATUS Pad2RunPowerAction')]
s = s.replace('#include "Pad2PowerActions.h"', labels).replace('#include "Pad2UsbMenu.h"', '')
cut('STATIC VOID Pad2ImportEntries(', 'STATIC CONST UINT8 *Pad2Entry(')
cut('STATIC VOID *Pad2ManagedDevicePath(', '#ifdef PAD2_USB_DAILY')
s = s.replace('(UINT32 *)(UINTN)0xD5100000', 'live')
Path(sys.argv[1], 'host-menu.h').write_text(s)
PY
clang -std=c11 -g -O1 -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-variable \
  -fsanitize=address,undefined -fno-sanitize-recover=all \
  -DPAD2_USB_MENU -DPAD2_USB_HOST -DPAD2_USB_FIRMWARE -DPAD2_STOCK_UFS -DPAD2_POWER_ACTIONS \
  -I. -Istorage -Iusb -I"$out" design/test-usb-menu-flow.c -o "$out/test-usb-menu-flow"
"$out/test-usb-menu-flow" "$@"
