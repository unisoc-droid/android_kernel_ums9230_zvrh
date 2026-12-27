#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Repack ZVRH kernel + exact stock first-stage ramdisk into a flashless
# `fastboot boot boot.img` candidate. Never writes to a device.
set -euo pipefail

STOCK_BOOT="${STOCK_BOOT:-/home/zovrah/Projects/ki5m/tecno-ki5m/boot.img}"
KDIR="${KDIR:-/tmp/opencode/zvrh-thin-out}"
OUT="${OUT:-/tmp/opencode/zvrh-boot/boot-zvrh.img}"
WORK="${WORK:-/tmp/opencode/zvrh-boot}"
UNPACK="${WORK}/stock-unpack"

mkdir -p "${WORK}"
if [[ ! -f "${UNPACK}/ramdisk" ]]; then
    unpack_bootimg --boot_img "${STOCK_BOOT}" --out "${UNPACK}"
fi
KERNEL="${KDIR}/arch/arm64/boot/Image"
[[ -f "${KERNEL}" ]] || { echo "missing ${KERNEL}" >&2; exit 1; }
[[ "$(sha256sum "${UNPACK}/ramdisk" | cut -d' ' -f1)" == \
   "5abddbd615d5a40c2a17b82b847c32d9007476e7680fe76915a67f62c94ccbbd" ]] || {
    echo "stock ramdisk digest mismatch" >&2; exit 1;
}

mkbootimg \
    --kernel "${KERNEL}" \
    --ramdisk "${UNPACK}/ramdisk" \
    --os_version 12.0.0 --os_patch_level 2024-06 \
    --pagesize 4096 --header_version 4 \
    --output "${OUT}"

# Match stock boot.img partition size (64 MiB) with zero signature padding.
python3 - "${OUT}" <<'PY'
import sys
p = sys.argv[1]
size = 67108864
with open(p, "r+b") as f:
    cur = f.seek(0, 2)
    assert cur <= size, (cur, size)
    f.truncate(size)
PY

echo "BOOT_IMAGE=${OUT}"
sha256sum "${OUT}"
unpack_bootimg --boot_img "${OUT}" --out "${WORK}/verify-unpack"
