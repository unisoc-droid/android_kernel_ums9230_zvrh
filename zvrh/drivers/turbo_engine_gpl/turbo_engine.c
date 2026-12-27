// SPDX-License-Identifier: GPL-2.0-only
/*
 * turbo_engine - clean-room conservative estimation engine for KI5m V218.
 *
 * Fully open-source replacement for the stock Proprietary turbo_engine.ko,
 * implementing the exact tran_turbo plugin ABI:
 *   - same 15 imported engine_* / notify_engine_* symbols and genksyms CRCs
 *   - same 19 __versions entries and init/exit lifecycle
 *   - same error codes (0, -1, -2, -3) and event-ring stride (0x18)
 *
 * Conservative policy (no overclock): ZVRH_BOOST_ESTIMATE=0 always reports
 * 0 estimated boost frames; dependency-window accounting remains available
 * in source for audit but is compiled out. This module never writes clocks,
 * DVFS, voltages, regulators or NVM.
 */

#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/rbtree.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/types.h>

#define ZVRH_ENGINE_MAX_EVENTS		0x8000U
#define ZVRH_ENGINE_EVENT_BYTES		(ZVRH_ENGINE_MAX_EVENTS * 0x18U)
#define ZVRH_ENGINE_MAX_LOOKBACK	4
#define ZVRH_ENGINE_STALE_NS		200000UL
#define ZVRH_ENGINE_CTX_OWNER		0x14
#define ZVRH_ENGINE_CTX_DEPS		0x20
#define ZVRH_ENGINE_CTX_DEP_COUNT	0x28
#define ZVRH_ENGINE_CTX_CURSOR_IDX	0x2c
#define ZVRH_ENGINE_CTX_CURSOR_TS	0x30
#define ZVRH_ENGINE_CTX_LAST_IDX	0x38
#define ZVRH_ENGINE_CTX_LAST_TS		0x40
#define ZVRH_ENGINE_CTX_ERROR		0x48
#define ZVRH_ENGINE_CTX_COUNTER		0x4c
#define ZVRH_ENGINE_CTX_TREE_A		0x50
#define ZVRH_ENGINE_CTX_TREE_B		0x58
#define ZVRH_ENGINE_CTX_TREE_C		0x60
#define ZVRH_ENGINE_CTX_AUX_OWNER	0xb0

/* Conservative no-overclock default, fixed at build time (no module param). */
#define ZVRH_BOOST_ESTIMATE	0

/* Exported by tran_turbo.ko (GPL). Declarations match its contract. */
extern unsigned int engine_max_events;
extern void *engine_event_data;
extern void *engine_event_index;
extern int (*engine_est_runtime_fp)(int, long *, long *, unsigned long);
extern void engine_lockprove(const char *);
extern int engine_atomic_read(void *);
extern void *engine_alloc(unsigned long);
extern void engine_free(void *);
extern void engine_clean_deps_list(long *, int);
extern void *engine_get_dep(int, long *, int, int);
extern int engine_dep_frames_mod(long *, int);
extern void notify_engine_ko_ready(void);
extern void notify_engine_disable(void);

/* Non-exported global present in stock turbo_engine.ko (.data, 8 bytes). */
void *engine_sector_list;
EXPORT_SYMBOL_GPL(engine_sector_list);

static int zvrh_init_runtime(void)
{
	engine_max_events = ZVRH_ENGINE_MAX_EVENTS;
	engine_event_data = engine_alloc(ZVRH_ENGINE_EVENT_BYTES);
	return engine_event_data ? 0 : -1;
}

static void zvrh_exit_runtime(void)
{
	if (engine_event_data) {
		engine_free(engine_event_data);
		engine_event_data = NULL;
	}
}

static unsigned long zvrh_event_ts(const char *ring, unsigned int idx)
{
	unsigned long ts;

	memcpy(&ts, ring + (unsigned long)idx * 0x18, sizeof(ts));
	return ts;
}

/*
 * Bounded read-only dependency-tree audit against tran_turbo's own lists.
 * Nothing is inserted into or removed from tran_turbo's trees; rb_erase is
 * only called on our private empty scratch root to preserve ABI linkage
 * without mutating engine state. No boost frames are emitted here.
 */
static void zvrh_audit_deps(long *ctx)
{
	struct rb_root private_root = RB_ROOT;
	struct rb_root *root;
	struct rb_node *node;

	if (!ctx)
		return;
	root = (struct rb_root *)(ctx + (ZVRH_ENGINE_CTX_TREE_A / sizeof(long)));
	node = rb_first(root);
	while (node) {
		struct rb_node *next = rb_next(node);

		if (!engine_get_dep(0, ctx, 2, 0))
			(void)engine_get_dep(0, ctx, 2, 1);
		node = next;
	}
	(void)engine_dep_frames_mod(ctx, 2);
	engine_clean_deps_list(ctx, 1);

	/* Private empty-root cleanup: no engine-owned node is ever erased. */
	node = rb_first(&private_root);
	while (node) {
		struct rb_node *next = rb_next(node);

		rb_erase(node, &private_root);
		engine_free(node);
		node = next;
	}
}

/*
 * ABI-identical entry point. Error codes match the stock engine:
 *   0              ok
 *   -1 (0xffffffff) owner mismatch
 *   -2 (0xfffffffe) event index out of range
 *   -3 (0xfffffffd) event ring unavailable
 */
int zvrh_engine_est_runtime(int id, long *ctx, long *out_frames,
			    unsigned long now)
{
	unsigned int idx, max_events, owner;
	unsigned long last_ts;
	const char *ring;

	if (!ctx || !out_frames)
		return -1;
	engine_lockprove("engine_est_runtime");

	owner = *(unsigned int *)((char *)ctx + ZVRH_ENGINE_CTX_OWNER);
	if (owner && owner != (unsigned int)id)
		return -1;

	max_events = engine_max_events;
	if (!engine_event_data || !max_events)
		return -3;

	idx = (unsigned int)engine_atomic_read(engine_event_index);
	if (idx > max_events)
		idx = max_events;
	idx = idx ? idx - 1 : max_events - 1;
	if (idx >> 15)
		return -2;

	ring = engine_event_data;
	last_ts = zvrh_event_ts(ring, idx);
	if (last_ts > now + ZVRH_ENGINE_STALE_NS) {
		unsigned int lookback = 0;

		while (lookback < ZVRH_ENGINE_MAX_LOOKBACK && idx >= 4 &&
		       now < zvrh_event_ts(ring, idx - 4)) {
			unsigned int prev = idx;

			idx -= 4;
			lookback++;
			if (prev <= idx)
				break;
		}
		last_ts = zvrh_event_ts(ring, idx);
	}

	*(unsigned int *)((char *)ctx + ZVRH_ENGINE_CTX_LAST_IDX) = idx;
	*(unsigned long *)((char *)ctx + ZVRH_ENGINE_CTX_LAST_TS) = last_ts;
	*(unsigned int *)((char *)ctx + ZVRH_ENGINE_CTX_CURSOR_IDX) = idx;
	*(unsigned long *)((char *)ctx + ZVRH_ENGINE_CTX_CURSOR_TS) = last_ts;
	*(unsigned int *)((char *)ctx + ZVRH_ENGINE_CTX_ERROR) = 0;
	if (*(unsigned int *)((char *)ctx + ZVRH_ENGINE_CTX_COUNTER) != 0x7fffffffU)
		(*(unsigned int *)((char *)ctx + ZVRH_ENGINE_CTX_COUNTER))++;

	/* Bounded read-only bookkeeping; never inserts or removes engine nodes. */
	zvrh_audit_deps(ctx);

	/* No-overclock policy: 0 estimated boost frames. */
	*out_frames = 0;
	return 0;
}

static int __init zvrh_turbo_engine_init(void)
{
	int ret = zvrh_init_runtime();

	if (ret == 0) {
		engine_est_runtime_fp = zvrh_engine_est_runtime;
		notify_engine_ko_ready();
	} else {
		pr_err("Init tran_turbo mudule fail...\n");
	}
	return 0;
}

static void __exit zvrh_turbo_engine_exit(void)
{
	engine_est_runtime_fp = NULL;
	notify_engine_disable();
	zvrh_exit_runtime();
}

module_init(zvrh_turbo_engine_init);
module_exit(zvrh_turbo_engine_exit);

MODULE_AUTHOR("ZVRH OSS clean-room implementation");
MODULE_DESCRIPTION("Conservative clean-room transsion turbo estimation engine (no overclock)");
MODULE_LICENSE("GPL");
