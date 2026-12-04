// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2026 dere3046
 */

#ifndef KAGC_VM_H
#define KAGC_VM_H

#include <linux/mutex.h>
#include <linux/spinlock.h>
#include <linux/types.h>
#include <linux/wait.h>

#include "kagc_uapi.h"

#define KAGC_PER_SECOND ((1024000ULL + 6ULL) / 12ULL)
#define KAGC_REG16 3

#define KAGC_REG_A 00
#define KAGC_REG_L 01
#define KAGC_REG_Q 02
#define KAGC_REG_EB 03
#define KAGC_REG_FB 04
#define KAGC_REG_Z 05
#define KAGC_REG_BB 06
#define KAGC_REG_ZERO 07
#define KAGC_REG_ARUPT 010
#define KAGC_REG_LRUPT 011
#define KAGC_REG_QRUPT 012
#define KAGC_REG_ZRUPT 015
#define KAGC_REG_BBRUPT 016
#define KAGC_REG_BRUPT 017
#define KAGC_REG_CYR 020
#define KAGC_REG_SR 021
#define KAGC_REG_CYL 022
#define KAGC_REG_EDOP 023

#define KAGC_REG_TIME2 024
#define KAGC_REG_TIME1 025
#define KAGC_REG_TIME3 026
#define KAGC_REG_TIME4 027
#define KAGC_REG_TIME5 030
#define KAGC_REG_TIME6 031
#define KAGC_REG_CDUX 032
#define KAGC_REG_CDUY 033
#define KAGC_REG_CDUZ 034
#define KAGC_REG_OPTY 035
#define KAGC_REG_OPTX 036
#define KAGC_REG_PIPAX 037
#define KAGC_REG_PIPAY 040
#define KAGC_REG_PIPAZ 041
#define KAGC_REG_RHCP 042
#define KAGC_REG_RHCY 043
#define KAGC_REG_RHCR 044
#define KAGC_REG_INLINK 045
#define KAGC_REG_RNRAD 046
#define KAGC_REG_GYROCTR 047
#define KAGC_REG_CDUXCMD 050
#define KAGC_REG_CDUYCMD 051
#define KAGC_REG_CDUZCMD 052
#define KAGC_REG_OPTYCMD 053
#define KAGC_REG_OPTXCMD 054
#define KAGC_REG_OUTLINK 057
#define KAGC_REG_ALTM 060

#define KAGC_CH_SCALER2 03
#define KAGC_CH_SCALER1 04
#define KAGC_CH_S 07

#define KAGC_CH77_PARITY_FAIL 000001
#define KAGC_CH77_TC_TRAP 000004
#define KAGC_CH77_RUPT_LOCK 000010
#define KAGC_CH77_NIGHT_WATCHMAN 000020

#define KAGC_DSKY_AGC_WARN 000001
#define KAGC_DSKY_TEMP 000010
#define KAGC_DSKY_KEY_REL 000020
#define KAGC_DSKY_VN_FLASH 000040
#define KAGC_DSKY_OPER_ERR 000100
#define KAGC_DSKY_RESTART 000200
#define KAGC_DSKY_STBY 000400
#define KAGC_DSKY_EL_OFF 001000

#define KAGC_P0 ((s16)0)
#define KAGC_M0 ((s16)077777)
#define KAGC_P1 ((s16)1)
#define KAGC_M1 ((s16)077776)

#define KAGC_PARITY_WORDS (KAGC_FBANK_COUNT * (KAGC_FBANK_WORDS / 32))
#define KAGC_CDU_FIFO_MAX 128
#define KAGC_CDU_FIFO_NUM 3
#define KAGC_FIRST_CDU 032
#define KAGC_RING_SLOTS 512

struct kagc_cdu_fifo {
	int ptr;
	int size;
	int interval_type;
	u64 next_update;
	s32 counts[KAGC_CDU_FIFO_MAX];
};

struct kagc_ring {
	u8 pkts[KAGC_RING_SLOTS][4];
	u32 head;
	u32 tail;
	u64 dropped;
};

struct kagc_vm {
	struct mutex exec_mutex;
	struct mutex ctrl_mutex;
	spinlock_t io_lock;
	wait_queue_head_t tx_wait;
	wait_queue_head_t rx_wait;
	wait_queue_head_t run_wait;
	wait_queue_head_t cycle_wait;
	struct task_struct *runner_task;

	u64 cycle_counter;
	s16 erasable[KAGC_EBANK_COUNT][KAGC_EBANK_WORDS];
	s16 fixed[KAGC_FBANK_COUNT][KAGC_FBANK_WORDS];
	u32 parities[KAGC_PARITY_WORDS];
	s16 in_chan[KAGC_CHAN_COUNT];
	s16 out_ch7;
	s16 out_ch10[16];
	s16 index_val;
	s8 irq_req[1 + KAGC_IRQ_COUNT];

	unsigned int extra_code:1;
	unsigned int allow_irq:1;
	unsigned int in_isr:1;
	unsigned int sub_insn:1;
	unsigned int pend_flag:1;
	unsigned int pend_delay:3;
	unsigned int extra_delay:3;
	unsigned int downrupt_valid:1;
	unsigned int night_watchman:1;
	unsigned int night_watchman_tripped:1;
	unsigned int rupt_lock:1;
	unsigned int no_rupt:1;
	unsigned int tc_trap:1;
	unsigned int no_tc:1;
	unsigned int standby:1;
	unsigned int sby_pressed:1;
	unsigned int sby_still_pressed:1;
	unsigned int parity_fail:1;
	unsigned int check_parity:1;
	unsigned int restart_light:1;
	unsigned int took_bzf:1;
	unsigned int took_bzmf:1;
	unsigned int gen_warning:1;
	unsigned int trap_31a:1;
	unsigned int trap_31b:1;
	unsigned int trap_32:1;
	unsigned int radar_gate_cnt:4;
	unsigned int cm_mode:1;
	unsigned int inhibit_alarms:1;
	unsigned int show_alarms:1;
	unsigned int sunburst37:1;

	u32 rom_loaded;
	u32 running;
	u32 yield_req;

	u32 warning_filter;
	u64 downrupt_time;
	int downlink;
	int next_z;
	int scaler_cnt;
	unsigned int dsky_timer;
	unsigned int dsky_flash;
	unsigned int dsky_ch163;

	int rhc_pitch;
	int rhc_yaw;
	int rhc_roll;

	struct kagc_cdu_fifo cdu_fifos[KAGC_CDU_FIFO_NUM];
	int cdu_checker;
	int cdu_cmd_cnt[KAGC_CDU_FIFO_NUM];

	unsigned int gyro_count;
	unsigned int old_ch14;
	unsigned int gyro_timer;
	u64 imu_cdu_count;
	unsigned int imu_ch14;

	u32 last_alarm;
	u32 alarm_count;
	u32 speed_num;
	u32 speed_den;
	u32 sched_epoch;

	int ch_masks[256];
	struct kagc_ring tx_ring;
	struct kagc_ring rx_ring;
};

#endif
