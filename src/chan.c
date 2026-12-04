// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2026 dere3046
 */

#include <linux/errno.h>
#include <linux/sched.h>
#include <linux/string.h>

#include "chan.h"
#include "hw.h"

int kagc_pkt_form(int chan, int val, u8 *pkt)
{
	if (chan < 0 || chan > 0x1ff) {
		return 1;
	}
	if (val < 0 || val > 0x7fff) {
		return 1;
	}
	if (!pkt) {
		return 1;
	}
	pkt[0] = (u8)(chan >> 3);
	pkt[1] = (u8)(0x40 | ((chan << 3) & 0x38) | ((val >> 12) & 0x07));
	pkt[2] = (u8)(0x80 | ((val >> 6) & 0x3f));
	pkt[3] = (u8)(0xc0 | (val & 0x3f));
	return 0;
}

int kagc_pkt_parse(const u8 *pkt, int *chan, int *val, int *ubit)
{
	if (!pkt || !chan || !val || !ubit) {
		return 1;
	}
	if (0x00 != (0xc0 & pkt[0])) {
		return 1;
	}
	if (0x40 != (0xc0 & pkt[1])) {
		return 1;
	}
	if (0x80 != (0xc0 & pkt[2])) {
		return 1;
	}
	if (0xc0 != (0xc0 & pkt[3])) {
		return 1;
	}
	*chan = ((pkt[0] & 0x1f) << 3) | ((pkt[1] >> 3) & 7);
	*val = ((pkt[1] << 12) & 0x7000) | ((pkt[2] << 6) & 0x0fc0) |
	       (pkt[3] & 0x003f);
	*ubit = 0x20 & pkt[0];
	return 0;
}

static u32 kagc_ring_count(const struct kagc_ring *r)
{
	return r->head - r->tail;
}

static void kagc_ring_push_overwrite(struct kagc_ring *r, const u8 *pkt)
{
	if (kagc_ring_count(r) >= KAGC_RING_SLOTS) {
		r->tail++;
		r->dropped++;
	}
	memcpy(r->pkts[r->head % KAGC_RING_SLOTS], pkt, 4);
	r->head++;
}

static int kagc_ring_push_strict(struct kagc_ring *r, const u8 *pkt)
{
	if (kagc_ring_count(r) >= KAGC_RING_SLOTS) {
		return -EAGAIN;
	}
	memcpy(r->pkts[r->head % KAGC_RING_SLOTS], pkt, 4);
	r->head++;
	return 0;
}

static int kagc_ring_pop(struct kagc_ring *r, u8 *pkt)
{
	if (kagc_ring_count(r) == 0) {
		return 0;
	}
	memcpy(pkt, r->pkts[r->tail % KAGC_RING_SLOTS], 4);
	r->tail++;
	return 1;
}

void kagc_chan_init(struct kagc_vm *vm)
{
	int i;

	spin_lock_init(&vm->io_lock);
	init_waitqueue_head(&vm->tx_wait);
	init_waitqueue_head(&vm->rx_wait);
	memset(&vm->tx_ring, 0, sizeof(vm->tx_ring));
	memset(&vm->rx_ring, 0, sizeof(vm->rx_ring));
	for (i = 0; i < 256; i++) {
		vm->ch_masks[i] = 077777;
	}
}

void kagc_chan_reset_rings(struct kagc_vm *vm)
{
	unsigned long flags;
	int i;

	spin_lock_irqsave(&vm->io_lock, flags);
	memset(&vm->tx_ring, 0, sizeof(vm->tx_ring));
	memset(&vm->rx_ring, 0, sizeof(vm->rx_ring));
	for (i = 0; i < 256; i++) {
		vm->ch_masks[i] = 077777;
	}
	spin_unlock_irqrestore(&vm->io_lock, flags);

	wake_up_interruptible(&vm->rx_wait);
}

void kagc_chan_output(struct kagc_vm *vm, int chan, int val)
{
	u8 pkt[4];
	unsigned long flags;

	if (chan == 7) {
		vm->in_chan[7] = vm->out_ch7 = (s16)(val & 0160);
		return;
	}
	if (chan == 013 && 0600 == (0600 & val) && !vm->cm_mode) {
		vm->erasable[0][KAGC_REG_RHCP] = (s16)vm->rhc_pitch;
		vm->erasable[0][KAGC_REG_RHCY] = (s16)vm->rhc_yaw;
		vm->erasable[0][KAGC_REG_RHCR] = (s16)vm->rhc_roll;
	}
	if (kagc_pkt_form(chan, val, pkt)) {
		return;
	}

	spin_lock_irqsave(&vm->io_lock, flags);
	kagc_ring_push_overwrite(&vm->tx_ring, pkt);
	spin_unlock_irqrestore(&vm->io_lock, flags);

	wake_up_interruptible(&vm->tx_wait);
}

int kagc_chan_input(struct kagc_vm *vm)
{
	u8 pkt[4];
	unsigned long flags;
	int popped_any = 0;
	int handled = 0;

	while (handled < 16) {
		int chan;
		int val;
		int ubit;
		int got;

		spin_lock_irqsave(&vm->io_lock, flags);
		got = kagc_ring_pop(&vm->rx_ring, pkt);
		spin_unlock_irqrestore(&vm->io_lock, flags);

		if (!got) {
			break;
		}
		popped_any = 1;
		if (kagc_pkt_parse(pkt, &chan, &val, &ubit)) {
			continue;
		}

		val &= 077777;
		if (ubit) {
			vm->ch_masks[chan] = val;
			continue;
		}
		if (chan & 0x80) {
			kagc_hw_unprog_inc(vm, chan, val);
			wake_up_interruptible(&vm->rx_wait);
			return 1;
		}

		val &= vm->ch_masks[chan];
		val |= kagc_hw_read_io(vm, chan) & ~vm->ch_masks[chan];
		kagc_hw_write_io(vm, chan, val);

		if (chan == 015) {
			vm->irq_req[5] = 1;
		} else if (chan == 0173) {
			vm->erasable[0][KAGC_REG_INLINK] = (s16)(val & 077777);
			vm->irq_req[7] = 1;
		} else if (chan == 0166) {
			vm->rhc_pitch = val;
			kagc_chan_output(vm, chan, val);
		} else if (chan == 0167) {
			vm->rhc_yaw = val;
			kagc_chan_output(vm, chan, val);
		} else if (chan == 0170) {
			vm->rhc_roll = val;
			kagc_chan_output(vm, chan, val);
		}
		handled++;
	}

	if (popped_any) {
		wake_up_interruptible(&vm->rx_wait);
	}
	return 0;
}

void kagc_chan_sync(struct kagc_vm *vm)
{
	int i;

	for (i = 0; i < 16; i++) {
		if (vm->out_ch10[i] != 0) {
			kagc_chan_output(vm, 010, vm->out_ch10[i]);
		}
	}
	for (i = 011; i < 0200; i++) {
		if (vm->in_chan[i] != 0) {
			kagc_chan_output(vm, i, vm->in_chan[i]);
		}
	}
	if (vm->dsky_ch163 != 0) {
		kagc_chan_output(vm, 0163, (int)vm->dsky_ch163);
	}
}

int kagc_chan_tx_pop(struct kagc_vm *vm, u8 *pkt)
{
	unsigned long flags;
	int got;

	spin_lock_irqsave(&vm->io_lock, flags);
	got = kagc_ring_pop(&vm->tx_ring, pkt);
	spin_unlock_irqrestore(&vm->io_lock, flags);
	return got;
}

bool kagc_chan_tx_empty(struct kagc_vm *vm)
{
	unsigned long flags;
	bool empty;

	spin_lock_irqsave(&vm->io_lock, flags);
	empty = kagc_ring_count(&vm->tx_ring) == 0;
	spin_unlock_irqrestore(&vm->io_lock, flags);
	return empty;
}

int kagc_chan_rx_push(struct kagc_vm *vm, const u8 *pkt)
{
	unsigned long flags;
	int ret;

	spin_lock_irqsave(&vm->io_lock, flags);
	ret = kagc_ring_push_strict(&vm->rx_ring, pkt);
	spin_unlock_irqrestore(&vm->io_lock, flags);
	return ret;
}

bool kagc_chan_rx_full(struct kagc_vm *vm)
{
	unsigned long flags;
	bool full;

	spin_lock_irqsave(&vm->io_lock, flags);
	full = kagc_ring_count(&vm->rx_ring) >= KAGC_RING_SLOTS;
	spin_unlock_irqrestore(&vm->io_lock, flags);
	return full;
}
