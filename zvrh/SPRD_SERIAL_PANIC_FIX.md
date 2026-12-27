# ZVRH first-boot panic: `sprd_serial` ERR_PTR clock (fixed)

## Boot evidence (Download Mode, read-only)
- `/tmp/opencode/dl/uboot_log_after.bin`, boot count 1018:
  `avb_slot_verify() avb slot verify OK!` -> `enter mode normal, consume time: 4024ms`
  (no `enter mode recovery`; `misc` no longer contains `boot-recovery`).
  AVB bypass active via `tos-noavb` (4-byte patch at `0x6df90`: `e003142a` -> `00008052`)
  in `trustos_a` (pre-existing) and `trustos_b` (written with explicit authorization).
- `/tmp/opencode/dl/sysdumpdb_after.bin` SHA `f8d40ce223423a15912eda53447b6b93936663f48c10b5583e68933140faede8`:
  `Linux version 5.4.254-zvrh (zovrah@) ... #4 SMP PREEMPT Fri Dec 25 12:18:30 WIB 2026`
  -> **the custom OSS ZVRH kernel did boot**, then panicked:
  `Fatal exception`, `[swapper/0, 1]`, call trace:
  ```
  clk_prepare+0x18/0x104
  sprd_pm+0x3c/0x90
  uart_add_one_port+0x414/0x5dc
  sprd_probe+0x2fc/0x488
  ```
  followed by `do_translation_fault` / `el1_da` / `die` / `panic` / `sysdump_panic_event`.

## Root cause (exact, source + disassembly)
In `drivers/tty/serial/sprd_serial.c`:
- `sprd_clk_init()` (line 1237): `u->clk = devm_clk_get(uport->dev, "enable");`
  On `IS_ERR(u->clk)`, `u->clk = NULL` was applied **only for console ports**;
  for other ports it returned `PTR_ERR(u->clk)` leaving `u->clk = ERR_PTR(-ENOENT)`
  (`0xfffffffefffffffe`).
- `sprd_probe()` (line 1333): `if (ret < 0) dev_err(...)` **did not return**, so it
  continued to `uart_add_one_port()` with `u->clk` still an `ERR_PTR`.
- `uart_add_one_port` (`0xffffffc0108672fc`..`0x7304`) calls `ops->pm` (`sprd_pm`)
  with `x0 = struct uart_port *`.
- `sprd_pm+0x30` loads `x20 = [x19, #592]` = `sup->clk` (verified via DWARF:
  `offsetof(struct sprd_uart_port, clk) = 592`, `sizeof = 616`).
- `sprd_pm+0x38` calls `clk_prepare(sup->clk)` directly
  (`clk_prepare_enable` has no NULL check in this kernel).
- `clk_prepare+0x14` `cbz x0, +0xb0` handles NULL; `clk_prepare+0x18`
  `ldr x19, [x0]` dereferences the `ERR_PTR` -> translation fault.

Booted `Image` in `boot-zvrh.img` (`/tmp/opencode/zvrh-boot/unpacked/kernel`)
was verified byte-identical to `vmlinux` for `sprd_pm` and `clk_prepare`.

## Clean-room fix (GPL-2.0, no overclock, no NV/property change)
Local kernel commit `5cdd29bdb`:
1. `sprd_clk_init()`: clear `u->clk = NULL` unconditionally on `IS_ERR` before
   the `-EPROBE_DEFER` / console branches.
2. `sprd_pm()`: `if (IS_ERR_OR_NULL(sup->clk)) return;` before any clock call.

Both changes only harden error handling; valid clocks behave identically.

## Verification status
- Kernel ThinLTO `Image` rebuild with fix: in progress.
- Repack flashless `boot-zvrh.img`, write to `boot_a` (needs explicit authorization),
  `reset`, verify `adb shell uname -r` = `5.4.254-zvrh` and home-screen boot: pending.
