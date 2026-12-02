#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Creates the UEFI Shelf's 100% open-source Mu-Silicium source tree (zero
# proprietary Qualcomm DXE blobs) in a new Docker volume used by uefi/build.py.
#
#   uefi/mu/make-mu-tree.sh VOLUME
#
# Volume layout: /uefi (the tree) and /venv (its Python environment).
#  - Mu-Silicium at MU_COMMIT with its open-source submodules (Binaries excluded)
#  - uefi/mu/patches/mu-menu.patch and basecore-menu.patch
#  - added files: caihongPkg (open-source FdtRamManagerLib + Pad2SmBiosTableLib),
#    menu seed sources, Sec, basecore-added
#  - Resources: uefi-caihong's caihong.dtb at UEFI_CAIHONG_COMMIT; caihong.toml
#  - /venv: Python from the builder image with uefi/mu/mu-venv.txt; stuart's
#    external dependencies are fetched once here
# Needs network (git, pip). Uses the builder image uefi/build.py pins.
set -euo pipefail
cd "$(dirname "$0")/../.."
VOL=${1:?usage: make-mu-tree.sh VOLUME}
BUILDER=${BUILDER:-pad2-uefi-test-builder:20261111}
if ! docker image inspect "$BUILDER" >/dev/null 2>&1; then
  docker build -t "$BUILDER" uefi/docker
fi
MU_URL=https://github.com/Project-Silicium/Mu-Silicium.git
MU_COMMIT=3aa95a72d469234755e2bcf2841ec6c0e83863e9
UEFI_CAIHONG_URL=https://github.com/Axiang-dev/uefi-caihong.git
UEFI_CAIHONG_COMMIT=ab99def46d0389743cc95ba2645221373768f2a7
DTB_SHA256=ebea1b5ab79fd8c277d526c88607924408b5b9025010021dae6010c33df364e4
if docker volume inspect "$VOL" >/dev/null 2>&1; then echo "refusing existing volume $VOL" >&2; exit 1; fi
docker volume create "$VOL" >/dev/null
trap 'docker volume rm -f "$VOL" >/dev/null 2>&1 || true' ERR
docker run --rm -v "$VOL:/v" -v "$PWD/uefi:/src:ro" "$BUILDER" bash -euo pipefail -c '
git config --global --add safe.directory "*"
git clone -q '"$MU_URL"' /v/uefi
cd /v/uefi
git checkout -q '"$MU_COMMIT"'
for s in $(git config -f .gitmodules --get-regexp "\.path$" | cut -d" " -f2 | grep -vx Binaries); do
  git submodule update -q --init --recursive "$s"
done
git apply /src/mu/patches/mu-menu.patch
git -C Mu_Basecore apply /src/mu/patches/basecore-menu.patch

MU=/src/mu
B=Silicon/Silicium/SiliciumPkg/Library/BootManagerLib
for f in Pad2DxeTrace.h Pad2Font.h Pad2JumpAndroid.S Pad2Keys.c Pad2Markers.h \
         Pad2MenuRender.h Pad2RamBoot.c; do cp $MU/seed/$f $B/$f; done
for f in Pad2MenuPolicy.h Pad2Payload.h; do cp /src/src/menu/$f $B/$f; done
cp -r $MU/Sec/. Silicon/Silicium/SiliciumPkg/Sec/
cp -r $MU/basecore-added/. Mu_Basecore/
mkdir -p Platforms/OnePlus && cp -r $MU/caihongPkg Platforms/OnePlus/caihongPkg
find Platforms/OnePlus/caihongPkg -name __pycache__ -prune -exec rm -rf {} +
cp $MU/Resources/Configs/caihong.toml Resources/Configs/caihong.toml

git clone -q '"$UEFI_CAIHONG_URL"' /tmp/uefi-caihong
git -C /tmp/uefi-caihong show '"$UEFI_CAIHONG_COMMIT"':Resources/DTBs/caihong.dtb > Resources/DTBs/caihong.dtb
echo "'"$DTB_SHA256"'  Resources/DTBs/caihong.dtb" | sha256sum -c --quiet

python3 -m venv /v/venv
/v/venv/bin/pip install -q --no-deps -r /src/mu/mu-venv.txt
PATH=/v/venv/bin:$PATH /v/venv/bin/python Platforms/OnePlus/caihongPkg/DeviceBuild.py --update -t RELEASE >/dev/null
echo "tree: $(git rev-parse HEAD), Mu_Basecore $(git -C Mu_Basecore rev-parse HEAD)"
'
echo "created $VOL"
