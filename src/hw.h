// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2026 dere3046
 */

#ifndef KAGC_HW_H
#define KAGC_HW_H

#include "kagc_vm.h"

int kagc_hw_read_io(struct kagc_vm *vm, int addr);
void kagc_hw_write_io(struct kagc_vm *vm, int addr, int val);
void kagc_hw_cpu_write_io(struct kagc_vm *vm, int addr, int val);

void kagc_hw_irq_requests(struct kagc_vm *vm, s16 addr10, int sum);
void kagc_hw_unprog_inc(struct kagc_vm *vm, int counter, int inc_type);
void kagc_hw_gojam(struct kagc_vm *vm, bool clear_ch77);
void kagc_hw_update_dsky(struct kagc_vm *vm);
int kagc_hw_tick(struct kagc_vm *vm);

#endif
