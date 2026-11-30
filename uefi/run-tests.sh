#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Run all offline host C and Python unit tests for the OnePlus Pad 2 UEFI
# boot menu, boot-entry store, Qualcomm DXE shim logic, and UKI tooling.
set -euo pipefail

UEFI=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$UEFI/.." && pwd)
TMP=$(mktemp -d "${TMPDIR:-/tmp}/pad2-uefi-tests.XXXXXX")
trap 'rm -rf "$TMP"' EXIT

INC=(
  "-I$UEFI/src/menu"
  "-I$UEFI/src/storage"
  "-I$UEFI/src/usb"
  "-I$UEFI/src/shutdown"
  "-I$UEFI/shims"
)

passed=0

run_c_test() {
  local name=$1
  local exe="$TMP/$name"
  cc -O2 -Wall -Wextra -Werror -fsanitize=address,undefined \
    "${INC[@]}" "$UEFI/tests/${name}.c" -o "$exe"
  "$exe" >/dev/null
  echo "PASS [C]  $name"
  passed=$((passed + 1))
}

run_py_test() {
  local name=$1
  shift
  python3 "$UEFI/tests/${name}.py" "$@" >/dev/null
  echo "PASS [Py] $name"
  passed=$((passed + 1))
}

# Standalone C unit tests
for t in \
  test-menu-policy \
  test-sha256 \
  test-usb-dma \
  test-usb-path \
  test-usb-power-protocol \
  test-delivery \
  test-submit \
  test-vcs-registry
do
  run_c_test "$t"
done

# Python + ASan/UBSan C boot-entry store tests
run_py_test test-boot-store     --output-dir "$TMP/boot-store"
run_py_test test-boot-default   --output     "$TMP/boot-default"
run_py_test test-boot-remove    --output     "$TMP/boot-remove"
run_py_test test-append-entry   --output     "$TMP/append-entry"
run_py_test test-managed-entries --output-dir "$TMP/managed-entries"

# UKI install/pruning end-to-end test (exercises verify-uki.py, managed-entries.py, boot-store-tool)
python3 "$ROOT/cli/caihong-boot/test-caihong-uki.py" >/dev/null
echo "PASS [Py] cli/caihong-boot/test-caihong-uki"
passed=$((passed + 1))

echo "All $passed UEFI host tests passed."
