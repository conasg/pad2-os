#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Read-only backup of every OnePlus Pad 2 partition (except userdata/super) over root adb.
# Each image is verified by comparing SHA-256 computed on the tablet and on the host.
set -u
OUT=${1:?usage: backup_partitions.sh OUTDIR}
mkdir -p "$OUT/partitions" "$OUT/gpt"
LOG="$OUT/backup.log"
SUMS="$OUT/partitions/SHA256SUMS"
: > "$SUMS"

host_sha256() {
  if command -v sha256sum >/dev/null 2>&1; then sha256sum "$1" | cut -d' ' -f1; else shasum -a 256 "$1" | cut -d' ' -f1; fi
}
host_filesize() {
  stat -c %s "$1" 2>/dev/null || stat -f %z "$1"
}

adb root >/dev/null 2>&1; sleep 2; adb wait-for-device
[[ $(adb shell id -u | tr -d '\r') == 0 ]] || { echo "need root adb" | tee -a "$LOG"; exit 1; }

# name -> block device map and sizes, for the record
adb shell 'cd /dev/block/by-name; for p in *; do b=$(basename $(readlink -f $p)); echo "$p /dev/block/$b $(cat /sys/class/block/$b/size)"; done' \
  | tr -d '\r' > "$OUT/partition-map.txt"

fail=0
while read -r name dev sectors; do
  case $name in userdata|super|sd?) continue ;; esac
  img="$OUT/partitions/$name.img"
  dev_sum=$(adb shell "sha256sum $dev" </dev/null | tr -d '\r' | cut -d' ' -f1)
  adb exec-out "dd if=$dev bs=4194304 2>/dev/null" </dev/null > "$img"
  host_sum=$(host_sha256 "$img")
  size=$(host_filesize "$img")
  if [[ $dev_sum == $host_sum && $size == $((sectors * 512)) ]]; then
    echo "$host_sum  $name.img" >> "$SUMS"
    echo "OK   $name ($size bytes)" >> "$LOG"
  else
    echo "FAIL $name dev=$dev_sum host=$host_sum size=$size expected=$((sectors * 512))" | tee -a "$LOG"
    fail=$((fail + 1))
  fi
done < "$OUT/partition-map.txt"

# Partition tables: whole small LUNs, and primary + backup GPT of the large ones (4 KiB UFS sectors).
for lun in sdb sdc sdd; do
  adb exec-out "dd if=/dev/block/$lun bs=4194304 2>/dev/null" > "$OUT/gpt/$lun-full.img"
done
for lun in sda sde sdf; do
  blocks=$(( $(adb shell "cat /sys/block/$lun/size" | tr -d '\r') / 8 ))
  adb exec-out "dd if=/dev/block/$lun bs=4096 count=6 2>/dev/null" > "$OUT/gpt/$lun-gpt-primary.img"
  adb exec-out "dd if=/dev/block/$lun bs=4096 skip=$((blocks - 5)) count=5 2>/dev/null" > "$OUT/gpt/$lun-gpt-backup.img"
done
(cd "$OUT/gpt" && for f in *.img; do echo "$(host_sha256 "$f")  $f"; done > SHA256SUMS)

echo "done: $(grep -c '^OK' "$LOG") ok, $fail failed" | tee -a "$LOG"
