#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Build an ath12k board-2.bin for caihong's WCN7850 from one board data file.

ath12k asks for board-2.bin before board.bin, and linux-firmware's board-2.bin has
an entry for this chip (17cb:1107, subsystem 17cb:1107, board_id 255), so a board.bin
alone is never read. This writes a board-2.bin of our own (installed under
/lib/firmware/updates/, which the kernel searches first) holding:
  - a board entry: BOARD_DATA, under the exact board name ath12k builds on caihong
    and the fallback name without PCI ids (ath12k_core_fetch_bdf)
  - a regdb entry "bus=pci" (ath12k_core_fetch_regdb; a missing regdb is fatal):
    REGDB, or with --regdb-from, the "bus=pci" regdb entry of another board-2.bin

  ath12k-board2.py BOARD_DATA (REGDB | --regdb-from BOARD2) OUT
"""
import struct
import sys

MAGIC = b"QCA-ATH12K-BOARD\0"
BOARD, REGDB = 0, 1          # enum ath12k_bd_ie_type
NAME, DATA = 0, 1            # enum ath12k_bd_ie_board_type / _regdb_type
NAMES = [b"bus=pci,vendor=17cb,device=1107,subsystem-vendor=17cb,subsystem-device=1107,"
         b"qmi-chip-id=2,qmi-board-id=255",
         b"bus=pci,qmi-chip-id=2,qmi-board-id=255"]


def ie(t, data):
    return struct.pack("<II", t, len(data)) + data + b"\0" * (-len(data) % 4)


def ies(buf, off=0):
    while off + 8 <= len(buf):
        t, n = struct.unpack_from("<II", buf, off)
        yield t, buf[off + 8:off + 8 + n]
        off += 8 + n + (-n % 4)


def regdb_from(path):
    d = open(path, "rb").read()
    assert d.startswith(MAGIC), f"{path}: not a board-2.bin"
    for t, body in ies(d, (len(MAGIC) + 3) & ~3):
        if t != REGDB:
            continue
        sub = list(ies(body))
        if (NAME, b"bus=pci") in sub:
            return next(v for s, v in sub if s == DATA)
    raise SystemExit(f"{path}: no bus=pci regdb entry")


def main(argv):
    if len(argv) == 5 and argv[2] == "--regdb-from":
        board_path, regdb, out = argv[1], regdb_from(argv[3]), argv[4]
    elif len(argv) == 4:
        board_path, regdb, out = argv[1], open(argv[2], "rb").read(), argv[3]
    else:
        raise SystemExit(__doc__)
    board = open(board_path, "rb").read()
    assert board[:4] == b"\x7fELF", f"{board_path}: not an ELF board data file"
    b = b"".join(ie(NAME, n) for n in NAMES) + ie(DATA, board)
    r = ie(NAME, b"bus=pci") + ie(DATA, regdb)
    with open(out, "wb") as f:
        f.write(MAGIC + b"\0" * (-len(MAGIC) % 4) + ie(BOARD, b) + ie(REGDB, r))
    print(f"{out}: board data {len(board)} bytes, regdb {len(regdb)} bytes")


if __name__ == "__main__":
    main(sys.argv)
