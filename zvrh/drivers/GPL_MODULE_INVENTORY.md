# KI5m OSS driver source inventory (REA/zword + stock `.ko` cross-check)

Scope: 132 stock modules in `/tmp/opencode/stock-ko/` vs GPL-2.0 sources shipped
in `kernel-ums9230-5.4/kernel_modules/kernel5.4/` and mainline `drivers/`.
This inventory separates drivers whose **source is present in the OSS tree**
from Transsion/Unisoc vendor modules with **no source in the OSS tree**.
No proprietary `.ko` or binary blob is redistributed.

## A. Exact GPL-2.0 source matches for stock modules (30 + touch)

These directories contain `Kbuild`/Makefile external-module builds; they are
not enabled by `sprd_qogirl6_defconfig`, which is why they appear in
`docs/GAP_REGISTER.md` as missing Kconfig symbols. Build them as external
modules against `zvrh-out` after the main kernel build completes.

| Stock `.ko` | GPL-2.0 source directory (relative to `kernel-ums9230-5.4/`) |
| --- | --- |
| `adaptive-ts.ko` | `kernel_modules/kernel5.4/input/touchscreen/adaptive_ts_transsion/` (4/5 `MODULE_DESCRIPTION` strings byte-identical; see `TOUCH_CONTRACT.md`; also clean-room rewrite `zvrh_touch/`) |
| `agdsp_access.ko` | `kernel_modules/kernel5.4/audio_driver/sprd_audio/agdsp_access/` |
| `audio-dsp-dump.ko` | `kernel_modules/kernel5.4/audio_driver/sprd_audio/audiodspdump/` |
| `audio_mem.ko` | `kernel_modules/kernel5.4/audio_driver/sprd_audio/audiomem/` |
| `audio-pipe.ko`, `sprd_apipe.ko` | `kernel_modules/kernel5.4/audio_driver/sprd_audio/audiopipe/`, `audio_pipe/` |
| `audio_sipc.ko` | `kernel_modules/kernel5.4/audio_driver/sprd_audio/audiosipc/` |
| `mcdt_hw_r2p0.ko` | `kernel_modules/kernel5.4/audio_driver/sprd_audio/mcdt/mcdt_r2p0/` |
| `sprd_audcp_boot.ko` | `kernel_modules/kernel5.4/audio_driver/sprd_audio/audiocpboot/` |
| `sprd_audcp_dvfs.ko` | `kernel_modules/kernel5.4/audio_driver/sprd_audio/audiodvfs/` |
| `snd_soc_sprd_card.ko` | `kernel_modules/kernel5.4/audio_driver/sprd/machine/sprd_card/` |
| `snd_soc_sprd_codec_sc2730.ko` (+ `_power`, `_power_dev`) | `kernel_modules/kernel5.4/audio_driver/sprd/codec/sprd/sc2730/{codec,power,power_dev}/` |
| `snd_soc_sprd_dummy_codec.ko` | `kernel_modules/kernel5.4/audio_driver/sprd/codec/dummy-codec/` |
| `snd_soc_sprd_pa_ucp1301.ko` | `kernel_modules/kernel5.4/audio_driver/sprd/codec/sprd/ucp1301/` |
| `snd_soc_sprd_pdm_r2p0.ko` | `kernel_modules/kernel5.4/audio_driver/sprd/codec/sprd/pdm_r2p0/` |
| `snd_soc_sprd_vbc_fe.ko`, `snd_soc_sprd_vbc_v4.ko` | `kernel_modules/kernel5.4/audio_driver/sprd/dai/vbc/v4/{fe_dai,vbc_dai}/` |
| `sprd_compr_2stage_dma.ko` | `kernel_modules/kernel5.4/audio_driver/sprd/platform/compr_2stage_dma/` |
| `sprd_dmaengine_pcm.ko` | `kernel_modules/kernel5.4/audio_driver/sprd/platform/dmaengine_pcm/` |
| `sprd_platform_pcm_routing.ko` | `kernel_modules/kernel5.4/audio_driver/sprd/platform/platform_routing/` |
| `sprd-drm.ko` | `kernel_modules/kernel5.4/display/dispc/` |
| `sprd-gsp.ko` | `kernel_modules/kernel5.4/display/gsp/` (+ already in-tree `drivers/gpu/drm/sprd/gsp/`) |
| `mali_kbase.ko` | `kernel_modules/kernel5.4/gpu/natt/mali/` (platform `qogirl6`; `gpu/midgard/mali/` is a different Mali generation) |
| `sprd-ion.ko` | `kernel_modules/kernel5.4/ion/sprd_ion/` |
| `sprd_fm.ko` | `kernel_modules/kernel5.4/wcn/fm/driver/` |
| `sprdbt_tty.ko` | `kernel_modules/kernel5.4/wcn/bluetooth/driver/` |
| `microarray_fp.ko`, `sunwave_fp.ko` | `kernel_modules/kernel5.4/input/fingerprint/{microarray,sunwave}/` |
| `focaltech_ft8756_spi_ts.ko` | `kernel_modules/kernel5.4/input/touchscreen/focaltech_ft8756_spi/` |
| `sc2355_sdio_wlan.ko` | `drivers/unisoc_platform/wlan/sc2355/` (already compiled as `sc2355_sdio_wlan.ko` by ZVRH build) |

Additional GPL-2.0 sources present in-tree but not matched to a loaded stock
`.ko` (unused board variants or built-ins): `kernel_modules/kernel5.4/nfc/SN4V/`
(PN553/NFC), `input/misc/vl53L0/` (matches live `4-0052 vl53l0@52`),
`input/misc/akm099xx/`, `video/sprd-vsp/`, `video/sprd-jpg/`,
`wcn/wlan/wlan_combo/`, `display/gsp/gsp_r9p0/`.

## B. Stock modules sourced from mainline/in-tree drivers (no vendor source needed)

`aes_ce_ccm`, `aes_neon_blk`, `arc4`, `ghash_ce`, `sha1_ce`, `twofish_common`,
`twofish_generic`, `asix`, `ax88179_178a`, `cpufreq_userspace`, `kfifo_buf`,
`virt_dma`, `zram`, `zsmalloc`, `extcon_usb_gpio`, `ledtrig_pattern`,
`gpio`, `pinctrl`, `core` etc. are provided by Linux 5.4 `crypto/`, `drivers/`
and `mm/`. Symbol parity is validated by `audit_config.py --strict` and
`modules.alias`/`Module.symvers`.

## C. Corrected source availability (supersedes the earlier "vendor-only" list)

**Superseded / stale:** The previous list in this section classified many
modules as having "NO source in the OSS tree". Subsequent REA / Ghidra / zword
binary inspection plus a distinctive-symbol anchor scan of all 31,494 C/H
files in `kernel-ums9230-5.4` disproved that for most of them. See
`REA_ZWORD_SOURCE_MAP.md` for exact file paths, anchor counts, and the
`sgm41516_charger.ko` vs GPL-2.0 `drivers/power/supply/sgm41512_chg.c`
24/35 symbol derivation.

**In-tree GPL-2.0 source confirmed (not "no source"):**

- Power/charging/PMIC: `charger-manager.c`, `sc27xx_fuel_gauge_core.c`,
  `sc27xx_adc.c`, `sc27xx_pd.c`, `sc27xx_typec.c`, `sc27xx_poweroff.c`,
  `sc27xx_tsensor_thermal.c`, `sc27xx-vibra.c`, `rtc-sc27xx.c`,
  `pwm-sprd.c`, `leds-sc27xx-bltc.c`, `sprd_vote.c`, `sprd_battery_info.c`,
  `sprd_pmic_wdt.c`, `sgm41512_chg.c` (24/35 symbols match
  `sgm41516_charger.ko` after `41512` -> `41516`).
- DVFS/thermal/watchdog: `pinctrl-sprd-qogirl6.c`, `sprd_cp_dvfs.c`,
  `sprd_ddr_dvfs_core.c`, `sprd-top-dvfs.c`, `drivers/devfreq/apsys/*`,
  `mm_dvfs_devfreq/*`, `sprd_thermal.c`, `sprd_wdf.c`.
- Display/camera/media/connectivity: `gsp_dev.c`, `sprd_dsi.c`,
  `sprd_jpg.c`, `sprd_vsp.c`, `cam_core.c`, `cpp_drv.c`,
  `sprd_sensor_drv.c`, `sprd-ion.c`, `sprd-dma.c`, `phy-sprd-qogirl6.c`,
  `spi-sprd.c`, `shub_core.c`, `net/ims_bridge/imsbr_core.c`,
  `drivers/unisoc_platform/sprdwcn/*`.

**Genuine residual gaps (no strong in-tree GPL source anchor):**
`tran_hwinfo`, `tran_gesture`, `tran_charger`, `tran_fpsmgr`, `tran_monitor`,
`tran_turbo`, `transsion_trancare`, `transsion_bias_voltage`,
`transsion_resmonitor`, `sysdumpdb_switch`, `switch_gpio`, `switch_class`,
`memfusion`, `turbo_engine` (the sole stock `.modinfo: Proprietary` module),
`sprd_flash_drv`, `gnss_*`, and vendor fingerprint variants (`goodix_fp`,
`fortsense_fp`, `fpsensor_fp`, `silead_fp`, `cdfinger_fp`). Partial family
sources exist for a few others; see `REA_ZWORD_SOURCE_MAP.md`. These remain
unimplemented until clean-room replacements are written and device-tested.

## D. Verification method

- REA `inspect_kernel_module`, Ghidra `binary_overview`, `search_strings`,
  and zword `search_strings`/`index` on stock `.ko` files.
- Read-only live `adb shell su` (`lsmod`, `modinfo`, `/sys/firmware/devicetree/base`,
  `getevent -il`, `/proc/interrupts`, `dumpsys input`).
- `make -C kernel-ums9230-5.4 O=/tmp/opencode/zvrh-out M=<module_dir> modules`
  with `LLVM=1 LLVM_IAS=1 CROSS_COMPILE=aarch64-linux-gnu-` and AOSP clang
  r416183b for any module built from section A.
