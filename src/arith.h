// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2026 dere3046
 */

#ifndef KAGC_ARITH_H
#define KAGC_ARITH_H

#include "kagc_vm.h"

s16 kagc_dabs(s16 val);
int kagc_odabs(int val);
int kagc_to_cpu(int val);
int kagc_from_cpu(int val);
int kagc_to_cpu2(int val);
int kagc_from_cpu2(int val);

s16 kagc_val_overflowed(int val);
s16 kagc_overflow_corrected(int val);
int kagc_sign_extend(s16 word);
int kagc_sp_to_decent(s16 *lsb_sp);
void kagc_decent_to_sp(int decent, s16 *lsb_sp);
int kagc_add_sp16(int a, int b);
s16 kagc_abs_sp(s16 val);
s16 kagc_negate_sp(s16 val);

void kagc_sim_dv(struct kagc_vm *vm, u16 divisor);

int kagc_cnt_pinc(s16 *cnt);
int kagc_cnt_minc(s16 *cnt);
int kagc_cnt_pcdu(s16 *cnt);
int kagc_cnt_mcdu(s16 *cnt);
int kagc_cnt_dinc(struct kagc_vm *vm, int cnt_num, s16 *cnt);
int kagc_cnt_shinc(s16 *cnt);
int kagc_cnt_shanc(s16 *cnt);

#endif
