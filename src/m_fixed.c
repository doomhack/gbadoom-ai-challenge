//
// Copyright(C) 1993-1996 Id Software, Inc.
// Copyright(C) 2005-2014 Simon Howard
// Copyright(C) 2021-2022 Graham Sanderson
//
// This program is free software; you can redistribute it and/or
// modify it under the terms of the GNU General Public License
// as published by the Free Software Foundation; either version 2
// of the License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// DESCRIPTION:
//	Fixed point implementation.
//



#include "stdlib.h"

#include "doomtype.h"
#include "i_system.h"

#include "m_fixed.h"




// Fixme. __USE_C_FIXED__ or something.

GBA_HOT fixed_t
FixedMul
( fixed_t	a,
  fixed_t	b )
{
#if !PICO_BUILD
    return ((int64_t) a * (int64_t) b) >> FRACBITS;
#else
    return FixedMulInline(a,b);
#endif
}



//
// FixedDiv, C version.
//

#if GBA_DOOM
// 48/32-bit division by shift-and-subtract in ARM code: much faster than libgcc's 64-bit __divdi3.
// The overflow test below guarantees the quotient fits in 31 bits, as vanilla's result does.
GBA_HOT fixed_t FixedDiv(fixed_t a, fixed_t b)
{
    if ((abs(a) >> 14) >= abs(b))
        return (a ^ b) < 0 ? INT_MIN : INT_MAX;
    uint32_t ua = a < 0 ? -(uint32_t)a : (uint32_t)a;
    uint32_t ub = b < 0 ? -(uint32_t)b : (uint32_t)b;
    uint32_t hi = ua >> 16, lo = ua << 16, q = 0;
    if (hi >= ub) // only possible for a == INT_MIN (abs() overflows): keep vanilla's result
        return (fixed_t)(((int64_t)a << FRACBITS) / b);
    // hi < ub here, so 32 steps of (hi:lo) <<= 1 produce the 32-bit quotient
    for (int i = 0; i < 32; i++) {
        uint32_t carry = hi >> 31;
        hi = (hi << 1) | (lo >> 31);
        lo <<= 1;
        q <<= 1;
        if (carry || hi >= ub) {
            hi -= ub;
            q |= 1;
        }
    }
    return (a ^ b) < 0 ? -(fixed_t)q : (fixed_t)q;
}
#else
fixed_t FixedDiv(fixed_t a, fixed_t b)
{
    if ((abs(a) >> 14) >= abs(b))
    {
	return (a^b) < 0 ? INT_MIN : INT_MAX;
    }
    else
    {
	int64_t result;

	result = ((int64_t) a << FRACBITS) / b;

	return (fixed_t) result;
    }
}
#endif

