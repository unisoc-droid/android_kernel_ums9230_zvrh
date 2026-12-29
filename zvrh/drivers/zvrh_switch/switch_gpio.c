// SPDX-License-Identifier: GPL-2.0-only
/*
 * Clean-room GPIO switch driver for KI5m V218.
 *
 * Registers platform driver "switch-gpio", consumes legacy
 * gpio_switch_platform_data or an optional "switch-gpio" DT node, mirrors the
 * GPIO raw value into the switch class and reports changes through a deferred
 * work item. Reconstructed from the shipped ABI contract in zvrh-docs/SWITCH_CONTRACT.md.
 */

#include <linux/gpio.h>
#include <linux/gpio/consumer.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_gpio.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/workqueue.h>

#include "switch.h"

#define GPIO_SWITCH_NAME	"switch-gpio"

struct gpio_switch_dev {
	struct switch_dev sdev;
	int gpio;
	const char *state_strings[2];
	int irq;
	struct work_struct work;
};

static int gpio_switch_print_state(struct switch_dev *sdev, char *buf)
{
	struct gpio_switch_dev *gdev =
		container_of(sdev, struct gpio_switch_dev, sdev);
	const char *str = gdev->state_strings[!!sdev->state];

	if (!str)
		return -EINVAL;

	return sprintf(buf, "%s\n", str);
}

static void gpio_switch_work(struct work_struct *work)
{
	struct gpio_switch_dev *gdev =
		container_of(work, struct gpio_switch_dev, work);
	int state;

	if (!gpiod_get_raw_value(gpio_to_desc(gdev->gpio)))
		state = 0;
	else
		state = 1;

	switch_set_state(&gdev->sdev, state);
}

static irqreturn_t gpio_irq_handler(int irq, void *dev_id)
{
	struct gpio_switch_dev *gdev = dev_id;

	queue_work(system_wq, &gdev->work);
	return IRQ_HANDLED;
}

static int gpio_switch_probe(struct platform_device *pdev)
{
	struct gpio_switch_platform_data *pdata = dev_get_platdata(&pdev->dev);
	struct gpio_switch_dev *gdev;
	const char *name = NULL;
	int ret;

	if (pdata) {
		name = pdata->name;
	} else if (pdev->dev.of_node) {
		name = of_get_property(pdev->dev.of_node, "label", NULL);
	}

	if (!name)
		name = GPIO_SWITCH_NAME;

	gdev = kzalloc(sizeof(*gdev), GFP_KERNEL);
	if (!gdev)
		return -ENOMEM;

	gdev->sdev.name = name;
	gdev->sdev.print_state = gpio_switch_print_state;
	gdev->state_strings[0] = pdata ? pdata->state_strings[0] : "0";
	gdev->state_strings[1] = pdata ? pdata->state_strings[1] : "1";

	if (pdata) {
		gdev->gpio = (int)pdata->gpio;
	} else if (pdev->dev.of_node) {
		gdev->gpio = of_get_named_gpio(pdev->dev.of_node, "gpios", 0);
		if (gdev->gpio < 0) {
			ret = gdev->gpio;
			goto err_free;
		}
	} else {
		ret = -ENODEV;
		goto err_free;
	}

	ret = switch_dev_register(&gdev->sdev);
	if (ret < 0)
		goto err_free;

	ret = gpio_request(gdev->gpio, name);
	if (ret < 0)
		goto err_switch;

	ret = gpiod_direction_input(gpio_to_desc(gdev->gpio));
	if (ret < 0)
		goto err_gpio;

	INIT_WORK(&gdev->work, gpio_switch_work);
	gdev->irq = gpiod_to_irq(gpio_to_desc(gdev->gpio));
	if (gdev->irq < 0) {
		ret = gdev->irq;
		goto err_gpio;
	}

	ret = request_threaded_irq(gdev->irq, NULL, gpio_irq_handler,
				   IRQF_TRIGGER_FALLING | IRQF_TRIGGER_RISING |
				   IRQF_ONESHOT, GPIO_SWITCH_NAME, gdev);
	if (ret < 0)
		goto err_gpio;

	platform_set_drvdata(pdev, gdev);
	switch_set_state(&gdev->sdev,
			 gpiod_get_raw_value(gpio_to_desc(gdev->gpio)));
	return 0;

err_gpio:
	gpio_free(gdev->gpio);
err_switch:
	switch_dev_unregister(&gdev->sdev);
err_free:
	kfree(gdev);
	return ret;
}

static int gpio_switch_remove(struct platform_device *pdev)
{
	struct gpio_switch_dev *gdev = platform_get_drvdata(pdev);

	cancel_work_sync(&gdev->work);
	if (gdev->irq >= 0)
		free_irq(gdev->irq, gdev);
	gpio_free(gdev->gpio);
	switch_dev_unregister(&gdev->sdev);
	kfree(gdev);
	platform_set_drvdata(pdev, NULL);
	return 0;
}

static const struct of_device_id gpio_switch_of_match[] = {
	{ .compatible = "switch-gpio" },
	{ },
};
MODULE_DEVICE_TABLE(of, gpio_switch_of_match);

static struct platform_driver gpio_switch_driver = {
	.probe		= gpio_switch_probe,
	.remove		= gpio_switch_remove,
	.driver		= {
		.name	= GPIO_SWITCH_NAME,
		.of_match_table = gpio_switch_of_match,
	},
};

module_platform_driver(gpio_switch_driver);

MODULE_AUTHOR("Mike Lockwood <lockwood@android.com>");
MODULE_DESCRIPTION("GPIO Switch driver");
MODULE_LICENSE("GPL");
