#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# ZVRH kernel config assembly for TECNO KI5m (V218, ums9230, 5.4.254).
#
# Uses the chosen OSS kernel source (linux 5.4.254), merges the curated
# stock-parity fragment onto sprd_qogirl6_defconfig, then runs olddefconfig
# and a 1-by-1 parity audit against the authoritative stock ikconfig.
#
# Host-only: never touches a device, never flashes, never writes outside OUT.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="${KI5M_KERNEL_SRC:-/home/zovrah/Projects/ki5m/kernel-ums9230-5.4}"
STOCK="${KI5M_STOCK_IKCONFIG:-/home/zovrah/Projects/ki5m/tecno-ki5m/bootRE/ikconfig}"
FRAGMENT="$HERE/defconfig.fragment"
EXTRA_FRAGMENT="${KI5M_EXTRA_FRAGMENT:-}"
OUT="${KI5M_KERNEL_OUT:-/tmp/opencode/zvrh-out}"
DEFCONFIG="${KI5M_DEFCONFIG:-sprd_qogirl6_defconfig}"
REPORT="${KI5M_AUDIT_JSON:-/tmp/opencode/audit-report.json}"
CODENAME="zvrh"

# Linux 5.4 Makefile overrides env CC with "$(CROSS_COMPILE)gcc" unless LLVM=1,
# and only adds --target=<triple> when CROSS_COMPILE is set. Selecting stock AOSP
# clang therefore needs PATH + LLVM=1 + LLVM_IAS=1 + CROSS_COMPILE=aarch64-linux-gnu-.
if [[ -n "${KI5M_CLANG_BIN:-}" ]]; then
  [[ -x "$KI5M_CLANG_BIN" ]] || { echo "clang not found: $KI5M_CLANG_BIN" >&2; exit 1; }
  export PATH="$(dirname "$KI5M_CLANG_BIN"):$PATH"
  export LLVM=1
  export LLVM_IAS=1
  export CROSS_COMPILE="${CROSS_COMPILE:-aarch64-linux-gnu-}"
fi

command -v make >/dev/null || { echo "make not found" >&2; exit 1; }
[[ -f "$SRC/arch/arm64/configs/$DEFCONFIG" ]] || { echo "defconfig not found: $DEFCONFIG" >&2; exit 1; }
[[ -f "$STOCK" ]] || { echo "stock ikconfig not found: $STOCK" >&2; exit 1; }

mkdir -p "$OUT"
# Base defconfig snapshot (no dependency on any prior .config in OUT).
make -C "$SRC" O="$OUT" ARCH=arm64 "$DEFCONFIG"
cp "$OUT/.config" "$OUT/.config.defconfig.bak"

# merge_config.sh must be invoked from the kernel source tree.
FRAGMENTS=("$OUT/.config.defconfig.bak" "$FRAGMENT")
if [[ -n "$EXTRA_FRAGMENT" ]]; then
  FRAGMENTS+=("$EXTRA_FRAGMENT")
fi
(cd "$SRC" && ./scripts/kconfig/merge_config.sh -m -O "$OUT" "${FRAGMENTS[@]}")
make -C "$SRC" O="$OUT" ARCH=arm64 olddefconfig

python3 "$HERE/audit_config.py" "$STOCK" "$OUT/.config" \
    --kernel-src "$SRC" --json "$REPORT" \
    > "${REPORT%.json}.txt"

make -s -C "$SRC" O="$OUT" ARCH=arm64 syncconfig >/dev/null 2>&1
RELEASE="$(make -s -C "$SRC" O="$OUT" ARCH=arm64 LOCALVERSION= kernelrelease 2>/dev/null | tail -n 1)"
echo "CODENAME=$CODENAME"
echo "KERNELRELEASE=$RELEASE"
echo "OUT=$OUT"
echo "REPORT=$REPORT"
tail -n 5 "${REPORT%.json}.txt"
