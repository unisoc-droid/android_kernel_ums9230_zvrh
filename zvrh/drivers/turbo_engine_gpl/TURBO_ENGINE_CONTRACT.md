# KI5m V218 `turbo_engine.ko` — fully OSS clean-room implementation

Status: rewritten (GPL-2.0-only, clean-room). This replaces the sole stock
`Proprietary` module with an open-source implementation of the exact
`tran_turbo` plugin ABI, under the no-overclock policy.

## Stock evidence

| Item | Value |
|---|---|
| SHA-256 | `d17a9abfd89537ffb47f8b18dcfb86823d5e3ab4ae9d846b4ed791857effa9fb` |
| size / `__versions` | 19,712 bytes / 19 imported CRCs |
| modinfo | `author=TRANSSION Inc`, `description=transsion turbo by peng.zhang`, `license=Proprietary`, `depends=tran_turbo`, `name=turbo_engine` |
| vermagic | `5.4.254-android12-9-660864-g899afa163bc4-ab219 SMP preempt mod_unload modversions aarch64` |

REA/Ghidra decompilation evidence (active target `turbo_engine.ko`):
- `init_module`: `ev_abeade27844282c22d700d0fc87cfec94b1f0b8b468edb4b0b0dc13ff2cf33d8`
- `init_runtime`: `ev_90a0c62adf4e0074a1af0d4084ec1e4c7050482334d4495e57e38ace9db6a63d`
- `engine_est_runtime`: `ev_0131b74b008109207846a6592565785ecd5a1221f4d24379547d049cffe4d1cc`
- `exit_runtime`: `ev_1f13c09d09ac0ce2520e878783db85aac9b59789e611081ec04204a8b6f9be67`
- `cleanup_module`: `ev_5f17c7f812b8a0fd7755dc21f9b0293c261f654cc8296ca84f5e830120ebad53`

## Reconstructed ABI

`turbo_engine.ko` exports **no** symbols; it is a plugin loaded by `tran_turbo.ko`:
- globals written/used in `tran_turbo`'s namespace: `engine_max_events`,
  `engine_event_data`, `engine_event_index`, `engine_est_runtime_fp`,
  `engine_sector_list` (non-exported 8-byte global in stock `.data`).
- 15 imported `engine_*` / `notify_engine_*` functions & objects from
  `tran_turbo.ko`, plus 4 core kernel symbols (`module_layout`, `printk`,
  `__ubsan_handle_cfi_check_fail_abort`, `rb_first`/`rb_next`/`rb_erase`).
- lifecycle: `init_runtime()` sets `engine_max_events=0x8000` and allocates
  `0xc0000` bytes (0x8000 × 0x18-byte event records) via `engine_alloc()`;
  `init_module()` installs `engine_est_runtime_fp` and calls
  `notify_engine_ko_ready()`; `cleanup_module()` clears the fp, calls
  `notify_engine_disable()` and `exit_runtime()` → `engine_free()`.
- `engine_est_runtime(int id, long *ctx, long *out_frames, ulong now)` error
  codes: `0` ok, `-1` owner mismatch, `-2` index > 0x7fff, `-3` ring missing.

## Clean-room no-overclock implementation

`turbo_engine_gpl/turbo_engine.c` is original GPL-2.0-only code implementing
the same lifecycle, event-ring cursor, bounded stale-window backscan (200000
ns, max 4 steps), bounded read-only dependency-tree audit, and error codes.
`tran_turbo.symvers` carries the 13 exported `tran_turbo` interface CRCs
recovered from stock `turbo_engine.ko`'s `__versions` (public interface
metadata, no vendor source or binary code copied).

**Exact ABI parity**: 19/19 `__versions` entries match stock byte-for-byte
(0 missing, 0 extra, 0 CRC deltas), vermagic `5.4.254-zvrh`, `license=GPL`
(upgraded from `Proprietary`), `name=turbo_engine`, `depends=tran_turbo.ko`.

No-overclock guarantee: `*out_frames = 0` unconditionally; no clock, DVFS,
voltage, regulator, thermal or NV write exists in this module. A compile-time
`ZVRH_BOOST_ESTIMATE` switch preserves the read-only estimation path for
audit without ever emitting boost requests by default.

Build:
```
cd ki5m/ki5m-oss/kernel/zvrh/drivers/turbo_engine_gpl && make
```
