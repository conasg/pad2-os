#!/bin/sh
# Host test of Pad2KpocFlag.h against this unit's saved sdf GPT and flag block.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$here/../../..
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
# PAD2_PROBE_MEDIA, Pad2ProbeSameMedia and Pad2ProbeReadGpt, exactly as the firmware uses them.
sed -n '/^typedef struct {$/,/^  return EFI_ERROR(M->LastReadStatus);$/p' "$here/Pad2StandardStorageProbe.h" > "$tmp/probe-snippet.h"
echo '}' >> "$tmp/probe-snippet.h"
cc -std=c11 -fshort-wchar -fsanitize=address,undefined -Wall -Wextra -Wno-unused-function \
   -I"$here" -I"$tmp" "$here/test-kpoc-flag.c" -o "$tmp/test-kpoc-flag"
"$tmp/test-kpoc-flag" "$root/build/uefi-installed-gpt-20261113/sdf-primary.bin" \
  "$root/build/uefi-installed-gpt-20261113/sdf-backup.bin" \
  "$root/build/uefi-boot-mode-20261116/kpoc-flag/oplusreserve1-block1162-before.bin"
