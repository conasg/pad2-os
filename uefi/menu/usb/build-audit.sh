#!/bin/sh
set -eu
# Usage: build-audit.sh UEFI_INCLUDE_ROOT OUTPUT_DIRECTORY
headers=$1
output=$2
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
mkdir -p "$output"
clang -target aarch64-unknown-windows-msvc -ffreestanding -fshort-wchar -fno-stack-protector -Wall -Werror -Wno-pragma-pack -I"$headers" -I"$headers/AArch64" -c "$here/UsbBootAudit.c" -o "$output/UsbBootAudit.obj"
lld-link /subsystem:efi_application /entry:EfiMain /nodefaultlib /machine:arm64 /out:"$output/USB-AUDIT.EFI" "$output/UsbBootAudit.obj"
