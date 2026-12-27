# ZVRH second-boot panic: `uart-eb-syscon` gate never enabled (fixed)

## Evidence
After commit `5cdd29bdb` (ERR_PTR clock guard) was flashed to `boot_a`/`boot_b`
(`/tmp/opencode/zvrh-boot/boot-zvrh-fixed.img`, SHA
`6dc5f2e12ffbaed500ea9b4d5d8bf1b6665403945bde9c3764abb0f70983e2eb`,
ZVRH `#7`), `/tmp/opencode/dl/sysdumpdb_run3.bin` shows
`Linux version 5.4.254-zvrh ... #7` and no `clk_prepare` fault, but:
```
[<...>] arm64_serror_panic+0x74/0x80
[<...>] do_serror+0x15c/0x16c
[<...>] el1_error+0xbc/0x160
[<...>] uart_add_one_port+0x464/0x5dc
[<...>] sprd_probe+0x2fc/0x488
```
`uart_add_one_port+0x464` (`0xffffffc010867358`) is
`ldr x0, [x19, #256]` then `ldrb w8, [x0, #64]`; the SError is an
asynchronous external abort from the previous `blr x23` call
(`ops->startup` = `sprd_startup`, first `serial_out(port, SPRD_CTL2, ...)`).

## Root cause (DT vs driver mismatch)
Stock DTB actually loaded on KI5m (`/tmp/opencode/dl/stock-device.dts`,
extracted from `stock-device.dtb`, Unisoc 64-byte header):
```
syscon@20000000 {
    compatible = "sprd,ums9230-glbregs\0syscon";
    reg = <0x0 0x20000000 0x0 0x3000>;
    phandle = <0x02>;
};
serial@0x200a0000 {
    compatible = "sprd,ums9230-uart\0sprd,sc9836-uart";
    source-base = <0x20010024>;
    uart-eb-syscon = <0x02 0x00 0x4000>;
    clocks = <0x03>;              /* ext-26m fixed clock, NO clock-names */
    status = "okay";
};
```
`serial@0x200b0000` uses `uart-eb-syscon = <0x02 0x00 0x8000>` and
`serial@0x200c0000` uses `<0x02 0x00 0x10000>`.

Our `sprd_serial.c` asked for `devm_clk_get(..., "enable"/"uart"/"source")`.
None of those named clocks exist in stock DT (`clocks = <&ext_26m>` only),
so `u->clk = NULL` and **no code ever set the UART EB bit** in
`syscon@20000000`. Any UART MMIO access to an ungated port therefore raises
an external abort (SError).

## Clean-room fix (GPL-2.0, no overclock, no NV/property write)
Local kernel commit `c9bd60e1d`:
- Include `<linux/mfd/syscon.h>` and `<linux/regmap.h>`; add
  `eb_regmap`, `eb_offset`, `eb_mask` to `struct sprd_uart_port`.
- In `sprd_clk_init()` (before any early return), parse
  `uart-eb-syscon` with `syscon_regmap_lookup_by_phandle_args(..., 2, args)`
  and set the EB bit with
  `regmap_update_bits(rm, args[0], args[1], args[1])`.
- In `sprd_pm()` on `UART_PM_STATE_ON`, re-assert the EB bit if present.
- Propagate `-EPROBE_DEFER` from `sprd_clk_init()` in `sprd_probe()`.

`CONFIG_MFD_SYSCON=y`, `CONFIG_REGMAP_MMIO=y`, and `syscon_init()`
(`postcore_initcall`) are already present, so the regmap is ready before
`sprd_platform_driver_init()` (`device_initcall`).

## Build and flash
- Kernel `#8 SMP PREEMPT Fri Dec 25 16:18:15 WIB 2026`, ThinLTO `Image` PASS.
- Boot image `/tmp/opencode/zvrh-boot-eb/boot-zvrh-eb.img` SHA
  `0cfdd780f7529f15027e74bd3920df852fd16c400b879fd95219e24aaaf30415`
  (64 MiB, header v4, stock ramdisk SHA
  `5abddbd615d5a40c2a17b82b847c32d9007476e7680fe76915a67f62c94ccbbd`).
- Written with explicit authorization to `boot_a` and `boot_b`;
  first 1 MiB readback SHA
  `1c7aa0643a95de2d6868d8f0320dbf4667eb9c6bdd1867d58b09b804333d6f3a`
  matched both slots and the image exactly. `reset` sent.
- Post-reset `sysdumpdb_run4.bin`: `Linux version 5.4.254-zvrh ... #8`,
  **no `arm64_serror_panic`, no `el1_error`, no `clk_prepare` fault**;
  `kmsg_run4_71987b.txt` shows `init: Loaded 58 kernel modules took 839 ms`.
  Panic #2 confirmed gone; boot progressed to userspace AVB (see
  `AVB_BOOT_CHAIN_FIX.md`). After the AVB footer fix, live device reached home
  screen with `uname -r = 5.4.254-zvrh`, `sys.boot_completed=1`, SELinux
  `Enforcing`, zero kernel log errors.
