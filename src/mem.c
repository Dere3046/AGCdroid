// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2026 dere3046
 */

#include <linux/errno.h>
#include <linux/string.h>

#include "mem.h"

s16 *kagc_mem_find(struct kagc_vm *vm, int addr12)
{
	int eb;
	int fb;
	s16 *addr;

	addr12 &= 07777;
	if (addr12 == 067) {
		vm->night_watchman = 0;
	}

	if (addr12 < 00400) {
		return &vm->erasable[0][addr12 & 00377];
	} else if (addr12 < 01000) {
		return &vm->erasable[1][addr12 & 00377];
	} else if (addr12 < 01400) {
		return &vm->erasable[2][addr12 & 00377];
	} else if (addr12 < 02000) {
		eb = 7 & (vm->erasable[0][KAGC_REG_EB] >> 8);
		return &vm->erasable[eb][addr12 & 00377];
	} else if (addr12 < 04000) {
		fb = 037 & (vm->erasable[0][KAGC_REG_FB] >> 10);
		if (030 == (fb & 030) && (vm->out_ch7 & 0100) != 0) {
			fb += 010;
		}
	} else if (addr12 < 06000) {
		fb = 2;
	} else {
		fb = 3;
	}

	addr = &vm->fixed[fb][addr12 & 01777];
	if (vm->check_parity) {
		u16 linear = (u16)(fb * KAGC_FBANK_WORDS + (addr12 & 01777));
		s16 expected = (s16)((vm->parities[linear / 32] >>
				      (linear % 32)) & 1);
		s16 word = (s16)(((*addr) << 1) | expected);

		word ^= word >> 8;
		word ^= word >> 4;
		word ^= word >> 2;
		word ^= word >> 1;
		word &= 1;
		if (word != 1) {
			vm->parity_fail = 1;
			vm->in_chan[077] |= KAGC_CH77_PARITY_FAIL;
		}
	}
	return addr;
}

void kagc_mem_assign(struct kagc_vm *vm, int bank, int offset, int val)
{
	if (bank < 0 || bank >= KAGC_EBANK_COUNT) {
		return;
	}
	if (offset < 0 || offset >= KAGC_EBANK_WORDS) {
		return;
	}
	if (bank == 0) {
		switch (offset) {
		case KAGC_REG_Z:
			vm->next_z = val;
			break;
		case KAGC_REG_CYR:
			val &= 077777;
			if (0 != (val & 1)) {
				val = (val >> 1) | 040000;
			} else {
				val = val >> 1;
			}
			break;
		case KAGC_REG_SR:
			val &= 077777;
			if (0 != (val & 040000)) {
				val = (val >> 1) | 040000;
			} else {
				val = val >> 1;
			}
			break;
		case KAGC_REG_CYL:
			val &= 077777;
			if (0 != (val & 040000)) {
				val = (val << 1) + 1;
			} else {
				val = val << 1;
			}
			break;
		case KAGC_REG_EDOP:
			val &= 077777;
			val = (val >> 7) & 0177;
			break;
		case KAGC_REG_ZERO:
			val = KAGC_P0;
			break;
		default:
			break;
		}
		if (offset >= KAGC_REG16 || (offset >= 020 && offset <= 023)) {
			vm->erasable[0][offset] = (s16)(val & 077777);
		} else {
			vm->erasable[0][offset] = (s16)(val & 0177777);
		}
	} else {
		vm->erasable[bank][offset] = (s16)(val & 077777);
	}
}

void kagc_mem_assign_ptr(struct kagc_vm *vm, s16 *ptr, int val)
{
	long addr;

	if (!ptr) {
		return;
	}
	addr = ptr - &vm->erasable[0][0];
	if (addr >= 0 && addr < (KAGC_EBANK_COUNT * KAGC_EBANK_WORDS)) {
		kagc_mem_assign(vm, (int)(addr / KAGC_EBANK_WORDS),
				(int)(addr & (KAGC_EBANK_WORDS - 1)), val);
	}
}

void kagc_mem_reset(struct kagc_vm *vm, bool clear_fixed)
{
	int i;

	if (clear_fixed) {
		memset(vm->fixed, 0, sizeof(vm->fixed));
		memset(vm->parities, 0, sizeof(vm->parities));
		vm->check_parity = 0;
		vm->rom_loaded = 0;
	}

	memset(vm->in_chan, 0, sizeof(vm->in_chan));
	vm->in_chan[030] = 037777;
	vm->in_chan[031] = 077777;
	vm->in_chan[032] = 077777;
	vm->in_chan[033] = 077777;

	memset(vm->erasable, 0, sizeof(vm->erasable));
	vm->erasable[0][KAGC_REG_Z] = 04000;

	vm->cycle_counter = 0;
	vm->extra_code = 0;
	vm->allow_irq = 1;
	vm->in_isr = 0;
	vm->sub_insn = 0;
	vm->pend_flag = 0;
	vm->pend_delay = 0;
	vm->extra_delay = 0;

	vm->out_ch7 = 0;
	memset(vm->out_ch10, 0, sizeof(vm->out_ch10));
	vm->index_val = 0;
	memset(vm->irq_req, 0, sizeof(vm->irq_req));

	vm->downrupt_valid = 1;
	vm->downrupt_time = 0;
	vm->downlink = 0;

	vm->night_watchman = 0;
	vm->night_watchman_tripped = 0;
	vm->rupt_lock = 0;
	vm->no_rupt = 0;
	vm->tc_trap = 0;
	vm->no_tc = 0;
	vm->parity_fail = 0;

	vm->warning_filter = 0;
	vm->gen_warning = 0;

	vm->restart_light = 0;
	vm->standby = 0;
	vm->sby_pressed = 0;
	vm->sby_still_pressed = 0;

	vm->next_z = 0;
	vm->scaler_cnt = 0;
	vm->dsky_timer = 0;
	vm->dsky_flash = 0;
	vm->dsky_ch163 = 0;

	vm->took_bzf = 0;
	vm->took_bzmf = 0;
	vm->trap_31a = 0;
	vm->trap_31b = 0;
	vm->trap_32 = 0;
	vm->radar_gate_cnt = 0;

	vm->rhc_pitch = 0;
	vm->rhc_yaw = 0;
	vm->rhc_roll = 0;

	memset(vm->cdu_fifos, 0, sizeof(vm->cdu_fifos));
	vm->cdu_checker = 0;
	memset(vm->cdu_cmd_cnt, 0, sizeof(vm->cdu_cmd_cnt));

	vm->gyro_count = 0;
	vm->old_ch14 = 0;
	vm->gyro_timer = 0;
	vm->imu_cdu_count = 0;
	vm->imu_ch14 = 0;

	vm->last_alarm = 0;
	vm->alarm_count = 0;

	for (i = 0; i < 256; i++) {
		vm->ch_masks[i] = 077777;
	}

	if (vm->sunburst37) {
		vm->erasable[0][0067] = 077777;
		vm->erasable[0][0157] = 077777;
		vm->erasable[0][0375] = 005605;
		vm->erasable[0][0376] = 004003;
	}
}

int kagc_mem_load_rom(struct kagc_vm *vm, const u8 *buf, size_t len, u32 flags)
{
	size_t words;
	size_t i;
	int bank;
	int j;
	int seen_parity = 0;

	if (!vm || !buf || len == 0 || (len & 1) != 0) {
		return -EINVAL;
	}
	if (len > KAGC_ROM_MAX_BYTES) {
		return -E2BIG;
	}

	words = len / 2;
	memset(vm->fixed, 0, sizeof(vm->fixed));
	memset(vm->parities, 0, sizeof(vm->parities));

	// core rope binary stores fixed banks in order 2 3 0 1 4 5 ... 35
	for (bank = 2, j = 0, i = 0; i < words; i++) {
		u16 raw;
		u8 parity;

		if (bank >= KAGC_ROM_BANKS) {
			return -E2BIG;
		}
		raw = ((u16)buf[i * 2] << 8) | (u16)buf[i * 2 + 1];
		parity = raw & 1;

		vm->fixed[bank][j] = (s16)(raw >> 1);
		vm->parities[(bank * KAGC_FBANK_WORDS + j) / 32] |=
			(u32)parity << (j % 32);
		if (parity) {
			seen_parity = 1;
		}

		j++;
		if (j == KAGC_FBANK_WORDS) {
			j = 0;
			if (bank == 2) {
				bank = 3;
			} else if (bank == 3) {
				bank = 0;
			} else if (bank == 0) {
				bank = 1;
			} else if (bank == 1) {
				bank = 4;
			} else {
				bank++;
			}
		}
	}

	vm->cm_mode = (flags & KAGC_ROM_FLAG_CM) ? 1 : 0;
	vm->sunburst37 = (flags & KAGC_ROM_FLAG_SUNBURST37) ? 1 : 0;
	vm->inhibit_alarms = (flags & KAGC_ROM_FLAG_INHIBIT_ALARMS) ? 1 : 0;
	vm->check_parity =
		(seen_parity || (flags & KAGC_ROM_FLAG_PARITY)) ? 1 : 0;
	vm->rom_loaded = 1;
	kagc_mem_reset(vm, false);
	return 0;
}

void kagc_mem_save_snap(const struct kagc_vm *vm, struct kagc_snap *snap)
{
	int i;

	memset(snap, 0, sizeof(*snap));
	snap->magic = KAGC_SNAP_MAGIC;
	snap->version = KAGC_SNAP_VERSION;
	snap->cycle_counter = vm->cycle_counter;
	memcpy(snap->erasable, vm->erasable, sizeof(vm->erasable));
	memcpy(snap->in_chan, vm->in_chan, sizeof(vm->in_chan));
	snap->out_ch7 = vm->out_ch7;
	memcpy(snap->out_ch10, vm->out_ch10, sizeof(vm->out_ch10));
	snap->index_val = vm->index_val;
	memcpy(snap->irq_req, vm->irq_req, sizeof(vm->irq_req));

	snap->extra_code = vm->extra_code;
	snap->allow_irq = vm->allow_irq;
	snap->in_isr = vm->in_isr;
	snap->sub_insn = vm->sub_insn;
	snap->pend_flag = vm->pend_flag;
	snap->pend_delay = vm->pend_delay;
	snap->extra_delay = vm->extra_delay;
	snap->downrupt_valid = vm->downrupt_valid;
	snap->night_watchman = vm->night_watchman;
	snap->night_watchman_tripped = vm->night_watchman_tripped;
	snap->rupt_lock = vm->rupt_lock;
	snap->no_rupt = vm->no_rupt;
	snap->tc_trap = vm->tc_trap;
	snap->no_tc = vm->no_tc;
	snap->standby = vm->standby;
	snap->sby_pressed = vm->sby_pressed;
	snap->sby_still_pressed = vm->sby_still_pressed;
	snap->parity_fail = vm->parity_fail;
	snap->restart_light = vm->restart_light;
	snap->took_bzf = vm->took_bzf;
	snap->took_bzmf = vm->took_bzmf;
	snap->gen_warning = vm->gen_warning;
	snap->trap_31a = vm->trap_31a;
	snap->trap_31b = vm->trap_31b;
	snap->trap_32 = vm->trap_32;
	snap->radar_gate_cnt = vm->radar_gate_cnt;
	snap->cm_mode = vm->cm_mode;
	snap->check_parity = vm->check_parity;
	snap->inhibit_alarms = vm->inhibit_alarms;

	snap->warning_filter = vm->warning_filter;
	snap->downrupt_time = vm->downrupt_time;
	snap->downlink = vm->downlink;
	snap->next_z = vm->next_z;
	snap->scaler_cnt = vm->scaler_cnt;
	snap->dsky_timer = vm->dsky_timer;
	snap->dsky_flash = vm->dsky_flash;
	snap->dsky_ch163 = vm->dsky_ch163;

	snap->rhc_pitch = vm->rhc_pitch;
	snap->rhc_yaw = vm->rhc_yaw;
	snap->rhc_roll = vm->rhc_roll;
	snap->cdu_checker = vm->cdu_checker;
	for (i = 0; i < KAGC_CDU_FIFO_NUM; i++) {
		snap->cdu_cmd_cnt[i] = vm->cdu_cmd_cnt[i];
		snap->cdu_fifos[i].ptr = vm->cdu_fifos[i].ptr;
		snap->cdu_fifos[i].size = vm->cdu_fifos[i].size;
		snap->cdu_fifos[i].interval_type = vm->cdu_fifos[i].interval_type;
		snap->cdu_fifos[i].next_update = vm->cdu_fifos[i].next_update;
		memcpy(snap->cdu_fifos[i].counts, vm->cdu_fifos[i].counts,
		       sizeof(vm->cdu_fifos[i].counts));
	}
	snap->gyro_count = vm->gyro_count;
	snap->old_ch14 = vm->old_ch14;
	snap->gyro_timer = vm->gyro_timer;
	snap->imu_ch14 = vm->imu_ch14;
	snap->imu_cdu_count = vm->imu_cdu_count;
	memcpy(snap->ch_masks, vm->ch_masks, sizeof(vm->ch_masks));
}

int kagc_mem_load_snap(struct kagc_vm *vm, const struct kagc_snap *snap)
{
	int i;

	if (!vm || !snap) {
		return -EINVAL;
	}
	if (snap->magic != KAGC_SNAP_MAGIC ||
	    snap->version != KAGC_SNAP_VERSION) {
		return -EINVAL;
	}
	if (snap->cdu_checker < 0 || snap->cdu_checker >= KAGC_CDU_FIFO_NUM) {
		return -EINVAL;
	}
	for (i = 0; i < KAGC_CDU_FIFO_NUM; i++) {
		if (snap->cdu_fifos[i].ptr < 0 ||
		    snap->cdu_fifos[i].ptr >= KAGC_CDU_FIFO_MAX ||
		    snap->cdu_fifos[i].size < 0 ||
		    snap->cdu_fifos[i].size > KAGC_CDU_FIFO_MAX) {
			return -EINVAL;
		}
	}

	vm->cycle_counter = snap->cycle_counter;
	memcpy(vm->erasable, snap->erasable, sizeof(vm->erasable));
	memcpy(vm->in_chan, snap->in_chan, sizeof(vm->in_chan));
	vm->out_ch7 = snap->out_ch7;
	memcpy(vm->out_ch10, snap->out_ch10, sizeof(vm->out_ch10));
	vm->index_val = snap->index_val;
	memcpy(vm->irq_req, snap->irq_req, sizeof(vm->irq_req));

	vm->extra_code = snap->extra_code ? 1 : 0;
	vm->allow_irq = snap->allow_irq ? 1 : 0;
	vm->in_isr = snap->in_isr ? 1 : 0;
	vm->sub_insn = snap->sub_insn ? 1 : 0;
	vm->pend_flag = snap->pend_flag ? 1 : 0;
	vm->pend_delay = snap->pend_delay & 7;
	vm->extra_delay = snap->extra_delay & 7;
	vm->downrupt_valid = snap->downrupt_valid ? 1 : 0;
	vm->night_watchman = snap->night_watchman ? 1 : 0;
	vm->night_watchman_tripped = snap->night_watchman_tripped ? 1 : 0;
	vm->rupt_lock = snap->rupt_lock ? 1 : 0;
	vm->no_rupt = snap->no_rupt ? 1 : 0;
	vm->tc_trap = snap->tc_trap ? 1 : 0;
	vm->no_tc = snap->no_tc ? 1 : 0;
	vm->standby = snap->standby ? 1 : 0;
	vm->sby_pressed = snap->sby_pressed ? 1 : 0;
	vm->sby_still_pressed = snap->sby_still_pressed ? 1 : 0;
	vm->parity_fail = snap->parity_fail ? 1 : 0;
	vm->restart_light = snap->restart_light ? 1 : 0;
	vm->took_bzf = snap->took_bzf ? 1 : 0;
	vm->took_bzmf = snap->took_bzmf ? 1 : 0;
	vm->gen_warning = snap->gen_warning ? 1 : 0;
	vm->trap_31a = snap->trap_31a ? 1 : 0;
	vm->trap_31b = snap->trap_31b ? 1 : 0;
	vm->trap_32 = snap->trap_32 ? 1 : 0;
	vm->radar_gate_cnt = snap->radar_gate_cnt & 0xf;
	vm->cm_mode = snap->cm_mode ? 1 : 0;
	vm->check_parity = snap->check_parity ? 1 : 0;
	vm->inhibit_alarms = snap->inhibit_alarms ? 1 : 0;

	vm->warning_filter = snap->warning_filter;
	vm->downrupt_time = snap->downrupt_time;
	vm->downlink = snap->downlink;
	vm->next_z = snap->next_z;
	vm->scaler_cnt = snap->scaler_cnt;
	vm->dsky_timer = snap->dsky_timer;
	vm->dsky_flash = snap->dsky_flash;
	vm->dsky_ch163 = snap->dsky_ch163;

	vm->rhc_pitch = snap->rhc_pitch;
	vm->rhc_yaw = snap->rhc_yaw;
	vm->rhc_roll = snap->rhc_roll;
	vm->cdu_checker = snap->cdu_checker;
	for (i = 0; i < KAGC_CDU_FIFO_NUM; i++) {
		vm->cdu_cmd_cnt[i] = snap->cdu_cmd_cnt[i];
		vm->cdu_fifos[i].ptr = snap->cdu_fifos[i].ptr;
		vm->cdu_fifos[i].size = snap->cdu_fifos[i].size;
		vm->cdu_fifos[i].interval_type = snap->cdu_fifos[i].interval_type;
		vm->cdu_fifos[i].next_update = snap->cdu_fifos[i].next_update;
		memcpy(vm->cdu_fifos[i].counts, snap->cdu_fifos[i].counts,
		       sizeof(vm->cdu_fifos[i].counts));
	}
	vm->gyro_count = snap->gyro_count;
	vm->old_ch14 = snap->old_ch14;
	vm->gyro_timer = snap->gyro_timer;
	vm->imu_ch14 = snap->imu_ch14;
	vm->imu_cdu_count = snap->imu_cdu_count;
	memcpy(vm->ch_masks, snap->ch_masks, sizeof(vm->ch_masks));
	return 0;
}
