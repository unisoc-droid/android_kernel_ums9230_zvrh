# ZVRH boot image contract (`boot-zvrh-avb.img`)

Scripts (host-only; never touch a device):
- `build_boot_image.sh` — repacks ZVRH `Image` + exact stock first-stage ramdisk.
- `attach_avb_boot_vbmeta.py` — attaches stock `boot` AVB vbmeta blob + `AVBf` footer.

## Exact stock header parity (boot image header v4)

| Field | Stock `boot.img` | `boot-zvrh-avb.img` |
|---|---|---|
| magic | `ANDROID!` | `ANDROID!` |
| header_size | 1584 | 1584 |
| header_version | 4 | 4 |
| page_size | 4096 | 4096 |
| os_version / os_patch_level | `0x18000186` (12.0.0 / 2024-06) | identical |
| cmdline | empty (`vendor_cmdline` from `vendor_boot`) | identical |
| ramdisk_size | 2,353,708 | identical |
| ramdisk SHA-256 | `5abddbd615d5a40c2a17b82b847c32d9007476e7680fe76915a67f62c94ccbbd` | identical |
| kernel_size | 38,302,208 (stock `Image`) | 31,308,288 (`5.4.254-zvrh` `#8` `Image`, SHA `2d415a74…`) |
| signature | stock PKCS#7, 4096 bytes | zero padding (unsigned, unlocked bootloader) |
| total size | 67,108,864 (64 MiB) | 67,108,864 |
| AVB footer | `AVBf` v1.0, `orig=voff=0x26c9000`, `vsize=0x900` | identical |
| embedded AVB0 vbmeta | SHA `932cae5a44828bfd4feee32d42a0b9c850dd284d7c3b2b494fb84d953248528f` | identical |

Final flashed image: `/tmp/opencode/zvrh-boot-avb/boot-zvrh-avb.img`,
SHA-256 `c405558a9d22eb6de52aa8098181ea1f242a59b1b7b6f8fa9bc23a499bd029f3`.

## Why the AVB footer is mandatory (see `AVB_BOOT_CHAIN_FIX.md`)

A plain `mkbootimg` boot image lacks an `AVBf` footer and embedded `AVB0`
struct. `vbmeta_a` chain-descriptors `boot`, so `libavb` in userspace `init`
falls back to offset 0, sees `INVALID_VBMETA_HEADER`, and returns fatal
`ERROR_INVALID_METADATA` (6) even on an unlocked device. Restoring the stock
2304-byte `boot` vbmeta blob at `0x26c9000` plus the identical stock `AVBf`
footer keeps the vbmeta digest unchanged and degrades only to
`ERROR_VERIFICATION` (3) on the modified boot hash, which unlocked `orange`
boot permits.

## Live result (supersedes earlier unverified limitation)

Earlier concern that stock signed `/vendor/lib/modules/*.ko` could not load on
`5.4.254-zvrh` was **disproved on hardware**: run4 `kmsg` recorded
`init: Loaded 58 kernel modules took 839 ms` with zero vermagic mismatches, and
the final boot reached home screen with `sys.boot_completed=1`, SELinux
`Enforcing`, 183 `/proc/modules` entries, and zero kernel log errors.

`vendor_boot.img` (DTB + vendor ramdisk + `vendor_cmdline`) and `dtbo.img`
remain stock; our 7 built DTBs are in
`/tmp/opencode/zvrh-thin-out/arch/arm64/boot/dts/` for a future full boot chain.
