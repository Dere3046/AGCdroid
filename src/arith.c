// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2026 dere3046
 */

#include "arith.h"
#include "chan.h"

s16 kagc_dabs(s16 val)
{
	if (0 != (040000 & val)) {
		val = 037777 & ~val;
	}
	if (val > 1) {
		val--;
	} else {
		val = KAGC_P0;
	}
	return val;
}

int kagc_odabs(int val)
{
	if (0 != (0100000 & val)) {
		val = 0177777 & ~val;
	}
	if (val > 1) {
		val--;
	} else {
		val = KAGC_P0;
	}
	return val;
}

int kagc_to_cpu(int val)
{
	if (0 != (040000 & val)) {
		return -(037777 & ~val);
	}
	return 037777 & val;
}

int kagc_from_cpu(int val)
{
	if (val < 0) {
		return 077777 & ~(-val);
	}
	return 077777 & val;
}

int kagc_to_cpu2(int val)
{
	if (0 != (02000000000 & val)) {
		return -(01777777777 & ~val);
	}
	return 01777777777 & val;
}

int kagc_from_cpu2(int val)
{
	if (val < 0) {
		return 03777777777 & ~(01777777777 & (-val));
	}
	return 01777777777 & val;
}

s16 kagc_val_overflowed(int val)
{
	switch (val & 0140000) {
	case 0040000:
		return KAGC_P1;
	case 0100000:
		return KAGC_M1;
	default:
		return KAGC_P0;
	}
}

s16 kagc_overflow_corrected(int val)
{
	return (s16)((val & 037777) | ((val >> 1) & 040000));
}

int kagc_sign_extend(s16 word)
{
	return (word & 077777) | ((word << 1) & 0100000);
}

int kagc_sp_to_decent(s16 *lsb_sp)
{
	s16 msb;
	s16 lsb;
	int val;
	int comp;

	msb = lsb_sp[-1];
	lsb = *lsb_sp;
	if (msb == KAGC_P0 || msb == KAGC_M0) {
		val = kagc_sign_extend(lsb);
		if (val & 0100000) {
			val |= ~0177777;
		}
		return 07777777777 & val;
	}
	if ((040000 & lsb) != (040000 & msb)) {
		if (lsb == KAGC_P0 || lsb == KAGC_M0) {
			if (0 == (040000 & msb)) {
				lsb = KAGC_P0;
			} else {
				lsb = KAGC_M0;
			}
		} else {
			comp = 040000 & msb;
			if (comp) {
				msb = 077777 & ~msb;
				lsb = 077777 & ~lsb;
			}
			msb--;
			lsb = (lsb + 040000 + KAGC_P1) & 077777;
			if (comp) {
				msb = 077777 & ~msb;
				lsb = 077777 & ~lsb;
			}
		}
	}
	val = (03777740000 & (msb << 14)) | (037777 & lsb);
	if (02000000000 & val) {
		val |= 04000000000;
	}
	return val;
}

void kagc_decent_to_sp(int decent, s16 *lsb_sp)
{
	int sign;

	sign = decent & 04000000000;
	*lsb_sp = 037777 & decent;
	if (sign) {
		*lsb_sp |= 040000;
	}
	lsb_sp[-1] = kagc_overflow_corrected(0177777 & (decent >> 14));
}

int kagc_add_sp16(int a, int b)
{
	int sum;

	sum = a + b;
	if (sum & 0200000) {
		sum += KAGC_P1;
		sum &= 0177777;
	}
	return sum;
}

s16 kagc_abs_sp(s16 val)
{
	if (040000 & val) {
		return 077777 & ~val;
	}
	return val;
}

s16 kagc_negate_sp(s16 val)
{
	return 077777 & ~val;
}

void kagc_sim_dv(struct kagc_vm *vm, u16 divisor)
{
	u16 dividend_sign;
	u16 divisor_sign;
	u16 rem;
	u16 rem_sign;
	u16 quot_sign;
	u16 quot;
	u16 sum;
	u16 a;
	u16 l;
	int i;

	a = (u16)vm->erasable[0][KAGC_REG_A];
	l = (u16)vm->erasable[0][KAGC_REG_L];
	dividend_sign = a & 0100000;
	if (!dividend_sign) {
		a = (u16)~a;
	}
	if (a == 0177777) {
		dividend_sign = l & 0100000;
	}
	if (dividend_sign) {
		l = (u16)~l;
	}

	l = (u16)kagc_add_sp16(l, 040000);
	if (kagc_val_overflowed(l) != KAGC_P1) {
		a = (u16)kagc_add_sp16(a, 1);
	}
	rem = a;

	divisor_sign = divisor & 0100000;
	if (divisor_sign) {
		divisor = (u16)~divisor;
	}
	quot_sign = l & 0100000;
	quot = quot_sign | ((l & 037777) << 1) | (quot_sign >> 15);

	for (i = 0; i < 14; i++) {
		quot <<= 1;
		rem_sign = rem & 0100000;
		rem = rem_sign | ((rem & 037777) << 1);
		if ((quot & 0100000) == 0) {
			rem |= rem_sign >> 15;
		}
		sum = (u16)kagc_add_sp16(rem, divisor);
		if (sum & 0100000) {
			quot |= 1;
			rem = sum;
		}
	}
	a = quot_sign | (quot & 077777);

	vm->erasable[0][KAGC_REG_A] =
		(s16)((dividend_sign != divisor_sign) ? (u16)~a : a);
	vm->erasable[0][KAGC_REG_L] =
		(s16)((dividend_sign) ? rem : (u16)~rem);
}

int kagc_cnt_pinc(s16 *cnt)
{
	s16 i;
	int overflow;

	i = *cnt;
	if (i == 037777) {
		overflow = 1;
		i = KAGC_P0;
	} else {
		overflow = 0;
		i = (i + 1) & 077777;
		if (i == KAGC_P0) {
			i++;
		}
	}
	*cnt = i;
	return overflow;
}

int kagc_cnt_minc(s16 *cnt)
{
	s16 i;
	int overflow;

	i = *cnt;
	if (i == (s16)040000) {
		overflow = 1;
		i = KAGC_M0;
	} else {
		overflow = 0;
		i = (i - 1) & 077777;
		if (i == KAGC_M0) {
			i--;
		}
	}
	*cnt = i;
	return overflow;
}

int kagc_cnt_pcdu(s16 *cnt)
{
	s16 i;
	int overflow = 0;

	i = *cnt;
	if (i == (s16)077777) {
		overflow = 1;
	}
	i++;
	i &= 077777;
	*cnt = i;
	return overflow;
}

int kagc_cnt_mcdu(s16 *cnt)
{
	s16 i;
	int overflow = 0;

	i = *cnt;
	if (i == 0) {
		overflow = 1;
	}
	i--;
	i &= 077777;
	*cnt = i;
	return overflow;
}

int kagc_cnt_dinc(struct kagc_vm *vm, int cnt_num, s16 *cnt)
{
	int ret = 0;
	s16 i;

	i = *cnt;
	if (i == KAGC_P0 || i == KAGC_M0) {
		if (cnt_num != 0) {
			kagc_chan_output(vm, 0x80 | cnt_num, 017);
		}
		ret = 1;
	} else if (040000 & i) {
		i = kagc_add_sp16(kagc_sign_extend(i),
				  kagc_sign_extend(KAGC_P1)) & 077777;
		if (cnt_num != 0) {
			kagc_chan_output(vm, 0x80 | cnt_num, 016);
		}
	} else {
		i = kagc_add_sp16(kagc_sign_extend(i),
				  kagc_sign_extend(KAGC_M1)) & 077777;
		if (cnt_num != 0) {
			kagc_chan_output(vm, 0x80 | cnt_num, 015);
		}
	}
	*cnt = i;
	return ret;
}

int kagc_cnt_shinc(s16 *cnt)
{
	s16 i;
	int overflow = 0;

	i = *cnt;
	if (020000 & i) {
		overflow = 1;
	}
	i = (i << 1) & 037777;
	*cnt = i;
	return overflow;
}

int kagc_cnt_shanc(s16 *cnt)
{
	s16 i;
	int overflow = 0;

	i = *cnt;
	if (020000 & i) {
		overflow = 1;
	}
	i = ((i << 1) + 1) & 037777;
	*cnt = i;
	return overflow;
}
