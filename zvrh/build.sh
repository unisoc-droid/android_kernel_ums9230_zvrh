#!/usr/bin/env bash
# KI5m 5.4.254-zvrh kernel + boot.img build (host only)
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="$(cd "$HERE/.." && pwd)"
GIT_COMMON="$(git -C "$SRC" rev-parse --path-format=absolute --git-common-dir 2>/dev/null || true)"
PROJECTS="${KI5M_PROJECTS:-$(cd "$(dirname "$(dirname "${GIT_COMMON:-/home/zovrah/Projects/android_kernel_ums9230_zvrh/.git}")")" && pwd)}"

CLANG_BIN="${KI5M_CLANG_BIN:-/tmp/opencode/clang-r416183b/bin}"
SSL_ROOT="${KI5M_OPENSSL_ROOT:-/tmp/opencode/libssl-dev/root}"
STOCK_BOOT="${KI5M_STOCK_BOOT:-$PROJECTS/stock/ki5m-stock/boot.img}"
STOCK_IKCONFIG="${KI5M_STOCK_IKCONFIG:-}"
DEFCONFIG="${KI5M_DEFCONFIG:-sprd_qogirl6_defconfig}"
JOBS="${KI5M_JOBS:-4}"

if [[ -e "$SRC/drivers/kernelsu" && -f "$SRC/zvrh/defconfig.custom.fragment" ]]; then
  MODE=custom
else
  MODE=vanilla
fi
OUT="${KI5M_KERNEL_OUT:-$PROJECTS/.zvrh-build/$MODE-out}"
BOOT_OUT="${KI5M_BOOT_OUT:-$PROJECTS/.zvrh-build/$MODE-boot.img}"

[[ -d "$CLANG_BIN" ]] || { echo "clang toolchain missing: $CLANG_BIN" >&2; exit 1; }
[[ -f "$STOCK_BOOT" ]] || { echo "stock boot.img missing: $STOCK_BOOT" >&2; exit 1; }

export PATH="$CLANG_BIN:/usr/bin:/bin"
export LLVM=1 LLVM_IAS=1 CROSS_COMPILE=aarch64-linux-gnu-
export HOSTCFLAGS="-I$SSL_ROOT/usr/include -I$SSL_ROOT/usr/include/x86_64-linux-gnu"
export HOSTLDFLAGS="-L$SSL_ROOT/usr/lib/x86_64-linux-gnu"

if [[ -z "$STOCK_IKCONFIG" ]]; then
  STOCK_IKCONFIG="$OUT/stock-ikconfig"
  mkdir -p "$OUT"
  "$SRC/scripts/extract-ikconfig" "$STOCK_BOOT" > "$STOCK_IKCONFIG"
fi
[[ -s "$STOCK_IKCONFIG" ]] || { echo "stock ikconfig empty" >&2; exit 1; }
[[ "$(sha256sum "$STOCK_IKCONFIG" | cut -d' ' -f1)" == \
   "9786ab6a377a321ab036d5e80e18fc5e86097ac939092105667e1167acc6154d" ]] || {
  echo "stock ikconfig digest mismatch" >&2; exit 1;
}

mkdir -p "$OUT"
make -C "$SRC" O="$OUT" ARCH=arm64 "$DEFCONFIG" >/dev/null
./scripts/config --file "$OUT/.config" --enable THINLTO --set-str LOCALVERSION '-zvrh' --disable LOCALVERSION_AUTO
if [[ "$MODE" == custom ]]; then
  while IFS= read -r line; do
    [[ -z "$line" || "$line" == \#* ]] && continue
    key="${line%%=*}"; val="${line#*=}"
    case "$val" in
      y) ./scripts/config --file "$OUT/.config" --enable  "$key" ;;
      n) ./scripts/config --file "$OUT/.config" --disable "$key" ;;
      *) ./scripts/config --file "$OUT/.config" --set-str  "$key" "$val" ;;
    esac
  done < "$HERE/defconfig.custom.fragment"
fi
make -C "$SRC" O="$OUT" ARCH=arm64 LOCALVERSION= olddefconfig >/dev/null

EXTRA=()
if [[ "$MODE" == custom ]]; then
  EXTRA=(KSU_VERSION_OVERRIDE=33768 KSU_VERSION_TAG_OVERRIDE=v3.4.2-413-g32cfed95)
fi
make -C "$SRC" O="$OUT" ARCH=arm64 LOCALVERSION= "${EXTRA[@]}" -j"$JOBS" Image modules

KERNEL="$OUT/arch/arm64/boot/Image"
CAND="$OUT/boot-candidate.img"
python3 "$HERE/repack_boot.py" --stock-boot "$STOCK_BOOT" --kernel "$KERNEL" --output "$CAND"
python3 "$HERE/attach_avb_boot_vbmeta.py" --stock-boot "$STOCK_BOOT" --candidate "$CAND" --output "$BOOT_OUT"

echo "MODE=$MODE"
echo "KERNELRELEASE=$(cat "$OUT/include/config/kernel.release")"
echo "IMAGE=$KERNEL"
echo "BOOT_IMAGE=$BOOT_OUT"
sha256sum "$KERNEL" "$BOOT_OUT"
