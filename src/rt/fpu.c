/* fpu.c - the x87 coprocessor of the recompiled programs: the parts that are not inline in recomp.h. */
#include <math.h>
#include <string.h>

#include "rt.h"

double rt_f80_load(uint32_t a)
{
    uint64_t mant = (uint64_t)RD32(a) | ((uint64_t)RD32(a + 4u) << 32);
    uint16_t se = RD16(a + 8u);
    int exp = se & 0x7FFF;
    double v;
    if (exp == 0 && mant == 0) {
        v = 0.0;
    } else if (exp == 0x7FFF) {
        v = (mant << 1) ? NAN : INFINITY;
    } else {
        v = ldexp((double)mant, exp - 16383 - 63);
    }
    return (se & 0x8000) ? -v : v;
}

void rt_f80_store(uint32_t a, double v)
{
    uint64_t mant = 0;
    uint16_t se = 0;
    if (signbit(v)) {
        se = 0x8000;
        v = -v;
    }
    if (isnan(v)) {
        se |= 0x7FFF;
        mant = 0xC000000000000000ull;
    } else if (isinf(v)) {
        se |= 0x7FFF;
        mant = 0x8000000000000000ull;
    } else if (v != 0.0) {
        int e;
        double m = frexp(v, &e); /* v = m * 2^e, 0.5 <= m < 1 */
        mant = (uint64_t)ldexp(m, 64);
        se |= (uint16_t)(e - 1 + 16383);
    }
    WR32(a, (uint32_t)mant);
    WR32(a + 4u, (uint32_t)(mant >> 32));
    WR16(a + 8u, se);
}

void rt_fcom(double a, double b)
{
    R.fsw &= (uint16_t)~0x4500u;
    if (isnan(a) || isnan(b)) R.fsw |= 0x4500u;
    else if (a < b) R.fsw |= 0x0100u;
    else if (a == b) R.fsw |= 0x4000u;
}

void rt_fxam(void)
{
    double v = FST(0);
    R.fsw &= (uint16_t)~0x4700u;
    if (signbit(v)) R.fsw |= 0x0200u;
    if (isnan(v)) R.fsw |= 0x0100u;
    else if (isinf(v)) R.fsw |= 0x0500u;
    else if (v == 0.0) R.fsw |= 0x4000u;
    else R.fsw |= 0x0400u;
}

double rt_fround(double v)
{
    switch ((R.fcw >> 10) & 3) {
    case 0: {
        /* to nearest, ties to even */
        double f = floor(v), d = v - f;
        if (d > 0.5) return f + 1.0;
        if (d < 0.5) return f;
        return fmod(f, 2.0) == 0.0 ? f : f + 1.0;
    }
    case 1: return floor(v);
    case 2: return ceil(v);
    default: return trunc(v);
    }
}

void rt_fist(uint32_t a, int size, double v)
{
    double r = rt_fround(v);
    if (size == 2) {
        WR16(a, (isnan(r) || r < -32768.0 || r > 32767.0) ? 0x8000u : (uint16_t)(int16_t)r);
    } else if (size == 4) {
        WR32(a, (isnan(r) || r < -2147483648.0 || r > 2147483647.0) ? 0x80000000u : (uint32_t)(int32_t)r);
    } else {
        uint64_t u = (isnan(r) || r < -9223372036854775808.0 || r >= 9223372036854775808.0)
                         ? 0x8000000000000000ull : (uint64_t)(int64_t)r;
        WR32(a, (uint32_t)u);
        WR32(a + 4u, (uint32_t)(u >> 32));
    }
}

void rt_fninit(void)
{
    R.fcw = 0x037F;
    R.fsw = 0;
    R.ftop = 0;
    memset(R.fst, 0, sizeof R.fst);
}

/* the 28-byte environment of the 32-bit protected-mode format: control, status, tag words, then the
 * instruction and operand pointers (kept zero) */
void rt_fnstenv(uint32_t a)
{
    int i;
    for (i = 0; i < 28; i += 4) WR32(a + (uint32_t)i, 0);
    WR32(a, 0xFFFF0000u | R.fcw);
    WR32(a + 4u, 0xFFFF0000u | RT_FSW());
    WR32(a + 8u, 0xFFFF0000u); /* every register tagged valid */
}

void rt_fldenv(uint32_t a)
{
    uint16_t sw = RD16(a + 4u);
    R.fcw = RD16(a);
    R.fsw = sw;
    R.ftop = (sw >> 11) & 7u;
}

void rt_fnsave(uint32_t a)
{
    int i;
    rt_fnstenv(a);
    for (i = 0; i < 8; i++) rt_f80_store(a + 28u + (uint32_t)i * 10u, FST(i));
    rt_fninit();
}

void rt_frstor(uint32_t a)
{
    int i;
    rt_fldenv(a);
    for (i = 0; i < 8; i++) FST(i) = rt_f80_load(a + 28u + (uint32_t)i * 10u);
}
