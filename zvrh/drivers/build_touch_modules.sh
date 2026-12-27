#!/usr/bin/env bash
# Build both OSS touch driver options against the ZVRH kernel and check
# contract parity against stock adaptive-ts.ko (read-only host checks).
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
export PATH="/tmp/opencode/tools-bc/bin:/tmp/opencode/toolchain/clang-r416183b/bin:$PATH"
export PKG_CONFIG_PATH="/usr/lib/openssl-3/pkgconfig"
export LLVM=1 LLVM_IAS=1 CROSS_COMPILE=aarch64-linux-gnu-

KSRC="${KSRC:-/home/zovrah/Projects/ki5m/kernel-ums9230-5.4}"
KDIR="${KDIR:-/tmp/opencode/zvrh-thin-out}"
STOCK="${STOCK:-/tmp/opencode/stock-ko/adaptive-ts.ko}"

if [[ ! -f "$KDIR/Module.symvers" ]]; then
  echo "ERROR: $KDIR/Module.symvers missing; complete the main ZVRH build first" >&2
  exit 1
fi

echo "=== 1. clean-room rewrite ==="
make -C "$HERE/zvrh_touch" KSRC="$KSRC" KDIR="$KDIR"
echo "=== 2. exact-parity GPL-2.0 module ==="
make -C "$HERE/adaptive_ts_gpl" KSRC="$KSRC" KDIR="$KDIR"

CLEAN="$HERE/zvrh_touch/zvrh_nt36xxx.ko"
GPL="$HERE/adaptive_ts_gpl/.build/adaptive_ts.ko"

echo "=== 3. contract parity ==="
python3 - "$STOCK" "$CLEAN" "$GPL" <<'PY'
import subprocess, sys, re

def modinfo(path):
    return subprocess.check_output(['modinfo', path], text=True, errors='replace')

def aliases(path):
    out = subprocess.check_output(['strings', path], text=True, errors='replace')
    keys = ('adaptive-touchscreen', 'ats_nt36xxx', 'adaptive_ts_drv',
            'adaptive_ts_spi_drv', 'adaptive_ts', 'tp_vendor_id',
            'novatek,spi-rd-fast-addr', 'novatek,swrst-n8-addr',
            'tp_avdd_supply', 'touch,irq-gpio', 'touch,reset-gpio')
    return {k for k in keys if k in out}

stock, clean, gpl = sys.argv[1:4]
si, ci, gi = modinfo(stock), modinfo(clean), modinfo(gpl)
print('stock vermagic :', re.search(r'^vermagic:\s*(.+)$', si, re.M).group(1))
print('clean vermagic :', re.search(r'^vermagic:\s*(.+)$', ci, re.M).group(1))
print('gpl   vermagic :', re.search(r'^vermagic:\s*(.+)$', gi, re.M).group(1))
print('stock aliases  :', sorted(aliases(stock)))
print('clean aliases  :', sorted(aliases(clean)))
print('gpl   aliases  :', sorted(aliases(gpl)))

stock_desc = re.findall(r'^description:\s*(.+)$', si, re.M)
gpl_desc = re.findall(r'^description:\s*(.+)$', gi, re.M)
print('description parity (GPL vs stock):',
      f'{len(set(gpl_desc) & set(stock_desc))}/{len(stock_desc)} exact')
if set(gpl_desc) != set(stock_desc):
    print('  note: stock adds "Spreadtrum dummy touchscreen driver" (not in OSS GPL dump)')
PY
