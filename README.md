# ZVRH 5.4.254 kernel — TECNO KI5m (UMS9230 / qogirl6)

Proven-booting source backup for **TECNO KI5m V218** (`Z2458` / `P606F17`,
UMS9230 / qogirl6, Android 12, Virtual A/B), kernel release **`5.4.254-zvrh`**.

This is the exact tree that booted on device `104263737C100267` with
`uname -r = 5.4.254-zvrh (#8 SMP PREEMPT Fri Dec 25 16:18:15 WIB 2026)`,
`sys.boot_completed=1`, `dev.bootcomplete=1`, SELinux Enforcing, 183 modules,
zero kernel log errors.

## Provenance / history

- Upstream base: `notedphy/android_kernel_ums9230@ZTMY`
  (`dae0e830c`, Linux 5.4.254, `sprd_qogirl6_defconfig`).
- Three clean-room GPL-2.0 stability commits on top (kept intact in history):
  - `263f5217c` — zram hybridswap gate, gsp_r9p0 default regamma LUT,
    removal of unused OPLUS charge/gauge hooks.
  - `5cdd29bdb` — guard `sprd_serial` ERR_PTR clock in `sprd_pm` / `sprd_clk_init`
    (panic #1 fix).
  - `c9bd60e1d` — enable UART EB via `uart-eb-syscon` in `sprd_serial`
    with `-EPROBE_DEFER` (panic #2 fix). **This commit is the proven-booting HEAD.**
- Tag `zvrh-5.4.254-proven` points to `c9bd60e1d`.
- `zvrh/` holds the host-only config assembly, audit scripts, clean-room GPL
  module sources, patches and boot-image builders used to produce the boot image.

License: kernel tree GPL-2.0; `zvrh/` helper scripts Apache-2.0 / GPL-2.0 as
marked in each file. No stock proprietary `.ko` binaries are included.

## Build (host-only, reproducible)

Toolchain: AOSP clang `r416183b`, `aarch64-linux-gnu-` binutils,
`LLVM=1 LLVM_IAS=1`. ThinLTO only (full LTO OOMs on a 15 GiB host).

```bash
export KI5M_KERNEL_SRC="$PWD"
export KI5M_STOCK_IKCONFIG=/path/to/stock/ikconfig
export KI5M_KERNEL_OUT="$HOME/ki5m-build/zvrh-254-out"
export KI5M_AUDIT_JSON="$HOME/ki5m-build/audit-254.json"
export KI5M_CLANG_BIN=/path/to/clang-r416183b/bin/clang

# 1. Assemble config + strict stock parity audit
bash zvrh/build_config.sh

# 2. Build kernel + modules
make -C "$KI5M_KERNEL_SRC" O="$KI5M_KERNEL_OUT" ARCH=arm64 \
  LLVM=1 LLVM_IAS=1 CROSS_COMPILE=aarch64-linux-gnu- \
  LOCALVERSION= -j2 Image modules

# 3. Assemble flashless boot image (exact stock first-stage ramdisk)
export KDIR="$KI5M_KERNEL_OUT" \
       STOCK_BOOT=/path/to/stock/boot.img \
       OUT="$HOME/ki5m-build/boot-zvrh-254.img" \
       WORK="$HOME/ki5m-build/boot-work"
bash zvrh/build_boot_image.sh

# 4. Restore stock AVB0 vbmeta + AVBf footer (required for vbmeta chain)
python3 zvrh/attach_avb_boot_vbmeta.py \
  --stock-boot /path/to/stock/boot.img \
  --candidate "$OUT" \
  --output "$HOME/ki5m-build/boot-zvrh-254-avb.img"
sha256sum -c SHA256SUMS.txt  # optional verification of delivered images
```

`zvrh/audit_config.py --strict` and `zvrh/inventory_modules.py --strict`
and `zvrh/dts_contract.py --strict` all exit 0 on this tree.

## Proven device state (read-only record)

```
ro.product.model           = Z2458
ro.product.device          = P606F17
ro.boot.slot_suffix        = _a
ro.boot.dynamic_partitions = true
ro.boot.verifiedbootstate  = orange
ro.boot.flash.locked       = 0
ro.boot.vbmeta.device_state= unlocked
uname -r                   = 5.4.254-zvrh
```

Original device recovery used the TOS `dis_avb` 4-byte patch
(`0x6df90` → `00008052` in `trustos_a`/`trustos_b`) plus a zeroed `misc`
partition; with unlocked bootloader and restored AVB0/AVBf, U-Boot reports
`avb slot verify OK!`, `enter mode normal`.

## Notes

- Upstream remote is renamed to `upstream` (local clone origin); no push has
  been made. Add your own GitHub remote when ready:
  ```bash
  git remote add origin https://github.com/<you>/<repo>.git
  git push -u origin zvrh-5.4.254-booting --tags
  ```
- `fastboot` on this device requires slot-suffixed partition names
  (`boot_a`, `boot_b`, `vendor_boot_a`, `vendor_boot_b`); un-suffixed
  `getvar partition-size:boot` returns `get partition info fail`.
- `misc` containing `boot-recovery` BCB will force recovery/fastboot loop;
  clear `misc` when recovering a stuck device.
