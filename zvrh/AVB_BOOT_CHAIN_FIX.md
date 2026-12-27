# Userspace AVB `result: 6` on rebuilt `boot.img` (fixed)

## Evidence
`/tmp/opencode/dl/kmsg_run4_71987b.txt` (ZVRH `#8`, kernel panics gone,
all 58 stock vendor modules loaded):
```
init: [libfs_avb]avb_slot_verify failed, result: 6
init: Failed to open AvbHandle: No such file or directory
init: Failed to setup verity for '/system': No such file or directory
init: Failed to mount /system: No such file or directory
init: Failed to mount required partitions early ...
Kernel panic - not syncing: Attempted to kill the init task!
```

`result: 6` = `AVB_SLOT_VERIFY_RESULT_ERROR_INVALID_METADATA` (AOSP 12
`external/avb/libavb/avb_slot_verify.h`, enum order 0..8).

`system/core/fs_mgr/libfs_avb/fs_avb.cpp` `AvbHandle::Open()`:
- Enables `AVB_SLOT_VERIFY_FLAGS_ALLOW_VERIFICATION_ERROR` when `IsAvbPermissive()`
  (unlocked device without `/metadata/gsi/dsu/avb_enforce`).
- Accepts only `OK`, `ERROR_VERIFICATION` (3) and
  `ERROR_PUBLIC_KEY_REJECTED` (5); anything else logs
  `avb_slot_verify failed, result: <n>` and returns `nullptr`.
- Therefore `ERROR_INVALID_METADATA` (6) is fatal even on an unlocked device.

## Root cause
Top-level `vbmeta_a`/`vbmeta_b` (Flags=1 =
`AVB_VBMETA_IMAGE_FLAGS_HASHTREE_DISABLED`, signed by key `4e691d46…`) contain
a chain partition descriptor for `boot` with expected public key SHA-1
`89c81e2f5679d63544a34c3657e46e4a4143dd3c`.

Stock 64 MiB `boot.img` (SHA `1583e28a…`) carries:
- `AVB0` vbmeta blob at `0x26c9000`, size 2304, SHA
  `932cae5a44828bfd4feee32d42a0b9c850dd284d7c3b2b494fb84d953248528f`,
  signed by `89c81e2f…`, with a `boot` hash descriptor
  (`Image Size 0x26c9000`, SHA256_RSA4096).
- `AVBf` footer at EOF (`!4sIIQQQ28x` big-endian):
  `version=1.0`, `original_image_size=0x26c9000`,
  `vbmeta_offset=0x26c9000`, `vbmeta_size=0x900`.

Our rebuilt `boot-zvrh-eb.img` was a plain `mkbootimg` image with no footer.
`libavb` `load_and_verify_vbmeta()` checks the last 64 bytes; with no `AVBf`
footer it sets `vbmeta_offset=0`, reads the boot header bytes as an `AVB0`
struct, gets `AVB_VBMETA_VERIFY_RESULT_INVALID_VBMETA_HEADER` and returns
`ERROR_INVALID_METADATA` (6) unconditionally (`goto out`, ignoring
`allow_verification_error`).

`vbmeta_system_a`, `vbmeta_system_b`, and all other chain partitions are intact
and validly keyed; U-Boot already logged `avb slot verify OK!`.

## Clean-room fix (host-only image construction; no key/vendor code copied)
`attach_avb_boot_vbmeta.py` (Apache-2.0):
- Copies the existing 2304-byte stock `boot` AVB0 vbmeta blob (public signature
  metadata, not executable code) to `0x26c9000` in the rebuilt 64 MiB image.
- Restores the identical 64-byte stock `AVBf` footer at EOF.
- Asserts candidate payload end (`33667623`) <= `0x26c9000` (`40669184`) and
  zero padding in the gap.

Result: `/tmp/opencode/zvrh-boot-avb/boot-zvrh-avb.img`, SHA
`c405558a9d22eb6de52aa8098181ea1f242a59b1b7b6f8fa9bc23a499bd029f3`.
- `avbtool verify_image --follow_chain_partitions`:
  `Successfully verified footer and SHA256_RSA4096 vbmeta struct`; only the
  `boot` hash digest differs (`e4d0a472…` vs stock `c4b14269…`) →
  `ERROR_VERIFICATION` (3), allowed on unlocked `orange` boot.
- vbmeta digest identical to stock; `vbmeta_a`/`vbmeta_b`, TOS AVB bypass,
  `misc`, and all NV/property partitions untouched.
- Written with explicit user authorization to `boot_a` and `boot_b` via
  Download Mode FDL2; first 1 MiB readback SHA `1c7aa064…` and last 64 bytes
  SHA `3c45f3d7…` matched on both slots.

## Outcome
`reset` → `adb devices` online in ~20 s:
`uname -r = 5.4.254-zvrh`, `sys.boot_completed=1`, `dev.bootcomplete=1`,
`ro.boot.verifiedbootstate=orange`, SELinux `Enforcing`, home screen launcher
visible (`/tmp/opencode/dl/home_zvrh.png`), zero kernel log errors.
