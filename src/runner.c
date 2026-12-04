// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2026 dere3046
 */

#include <linux/errno.h>
#include <linux/hrtimer.h>
#include <linux/printk.h>
#include <linux/sched.h>
#include <linux/wait.h>
#include <asm/barrier.h>
#include <asm/sysreg.h>

#include "cpu.h"
#include "ksym.h"
#include "runner.h"

#define KAGC_BATCH_TIMED 2048U
#define KAGC_BATCH_MAX 4096U
#define KAGC_IDLE_SLEEP_NS 500000ULL

static inline u64 kagc_cntvct(void)
{
	isb();
	return read_sysreg(cntvct_el0);
}

static inline u64 kagc_cntfrq(void)
{
	u64 f = read_sysreg(cntfrq_el0);

	return f ? f : 24000000ULL;
}

static void kagc_runner_sleep_ns(u64 ns)
{
	ktime_t exp = ns_to_ktime(ns);

	set_current_state(TASK_IDLE);
	if (!kagc_kthread_should_stop()) {
		kagc_sched_hrtimeout(&exp, 50000ULL, HRTIMER_MODE_REL);
	}
	__set_current_state(TASK_RUNNING);
}

static u64 kagc_desired_cycles(u64 now_cnt, u64 cntfrq, u32 num, u32 den,
			       u64 *base_cnt, u64 *base_cycles)
{
	u64 step_ticks;
	u64 step_cycles;
	u64 elapsed;
	u64 chunks;

	if (den == 0) {
		den = 1;
	}
	if (num > 256U) {
		num = 256U;
	}
	if (den > 256U) {
		den = 256U;
	}

	step_ticks = cntfrq * (u64)den;
	step_cycles = KAGC_PER_SECOND * (u64)num;
	if (now_cnt < *base_cnt) {
		*base_cnt = now_cnt;
		return *base_cycles;
	}

	elapsed = now_cnt - *base_cnt;
	if (elapsed >= step_ticks) {
		chunks = elapsed / step_ticks;
		*base_cnt += chunks * step_ticks;
		*base_cycles += chunks * step_cycles;
		elapsed -= chunks * step_ticks;
	}
	return *base_cycles + (elapsed * step_cycles) / step_ticks;
}

static int kagc_runner_fn(void *arg)
{
	struct kagc_vm *vm = arg;
	u64 cntfrq = kagc_cntfrq();
	u64 base_cnt = kagc_cntvct();
	u64 base_cycles = 0;
	u32 local_epoch = 0;
	bool was_running = false;

	while (!kagc_kthread_should_stop()) {
		u32 cur_epoch;
		u64 desired;
		u32 done = 0;
		bool caught_up = false;

		if (!READ_ONCE(vm->running) || !READ_ONCE(vm->rom_loaded)) {
			was_running = false;
			wait_event_interruptible(
				vm->run_wait,
				(READ_ONCE(vm->running) &&
				 READ_ONCE(vm->rom_loaded)) ||
				kagc_kthread_should_stop());
			continue;
		}

		if (READ_ONCE(vm->yield_req)) {
			kagc_schedule();
			continue;
		}

		mutex_lock(&vm->exec_mutex);
		if (!vm->running || !vm->rom_loaded) {
			mutex_unlock(&vm->exec_mutex);
			continue;
		}

		cur_epoch = READ_ONCE(vm->sched_epoch);
		if (!was_running || cur_epoch != local_epoch) {
			base_cnt = kagc_cntvct();
			base_cycles = vm->cycle_counter;
			local_epoch = cur_epoch;
			was_running = true;
		}

		if (vm->speed_num == 0) {
			while (done < KAGC_BATCH_MAX &&
			       !READ_ONCE(vm->yield_req) &&
			       !kagc_kthread_should_stop()) {
				kagc_step(vm);
				done++;
			}
		} else {
			desired = kagc_desired_cycles(kagc_cntvct(), cntfrq,
						      vm->speed_num,
						      vm->speed_den,
						      &base_cnt, &base_cycles);
			while (vm->cycle_counter < desired &&
			       done < KAGC_BATCH_TIMED &&
			       !READ_ONCE(vm->yield_req) &&
			       !kagc_kthread_should_stop()) {
				kagc_step(vm);
				done++;
			}
			if (vm->cycle_counter >= desired) {
				caught_up = true;
			}
		}
		mutex_unlock(&vm->exec_mutex);

		wake_up_interruptible(&vm->cycle_wait);

		if (kagc_kthread_should_stop()) {
			break;
		}
		if (READ_ONCE(vm->yield_req)) {
			kagc_schedule();
		} else if (caught_up) {
			kagc_runner_sleep_ns(KAGC_IDLE_SLEEP_NS);
		} else if (need_resched()) {
			kagc_schedule();
		}
	}

	return 0;
}

int kagc_runner_init(struct kagc_vm *vm, int cpu)
{
	struct task_struct *task;

	mutex_init(&vm->exec_mutex);
	mutex_init(&vm->ctrl_mutex);
	init_waitqueue_head(&vm->run_wait);
	init_waitqueue_head(&vm->cycle_wait);
	vm->speed_num = 1;
	vm->speed_den = 1;
	vm->sched_epoch = 1;

	task = kagc_kthread_create(kagc_runner_fn, vm, "kagc-cpu");
	if (IS_ERR(task)) {
		return PTR_ERR(task);
	}
	if (cpu >= 0 && cpu < nr_cpu_ids && cpu_online(cpu)) {
		kagc_kthread_bind(task, (unsigned int)cpu);
	}
	vm->runner_task = task;
	kagc_wake_up_process(task);
	return 0;
}

void kagc_runner_exit(struct kagc_vm *vm)
{
	if (!vm || !vm->runner_task) {
		return;
	}
	WRITE_ONCE(vm->yield_req, 1);
	WRITE_ONCE(vm->running, 0);
	wake_up_interruptible(&vm->run_wait);
	wake_up_interruptible(&vm->cycle_wait);
	kagc_kthread_stop(vm->runner_task);
	vm->runner_task = NULL;
}

void kagc_runner_lock_quiesce(struct kagc_vm *vm)
{
	mutex_lock(&vm->ctrl_mutex);
	WRITE_ONCE(vm->yield_req, 1);
	mutex_lock(&vm->exec_mutex);
}

void kagc_runner_unlock(struct kagc_vm *vm)
{
	WRITE_ONCE(vm->yield_req, 0);
	mutex_unlock(&vm->exec_mutex);
	mutex_unlock(&vm->ctrl_mutex);
}

void kagc_runner_kick(struct kagc_vm *vm)
{
	vm->sched_epoch++;
	wake_up_interruptible(&vm->run_wait);
}
