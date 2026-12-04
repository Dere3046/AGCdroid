// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2026 dere3046
 */

#ifndef KAGC_DEV_H
#define KAGC_DEV_H

#include "kagc_vm.h"

int kagc_dev_init(struct kagc_vm *vm);
void kagc_dev_exit(void);

#endif
