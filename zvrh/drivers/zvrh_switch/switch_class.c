// SPDX-License-Identifier: GPL-2.0-only
/*
 * Clean-room implementation of the Android switch class for KI5m V218.
 *
 * Reconstructed solely from the shipped ABI contract (sysfs attributes,
 * uevent keys, exported symbol set and struct switch_dev offsets) documented
 * in zvrh-docs/SWITCH_CONTRACT.md. No proprietary source or binary code is copied.
 */

#include <linux/device.h>
#include <linux/gfp.h>
#include <linux/kdev_t.h>
#include <linux/kobject.h>
#include <linux/module.h>
#include <linux/printk.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/sysfs.h>

#include "switch.h"

#define SWITCH_UEVENT_BUF_LEN	120

static struct class *switch_class;
static atomic_t device_count = ATOMIC_INIT(0);

static ssize_t name_show(struct device *dev, struct device_attribute *attr,
			 char *buf)
{
	struct switch_dev *sdev = dev_get_drvdata(dev);

	if (sdev->print_name)
		return sdev->print_name(sdev, buf);

	return sprintf(buf, "SWITCH_NAME=%s\n", sdev->name);
}

static ssize_t state_show(struct device *dev, struct device_attribute *attr,
			  char *buf)
{
	struct switch_dev *sdev = dev_get_drvdata(dev);

	if (sdev->print_state)
		return sdev->print_state(sdev, buf);

	return sprintf(buf, "%d\n", sdev->state);
}

static DEVICE_ATTR_RO(name);
static DEVICE_ATTR_RO(state);

int switch_set_state(struct switch_dev *sdev, int state)
{
	char *buf;
	char name_env[SWITCH_UEVENT_BUF_LEN];
	char state_env[SWITCH_UEVENT_BUF_LEN];
	char *envp[3];
	int i = 0;
	int len;

	if (sdev->state == state)
		return 0;

	sdev->state = state;
	buf = (char *)get_zeroed_page(GFP_KERNEL);
	if (!buf) {
		pr_err("out of memory in switch_set_state\n");
		kobject_uevent(&sdev->dev->kobj, KOBJ_CHANGE);
		return 0;
	}

	if (sdev->print_name) {
		len = sdev->print_name(sdev, buf);
		if (len >= 1) {
			if (buf[len - 1] == '\n')
				buf[len - 1] = '\0';
			envp[i++] = buf;
		}
	} else {
		len = sprintf(buf, "SWITCH_NAME=%s", sdev->name);
		if (len >= 1) {
			if (buf[len - 1] == '\n')
				buf[len - 1] = '\0';
			snprintf(name_env, sizeof(name_env), "SWITCH_NAME=%s", buf);
			envp[i++] = name_env;
		}
	}

	if (sdev->print_state) {
		len = sdev->print_state(sdev, buf);
	} else {
		len = sprintf(buf, "%d\n", state);
	}
	if (len >= 1) {
		if (buf[len - 1] == '\n')
			buf[len - 1] = '\0';
		snprintf(state_env, sizeof(state_env), "SWITCH_STATE=%s", buf);
		envp[i++] = state_env;
	}
	envp[i] = NULL;

	kobject_uevent_env(&sdev->dev->kobj, KOBJ_CHANGE, envp);
	free_pages((unsigned long)buf, 0);
	return 0;
}
EXPORT_SYMBOL_GPL(switch_set_state);

int switch_dev_register(struct switch_dev *sdev)
{
	int ret;

	if (!switch_class) {
		switch_class = class_create(THIS_MODULE, "switch");
		if (IS_ERR(switch_class)) {
			ret = PTR_ERR(switch_class);
			pr_err("switch: Failed to register driver %s\n", sdev->name);
			return ret;
		}
	}

	sdev->index = atomic_inc_return(&device_count);
	sdev->dev = device_create(switch_class, NULL,
				  MKDEV(0, sdev->index), NULL, sdev->name);
	if (IS_ERR(sdev->dev)) {
		ret = PTR_ERR(sdev->dev);
		goto err_fail;
	}

	ret = device_create_file(sdev->dev, &dev_attr_state);
	if (ret < 0)
		goto err_device;
	ret = device_create_file(sdev->dev, &dev_attr_name);
	if (ret < 0)
		goto err_state_file;

	dev_set_drvdata(sdev->dev, sdev);
	sdev->state = 0;
	return 0;

err_state_file:
	device_remove_file(sdev->dev, &dev_attr_state);
err_device:
	device_destroy(switch_class, MKDEV(0, sdev->index));
err_fail:
	pr_err("switch: Failed to register driver %s\n", sdev->name);
	return ret;
}
EXPORT_SYMBOL_GPL(switch_dev_register);

void switch_dev_unregister(struct switch_dev *sdev)
{
	device_remove_file(sdev->dev, &dev_attr_state);
	device_remove_file(sdev->dev, &dev_attr_name);
	device_destroy(switch_class, MKDEV(0, sdev->index));
	dev_set_drvdata(sdev->dev, NULL);
}
EXPORT_SYMBOL_GPL(switch_dev_unregister);

static int __init switch_class_init(void)
{
	return 0;
}

static void __exit switch_class_exit(void)
{
	if (switch_class)
		class_destroy(switch_class);
}

module_init(switch_class_init);
module_exit(switch_class_exit);

MODULE_AUTHOR("Mike Lockwood <lockwood@android.com>");
MODULE_DESCRIPTION("Switch class driver");
MODULE_LICENSE("GPL");
