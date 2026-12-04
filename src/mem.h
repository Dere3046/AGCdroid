// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2026 dere3046
 */

#ifndef KAGC_MEM_H
#define KAGC_MEM_H

#include "kagc_vm.h"

s16 *kagc_mem_find(struct kagc_vm *vm, int addr12);
void kagc_mem_assign(struct kagc_vm *vm, int bank, int offset, int val);
void kagc_mem_assign_ptr(struct kagc_vm *vm, s16 *ptr, int val);

void kagc_mem_reset(struct kagc_vm *vm, bool clear_fixed);
int kagc_mem_load_rom(struct kagc_vm *vm, const u8 *buf, size_t len, u32 flags);

void kagc_mem_save_snap(const struct kagc_vm *vm, struct kagc_snap *snap);
int kagc_mem_load_snap(struct kagc_vm *vm, const struct kagc_snap *snap);

#endif
