# KI5m V218 switch class / GPIO switch — clean-room contract

Status: rewritten (GPL-2.0, clean-room), compiled against ZVRH ThinLTO `Module.symvers`.
No proprietary source or binary code copied; all facts below come from read-only
inspection of shipped `.ko` metadata/disassembly and live `adb shell su`.

## Stock evidence

| Item | Stock `switch_class.ko` | Stock `switch_gpio.ko` |
|---|---|---|
| SHA-256 | `f7e443307e1e1c052d6f6915bea12e7afaa6b568e5a091f7763ea2e2bc373b20` | `713ac68c3f54fa7959f78df96df2cd90624ab354398d17b555034abf9eb6a948` |
| REA evidence | `ev_6e4d1a689c084a787edf3bd574833da7536aaaeded2cd4f1b5cd6e1af385bfaa` | `ev_ca8b7f0ea01ece78c023758c03b0cb77dadf81df8a88a0f15ae6c8265bf6a4fc` |
| modinfo author | `Mike Lockwood <lockwood@android.com>` | same |
| modinfo description | `Switch class driver` | `GPIO Switch driver` |
| license / intree | `GPL` / `Y` | `GPL` / `Y` |
| depends | empty | `switch_class` |
| vermagic | `5.4.254-android12-9-660864-g899afa163bc4-ab219 SMP preempt mod_unload modversions aarch64` | same |
| exports (`__ksymtab_gpl`) | `switch_dev_register`, `switch_dev_unregister`, `switch_set_state` | none |
| `__versions` imports | 20 symbols (20/20 CRC identical in ours) | 21 symbols (18/18 non-switch CRCs identical in ours) |

Live `lsmod` (read-only): `switch_class` used by `switch_gpio`, `sc27xx_typec`,
`extcon_usb_gpio`. No `switch-gpio` DT node exists on KI5m; `switch_gpio` binds
only legacy `platform_data`.

## Reconstructed ABI (`struct switch_dev`, 40 bytes, offsets from disassembly)

| Offset | Field | Evidence |
|---|---|---|
| `0x00` | `const char *name` | `name_show` `ldr x2, [x20]`; `device_create` format/drvdata |
| `0x08` | `struct device *dev` | `switch_set_state` `kobject_uevent_env(&sdev->dev->kobj, ...)` |
| `0x10` | `int index` | `switch_dev_register` `str w2, [x19,#16]` (`atomic_inc_return(&device_count)`) |
| `0x14` | `int state` | `switch_set_state` `ldr w8,[x0,#20]; cmp w8,w1; str w1,[x0,#20]` |
| `0x18` | `int (*print_name)(struct switch_dev *, char *)` | `name_show` `ldr x21,[x20,#24]`; `blr x21` |
| `0x20` | `int (*print_state)(struct switch_dev *, char *)` | `state_show` `ldr x21,[x20,#32]`; `blr x21` |

`switch_set_state` semantics: no-op when `state == sdev->state`; otherwise sets
`sdev->state`, allocates one zeroed page, fills `SWITCH_NAME=%s` /
`SWITCH_STATE=%s` (via optional `print_name`/`print_state` callbacks else
`"%d"`), strips trailing newline, emits `kobject_uevent_env(..., KOBJ_CHANGE,
envp)`, frees page. On OOM prints `out of memory in switch_set_state` and emits
bare `kobject_uevent(KOBJ_CHANGE)`.

sysfs class `switch`, device `name` / `state` read-only attributes:
- `name`: `print_name` if set, else `SWITCH_NAME=%s\n`
- `state`: `print_state` if set, else `%d\n`

`switch_dev_register`: lazy `class_create(THIS_MODULE, "switch")`,
`sdev->index = atomic_inc_return(&device_count)`,
`device_create(switch_class, NULL, MKDEV(0, sdev->index), NULL, sdev->name)`,
create `state` + `name` attributes, `dev_set_drvdata`, `sdev->state = 0`;
on failure prints `switch: Failed to register driver %s`.
`switch_dev_unregister`: remove both attrs, `device_destroy`.

`switch_gpio` (`gpio_switch_probe`): platform driver `switch-gpio`, reads
`struct gpio_switch_platform_data` from `dev->platform_data` (or optional DT
`label` / `gpios`), copies name @0, gpio @8, aux @16/@24, state strings @32/@40
into `gpio_switch_dev` (+0, +40, +48, +56, +64, +72), calls
`switch_dev_register`, `gpio_request`, `gpiod_direction_input`,
`request_threaded_irq`, `gpiod_get_raw_value`, `switch_set_state`; IRQ queues
`gpio_switch_work` on `system_wq` which re-reads GPIO raw value and updates
switch state. `sdev.print_state = gpio_switch_print_state` selects state string
by `!!sdev->state` and prints `%s\n`.

## Build + parity status

Out-of-tree build with `KDIR=/tmp/opencode/zvrh-thin-out`, `LLVM=1 LLVM_IAS=1
CROSS_COMPILE=aarch64-linux-gnu-` produces `switch_class.ko` and
`switch_gpio.ko` with exact modinfo author/description/license/depends/name and
`CONFIG_MODVERSIONS` CRC sections populated. `switch_gpio.ko` also declares
`of:N*T*Cswitch-gpio` aliases (additive, harmless).

Residual delta (honest): the 3 exported `switch_*` CRC32 values differ from
stock (`switch_set_state` `a1bc7c35` vs stock `e09e7e21`;
`switch_dev_register` `55b3a312` vs `d68ffca4`;
`switch_dev_unregister` `b63e989e` vs `c14c8280`). All 20 imported CRCs of
`switch_class.ko` and 18/18 non-switch imported CRCs of `switch_gpio.ko` match
stock exactly. Stock's `include/linux/switch.h` genksyms type spelling for the
3 exported prototypes was not recovered after ~1.35M candidate permutations;
ABI layout, symbol names, sysfs and uevent contracts are exact. Consequently
all OSS consumers (`sc27xx_typec`, `extcon-usb-gpio`, `switch_gpio`) are built
from OSS source against this kernel so their CRCs agree internally; mixing
untouched stock `.ko` consumers with this kernel would be rejected by
`CONFIG_MODVERSIONS` for those 3 symbols unless the stock header is recovered.
