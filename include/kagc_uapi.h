// SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note
/*
 * Copyright (C) 2026 dere3046
 */

#ifndef KAGC_UAPI_H
#define KAGC_UAPI_H

#ifdef __KERNEL__
#include <linux/ioctl.h>
#include <linux/types.h>
#else
#include <linux/ioctl.h>
#include <linux/types.h>
#endif

#define KAGC_DEV_CTRL "agc-ctrl"
#define KAGC_DEV_IO "agc-io"

#define KAGC_EBANK_COUNT 8
#define KAGC_EBANK_WORDS 0400
#define KAGC_FBANK_COUNT 40
#define KAGC_FBANK_WORDS 02000
#define KAGC_ROM_BANKS 36
#define KAGC_ROM_MAX_BYTES (KAGC_ROM_BANKS * KAGC_FBANK_WORDS * 2)
#define KAGC_CHAN_COUNT 512
#define KAGC_IRQ_COUNT 10

#define KAGC_ROM_FLAG_CM 0x0001U
#define KAGC_ROM_FLAG_SUNBURST37 0x0002U
#define KAGC_ROM_FLAG_PARITY 0x0004U
#define KAGC_ROM_FLAG_INHIBIT_ALARMS 0x0008U

#define KAGC_CFG_INHIBIT_ALARMS 0x0001U
#define KAGC_CFG_SHOW_ALARMS 0x0002U
#define KAGC_CFG_CHECK_PARITY 0x0004U
#define KAGC_CFG_CM_MODE 0x0008U

#define KAGC_ALARM_STANDBY 0x0001U
#define KAGC_ALARM_NIGHT_WATCHMAN 0x0002U
#define KAGC_ALARM_RUPT_LOCK 0x0004U
#define KAGC_ALARM_NO_RUPT 0x0008U
#define KAGC_ALARM_TC_TRAP 0x0010U
#define KAGC_ALARM_NO_TC 0x0020U
#define KAGC_ALARM_PARITY 0x0040U

#define KAGC_SPACE_ERASABLE 0U
#define KAGC_SPACE_FIXED 1U
#define KAGC_SPACE_CHANNEL 2U

#define KAGC_SNAP_MAGIC 0x4b414743U
#define KAGC_SNAP_VERSION 1U

struct kagc_rom_req {
	__u64 data_ptr;
	__u32 size;
	__u32 flags;
};

struct kagc_speed {
	__u32 num;
	__u32 den;
};

struct kagc_regs {
	__u64 cycle_counter;
	__u32 running;
	__u32 rom_loaded;
	__u32 a;
	__u32 l;
	__u32 q;
	__u32 eb;
	__u32 fb;
	__u32 z;
	__u32 bb;
	__u32 index_val;
	__u32 dsky_ch163;
	__u32 ch7;
	__u32 ch11;
	__u32 ch12;
	__u32 ch13;
	__u32 ch14;
	__u32 ch30;
	__u32 ch31;
	__u32 ch32;
	__u32 ch33;
	__u32 ch77;
	__u32 standby;
	__u32 in_isr;
	__u32 allow_irq;
	__u32 extra_code;
	__u32 restart_light;
	__u32 parity_fail;
	__u32 inhibit_alarms;
	__u32 cm_mode;
	__u32 last_alarm;
	__u32 alarm_count;
	__u32 speed_num;
	__u32 speed_den;
};

struct kagc_mem_req {
	__u16 space;
	__u16 bank;
	__u16 offset;
	__u16 count;
	__u64 buf_ptr;
};

struct kagc_cdu_fifo_snap {
	__s32 ptr;
	__s32 size;
	__s32 interval_type;
	__s32 pad;
	__u64 next_update;
	__s32 counts[128];
};

struct kagc_snap {
	__u32 magic;
	__u32 version;
	__u64 cycle_counter;
	__s16 erasable[KAGC_EBANK_COUNT][KAGC_EBANK_WORDS];
	__s16 in_chan[KAGC_CHAN_COUNT];
	__s16 out_ch7;
	__s16 out_ch10[16];
	__s16 index_val;
	__s16 pad0;
	__s8 irq_req[1 + KAGC_IRQ_COUNT];
	__u8 extra_code;
	__u8 allow_irq;
	__u8 in_isr;
	__u8 sub_insn;
	__u8 pend_flag;
	__u8 pend_delay;
	__u8 extra_delay;
	__u8 downrupt_valid;
	__u8 night_watchman;
	__u8 night_watchman_tripped;
	__u8 rupt_lock;
	__u8 no_rupt;
	__u8 tc_trap;
	__u8 no_tc;
	__u8 standby;
	__u8 sby_pressed;
	__u8 sby_still_pressed;
	__u8 parity_fail;
	__u8 restart_light;
	__u8 took_bzf;
	__u8 took_bzmf;
	__u8 gen_warning;
	__u8 trap_31a;
	__u8 trap_31b;
	__u8 trap_32;
	__u8 radar_gate_cnt;
	__u8 cm_mode;
	__u8 check_parity;
	__u8 inhibit_alarms;
	__u8 pad1[3];
	__u32 warning_filter;
	__u64 downrupt_time;
	__s32 downlink;
	__s32 next_z;
	__s32 scaler_cnt;
	__s32 dsky_timer;
	__s32 dsky_flash;
	__s32 dsky_ch163;
	__s32 rhc_pitch;
	__s32 rhc_yaw;
	__s32 rhc_roll;
	__s32 cdu_checker;
	__s32 cdu_cmd_cnt[3];
	__u32 gyro_count;
	__u32 old_ch14;
	__u32 gyro_timer;
	__u32 imu_ch14;
	__u64 imu_cdu_count;
	struct kagc_cdu_fifo_snap cdu_fifos[3];
	__s32 ch_masks[256];
};

#define KAGC_IOC_LOAD_ROM _IOW('K', 1, struct kagc_rom_req)
#define KAGC_IOC_START _IO('K', 2)
#define KAGC_IOC_STOP _IO('K', 3)
#define KAGC_IOC_STEP _IOW('K', 4, __u32)
#define KAGC_IOC_RESET _IOW('K', 5, __u32)
#define KAGC_IOC_SET_SPEED _IOW('K', 6, struct kagc_speed)
#define KAGC_IOC_SET_FLAGS _IOW('K', 7, __u32)
#define KAGC_IOC_GET_REGS _IOR('K', 8, struct kagc_regs)
#define KAGC_IOC_PEEK _IOWR('K', 9, struct kagc_mem_req)
#define KAGC_IOC_POKE _IOW('K', 10, struct kagc_mem_req)
#define KAGC_IOC_SAVE_SNAP _IOR('K', 11, struct kagc_snap)
#define KAGC_IOC_LOAD_SNAP _IOW('K', 12, struct kagc_snap)
#define KAGC_IOC_WAIT_CYCLES _IOW('K', 13, __u64)

#endif
