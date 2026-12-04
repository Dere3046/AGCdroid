// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2026 dere3046
 */

#include "arith.h"
#include "cpu.h"
#include "hw.h"
#include "mem.h"

#define KAGC_MASK9 000777
#define KAGC_MASK10 001777
#define KAGC_MASK12 007777

#define kagc_reg(vm, r) ((vm)->erasable[0][(r)])

static const int kagc_insn_timing[32] = {
	0, 0, 0, 0,
	1, 0, 0, 0,
	2, 1, 1, 1,
	1, 1, 1, 1,
	1, 1, 1, 1,
	1, 2, 1, 1,
	1, 1, 1, 1,
	1, 1, 1, 1
};

static const int kagc_ext_timing[32] = {
	1, 1, 1, 1,
	5, 0, 0, 0,
	1, 1, 1, 1,
	2, 2, 2, 2,
	2, 2, 2, 2,
	1, 1, 1, 1,
	1, 0, 0, 0,
	2, 2, 2, 2
};

struct kagc_exec_ctx {
	u16 ext_op;
	u16 addr12;
	u16 addr10;
	u16 addr9;
	int accum;
	int overflow;
	int keep_extra;
	int exec_tc;
	int tc_trans;
	int just_bzf;
	int just_bzmf;
};

static void kagc_exec_dv(struct kagc_vm *vm, u16 addr10)
{
	s16 acc_pair[2];
	s16 abs_a;
	s16 abs_l;
	s16 abs_k;
	s16 div16;
	s16 op16;
	int dividend;
	int divisor;
	int quot;
	int rem;

	acc_pair[0] = kagc_overflow_corrected(kagc_reg(vm, KAGC_REG_A) & 0177777);
	acc_pair[1] = kagc_reg(vm, KAGC_REG_L);
	dividend = kagc_sp_to_decent(&acc_pair[1]);
	kagc_decent_to_sp(dividend, &acc_pair[1]);

	abs_a = kagc_abs_sp(acc_pair[0]);
	abs_l = kagc_abs_sp(acc_pair[1]);

	if (addr10 == KAGC_REG_A) {
		div16 = kagc_reg(vm, KAGC_REG_A);
		if ((div16 & 0100000) == 0) {
			div16 = (s16)(0177777 & ~div16);
		}
	} else if (addr10 == KAGC_REG_L) {
		div16 = kagc_reg(vm, KAGC_REG_L);
		if (((abs_a == 0) && (0100000 & kagc_reg(vm, KAGC_REG_L))) ||
		    ((abs_a != 0) && (0100000 & kagc_reg(vm, KAGC_REG_A)))) {
			div16 = (s16)(0177777 & ~div16);
		}
		div16 = (s16)kagc_sign_extend(kagc_overflow_corrected(
			kagc_add_sp16((u16)div16, 040000)));
	} else if (addr10 == KAGC_REG_Z) {
		div16 = kagc_reg(vm, KAGC_REG_Z);
		if (((abs_a == 0) && (0100000 & kagc_reg(vm, KAGC_REG_L))) ||
		    ((abs_a != 0) && (0100000 & kagc_reg(vm, KAGC_REG_A)))) {
			div16 |= 0100000;
		}
	} else if (addr10 < KAGC_REG16) {
		div16 = kagc_reg(vm, addr10);
	} else {
		div16 = (s16)kagc_sign_extend(*kagc_mem_find(vm, addr10));
	}

	abs_k = kagc_abs_sp(kagc_overflow_corrected(div16));
	if (abs_a > abs_k || (abs_a == abs_k && abs_l != KAGC_P0) ||
	    kagc_val_overflowed(div16) != KAGC_P0) {
		kagc_sim_dv(vm, (u16)div16);
	} else if (abs_a == 0 && abs_l == 0) {
		if ((040000 & kagc_reg(vm, KAGC_REG_L)) ==
		    (040000 & kagc_overflow_corrected(div16))) {
			op16 = (abs_k == 0) ? 037777 : KAGC_P0;
		} else {
			op16 = (abs_k == 0) ? (077777 & ~037777) : KAGC_M0;
		}
		kagc_reg(vm, KAGC_REG_A) = (s16)kagc_sign_extend(op16);
	} else if (abs_a == abs_k && abs_l == KAGC_P0) {
		if (acc_pair[0] == kagc_overflow_corrected(div16)) {
			op16 = 037777;
		} else {
			op16 = 077777 & ~037777;
		}
		kagc_reg(vm, KAGC_REG_L) = (s16)kagc_sign_extend(acc_pair[0]);
		kagc_reg(vm, KAGC_REG_A) = (s16)kagc_sign_extend(op16);
	} else {
		dividend = kagc_to_cpu2(dividend);
		divisor = kagc_to_cpu(kagc_overflow_corrected(div16));
		quot = dividend / divisor;
		rem = dividend % divisor;
		kagc_reg(vm, KAGC_REG_A) =
			(s16)kagc_sign_extend((s16)kagc_from_cpu(quot));
		if (rem == 0) {
			if (dividend >= 0) {
				kagc_reg(vm, KAGC_REG_L) = KAGC_P0;
			} else {
				kagc_reg(vm, KAGC_REG_L) =
					(s16)kagc_sign_extend(KAGC_M0);
			}
		} else {
			kagc_reg(vm, KAGC_REG_L) =
				(s16)kagc_sign_extend((s16)kagc_from_cpu(rem));
		}
	}
}

static void kagc_exec_das(struct kagc_vm *vm, u16 addr10, int accum)
{
	s16 *where;
	int msw;
	int lsw;

	if (addr10 == KAGC_REG_L) {
		lsw = kagc_add_sp16(0177777 & kagc_reg(vm, KAGC_REG_L),
				    0177777 & kagc_reg(vm, KAGC_REG_L));
		msw = kagc_add_sp16(accum, accum);
		if ((0140000 & lsw) == 0040000) {
			msw = kagc_add_sp16(msw, KAGC_P1);
		} else if ((0140000 & lsw) == 0100000) {
			msw = kagc_add_sp16(msw, kagc_sign_extend(KAGC_M1));
		}
		lsw = kagc_overflow_corrected(lsw);
		kagc_reg(vm, KAGC_REG_A) = (s16)(0177777 & msw);
		kagc_reg(vm, KAGC_REG_L) =
			(s16)(0177777 & kagc_sign_extend((s16)lsw));
		return;
	}

	where = kagc_mem_find(vm, addr10);
	if (addr10 < KAGC_REG16) {
		lsw = kagc_add_sp16(0177777 & kagc_reg(vm, KAGC_REG_L),
				    0177777 & kagc_reg(vm, addr10));
	} else {
		lsw = kagc_add_sp16(0177777 & kagc_reg(vm, KAGC_REG_L),
				    kagc_sign_extend(*where));
	}
	if (addr10 < KAGC_REG16 + 1) {
		msw = kagc_add_sp16(accum, 0177777 & kagc_reg(vm, addr10 - 1));
	} else {
		msw = kagc_add_sp16(accum, kagc_sign_extend(where[-1]));
	}

	if ((0140000 & lsw) == 0040000) {
		msw = kagc_add_sp16(msw, KAGC_P1);
	} else if ((0140000 & lsw) == 0100000) {
		msw = kagc_add_sp16(msw, kagc_sign_extend(KAGC_M1));
	}
	lsw = kagc_overflow_corrected(lsw);

	if ((0140000 & msw) == 0100000) {
		kagc_reg(vm, KAGC_REG_A) = (s16)kagc_sign_extend(KAGC_M1);
	} else if ((0140000 & msw) == 0040000) {
		kagc_reg(vm, KAGC_REG_A) = KAGC_P1;
	} else {
		kagc_reg(vm, KAGC_REG_A) = KAGC_P0;
	}
	kagc_reg(vm, KAGC_REG_L) = KAGC_P0;

	if (addr10 < KAGC_REG16) {
		kagc_reg(vm, addr10) = (s16)kagc_sign_extend((s16)lsw);
	} else {
		kagc_mem_assign_ptr(vm, where, lsw);
	}
	if (addr10 < KAGC_REG16 + 1) {
		kagc_reg(vm, addr10 - 1) = (s16)msw;
	} else {
		kagc_mem_assign_ptr(vm, where - 1, kagc_overflow_corrected(msw));
	}
}

static void kagc_exec_mp(struct kagc_vm *vm, u16 addr12, int accum)
{
	s16 *where;
	s16 op16;
	s16 other16;
	s16 msw;
	s16 lsw;
	int product;

	where = kagc_mem_find(vm, addr12);
	op16 = kagc_overflow_corrected(accum);
	if (addr12 < KAGC_REG16) {
		other16 = kagc_overflow_corrected(kagc_reg(vm, addr12));
	} else {
		other16 = *where;
	}

	if (other16 == KAGC_P0 || other16 == KAGC_M0) {
		msw = lsw = KAGC_P0;
	} else if (op16 == KAGC_P0 || op16 == KAGC_M0) {
		if ((op16 == KAGC_P0 && 0 != (040000 & other16)) ||
		    (op16 == KAGC_M0 && 0 == (040000 & other16))) {
			msw = lsw = KAGC_M0;
		} else {
			msw = lsw = KAGC_P0;
		}
	} else {
		s16 pair[2];

		product = kagc_to_cpu(kagc_sign_extend(op16)) *
			  kagc_to_cpu(kagc_sign_extend(other16));
		product = kagc_from_cpu2(product);
		if (02000000000 & product) {
			product |= 004000000000;
		}
		kagc_decent_to_sp(product, &pair[1]);
		msw = pair[0];
		lsw = pair[1];
	}
	kagc_reg(vm, KAGC_REG_A) = (s16)kagc_sign_extend(msw);
	kagc_reg(vm, KAGC_REG_L) = (s16)kagc_sign_extend(lsw);
}

static void kagc_exec_resume(struct kagc_vm *vm)
{
	vm->next_z = kagc_reg(vm, KAGC_REG_ZRUPT) - 1;
	vm->in_isr = 0;
	vm->sub_insn = 1;
}

static void kagc_exec_insn(struct kagc_vm *vm, struct kagc_exec_ctx *ctx)
{
	s16 *where;
	s16 op16;
	int val_k;
	u16 a12 = ctx->addr12;
	u16 a10 = ctx->addr10;
	u16 a9 = ctx->addr9;

	switch (ctx->ext_op) {
	case 000:
	case 001:
	case 002:
	case 003:
	case 004:
	case 005:
	case 006:
	case 007:
		if (a12 == 3) {
			vm->allow_irq = 1;
			if (vm->took_bzf || vm->took_bzmf) {
				ctx->tc_trans = 1;
			}
		} else if (a12 == 4) {
			vm->allow_irq = 0;
			if (vm->took_bzf || vm->took_bzmf) {
				ctx->tc_trans = 1;
			}
		} else if (a12 == 6) {
			vm->extra_code = 1;
			ctx->keep_extra = 1;
		} else {
			if (a12 != KAGC_REG_Q) {
				kagc_reg(vm, KAGC_REG_Q) =
					(s16)(0177777 & vm->next_z);
			}
			vm->next_z = a12;
			ctx->exec_tc = 1;
		}
		break;

	case 010:
	case 011:
		if (a10 < KAGC_REG16) {
			val_k = 0177777 & kagc_reg(vm, a10);
			op16 = kagc_overflow_corrected(val_k);
			kagc_reg(vm, KAGC_REG_A) = (s16)kagc_odabs(val_k);
		} else {
			val_k = 0;
			where = kagc_mem_find(vm, a10);
			op16 = *where & 077777;
			kagc_reg(vm, KAGC_REG_A) = kagc_dabs(op16);
			kagc_mem_assign_ptr(vm, where, op16);
		}
		if (a10 < KAGC_REG16 &&
		    kagc_val_overflowed(val_k) == KAGC_P1) {
			vm->next_z += 0;
		} else if (a10 < KAGC_REG16 &&
			   kagc_val_overflowed(val_k) == KAGC_M1) {
			vm->next_z += 2;
		} else if (op16 == KAGC_P0) {
			vm->next_z += 1;
		} else if (op16 == KAGC_M0) {
			vm->next_z += 3;
		} else if (0 != (op16 & 040000)) {
			vm->next_z += 2;
		}
		break;

	case 012:
	case 013:
	case 014:
	case 015:
	case 016:
	case 017:
		vm->next_z = a12;
		ctx->exec_tc = 1;
		break;

	case 020:
	case 021:
		kagc_exec_das(vm, a10, ctx->accum);
		break;

	case 022:
	case 023:
		if (a10 == KAGC_REG_L) {
			break;
		}
		if (a10 == KAGC_REG_ZERO) {
			kagc_reg(vm, KAGC_REG_L) = KAGC_P0;
		} else if (a10 < KAGC_REG16) {
			op16 = kagc_reg(vm, KAGC_REG_L);
			kagc_reg(vm, KAGC_REG_L) = kagc_reg(vm, a10);
			kagc_reg(vm, a10) = op16;
			if (a10 == KAGC_REG_Z) {
				vm->next_z = kagc_reg(vm, KAGC_REG_Z);
			}
		} else {
			where = kagc_mem_find(vm, a10);
			op16 = *where;
			kagc_mem_assign_ptr(vm, where,
					    kagc_overflow_corrected(
						    0177777 & kagc_reg(vm, KAGC_REG_L)));
			kagc_reg(vm, KAGC_REG_L) =
				(s16)kagc_sign_extend(op16);
		}
		break;

	case 024:
	case 025:
		where = kagc_mem_find(vm, a10);
		if (a10 < KAGC_REG16) {
			kagc_reg(vm, a10) = (s16)kagc_add_sp16(
				KAGC_P1, 0177777 & kagc_reg(vm, a10));
		} else {
			int sum = kagc_add_sp16(KAGC_P1,
						kagc_sign_extend(*where));

			kagc_mem_assign_ptr(vm, where,
					    kagc_overflow_corrected(sum));
			kagc_hw_irq_requests(vm, (s16)a10, sum);
		}
		break;

	case 026:
	case 027:
		where = kagc_mem_find(vm, a10);
		if (a10 == KAGC_REG_A) {
			ctx->accum = kagc_add_sp16(ctx->accum, ctx->accum);
		} else if (a10 < KAGC_REG16) {
			ctx->accum = kagc_add_sp16(
				ctx->accum, 0177777 & kagc_reg(vm, a10));
		} else {
			ctx->accum = kagc_add_sp16(ctx->accum,
						   kagc_sign_extend(*where));
		}
		kagc_reg(vm, KAGC_REG_A) = (s16)ctx->accum;
		if (a10 == KAGC_REG_A) {
			break;
		} else if (a10 < KAGC_REG16) {
			kagc_reg(vm, a10) = (s16)ctx->accum;
		} else {
			kagc_mem_assign_ptr(vm, where,
					    kagc_overflow_corrected(ctx->accum));
		}
		break;

	case 030:
	case 031:
	case 032:
	case 033:
	case 034:
	case 035:
	case 036:
	case 037:
		if (a12 == KAGC_REG_A) {
			break;
		}
		if (a12 < KAGC_REG16) {
			kagc_reg(vm, KAGC_REG_A) = kagc_reg(vm, a12);
			break;
		}
		where = kagc_mem_find(vm, a12);
		kagc_reg(vm, KAGC_REG_A) = (s16)kagc_sign_extend(*where);
		kagc_mem_assign_ptr(vm, where, *where);
		break;

	case 040:
	case 041:
	case 042:
	case 043:
	case 044:
	case 045:
	case 046:
	case 047:
		ctx->tc_trans = 1;
		if (a12 == KAGC_REG_A) {
			kagc_reg(vm, KAGC_REG_A) = (s16)~ctx->accum;
			break;
		}
		if (a12 < KAGC_REG16) {
			kagc_reg(vm, KAGC_REG_A) = (s16)~kagc_reg(vm, a12);
			break;
		}
		where = kagc_mem_find(vm, a12);
		kagc_reg(vm, KAGC_REG_A) =
			(s16)kagc_sign_extend(kagc_negate_sp(*where));
		kagc_mem_assign_ptr(vm, where, *where);
		break;

	case 050:
	case 051:
		if (a10 == 017) {
			kagc_exec_resume(vm);
			break;
		}
		if (a10 < KAGC_REG16) {
			vm->index_val = kagc_overflow_corrected(kagc_reg(vm, a10));
		} else {
			where = kagc_mem_find(vm, a10);
			vm->index_val = *where;
		}
		break;

	case 0150:
	case 0151:
	case 0152:
	case 0153:
	case 0154:
	case 0155:
	case 0156:
	case 0157:
		if (a12 == (017 << 1)) {
			kagc_exec_resume(vm);
		} else {
			if (a12 < KAGC_REG16) {
				vm->index_val = kagc_overflow_corrected(
					kagc_reg(vm, a12));
			} else {
				where = kagc_mem_find(vm, a12);
				vm->index_val = *where;
			}
			ctx->keep_extra = 1;
		}
		break;

	case 052:
	case 053:
		ctx->tc_trans = 1;
		if (a10 == KAGC_REG_L) {
			kagc_reg(vm, KAGC_REG_L) = (s16)kagc_sign_extend(
				kagc_overflow_corrected(kagc_reg(vm, KAGC_REG_L)));
			break;
		}
		where = kagc_mem_find(vm, a10);
		if (a10 < KAGC_REG16) {
			op16 = kagc_reg(vm, a10);
			kagc_reg(vm, a10) = kagc_reg(vm, KAGC_REG_L);
			kagc_reg(vm, KAGC_REG_L) = op16;
			if (a10 == KAGC_REG_Z) {
				vm->next_z = kagc_reg(vm, KAGC_REG_Z);
			}
		} else {
			op16 = (s16)kagc_sign_extend(*where);
			kagc_mem_assign_ptr(vm, where,
					    kagc_overflow_corrected(
						    kagc_reg(vm, KAGC_REG_L)));
			kagc_reg(vm, KAGC_REG_L) = op16;
		}
		kagc_reg(vm, KAGC_REG_L) = (s16)kagc_sign_extend(
			kagc_overflow_corrected(kagc_reg(vm, KAGC_REG_L)));
		if (a10 < KAGC_REG16 + 1) {
			op16 = kagc_reg(vm, a10 - 1);
			kagc_reg(vm, a10 - 1) = kagc_reg(vm, KAGC_REG_A);
			kagc_reg(vm, KAGC_REG_A) = op16;
			if (a10 == KAGC_REG_Z + 1) {
				vm->next_z = kagc_reg(vm, KAGC_REG_Z);
			}
		} else {
			op16 = (s16)kagc_sign_extend(where[-1]);
			kagc_mem_assign_ptr(vm, where - 1,
					    kagc_overflow_corrected(
						    kagc_reg(vm, KAGC_REG_A)));
			kagc_reg(vm, KAGC_REG_A) = op16;
		}
		break;

	case 054:
	case 055:
		ctx->tc_trans = 1;
		if (a10 == KAGC_REG_A) {
			if (ctx->overflow) {
				vm->next_z += KAGC_P1;
			}
		} else if (a10 == KAGC_REG_Z) {
			vm->next_z = 077777 & ctx->accum;
			if (ctx->overflow) {
				kagc_reg(vm, KAGC_REG_A) = (s16)kagc_sign_extend(
					kagc_val_overflowed(ctx->accum));
			}
		} else {
			where = kagc_mem_find(vm, a10);
			if (a10 < KAGC_REG16) {
				kagc_reg(vm, a10) = (s16)ctx->accum;
			} else {
				kagc_mem_assign_ptr(vm, where,
						    kagc_overflow_corrected(
							    ctx->accum));
			}
			if (ctx->overflow) {
				kagc_reg(vm, KAGC_REG_A) = (s16)kagc_sign_extend(
					kagc_val_overflowed(ctx->accum));
				vm->next_z += KAGC_P1;
			}
		}
		break;

	case 056:
	case 057:
		ctx->tc_trans = 1;
		if (a10 == KAGC_REG_A) {
			break;
		}
		if (a10 < KAGC_REG16) {
			kagc_reg(vm, KAGC_REG_A) = kagc_reg(vm, a10);
			kagc_reg(vm, a10) = (s16)ctx->accum;
			if (a10 == KAGC_REG_Z) {
				vm->next_z = kagc_reg(vm, KAGC_REG_Z);
			}
			break;
		}
		where = kagc_mem_find(vm, a10);
		kagc_reg(vm, KAGC_REG_A) = (s16)kagc_sign_extend(*where);
		kagc_mem_assign_ptr(vm, where,
				    kagc_overflow_corrected(ctx->accum));
		break;

	case 060:
	case 061:
	case 062:
	case 063:
	case 064:
	case 065:
	case 066:
	case 067:
		if (a12 == KAGC_REG_A) {
			ctx->accum = kagc_add_sp16(ctx->accum, ctx->accum);
		} else if (a12 < KAGC_REG16) {
			ctx->accum = kagc_add_sp16(
				ctx->accum, 0177777 & kagc_reg(vm, a12));
		} else {
			where = kagc_mem_find(vm, a12);
			ctx->accum = kagc_add_sp16(ctx->accum,
						   kagc_sign_extend(*where));
			kagc_mem_assign_ptr(vm, where, *where);
		}
		kagc_reg(vm, KAGC_REG_A) = (s16)ctx->accum;
		break;

	case 070:
	case 071:
	case 072:
	case 073:
	case 074:
	case 075:
	case 076:
	case 077:
		if (a12 < KAGC_REG16) {
			kagc_reg(vm, KAGC_REG_A) =
				(s16)(ctx->accum & kagc_reg(vm, a12));
		} else {
			kagc_reg(vm, KAGC_REG_A) =
				kagc_overflow_corrected(ctx->accum);
			where = kagc_mem_find(vm, a12);
			kagc_reg(vm, KAGC_REG_A) = (s16)kagc_sign_extend(
				kagc_reg(vm, KAGC_REG_A) & *where);
		}
		break;

	case 0100:
		if (a9 == KAGC_REG_L || a9 == KAGC_REG_Q) {
			kagc_reg(vm, KAGC_REG_A) = kagc_reg(vm, a9);
		} else {
			kagc_reg(vm, KAGC_REG_A) = (s16)kagc_sign_extend(
				(s16)kagc_hw_read_io(vm, a9));
		}
		break;

	case 0101:
		if (a9 == KAGC_REG_L || a9 == KAGC_REG_Q) {
			kagc_reg(vm, a9) = (s16)ctx->accum;
		} else {
			kagc_hw_cpu_write_io(vm, a9,
					     kagc_overflow_corrected(ctx->accum));
		}
		break;

	case 0102:
		if (a9 == KAGC_REG_L || a9 == KAGC_REG_Q) {
			kagc_reg(vm, KAGC_REG_A) =
				(s16)(ctx->accum & kagc_reg(vm, a9));
		} else {
			op16 = kagc_overflow_corrected(ctx->accum);
			op16 &= kagc_hw_read_io(vm, a9);
			kagc_reg(vm, KAGC_REG_A) = (s16)kagc_sign_extend(op16);
		}
		break;

	case 0103:
		if (a9 == KAGC_REG_L || a9 == KAGC_REG_Q) {
			kagc_reg(vm, KAGC_REG_A) = kagc_reg(vm, a9) =
				(s16)(ctx->accum & kagc_reg(vm, a9));
		} else {
			op16 = kagc_overflow_corrected(ctx->accum);
			op16 &= kagc_hw_read_io(vm, a9);
			kagc_hw_cpu_write_io(vm, a9, op16);
			kagc_reg(vm, KAGC_REG_A) = (s16)kagc_sign_extend(op16);
		}
		break;

	case 0104:
		if (a9 == KAGC_REG_L || a9 == KAGC_REG_Q) {
			kagc_reg(vm, KAGC_REG_A) =
				(s16)(ctx->accum | kagc_reg(vm, a9));
		} else {
			op16 = kagc_overflow_corrected(ctx->accum);
			op16 |= kagc_hw_read_io(vm, a9);
			kagc_reg(vm, KAGC_REG_A) = (s16)kagc_sign_extend(op16);
		}
		break;

	case 0105:
		if (a9 == KAGC_REG_L || a9 == KAGC_REG_Q) {
			kagc_reg(vm, KAGC_REG_A) = kagc_reg(vm, a9) =
				(s16)(ctx->accum | kagc_reg(vm, a9));
		} else {
			op16 = kagc_overflow_corrected(ctx->accum);
			op16 |= kagc_hw_read_io(vm, a9);
			kagc_hw_cpu_write_io(vm, a9, op16);
			kagc_reg(vm, KAGC_REG_A) = (s16)kagc_sign_extend(op16);
		}
		break;

	case 0106:
		if (a9 == KAGC_REG_L || a9 == KAGC_REG_Q) {
			kagc_reg(vm, KAGC_REG_A) =
				(s16)(ctx->accum ^ kagc_reg(vm, a9));
		} else {
			op16 = kagc_overflow_corrected(ctx->accum);
			op16 ^= kagc_hw_read_io(vm, a9);
			kagc_reg(vm, KAGC_REG_A) = (s16)kagc_sign_extend(op16);
		}
		break;

	case 0107:
		break;

	case 0110:
	case 0111:
		kagc_exec_dv(vm, a10);
		break;

	case 0112:
	case 0113:
	case 0114:
	case 0115:
	case 0116:
	case 0117:
		if (ctx->accum == 0 || ctx->accum == 0177777) {
			vm->next_z = a12;
			ctx->just_bzf = 1;
		}
		break;

	case 0120:
	case 0121:
	{
		unsigned int ui;
		unsigned int uj;
		int diff;

		where = kagc_mem_find(vm, a10);
		if (a10 < KAGC_REG16) {
			ui = 0177777 & (unsigned int)ctx->accum;
			uj = 0177777 & (unsigned int)~kagc_reg(vm, a10);
		} else {
			ui = 077777 & (unsigned int)kagc_overflow_corrected(ctx->accum);
			uj = 077777 & (unsigned int)~(*where);
		}
		diff = (int)(ui + uj + 1U);
		if (diff & 040000) {
			diff |= 0100000;
			diff--;
		}
		if (a10 == KAGC_REG_Q) {
			kagc_reg(vm, KAGC_REG_A) = (s16)(0177777 & diff);
		} else {
			op16 = (s16)(077777 & diff);
			kagc_reg(vm, KAGC_REG_A) = (s16)kagc_sign_extend(op16);
		}
		if (a10 >= 020 && a10 <= 023) {
			kagc_mem_assign_ptr(vm, where, *where);
		}
		break;
	}

	case 0122:
	case 0123:
		if (a10 == KAGC_REG_Q) {
			break;
		}
		if (a10 == KAGC_REG_ZERO) {
			kagc_reg(vm, KAGC_REG_Q) = KAGC_P0;
		} else if (a10 < KAGC_REG16) {
			op16 = kagc_reg(vm, KAGC_REG_Q);
			kagc_reg(vm, KAGC_REG_Q) = kagc_reg(vm, a10);
			kagc_reg(vm, a10) = op16;
			if (a10 == KAGC_REG_Z) {
				vm->next_z = kagc_reg(vm, KAGC_REG_Z);
			}
		} else {
			where = kagc_mem_find(vm, a10);
			op16 = kagc_overflow_corrected(kagc_reg(vm, KAGC_REG_Q));
			kagc_reg(vm, KAGC_REG_Q) =
				(s16)kagc_sign_extend(*where);
			kagc_mem_assign_ptr(vm, where, op16);
		}
		break;

	case 0124:
	case 0125:
	{
		int sum;
		int inc;
		int v16;

		where = kagc_mem_find(vm, a10);
		if (a10 < KAGC_REG16) {
			v16 = kagc_reg(vm, a10);
		} else {
			v16 = kagc_sign_extend(*where);
		}
		v16 &= 0177777;
		inc = (0 == (0100000 & v16)) ? KAGC_P1 :
					       kagc_sign_extend(KAGC_M1);
		sum = kagc_add_sp16(0177777 & inc, v16);
		if (a10 < KAGC_REG16) {
			kagc_reg(vm, a10) = (s16)sum;
		} else {
			kagc_mem_assign_ptr(vm, where,
					    kagc_overflow_corrected(sum));
			kagc_hw_irq_requests(vm, (s16)a10, sum);
		}
		break;
	}

	case 0126:
	case 0127:
	{
		int sum;
		int inc;
		int v16;

		where = kagc_mem_find(vm, a10);
		if (a10 < KAGC_REG16) {
			v16 = kagc_reg(vm, a10);
		} else {
			v16 = kagc_sign_extend(*where);
		}
		v16 &= 0177777;
		if (v16 == KAGC_P0 || v16 == kagc_sign_extend(KAGC_M0)) {
			break;
		}
		inc = (0 == (0100000 & v16)) ? kagc_sign_extend(KAGC_M1) :
					       KAGC_P1;
		sum = kagc_add_sp16(0177777 & inc, v16);
		if (a10 < KAGC_REG16) {
			kagc_reg(vm, a10) = (s16)sum;
		} else {
			kagc_mem_assign_ptr(vm, where,
					    kagc_overflow_corrected(sum));
		}
		break;
	}

	case 0130:
	case 0131:
	case 0132:
	case 0133:
	case 0134:
	case 0135:
	case 0136:
	case 0137:
		if (a12 == KAGC_REG_L) {
			kagc_reg(vm, KAGC_REG_L) = (s16)kagc_sign_extend(
				kagc_overflow_corrected(kagc_reg(vm, KAGC_REG_L)));
			break;
		}
		where = kagc_mem_find(vm, a12);
		if (a12 < KAGC_REG16) {
			kagc_reg(vm, KAGC_REG_L) = kagc_reg(vm, a12);
		} else {
			kagc_reg(vm, KAGC_REG_L) =
				(s16)kagc_sign_extend(*where);
		}
		kagc_reg(vm, KAGC_REG_L) = (s16)kagc_sign_extend(
			kagc_overflow_corrected(kagc_reg(vm, KAGC_REG_L)));
		if (a12 < KAGC_REG16 + 1) {
			kagc_reg(vm, KAGC_REG_A) = kagc_reg(vm, a12 - 1);
		} else {
			kagc_reg(vm, KAGC_REG_A) =
				(s16)kagc_sign_extend(where[-1]);
		}
		if (a12 >= 020 && a12 <= 023) {
			kagc_mem_assign_ptr(vm, where, where[0]);
		}
		if (a12 >= 021 && a12 <= 024) {
			kagc_mem_assign_ptr(vm, where - 1, where[-1]);
		}
		break;

	case 0140:
	case 0141:
	case 0142:
	case 0143:
	case 0144:
	case 0145:
	case 0146:
	case 0147:
		if (a12 == KAGC_REG_L) {
			kagc_reg(vm, KAGC_REG_A) = (s16)~ctx->accum;
			kagc_reg(vm, KAGC_REG_L) =
				(s16)~kagc_reg(vm, KAGC_REG_L);
			kagc_reg(vm, KAGC_REG_L) = (s16)kagc_sign_extend(
				kagc_overflow_corrected(kagc_reg(vm, KAGC_REG_L)));
			break;
		}
		where = kagc_mem_find(vm, a12);
		if (a12 < KAGC_REG16) {
			kagc_reg(vm, KAGC_REG_L) = (s16)~kagc_reg(vm, a12);
		} else {
			kagc_reg(vm, KAGC_REG_L) =
				(s16)~kagc_sign_extend(*where);
		}
		kagc_reg(vm, KAGC_REG_L) = (s16)kagc_sign_extend(
			kagc_overflow_corrected(kagc_reg(vm, KAGC_REG_L)));
		if (a12 < KAGC_REG16 + 1) {
			kagc_reg(vm, KAGC_REG_A) = (s16)~kagc_reg(vm, a12 - 1);
		} else {
			kagc_reg(vm, KAGC_REG_A) =
				(s16)~kagc_sign_extend(where[-1]);
		}
		if (a12 >= 020 && a12 <= 023) {
			kagc_mem_assign_ptr(vm, where, where[0]);
		}
		if (a12 >= 021 && a12 <= 024) {
			kagc_mem_assign_ptr(vm, where - 1, where[-1]);
		}
		break;

	case 0160:
	case 0161:
		if (a10 == KAGC_REG_A) {
			ctx->accum = kagc_sign_extend(KAGC_M0);
		} else if (a10 < KAGC_REG16) {
			ctx->accum = kagc_add_sp16(
				ctx->accum, 0177777 & ~kagc_reg(vm, a10));
		} else {
			where = kagc_mem_find(vm, a10);
			ctx->accum = kagc_add_sp16(
				ctx->accum,
				kagc_sign_extend(kagc_negate_sp(*where)));
			kagc_mem_assign_ptr(vm, where, *where);
		}
		kagc_reg(vm, KAGC_REG_A) = (s16)ctx->accum;
		break;

	case 0162:
	case 0163:
	case 0164:
	case 0165:
	case 0166:
	case 0167:
		if (ctx->accum == 0 || 0 != (ctx->accum & 0100000)) {
			vm->next_z = a12;
			ctx->just_bzmf = 1;
		}
		break;

	case 0170:
	case 0171:
	case 0172:
	case 0173:
	case 0174:
	case 0175:
	case 0176:
	case 0177:
		kagc_exec_mp(vm, a12, ctx->accum);
		break;

	default:
		break;
	}
}

static int kagc_try_irq(struct kagc_vm *vm, const struct kagc_exec_ctx *ctx,
			u16 pc, u16 insn)
{
	int i;
	int requested = 0;

	for (i = 1; i <= KAGC_IRQ_COUNT; i++) {
		if (vm->irq_req[i]) {
			vm->irq_req[i] = 0;
			vm->irq_req[0] = (s8)i;
			vm->next_z = 04000 + 4 * i;
			requested = 1;
			break;
		}
	}
	if (!requested && ctx->ext_op == 0107) {
		vm->next_z = 0;
		requested = 1;
	}
	if (requested) {
		kagc_reg(vm, KAGC_REG_ZRUPT) = (s16)(pc + 1);
		kagc_reg(vm, KAGC_REG_BRUPT) = (s16)insn;
		vm->extra_code = 0;
		vm->index_val = KAGC_P0;
		vm->sub_insn = 0;
		vm->in_isr = 1;
		vm->extra_delay++;
	}
	return requested;
}

static void kagc_step_post(struct kagc_vm *vm, const struct kagc_exec_ctx *ctx,
			   s16 cur_eb, s16 cur_fb, s16 cur_bb)
{
	if (vm->pend_flag) {
		return;
	}
	kagc_reg(vm, KAGC_REG_ZERO) = KAGC_P0;
	vm->in_chan[7] = vm->out_ch7 &= 0160;
	kagc_reg(vm, KAGC_REG_Z) = (s16)vm->next_z;
	if (!vm->sub_insn) {
		kagc_reg(vm, KAGC_REG_Z) &= 07777;
	}
	if (!ctx->keep_extra) {
		vm->extra_code = 0;
	}
	if (cur_bb != kagc_reg(vm, KAGC_REG_BB)) {
		kagc_reg(vm, KAGC_REG_FB) =
			kagc_reg(vm, KAGC_REG_BB) & 076000;
		kagc_reg(vm, KAGC_REG_EB) =
			(kagc_reg(vm, KAGC_REG_BB) & 07) << 8;
	} else if (cur_eb != kagc_reg(vm, KAGC_REG_EB) ||
		   cur_fb != kagc_reg(vm, KAGC_REG_FB)) {
		kagc_reg(vm, KAGC_REG_BB) =
			(kagc_reg(vm, KAGC_REG_FB) & 076000) |
			((kagc_reg(vm, KAGC_REG_EB) & 03400) >> 8);
	}
	kagc_reg(vm, KAGC_REG_EB) &= 03400;
	kagc_reg(vm, KAGC_REG_FB) &= 076000;
	kagc_reg(vm, KAGC_REG_BB) &= 076007;
	kagc_reg(vm, KAGC_REG_L) = (s16)kagc_sign_extend(
		kagc_overflow_corrected(kagc_reg(vm, KAGC_REG_L)));

	if (vm->in_isr) {
		vm->no_rupt = 0;
	} else {
		vm->rupt_lock = 0;
	}
	if (ctx->exec_tc || ctx->tc_trans) {
		vm->no_tc = 0;
	}
	if (!ctx->exec_tc) {
		vm->tc_trap = 0;
	}
	vm->took_bzf = ctx->just_bzf ? 1 : 0;
	vm->took_bzmf = ctx->just_bzmf ? 1 : 0;
}

int kagc_step(struct kagc_vm *vm)
{
	struct kagc_exec_ctx ctx;
	u16 pc;
	u16 insn;
	u16 quarter;
	s16 *where;
	s16 cur_eb;
	s16 cur_fb;
	s16 cur_bb;
	int irq_taken = 0;

	if (kagc_hw_tick(vm)) {
		return 0;
	}

	cur_eb = kagc_reg(vm, KAGC_REG_EB);
	cur_fb = kagc_reg(vm, KAGC_REG_FB);
	cur_bb = kagc_reg(vm, KAGC_REG_BB);

	ctx.accum = kagc_reg(vm, KAGC_REG_A) & 0177777;
	ctx.overflow = kagc_val_overflowed(ctx.accum) != KAGC_P0;
	ctx.keep_extra = 0;
	ctx.exec_tc = 0;
	ctx.tc_trans = 0;
	ctx.just_bzf = 0;
	ctx.just_bzmf = 0;

	pc = (u16)(kagc_reg(vm, KAGC_REG_Z) & 07777);
	where = kagc_mem_find(vm, pc);
	if (vm->sub_insn) {
		insn = (u16)kagc_reg(vm, KAGC_REG_BRUPT);
	} else {
		insn = (u16)kagc_overflow_corrected(kagc_add_sp16(
			kagc_sign_extend(vm->index_val),
			kagc_sign_extend(*where)));
	}
	insn &= 077777;

	ctx.ext_op = insn >> 9;
	if (vm->extra_code) {
		ctx.ext_op |= 0100;
	}
	quarter = insn & ~KAGC_MASK10;
	ctx.addr12 = insn & KAGC_MASK12;
	ctx.addr10 = insn & KAGC_MASK10;
	ctx.addr9 = insn & KAGC_MASK9;

	if ((!vm->in_isr && vm->allow_irq && !vm->extra_code &&
	     !vm->pend_flag && !ctx.overflow &&
	     insn != 3 && insn != 4 && insn != 6) ||
	    ctx.ext_op == 0107) {
		irq_taken = kagc_try_irq(vm, &ctx, pc, insn);
	}

	if (!irq_taken) {
		if (!vm->pend_flag) {
			int mct;

			mct = quarter >> 10;
			mct = vm->extra_code ? kagc_ext_timing[mct] :
					       kagc_insn_timing[mct];
			if (mct) {
				vm->pend_flag = 1;
				vm->pend_delay = (u8)(mct - 1);
				return 0;
			}
		} else {
			vm->pend_flag = 0;
		}

		vm->index_val = KAGC_P0;
		vm->sub_insn = 0;

		vm->next_z = 1 + kagc_reg(vm, KAGC_REG_Z);
		kagc_reg(vm, KAGC_REG_Z) = (s16)vm->next_z;

		if (vm->took_bzf &&
		    !((ctx.ext_op == 000) && (ctx.addr12 == 6))) {
			ctx.tc_trans = 1;
		}

		kagc_exec_insn(vm, &ctx);
	}

	kagc_step_post(vm, &ctx, cur_eb, cur_fb, cur_bb);
	return 0;
}
