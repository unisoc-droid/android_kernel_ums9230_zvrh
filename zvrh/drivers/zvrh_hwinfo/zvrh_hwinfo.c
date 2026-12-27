// SPDX-License-Identifier: GPL-2.0-only
/*
 * zvrh_hwinfo - clean-room KI5m V218 /sys/transsion hardware-info provider.
 *
 * Conservative implementation: no clock, DVFS, thermal-policy, regulator,
 * or NVMEM writes. Exposes the same sysfs layout and four exported symbols
 * as stock tran_hwinfo.ko; all dynamic values are derived read-only from
 * device-tree properties or supplied by other in-tree drivers through
 * transsion_hwinfo_add().
 */

#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/kobject.h>
#include <linux/kthread.h>
#include <linux/list.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/string.h>
#include <linux/sysfs.h>
#include <linux/wait.h>

#define ZVRH_HWINFO_VALUE_MAX	1024

struct zvrh_hwinfo_node {
	struct list_head list;
	char *name;
	char *value;
	struct kobj_attribute attr;
};

struct zvrh_misc_node {
	struct list_head list;
	char *name;
	ssize_t (*show)(struct kobject *kobj, struct kobj_attribute *attr, char *buf);
	struct kobj_attribute attr;
};

static struct kobject *transsion_kobj;
static struct kobject *hwinfo_kobj;
static struct kobject *misc_kobj;

static DEFINE_SPINLOCK(zvrh_hwinfo_lock);
static LIST_HEAD(zvrh_hwinfo_pending);
static LIST_HEAD(zvrh_hwinfo_active);
static LIST_HEAD(zvrh_misc_list);
static DECLARE_WAIT_QUEUE_HEAD(zvrh_hwinfo_waitq);
static bool zvrh_hwinfo_dirty;
static struct task_struct *zvrh_hwinfo_thread;

static ssize_t zvrh_hwinfo_show(struct kobject *kobj,
				struct kobj_attribute *attr, char *buf)
{
	struct zvrh_hwinfo_node *node =
		container_of(attr, struct zvrh_hwinfo_node, attr);

	return snprintf(buf, PAGE_SIZE, "%s\n", node->value);
}

static ssize_t zvrh_misc_show(struct kobject *kobj,
			      struct kobj_attribute *attr, char *buf)
{
	struct zvrh_misc_node *node =
		container_of(attr, struct zvrh_misc_node, attr);

	if (!node->show)
		return 0;
	return node->show(kobj, attr, buf);
}

static ssize_t zvrh_board_temp_status_show(struct kobject *kobj,
					   struct kobj_attribute *attr, char *buf)
{
	/* Never alter thermal zones or cooling policy; report nominal status. */
	return snprintf(buf, PAGE_SIZE, "0\n");
}

static ssize_t zvrh_cardtray_status_show(struct kobject *kobj,
					 struct kobj_attribute *attr, char *buf)
{
	return snprintf(buf, PAGE_SIZE, "1\n");
}

/* Called from other drivers; may be called under a spinlock, so enqueue only. */
int transsion_hwinfo_add(const char *name, const char *value)
{
	struct zvrh_hwinfo_node *node;
	unsigned long flags;

	if (!name || !value)
		return -EINVAL;

	node = kzalloc(sizeof(*node), GFP_KERNEL);
	if (!node)
		return -ENOMEM;
	node->name = kstrdup(name, GFP_KERNEL);
	node->value = kstrndup(value, ZVRH_HWINFO_VALUE_MAX, GFP_KERNEL);
	if (!node->name || !node->value) {
		kfree(node->name);
		kfree(node->value);
		kfree(node);
		return -ENOMEM;
	}
	node->attr.attr.name = node->name;
	node->attr.attr.mode = 0444;
	node->attr.show = zvrh_hwinfo_show;

	spin_lock_irqsave(&zvrh_hwinfo_lock, flags);
	list_add_tail(&node->list, &zvrh_hwinfo_pending);
	zvrh_hwinfo_dirty = true;
	spin_unlock_irqrestore(&zvrh_hwinfo_lock, flags);
	wake_up(&zvrh_hwinfo_waitq);
	return 0;
}
EXPORT_SYMBOL_GPL(transsion_hwinfo_add);

int transsion_misc_add(const char *name,
		       ssize_t (*show)(struct kobject *, struct kobj_attribute *, char *),
		       ssize_t (*store)(struct kobject *, struct kobj_attribute *,
					const char *, size_t))
{
	struct zvrh_misc_node *node;
	struct zvrh_misc_node *it;
	int ret;

	if (!name || !show || !hwinfo_kobj || !misc_kobj)
		return -EINVAL;

	list_for_each_entry(it, &zvrh_misc_list, list) {
		if (!strcmp(it->name, name))
			return 1;
	}

	node = kzalloc(sizeof(*node), GFP_KERNEL);
	if (!node)
		return -ENOMEM;
	node->name = kstrdup(name, GFP_KERNEL);
	if (!node->name) {
		kfree(node);
		return -ENOMEM;
	}
	node->show = show;
	node->attr.attr.name = node->name;
	node->attr.attr.mode = 0664;
	node->attr.show = zvrh_misc_show;
	node->attr.store = NULL;

	ret = sysfs_add_file_to_group(misc_kobj, &node->attr.attr, NULL);
	if (ret) {
		kfree(node->name);
		kfree(node);
		return ret;
	}
	list_add_tail(&node->list, &zvrh_misc_list);
	return 0;
}
EXPORT_SYMBOL_GPL(transsion_misc_add);

/*
 * Stock EMI/UFS part-number tables map board-specific memory ID strings to
 * current_memory labels. Their values are board/NV data, not open-source
 * logic; clean-room build leaves the tables empty and conservatively returns
 * "no match" (0) so no memory-part or clock decision is made.
 */
int transsion_emi_detect(const void *emi_id, int len)
{
	return (emi_id && len > 0) ? 0 : 0;
}
EXPORT_SYMBOL_GPL(transsion_emi_detect);

int transsion_ufs_detect(short vendor_id, const char *name)
{
	return 0;
}
EXPORT_SYMBOL_GPL(transsion_ufs_detect);

static void zvrh_hwinfo_apply_one(struct zvrh_hwinfo_node *node)
{
	struct zvrh_hwinfo_node *it;
	char *old_value = NULL;
	unsigned long flags;

	spin_lock_irqsave(&zvrh_hwinfo_lock, flags);
	list_for_each_entry(it, &zvrh_hwinfo_active, list) {
		if (!strcmp(it->name, node->name)) {
			old_value = it->value;
			it->value = node->value;
			node->value = NULL;
			break;
		}
	}
	if (!old_value)
		list_add_tail(&node->list, &zvrh_hwinfo_active);
	spin_unlock_irqrestore(&zvrh_hwinfo_lock, flags);

	if (old_value) {
		kfree(old_value);
		kfree(node->name);
		kfree(node->value);
		kfree(node);
		return;
	}

	if (hwinfo_kobj)
		sysfs_add_file_to_group(hwinfo_kobj, &node->attr.attr, NULL);
}

static int zvrh_hwinfo_worker(void *unused)
{
	LIST_HEAD(local);
	unsigned long flags;

	while (!kthread_should_stop()) {
		DEFINE_WAIT(wait);

		prepare_to_wait(&zvrh_hwinfo_waitq, &wait, TASK_INTERRUPTIBLE);
		spin_lock_irqsave(&zvrh_hwinfo_lock, flags);
		if (zvrh_hwinfo_dirty) {
			list_splice_init(&zvrh_hwinfo_pending, &local);
			zvrh_hwinfo_dirty = false;
		}
		spin_unlock_irqrestore(&zvrh_hwinfo_lock, flags);

		if (list_empty(&local)) {
			if (kthread_should_stop()) {
				finish_wait(&zvrh_hwinfo_waitq, &wait);
				break;
			}
			schedule();
			finish_wait(&zvrh_hwinfo_waitq, &wait);
			continue;
		}
		finish_wait(&zvrh_hwinfo_waitq, &wait);

		while (!list_empty(&local)) {
			struct zvrh_hwinfo_node *node =
				list_first_entry(&local, struct zvrh_hwinfo_node, list);

			list_del(&node->list);
			zvrh_hwinfo_apply_one(node);
		}
	}
	return 0;
}

static void zvrh_hwinfo_populate_defaults(void)
{
	struct device_node *chosen;
	struct device_node *root;
	const char *serial = NULL;
	char *all_memory = NULL;
	char buf[ZVRH_HWINFO_VALUE_MAX];
	int count, i, len = 0;
	const char **entries;

	transsion_hwinfo_add("vendor", "transsion");

	chosen = of_find_node_by_path("/chosen");
	if (chosen) {
		count = of_property_count_strings(chosen, "transsion,emi-support");
		if (count > 0) {
			entries = kcalloc(count, sizeof(*entries), GFP_KERNEL);
			all_memory = kmalloc(ZVRH_HWINFO_VALUE_MAX, GFP_KERNEL);
			if (entries && all_memory) {
				for (i = 0; i < count; i++) {
					if (of_property_read_string_index(
						chosen, "transsion,emi-support",
						i, &entries[i]))
						continue;
					len += snprintf(all_memory + len,
						ZVRH_HWINFO_VALUE_MAX - len,
						"%s%s", i ? "\n" : "", entries[i]);
					if (len >= ZVRH_HWINFO_VALUE_MAX - 1)
						break;
				}
				if (len > 0) {
					transsion_hwinfo_add("all_memory", all_memory);
					if (i > 0)
						transsion_hwinfo_add("current_memory", entries[i - 1]);
				}
			}
			kfree(entries);
			kfree(all_memory);
		}
		of_node_put(chosen);
		chosen = NULL;
	}

	root = of_find_node_by_path("/");
	if (root) {
		of_property_read_string(root, "serial-number", &serial);
		of_node_put(root);
	}
	if (!serial && chosen) {
		chosen = of_find_node_by_path("/chosen");
		if (chosen) {
			of_property_read_string(chosen, "serial-number", &serial);
			of_node_put(chosen);
		}
	}
	if (serial && *serial)
		snprintf(buf, sizeof(buf), "%s", serial);
	else
		snprintf(buf, sizeof(buf), "0000000000000000");
	transsion_hwinfo_add("chip_uid", buf);

	/* Static placeholders; other OSS drivers may update via transsion_hwinfo_add(). */
	transsion_hwinfo_add("lcm_ic", "unknown");
	transsion_hwinfo_add("lcm_vendor", "unknown");
	transsion_hwinfo_add("lcm_inch", "unknown");
	transsion_hwinfo_add("touch_ic", "unknown");
	transsion_hwinfo_add("touch_vendor", "unknown");
	transsion_hwinfo_add("touch_firmware_version", "unknown");
	transsion_hwinfo_add("touch_firmware_update", "0");
	transsion_hwinfo_add("Fingerprint_sensor_ic", "unknown");
	transsion_hwinfo_add("Fingerprint_sensor_vendor", "unknown");
}

static int __init zvrh_hwinfo_init(void)
{
	int ret;

	transsion_kobj = kobject_create_and_add("transsion", NULL);
	if (!transsion_kobj)
		return -ENOMEM;
	hwinfo_kobj = kobject_create_and_add("hwinfo", transsion_kobj);
	if (!hwinfo_kobj) {
		ret = -ENOMEM;
		goto err_transsion;
	}
	misc_kobj = kobject_create_and_add("misc", transsion_kobj);
	if (!misc_kobj) {
		ret = -ENOMEM;
		goto err_hwinfo;
	}

	zvrh_hwinfo_thread = kthread_run(zvrh_hwinfo_worker, NULL, "khwinfo");
	if (IS_ERR(zvrh_hwinfo_thread)) {
		ret = PTR_ERR(zvrh_hwinfo_thread);
		zvrh_hwinfo_thread = NULL;
		goto err_misc;
	}

	zvrh_hwinfo_populate_defaults();
	transsion_misc_add("board_temp_status", zvrh_board_temp_status_show, NULL);
	transsion_misc_add("cardtray_status", zvrh_cardtray_status_show, NULL);
	return 0;

err_misc:
	kobject_put(misc_kobj);
	misc_kobj = NULL;
err_hwinfo:
	kobject_put(hwinfo_kobj);
	hwinfo_kobj = NULL;
err_transsion:
	kobject_put(transsion_kobj);
	transsion_kobj = NULL;
	return ret;
}

static void __exit zvrh_hwinfo_exit(void)
{
	struct zvrh_hwinfo_node *hn, *hn_tmp;
	struct zvrh_misc_node *mn, *mn_tmp;

	if (zvrh_hwinfo_thread) {
		kthread_stop(zvrh_hwinfo_thread);
		zvrh_hwinfo_thread = NULL;
	}
	list_for_each_entry_safe(hn, hn_tmp, &zvrh_hwinfo_pending, list) {
		list_del(&hn->list);
		kfree(hn->name);
		kfree(hn->value);
		kfree(hn);
	}
	list_for_each_entry_safe(hn, hn_tmp, &zvrh_hwinfo_active, list) {
		list_del(&hn->list);
		kfree(hn->name);
		kfree(hn->value);
		kfree(hn);
	}
	list_for_each_entry_safe(mn, mn_tmp, &zvrh_misc_list, list) {
		list_del(&mn->list);
		kfree(mn->name);
		kfree(mn);
	}
	kobject_put(misc_kobj);
	kobject_put(hwinfo_kobj);
	kobject_put(transsion_kobj);
}

module_init(zvrh_hwinfo_init);
module_exit(zvrh_hwinfo_exit);

MODULE_AUTHOR("hailin.li@transsion.com");
MODULE_DESCRIPTION("transsion hwinfo driver");
MODULE_LICENSE("GPL");
