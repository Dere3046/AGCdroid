// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2026 dere3046
 */

#include <linux/errno.h>
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/poll.h>
#include <linux/printk.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/uaccess.h>
#include <linux/wait.h>

#include "chan.h"
#include "cpu.h"
#include "dev.h"
#include "hw.h"
#include "ksym.h"
#include "mem.h"
#include "runner.h"

#define KAGC_STEP_MAX 1000000U
#define KAGC_MEM_XFER_MAX 4096U

static struct kagc_vm *g_dev_vm;
static bool g_ctrl_reg;
static bool g_io_reg;

static void kagc_fill_regs(const struct kagc_vm *vm, struct kagc_regs *r)
{
	memset(r, 0, sizeof(*r));
	r->cycle_counter = vm->cycle_counter;
	r->running = vm->running;
	r->rom_loaded = vm->rom_loaded;
	r->a = (u32)(vm->erasable[0][KAGC_REG_A] & 0177777);
	r->l = (u32)(vm->erasable[0][KAGC_REG_L] & 0177777);
	r->q = (u32)(vm->erasable[0][KAGC_REG_Q] & 0177777);
	r->eb = (u32)(vm->erasable[0][KAGC_REG_EB] & 077777);
	r->fb = (u32)(vm->erasable[0][KAGC_REG_FB] & 077777);
	r->z = (u32)(vm->erasable[0][KAGC_REG_Z] & 0177777);
	r->bb = (u32)(vm->erasable[0][KAGC_REG_BB] & 077777);
	r->index_val = (u32)(vm->index_val & 077777);
	r->dsky_ch163 = vm->dsky_ch163;
	r->ch7 = (u32)(vm->out_ch7 & 077777);
	r->ch11 = (u32)(vm->in_chan[011] & 077777);
	r->ch12 = (u32)(vm->in_chan[012] & 077777);
	r->ch13 = (u32)(vm->in_chan[013] & 077777);
	r->ch14 = (u32)(vm->in_chan[014] & 077777);
	r->ch30 = (u32)(vm->in_chan[030] & 077777);
	r->ch31 = (u32)(vm->in_chan[031] & 077777);
	r->ch32 = (u32)(vm->in_chan[032] & 077777);
	r->ch33 = (u32)(vm->in_chan[033] & 077777);
	r->ch77 = (u32)(vm->in_chan[077] & 077777);
	r->standby = vm->standby;
	r->in_isr = vm->in_isr;
	r->allow_irq = vm->allow_irq;
	r->extra_code = vm->extra_code;
	r->restart_light = vm->restart_light;
	r->parity_fail = vm->parity_fail;
	r->inhibit_alarms = vm->inhibit_alarms;
	r->cm_mode = vm->cm_mode;
	r->last_alarm = vm->last_alarm;
	r->alarm_count = vm->alarm_count;
	r->speed_num = vm->speed_num;
	r->speed_den = vm->speed_den;
}

static long kagc_ioc_load_rom(struct kagc_vm *vm, unsigned long arg)
{
	struct kagc_rom_req req;
	u8 *buf;
	int err;

	if (copy_from_user(&req, (const void __user *)arg, sizeof(req))) {
		return -EFAULT;
	}
	if (req.size == 0 || (req.size & 1U) != 0 ||
	    req.size > KAGC_ROM_MAX_BYTES || !req.data_ptr) {
		return -EINVAL;
	}

	buf = kagc_vzalloc(req.size);
	if (!buf) {
		return -ENOMEM;
	}
	if (copy_from_user(buf, (const void __user *)(unsigned long)req.data_ptr,
			   req.size)) {
		kagc_vfree(buf);
		return -EFAULT;
	}

	kagc_runner_lock_quiesce(vm);
	WRITE_ONCE(vm->running, 0);
	err = kagc_mem_load_rom(vm, buf, req.size, req.flags);
	if (!err) {
		kagc_chan_reset_rings(vm);
		vm->sched_epoch++;
	}
	kagc_runner_unlock(vm);

	kagc_vfree(buf);
	wake_up_interruptible(&vm->cycle_wait);
	return err;
}

static long kagc_ioc_mem_rw(struct kagc_vm *vm, unsigned long arg, bool write)
{
	struct kagc_mem_req req;
	s16 *buf;
	u32 bytes;
	u32 i;
	long err = 0;

	if (copy_from_user(&req, (const void __user *)arg, sizeof(req))) {
		return -EFAULT;
	}
	if (req.count == 0 || req.count > KAGC_MEM_XFER_MAX || !req.buf_ptr) {
		return -EINVAL;
	}

	if (req.space == KAGC_SPACE_ERASABLE) {
		if (req.bank >= KAGC_EBANK_COUNT ||
		    (u32)req.offset + req.count > KAGC_EBANK_WORDS) {
			return -EINVAL;
		}
	} else if (req.space == KAGC_SPACE_FIXED) {
		if (write) {
			return -EROFS;
		}
		if (req.bank >= KAGC_FBANK_COUNT ||
		    (u32)req.offset + req.count > KAGC_FBANK_WORDS) {
			return -EINVAL;
		}
	} else if (req.space == KAGC_SPACE_CHANNEL) {
		if (req.bank != 0 ||
		    (u32)req.offset + req.count > KAGC_CHAN_COUNT) {
			return -EINVAL;
		}
	} else {
		return -EINVAL;
	}

	bytes = (u32)req.count * sizeof(s16);
	buf = kagc_vzalloc(bytes);
	if (!buf) {
		return -ENOMEM;
	}

	if (write) {
		if (copy_from_user(buf,
				   (const void __user *)(unsigned long)req.buf_ptr,
				   bytes)) {
			kagc_vfree(buf);
			return -EFAULT;
		}
	}

	kagc_runner_lock_quiesce(vm);
	if (req.space == KAGC_SPACE_ERASABLE) {
		for (i = 0; i < req.count; i++) {
			if (write) {
				kagc_mem_assign(vm, req.bank, req.offset + i,
						buf[i]);
			} else {
				buf[i] = vm->erasable[req.bank][req.offset + i];
			}
		}
	} else if (req.space == KAGC_SPACE_FIXED) {
		for (i = 0; i < req.count; i++) {
			buf[i] = vm->fixed[req.bank][req.offset + i];
		}
	} else {
		for (i = 0; i < req.count; i++) {
			if (write) {
				kagc_hw_write_io(vm, req.offset + i, buf[i]);
			} else {
				buf[i] = (s16)kagc_hw_read_io(vm,
							      req.offset + i);
			}
		}
	}
	kagc_runner_unlock(vm);

	if (!write) {
		if (copy_to_user((void __user *)(unsigned long)req.buf_ptr,
				 buf, bytes)) {
			err = -EFAULT;
		}
	}
	kagc_vfree(buf);
	return err;
}

static long kagc_ioc_snap(struct kagc_vm *vm, unsigned long arg, bool load)
{
	struct kagc_snap *snap;
	long err = 0;

	BUILD_BUG_ON(_IOC_SIZE(KAGC_IOC_SAVE_SNAP) != sizeof(*snap));
	snap = kagc_vzalloc(sizeof(*snap));
	if (!snap) {
		return -ENOMEM;
	}

	if (load) {
		if (copy_from_user(snap, (const void __user *)arg,
				   sizeof(*snap))) {
			kagc_vfree(snap);
			return -EFAULT;
		}
		kagc_runner_lock_quiesce(vm);
		if (!vm->rom_loaded) {
			err = -ENOENT;
		} else {
			WRITE_ONCE(vm->running, 0);
			err = kagc_mem_load_snap(vm, snap);
			if (!err) {
				vm->sched_epoch++;
			}
		}
		kagc_runner_unlock(vm);
	} else {
		kagc_runner_lock_quiesce(vm);
		kagc_mem_save_snap(vm, snap);
		kagc_runner_unlock(vm);
		if (copy_to_user((void __user *)arg, snap, sizeof(*snap))) {
			err = -EFAULT;
		}
	}

	kagc_vfree(snap);
	return err;
}

static long kagc_ctrl_ioctl(struct file *f, unsigned int cmd, unsigned long arg)
{
	struct kagc_vm *vm = g_dev_vm;

	(void)f;
	if (!vm) {
		return -ENODEV;
	}

	switch (cmd) {
	case KAGC_IOC_LOAD_ROM:
		return kagc_ioc_load_rom(vm, arg);

	case KAGC_IOC_START:
	{
		long err = 0;

		kagc_runner_lock_quiesce(vm);
		if (!vm->rom_loaded) {
			err = -ENOENT;
		} else {
			WRITE_ONCE(vm->running, 1);
			kagc_runner_kick(vm);
		}
		kagc_runner_unlock(vm);
		return err;
	}

	case KAGC_IOC_STOP:
		kagc_runner_lock_quiesce(vm);
		WRITE_ONCE(vm->running, 0);
		kagc_runner_unlock(vm);
		wake_up_interruptible(&vm->cycle_wait);
		return 0;

	case KAGC_IOC_STEP:
	{
		u32 steps;
		u32 i;
		long err = 0;

		if (copy_from_user(&steps, (const void __user *)arg,
				   sizeof(steps))) {
			return -EFAULT;
		}
		if (steps == 0 || steps > KAGC_STEP_MAX) {
			return -EINVAL;
		}
		kagc_runner_lock_quiesce(vm);
		if (!vm->rom_loaded) {
			err = -ENOENT;
		} else {
			WRITE_ONCE(vm->running, 0);
			for (i = 0; i < steps; i++) {
				kagc_step(vm);
			}
			vm->sched_epoch++;
		}
		kagc_runner_unlock(vm);
		wake_up_interruptible(&vm->cycle_wait);
		return err;
	}

	case KAGC_IOC_RESET:
	{
		u32 mode;
		long err = 0;

		if (copy_from_user(&mode, (const void __user *)arg,
				   sizeof(mode))) {
			return -EFAULT;
		}
		kagc_runner_lock_quiesce(vm);
		if (!vm->rom_loaded) {
			err = -ENOENT;
		} else if (mode == 0) {
			WRITE_ONCE(vm->running, 0);
			kagc_mem_reset(vm, false);
			kagc_chan_reset_rings(vm);
			vm->sched_epoch++;
		} else {
			kagc_hw_gojam(vm, true);
			vm->sched_epoch++;
		}
		kagc_runner_unlock(vm);
		wake_up_interruptible(&vm->cycle_wait);
		return err;
	}

	case KAGC_IOC_SET_SPEED:
	{
		struct kagc_speed sp;

		if (copy_from_user(&sp, (const void __user *)arg, sizeof(sp))) {
			return -EFAULT;
		}
		if (sp.num > 256U || sp.den > 256U ||
		    (sp.num != 0 && sp.den == 0)) {
			return -EINVAL;
		}
		kagc_runner_lock_quiesce(vm);
		vm->speed_num = sp.num;
		vm->speed_den = sp.den;
		vm->sched_epoch++;
		kagc_runner_unlock(vm);
		return 0;
	}

	case KAGC_IOC_SET_FLAGS:
	{
		u32 cfg;

		if (copy_from_user(&cfg, (const void __user *)arg,
				   sizeof(cfg))) {
			return -EFAULT;
		}
		kagc_runner_lock_quiesce(vm);
		vm->inhibit_alarms = (cfg & KAGC_CFG_INHIBIT_ALARMS) ? 1 : 0;
		vm->show_alarms = (cfg & KAGC_CFG_SHOW_ALARMS) ? 1 : 0;
		vm->check_parity = (cfg & KAGC_CFG_CHECK_PARITY) ? 1 : 0;
		vm->cm_mode = (cfg & KAGC_CFG_CM_MODE) ? 1 : 0;
		kagc_runner_unlock(vm);
		return 0;
	}

	case KAGC_IOC_GET_REGS:
	{
		struct kagc_regs regs;

		kagc_runner_lock_quiesce(vm);
		kagc_fill_regs(vm, &regs);
		kagc_runner_unlock(vm);
		if (copy_to_user((void __user *)arg, &regs, sizeof(regs))) {
			return -EFAULT;
		}
		return 0;
	}

	case KAGC_IOC_PEEK:
		return kagc_ioc_mem_rw(vm, arg, false);

	case KAGC_IOC_POKE:
		return kagc_ioc_mem_rw(vm, arg, true);

	case KAGC_IOC_SAVE_SNAP:
		return kagc_ioc_snap(vm, arg, false);

	case KAGC_IOC_LOAD_SNAP:
		return kagc_ioc_snap(vm, arg, true);

	case KAGC_IOC_WAIT_CYCLES:
	{
		u64 target;
		long ret;

		if (copy_from_user(&target, (const void __user *)arg,
				   sizeof(target))) {
			return -EFAULT;
		}
		ret = wait_event_interruptible_timeout(
			vm->cycle_wait,
			READ_ONCE(vm->cycle_counter) >= target ||
			!READ_ONCE(vm->running),
			10 * HZ);
		if (ret < 0) {
			return ret;
		}
		return 0;
	}

	default:
		return -ENOTTY;
	}
}

static int kagc_io_open(struct inode *inode, struct file *f)
{
	struct kagc_vm *vm = g_dev_vm;

	(void)inode;
	(void)f;
	if (!vm) {
		return -ENODEV;
	}
	kagc_runner_lock_quiesce(vm);
	if (vm->rom_loaded && kagc_chan_tx_empty(vm)) {
		kagc_chan_sync(vm);
	}
	kagc_runner_unlock(vm);
	return 0;
}

static ssize_t kagc_io_read(struct file *f, char __user *ubuf, size_t n,
			    loff_t *off)
{
	struct kagc_vm *vm = g_dev_vm;
	u8 tmp[256];
	size_t total = 0;

	(void)off;
	if (!vm) {
		return -ENODEV;
	}
	if (n < 4) {
		return -EINVAL;
	}
	n &= ~3UL;

	while (kagc_chan_tx_empty(vm)) {
		if (f->f_flags & O_NONBLOCK) {
			return -EAGAIN;
		}
		if (wait_event_interruptible(vm->tx_wait,
					     !kagc_chan_tx_empty(vm))) {
			return -ERESTARTSYS;
		}
	}

	while (total < n) {
		size_t chunk = 0;

		while (chunk + 4 <= sizeof(tmp) && total + chunk + 4 <= n &&
		       kagc_chan_tx_pop(vm, tmp + chunk)) {
			chunk += 4;
		}
		if (chunk == 0) {
			break;
		}
		if (copy_to_user(ubuf + total, tmp, chunk)) {
			return total > 0 ? (ssize_t)total : -EFAULT;
		}
		total += chunk;
	}
	return (ssize_t)total;
}

static ssize_t kagc_io_write(struct file *f, const char __user *ubuf, size_t n,
			     loff_t *off)
{
	struct kagc_vm *vm = g_dev_vm;
	u8 tmp[256];
	size_t written = 0;

	(void)off;
	if (!vm) {
		return -ENODEV;
	}
	if (n < 4 || (n & 3UL) != 0) {
		return -EINVAL;
	}

	while (written < n) {
		size_t chunk = n - written;
		size_t pos = 0;

		if (chunk > sizeof(tmp)) {
			chunk = sizeof(tmp);
		}
		if (copy_from_user(tmp, ubuf + written, chunk)) {
			return written > 0 ? (ssize_t)written : -EFAULT;
		}

		while (pos + 4 <= chunk) {
			int err = kagc_chan_rx_push(vm, tmp + pos);

			if (err == -EAGAIN) {
				if (written > 0 || pos > 0) {
					return (ssize_t)(written + pos);
				}
				if (f->f_flags & O_NONBLOCK) {
					return -EAGAIN;
				}
				if (wait_event_interruptible(
					    vm->rx_wait,
					    !kagc_chan_rx_full(vm))) {
					return -ERESTARTSYS;
				}
				continue;
			}
			pos += 4;
		}
		written += pos;
	}
	return (ssize_t)written;
}

static __poll_t kagc_io_poll(struct file *f, struct poll_table_struct *wait)
{
	struct kagc_vm *vm = g_dev_vm;
	__poll_t mask = 0;

	if (!vm) {
		return EPOLLERR | EPOLLHUP;
	}
	poll_wait(f, &vm->tx_wait, wait);
	poll_wait(f, &vm->rx_wait, wait);
	if (!kagc_chan_tx_empty(vm)) {
		mask |= EPOLLIN | EPOLLRDNORM;
	}
	if (!kagc_chan_rx_full(vm)) {
		mask |= EPOLLOUT | EPOLLWRNORM;
	}
	return mask;
}

static struct file_operations g_ctrl_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = kagc_ctrl_ioctl,
#ifdef CONFIG_COMPAT
	.compat_ioctl = kagc_ctrl_ioctl,
#endif
};

static struct file_operations g_io_fops = {
	.owner = THIS_MODULE,
	.open = kagc_io_open,
	.read = kagc_io_read,
	.write = kagc_io_write,
	.poll = kagc_io_poll,
};

static struct miscdevice g_ctrl_dev = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = KAGC_DEV_CTRL,
	.fops = &g_ctrl_fops,
	.mode = 0600,
};

static struct miscdevice g_io_dev = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = KAGC_DEV_IO,
	.fops = &g_io_fops,
	.mode = 0600,
};

int kagc_dev_init(struct kagc_vm *vm)
{
	unsigned long llseek_addr;
	int err;

	if (!vm) {
		return -EINVAL;
	}
	g_dev_vm = vm;
	llseek_addr = kagc_noop_llseek_addr();
	if (llseek_addr) {
		g_ctrl_fops.llseek = (void *)llseek_addr;
		g_io_fops.llseek = (void *)llseek_addr;
	}

	err = kagc_misc_register(&g_ctrl_dev);
	if (err) {
		g_dev_vm = NULL;
		return err;
	}
	g_ctrl_reg = true;

	err = kagc_misc_register(&g_io_dev);
	if (err) {
		kagc_misc_deregister(&g_ctrl_dev);
		g_ctrl_reg = false;
		g_dev_vm = NULL;
		return err;
	}
	g_io_reg = true;
	return 0;
}

void kagc_dev_exit(void)
{
	if (g_io_reg) {
		kagc_misc_deregister(&g_io_dev);
		g_io_reg = false;
	}
	if (g_ctrl_reg) {
		kagc_misc_deregister(&g_ctrl_dev);
		g_ctrl_reg = false;
	}
	g_dev_vm = NULL;
}
