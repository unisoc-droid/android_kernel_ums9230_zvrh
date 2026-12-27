# TECNO KI5m (UMS9230 / qogirl6, stock V218) touch ABI contract

All facts below are read-only observations from live device `104263737C100267`
(`adb shell su`), stock `adaptive-ts.ko` (`/tmp/opencode/stock-ko/adaptive-ts.ko`,
SHA-256 `caf31a55bf80d41944c7d095e5f2430f940653235d379c7b265071019fc49830`)
inspected with REA (`inspect_kernel_module`, Ghidra `binary_overview`,
`search_strings`) and zword (`search_strings`, index
`0822f3565f9aee56c9db034a26b28aec973635a36b6dd32e4db9a422b9cac920`), and the
stock DTS `tecno-ki5m/dtbodts/00_ums9230_KI5m_1000.dts`. No vendor binary code
was copied into the OSS tree.

## 1. Module identity (REA `inspect_kernel_module`)

| Field | Stock value |
| --- | --- |
| `name` | `adaptive_ts` |
| `license` | `GPL` |
| `depends` | `sprd-drm,tran_hwinfo,tran_gesture,sensorhub` |
| `vermagic` | `5.4.254-android12-9-660864-g899afa163bc4-ab219 SMP preempt mod_unload modversions aarch64` |
| `modinfo` descriptions | `Spreadtrum touchscreen core module`, `Spreadtrum touchscreen controller loader`, `Spreadtrum touchscreen external event receiver`, `Spreadtrum touchscreen i2c driver`, `Spreadtrum dummy touchscreen driver` |

Exported symbols (`__ksymtab_strings`, REA): `ts_enable_irq_ex`,
`ts_get_ts_data`, `ts_isr_control_ex`, `ts_reset_controller_ex`,
`ovt_tcm_add_module`. A byte scan of all 132 stock `.ko` files found **no**
other stock module referencing any of these five symbols; they are part of the
framework's external plugin API, not a boot dependency of another stock module.

Imported kernel/vendor symbols of interest: `spi_sync`, `spi_setup`,
`__spi_register_driver`, `devm_request_threaded_irq`, `input_mt_init_slots`,
`devm_input_allocate_device`, `input_mt_report_slot_state`, `input_event`,
`devm_regulator_get`, `of_get_named_gpio_flags`, `gpiod_to_irq`,
`transsion_hwinfo_add`, `transsion_gesture_register`,
`register_incell_interface`, `peri_send_sensor_event_to_iio`,
`dsp_register_client`, `request_firmware_nowait`, `sysfs_create_group`.

The `MODULE_DESCRIPTION` strings match GPL-2.0 sources already shipped in the
OSS kernel tree under
`kernel-ums9230-5.4/kernel_modules/kernel5.4/input/touchscreen/adaptive_ts_transsion/`
(`ats_core.c`, `ats_loader.c`, `ats_event.c`, `ats_i2c.c`), which also contains
`ats_nt36xxx_spi.c`, `ats_nt36xxx_mem_map.h`, `ats_nt36xxx_fw_update.c`,
`ats_nt36xxx_ext_proc.c`. This is a GPL-2.0 source reference, not a proprietary
blob; it is used here to confirm contract/protocol facts only.

## 2. Device-tree binding (live `/sys/firmware/devicetree/base/soc/ap-apb/spi@20150000`)

Parent SPI controller `spi@20150000`: `compatible = sprd,sc9860-spi`,
`sprd,sharkl5-spi`; `reg = 0x20150000..0x20151000`; `interrupts = <0 8 4>`;
clocks `enable,spi_source`; Linux bus `spi3`, chip select `spi3.0`.

Child `adaptive-touchscreen@0` (`compatible = "adaptive-touchscreen"`,
`reg = <0>`, `status = "okay"`):

| Property | Live value | Meaning |
| --- | --- | --- |
| `controller` | `"focaltech,FT8722"` | framework controller label (NOT the fitted IC; live `chip_name` reports NT36XXX) |
| `spi-max-frequency` | `0x00927c00` = 9,600,000 Hz | 9.6 MHz SPI |
| `touch,irq-gpio` | `<8 16 0>` | IRQ GPIO (live `'641000a0.gpio 16 Edge adaptive_ts-irq'`, IRQ 95) |
| `touch,reset-gpio` | `<6 145 0>` | reset GPIO |
| `tp_max_x` / `tp_max_y` | `720` / `1612` (`0x2d0`, `0x64c`) | active area |
| `tp_point_max` | `5` | 5 simultaneous touch slots |
| `tp_avdd_supply` | `"1850"` | 1.85 V AVDD regulator |
| `tp_esd_check`, `tp_ps_status` | `0`, `0` | ESD check / proximity off |
| `tp_gesture_status`, `tp_sensorhub_status` | `1`, `1` | gesture + sensorhub enabled |
| `tp_ic_num`, `tp_upgrade_switch` | `1`, `1` | one IC, FW upgrade enabled |
| `novatek,spi-rd-fast-addr` | `0x0003f310` | Novatek fast-read page address |
| `novatek,swrst-n8-addr` | `0x0003f0fe` | Novatek software reset address |
| `private-data/a8` | `0x5a` | vendor-private calibration byte |

Child `ats_nt36xxx`: `tp_vendor_id = 0x2010`, `tp_vendor_num = 1`,
`tp_upgrade_fw = 1` (selected vendor). Child `ats_omnivision`:
`tp_vendor_id = 0x120` (unused alternative).

## 3. Input protocol (live `getevent -il` on `/dev/input/event4`)

- device name `"adaptive_ts"`, `INPUT_PROP_DIRECT`
- `KEY (0001)`: `KEY_F13`, `BTN_TOUCH`
- `ABS (0003)`: `ABS_X` [0,0], `ABS_Y` [0,0],
  `ABS_MT_SLOT` [0,4], `ABS_MT_TOUCH_MAJOR` [0,15],
  `ABS_MT_WIDTH_MAJOR` [0,15], `ABS_MT_POSITION_X` [0,720],
  `ABS_MT_POSITION_Y` [0,1612], `ABS_MT_TRACKING_ID` [0,65535]
- 5 MT slots, MT protocol B; `id/vendor/product/version = 0000`.

## 4. Driver sysfs / platform path (live)

- SPI driver: `/sys/bus/spi/drivers/adaptive_ts_spi_drv`
- child platform device: `/sys/bus/spi/devices/spi3.0/adaptive_ts_drv.0`,
  `modalias = platform:adaptive_ts_drv`
- input: `/sys/bus/spi/devices/spi3.0/adaptive_ts_drv.0/input/input49/event4`
- attributes: `chip_name` (`chip name: NT36XXX`), `vendor_name`
  (`vendor name: novatek`), `chip_id` (`Read error!` when ADP readback fails),
  `chip_info` (`Bacis Properties: > name: NT36XXX > vendor: novatek UI
  Properties: > resolution: 720 x 1600 Behaviors: > report_type: 3 >
  irq_support: true > power_on_reset: true Register Values: > chip_id: read
  error!`), `firmware_version` (`firmware version: (null)`), `mode`
  (`Status code: 0x300249 ...`), `ui_info` (`Report area: 720 x 1612`,
  `LCD size: 720 x 1612`, `Surface area: 720 x 1612`), `status_show`
  (`ps status : TPS_OFF pm status : TPM_SUSPENDED`), `input_name`,
  `debug_level`, `dev_ps`.

zword `.strtab` confirms the framework exposes `NVT_proc_entry`,
`NVT_proc_raw_entry`, `NVT_proc_selftest_entry`, `NVT_proc_fw_version_entry`,
`NVT_proc_fw_control_entry`, `NVT_proc_diff_entry`, `NVT_proc_baseline_entry`,
plus `ts_status_show`, `ts_ui_info_show`, `ts_mode_show`, `ts_chip_name_show`,
`ts_vendor_name_show`, etc. None of these proc/sysfs nodes is required by AOSP
InputFlinger for normal touch; they are diagnostic/vendor-service surfaces.

## 5. Compatibility conclusion

A drop-in OSS touch module must (a) bind `adaptive-touchscreen` on `spi3.0`
with the exact DT properties above, (b) drive `touch,reset-gpio` and
`touch,irq-gpio` (`adaptive_ts-irq`, edge, wake), (c) enable `tp_avdd_supply`
(1.85 V), (d) register an `adaptive_ts` input device with the exact MT-B
capability matrix above and 720x1612 coordinate range, (e) provide the sysfs
attribute names used by vendor diagnostics, and (f) match the stock vermagic
for `CONFIG_MODVERSIONS` stock-module coexistence.

Runtime behaviour (actual touch reporting, gesture, sensorhub, incell, FW
upgrade) is **not device-verified** for a rewritten driver until an authorized
boot test; the GPL-2.0 `adaptive_ts_transsion` source in the OSS kernel tree is
the exact-parity implementation path.
