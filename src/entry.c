// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2026 dere3046
 */

#include <linux/errno.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/printk.h>

#include "chan.h"
#include "dev.h"
#include "kagc_vm.h"
#include "ksym.h"
#include "mem.h"
#include "runner.h"

static int g_bind_cpu = -1;
module_param_named(cpu, g_bind_cpu, int, 0444);

static int g_show_alarms = 1;
module_param_named(show_alarms, g_show_alarms, int, 0444);

static struct kagc_vm *g_vm;

static int __init kagc_init(void)
{
	int err;

	err = kagc_ksym_init();
	if (err) {
		return err;
	}

	g_vm = kagc_vzalloc(sizeof(*g_vm));
	if (!g_vm) {
		err = -ENOMEM;
		goto err_ksym;
	}

	kagc_chan_init(g_vm);
	kagc_mem_reset(g_vm, true);
	g_vm->show_alarms = g_show_alarms ? 1 : 0;

	err = kagc_runner_init(g_vm, g_bind_cpu);
	if (err) {
		goto err_vm;
	}

	err = kagc_dev_init(g_vm);
	if (err) {
		goto err_runner;
	}

	pr_info("[kagc] loaded vm=%zu bytes\n", sizeof(*g_vm));
	return 0;

err_runner:
	kagc_runner_exit(g_vm);
err_vm:
	kagc_vfree(g_vm);
	g_vm = NULL;
err_ksym:
	kagc_ksym_exit();
	return err;
}

static void __exit kagc_exit(void)
{
	kagc_dev_exit();
	kagc_runner_exit(g_vm);
	kagc_vfree(g_vm);
	g_vm = NULL;
	kagc_ksym_exit();
	pr_info("[kagc] unloaded\n");
}

module_init(kagc_init);
module_exit(kagc_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("dere3046");
MODULE_DESCRIPTION("EL1 Apollo Guidance Computer kernel module");
