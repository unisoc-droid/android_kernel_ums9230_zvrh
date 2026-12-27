// SPDX-License-Identifier: GPL-2.0-only
/*
 * zvrh_resmonitor - clean-room KI5m V218 /proc/resource_monitor/mem_info.
 *
 * Read-only process memory telemetry matching the shipped RLK ResourceMonitor
 * output format. No hardware, thermal, clock, regulator, or process writes.
 */

#include <linux/cred.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/proc_fs.h>
#include <linux/rcupdate.h>
#include <linux/seq_file.h>
#include <linux/sched.h>
#include <linux/sched/mm.h>
#include <linux/sched/signal.h>
#include <linux/slab.h>
#include <linux/sort.h>
#include <linux/time64.h>
#include <linux/uaccess.h>

#define ZVRH_RESMON_TOP	50

struct zvrh_proc_stat {
	int pid;
	int uid;
	int adj;
	char name[TASK_COMM_LEN];
	unsigned long rss;	/* pages */
	unsigned long total_vm;	/* pages */
};

static struct proc_dir_entry *zvrh_resmon_parent;

static int zvrh_stat_cmp(const void *a, const void *b)
{
	const struct zvrh_proc_stat *sa = a;
	const struct zvrh_proc_stat *sb = b;

	if (sa->rss < sb->rss)
		return 1;
	if (sa->rss > sb->rss)
		return -1;
	return sa->pid - sb->pid;
}

static void zvrh_replace_space(char *s)
{
	for (; *s; s++)
		if (*s == ' ')
			*s = '_';
}

static int zvrh_mem_info_show(struct seq_file *m, void *v)
{
	struct zvrh_proc_stat *stats;
	struct timespec64 now;
	struct tm tm;
	int count = 0;
	struct task_struct *p;

	stats = kcalloc(ZVRH_RESMON_TOP, sizeof(*stats), GFP_KERNEL);
	if (!stats)
		return -ENOMEM;

	rcu_read_lock();
	for_each_process(p) {
		struct mm_struct *mm;
		struct zvrh_proc_stat *s;
		unsigned long rss, total_vm;

		if (!p->cred || !p->signal)
			continue;
		mm = get_task_mm(p);
		if (!mm)
			continue;
		rss = get_mm_rss(mm);
		total_vm = mm->total_vm;
		mmput(mm);
		if (!rss)
			continue;

		/* Maintain the top ZVRH_RESMON_TOP entries by RSS (descending). */
		if (count < ZVRH_RESMON_TOP) {
			s = &stats[count++];
		} else if (rss <= stats[ZVRH_RESMON_TOP - 1].rss) {
			continue;
		} else {
			s = &stats[ZVRH_RESMON_TOP - 1];
		}
		s->pid = p->pid;
		s->uid = from_kuid_munged(current_user_ns(), p->cred->euid);
		s->adj = p->signal->oom_score_adj;
		strscpy(s->name, p->comm, sizeof(s->name));
		s->rss = rss;
		s->total_vm = total_vm;
		if (count == ZVRH_RESMON_TOP)
			sort(stats, count, sizeof(*stats), zvrh_stat_cmp, NULL);
	}
	rcu_read_unlock();

	sort(stats, count, sizeof(*stats), zvrh_stat_cmp, NULL);

	ktime_get_real_ts64(&now);
	time64_to_tm(now.tv_sec + sys_tz.tz_minuteswest * 60, 0, &tm);
	seq_printf(m, "pid_cnt is %d\n", count);
	seq_printf(m, "Current time is: (%02d-%02d %02d:%02d:%02d)\n",
		   tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
	seq_puts(m, "\n==========show top mem info=============== \n");
	seq_puts(m, "Show top process mem info \n");
	seq_puts(m, "\t  PID\t  UID\t  ADJ\t            Name\t      Resident\t     Total_Vm\t      Shared\n");

	{
		int i;
		for (i = 0; i < count; i++) {
			struct zvrh_proc_stat *s = &stats[i];

		zvrh_replace_space(s->name);
			seq_printf(m, "\t%5d\t%5d\t%5d\t%16s\t%15ld\t%15ld\t%15ld\n",
				   s->pid, s->uid, s->adj, s->name,
				   s->rss << 2, s->total_vm << 2, 0L);
		}
	}
	kfree(stats);
	return 0;
}

static int zvrh_mem_info_open(struct inode *inode, struct file *file)
{
	return single_open(file, zvrh_mem_info_show, NULL);
}

static const struct file_operations zvrh_mem_info_fops = {
	.owner		= THIS_MODULE,
	.open		= zvrh_mem_info_open,
	.read		= seq_read,
	.llseek		= seq_lseek,
	.release	= single_release,
};

static int __init zvrh_resmonitor_init(void)
{
	zvrh_resmon_parent = proc_mkdir("resource_monitor", NULL);
	if (!zvrh_resmon_parent)
		return -ENOMEM;
	if (!proc_create("mem_info", 0444, zvrh_resmon_parent, &zvrh_mem_info_fops)) {
		remove_proc_entry("resource_monitor", NULL);
		zvrh_resmon_parent = NULL;
		return -ENOMEM;
	}
	return 0;
}

static void __exit zvrh_resmonitor_exit(void)
{
	remove_proc_entry("mem_info", zvrh_resmon_parent);
	remove_proc_entry("resource_monitor", NULL);
	zvrh_resmon_parent = NULL;
}

module_init(zvrh_resmonitor_init);
module_exit(zvrh_resmonitor_exit);

MODULE_AUTHOR("yafang.mao@reallytek.com");
MODULE_DESCRIPTION("RLK ResourceMonitor driver");
MODULE_LICENSE("GPL");
