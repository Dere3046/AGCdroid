// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2026 dere3046
 */

#include <linux/printk.h>

#include "arith.h"
#include "chan.h"
#include "hw.h"

#define KAGC_COARSE_SMOOTH 8
#define KAGC_DSKY_OVERFLOW 81920U
#define KAGC_DSKY_FLASH_PERIOD 4U

#define KAGC_WARN_INC 15000U
#define KAGC_WARN_DEC 15U
#define KAGC_WARN_MAX 140000U
#define KAGC_WARN_THRESH 20000U

#define KAGC_SCALER_OVERFLOW 80
#define KAGC_SCALER_DIVIDER 3

#define KAGC_GYRO_OVERFLOW 160U
#define KAGC_GYRO_DIVIDER (2U * 3U)
#define KAGC_GYRO_BURST 800U
#define KAGC_GYRO_BURST2 1024U

#define KAGC_IMU_BURST_CYCLES ((600ULL * 1024000ULL) / (1000ULL * 12ULL * KAGC_COARSE_SMOOTH))

static void kagc_log_alarm(struct kagc_vm *vm, u32 alarm, const char *name)
{
	vm->last_alarm = alarm;
	vm->alarm_count++;
	if (vm->show_alarms) {
		pr_info("[kagc] alarm: %s cycle=%llu\n", name,
			(unsigned long long)vm->cycle_counter);
	}
}

int kagc_hw_read_io(struct kagc_vm *vm, int addr)
{
	if (addr < 0 || addr > 0777) {
		return 0;
	}
	if (addr == KAGC_REG_L || addr == KAGC_REG_Q) {
		return vm->erasable[0][addr];
	}
	return vm->in_chan[addr];
}

void kagc_hw_write_io(struct kagc_vm *vm, int addr, int val)
{
	val &= 077777;
	if (addr < 0 || addr > 0777) {
		return;
	}
	if (addr == KAGC_REG_L || addr == KAGC_REG_Q) {
		vm->erasable[0][addr] = (s16)val;
	}

	if (addr == 010) {
		vm->out_ch10[(val >> 11) & 017] = (s16)val;
	} else if ((addr == 015 || addr == 016) && val == 022) {
		vm->restart_light = 0;
	} else if (addr == 033) {
		val = (vm->in_chan[addr] & 076000) | (val & 001777);
	}

	vm->in_chan[addr] = (s16)val;
}

void kagc_hw_cpu_write_io(struct kagc_vm *vm, int addr, int val)
{
	if (addr == 013) {
		if (val & 004000) {
			vm->trap_31a = 1;
		}
		if (val & 010000) {
			vm->trap_31b = 1;
		}
		if (val & 020000) {
			vm->trap_32 = 1;
		}
		val &= 043777;
	}

	if (addr == 033) {
		vm->in_chan[addr] |= 076000;
		if (vm->warning_filter > KAGC_WARN_THRESH) {
			vm->in_chan[addr] &= 057777;
		}
		val = vm->in_chan[addr];
	} else if (addr == 077) {
		val = 0;
		if (vm->night_watchman_tripped) {
			val |= KAGC_CH77_NIGHT_WATCHMAN;
		}
	} else if (addr == 011 && (val & 01000)) {
		vm->restart_light = 0;
	}

	kagc_hw_write_io(vm, addr, val);
	kagc_chan_output(vm, addr, val & 077777);

	if (addr == 034) {
		vm->downlink |= 1;
	} else if (addr == 035) {
		vm->downlink |= 2;
	}
	if (vm->downlink == 3) {
		vm->downrupt_valid = 1;
		vm->downrupt_time = vm->cycle_counter + (KAGC_PER_SECOND / 50ULL);
		vm->downlink = 0;
	}
}

void kagc_hw_irq_requests(struct kagc_vm *vm, s16 addr10, int sum)
{
	if (kagc_val_overflowed(sum) == KAGC_P0) {
		return;
	}
	if (addr10 == KAGC_REG_TIME1) {
		kagc_cnt_pinc(&vm->erasable[0][KAGC_REG_TIME2]);
	} else if (addr10 == KAGC_REG_TIME5) {
		vm->irq_req[2] = 1;
	} else if (addr10 == KAGC_REG_TIME3) {
		vm->irq_req[3] = 1;
	} else if (addr10 == KAGC_REG_TIME4) {
		vm->irq_req[4] = 1;
	}
}

static void kagc_push_cdu_fifo(struct kagc_vm *vm, int counter, int inc_type)
{
	struct kagc_cdu_fifo *fifo;
	int next;
	int interval;
	u32 base;

	if (counter < KAGC_FIRST_CDU ||
	    counter >= KAGC_FIRST_CDU + KAGC_CDU_FIFO_NUM) {
		return;
	}
	switch (inc_type) {
	case 1:
		interval = 213;
		base = 0x00000000U;
		break;
	case 3:
		interval = 213;
		base = 0x40000000U;
		break;
	case 021:
		interval = 13;
		base = 0x80000000U;
		break;
	case 023:
		interval = 13;
		base = 0xC0000000U;
		break;
	default:
		return;
	}

	fifo = &vm->cdu_fifos[counter - KAGC_FIRST_CDU];
	if (fifo->size == 0) {
		fifo->ptr = 0;
		fifo->size = 1;
		fifo->counts[0] = (s32)(base + 1U);
		fifo->next_update = vm->cycle_counter + (u64)interval;
		fifo->interval_type = 1;
		return;
	}

	next = fifo->ptr + fifo->size - 1;
	if (next >= KAGC_CDU_FIFO_MAX) {
		next -= KAGC_CDU_FIFO_MAX;
	}
	if (((u32)fifo->counts[next] & 0xC0000000U) != base) {
		if (fifo->size >= KAGC_CDU_FIFO_MAX) {
			return;
		}
		fifo->size++;
		next++;
		if (next >= KAGC_CDU_FIFO_MAX) {
			next -= KAGC_CDU_FIFO_MAX;
		}
		fifo->counts[next] = (s32)(base + 1U);
		return;
	}
	fifo->counts[next]++;
}

static int kagc_service_cdu_fifo(struct kagc_vm *vm)
{
	u32 count;
	int ret = 0;
	u32 high_rate;
	u32 down_count;
	struct kagc_cdu_fifo *fifo;
	s16 *ch;

	fifo = &vm->cdu_fifos[vm->cdu_checker];
	if (fifo->size > 0 && vm->cycle_counter >= fifo->next_update) {
		ch = &vm->erasable[0][vm->cdu_checker + KAGC_FIRST_CDU];
		count = (u32)fifo->counts[fifo->ptr];
		high_rate = count & 0x80000000U;
		down_count = count & 0x40000000U;
		if (down_count) {
			kagc_cnt_mcdu(ch);
		} else {
			kagc_cnt_pcdu(ch);
		}
		count--;
		if (0 != (count & ~0xC0000000U)) {
			fifo->counts[fifo->ptr] = (s32)count;
		} else {
			fifo->size--;
			fifo->ptr++;
			if (fifo->ptr >= KAGC_CDU_FIFO_MAX) {
				fifo->ptr = 0;
			}
		}
		if (fifo->next_update == 0) {
			fifo->next_update = vm->cycle_counter;
		}
		if (fifo->interval_type < 2) {
			fifo->next_update += high_rate ? 13ULL : 213ULL;
			fifo->interval_type++;
		} else {
			fifo->next_update += high_rate ? 14ULL : 214ULL;
			fifo->interval_type = 0;
		}
		ret = 1;
	}

	vm->cdu_checker++;
	if (vm->cdu_checker >= KAGC_CDU_FIFO_NUM) {
		vm->cdu_checker = 0;
	}
	return ret;
}

void kagc_hw_unprog_inc(struct kagc_vm *vm, int counter, int inc_type)
{
	s16 *ch;

	counter &= 0x7f;
	if (counter >= KAGC_EBANK_WORDS) {
		return;
	}
	ch = &vm->erasable[0][counter];
	switch (inc_type) {
	case 0:
		kagc_cnt_pinc(ch);
		break;
	case 1:
	case 021:
		if (counter >= KAGC_FIRST_CDU &&
		    counter < KAGC_FIRST_CDU + KAGC_CDU_FIFO_NUM) {
			kagc_push_cdu_fifo(vm, counter, inc_type);
		} else {
			kagc_cnt_pcdu(ch);
		}
		break;
	case 2:
		kagc_cnt_minc(ch);
		break;
	case 3:
	case 023:
		if (counter >= KAGC_FIRST_CDU &&
		    counter < KAGC_FIRST_CDU + KAGC_CDU_FIFO_NUM) {
			kagc_push_cdu_fifo(vm, counter, inc_type);
		} else {
			kagc_cnt_mcdu(ch);
		}
		break;
	case 4:
		kagc_cnt_dinc(vm, counter, ch);
		break;
	case 5:
		kagc_cnt_shinc(ch);
		break;
	case 6:
		kagc_cnt_shanc(ch);
		break;
	default:
		break;
	}
}

static int kagc_burst_output(struct kagc_vm *vm, int drive_mask,
			     int cmd_reg, int chan)
{
	int idx;
	int drive_count = 0;
	int drive_bit;
	int dir = 0;
	int delta;
	int saved;

	if (cmd_reg == KAGC_REG_CDUXCMD) {
		idx = 0;
	} else if (cmd_reg == KAGC_REG_CDUYCMD) {
		idx = 1;
	} else if (cmd_reg == KAGC_REG_CDUZCMD) {
		idx = 2;
	} else {
		return 0;
	}

	saved = vm->cdu_cmd_cnt[idx];
	drive_bit = vm->in_chan[014] & drive_mask;
	if (drive_bit) {
		drive_count = vm->erasable[0][cmd_reg];
		vm->erasable[0][cmd_reg] = 0;
	}
	dir = 040000 & drive_count;
	if (dir) {
		drive_count ^= 077777;
		saved -= drive_count;
	} else {
		saved += drive_count;
	}
	if (saved < 0) {
		saved = -saved;
		dir = 040000;
	} else {
		dir = 0;
	}

	delta = saved;
	if (delta >= 192 / KAGC_COARSE_SMOOTH) {
		delta = 192 / KAGC_COARSE_SMOOTH;
	}
	if (delta > 0) {
		kagc_chan_output(vm, chan, dir | delta);
		saved -= delta;
	}
	if (dir) {
		saved = -saved;
	}
	vm->cdu_cmd_cnt[idx] = saved;
	return saved;
}

void kagc_hw_update_dsky(struct kagc_vm *vm)
{
	unsigned int last163 = vm->dsky_ch163;

	vm->dsky_ch163 &= ~(KAGC_DSKY_KEY_REL | KAGC_DSKY_VN_FLASH |
			    KAGC_DSKY_OPER_ERR | KAGC_DSKY_RESTART |
			    KAGC_DSKY_STBY | KAGC_DSKY_AGC_WARN |
			    KAGC_DSKY_TEMP);

	if (vm->in_chan[013] & 01000) {
		vm->dsky_ch163 |= KAGC_DSKY_RESTART | KAGC_DSKY_STBY;
	}
	if (vm->standby) {
		vm->dsky_ch163 |= KAGC_DSKY_STBY;
	}
	if (vm->restart_light) {
		vm->dsky_ch163 |= KAGC_DSKY_RESTART;
	}
	if ((vm->in_chan[011] & 010) || (vm->in_chan[030] & 040000)) {
		vm->dsky_ch163 |= KAGC_DSKY_TEMP;
	}
	if (vm->in_chan[011] & KAGC_DSKY_KEY_REL) {
		vm->dsky_ch163 |= KAGC_DSKY_KEY_REL;
	}
	if (vm->in_chan[011] & KAGC_DSKY_OPER_ERR) {
		vm->dsky_ch163 |= KAGC_DSKY_OPER_ERR;
	}
	if (vm->warning_filter > KAGC_WARN_THRESH) {
		vm->dsky_ch163 |= KAGC_DSKY_AGC_WARN;
		vm->in_chan[033] &= 057777;
	}

	while (vm->dsky_timer >= KAGC_DSKY_OVERFLOW) {
		vm->dsky_timer -= KAGC_DSKY_OVERFLOW;
		vm->dsky_flash = (vm->dsky_flash + 1U) % KAGC_DSKY_FLASH_PERIOD;
	}

	// flashing lamps use 1.28s period and 75 percent duty cycle
	if (!vm->standby && vm->dsky_flash == 0U) {
		if (vm->in_chan[011] & KAGC_DSKY_VN_FLASH) {
			vm->dsky_ch163 |= KAGC_DSKY_VN_FLASH;
		}
		vm->dsky_ch163 &= ~KAGC_DSKY_KEY_REL;
		vm->dsky_ch163 &= ~KAGC_DSKY_OPER_ERR;
	}

	if (vm->dsky_ch163 != last163) {
		kagc_chan_output(vm, 0163, (int)vm->dsky_ch163);
	}
}

void kagc_hw_gojam(struct kagc_vm *vm, bool clear_ch77)
{
	int i;

	vm->extra_delay += 2;
	vm->erasable[0][KAGC_REG_Q] = vm->erasable[0][KAGC_REG_Z];
	vm->erasable[0][KAGC_REG_Z] = 04000;
	vm->in_isr = 0;
	vm->allow_irq = 1;
	vm->parity_fail = 0;

	vm->trap_31a = 0;
	vm->trap_31b = 0;
	vm->trap_32 = 0;
	for (i = 1; i <= KAGC_IRQ_COUNT; i++) {
		vm->irq_req[i] = 0;
	}

	kagc_hw_cpu_write_io(vm, 005, 0);
	kagc_hw_cpu_write_io(vm, 006, 0);
	kagc_hw_cpu_write_io(vm, 010, 0);
	kagc_hw_cpu_write_io(vm, 011, 0);
	kagc_hw_cpu_write_io(vm, 012, 0);
	kagc_hw_cpu_write_io(vm, 013, 0);
	kagc_hw_cpu_write_io(vm, 014, 0);

	vm->in_chan[033] |= 002000;
	kagc_hw_cpu_write_io(vm, 034, 0);
	kagc_hw_cpu_write_io(vm, 035, 0);
	vm->downrupt_valid = 0;

	vm->index_val = KAGC_P0;
	vm->extra_code = 0;
	vm->sub_insn = 0;
	vm->pend_flag = 0;
	vm->pend_delay = 0;
	vm->took_bzf = 0;
	vm->took_bzmf = 0;

	if (clear_ch77) {
		vm->in_chan[077] = 0;
		vm->night_watchman_tripped = 0;
	}
	if (!vm->standby) {
		vm->restart_light = 1;
		vm->gen_warning = 1;
	}
}

static void kagc_hw_step_scaler(struct kagc_vm *vm, int *triggered)
{
	vm->scaler_cnt -= KAGC_SCALER_OVERFLOW;
	vm->in_chan[KAGC_CH_SCALER1]++;
	if (vm->in_chan[KAGC_CH_SCALER1] == 040000) {
		vm->in_chan[KAGC_CH_SCALER1] = 0;
		vm->in_chan[KAGC_CH_SCALER2] =
			(vm->in_chan[KAGC_CH_SCALER2] + 1) & 037777;
	}

	if (04000 == (07777 & vm->in_chan[KAGC_CH_SCALER1])) {
		if (!vm->standby) {
			vm->night_watchman = 1;
		}
		if (vm->sby_pressed &&
		    ((vm->in_chan[013] & 002000) || vm->standby)) {
			if (!vm->standby) {
				vm->standby = 1;
				vm->sby_still_pressed = 1;
				kagc_log_alarm(vm, KAGC_ALARM_STANDBY,
					       "standby");
				*triggered = 1;
				vm->dsky_ch163 |=
					KAGC_DSKY_STBY | KAGC_DSKY_EL_OFF;
				kagc_chan_output(vm, 0163,
						 (int)vm->dsky_ch163);
			} else if (!vm->sby_still_pressed) {
				vm->standby = 0;
				vm->dsky_ch163 &=
					~(KAGC_DSKY_STBY | KAGC_DSKY_EL_OFF);
				kagc_chan_output(vm, 0163,
						 (int)vm->dsky_ch163);
			}
		}
	} else if (00000 == (07777 & vm->in_chan[KAGC_CH_SCALER1])) {
		if (0 == (vm->in_chan[032] & 020000)) {
			vm->sby_pressed = 1;
		}
		if (!vm->standby && vm->night_watchman) {
			kagc_log_alarm(vm, KAGC_ALARM_NIGHT_WATCHMAN,
				       "night_watchman");
			*triggered = 1;
			vm->in_chan[077] |= KAGC_CH77_NIGHT_WATCHMAN;
			vm->night_watchman_tripped = 1;
		} else {
			vm->night_watchman_tripped = 0;
		}
	} else if (00 == (07 & vm->in_chan[KAGC_CH_SCALER1])) {
		if ((0400 == (0777 & vm->in_chan[KAGC_CH_SCALER1])) &&
		    (vm->gen_warning || (vm->in_chan[013] & 01000))) {
			vm->gen_warning = 0;
			vm->warning_filter += KAGC_WARN_INC;
			if (vm->warning_filter > KAGC_WARN_MAX) {
				vm->warning_filter = KAGC_WARN_MAX;
			}
		} else {
			if (vm->warning_filter >= KAGC_WARN_DEC) {
				vm->warning_filter -= KAGC_WARN_DEC;
			} else {
				vm->warning_filter = 0;
			}
		}
	}

	if (vm->standby) {
		return;
	}

	if (0400 == (0777 & vm->in_chan[KAGC_CH_SCALER1])) {
		vm->rupt_lock = 1;
		vm->no_rupt = 1;
	} else if ((vm->rupt_lock || vm->no_rupt) &&
		   0300 == (0777 & vm->in_chan[KAGC_CH_SCALER1])) {
		if (vm->rupt_lock) {
			kagc_log_alarm(vm, KAGC_ALARM_RUPT_LOCK, "rupt_lock");
		}
		if (vm->no_rupt) {
			kagc_log_alarm(vm, KAGC_ALARM_NO_RUPT, "no_rupt");
		}
		*triggered = 1;
		vm->in_chan[077] |= KAGC_CH77_RUPT_LOCK;
	}

	if (020 == (037 & vm->in_chan[KAGC_CH_SCALER1])) {
		vm->tc_trap = 1;
		vm->no_tc = 1;
	} else if ((vm->tc_trap || vm->no_tc) &&
		   000 == (037 & vm->in_chan[KAGC_CH_SCALER1])) {
		if (vm->tc_trap) {
			kagc_log_alarm(vm, KAGC_ALARM_TC_TRAP, "tc_trap");
		}
		if (vm->no_tc) {
			kagc_log_alarm(vm, KAGC_ALARM_NO_TC, "no_tc");
		}
		*triggered = 1;
		vm->in_chan[077] |= KAGC_CH77_TC_TRAP;
	}

	if (020 == (037 & vm->in_chan[KAGC_CH_SCALER1])) {
		vm->extra_delay++;
		if (kagc_cnt_pinc(&vm->erasable[0][KAGC_REG_TIME1])) {
			vm->extra_delay++;
			kagc_cnt_pinc(&vm->erasable[0][KAGC_REG_TIME2]);
		}
		vm->extra_delay++;
		if (kagc_cnt_pinc(&vm->erasable[0][KAGC_REG_TIME3])) {
			vm->irq_req[3] = 1;
		}
	}
	if (000 == (037 & vm->in_chan[KAGC_CH_SCALER1])) {
		vm->extra_delay++;
		if (kagc_cnt_pinc(&vm->erasable[0][KAGC_REG_TIME5])) {
			vm->irq_req[2] = 1;
		}
		if (vm->in_chan[013] & 010) {
			vm->radar_gate_cnt++;
		}
	}
	if (010 == (037 & vm->in_chan[KAGC_CH_SCALER1])) {
		vm->extra_delay++;
		if (kagc_cnt_pinc(&vm->erasable[0][KAGC_REG_TIME4])) {
			vm->irq_req[4] = 1;
		}
	}
	if ((040000 & vm->in_chan[013]) &&
	    (vm->in_chan[KAGC_CH_SCALER1] & 01) == 01) {
		vm->extra_delay++;
		if (kagc_cnt_dinc(vm, 0, &vm->erasable[0][KAGC_REG_TIME6])) {
			vm->irq_req[1] = 1;
			kagc_hw_cpu_write_io(vm, 013,
					     vm->in_chan[013] & 037777);
		}
	}

	if (vm->trap_31a && ((vm->in_chan[031] & 000077) != 000077)) {
		vm->trap_31a = 0;
		vm->irq_req[10] = 1;
	}
	if (vm->trap_31b && ((vm->in_chan[031] & 007700) != 007700)) {
		vm->trap_31b = 0;
		vm->irq_req[10] = 1;
	}
	if (vm->trap_32 && ((vm->in_chan[032] & 001777) != 001777)) {
		vm->trap_32 = 0;
		vm->irq_req[10] = 1;
	}

	if (vm->radar_gate_cnt == 9 &&
	    036 == (037 & vm->in_chan[KAGC_CH_SCALER1])) {
		vm->radar_gate_cnt = 0;
		vm->in_chan[013] &= ~010;
		vm->irq_req[9] = 1;
	}
}

static void kagc_hw_step_gyro_and_imu(struct kagc_vm *vm)
{
	unsigned int j;
	int drive;

	if (0 != (vm->in_chan[014] & 01000) &&
	    0 != vm->erasable[0][KAGC_REG_GYROCTR]) {
		while (vm->gyro_count) {
			j = vm->gyro_count;
			if (j > 03777U) {
				j = 03777U;
			}
			kagc_chan_output(vm, 0177, (int)(vm->old_ch14 | j));
			vm->gyro_count -= j;
		}
		vm->gyro_count = (u16)vm->erasable[0][KAGC_REG_GYROCTR];
		vm->erasable[0][KAGC_REG_GYROCTR] = 0;
		vm->old_ch14 = (unsigned int)((vm->in_chan[014] & 0740) << 6);
		vm->gyro_timer = KAGC_GYRO_OVERFLOW * KAGC_GYRO_BURST -
				 KAGC_GYRO_DIVIDER;
	}
	vm->gyro_timer += KAGC_GYRO_DIVIDER;
	while (vm->gyro_timer >= KAGC_GYRO_BURST * KAGC_GYRO_OVERFLOW) {
		vm->gyro_timer -= KAGC_GYRO_BURST * KAGC_GYRO_OVERFLOW;
		if (vm->gyro_count) {
			j = vm->gyro_count;
			if (j > KAGC_GYRO_BURST2) {
				j = KAGC_GYRO_BURST2;
			}
			kagc_chan_output(vm, 0177, (int)(vm->old_ch14 | j));
			vm->gyro_count -= j;
		}
	}

	drive = vm->in_chan[014] & 070000;
	if (vm->imu_ch14 == 0 && drive != 0) {
		vm->imu_cdu_count = vm->cycle_counter - KAGC_IMU_BURST_CYCLES;
	}
	if (drive != 0 &&
	    (vm->cycle_counter - vm->imu_cdu_count) >= KAGC_IMU_BURST_CYCLES) {
		vm->imu_cdu_count += KAGC_IMU_BURST_CYCLES;
		vm->imu_ch14 = (unsigned int)kagc_burst_output(
			vm, 040000, KAGC_REG_CDUXCMD, 0174);
		vm->imu_ch14 |= (unsigned int)kagc_burst_output(
			vm, 020000, KAGC_REG_CDUYCMD, 0175);
		vm->imu_ch14 |= (unsigned int)kagc_burst_output(
			vm, 010000, KAGC_REG_CDUZCMD, 0176);
	}

	if (vm->erasable[0][KAGC_REG_OPTX] &&
	    0 != (vm->in_chan[014] & 02000)) {
		kagc_chan_output(vm, 0172, vm->erasable[0][KAGC_REG_OPTX]);
		vm->erasable[0][KAGC_REG_OPTX] = 0;
	}
	if (vm->erasable[0][KAGC_REG_OPTY] &&
	    0 != (vm->in_chan[014] & 04000)) {
		kagc_chan_output(vm, 0171, vm->erasable[0][KAGC_REG_OPTY]);
		vm->erasable[0][KAGC_REG_OPTY] = 0;
	}
}

int kagc_hw_tick(struct kagc_vm *vm)
{
	if (vm->downrupt_valid && vm->cycle_counter >= vm->downrupt_time) {
		vm->irq_req[8] = 1;
		vm->downrupt_valid = 0;
	}
	if (vm->cycle_counter == 0) {
		vm->restart_light = 1;
	}
	vm->cycle_counter++;

	vm->scaler_cnt += KAGC_SCALER_DIVIDER;
	vm->dsky_timer += KAGC_SCALER_DIVIDER;

	kagc_hw_update_dsky(vm);
	if (kagc_chan_input(vm)) {
		return 1;
	}

	if (vm->extra_delay) {
		vm->extra_delay--;
		return 1;
	}
	if (vm->pend_flag && vm->pend_delay > 0) {
		vm->pend_delay--;
		return 1;
	}
	if (kagc_service_cdu_fifo(vm)) {
		return 1;
	}
	if (vm->in_chan[032] & 020000) {
		vm->sby_pressed = 0;
		vm->sby_still_pressed = 0;
	}

	while (vm->scaler_cnt >= KAGC_SCALER_OVERFLOW) {
		int triggered = 0;

		kagc_hw_step_scaler(vm, &triggered);
		if (vm->parity_fail) {
			kagc_log_alarm(vm, KAGC_ALARM_PARITY, "parity");
		}
		if (triggered || vm->parity_fail) {
			if (!vm->inhibit_alarms) {
				kagc_hw_gojam(vm, false);
			}
			kagc_chan_output(vm, 077, vm->in_chan[077]);
		}
		if (vm->extra_delay) {
			vm->extra_delay--;
			return 1;
		}
	}

	if (vm->standby) {
		return 1;
	}

	kagc_hw_step_gyro_and_imu(vm);
	return 0;
}
