/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Clean-room ABI header for the Android switch class.
 *
 * Layout reconstructed from stock KI5m V218 switch_class.ko / switch_gpio.ko
 * (see zvrh-docs/SWITCH_CONTRACT.md). Consumed by external GPL modules sc27xx_typec.ko
 * and extcon-usb-gpio.ko via switch_dev_register/switch_dev_unregister/
 * switch_set_state; the first 40 bytes of struct switch_dev are ABI-frozen.
 */
#ifndef _ZVRH_SWITCH_H
#define _ZVRH_SWITCH_H

#include <linux/device.h>

struct switch_dev {
	const char *name;
	struct device *dev;
	int index;
	int state;
	int (*print_name)(struct switch_dev *sdev, char *buf);
	int (*print_state)(struct switch_dev *sdev, char *buf);
};

/* Superset of the legacy board/platform data layout observed in
 * stock switch_gpio.ko (name @0, gpio @8, aux @16/@24, state_strings @32/@40).
 */
struct gpio_switch_platform_data {
	const char *name;
	unsigned int gpio;
	unsigned int flags;
	unsigned int aux[2];
	const char *state_strings[2];
};

int switch_dev_register(struct switch_dev *sdev);
void switch_dev_unregister(struct switch_dev *sdev);
int switch_set_state(struct switch_dev *sdev, int state);

#endif /* _ZVRH_SWITCH_H */
