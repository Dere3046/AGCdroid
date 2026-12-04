// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2026 dere3046
 */

#ifndef KAGC_RUNNER_H
#define KAGC_RUNNER_H

#include "kagc_vm.h"

int kagc_runner_init(struct kagc_vm *vm, int cpu);
void kagc_runner_exit(struct kagc_vm *vm);

void kagc_runner_lock_quiesce(struct kagc_vm *vm);
void kagc_runner_unlock(struct kagc_vm *vm);
void kagc_runner_kick(struct kagc_vm *vm);

#endif
