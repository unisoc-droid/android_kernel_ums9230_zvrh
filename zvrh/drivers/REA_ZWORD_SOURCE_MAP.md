# REA / zword source-to-stock-module map (KI5m / `zvrh`)

This document corrects the earlier, overly pessimistic section C of
`GPL_MODULE_INVENTORY.md`. It maps stock V218 `.ko` modules to **GPL-2.0
sources actually present in `kernel-ums9230-5.4`**, using read-only binary
evidence and source-token anchors. No stock `.ko` or proprietary blob is
redistributed; presence of source is a *source-availability* finding, not a
claim of built/boot-tested module parity.

## Method / provenance

1. Stock module corpus: 132 `.ko` extracted from the authoritative GitLab
   stock dump `KI5m-F065AiAo-S-GL-20240612V218` (`/tmp/opencode/stock-ko/`).
   Cross-checked against live read-only `adb shell su` on `104263737C100267`
   (`lsmod`, `modinfo`, `/sys/firmware/devicetree/base`, `/sys/class/power_supply`).
2. REA `inspect_kernel_module`, Ghidra `binary_overview`, `search_strings`
   and zword `search_strings` / `index` on stock `.ko` files. Anchors:
   - `adaptive_ts` / `adaptive-ts.ko` (touch contract in `TOUCH_CONTRACT.md`)
   - `sgm41516_charger.ko` zword index
     `610d5f9889da46eba5d46a04edeccda72e28f111bffba9be240fe50590323150`
3. Offline distinctive-symbol anchor scan (`/tmp/opencode/ko_best_source.txt`,
   `/tmp/opencode/ko_source_overlap.txt`): for each stock `.ko`, `strings` was
   filtered to identifiers with `_` and length >= 6 (excluding `__*` kernel
   import prefixes), then counted against 31,494 C/H files of the OSS kernel
   tree. The count below is `matched distinctive identifiers : best file`.
   Kernel-import noise can inflate overlap ratios; a **large absolute count on
   a single board-specific file** is the strong evidence.

## High-confidence GPL-2.0 source-file matches (in-tree)

| Stock `.ko` | Anchor count | GPL-2.0 source (relative to `kernel-ums9230-5.4/`) |
| --- | --- | --- |
| `pinctrl_sprd_qogirl6` | 443/450 | `drivers/pinctrl/sprd/pinctrl-sprd-qogirl6.c` |
| `sc27xx_fuel_gauge` | 208/257 (+56 header) | `drivers/power/supply/sc27xx_fuel_gauge_core.c`, `sc27xx_fuel_gauge.h` |
| `charger_manager` | 317/395 | `drivers/power/supply/charger-manager.c` |
| `sensorhub` | 243/312 | `drivers/iio/sprd_hub/shub_core.c` |
| `sc27xx_pd` | 77/94 | `drivers/usb/typec/tcpm/sc27xx_pd.c` |
| `sprd_cp_dvfs` | 52/64 | `drivers/devfreq/sprd_cp_dvfs.c` |
| `sc27xx_adc` | 50/61 | `drivers/iio/adc/sc27xx_adc.c` |
| `sprd_wdf` | 50/65 | `drivers/soc/sprd/debug/hang_debug/sprd_wdf.c` |
| `phy_sprd_qogirl6` | 45/60 | `drivers/usb/phy/phy-sprd-qogirl6.c` |
| `spi_sprd` | 42/67 | `drivers/spi/spi-sprd.c` |
| `sc27xx_typec` | 35/58 | `drivers/usb/typec/sc27xx_typec.c` |
| `sprd_vote` | 32/52 | `drivers/power/supply/sprd_vote.c` |
| `sprd_battery_info` | 24/32 | `drivers/power/supply/sprd_battery_info.c` |
| `rtc_sc27xx` | 25/35 | `drivers/rtc/rtc-sc27xx.c` |
| `sprd_pmic_wdt` | 20/31 | `drivers/watchdog/sprd_pmic_wdt.c` |
| `sprd_thermal` | 20/35 | `drivers/thermal/sprd_thermal.c` |
| `leds_sc27xx_bltc` | 16/30 | `drivers/leds/leds-sc27xx-bltc.c` |
| `sc27xx_vibra` | 14/26 | `drivers/input/misc/sc27xx-vibra.c` |
| `sc27xx_poweroff` | 17/28 | `drivers/power/reset/sc27xx-poweroff.c` |
| `pwm_sprd` | 14/26 | `drivers/pwm/pwm-sprd.c` |
| `sc27xx_tsensor_thermal` | 12/21 | `drivers/thermal/sc27xx_tsensor_thermal.c` |
| `sprd_top_dvfs` | 7/15 | `drivers/devfreq/sprd-top-dvfs.c` |
| `jpg` | 85/143 | `kernel_modules/kernel5.4/video/sprd-jpg/sprd_jpg.c` |
| `vsp` | 101/159 | `kernel_modules/kernel5.4/video/sprd-vsp/sprd_vsp.c` |
| `sprd_gsp` | 166/654 (dup in `drivers/gpu/drm/sprd/gsp/`) | `kernel_modules/kernel5.4/display/gsp/gsp_dev.c` |
| `sprd_camera` | 371/1955 (ISP core family) | `kernel_modules/common/camera/core/hulk_isp2.6/src/cam_core.c` |
| `sprd_cpp` | 67/209 | `kernel_modules/common/camera/cpp/cpp_lite/src/cpp_drv.c` |
| `sprd_sensor` | 106/232 | `kernel_modules/common/camera/sensor/sprd_sensor_drv.c` |
| `sprd_ion` | 28/47 | `kernel_modules/kernel5.4/ion/sprd_ion/sprd-ion.c` |
| `sprd_dma` | 40/63 | `drivers/dma/sprd-dma.c` |
| `mmdvfs` | 79 + 79 + 78 / 316 (governor family) | `kernel_modules/common/camera/mmdvfs/r1p0/mm_dvfs_devfreq/*` |
| `apsys_dvfs` | 82 + 77 + 76 / 298 (per-subsys family) | `drivers/devfreq/apsys/sprd_dvfs_{dpu,vsp,vdsp}.c` |
| `sprd_ddr_dvfs` | 56 + 46 / 110 | `drivers/devfreq/sprd/sprd_governor_vote.c`, `sprd_ddr_dvfs_core.c` |
| `wcn_bsp` | 218 + 186 + 140 / 1575 | `drivers/unisoc_platform/sprdwcn/platform/wcn_boot.c`, `boot/wcn_integrate_boot.c`, `boot/wcn_integrate_dev.c` |
| `ims_bridge` | 102 + 100 + 66 / 306 | `net/ims_bridge/imsbr_core.c`, `imsbr_test.c`, `imsbr_packet.c` (+ `imsbr_*.c` in same dir) |

All paths above were verified to exist on disk. The corresponding stock source
releases are GPL-2.0; individual files must still be built against the ZVRH
`Module.symvers` to confirm symbol/vermagic parity.

## Case study: `sgm41516_charger.ko` (derivative of GPL-2.0 `sgm41512_chg.c`)

- Stock `.modinfo`: `license=GPL v2`, `alias=i2c:sgm41516_chg`,
  `alias=of:N*T*Csgm41516_chg`, `depends=sprd_battery_info`,
  SHA-256 `ee01ec356b7311265130f03953637c981d5ed113b4cadaffc51622233aa8ac12`.
- zword `search_strings` on the stock `.ko` found 35 distinctive `sgm41516_*`
  identifiers; **24 exactly match** `drivers/power/supply/sgm41512_chg.c` with
  `sgm41512` renamed to `sgm41516` (probe/remove, `usb_get_property`,
  `usb_set_property`, `usb_types`, `usb_change`, `set_current`,
  `set_limit_current`, `set_vindpm`, `of_match`, `i2c_id`, `feed_watchdog_work`,
  `enable_otg`, `disable_otg`, `vbus_*`, `property_is_writeable`, `work`).
- 11 stock-only symbols are Transsion/Unisoc extensions, mostly PD/Type-C
  extcon (`pd_extcon_event`, `typec_extcon_event`, `pd_hard_reset_work`,
  `typec_extcon_work`, `set_cv_vol`, `set_max_vol`, `vindpm_bat`,
  `get_voltage`, `dump_register`, `enable_charging`, `wdt_timer_set`).
- Live stock DT (`/sys/firmware/devicetree/base/soc/ap-apb/i2c@0x20100000/sgm41516@6B`):
  `compatible=sgm41516_chg`, `reg=0x6b`, `extcon=<0x4f 0x12b>`,
  `pd-extcon-enable`, `monitored-battery=<0x1a7>`, `phys=<0x6e>`.
- Live sysfs `/sys/class/power_supply/sgm41516_charger`:
  `constant_charge_current=480000`, `constant_charge_voltage_max=4400`,
  `input_current_limit=500000`, `status=Charging`,
  `usb_type=Unknown [SDP] DCP CDP C PD PD_DRP BrickID`.
- Conclusion: a clean-room GPL-2.0 `sgm41516_charger.ko` can be derived from
  the in-tree `sgm41512_chg.c` plus new extcon/PD handling; no proprietary
  source is required. Not yet built or device-tested.

## Honest residual gaps (no strong in-tree GPL source anchor)

The following stock modules still have **no confirmed matching source** in the
OSS kernel tree based on distinctive-symbol anchoring. Generic `__*`/kernel-API
overlap is explicitly not counted as a source match:

| Group | Modules | Notes |
| --- | --- | --- |
| Transsion frameworks | `tran_hwinfo`, `tran_gesture`, `tran_charger`, `tran_fpsmgr`, `tran_monitor`, `tran_turbo`, `transsion_trancare`, `transsion_bias_voltage`, `transsion_resmonitor`, `sysdumpdb_switch` | Vendor additions; `tran_gesture` has only 4 incidental `gesture.h` tokens from `adaptive_ts_transsion` |
| Switch / mem / performance | `switch_gpio`, `switch_class`, `memfusion`, `turbo_engine` | `turbo_engine.ko` is the sole stock module whose `.modinfo` says `Proprietary` |
| Other | `sprd_flash_drv`, `gnss_*`, `goodix_fp`, `fortsense_fp`, `fpsensor_fp`, `silead_fp`, `cdfinger_fp` | No matching source files found for the fingerprint/GNSS vendor variants |

`mipi_driver`, `sprd_mipi`, `sprd_camsys_pw_domain`, `sprd_vsp_pw_domain`,
`sprd_usbpinmux_qogirl6`, `sprd_soc_thm`, `thermal_generic_adc`,
`sprd_cpu_cooling`, `sprd_gpu_cooling`, `sprd_pmic_syscon`,
`sprd_pmic_refout`, `flash_ic_ocp8137`, `gnss_common_ctl_all` have partial
in-tree family sources (`drivers/unisoc_platform/debug_log/qogirl6/main.c`,
`drivers/devfreq/`, `drivers/thermal/`, etc.) requiring per-module review
before claiming source parity.

## Boot-impact note

`ZVRH .config` already enables the majority of the matched in-tree drivers as
`=m`, so the main kernel `modules` target produces them directly:

| Stock module | ZVRH Kconfig symbol |
| --- | --- |
| `pinctrl_sprd_qogirl6` | `CONFIG_PINCTRL_SPRD_QOGIRL6=m` |
| `sc27xx_fuel_gauge` | `CONFIG_FUEL_GAUGE_SC27XX=m` |
| `charger_manager` | `CONFIG_CHARGER_MANAGER=m` |
| `sensorhub` | `CONFIG_SPRD_SENSOR_HUB=m` |
| `sc27xx_pd` | `CONFIG_SC27XX_PD=m` |
| `sc27xx_typec` | `CONFIG_USB_SC27XX_TYPEC=m`, `CONFIG_SPRD_TYPEC_TCPM=m` |
| `sc27xx_adc` | `CONFIG_SC27XX_ADC=m` |
| `sc27xx_vibra` | `CONFIG_INPUT_SC27XX_VIBRA=m` |
| `sc27xx_poweroff` | `CONFIG_POWER_RESET_SC27XX=m` |
| `sc27xx_tsensor_thermal` | `CONFIG_SC27XX_TSENSOR_THERMAL=m` |
| `rtc_sc27xx` | `CONFIG_RTC_DRV_SC27XX=m` |
| `leds_sc27xx_bltc` | `CONFIG_LEDS_SC27XX_BLTC=m` |
| `pwm_sprd` | `CONFIG_PWM_SPRD=m` |
| `spi_sprd` | `CONFIG_SPI_SPRD=m` |
| `sprd_dma` | `CONFIG_SPRD_DMA=m` |
| `sprd_ion` | `CONFIG_ION_SPRD=m` |
| `sprd_thermal` | `CONFIG_SPRD_THERMAL=m` |
| `sprd_wdf` | `CONFIG_SPRD_HANG_WDF=m` |
| `sprd_cp_dvfs` | `CONFIG_SPRD_HW_DEVICE_DVFS_CP=m` |
| `sprd_ddr_dvfs` | `CONFIG_DEVFREQ_SPRD_DDR_DVFS=m` |
| `sprd_vote` | `CONFIG_DEVFREQ_GOV_SPRD_VOTE=m` |
| `sprd_top_dvfs` | `CONFIG_SPRD_TOP_DVFS_DEVFREQ=m` |
| `apsys_dvfs` | `CONFIG_DVFS_APSYS_SPRD=m` |
| `sprd_gsp` | `CONFIG_DRM_SPRD_GSP=m` |
| `ims_bridge` | `CONFIG_SPRD_IMS_BRIDGE=m`, `CONFIG_SPRD_IMS_BRIDGE_TRANSIT=m` |
| `phy_sprd_qogirl6` | `CONFIG_SPRD_QOGIRL6_USB2_PHY=m` |
| `sprd_usbpinmux_qogirl6` | `CONFIG_SPRD_USBPINMUX_QOGIRL6=m` |

In-tree GPL source also exists for `sprd_battery_info`
(`drivers/power/supply/sprd_battery_info.c`), the power-supply `sprd_vote`
(`drivers/power/supply/sprd_vote.c`), and `sprd_pmic_wdt`
(`drivers/watchdog/sprd_pmic_wdt.c`), but no corresponding symbol is enabled
in the ZVRH `.config`; they need Kconfig/external-module integration.

The external `kernel_modules/` GPL drivers (`jpg`, `vsp`, `sprd_camera`,
`sprd_cpp`, `sprd_sensor`, etc.) still need separate module builds against
ZVRH `Module.symvers`. `kernel/zvrh/drivers/sgm41516_charger_gpl/` provides a
GPL-2.0 ABI derivative of `sgm41512_chg.c` (name/description/DT/I2C aliases
match stock; 11 extcon/PD stock extensions remain unimplemented). None of this
has been flashed; all device access so far was read-only `adb shell su`.
