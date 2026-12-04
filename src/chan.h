// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2026 dere3046
 */

#ifndef KAGC_CHAN_H
#define KAGC_CHAN_H

#include "kagc_vm.h"

int kagc_pkt_form(int chan, int val, u8 *pkt);
int kagc_pkt_parse(const u8 *pkt, int *chan, int *val, int *ubit);

void kagc_chan_init(struct kagc_vm *vm);
void kagc_chan_reset_rings(struct kagc_vm *vm);
void kagc_chan_output(struct kagc_vm *vm, int chan, int val);
int kagc_chan_input(struct kagc_vm *vm);
void kagc_chan_sync(struct kagc_vm *vm);

int kagc_chan_tx_pop(struct kagc_vm *vm, u8 *pkt);
bool kagc_chan_tx_empty(struct kagc_vm *vm);
int kagc_chan_rx_push(struct kagc_vm *vm, const u8 *pkt);
bool kagc_chan_rx_full(struct kagc_vm *vm);

#endif
