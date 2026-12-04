// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2026 dere3046
 */

#ifndef KAGC_KSYM_H
#define KAGC_KSYM_H

#include <linux/hrtimer.h>
#include <linux/miscdevice.h>
#include <linux/sched.h>
#include <linux/types.h>

int kagc_ksym_init(void);
void kagc_ksym_exit(void);

void *kagc_vzalloc(unsigned long size);
void kagc_vfree(const void *addr);

struct task_struct *kagc_kthread_create(int (*fn)(void *), void *data,
					const char *name);
void kagc_kthread_bind(struct task_struct *task, unsigned int cpu);
int kagc_kthread_stop(struct task_struct *task);
bool kagc_kthread_should_stop(void);
int kagc_wake_up_process(struct task_struct *task);

int kagc_sched_hrtimeout(ktime_t *expires, u64 delta_ns,
			 const enum hrtimer_mode mode);
signed long kagc_sched_timeout(signed long timeout);
void kagc_schedule(void);

int kagc_misc_register(struct miscdevice *misc);
void kagc_misc_deregister(struct miscdevice *misc);
unsigned long kagc_noop_llseek_addr(void);

#endif
