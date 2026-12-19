#include "m68060.h"

/* Clean-room MC68060 FPU F-Line (0xF2xx) Instruction Decoder */
static fp80_t read_fp_src(m68060_cpu_t *c, int mode, int reg, int fmt) {
    /* fmt: 0=L, 1=S, 2=X, 3=P, 4=W, 5=D, 6=B */
    if (mode == 0) {
        if (fmt == 0) return fp80_from_int32((int32_t)c->d[reg]);
        if (fmt == 1) return fp80_from_f32(c->d[reg]);
        if (fmt == 4) return fp80_from_int32((int32_t)(int16_t)c->d[reg]);
        if (fmt == 6) return fp80_from_int32((int32_t)(int8_t)c->d[reg]);
    }
    uint32_t addr = 0;
    int bsz = (fmt == 0 || fmt == 1) ? 4 : (fmt == 4 ? 2 : (fmt == 6 ? 1 : (fmt == 5 ? 8 : 12)));
    switch (mode) {
        case 2: addr = c->a[reg]; break;
        case 3: addr = c->a[reg]; c->a[reg] += (uint32_t)bsz; break;
        case 4: c->a[reg] -= (uint32_t)bsz; addr = c->a[reg]; break;
        case 5: addr = c->a[reg] + (uint32_t)(int32_t)(int16_t)m68k_fetch16(c); break;
        case 7:
            if (reg == 0) addr = (uint32_t)(int32_t)(int16_t)m68k_fetch16(c);
            else if (reg == 1) addr = m68k_fetch32(c);
            else if (reg == 2) { uint32_t p = c->pc; addr = p + (uint32_t)(int32_t)(int16_t)m68k_fetch16(c); }
            else if (reg == 4) {
                if (fmt == 0 || fmt == 1) {
                    uint32_t v = m68k_fetch32(c);
                    return (fmt == 0) ? fp80_from_int32((int32_t)v) : fp80_from_f32(v);
                }
                if (fmt == 4) return fp80_from_int32((int32_t)(int16_t)m68k_fetch16(c));
                if (fmt == 6) return fp80_from_int32((int32_t)(int8_t)m68k_fetch16(c));
                if (fmt == 5) {
                    uint32_t hi = m68k_fetch32(c), lo = m68k_fetch32(c);
                    return fp80_from_f64(((uint64_t)hi << 32) | lo);
                }
                if (fmt == 2) {
                    fp80_t x;
                    x.exp_sign = (uint16_t)(m68k_fetch32(c) >> 16);
                    uint32_t hi = m68k_fetch32(c), lo = m68k_fetch32(c);
                    x.mant = ((uint64_t)hi << 32) | lo;
                    return x;
                }
            }
            break;
    }
    if (fmt == 0) return fp80_from_int32((int32_t)m68k_read32(c, addr));
    if (fmt == 1) return fp80_from_f32(m68k_read32(c, addr));
    if (fmt == 4) return fp80_from_int32((int32_t)(int16_t)m68k_read16(c, addr));
    if (fmt == 6) return fp80_from_int32((int32_t)(int8_t)m68k_read8(c, addr));
    if (fmt == 5) {
        uint32_t hi = m68k_read32(c, addr), lo = m68k_read32(c, addr + 4);
        return fp80_from_f64(((uint64_t)hi << 32) | lo);
    }
    fp80_t x;
    x.exp_sign = m68k_read16(c, addr);
    uint32_t hi = m68k_read32(c, addr + 4), lo = m68k_read32(c, addr + 8);
    x.mant = ((uint64_t)hi << 32) | lo;
    return x;
}

static void write_fp_dst(m68060_cpu_t *c, int mode, int reg, int fmt, fp80_t v) {
    if (mode == 0) {
        if (fmt == 0) c->d[reg] = (uint32_t)fp80_to_int32(v, 0);
        else if (fmt == 1) c->d[reg] = fp80_to_f32(v);
        else if (fmt == 4) c->d[reg] = (c->d[reg] & ~0xFFFFU) | ((uint16_t)fp80_to_int32(v, 0));
        else if (fmt == 6) c->d[reg] = (c->d[reg] & ~0xFFU) | ((uint8_t)fp80_to_int32(v, 0));
        return;
    }
    int bsz = (fmt == 0 || fmt == 1) ? 4 : (fmt == 4 ? 2 : (fmt == 6 ? 1 : (fmt == 5 ? 8 : 12)));
    uint32_t addr = 0;
    if (mode == 2) addr = c->a[reg];
    else if (mode == 3) { addr = c->a[reg]; c->a[reg] += (uint32_t)bsz; }
    else if (mode == 4) { c->a[reg] -= (uint32_t)bsz; addr = c->a[reg]; }
    else if (mode == 5) addr = c->a[reg] + (uint32_t)(int32_t)(int16_t)m68k_fetch16(c);
    else if (mode == 7 && reg == 1) addr = m68k_fetch32(c);
    else if (mode == 7 && reg == 0) addr = (uint32_t)(int32_t)(int16_t)m68k_fetch16(c);

    if (fmt == 0) m68k_write32(c, addr, (uint32_t)fp80_to_int32(v, 0));
    else if (fmt == 1) m68k_write32(c, addr, fp80_to_f32(v));
    else if (fmt == 4) m68k_write16(c, addr, (uint16_t)fp80_to_int32(v, 0));
    else if (fmt == 6) m68k_write8(c, addr, (uint8_t)fp80_to_int32(v, 0));
    else if (fmt == 5) {
        uint64_t b = fp80_to_f64(v);
        m68k_write32(c, addr, (uint32_t)(b >> 32));
        m68k_write32(c, addr + 4, (uint32_t)b);
    } else {
        m68k_write16(c, addr, v.exp_sign);
        m68k_write16(c, addr + 2, 0);
        m68k_write32(c, addr + 4, (uint32_t)(v.mant >> 32));
        m68k_write32(c, addr + 8, (uint32_t)v.mant);
    }
}

static void fp_set_cc(m68060_cpu_t *c, fp80_t v) {
    c->fpsr &= ~0x0F000000U;
    if (fp80_is_nan(v)) c->fpsr |= (1U << 24);
    else {
        if (fp80_is_neg(v) && !fp80_is_zero(v)) c->fpsr |= (1U << 27);
        if (fp80_is_zero(v)) c->fpsr |= (1U << 26);
        if (fp80_is_inf(v)) c->fpsr |= (1U << 25);
    }
}

static bool fp_test_cc(const m68060_cpu_t *c, int cond) {
    int n = (c->fpsr >> 27) & 1;
    int z = (c->fpsr >> 26) & 1;
    int nan = (c->fpsr >> 24) & 1;
    switch (cond & 0xF) {
        case 0: return false;
        case 1: return z && !nan;         /* EQ */
        case 2: return !nan && !n && !z;  /* OGT */
        case 3: return !nan && (!n || z); /* OGE */
        case 4: return !nan && n && !z;   /* OLT */
        case 5: return !nan && (n || z);  /* OLE */
        case 6: return !nan && !z;        /* OGL */
        case 7: return !nan;              /* OR */
        case 8: return nan;               /* UN */
        case 9: return nan || z;          /* UEQ */
        case 10: return nan || (!n && !z);
        case 11: return nan || !n || z;
        case 12: return nan || n;
        case 13: return nan || n || z;
        case 14: return !z;               /* NE */
        case 15: return true;             /* T */
    }
    return false;
}

void m68060_exec_fline(m68060_cpu_t *c, uint16_t op) {
    int sub  = (op >> 6) & 7;
    int mode = (op >> 3) & 7;
    int reg  = op & 7;
    c->fpiar = c->fault_pc;

    if (sub == 2 || sub == 3) { /* FBcc.W / FBcc.L */
        uint32_t base = c->pc;
        int32_t disp = (sub == 2) ? (int16_t)m68k_fetch16(c) : (int32_t)m68k_fetch32(c);
        if (fp_test_cc(c, op & 0x3F)) c->pc = base + (uint32_t)disp;
        return;
    }
    if (sub == 4) { /* FSAVE */
        uint32_t addr = (mode == 4) ? (c->a[reg] -= 12) : c->a[reg];
        m68k_write32(c, addr, 0x00000000U); /* NULL frame */
        m68k_write32(c, addr + 4, 0);
        m68k_write32(c, addr + 8, 0);
        return;
    }
    if (sub == 5) { /* FRESTORE */
        if (mode == 3) c->a[reg] += 12;
        return;
    }
    if (sub == 1) { /* FScc / FDBcc */
        uint16_t cond = m68k_fetch16(c) & 0x3F;
        if (mode == 1) {
            int16_t disp = (int16_t)m68k_fetch16(c);
            if (!fp_test_cc(c, cond)) {
                uint16_t cnt = (uint16_t)(c->d[reg] - 1);
                c->d[reg] = (c->d[reg] & ~0xFFFFU) | cnt;
                if (cnt != 0xFFFFU) c->pc = c->fault_pc + 4 + (uint32_t)(int32_t)disp;
            }
        } else if (mode == 0) {
            c->d[reg] = (c->d[reg] & ~0xFFU) | (fp_test_cc(c, cond) ? 0xFFU : 0x00U);
        }
        return;
    }
    if (sub != 0) { m68060_raise_exception(c, VEC_LINE_F, c->fault_pc); return; }

    uint16_t cmd = m68k_fetch16(c);
    int ctype = (cmd >> 13) & 7;
    int dst = (cmd >> 7) & 7;
    int fop = cmd & 0x7F;

    if (ctype == 3) { /* FMOVE FPn -> <ea> */
        write_fp_dst(c, mode, reg, (cmd >> 10) & 7, c->fp[dst]);
        return;
    }
    if (ctype == 4 || ctype == 5) { /* FMOVE FPCR/FPSR/FPIAR */
        uint32_t sel = (cmd >> 10) & 7;
        uint32_t val = 0;
        if (ctype == 4) {
            if (mode == 0) val = c->d[reg];
            else if (mode == 7 && reg == 4) val = m68k_fetch32(c);
            else if (mode == 2) val = m68k_read32(c, c->a[reg]);
            if (sel & 4) c->fpcr = val;
            if (sel & 2) c->fpsr = val;
            if (sel & 1) c->fpiar = val;
        } else {
            if (sel & 4) val = c->fpcr;
            else if (sel & 2) val = c->fpsr;
            else val = c->fpiar;
            if (mode == 0) c->d[reg] = val;
            else if (mode == 2) m68k_write32(c, c->a[reg], val);
        }
        return;
    }
    if (ctype == 6 || ctype == 7) { /* FMOVEM FPx */
        uint8_t list = (uint8_t)(cmd & 0xFFU);
        if (ctype == 7) { /* reg -> mem */
            if (mode == 4) {
                for (int i = 0; i < 8; i++) {
                    if (list & (1U << i)) {
                        c->a[reg] -= 12;
                        m68k_write16(c, c->a[reg], c->fp[7 - i].exp_sign);
                        m68k_write16(c, c->a[reg] + 2, 0);
                        m68k_write32(c, c->a[reg] + 4, (uint32_t)(c->fp[7 - i].mant >> 32));
                        m68k_write32(c, c->a[reg] + 8, (uint32_t)c->fp[7 - i].mant);
                    }
                }
            } else {
                uint32_t a = c->a[reg];
                for (int i = 0; i < 8; i++) {
                    if (list & (0x80U >> i)) {
                        m68k_write16(c, a, c->fp[i].exp_sign);
                        m68k_write16(c, a + 2, 0);
                        m68k_write32(c, a + 4, (uint32_t)(c->fp[i].mant >> 32));
                        m68k_write32(c, a + 8, (uint32_t)c->fp[i].mant);
                        a += 12;
                    }
                }
            }
        } else { /* mem -> reg */
            uint32_t a = c->a[reg];
            for (int i = 0; i < 8; i++) {
                if (list & (0x80U >> i)) {
                    c->fp[i].exp_sign = m68k_read16(c, a);
                    uint32_t hi = m68k_read32(c, a + 4), lo = m68k_read32(c, a + 8);
                    c->fp[i].mant = ((uint64_t)hi << 32) | lo;
                    a += 12;
                }
            }
            if (mode == 3) c->a[reg] = a;
        }
        return;
    }

    /* Arithmetic & 060FPSP Transcendentals */
    fp80_t src;
    if (ctype == 0) {
        src = c->fp[(cmd >> 10) & 7];
    } else if (ctype == 2 && ((cmd >> 10) & 7) == 7) { /* FMOVECR */
        src = fp80_const(cmd & 0x7F);
        c->fp[dst] = src;
        fp_set_cc(c, src);
        return;
    } else {
        src = read_fp_src(c, mode, reg, (cmd >> 10) & 7);
    }

    fp80_t res = src;
    switch (fop) {
        case 0x00: case 0x40: case 0x44: res = src; break; /* FMOVE */
        case 0x01: res = fp80_from_int32(fp80_to_int32(src, 0)); break; /* FINT */
        case 0x03: res = fp80_from_int32(fp80_to_int32(src, 1)); break; /* FINTRZ */
        case 0x04: case 0x41: case 0x45: res = fp80_sqrt(src); break;
        case 0x0A: res = fp80_atan(src); break;
        case 0x0E: res = fp80_sin(src); break;
        case 0x0F: res = fp80_tan(src); break;
        case 0x10: res = fp80_exp(src); break;
        case 0x14: res = fp80_log(src); break;
        case 0x15: res = fp80_log10(src); break;
        case 0x18: case 0x58: case 0x5C: res = fp80_abs(src); break;
        case 0x1A: case 0x5A: case 0x5E: res = fp80_neg(src); break;
        case 0x1D: res = fp80_cos(src); break;
        case 0x20: case 0x60: case 0x64: res = fp80_div(c->fp[dst], src); break;
        case 0x22: case 0x62: case 0x66: res = fp80_add(c->fp[dst], src); break;
        case 0x23: case 0x63: case 0x67: res = fp80_mul(c->fp[dst], src); break;
        case 0x28: case 0x68: case 0x6C: res = fp80_sub(c->fp[dst], src); break;
        case 0x38: { /* FCMP */
            int cmp = fp80_cmp(c->fp[dst], src);
            c->fpsr &= ~0x0F000000U;
            if (cmp == 2) c->fpsr |= (1U << 24);
            else if (cmp == 0) c->fpsr |= (1U << 26);
            else if (cmp < 0) c->fpsr |= (1U << 27);
            return;
        }
        case 0x3A: fp_set_cc(c, src); return; /* FTST */
        default: res = src; break;
    }
    c->fp[dst] = res;
    fp_set_cc(c, res);
}
