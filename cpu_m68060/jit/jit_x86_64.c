#include "m68060.h"

/* Clean-room Motorola MC68060 -> x86_64 Dynamic Recompiler (JIT Fast-Path)
 * Freestanding-safe (zero libc calls, zero SSE/x87), supports System V AMD64,
 * Windows x64, and bare-metal UEFI x86_64 microkernel arenas. */

#if defined(__x86_64__) || defined(_M_X64)

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#define JIT_ABI_WIN64 1
#elif defined(__STDC_HOSTED__) && (__STDC_HOSTED__ == 1) && (defined(__unix__) || defined(__APPLE__))
#include <sys/mman.h>
#ifndef MAP_ANONYMOUS
#define MAP_ANONYMOUS MAP_ANON
#endif
#define JIT_ABI_SYSV 1
#define JIT_USE_MMAP 1
#else
#define JIT_ABI_SYSV 1
#endif

#if defined(_MSC_VER) && !defined(__clang__)
static_assert(sizeof(m68k_atc_entry_t) == 24, "m68k_atc_entry_t must be 24 bytes");
#else
_Static_assert(sizeof(m68k_atc_entry_t) == 24, "m68k_atc_entry_t must be 24 bytes");
#endif

#define JIT_CACHE_SETS    8192U
#define JIT_CACHE_WAYS    4U
#define JIT_CACHE_SLOTS   (JIT_CACHE_SETS * JIT_CACHE_WAYS) /* 32768 */
#define JIT_NONE          0xFFFFU
#define JIT_MAX_PAGES     65536U  /* 256 MiB physical range @ 4 KiB */
#define JIT_MAX_INSNS     64U
#define JIT_MAX_BAILS     256U
#define JIT_CODE_CAP_BIG  (16U * 1024U * 1024U)
#define JIT_CODE_CAP_MED  (4U * 1024U * 1024U)
#define JIT_CODE_CAP_SML  (1U * 1024U * 1024U)
#define JIT_CODE_HEADROOM 16384U
#define JIT_LOOP_BUDGET   16384ULL

typedef uint64_t (*jit_block_fn_t)(m68060_cpu_t *cpu, uint64_t max_insns);

typedef struct {
    uint32_t       va_pc;
    uint32_t       pa_pc;
    uint32_t       pa_min;
    uint32_t       pa_end;
    uint16_t       insn_count;
    uint8_t        is_super;
    uint8_t        valid;
    jit_block_fn_t fn;
} jit_slot_t;

typedef struct {
    uint32_t patch_off;   /* offset of rel32 inside code buffer */
    uint32_t cur_va;      /* faulting/bailing instruction VA */
    uint16_t insns_done;  /* instructions completed strictly prior */
} jit_bail_t;

struct m68k_jit {
    uint8_t         *arena_base;
    size_t           arena_size;
    uint8_t         *code_buf;
    size_t           code_cap;
    size_t           code_pos;
    bool             owned_by_os;
    uint32_t         hot_thresh; /* default 1 so unit tests JIT immediately */
    m68k_jit_stats_t stats;
    jit_slot_t       slots[JIT_CACHE_SETS][JIT_CACHE_WAYS];
    uint8_t          way_rr[JIT_CACHE_SETS];
    uint8_t          hot_cnt[JIT_CACHE_SETS];
    uint16_t         page_head[JIT_MAX_PAGES];
    uint16_t         slot_next[JIT_CACHE_SLOTS];
    uint16_t         slot_prev[JIT_CACHE_SLOTS];
    uint8_t          code_page_bitmap[JIT_MAX_PAGES / 8U];
    jit_bail_t       bails[JIT_MAX_BAILS];
    uint8_t          tmp_code[JIT_CODE_HEADROOM];
};

static void jit_zero(void *dst, size_t n) {
    uint8_t *p = (uint8_t *)dst;
    for (size_t i = 0; i < n; i++) p[i] = 0;
}

static void jit_fill_ff(void *dst, size_t n) {
    uint8_t *p = (uint8_t *)dst;
    for (size_t i = 0; i < n; i++) p[i] = 0xFFU;
}

static size_t align_4k(size_t v) {
    return (v + 4095U) & ~(size_t)4095U;
}

static inline uint32_t jit_hash(uint32_t va_pc, uint32_t pa_pc, uint8_t is_super) {
    uint32_t h = ((va_pc >> 1) * 2654435761U) ^
                 ((pa_pc >> 1) * 2246822519U) ^
                 (is_super ? 0x9E3779B9U : 0U);
    return (h ^ (h >> 13)) & (JIT_CACHE_SETS - 1U);
}

static inline uint32_t rd_be16(const uint8_t *p) {
    return ((uint32_t)p[0] << 8) | (uint32_t)p[1];
}

static inline uint32_t rd_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8)  |  (uint32_t)p[3];
}

static inline uint32_t off_d(int r) {
    return (uint32_t)(offsetof(m68060_cpu_t, d) + (size_t)r * 4U);
}

static inline uint32_t off_a(int r) {
    return (uint32_t)(offsetof(m68060_cpu_t, a) + (size_t)r * 4U);
}

#define OFF_PC       ((uint32_t)offsetof(m68060_cpu_t, pc))
#define OFF_SR       ((uint32_t)offsetof(m68060_cpu_t, sr))
#define OFF_ATC_TAG  ((uint32_t)offsetof(m68k_atc_entry_t, va_tag))
#define OFF_ATC_PTR  ((uint32_t)offsetof(m68k_atc_entry_t, host_ptr))
#define OFF_ATC_FLG  ((uint32_t)offsetof(m68k_atc_entry_t, flags))

/* x86_64 registers */
enum {
    XR_RAX = 0, XR_RCX = 1, XR_RDX = 2, XR_RBX = 3,
    XR_RSP = 4, XR_RBP = 5, XR_RSI = 6, XR_RDI = 7,
    XR_R8  = 8, XR_R9  = 9, XR_R10 = 10, XR_R11 = 11,
    XR_R12 = 12, XR_R13 = 13, XR_R14 = 14, XR_R15 = 15
};

/* Code buffer emitter */
typedef struct {
    uint8_t   *buf;
    size_t     cap;
    size_t     pos;
    bool       overflow;
    jit_bail_t *bails;
    uint32_t   bail_count;
    uint32_t   cur_va;
    uint16_t   insns_done;
} emit_t;

static inline void em8(emit_t *e, uint8_t v) {
    if (e->pos < e->cap) e->buf[e->pos++] = v;
    else e->overflow = true;
}

static inline void em32(emit_t *e, uint32_t v) {
    em8(e, (uint8_t)(v & 0xFFU));
    em8(e, (uint8_t)((v >> 8) & 0xFFU));
    em8(e, (uint8_t)((v >> 16) & 0xFFU));
    em8(e, (uint8_t)((v >> 24) & 0xFFU));
}

static inline void patch_rel32(emit_t *e, uint32_t patch_off, uint32_t target_off) {
    if ((size_t)patch_off + 4U > e->cap) return;
    int32_t rel = (int32_t)((int64_t)target_off - (int64_t)(patch_off + 4U));
    uint32_t u = (uint32_t)rel;
    e->buf[patch_off + 0] = (uint8_t)(u & 0xFFU);
    e->buf[patch_off + 1] = (uint8_t)((u >> 8) & 0xFFU);
    e->buf[patch_off + 2] = (uint8_t)((u >> 16) & 0xFFU);
    e->buf[patch_off + 3] = (uint8_t)((u >> 24) & 0xFFU);
}

static inline void em_rex(emit_t *e, int w, int r, int x, int b) {
    uint8_t rex = (uint8_t)(0x40U | (w ? 8U : 0U) | ((r & 8) ? 4U : 0U) |
                            ((x & 8) ? 2U : 0U) | ((b & 8) ? 1U : 0U));
    if (rex != 0x40U) em8(e, rex);
}

/* Only use base regs RBX/R10/R11/R14/R15 so (base & 7) is never 4 or 5 */
static void em_modrm_mem(emit_t *e, int reg, int base, int32_t disp) {
    int rm = base & 7;
    int rg = reg & 7;
    if (disp == 0) {
        em8(e, (uint8_t)((rg << 3) | rm));
    } else if (disp >= -128 && disp <= 127) {
        em8(e, (uint8_t)(0x40U | (rg << 3) | rm));
        em8(e, (uint8_t)(int8_t)disp);
    } else {
        em8(e, (uint8_t)(0x80U | (rg << 3) | rm));
        em32(e, (uint32_t)disp);
    }
}

static inline void em_push(emit_t *e, int r) {
    if (r >= 8) em8(e, 0x41);
    em8(e, (uint8_t)(0x50 + (r & 7)));
}

static inline void em_pop(emit_t *e, int r) {
    if (r >= 8) em8(e, 0x41);
    em8(e, (uint8_t)(0x58 + (r & 7)));
}

static void em_mov_rr64(emit_t *e, int dst, int src) {
    em_rex(e, 1, src, 0, dst);
    em8(e, 0x89);
    em8(e, (uint8_t)(0xC0 | ((src & 7) << 3) | (dst & 7)));
}

static void em_mov_rr32(emit_t *e, int dst, int src) {
    em_rex(e, 0, src, 0, dst);
    em8(e, 0x89);
    em8(e, (uint8_t)(0xC0 | ((src & 7) << 3) | (dst & 7)));
}

static void em_mov_r32_imm(emit_t *e, int dst, uint32_t imm) {
    if (imm == 0) {
        em_rex(e, 0, dst, 0, dst);
        em8(e, 0x31);
        em8(e, (uint8_t)(0xC0 | ((dst & 7) << 3) | (dst & 7)));
        return;
    }
    em_rex(e, 0, 0, 0, dst);
    em8(e, (uint8_t)(0xB8 + (dst & 7)));
    em32(e, imm);
}

static void em_load_mem(emit_t *e, int dst, int base, int32_t disp, int sz) {
    if (sz == 1) {
        em_rex(e, 0, dst, 0, base);
        em8(e, 0x0F); em8(e, 0xB6);
        em_modrm_mem(e, dst, base, disp);
    } else if (sz == 2) {
        em_rex(e, 0, dst, 0, base);
        em8(e, 0x0F); em8(e, 0xB7);
        em_modrm_mem(e, dst, base, disp);
    } else if (sz == 4) {
        em_rex(e, 0, dst, 0, base);
        em8(e, 0x8B);
        em_modrm_mem(e, dst, base, disp);
    } else {
        em_rex(e, 1, dst, 0, base);
        em8(e, 0x8B);
        em_modrm_mem(e, dst, base, disp);
    }
}

static void em_load_mem_s(emit_t *e, int dst, int base, int32_t disp, int sz) {
    if (sz == 1) {
        em_rex(e, 0, dst, 0, base);
        em8(e, 0x0F); em8(e, 0xBE);
        em_modrm_mem(e, dst, base, disp);
    } else if (sz == 2) {
        em_rex(e, 0, dst, 0, base);
        em8(e, 0x0F); em8(e, 0xBF);
        em_modrm_mem(e, dst, base, disp);
    } else {
        em_load_mem(e, dst, base, disp, 4);
    }
}

static void em_store_mem(emit_t *e, int base, int32_t disp, int src, int sz) {
    if (sz == 1) {
        if (src >= 4 || base >= 8) em_rex(e, 0, src, 0, base);
        em8(e, 0x88);
        em_modrm_mem(e, src, base, disp);
    } else if (sz == 2) {
        em8(e, 0x66);
        em_rex(e, 0, src, 0, base);
        em8(e, 0x89);
        em_modrm_mem(e, src, base, disp);
    } else {
        em_rex(e, 0, src, 0, base);
        em8(e, 0x89);
        em_modrm_mem(e, src, base, disp);
    }
}

static void em_store_mem_imm32(emit_t *e, int base, int32_t disp, uint32_t imm) {
    em_rex(e, 0, 0, 0, base);
    em8(e, 0xC7);
    em_modrm_mem(e, 0, base, disp);
    em32(e, imm);
}

static void em_lea_base_disp(emit_t *e, int dst, int base, int32_t disp) {
    em_rex(e, 1, dst, 0, base);
    em8(e, 0x8D);
    em_modrm_mem(e, dst, base, disp);
}

static uint32_t em_jcc_rel32(emit_t *e, uint8_t cc2) {
    em8(e, 0x0F); em8(e, cc2);
    uint32_t p = (uint32_t)e->pos;
    em32(e, 0);
    return p;
}

static uint32_t em_jmp_rel32(emit_t *e) {
    em8(e, 0xE9);
    uint32_t p = (uint32_t)e->pos;
    em32(e, 0);
    return p;
}

static bool em_add_bail(emit_t *e, uint32_t patch_off) {
    if (e->bail_count >= JIT_MAX_BAILS) {
        e->overflow = true;
        return false;
    }
    e->bails[e->bail_count].patch_off = patch_off;
    e->bails[e->bail_count].cur_va = e->cur_va;
    e->bails[e->bail_count].insns_done = e->insns_done;
    e->bail_count++;
    return true;
}

/* Inline x86_64 ATC fast-path lookup.
 * Input: guest VA in EAX. Clobbers: EAX, R8, R9, R10, R11. Preserves: ECX, EDX.
 * Output: host RAM pointer in R10. Bails out cleanly before commit on miss/COW/MMIO/JIT_CODE. */
static void em_atc_lookup(emit_t *e, int sz, bool is_write, uint8_t is_super) {
    /* mov r8d, eax */
    em8(e, 0x41); em8(e, 0x89); em8(e, 0xC0);
    /* mov r9d, eax; and r9d, 0xFFF */
    em8(e, 0x41); em8(e, 0x89); em8(e, 0xC1);
    em8(e, 0x41); em8(e, 0x81); em8(e, 0xE1); em32(e, 0x00000FFFU);
    /* cross-page split check */
    if (sz > 1) {
        /* cmp r9d, (4096 - sz); ja bail */
        em8(e, 0x41); em8(e, 0x81); em8(e, 0xF9); em32(e, (uint32_t)(4096 - sz));
        em_add_bail(e, em_jcc_rel32(e, 0x87));
    }
    /* mov r10d, r8d; and r10d, 0xFFFFF000 */
    em8(e, 0x45); em8(e, 0x89); em8(e, 0xC2);
    em8(e, 0x41); em8(e, 0x81); em8(e, 0xE2); em32(e, 0xFFFFF000U);
    /* mov r11d, r8d; shr r11d, 12; and r11d, 0xFFF */
    em8(e, 0x45); em8(e, 0x89); em8(e, 0xC3);
    em8(e, 0x41); em8(e, 0xC1); em8(e, 0xEB); em8(e, 12);
    em8(e, 0x41); em8(e, 0x81); em8(e, 0xE3); em32(e, 0x00000FFFU);
    /* r11 = &atc[sup][idx] (entry size == 24 = 3 * 8) */
    em8(e, 0x4F); em8(e, 0x8D); em8(e, 0x1C); em8(e, 0x5B); /* lea r11, [r11 + r11*2] */
    em8(e, 0x49); em8(e, 0xC1); em8(e, 0xE3); em8(e, 3);    /* shl r11, 3 */
    em8(e, 0x4D); em8(e, 0x01); em8(e, is_write ? 0xFB : 0xF3); /* add r11, r15/r14 */

    /* flags check */
    uint8_t mask = (uint8_t)(ATC_VALID | ATC_MMIO | (is_super ? 0U : ATC_SUPERV) |
                             (is_write ? (ATC_WP | ATC_JIT_CODE) : 0U));
    em_load_mem(e, XR_RAX, XR_R11, (int32_t)OFF_ATC_FLG, 1);
    em8(e, 0x24); em8(e, mask);            /* and al, mask */
    em8(e, 0x3C); em8(e, (uint8_t)ATC_VALID); /* cmp al, ATC_VALID */
    em_add_bail(e, em_jcc_rel32(e, 0x85)); /* jne bail */

    /* va_tag check: cmp dword ptr [r11 + OFF_ATC_TAG], r10d */
    em8(e, 0x45); em8(e, 0x39); em_modrm_mem(e, XR_R10, XR_R11, (int32_t)OFF_ATC_TAG);
    em_add_bail(e, em_jcc_rel32(e, 0x85)); /* jne bail */

    /* host_ptr != NULL */
    em_load_mem(e, XR_R10, XR_R11, (int32_t)OFF_ATC_PTR, 8);
    em8(e, 0x4D); em8(e, 0x85); em8(e, 0xD2); /* test r10, r10 */
    em_add_bail(e, em_jcc_rel32(e, 0x84));    /* jz bail */

    /* add r10, r9 */
    em8(e, 0x4D); em8(e, 0x01); em8(e, 0xCA);
}

/* Load big-endian [r10] into dst (RAX/RCX), zero-extended */
static void em_be_read_r10(emit_t *e, int dst, int sz) {
    em_load_mem(e, dst, XR_R10, 0, sz);
    if (sz == 2) {
        /* rol dst16, 8 */
        em8(e, 0x66);
        em_rex(e, 0, 0, 0, dst);
        em8(e, 0xC1); em8(e, (uint8_t)(0xC0 | (dst & 7))); em8(e, 8);
    } else if (sz == 4) {
        /* bswap dst32 */
        em_rex(e, 0, 0, 0, dst);
        em8(e, 0x0F); em8(e, (uint8_t)(0xC8 + (dst & 7)));
    }
}

/* Store big-endian ECX into [r10] (clobbers ECX for sz=2/4) */
static void em_be_write_r10_ecx(emit_t *e, int sz) {
    if (sz == 2) {
        em8(e, 0x66); em8(e, 0xC1); em8(e, 0xC1); em8(e, 8); /* rol cx, 8 */
    } else if (sz == 4) {
        em8(e, 0x0F); em8(e, 0xC9); /* bswap ecx */
    }
    em_store_mem(e, XR_R10, 0, XR_RCX, sz);
}

/* Update cpu->sr from live x86 CF/OF/ZF/SF. Clobbers RAX/RCX/RDX/R8/R9. */
static void em_ccr_from_flags(emit_t *e, bool set_x, bool keep_v_zero) {
    em8(e, 0x0F); em8(e, 0x92); em8(e, 0xC0);             /* setc al */
    if (!keep_v_zero) {
        em8(e, 0x0F); em8(e, 0x90); em8(e, 0xC1);         /* seto cl */
    }
    em8(e, 0x0F); em8(e, 0x94); em8(e, 0xC2);             /* setz dl */
    em8(e, 0x41); em8(e, 0x0F); em8(e, 0x98); em8(e, 0xC0); /* sets r8b */

    em8(e, 0x0F); em8(e, 0xB6); em8(e, 0xC0);             /* movzx eax, al */
    if (!keep_v_zero) {
        em8(e, 0x0F); em8(e, 0xB6); em8(e, 0xC9);         /* movzx ecx, cl */
    }
    em8(e, 0x0F); em8(e, 0xB6); em8(e, 0xD2);             /* movzx edx, dl */
    em8(e, 0x45); em8(e, 0x0F); em8(e, 0xB6); em8(e, 0xC0); /* movzx r8d, r8b */

    if (set_x) {
        em_mov_rr32(e, XR_R9, XR_RAX);                    /* mov r9d, eax */
        em8(e, 0x41); em8(e, 0xC1); em8(e, 0xE1); em8(e, 4); /* shl r9d, 4 (X) */
        em8(e, 0x44); em8(e, 0x09); em8(e, 0xC8);         /* or eax, r9d */
    }
    if (!keep_v_zero) {
        em8(e, 0xC1); em8(e, 0xE1); em8(e, 1);            /* shl ecx, 1 (V) */
        em8(e, 0x09); em8(e, 0xC8);                       /* or eax, ecx */
    }
    em8(e, 0xC1); em8(e, 0xE2); em8(e, 2);                /* shl edx, 2 (Z) */
    em8(e, 0x09); em8(e, 0xD0);                           /* or eax, edx */
    em8(e, 0x41); em8(e, 0xC1); em8(e, 0xE0); em8(e, 3);  /* shl r8d, 3 (N) */
    em8(e, 0x44); em8(e, 0x09); em8(e, 0xC0);             /* or eax, r8d */

    em_load_mem(e, XR_RCX, XR_RBX, (int32_t)OFF_SR, 2);
    em8(e, 0x81); em8(e, 0xE1); em32(e, set_x ? 0xFFE0U : 0xFFF0U);
    em8(e, 0x09); em8(e, 0xC1);                           /* or ecx, eax */
    em_store_mem(e, XR_RBX, (int32_t)OFF_SR, XR_RCX, 2);
}

/* Set N,Z from EAX (size sz), clear V,C, preserve X. Clobbers RAX, RCX, RDX. */
static void em_ccr_nz(emit_t *e, int sz) {
    if (sz == 1) { em8(e, 0x84); em8(e, 0xC0); }             /* test al, al */
    else if (sz == 2) { em8(e, 0x66); em8(e, 0x85); em8(e, 0xC0); } /* test ax, ax */
    else { em8(e, 0x85); em8(e, 0xC0); }                     /* test eax, eax */

    em8(e, 0x0F); em8(e, 0x94); em8(e, 0xC2);                /* setz dl */
    em8(e, 0x0F); em8(e, 0x98); em8(e, 0xC0);                /* sets al */
    em8(e, 0x0F); em8(e, 0xB6); em8(e, 0xD2);                /* movzx edx, dl */
    em8(e, 0x0F); em8(e, 0xB6); em8(e, 0xC0);                /* movzx eax, al */
    em8(e, 0xC1); em8(e, 0xE2); em8(e, 2);                   /* shl edx, 2 (Z) */
    em8(e, 0xC1); em8(e, 0xE0); em8(e, 3);                   /* shl eax, 3 (N) */
    em8(e, 0x09); em8(e, 0xD0);                              /* or eax, edx */
    em_load_mem(e, XR_RCX, XR_RBX, (int32_t)OFF_SR, 2);
    em8(e, 0x81); em8(e, 0xE1); em32(e, 0xFFF0U);            /* keep X and upper SR */
    em8(e, 0x09); em8(e, 0xC1);                              /* or ecx, eax */
    em_store_mem(e, XR_RBX, (int32_t)OFF_SR, XR_RCX, 2);
}

static void em_ccr_clr_z(emit_t *e) {
    em_load_mem(e, XR_RCX, XR_RBX, (int32_t)OFF_SR, 2);
    em8(e, 0x81); em8(e, 0xE1); em32(e, 0xFFF0U);
    em8(e, 0x83); em8(e, 0xC9); em8(e, (uint8_t)M68K_SR_Z);
    em_store_mem(e, XR_RBX, (int32_t)OFF_SR, XR_RCX, 2);
}

/* Add/sub immediate to EAX/AX/AL (op: 0=add, 5=sub, 7=cmp) */
static void em_alu_rr(emit_t *e, int alu_op, int sz, int dst, int src) {
    /* alu_op: 0=add, 1=or, 4=and, 5=sub, 6=xor, 7=cmp */
    static const uint8_t opc32[8] = { 0x01, 0x09, 0x11, 0x19, 0x21, 0x29, 0x31, 0x39 };
    uint8_t op = opc32[alu_op & 7];
    if (sz == 1) {
        if (dst >= 4 || src >= 4) em_rex(e, 0, src, 0, dst);
        em8(e, (uint8_t)(op - 1));
    } else if (sz == 2) {
        em8(e, 0x66);
        em_rex(e, 0, src, 0, dst);
        em8(e, op);
    } else {
        em_rex(e, 0, src, 0, dst);
        em8(e, op);
    }
    em8(e, (uint8_t)(0xC0 | ((src & 7) << 3) | (dst & 7)));
}

static void em_neg_r(emit_t *e, int sz, int r) {
    if (sz == 1) {
        if (r >= 4) em_rex(e, 0, 0, 0, r);
        em8(e, 0xF6);
    } else if (sz == 2) {
        em8(e, 0x66);
        em_rex(e, 0, 0, 0, r);
        em8(e, 0xF7);
    } else {
        em_rex(e, 0, 0, 0, r);
        em8(e, 0xF7);
    }
    em8(e, (uint8_t)(0xD8 | (r & 7)));
}

static void em_not_r(emit_t *e, int sz, int r) {
    if (sz == 1) {
        if (r >= 4) em_rex(e, 0, 0, 0, r);
        em8(e, 0xF6);
    } else if (sz == 2) {
        em8(e, 0x66);
        em_rex(e, 0, 0, 0, r);
        em8(e, 0xF7);
    } else {
        em_rex(e, 0, 0, 0, r);
        em8(e, 0xF7);
    }
    em8(e, (uint8_t)(0xD0 | (r & 7)));
}

static void em_add_r32_imm(emit_t *e, int r, int32_t imm) {
    if (imm == 0) return;
    em_rex(e, 0, 0, 0, r);
    if (imm >= -128 && imm <= 127) {
        em8(e, 0x83); em8(e, (uint8_t)(0xC0 | (r & 7))); em8(e, (uint8_t)(int8_t)imm);
    } else {
        em8(e, 0x81); em8(e, (uint8_t)(0xC0 | (r & 7))); em32(e, (uint32_t)imm);
    }
}

/* Instruction decoder state inside a single 4 KiB page */
typedef struct {
    const uint8_t *page_ptr;
    uint32_t       page_va;
    uint32_t       cur_va;
} dec_t;

static bool dec_fetch16(dec_t *d, uint16_t *out) {
    if ((d->cur_va & 0xFFFFF000U) != d->page_va) return false;
    uint32_t off = d->cur_va - d->page_va;
    if (off > 4094U) return false;
    *out = (uint16_t)rd_be16(d->page_ptr + off);
    d->cur_va += 2;
    return true;
}

static bool dec_fetch32(dec_t *d, uint32_t *out) {
    if ((d->cur_va & 0xFFFFF000U) != d->page_va) return false;
    uint32_t off = d->cur_va - d->page_va;
    if (off > 4092U) return false;
    *out = rd_be32(d->page_ptr + off);
    d->cur_va += 4;
    return true;
}

typedef struct {
    int      kind;    /* 0=Dn, 1=An, 2=Mem, 3=Imm */
    int      mode;
    int      reg;
    int      sz;
    int32_t  disp;    /* d16 or abs.W/L or PC-rel resolved target */
    uint32_t imm;
    uint32_t abs_va;  /* valid if is_abs */
    bool     is_abs;
    bool     has_idx;
    bool     idx_is_a;
    bool     idx_is_long;
    int      idx_reg;
    int      idx_scale;
    int32_t  idx_disp;
    uint32_t pc_base; /* for mode 7/3 */
    bool     pc_rel;
} jea_t;

static bool dec_ea(dec_t *d, int mode, int reg, int sz, bool allow_write_only, jea_t *ea) {
    (void)allow_write_only;
    jit_zero(ea, sizeof(*ea));
    ea->mode = mode;
    ea->reg = reg;
    ea->sz = sz;
    switch (mode) {
        case 0: ea->kind = 0; return true;
        case 1: ea->kind = 1; return true;
        case 2:
        case 3:
        case 4: ea->kind = 2; return true;
        case 5: {
            uint16_t w;
            if (!dec_fetch16(d, &w)) return false;
            ea->kind = 2;
            ea->disp = (int32_t)(int16_t)w;
            return true;
        }
        case 6: {
            uint16_t ext;
            if (!dec_fetch16(d, &ext)) return false;
            if (ext & 0x0100U) return false; /* brief extension word only */
            ea->kind = 2;
            ea->has_idx = true;
            ea->idx_is_a = (ext & 0x8000U) != 0;
            ea->idx_reg = (ext >> 12) & 7;
            ea->idx_is_long = (ext & 0x0800U) != 0;
            ea->idx_scale = (ext >> 9) & 3;
            ea->idx_disp = (int32_t)(int8_t)(ext & 0xFFU);
            return true;
        }
        case 7:
            switch (reg) {
                case 0: {
                    uint16_t w;
                    if (!dec_fetch16(d, &w)) return false;
                    ea->kind = 2; ea->is_abs = true; ea->abs_va = (uint32_t)(int32_t)(int16_t)w;
                    return true;
                }
                case 1: {
                    uint32_t l;
                    if (!dec_fetch32(d, &l)) return false;
                    ea->kind = 2; ea->is_abs = true; ea->abs_va = l;
                    return true;
                }
                case 2: {
                    uint32_t pc0 = d->cur_va;
                    uint16_t w;
                    if (!dec_fetch16(d, &w)) return false;
                    ea->kind = 2; ea->is_abs = true; ea->abs_va = pc0 + (uint32_t)(int32_t)(int16_t)w;
                    return true;
                }
                case 3: {
                    uint32_t pc0 = d->cur_va;
                    uint16_t ext;
                    if (!dec_fetch16(d, &ext)) return false;
                    if (ext & 0x0100U) return false;
                    ea->kind = 2; ea->pc_rel = true; ea->pc_base = pc0; ea->has_idx = true;
                    ea->idx_is_a = (ext & 0x8000U) != 0;
                    ea->idx_reg = (ext >> 12) & 7;
                    ea->idx_is_long = (ext & 0x0800U) != 0;
                    ea->idx_scale = (ext >> 9) & 3;
                    ea->idx_disp = (int32_t)(int8_t)(ext & 0xFFU);
                    return true;
                }
                case 4: {
                    ea->kind = 3;
                    if (sz == 4) {
                        uint32_t l;
                        if (!dec_fetch32(d, &l)) return false;
                        ea->imm = l;
                    } else {
                        uint16_t w;
                        if (!dec_fetch16(d, &w)) return false;
                        ea->imm = (sz == 1) ? (w & 0xFFU) : w;
                    }
                    return true;
                }
                default: return false;
            }
        default: return false;
    }
}

static bool ea_is_writable(const jea_t *ea) {
    if (ea->kind == 0 || ea->kind == 1) return true;
    if (ea->kind == 2) return (ea->mode != 7) || (ea->reg <= 1);
    return false;
}

static bool ea_uses_an(const jea_t *ea, int an) {
    if (ea->kind == 1 && ea->reg == an) return true;
    if (ea->kind == 2) {
        if (!ea->is_abs && !ea->pc_rel && ea->reg == an) return true;
        if (ea->has_idx && ea->idx_is_a && ea->idx_reg == an) return true;
    }
    return false;
}

static uint32_t ea_step(const jea_t *ea) {
    return (uint32_t)((ea->sz == 1 && ea->reg == 7) ? 2 : ea->sz);
}

/* Compute memory EA address into EAX. Clobbers EAX, ECX (and R8 if indexed). Preserves EDX! */
static void em_ea_addr(emit_t *e, const jea_t *ea) {
    if (ea->is_abs) {
        em_mov_r32_imm(e, XR_RAX, ea->abs_va);
        return;
    }
    if (ea->has_idx) {
        if (ea->pc_rel) em_mov_r32_imm(e, XR_RAX, ea->pc_base);
        else em_load_mem(e, XR_RAX, XR_RBX, (int32_t)off_a(ea->reg), 4);
        int32_t xoff = (int32_t)(ea->idx_is_a ? off_a(ea->idx_reg) : off_d(ea->idx_reg));
        if (ea->idx_is_long) em_load_mem(e, XR_RCX, XR_RBX, xoff, 4);
        else em_load_mem_s(e, XR_RCX, XR_RBX, xoff, 2);
        if (ea->idx_scale > 0) {
            em8(e, 0xC1); em8(e, 0xE1); em8(e, (uint8_t)ea->idx_scale);
        }
        em_alu_rr(e, 0, 4, XR_RAX, XR_RCX); /* add eax, ecx */
        em_add_r32_imm(e, XR_RAX, ea->idx_disp);
        return;
    }
    em_load_mem(e, XR_RAX, XR_RBX, (int32_t)off_a(ea->reg), 4);
    if (ea->mode == 4) em_add_r32_imm(e, XR_RAX, -(int32_t)ea_step(ea));
    else if (ea->mode == 5) em_add_r32_imm(e, XR_RAX, ea->disp);
}

static void em_commit_ea(emit_t *e, const jea_t *ea) {
    if (ea->kind != 2) return;
    if (ea->mode == 3) {
        em_load_mem(e, XR_R8, XR_RBX, (int32_t)off_a(ea->reg), 4);
        em_add_r32_imm(e, XR_R8, (int32_t)ea_step(ea));
        em_store_mem(e, XR_RBX, (int32_t)off_a(ea->reg), XR_R8, 4);
    } else if (ea->mode == 4) {
        em_load_mem(e, XR_R8, XR_RBX, (int32_t)off_a(ea->reg), 4);
        em_add_r32_imm(e, XR_R8, -(int32_t)ea_step(ea));
        em_store_mem(e, XR_RBX, (int32_t)off_a(ea->reg), XR_R8, 4);
    }
}

/* Read EA value into dst (RAX or RDX). If mem, performs inline ATC lookup first.
 * Does NOT commit (An)+/-(An) yet! */
static void em_read_ea(emit_t *e, const jea_t *ea, int dst, uint8_t is_super) {
    if (ea->kind == 0) {
        em_load_mem(e, dst, XR_RBX, (int32_t)off_d(ea->reg), ea->sz);
    } else if (ea->kind == 1) {
        em_load_mem(e, dst, XR_RBX, (int32_t)off_a(ea->reg), ea->sz == 2 ? 2 : 4);
    } else if (ea->kind == 3) {
        em_mov_r32_imm(e, dst, ea->imm);
    } else {
        em_ea_addr(e, ea);
        em_atc_lookup(e, ea->sz, false, is_super);
        em_be_read_r10(e, dst, ea->sz);
    }
}

/* Emit test of 68060 CC using cpu->sr in EAX; returns patch offset of jcc taken (or 0xFFFFFFFF for F). */
static uint32_t em_emit_branch_if_cc(emit_t *e, int cc, uint32_t *extra_skip_patch) {
    if (extra_skip_patch) *extra_skip_patch = 0xFFFFFFFFU;
    cc &= 0xF;
    if (cc == 0) return em_jmp_rel32(e); /* always */
    if (cc == 1) return 0xFFFFFFFFU;     /* never */
    em_load_mem(e, XR_RAX, XR_RBX, (int32_t)OFF_SR, 2);
    switch (cc) {
        case 2: /* HI: !C && !Z */
            em8(e, 0xA9); em32(e, 0x05); return em_jcc_rel32(e, 0x84);
        case 3: /* LS: C || Z */
            em8(e, 0xA9); em32(e, 0x05); return em_jcc_rel32(e, 0x85);
        case 4: /* CC: !C */
            em8(e, 0xA9); em32(e, 0x01); return em_jcc_rel32(e, 0x84);
        case 5: /* CS: C */
            em8(e, 0xA9); em32(e, 0x01); return em_jcc_rel32(e, 0x85);
        case 6: /* NE: !Z */
            em8(e, 0xA9); em32(e, 0x04); return em_jcc_rel32(e, 0x84);
        case 7: /* EQ: Z */
            em8(e, 0xA9); em32(e, 0x04); return em_jcc_rel32(e, 0x85);
        case 8: /* VC: !V */
            em8(e, 0xA9); em32(e, 0x02); return em_jcc_rel32(e, 0x84);
        case 9: /* VS: V */
            em8(e, 0xA9); em32(e, 0x02); return em_jcc_rel32(e, 0x85);
        case 10: /* PL: !N */
            em8(e, 0xA9); em32(e, 0x08); return em_jcc_rel32(e, 0x84);
        case 11: /* MI: N */
            em8(e, 0xA9); em32(e, 0x08); return em_jcc_rel32(e, 0x85);
        case 12: /* GE: N == V */
            em_mov_rr32(e, XR_RCX, XR_RAX);
            em8(e, 0xC1); em8(e, 0xE9); em8(e, 2); /* shr ecx, 2 */
            em_alu_rr(e, 6, 4, XR_RCX, XR_RAX);   /* xor ecx, eax */
            em8(e, 0xF7); em8(e, 0xC1); em32(e, 0x02); /* test ecx, 2 */
            return em_jcc_rel32(e, 0x84);
        case 13: /* LT: N != V */
            em_mov_rr32(e, XR_RCX, XR_RAX);
            em8(e, 0xC1); em8(e, 0xE9); em8(e, 2);
            em_alu_rr(e, 6, 4, XR_RCX, XR_RAX);
            em8(e, 0xF7); em8(e, 0xC1); em32(e, 0x02);
            return em_jcc_rel32(e, 0x85);
        case 14: { /* GT: !Z && (N == V) */
            em8(e, 0xA9); em32(e, 0x04);
            uint32_t skip = em_jcc_rel32(e, 0x85); /* if Z, not taken */
            if (extra_skip_patch) *extra_skip_patch = skip;
            em_mov_rr32(e, XR_RCX, XR_RAX);
            em8(e, 0xC1); em8(e, 0xE9); em8(e, 2);
            em_alu_rr(e, 6, 4, XR_RCX, XR_RAX);
            em8(e, 0xF7); em8(e, 0xC1); em32(e, 0x02);
            return em_jcc_rel32(e, 0x84);
        }
        case 15: { /* LE: Z || (N != V) */
            em8(e, 0xA9); em32(e, 0x04);
            uint32_t skip = em_jcc_rel32(e, 0x85); /* if Z, taken! */
            if (extra_skip_patch) *extra_skip_patch = skip;
            em_mov_rr32(e, XR_RCX, XR_RAX);
            em8(e, 0xC1); em8(e, 0xE9); em8(e, 2);
            em_alu_rr(e, 6, 4, XR_RCX, XR_RAX);
            em8(e, 0xF7); em8(e, 0xC1); em32(e, 0x02);
            return em_jcc_rel32(e, 0x85);
        }
    }
    return 0xFFFFFFFFU;
}

/* Emit r12 += add_n (using 64-bit add) */
static void em_add_r12(emit_t *e, uint32_t add_n) {
    if (add_n == 0) return;
    em8(e, 0x49); em8(e, 0x81); em8(e, 0xC4); em32(e, add_n);
}

/* Emit block exit storing next_va and jumping to epilogue (patched later) */
static uint32_t em_exit_to_pc(emit_t *e, uint32_t insns_add, uint32_t next_va) {
    em_add_r12(e, insns_add);
    em_store_mem_imm32(e, XR_RBX, (int32_t)OFF_PC, next_va);
    return em_jmp_rel32(e);
}

/* Emit budget-checked self-loop back to loop_top_off (assumes r12 already includes insns_add!) */
static uint32_t em_self_loop_or_exit(emit_t *e, uint32_t loop_top_off, uint32_t block_insns, uint32_t target_va) {
    /* lea rax, [r12 + block_insns] */
    em8(e, 0x49); em8(e, 0x8D); em8(e, 0x84); em8(e, 0x24); em32(e, block_insns);
    /* cmp rax, r13 */
    em8(e, 0x4C); em8(e, 0x39); em8(e, 0xE8);
    /* jbe loop_top_off */
    uint32_t jb = em_jcc_rel32(e, 0x86);
    patch_rel32(e, jb, loop_top_off);
    em_store_mem_imm32(e, XR_RBX, (int32_t)OFF_PC, target_va);
    return em_jmp_rel32(e);
}

static bool em_push32_sp(emit_t *e, uint32_t val_imm, uint8_t is_super) {
    /* Pre-commit write to A7 - 4, then commit A7 -= 4 */
    em_load_mem(e, XR_RAX, XR_RBX, (int32_t)off_a(7), 4);
    em_add_r32_imm(e, XR_RAX, -4);
    em_atc_lookup(e, 4, true, is_super);
    em_mov_r32_imm(e, XR_RCX, val_imm);
    em_be_write_r10_ecx(e, 4);
    em_load_mem(e, XR_RCX, XR_RBX, (int32_t)off_a(7), 4);
    em_add_r32_imm(e, XR_RCX, -4);
    em_store_mem(e, XR_RBX, (int32_t)off_a(7), XR_RCX, 4);
    return true;
}

static void jit_mark_code_page(m68060_cpu_t *cpu, uint32_t pa_page) {
    struct m68k_jit *jit = cpu->jit;
    uint32_t pg = pa_page >> 12;
    if (!jit || pg >= JIT_MAX_PAGES) return;
    uint8_t mask = (uint8_t)(1U << (pg & 7U));
    if (jit->code_page_bitmap[pg >> 3] & mask) return;
    jit->code_page_bitmap[pg >> 3] |= mask;
    /* Tag any already-cached write ATC entries pointing to this physical page */
    for (int s = 0; s < 2; s++) {
        for (uint32_t i = 0; i < M68K_ATC_SIZE; i++) {
            m68k_atc_entry_t *ent = &cpu->atc_w[s][i];
            if ((ent->flags & ATC_VALID) && ent->pa_base == pa_page) {
                ent->flags |= ATC_JIT_CODE;
            }
        }
    }
}

static void jit_clear_page_atc_tag(m68060_cpu_t *cpu, uint32_t pa_page) {
    for (int s = 0; s < 2; s++) {
        for (uint32_t i = 0; i < M68K_ATC_SIZE; i++) {
            m68k_atc_entry_t *ent = &cpu->atc_w[s][i];
            if ((ent->flags & ATC_VALID) && ent->pa_base == pa_page) {
                ent->flags &= (uint8_t)~ATC_JIT_CODE;
            }
        }
    }
}

static void jit_slot_link(struct m68k_jit *jit, uint32_t idx, uint32_t pa_page) {
    uint32_t pg = pa_page >> 12;
    if (pg >= JIT_MAX_PAGES || idx >= JIT_CACHE_SLOTS) return;
    uint16_t head = jit->page_head[pg];
    jit->slot_prev[idx] = JIT_NONE;
    jit->slot_next[idx] = head;
    if (head != JIT_NONE) jit->slot_prev[head] = (uint16_t)idx;
    jit->page_head[pg] = (uint16_t)idx;
}

static void jit_slot_unlink(m68060_cpu_t *cpu, uint32_t idx) {
    struct m68k_jit *jit = cpu->jit;
    if (!jit || idx >= JIT_CACHE_SLOTS) return;
    jit_slot_t *s = &jit->slots[idx >> 2][idx & 3U];
    if (!s->valid) return;
    uint32_t pg = s->pa_pc >> 12;
    if (pg < JIT_MAX_PAGES) {
        uint16_t prev = jit->slot_prev[idx];
        uint16_t next = jit->slot_next[idx];
        if (prev != JIT_NONE) jit->slot_next[prev] = next;
        else if (jit->page_head[pg] == (uint16_t)idx) jit->page_head[pg] = next;
        if (next != JIT_NONE) jit->slot_prev[next] = prev;
        if (jit->page_head[pg] == JIT_NONE) {
            jit->code_page_bitmap[pg >> 3] &= (uint8_t)~(1U << (pg & 7U));
            jit_clear_page_atc_tag(cpu, pg << 12);
        }
    }
    jit->slot_prev[idx] = JIT_NONE;
    jit->slot_next[idx] = JIT_NONE;
    s->valid = 0;
}

static bool jit_compile_block(m68060_cpu_t *cpu, uint32_t va_start, uint32_t pa_start,
                              uint8_t *host_page, uint8_t is_super, uint32_t slot_idx) {
    struct m68k_jit *jit = cpu->jit;
    jit_slot_t *slot = &jit->slots[slot_idx >> 2][slot_idx & 3U];
    if (jit->code_pos + JIT_CODE_HEADROOM > jit->code_cap) {
        m68060_jit_flush(cpu);
        if (jit->code_pos + JIT_CODE_HEADROOM > jit->code_cap) return false;
    }

    size_t start_pos = (jit->code_pos + 15U) & ~(size_t)15U;
    if (start_pos + JIT_CODE_HEADROOM > jit->code_cap) {
        m68060_jit_flush(cpu);
        start_pos = 0;
    }

    emit_t em;
    em.buf = jit->tmp_code;
    em.cap = JIT_CODE_HEADROOM;
    em.pos = 0;
    em.overflow = false;
    em.bails = jit->bails;
    em.bail_count = 0;
    em.cur_va = va_start;
    em.insns_done = 0;

    /* Prologue: preserve callee-saved RBX/R12/R13/R14/R15 */
    em_push(&em, XR_RBX);
    em_push(&em, XR_R12);
    em_push(&em, XR_R13);
    em_push(&em, XR_R14);
    em_push(&em, XR_R15);
#if defined(JIT_ABI_WIN64)
    em_mov_rr64(&em, XR_RBX, XR_RCX); /* cpu */
    em_mov_rr64(&em, XR_R13, XR_RDX); /* max_insns */
#else
    em_mov_rr64(&em, XR_RBX, XR_RDI); /* cpu */
    em_mov_rr64(&em, XR_R13, XR_RSI); /* max_insns */
#endif
    /* xor r12d, r12d */
    em8(&em, 0x45); em8(&em, 0x31); em8(&em, 0xE4);
    /* r14 = &cpu->atc_r[is_super][0], r15 = &cpu->atc_w[is_super][0] */
    int32_t atc_r_off = (int32_t)(offsetof(m68060_cpu_t, atc_r) + (is_super ? sizeof(cpu->atc_r[0]) : 0U));
    int32_t atc_w_off = (int32_t)(offsetof(m68060_cpu_t, atc_w) + (is_super ? sizeof(cpu->atc_w[0]) : 0U));
    em_lea_base_disp(&em, XR_R14, XR_RBX, atc_r_off);
    em_lea_base_disp(&em, XR_R15, XR_RBX, atc_w_off);

    uint32_t loop_top_off = (uint32_t)em.pos;

    dec_t dec;
    dec.page_ptr = host_page;
    dec.page_va = va_start & 0xFFFFF000U;
    dec.cur_va = va_start;

    uint32_t va_min = va_start;
    uint32_t va_max = va_start;
    int bra_follows = 0;

    uint32_t exit_patches[8];
    int exit_patch_count = 0;
    uint16_t insn_count = 0;
    bool terminated = false;

    while (insn_count < JIT_MAX_INSNS && !terminated && !em.overflow) {
        uint32_t saved_va = dec.cur_va;
        uint32_t insn_end_va = saved_va;
        bool followed_bra = false;
        size_t saved_pos = em.pos;
        uint32_t saved_bails = em.bail_count;
        em.cur_va = saved_va;
        em.insns_done = insn_count;

        uint16_t op = 0;
        if (!dec_fetch16(&dec, &op)) break;

        uint16_t group = (op >> 12) & 0xFU;
        int rhi  = (op >> 9) & 7;
        int mode = (op >> 3) & 7;
        int reg  = op & 7;
        bool ok = false;

        /* 0x4E71: NOP */
        if (op == 0x4E71U) {
            ok = true;
        }
        /* 0x7xxx: MOVEQ (bit 8 == 0) */
        else if (group == 0x7 && !(op & 0x0100U)) {
            uint32_t v = (uint32_t)(int32_t)(int8_t)(op & 0xFFU);
            em_mov_r32_imm(&em, XR_RAX, v);
            em_store_mem(&em, XR_RBX, (int32_t)off_d(rhi), XR_RAX, 4);
            em_ccr_nz(&em, 4);
            ok = true;
        }
        /* 0x1, 0x2, 0x3: MOVE / MOVEA */
        else if (group == 0x1 || group == 0x2 || group == 0x3) {
            int sz = (group == 1) ? 1 : (group == 3 ? 2 : 4);
            int dmode = (op >> 6) & 7;
            jea_t src, dst;
            if (dec_ea(&dec, mode, reg, sz, false, &src) &&
                dec_ea(&dec, dmode, rhi, sz, true, &dst) &&
                !(dmode == 1 && sz == 1) &&
                ea_is_writable(&dst)) {
                bool conflict = (src.kind == 2 && (src.mode == 3 || src.mode == 4) &&
                                 ea_uses_an(&dst, src.reg));
                if (!conflict) {
                    em_read_ea(&em, &src, XR_RDX, is_super);
                    if (dst.kind == 0) {
                        em_commit_ea(&em, &src);
                        em_store_mem(&em, XR_RBX, (int32_t)off_d(dst.reg), XR_RDX, sz);
                        em_mov_rr32(&em, XR_RAX, XR_RDX);
                        em_ccr_nz(&em, sz);
                    } else if (dst.kind == 1) {
                        em_commit_ea(&em, &src);
                        if (sz == 2) {
                            /* movsx edx, dx */
                            em8(&em, 0x0F); em8(&em, 0xBF); em8(&em, 0xD2);
                        }
                        em_store_mem(&em, XR_RBX, (int32_t)off_a(dst.reg), XR_RDX, 4);
                        /* MOVEA does not modify CCR */
                    } else {
                        em_ea_addr(&em, &dst);
                        em_atc_lookup(&em, sz, true, is_super);
                        em_mov_rr32(&em, XR_RCX, XR_RDX);
                        em_be_write_r10_ecx(&em, sz);
                        em_commit_ea(&em, &src);
                        em_commit_ea(&em, &dst);
                        em_mov_rr32(&em, XR_RAX, XR_RDX);
                        em_ccr_nz(&em, sz);
                    }
                    ok = true;
                }
            }
        }
        /* 0x4: SWAP, EXT.W, EXT.L, EXTB.L, LEA, PEA, LINK.W, UNLK, CLR, NEG, NOT, TST, JMP, JSR, RTS */
        else if (group == 0x4) {
            if (op == 0x4E75U) { /* RTS */
                em_load_mem(&em, XR_RAX, XR_RBX, (int32_t)off_a(7), 4);
                em_atc_lookup(&em, 4, false, is_super);
                em_be_read_r10(&em, XR_RAX, 4);
                em_store_mem(&em, XR_RBX, (int32_t)OFF_PC, XR_RAX, 4);
                em_load_mem(&em, XR_RCX, XR_RBX, (int32_t)off_a(7), 4);
                em_add_r32_imm(&em, XR_RCX, 4);
                em_store_mem(&em, XR_RBX, (int32_t)off_a(7), XR_RCX, 4);
                em_add_r12(&em, (uint32_t)insn_count + 1U);
                if (exit_patch_count < 8) exit_patches[exit_patch_count++] = em_jmp_rel32(&em);
                ok = true;
                terminated = true;
            } else if ((op & 0xFFC0U) == 0x4EC0U) { /* JMP */
                jea_t ea;
                if (dec_ea(&dec, mode, reg, 4, false, &ea) && ea.kind == 2 &&
                    (mode == 2 || mode == 5 || mode == 6 || (mode == 7 && reg <= 3))) {
                    em_ea_addr(&em, &ea);
                    em_store_mem(&em, XR_RBX, (int32_t)OFF_PC, XR_RAX, 4);
                    em_add_r12(&em, (uint32_t)insn_count + 1U);
                    if (exit_patch_count < 8) exit_patches[exit_patch_count++] = em_jmp_rel32(&em);
                    ok = true;
                    terminated = true;
                }
            } else if ((op & 0xFFC0U) == 0x4E80U) { /* JSR */
                jea_t ea;
                if (dec_ea(&dec, mode, reg, 4, false, &ea) && ea.kind == 2 &&
                    (mode == 2 || mode == 5 || mode == 6 || (mode == 7 && reg <= 3))) {
                    em_ea_addr(&em, &ea);
                    em_mov_rr32(&em, XR_RDX, XR_RAX); /* save target in EDX */
                    em_push32_sp(&em, dec.cur_va, is_super);
                    em_store_mem(&em, XR_RBX, (int32_t)OFF_PC, XR_RDX, 4);
                    em_add_r12(&em, (uint32_t)insn_count + 1U);
                    if (exit_patch_count < 8) exit_patches[exit_patch_count++] = em_jmp_rel32(&em);
                    ok = true;
                    terminated = true;
                }
            } else if ((op & 0xFFF8U) == 0x4840U) { /* SWAP */
                em_load_mem(&em, XR_RAX, XR_RBX, (int32_t)off_d(reg), 4);
                em8(&em, 0xC1); em8(&em, 0xC0); em8(&em, 16); /* rol eax, 16 */
                em_store_mem(&em, XR_RBX, (int32_t)off_d(reg), XR_RAX, 4);
                em_ccr_nz(&em, 4);
                ok = true;
            } else if ((op & 0xFFC0U) == 0x4840U && mode >= 2) { /* PEA */
                jea_t ea;
                if (dec_ea(&dec, mode, reg, 4, false, &ea) && ea.kind == 2 &&
                    (mode == 2 || mode == 5 || mode == 6 || (mode == 7 && reg <= 3))) {
                    em_ea_addr(&em, &ea);
                    em_mov_rr32(&em, XR_RDX, XR_RAX);
                    em_load_mem(&em, XR_RAX, XR_RBX, (int32_t)off_a(7), 4);
                    em_add_r32_imm(&em, XR_RAX, -4);
                    em_atc_lookup(&em, 4, true, is_super);
                    em_mov_rr32(&em, XR_RCX, XR_RDX);
                    em_be_write_r10_ecx(&em, 4);
                    em_load_mem(&em, XR_RCX, XR_RBX, (int32_t)off_a(7), 4);
                    em_add_r32_imm(&em, XR_RCX, -4);
                    em_store_mem(&em, XR_RBX, (int32_t)off_a(7), XR_RCX, 4);
                    ok = true;
                }
            } else if ((op & 0xFFF8U) == 0x4880U || (op & 0xFFF8U) == 0x48C0U || (op & 0xFFF8U) == 0x49C0U) {
                /* EXT.W / EXT.L / EXTB.L (MUST precede LEA!) */
                if ((op & 0xFFF8U) == 0x4880U) {
                    em_load_mem_s(&em, XR_RAX, XR_RBX, (int32_t)off_d(reg), 1);
                    em_store_mem(&em, XR_RBX, (int32_t)off_d(reg), XR_RAX, 2);
                    em_ccr_nz(&em, 2);
                } else if ((op & 0xFFF8U) == 0x48C0U) {
                    em_load_mem_s(&em, XR_RAX, XR_RBX, (int32_t)off_d(reg), 2);
                    em_store_mem(&em, XR_RBX, (int32_t)off_d(reg), XR_RAX, 4);
                    em_ccr_nz(&em, 4);
                } else {
                    em_load_mem_s(&em, XR_RAX, XR_RBX, (int32_t)off_d(reg), 1);
                    em_store_mem(&em, XR_RBX, (int32_t)off_d(reg), XR_RAX, 4);
                    em_ccr_nz(&em, 4);
                }
                ok = true;
            } else if ((op & 0xF1C0U) == 0x41C0U &&
                       (mode == 2 || mode == 5 || mode == 6 || (mode == 7 && reg <= 3))) { /* LEA */
                jea_t ea;
                if (dec_ea(&dec, mode, reg, 4, false, &ea)) {
                    em_ea_addr(&em, &ea);
                    em_store_mem(&em, XR_RBX, (int32_t)off_a(rhi), XR_RAX, 4);
                    ok = true;
                }
            } else if ((op & 0xFFF8U) == 0x4E50U) { /* LINK.W */
                uint16_t dw;
                if (dec_fetch16(&dec, &dw)) {
                    int32_t disp = (int32_t)(int16_t)dw;
                    em_load_mem(&em, XR_RDX, XR_RBX, (int32_t)off_a(reg), 4);
                    em_load_mem(&em, XR_RAX, XR_RBX, (int32_t)off_a(7), 4);
                    em_add_r32_imm(&em, XR_RAX, -4);
                    em_atc_lookup(&em, 4, true, is_super);
                    em_mov_rr32(&em, XR_RCX, XR_RDX);
                    em_be_write_r10_ecx(&em, 4);
                    em_load_mem(&em, XR_RCX, XR_RBX, (int32_t)off_a(7), 4);
                    em_add_r32_imm(&em, XR_RCX, -4);
                    if (reg != 7) {
                        em_store_mem(&em, XR_RBX, (int32_t)off_a(reg), XR_RCX, 4);
                        em_add_r32_imm(&em, XR_RCX, disp);
                        em_store_mem(&em, XR_RBX, (int32_t)off_a(7), XR_RCX, 4);
                    } else {
                        em_add_r32_imm(&em, XR_RCX, disp);
                        em_store_mem(&em, XR_RBX, (int32_t)off_a(7), XR_RCX, 4);
                    }
                    ok = true;
                }
            } else if ((op & 0xFFF8U) == 0x4E58U) { /* UNLK */
                em_load_mem(&em, XR_RAX, XR_RBX, (int32_t)off_a(reg), 4);
                em_atc_lookup(&em, 4, false, is_super);
                em_be_read_r10(&em, XR_RDX, 4);
                em_load_mem(&em, XR_RCX, XR_RBX, (int32_t)off_a(reg), 4);
                em_add_r32_imm(&em, XR_RCX, 4);
                em_store_mem(&em, XR_RBX, (int32_t)off_a(7), XR_RCX, 4);
                em_store_mem(&em, XR_RBX, (int32_t)off_a(reg), XR_RDX, 4);
                ok = true;
            } else if ((op & 0xFF00U) == 0x4200U || (op & 0xFF00U) == 0x4400U ||
                       (op & 0xFF00U) == 0x4600U || (op & 0xFF00U) == 0x4A00U) {
                /* CLR (42), NEG (44), NOT (46), TST (4A) */
                uint32_t sub = (op >> 8) & 0xFU;
                int sz_code = (op >> 6) & 3;
                if (sz_code < 3) {
                    int sz = 1 << sz_code;
                    jea_t ea;
                    if (dec_ea(&dec, mode, reg, sz, sub != 0xA, &ea) &&
                        (sub == 0xA || (ea.kind == 0 || (ea.kind == 2 && ea_is_writable(&ea))))) {
                        if (sub == 0x2) { /* CLR */
                            if (ea.kind == 0) {
                                em_mov_r32_imm(&em, XR_RAX, 0);
                                em_store_mem(&em, XR_RBX, (int32_t)off_d(ea.reg), XR_RAX, sz);
                            } else {
                                em_ea_addr(&em, &ea);
                                em_atc_lookup(&em, sz, true, is_super);
                                em_mov_r32_imm(&em, XR_RCX, 0);
                                em_store_mem(&em, XR_R10, 0, XR_RCX, sz);
                                em_commit_ea(&em, &ea);
                            }
                            em_ccr_clr_z(&em);
                            ok = true;
                        } else if (sub == 0xA) { /* TST */
                            em_read_ea(&em, &ea, XR_RAX, is_super);
                            em_commit_ea(&em, &ea);
                            em_ccr_nz(&em, sz);
                            ok = true;
                        } else { /* NEG / NOT */
                            if (ea.kind == 0) {
                                em_load_mem(&em, XR_RAX, XR_RBX, (int32_t)off_d(ea.reg), sz);
                                if (sub == 0x4) {
                                    em_neg_r(&em, sz, XR_RAX);
                                    em_store_mem(&em, XR_RBX, (int32_t)off_d(ea.reg), XR_RAX, sz);
                                    em_ccr_from_flags(&em, true, false);
                                } else {
                                    em_not_r(&em, sz, XR_RAX);
                                    em_store_mem(&em, XR_RBX, (int32_t)off_d(ea.reg), XR_RAX, sz);
                                    em_ccr_nz(&em, sz);
                                }
                            } else {
                                em_ea_addr(&em, &ea);
                                em_atc_lookup(&em, sz, true, is_super);
                                em_be_read_r10(&em, XR_RAX, sz);
                                if (sub == 0x4) {
                                    em_neg_r(&em, sz, XR_RAX);
                                    em_mov_rr32(&em, XR_R11, XR_RAX);
                                    em_ccr_from_flags(&em, true, false);
                                    em_mov_rr32(&em, XR_RCX, XR_R11);
                                    em_be_write_r10_ecx(&em, sz);
                                    em_commit_ea(&em, &ea);
                                } else {
                                    em_not_r(&em, sz, XR_RAX);
                                    em_mov_rr32(&em, XR_RDX, XR_RAX);
                                    em_mov_rr32(&em, XR_RCX, XR_RAX);
                                    em_be_write_r10_ecx(&em, sz);
                                    em_commit_ea(&em, &ea);
                                    em_mov_rr32(&em, XR_RAX, XR_RDX);
                                    em_ccr_nz(&em, sz);
                                }
                            }
                            ok = true;
                        }
                    }
                }
            }
        }
        /* 0x5: ADDQ / SUBQ / DBcc */
        else if (group == 0x5) {
            if ((op & 0x00C0U) == 0x00C0U && mode == 1) { /* DBcc */
                uint16_t dw;
                if (dec_fetch16(&dec, &dw)) {
                    int cc = (op >> 8) & 0xF;
                    uint32_t target_va = saved_va + 2U + (uint32_t)(int32_t)(int16_t)dw;
                    uint32_t next_va = dec.cur_va;
                    uint32_t block_insns = (uint32_t)insn_count + 1U;
                    uint32_t skip_cc = 0xFFFFFFFFU;
                    uint32_t cc_taken = em_emit_branch_if_cc(&em, cc, &skip_cc);
                    /* Fallthrough label for cc true OR counter == -1 */
                    uint32_t ft_p1 = cc_taken;
                    uint32_t ft_p2 = skip_cc;
                    if (cc == 14) {
                        /* For GT: skip_cc means Z=1 -> cc FALSE -> proceed to decrement! */
                        patch_rel32(&em, skip_cc, (uint32_t)em.pos);
                        ft_p2 = 0xFFFFFFFFU;
                    } else if (cc == 15) {
                        /* For LE: skip_cc means Z=1 -> cc TRUE -> fall through! */
                    }
                    /* sub word ptr [rbx+off_d(reg)], 1 */
                    em_load_mem(&em, XR_RAX, XR_RBX, (int32_t)off_d(reg), 2);
                    em8(&em, 0x66); em8(&em, 0x83); em8(&em, 0xE8); em8(&em, 1); /* sub ax, 1 */
                    em_store_mem(&em, XR_RBX, (int32_t)off_d(reg), XR_RAX, 2);
                    em8(&em, 0x66); em8(&em, 0x83); em8(&em, 0xF8); em8(&em, 0xFF); /* cmp ax, -1 */
                    uint32_t cnt_done = em_jcc_rel32(&em, 0x84); /* je fallthrough */

                    /* Loop taken! */
                    em_add_r12(&em, block_insns);
                    if (target_va == va_start) {
                        if (exit_patch_count < 8)
                            exit_patches[exit_patch_count++] = em_self_loop_or_exit(&em, loop_top_off, block_insns, target_va);
                    } else {
                        em_store_mem_imm32(&em, XR_RBX, (int32_t)OFF_PC, target_va);
                        if (exit_patch_count < 8) exit_patches[exit_patch_count++] = em_jmp_rel32(&em);
                    }

                    /* Fallthrough target */
                    uint32_t ft_off = (uint32_t)em.pos;
                    if (ft_p1 != 0xFFFFFFFFU) patch_rel32(&em, ft_p1, ft_off);
                    if (ft_p2 != 0xFFFFFFFFU) patch_rel32(&em, ft_p2, ft_off);
                    patch_rel32(&em, cnt_done, ft_off);
                    if (exit_patch_count < 8) exit_patches[exit_patch_count++] = em_exit_to_pc(&em, block_insns, next_va);
                    ok = true;
                    terminated = true;
                }
            } else if ((op & 0x00C0U) != 0x00C0U) { /* ADDQ / SUBQ */
                uint32_t q = rhi ? (uint32_t)rhi : 8U;
                int sz = 1 << ((op >> 6) & 3);
                int is_sub = (op & 0x0100U) != 0;
                if (mode == 1) {
                    em_load_mem(&em, XR_RAX, XR_RBX, (int32_t)off_a(reg), 4);
                    em_add_r32_imm(&em, XR_RAX, is_sub ? -(int32_t)q : (int32_t)q);
                    em_store_mem(&em, XR_RBX, (int32_t)off_a(reg), XR_RAX, 4);
                    ok = true;
                } else {
                    jea_t ea;
                    if (dec_ea(&dec, mode, reg, sz, true, &ea) &&
                        (ea.kind == 0 || (ea.kind == 2 && ea_is_writable(&ea)))) {
                        if (ea.kind == 0) {
                            em_load_mem(&em, XR_RAX, XR_RBX, (int32_t)off_d(ea.reg), sz);
                            em_mov_r32_imm(&em, XR_RCX, q);
                            em_alu_rr(&em, is_sub ? 5 : 0, sz, XR_RAX, XR_RCX);
                            em_store_mem(&em, XR_RBX, (int32_t)off_d(ea.reg), XR_RAX, sz);
                            em_ccr_from_flags(&em, true, false);
                        } else {
                            em_ea_addr(&em, &ea);
                            em_atc_lookup(&em, sz, true, is_super);
                            em_be_read_r10(&em, XR_RAX, sz);
                            em_mov_r32_imm(&em, XR_RCX, q);
                            em_alu_rr(&em, is_sub ? 5 : 0, sz, XR_RAX, XR_RCX);
                            em_mov_rr32(&em, XR_R11, XR_RAX);
                            em_ccr_from_flags(&em, true, false);
                            em_mov_rr32(&em, XR_RCX, XR_R11);
                            em_be_write_r10_ecx(&em, sz);
                            em_commit_ea(&em, &ea);
                        }
                        ok = true;
                    }
                }
            }
        }
        /* 0x6: Bcc / BRA / BSR */
        else if (group == 0x6) {
            int cc = (op >> 8) & 0xF;
            int32_t disp = (int8_t)(op & 0xFFU);
            bool fetch_ok = true;
            if (disp == 0) {
                uint16_t w;
                fetch_ok = dec_fetch16(&dec, &w);
                disp = (int32_t)(int16_t)w;
            } else if (disp == -1) {
                uint32_t l;
                fetch_ok = dec_fetch32(&dec, &l);
                disp = (int32_t)l;
            }
            if (fetch_ok) {
                uint32_t target_va = saved_va + 2U + (uint32_t)disp;
                uint32_t next_va = dec.cur_va;
                uint32_t block_insns = (uint32_t)insn_count + 1U;
                if (cc == 1) { /* BSR */
                    em_push32_sp(&em, next_va, is_super);
                    if (exit_patch_count < 8) exit_patches[exit_patch_count++] = em_exit_to_pc(&em, block_insns, target_va);
                    ok = true;
                    terminated = true;
                } else if (cc == 0 && target_va != va_start && bra_follows < 2 &&
                           (target_va & 0xFFFFF000U) == dec.page_va &&
                           (insn_count + 1U) < JIT_MAX_INSNS) {
                    /* Superblock optimization: follow same-page BRA into GCC rotated loop headers */
                    insn_end_va = dec.cur_va;
                    dec.cur_va = target_va;
                    bra_follows++;
                    followed_bra = true;
                    ok = true;
                } else {
                    uint32_t skip_cc = 0xFFFFFFFFU;
                    uint32_t taken_p = em_emit_branch_if_cc(&em, cc, &skip_cc);
                    if (cc == 14 && skip_cc != 0xFFFFFFFFU) {
                        /* GT: skip_cc means Z=1 -> fall through */
                        patch_rel32(&em, skip_cc, (uint32_t)em.pos);
                        skip_cc = 0xFFFFFFFFU;
                    }
                    /* Not-taken path */
                    if (cc != 0 && exit_patch_count < 8) {
                        exit_patches[exit_patch_count++] = em_exit_to_pc(&em, block_insns, next_va);
                    }
                    /* Taken path */
                    if (taken_p != 0xFFFFFFFFU) {
                        uint32_t t_off = (uint32_t)em.pos;
                        patch_rel32(&em, taken_p, t_off);
                        if (cc == 15 && skip_cc != 0xFFFFFFFFU) patch_rel32(&em, skip_cc, t_off);
                        em_add_r12(&em, block_insns);
                        if (target_va == va_start) {
                            if (exit_patch_count < 8)
                                exit_patches[exit_patch_count++] = em_self_loop_or_exit(&em, loop_top_off, block_insns, target_va);
                        } else {
                            em_store_mem_imm32(&em, XR_RBX, (int32_t)OFF_PC, target_va);
                            if (exit_patch_count < 8) exit_patches[exit_patch_count++] = em_jmp_rel32(&em);
                        }
                    }
                    ok = true;
                    terminated = true;
                }
            }
        }
        /* 0x0: Immediate ops (ORI, ANDI, SUBI, ADDI, EORI, CMPI) */
        else if (group == 0x0 && !((op & 0x0100U) || ((op & 0xFF00U) == 0x0800U)) &&
                 (op & 0xFF00U) != 0x0E00U && (op & 0x0138U) != 0x0108U &&
                 !(mode == 7 && reg == 4)) {
            int sub = (op >> 9) & 7;
            int sz_code = (op >> 6) & 3;
            if (sz_code < 3 && (sub == 0 || sub == 1 || sub == 2 || sub == 3 || sub == 5 || sub == 6)) {
                int sz = 1 << sz_code;
                uint32_t imm = 0;
                bool imm_ok = false;
                if (sz == 4) imm_ok = dec_fetch32(&dec, &imm);
                else {
                    uint16_t w;
                    imm_ok = dec_fetch16(&dec, &w);
                    imm = (sz == 1) ? (w & 0xFFU) : w;
                }
                jea_t ea;
                if (imm_ok && dec_ea(&dec, mode, reg, sz, sub != 6, &ea) &&
                    (sub == 6 ? (ea.kind != 1) : (ea.kind == 0 || (ea.kind == 2 && ea_is_writable(&ea))))) {
                    int alu = (sub == 0) ? 1 : (sub == 1) ? 4 : (sub == 2) ? 5 :
                              (sub == 3) ? 0 : (sub == 5) ? 6 : 7;
                    bool is_log = (sub == 0 || sub == 1 || sub == 5);
                    if (sub == 6) { /* CMPI */
                        em_read_ea(&em, &ea, XR_RAX, is_super);
                        em_mov_r32_imm(&em, XR_RCX, imm);
                        em_alu_rr(&em, 7, sz, XR_RAX, XR_RCX);
                        em_ccr_from_flags(&em, false, false);
                        em_commit_ea(&em, &ea);
                    } else if (ea.kind == 0) {
                        em_load_mem(&em, XR_RAX, XR_RBX, (int32_t)off_d(ea.reg), sz);
                        em_mov_r32_imm(&em, XR_RCX, imm);
                        em_alu_rr(&em, alu, sz, XR_RAX, XR_RCX);
                        em_store_mem(&em, XR_RBX, (int32_t)off_d(ea.reg), XR_RAX, sz);
                        if (is_log) em_ccr_nz(&em, sz);
                        else em_ccr_from_flags(&em, true, false);
                    } else {
                        em_ea_addr(&em, &ea);
                        em_atc_lookup(&em, sz, true, is_super);
                        em_be_read_r10(&em, XR_RAX, sz);
                        em_mov_r32_imm(&em, XR_RCX, imm);
                        em_alu_rr(&em, alu, sz, XR_RAX, XR_RCX);
                        if (is_log) {
                            em_mov_rr32(&em, XR_RDX, XR_RAX);
                            em_mov_rr32(&em, XR_RCX, XR_RAX);
                            em_be_write_r10_ecx(&em, sz);
                            em_mov_rr32(&em, XR_RAX, XR_RDX);
                            em_ccr_nz(&em, sz);
                        } else {
                            em_mov_rr32(&em, XR_R11, XR_RAX);
                            em_ccr_from_flags(&em, true, false);
                            em_mov_rr32(&em, XR_RCX, XR_R11);
                            em_be_write_r10_ecx(&em, sz);
                        }
                        em_commit_ea(&em, &ea);
                    }
                    ok = true;
                }
            }
        }
        /* 0x9 / 0xD: SUB / SUBA / ADD / ADDA (excluding ADDX/SUBX) */
        else if (group == 0x9 || group == 0xD) {
            int is_add = (group == 0xD);
            int opm = (op >> 6) & 7;
            if (opm == 3 || opm == 7) { /* SUBA / ADDA */
                int sz = (opm == 3) ? 2 : 4;
                jea_t ea;
                if (dec_ea(&dec, mode, reg, sz, false, &ea)) {
                    em_read_ea(&em, &ea, XR_RAX, is_super);
                    if (sz == 2) { em8(&em, 0x0F); em8(&em, 0xBF); em8(&em, 0xC0); } /* movsx eax, ax */
                    em_commit_ea(&em, &ea);
                    em_load_mem(&em, XR_RCX, XR_RBX, (int32_t)off_a(rhi), 4);
                    em_alu_rr(&em, is_add ? 0 : 5, 4, XR_RCX, XR_RAX);
                    em_store_mem(&em, XR_RBX, (int32_t)off_a(rhi), XR_RCX, 4);
                    ok = true;
                }
            } else if (!(opm >= 4 && mode <= 1)) {
                int sz = 1 << (opm & 3);
                jea_t ea;
                if (dec_ea(&dec, mode, reg, sz, opm >= 4, &ea) &&
                    !(opm < 4 && ea.kind == 1 && sz == 1) &&
                    (opm < 4 || (ea.kind == 2 && ea_is_writable(&ea)))) {
                    if (opm < 4) {
                        em_read_ea(&em, &ea, XR_RCX, is_super);
                        em_load_mem(&em, XR_RAX, XR_RBX, (int32_t)off_d(rhi), sz);
                        em_alu_rr(&em, is_add ? 0 : 5, sz, XR_RAX, XR_RCX);
                        em_store_mem(&em, XR_RBX, (int32_t)off_d(rhi), XR_RAX, sz);
                        em_ccr_from_flags(&em, true, false);
                        em_commit_ea(&em, &ea);
                    } else {
                        em_ea_addr(&em, &ea);
                        em_atc_lookup(&em, sz, true, is_super);
                        em_be_read_r10(&em, XR_RAX, sz);
                        em_load_mem(&em, XR_RCX, XR_RBX, (int32_t)off_d(rhi), sz);
                        em_alu_rr(&em, is_add ? 0 : 5, sz, XR_RAX, XR_RCX);
                        em_mov_rr32(&em, XR_R11, XR_RAX);
                        em_ccr_from_flags(&em, true, false);
                        em_mov_rr32(&em, XR_RCX, XR_R11);
                        em_be_write_r10_ecx(&em, sz);
                        em_commit_ea(&em, &ea);
                    }
                    ok = true;
                }
            }
        }
        /* 0x8 / 0xC: OR / AND / MULU.W / MULS.W / EXG */
        else if (group == 0x8 || group == 0xC) {
            int opm = (op >> 6) & 7;
            if (group == 0xC && (opm == 3 || opm == 7)) { /* MULU.W / MULS.W */
                jea_t ea;
                if (dec_ea(&dec, mode, reg, 2, false, &ea) && ea.kind != 1) {
                    em_read_ea(&em, &ea, XR_RCX, is_super);
                    em_commit_ea(&em, &ea);
                    em_load_mem(&em, XR_RAX, XR_RBX, (int32_t)off_d(rhi), 2);
                    if (opm == 7) {
                        em8(&em, 0x0F); em8(&em, 0xBF); em8(&em, 0xC0); /* movsx eax, ax */
                        em8(&em, 0x0F); em8(&em, 0xBF); em8(&em, 0xC9); /* movsx ecx, cx */
                    }
                    em8(&em, 0x0F); em8(&em, 0xAF); em8(&em, 0xC1); /* imul eax, ecx */
                    em_store_mem(&em, XR_RBX, (int32_t)off_d(rhi), XR_RAX, 4);
                    em_ccr_nz(&em, 4);
                    ok = true;
                }
            } else if (group == 0xC && ((op & 0xF1F8U) == 0xC140U || (op & 0xF1F8U) == 0xC148U || (op & 0xF1F8U) == 0xC188U)) {
                int exm = (op >> 3) & 0x1F;
                int32_t o1 = (exm == 0x09) ? (int32_t)off_a(rhi) : (int32_t)off_d(rhi);
                int32_t o2 = (exm == 0x08) ? (int32_t)off_d(reg) : (int32_t)off_a(reg);
                em_load_mem(&em, XR_RAX, XR_RBX, o1, 4);
                em_load_mem(&em, XR_RCX, XR_RBX, o2, 4);
                em_store_mem(&em, XR_RBX, o1, XR_RCX, 4);
                em_store_mem(&em, XR_RBX, o2, XR_RAX, 4);
                ok = true;
            } else if (opm != 3 && opm != 7 && (op & 0x01F0U) != 0x0100U) {
                int sz = 1 << (opm & 3);
                int alu = (group == 0x8) ? 1 : 4; /* OR / AND */
                jea_t ea;
                if (dec_ea(&dec, mode, reg, sz, opm >= 4, &ea) && ea.kind != 1 &&
                    (opm < 4 || (ea.kind == 2 && ea_is_writable(&ea)))) {
                    if (opm < 4) {
                        em_read_ea(&em, &ea, XR_RCX, is_super);
                        em_load_mem(&em, XR_RAX, XR_RBX, (int32_t)off_d(rhi), sz);
                        em_alu_rr(&em, alu, sz, XR_RAX, XR_RCX);
                        em_store_mem(&em, XR_RBX, (int32_t)off_d(rhi), XR_RAX, sz);
                        em_commit_ea(&em, &ea);
                        em_ccr_nz(&em, sz);
                    } else {
                        em_ea_addr(&em, &ea);
                        em_atc_lookup(&em, sz, true, is_super);
                        em_be_read_r10(&em, XR_RAX, sz);
                        em_load_mem(&em, XR_RCX, XR_RBX, (int32_t)off_d(rhi), sz);
                        em_alu_rr(&em, alu, sz, XR_RAX, XR_RCX);
                        em_mov_rr32(&em, XR_RDX, XR_RAX);
                        em_mov_rr32(&em, XR_RCX, XR_RAX);
                        em_be_write_r10_ecx(&em, sz);
                        em_commit_ea(&em, &ea);
                        em_mov_rr32(&em, XR_RAX, XR_RDX);
                        em_ccr_nz(&em, sz);
                    }
                    ok = true;
                }
            }
        }
        /* 0xB: CMP / CMPA / EOR (excluding CMPM) */
        else if (group == 0xB) {
            int opm = (op >> 6) & 7;
            if (opm == 3 || opm == 7) { /* CMPA */
                int sz = (opm == 3) ? 2 : 4;
                jea_t ea;
                if (dec_ea(&dec, mode, reg, sz, false, &ea)) {
                    em_read_ea(&em, &ea, XR_RCX, is_super);
                    if (sz == 2) { em8(&em, 0x0F); em8(&em, 0xBF); em8(&em, 0xC9); }
                    em_load_mem(&em, XR_RAX, XR_RBX, (int32_t)off_a(rhi), 4);
                    em_alu_rr(&em, 7, 4, XR_RAX, XR_RCX);
                    em_ccr_from_flags(&em, false, false);
                    em_commit_ea(&em, &ea);
                    ok = true;
                }
            } else if (!(opm >= 4 && mode == 1)) {
                int sz = 1 << (opm & 3);
                jea_t ea;
                if (dec_ea(&dec, mode, reg, sz, opm >= 4, &ea) &&
                    !(opm < 4 && ea.kind == 1 && sz == 1) &&
                    (opm < 4 || (ea.kind == 0 || (ea.kind == 2 && ea_is_writable(&ea))))) {
                    if (opm < 4) { /* CMP */
                        em_read_ea(&em, &ea, XR_RCX, is_super);
                        em_load_mem(&em, XR_RAX, XR_RBX, (int32_t)off_d(rhi), sz);
                        em_alu_rr(&em, 7, sz, XR_RAX, XR_RCX);
                        em_ccr_from_flags(&em, false, false);
                        em_commit_ea(&em, &ea);
                    } else if (ea.kind == 0) { /* EOR Dn, Dn */
                        em_load_mem(&em, XR_RCX, XR_RBX, (int32_t)off_d(rhi), sz);
                        em_load_mem(&em, XR_RAX, XR_RBX, (int32_t)off_d(ea.reg), sz);
                        em_alu_rr(&em, 6, sz, XR_RAX, XR_RCX);
                        em_store_mem(&em, XR_RBX, (int32_t)off_d(ea.reg), XR_RAX, sz);
                        em_ccr_nz(&em, sz);
                    } else { /* EOR Dn, mem */
                        em_ea_addr(&em, &ea);
                        em_atc_lookup(&em, sz, true, is_super);
                        em_be_read_r10(&em, XR_RAX, sz);
                        em_load_mem(&em, XR_RCX, XR_RBX, (int32_t)off_d(rhi), sz);
                        em_alu_rr(&em, 6, sz, XR_RAX, XR_RCX);
                        em_mov_rr32(&em, XR_RDX, XR_RAX);
                        em_mov_rr32(&em, XR_RCX, XR_RAX);
                        em_be_write_r10_ecx(&em, sz);
                        em_commit_ea(&em, &ea);
                        em_mov_rr32(&em, XR_RAX, XR_RDX);
                        em_ccr_nz(&em, sz);
                    }
                    ok = true;
                }
            }
        }
        /* 0xE: LSL / LSR / ASR / ASL(#1) immediate on Dn */
        else if (group == 0xE && (op & 0xF8C0U) != 0xE8C0U && (op & 0x00C0U) != 0x00C0U &&
                 !(op & 0x0020U)) {
            int sz = 1 << ((op >> 6) & 3);
            int kind = (op >> 3) & 3;
            int dir_left = (op & 0x0100U) != 0;
            int cnt = rhi ? rhi : 8;
            bool safe_flags = false;
            uint8_t sh_ext = 0; /* /4=shl, /5=shr, /7=sar */
            if (kind == 1 && dir_left && cnt < sz * 8) { safe_flags = true; sh_ext = 4; }
            else if (kind == 1 && !dir_left && cnt < sz * 8) { safe_flags = true; sh_ext = 5; }
            else if (kind == 0 && !dir_left && cnt < sz * 8) { safe_flags = true; sh_ext = 7; }
            else if (kind == 0 && dir_left && cnt == 1) { safe_flags = true; sh_ext = 4; }
            if (safe_flags) {
                em_load_mem(&em, XR_RAX, XR_RBX, (int32_t)off_d(reg), sz);
                if (sz == 1) { em8(&em, 0xC0); }
                else if (sz == 2) { em8(&em, 0x66); em8(&em, 0xC1); }
                else { em8(&em, 0xC1); }
                em8(&em, (uint8_t)(0xC0 | (sh_ext << 3) | XR_RAX));
                em8(&em, (uint8_t)cnt);
                em_store_mem(&em, XR_RBX, (int32_t)off_d(reg), XR_RAX, sz);
                em_ccr_from_flags(&em, true, !(kind == 0 && dir_left));
                ok = true;
            }
        }

        if (!ok || em.overflow) {
            dec.cur_va = saved_va;
            em.pos = saved_pos;
            em.bail_count = saved_bails;
            break;
        }
        if (!followed_bra) insn_end_va = dec.cur_va;
        if (saved_va < va_min) va_min = saved_va;
        if (insn_end_va > va_max) va_max = insn_end_va;
        insn_count++;
    }

    if (insn_count == 0 || em.overflow) return false;

    if (!terminated) {
        if (exit_patch_count < 8) {
            exit_patches[exit_patch_count++] = em_exit_to_pc(&em, insn_count, dec.cur_va);
        } else {
            return false;
        }
    }

    /* Common epilogue */
    uint32_t epilogue_off = (uint32_t)em.pos;
    em_mov_rr64(&em, XR_RAX, XR_R12);
    em_pop(&em, XR_R15);
    em_pop(&em, XR_R14);
    em_pop(&em, XR_R13);
    em_pop(&em, XR_R12);
    em_pop(&em, XR_RBX);
    em8(&em, 0xC3); /* ret */

    for (int i = 0; i < exit_patch_count; i++) {
        patch_rel32(&em, exit_patches[i], epilogue_off);
    }

    /* Emit pre-commit bailout stubs (deduplicating identical cur_va + insns_done) */
    for (uint32_t i = 0; i < em.bail_count; i++) {
        uint32_t stub_off = 0;
        bool found = false;
        for (uint32_t j = 0; j < i; j++) {
            if (em.bails[j].cur_va == em.bails[i].cur_va &&
                em.bails[j].insns_done == em.bails[i].insns_done) {
                /* Reuse target already patched for j */
                int32_t rel_j = (int32_t)((uint32_t)em.buf[em.bails[j].patch_off] |
                                          ((uint32_t)em.buf[em.bails[j].patch_off + 1] << 8) |
                                          ((uint32_t)em.buf[em.bails[j].patch_off + 2] << 16) |
                                          ((uint32_t)em.buf[em.bails[j].patch_off + 3] << 24));
                stub_off = (uint32_t)((int64_t)(em.bails[j].patch_off + 4U) + (int64_t)rel_j);
                found = true;
                break;
            }
        }
        if (!found) {
            stub_off = (uint32_t)em.pos;
            em_add_r12(&em, em.bails[i].insns_done);
            em_store_mem_imm32(&em, XR_RBX, (int32_t)OFF_PC, em.bails[i].cur_va);
            uint32_t jep = em_jmp_rel32(&em);
            patch_rel32(&em, jep, epilogue_off);
        }
        patch_rel32(&em, em.bails[i].patch_off, stub_off);
    }

    if (em.overflow || start_pos + em.pos > jit->code_cap) return false;

    /* Bulk-copy finished machine code from non-exec scratch buffer to RWX arena */
    uint8_t *dst = jit->code_buf + start_pos;
    size_t n = em.pos;
    size_t qwords = n >> 3;
    const uint64_t *src64 = (const uint64_t *)(const void *)jit->tmp_code;
    uint64_t *dst64 = (uint64_t *)(void *)dst;
    for (size_t i = 0; i < qwords; i++) dst64[i] = src64[i];
    for (size_t i = qwords << 3; i < n; i++) dst[i] = jit->tmp_code[i];

    jit->code_pos = start_pos + em.pos;
    jit->stats.code_bytes_used = jit->code_pos;
    jit->stats.blocks_compiled++;

    uint32_t pa_page = pa_start & 0xFFFFF000U;
    slot->va_pc = va_start;
    slot->pa_pc = pa_start;
    slot->pa_min = pa_page + (va_min - dec.page_va);
    slot->pa_end = pa_page + (va_max - dec.page_va);
    slot->insn_count = insn_count;
    slot->is_super = is_super;
    slot->valid = 1;
    slot->fn = (jit_block_fn_t)(void *)(jit->code_buf + start_pos);

    jit_slot_link(jit, slot_idx, pa_page);
    jit_mark_code_page(cpu, pa_page);
    return true;
}

bool m68060_jit_init(m68060_cpu_t *cpu) {
    if (!cpu) return false;
    if (cpu->jit) {
        cpu->jit_enabled = true;
        return true;
    }

    size_t hdr_sz = align_4k(sizeof(struct m68k_jit));
    size_t caps[3] = { JIT_CODE_CAP_BIG, JIT_CODE_CAP_MED, JIT_CODE_CAP_SML };
    uint8_t *base = NULL;
    size_t chosen_cap = 0;
    size_t chosen_total = 0;
    bool owned = false;

    for (int i = 0; i < 3; i++) {
        size_t total = hdr_sz + caps[i];
        if (cpu->host.alloc_exec) {
            base = (uint8_t *)cpu->host.alloc_exec(cpu->host.ctx, total);
            owned = false;
        } else {
#if defined(_WIN32)
            base = (uint8_t *)VirtualAlloc(NULL, total, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
            owned = true;
#elif defined(JIT_USE_MMAP)
            void *p = mmap(NULL, total, PROT_READ | PROT_WRITE | PROT_EXEC,
                           MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
            if (p != MAP_FAILED) {
                base = (uint8_t *)p;
                owned = true;
            }
#else
            base = NULL;
#endif
        }
        if (base) {
            chosen_cap = caps[i];
            chosen_total = total;
            break;
        }
    }
    if (!base) return false;

    jit_zero(base, hdr_sz);
    struct m68k_jit *jit = (struct m68k_jit *)(void *)base;
    jit_fill_ff(jit->page_head, sizeof(jit->page_head));
    jit_fill_ff(jit->slot_next, sizeof(jit->slot_next));
    jit_fill_ff(jit->slot_prev, sizeof(jit->slot_prev));
    jit->arena_base = base;
    jit->arena_size = chosen_total;
    jit->code_buf = base + hdr_sz;
    jit->code_cap = chosen_cap;
    jit->code_pos = 0;
    jit->owned_by_os = owned;
    jit->hot_thresh = 1U;
    jit->stats.code_bytes_cap = chosen_cap;
    jit->stats.active = true;

    cpu->jit = jit;
    cpu->jit_enabled = true;
    return true;
}

void m68060_jit_destroy(m68060_cpu_t *cpu) {
    if (!cpu || !cpu->jit) return;
    struct m68k_jit *jit = cpu->jit;
    m68060_jit_flush(cpu);
    cpu->jit = NULL;
    cpu->jit_enabled = false;
    if (jit->owned_by_os) {
#if defined(_WIN32)
        VirtualFree(jit->arena_base, 0, MEM_RELEASE);
#elif defined(JIT_USE_MMAP)
        munmap(jit->arena_base, jit->arena_size);
#endif
    }
}

void m68060_jit_flush(m68060_cpu_t *cpu) {
    if (!cpu || !cpu->jit) return;
    struct m68k_jit *jit = cpu->jit;
    jit_zero(jit->slots, sizeof(jit->slots));
    jit_zero(jit->way_rr, sizeof(jit->way_rr));
    jit_zero(jit->hot_cnt, sizeof(jit->hot_cnt));
    jit_fill_ff(jit->page_head, sizeof(jit->page_head));
    jit_fill_ff(jit->slot_next, sizeof(jit->slot_next));
    jit_fill_ff(jit->slot_prev, sizeof(jit->slot_prev));
    jit_zero(jit->code_page_bitmap, sizeof(jit->code_page_bitmap));
    jit->code_pos = 0;
    jit->stats.code_bytes_used = 0;
    jit->stats.flushes++;
    for (int s = 0; s < 2; s++) {
        for (uint32_t i = 0; i < M68K_ATC_SIZE; i++) {
            cpu->atc_w[s][i].flags &= (uint8_t)~ATC_JIT_CODE;
        }
    }
}

void m68060_jit_set_enabled(m68060_cpu_t *cpu, bool enabled) {
    if (!cpu) return;
    cpu->jit_enabled = (cpu->jit != NULL) && enabled;
    if (cpu->jit) cpu->jit->stats.active = cpu->jit_enabled;
}

void m68060_jit_set_threshold(m68060_cpu_t *cpu, uint32_t thresh) {
    if (!cpu || !cpu->jit) return;
    if (thresh < 1U) thresh = 1U;
    if (thresh > 255U) thresh = 255U;
    cpu->jit->hot_thresh = thresh;
}

void m68060_jit_get_stats(const m68060_cpu_t *cpu, m68k_jit_stats_t *out) {
    if (!out) return;
    jit_zero(out, sizeof(*out));
    if (!cpu || !cpu->jit) return;
    *out = cpu->jit->stats;
    out->active = cpu->jit_enabled;
}

bool m68060_jit_page_has_code(const m68060_cpu_t *cpu, uint32_t pa_page) {
    if (!cpu || !cpu->jit) return false;
    uint32_t pg = pa_page >> 12;
    if (pg >= JIT_MAX_PAGES) return false;
    return (cpu->jit->code_page_bitmap[pg >> 3] & (uint8_t)(1U << (pg & 7U))) != 0;
}

void m68060_jit_on_write(m68060_cpu_t *cpu, uint32_t pa, uint32_t size) {
    if (!cpu || !cpu->jit || size == 0) return;
    struct m68k_jit *jit = cpu->jit;
    uint32_t pg0 = pa >> 12;
    uint32_t pg1 = (pa + size - 1U) >> 12;
    bool hit0 = (pg0 < JIT_MAX_PAGES) && ((jit->code_page_bitmap[pg0 >> 3] & (uint8_t)(1U << (pg0 & 7U))) != 0);
    bool hit1 = (pg1 != pg0) && (pg1 < JIT_MAX_PAGES) && ((jit->code_page_bitmap[pg1 >> 3] & (uint8_t)(1U << (pg1 & 7U))) != 0);
    if (!hit0 && !hit1) return;

    uint64_t w_end = (uint64_t)pa + (uint64_t)size;
    bool invalidated = false;
    for (int pass = 0; pass < 2; pass++) {
        if (pass == 0 && !hit0) continue;
        if (pass == 1 && !hit1) continue;
        uint32_t pg = (pass == 0) ? pg0 : pg1;
        uint16_t idx = jit->page_head[pg];
        while (idx != JIT_NONE) {
            uint16_t next = jit->slot_next[idx];
            jit_slot_t *s = &jit->slots[idx >> 2][idx & 3U];
            if (s->valid && (uint64_t)s->pa_min < w_end && (uint64_t)pa < (uint64_t)s->pa_end) {
                jit_slot_unlink(cpu, idx);
                invalidated = true;
            }
            idx = next;
        }
    }
    if (invalidated) jit->stats.flushes++;
}

void m68060_jit_note_interp(m68060_cpu_t *cpu) {
    if (cpu && cpu->jit) cpu->jit->stats.interp_insns++;
}

uint64_t m68060_jit_exec_block(m68060_cpu_t *cpu, uint64_t max_insns) {
    if (!cpu || !cpu->jit || !cpu->jit_enabled || max_insns == 0) return 0;
    struct m68k_jit *jit = cpu->jit;

    uint8_t sup = (cpu->sr & M68K_SR_S) ? 1U : 0U;
    uint32_t va = cpu->pc;
    uint32_t page_va = va & 0xFFFFF000U;
    uint32_t idx = (va >> 12) & (M68K_ATC_SIZE - 1U);
    const m68k_atc_entry_t *ent = &cpu->atc_r[sup][idx];

    /* Require warm RAM-backed ATC entry with zero side effects */
    if ((ent->flags & (ATC_VALID | ATC_MMIO)) != ATC_VALID) return 0;
    if (!sup && (ent->flags & ATC_SUPERV)) return 0;
    if (ent->va_tag != page_va || !ent->host_ptr) return 0;

    uint32_t pa = ent->pa_base | (va & 0xFFFU);
    uint32_t set = jit_hash(va, pa, sup);
    jit_slot_t *slot = NULL;
    for (uint32_t w = 0; w < JIT_CACHE_WAYS; w++) {
        jit_slot_t *s = &jit->slots[set][w];
        if (s->valid && s->va_pc == va && s->pa_pc == pa && s->is_super == sup) {
            slot = s;
            break;
        }
    }
    if (!slot) {
        if (jit->hot_thresh > 1U) {
            if (jit->hot_cnt[set] < 255U) jit->hot_cnt[set]++;
            if ((uint32_t)jit->hot_cnt[set] < jit->hot_thresh) return 0;
        }
        uint32_t victim = JIT_CACHE_WAYS;
        for (uint32_t w = 0; w < JIT_CACHE_WAYS; w++) {
            if (!jit->slots[set][w].valid) { victim = w; break; }
        }
        if (victim == JIT_CACHE_WAYS) {
            victim = jit->way_rr[set];
            jit->way_rr[set] = (uint8_t)((victim + 1U) & (JIT_CACHE_WAYS - 1U));
        }
        uint32_t slot_idx = set * JIT_CACHE_WAYS + victim;
        slot = &jit->slots[set][victim];
        if (slot->valid) jit_slot_unlink(cpu, slot_idx);
        if (!jit_compile_block(cpu, va, pa, ent->host_ptr, sup, slot_idx)) return 0;
    }

    if (max_insns < (uint64_t)slot->insn_count) return 0;

    uint64_t budget = (max_insns > JIT_LOOP_BUDGET) ? JIT_LOOP_BUDGET : max_insns;
    uint64_t ran = slot->fn(cpu, budget);
    if (ran > 0) {
        jit->stats.jit_hits++;
        jit->stats.jit_insns += ran;
    }
    return ran;
}

#else /* Non-x86_64 fallback stubs */

bool     m68060_jit_init(m68060_cpu_t *cpu) { (void)cpu; return false; }
void     m68060_jit_destroy(m68060_cpu_t *cpu) { (void)cpu; }
void     m68060_jit_flush(m68060_cpu_t *cpu) { (void)cpu; }
void     m68060_jit_set_enabled(m68060_cpu_t *cpu, bool enabled) { (void)cpu; (void)enabled; }
void     m68060_jit_set_threshold(m68060_cpu_t *cpu, uint32_t thresh) { (void)cpu; (void)thresh; }
void     m68060_jit_get_stats(const m68060_cpu_t *cpu, m68k_jit_stats_t *out) {
    (void)cpu;
    if (out) {
        uint8_t *p = (uint8_t *)out;
        for (size_t i = 0; i < sizeof(*out); i++) p[i] = 0;
    }
}
bool     m68060_jit_page_has_code(const m68060_cpu_t *cpu, uint32_t pa_page) { (void)cpu; (void)pa_page; return false; }
void     m68060_jit_on_write(m68060_cpu_t *cpu, uint32_t pa, uint32_t size) { (void)cpu; (void)pa; (void)size; }
void     m68060_jit_note_interp(m68060_cpu_t *cpu) { (void)cpu; }
uint64_t m68060_jit_exec_block(m68060_cpu_t *cpu, uint64_t max_insns) { (void)cpu; (void)max_insns; return 0; }

#endif
