// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2026 dere3046
 */

#include <linux/errno.h>
#include <linux/fs.h>
#include <linux/printk.h>

#include "core.h"
#include "ksym.h"

enum kagc_sym_id {
	KAGC_SYM_VZALLOC = 0,
	KAGC_SYM_VFREE,
	KAGC_SYM_KTHREAD_CREATE_NODE,
	KAGC_SYM_KTHREAD_BIND,
	KAGC_SYM_KTHREAD_STOP,
	KAGC_SYM_KTHREAD_SHOULD_STOP,
	KAGC_SYM_WAKE_UP_PROCESS,
	KAGC_SYM_SCHED_HRTIMEOUT,
	KAGC_SYM_SCHEDULE_TIMEOUT,
	KAGC_SYM_SCHEDULE,
	KAGC_SYM_MISC_REGISTER,
	KAGC_SYM_MISC_DEREGISTER,
	KAGC_SYM_NOOP_LLSEEK,
	KAGC_SYM_COUNT
};

struct kagc_sym_entry {
	const char *name;
	const char *fallback;
	bool required;
	unsigned long addr;
};

typedef void *(*kagc_vzalloc_fn)(unsigned long size);
typedef void (*kagc_vfree_fn)(const void *addr);
typedef struct task_struct *(*kagc_kthread_create_fn)(
	int (*threadfn)(void *data), void *data, int node,
	const char namefmt[], ...);
typedef void (*kagc_kthread_bind_fn)(struct task_struct *k, unsigned int cpu);
typedef int (*kagc_kthread_stop_fn)(struct task_struct *k);
typedef bool (*kagc_kthread_should_stop_fn)(void);
typedef int (*kagc_wake_up_fn)(struct task_struct *tsk);
typedef int (*kagc_hrtimeout_fn)(ktime_t *expires, u64 delta,
				 const enum hrtimer_mode mode);
typedef signed long (*kagc_timeout_fn)(signed long timeout);
typedef void (*kagc_schedule_fn)(void);
typedef int (*kagc_misc_reg_fn)(struct miscdevice *misc);
typedef void (*kagc_misc_dereg_fn)(struct miscdevice *misc);

static struct kagc_sym_entry g_syms[KAGC_SYM_COUNT] = {
	[KAGC_SYM_VZALLOC] = { "vzalloc_noprof", "vzalloc", true, 0 },
	[KAGC_SYM_VFREE] = { "vfree", NULL, true, 0 },
	[KAGC_SYM_KTHREAD_CREATE_NODE] = { "kthread_create_on_node", NULL, true, 0 },
	[KAGC_SYM_KTHREAD_BIND] = { "kthread_bind", NULL, true, 0 },
	[KAGC_SYM_KTHREAD_STOP] = { "kthread_stop", NULL, true, 0 },
	[KAGC_SYM_KTHREAD_SHOULD_STOP] = { "kthread_should_stop", NULL, true, 0 },
	[KAGC_SYM_WAKE_UP_PROCESS] = { "wake_up_process", NULL, true, 0 },
	[KAGC_SYM_SCHED_HRTIMEOUT] = { "schedule_hrtimeout_range", NULL, false, 0 },
	[KAGC_SYM_SCHEDULE_TIMEOUT] = { "schedule_timeout", NULL, true, 0 },
	[KAGC_SYM_SCHEDULE] = { "schedule", NULL, true, 0 },
	[KAGC_SYM_MISC_REGISTER] = { "misc_register", NULL, true, 0 },
	[KAGC_SYM_MISC_DEREGISTER] = { "misc_deregister", NULL, true, 0 },
	[KAGC_SYM_NOOP_LLSEEK] = { "noop_llseek", NULL, false, 0 },
};

static bool g_ksym_ready;

static __nocfi noinline unsigned long kagc_resolve(const char *name)
{
	unsigned long addr = 0;

	if (!name) {
		return 0;
	}
	if (kallrecon_klp) {
		addr = kallrecon_klp(name);
	}
	if (!addr) {
		addr = kallsyms_name_to_addr(name);
	}
	return addr;
}

int kagc_ksym_init(void)
{
	int i;
	int found = 0;

	if (g_ksym_ready) {
		return 0;
	}

	find_kallsyms_base();
	if (!klnum_val || !kallrecon_klp) {
		pr_err("[kagc] kallrecon init failed\n");
		return -ENODEV;
	}

	for (i = 0; i < KAGC_SYM_COUNT; i++) {
		struct kagc_sym_entry *s = &g_syms[i];

		s->addr = kagc_resolve(s->name);
		if (!s->addr && s->fallback) {
			s->addr = kagc_resolve(s->fallback);
		}
		if (s->addr) {
			found++;
		} else if (s->required) {
			pr_err("[kagc] missing symbol %s\n", s->name);
			return -ENOENT;
		}
	}

	g_ksym_ready = true;
	pr_info("[kagc] resolved %d/%d symbols (total=%u)\n",
		found, KAGC_SYM_COUNT, klnum_val);
	return 0;
}

void kagc_ksym_exit(void)
{
	int i;

	for (i = 0; i < KAGC_SYM_COUNT; i++) {
		g_syms[i].addr = 0;
	}
	g_ksym_ready = false;
}

__nocfi noinline void *kagc_vzalloc(unsigned long size)
{
	kagc_vzalloc_fn fn = (kagc_vzalloc_fn)g_syms[KAGC_SYM_VZALLOC].addr;

	if (!fn) {
		return NULL;
	}
	return fn(size);
}

__nocfi noinline void kagc_vfree(const void *addr)
{
	kagc_vfree_fn fn = (kagc_vfree_fn)g_syms[KAGC_SYM_VFREE].addr;

	if (fn && addr) {
		fn(addr);
	}
}

__nocfi noinline struct task_struct *kagc_kthread_create(int (*fn)(void *),
							  void *data,
							  const char *name)
{
	kagc_kthread_create_fn cfn;

	cfn = (kagc_kthread_create_fn)g_syms[KAGC_SYM_KTHREAD_CREATE_NODE].addr;
	if (!cfn) {
		return ERR_PTR(-ENODEV);
	}
	return cfn(fn, data, NUMA_NO_NODE, "%s", name ? name : "kagc");
}

__nocfi noinline void kagc_kthread_bind(struct task_struct *task,
					unsigned int cpu)
{
	kagc_kthread_bind_fn fn;

	fn = (kagc_kthread_bind_fn)g_syms[KAGC_SYM_KTHREAD_BIND].addr;
	if (fn && task) {
		fn(task, cpu);
	}
}

__nocfi noinline int kagc_kthread_stop(struct task_struct *task)
{
	kagc_kthread_stop_fn fn;

	fn = (kagc_kthread_stop_fn)g_syms[KAGC_SYM_KTHREAD_STOP].addr;
	if (!fn || !task) {
		return -ENODEV;
	}
	return fn(task);
}

__nocfi noinline bool kagc_kthread_should_stop(void)
{
	kagc_kthread_should_stop_fn fn;

	fn = (kagc_kthread_should_stop_fn)g_syms[KAGC_SYM_KTHREAD_SHOULD_STOP].addr;
	if (!fn) {
		return true;
	}
	return fn();
}

__nocfi noinline int kagc_wake_up_process(struct task_struct *task)
{
	kagc_wake_up_fn fn;

	fn = (kagc_wake_up_fn)g_syms[KAGC_SYM_WAKE_UP_PROCESS].addr;
	if (!fn || !task) {
		return 0;
	}
	return fn(task);
}

__nocfi noinline int kagc_sched_hrtimeout(ktime_t *expires, u64 delta_ns,
					  const enum hrtimer_mode mode)
{
	kagc_hrtimeout_fn fn;

	fn = (kagc_hrtimeout_fn)g_syms[KAGC_SYM_SCHED_HRTIMEOUT].addr;
	if (!fn) {
		return kagc_sched_timeout(1);
	}
	return fn(expires, delta_ns, mode);
}

__nocfi noinline signed long kagc_sched_timeout(signed long timeout)
{
	kagc_timeout_fn fn;

	fn = (kagc_timeout_fn)g_syms[KAGC_SYM_SCHEDULE_TIMEOUT].addr;
	if (!fn) {
		return 0;
	}
	return fn(timeout);
}

__nocfi noinline void kagc_schedule(void)
{
	kagc_schedule_fn fn = (kagc_schedule_fn)g_syms[KAGC_SYM_SCHEDULE].addr;

	if (fn) {
		fn();
	}
}

__nocfi noinline int kagc_misc_register(struct miscdevice *misc)
{
	kagc_misc_reg_fn fn;

	fn = (kagc_misc_reg_fn)g_syms[KAGC_SYM_MISC_REGISTER].addr;
	if (!fn) {
		return -ENODEV;
	}
	return fn(misc);
}

__nocfi noinline void kagc_misc_deregister(struct miscdevice *misc)
{
	kagc_misc_dereg_fn fn;

	fn = (kagc_misc_dereg_fn)g_syms[KAGC_SYM_MISC_DEREGISTER].addr;
	if (fn) {
		fn(misc);
	}
}

unsigned long kagc_noop_llseek_addr(void)
{
	return g_syms[KAGC_SYM_NOOP_LLSEEK].addr;
}
