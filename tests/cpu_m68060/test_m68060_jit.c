#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <time.h>
#include "m68060.h"

#define RAM_SZ (4U * 1024U * 1024U)
static uint8_t g_ram_i[RAM_SZ];
static uint8_t g_ram_j[RAM_SZ];
static m68060_cpu_t g_ci, g_cj;
static int g_tests = 0, g_fails = 0;

#define CHECK(cond, msg) do { \
    g_tests++; \
    if (!(cond)) { fprintf(stderr, "FAIL: %s (line %d)\n", msg, __LINE__); g_fails++; } \
} while (0)

static double mono_sec(void) {
#if defined(_WIN32)
    return (double)clock() / (double)CLOCKS_PER_SEC;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
#endif
}

static uint8_t *p2h_i(void *ctx, uint32_t pa, uint32_t sz, bool *ro) {
    (void)ctx;
    if (pa < RAM_SZ && (uint64_t)pa + sz <= RAM_SZ) { if (ro) *ro = false; return g_ram_i + pa; }
    return NULL;
}
static uint8_t *p2h_j(void *ctx, uint32_t pa, uint32_t sz, bool *ro) {
    (void)ctx;
    if (pa < RAM_SZ && (uint64_t)pa + sz <= RAM_SZ) { if (ro) *ro = false; return g_ram_j + pa; }
    return NULL;
}

static void w16(uint8_t *m, uint32_t a, uint16_t v) { m[a] = (uint8_t)(v >> 8); m[a + 1] = (uint8_t)v; }
static void w32(uint8_t *m, uint32_t a, uint32_t v) {
    m[a] = (uint8_t)(v >> 24); m[a + 1] = (uint8_t)(v >> 16);
    m[a + 2] = (uint8_t)(v >> 8); m[a + 3] = (uint8_t)v;
}
static uint32_t r32(const uint8_t *m, uint32_t a) {
    return ((uint32_t)m[a] << 24) | ((uint32_t)m[a + 1] << 16) | ((uint32_t)m[a + 2] << 8) | m[a + 3];
}

typedef struct {
    uint8_t *mem;
    uint32_t p;
} asm_t;

static void ew16(asm_t *a, uint16_t v) { w16(a->mem, a->p, v); a->p += 2; }
static void ew32(asm_t *a, uint32_t v) { w32(a->mem, a->p, v); a->p += 4; }

static void setup_pair(uint32_t pc, uint32_t ssp) {
    m68060_jit_destroy(&g_cj);
    memset(g_ram_i, 0, sizeof(g_ram_i));
    memset(g_ram_j, 0, sizeof(g_ram_j));
    w32(g_ram_i, 0, ssp); w32(g_ram_i, 4, pc);
    w32(g_ram_j, 0, ssp); w32(g_ram_j, 4, pc);
    m68k_host_ops_t oi = { p2h_i, NULL, NULL, NULL, NULL, NULL, NULL };
    m68k_host_ops_t oj = { p2h_j, NULL, NULL, NULL, NULL, NULL, NULL };
    m68060_init(&g_ci, &oi);
    m68060_init(&g_cj, &oj);
    bool j_ok = m68060_jit_init(&g_cj);
#if defined(__x86_64__) || defined(_M_X64)
    CHECK(j_ok, "m68060_jit_init succeeds on x86_64");
#else
    (void)j_ok;
#endif
}

static void sync_ram(void) {
    memcpy(g_ram_j, g_ram_i, sizeof(g_ram_i));
}

static void assert_equiv(const char *name) {
    bool ok = true;
    for (int i = 0; i < 8; i++) {
        if (g_ci.d[i] != g_cj.d[i]) {
            fprintf(stderr, "MISMATCH [%s] D%d: interp=0x%08x jit=0x%08x\n", name, i, g_ci.d[i], g_cj.d[i]);
            ok = false;
        }
        if (g_ci.a[i] != g_cj.a[i]) {
            fprintf(stderr, "MISMATCH [%s] A%d: interp=0x%08x jit=0x%08x\n", name, i, g_ci.a[i], g_cj.a[i]);
            ok = false;
        }
    }
    if (g_ci.pc != g_cj.pc) {
        fprintf(stderr, "MISMATCH [%s] PC: interp=0x%08x jit=0x%08x\n", name, g_ci.pc, g_cj.pc);
        ok = false;
    }
    if (g_ci.sr != g_cj.sr) {
        fprintf(stderr, "MISMATCH [%s] SR: interp=0x%04x jit=0x%04x\n", name, g_ci.sr, g_cj.sr);
        ok = false;
    }
    if (g_ci.insns != g_cj.insns) {
        fprintf(stderr, "MISMATCH [%s] insns: interp=%llu jit=%llu\n",
                name, (unsigned long long)g_ci.insns, (unsigned long long)g_cj.insns);
        ok = false;
    }
    if (memcmp(g_ram_i, g_ram_j, 0x10000) != 0) {
        for (uint32_t a = 0; a < 0x10000; a++) {
            if (g_ram_i[a] != g_ram_j[a]) {
                fprintf(stderr, "MISMATCH [%s] RAM[0x%04x]: interp=0x%02x jit=0x%02x\n",
                        name, a, g_ram_i[a], g_ram_j[a]);
                break;
            }
        }
        ok = false;
    }
    CHECK(ok, name);
}

static void run_pair(uint64_t max_insns) {
    m68060_run(&g_ci, max_insns);
    m68060_run(&g_cj, max_insns);
}

/* 1. ALU + CCR bit-exact flags across .B/.W/.L including overflow, borrow, and X preservation */
static void test_alu_ccr(void) {
    setup_pair(0x1000, 0x00010000);
    asm_t a = { g_ram_i, 0x1000 };
    ew16(&a, 0x203C); ew32(&a, 0x7FFFFFFFU); /* MOVE.L #0x7FFFFFFF, D0 */
    ew16(&a, 0x5280);                         /* ADDQ.L #1, D0 -> V=1,N=1,C=0,X=0 */
    ew16(&a, 0x223C); ew32(&a, 0x80000000U); /* MOVE.L #0x80000000, D1 */
    ew16(&a, 0x5381);                         /* SUBQ.L #1, D1 -> V=1,N=0,C=0,X=0 */
    ew16(&a, 0x7400);                         /* MOVEQ #0, D2 */
    ew16(&a, 0x5302);                         /* SUBQ.B #1, D2 -> C=1,X=1,N=1,D2=0xFF */
    ew16(&a, 0xB43C); ew16(&a, 0x00FF);      /* CMPI.B #0xFF, D2 -> Z=1,C=0, X stays 1! */
    ew16(&a, 0x0242); ew16(&a, 0x00F0);      /* ANDI.W #0x00F0, D2 -> X stays 1! */
    ew16(&a, 0x0002); ew16(&a, 0x000F);      /* ORI.B #0x0F, D2 */
    ew16(&a, 0x0A82); ew32(&a, 0x123456FFU); /* EORI.L #0x123456FF, D2 */
    ew16(&a, 0x4402);                         /* NEG.B D2 */
    ew16(&a, 0x4642);                         /* NOT.W D2 */
    ew16(&a, 0x4A82);                         /* TST.L D2 */
    ew16(&a, 0x4242);                         /* CLR.W D2 -> Z=1,N=V=C=0, X stays */
    ew16(&a, 0x0683); ew32(&a, 0x00001234U); /* ADDI.L #0x1234, D3 */
    ew16(&a, 0x0443); ew16(&a, 0x2000);      /* SUBI.W #0x2000, D3 -> borrow C=1,X=1 */
    ew16(&a, 0x41F8); ew16(&a, 0x2000);      /* LEA ($2000).W, A0 */
    ew16(&a, 0x2080);                         /* MOVE.L D0, (A0) */
    ew16(&a, 0x4450);                         /* NEG.W (A0) -> check CF preserved across rol cx,8 */
    ew16(&a, 0x5250);                         /* ADDQ.W #1, (A0) */
    ew16(&a, 0x0650); ew16(&a, 0xFFFF);      /* ADDI.W #0xFFFF, (A0) -> carry C=1,X=1 */
    ew16(&a, 0xD050);                         /* ADD.W (A0), D0 */
    ew16(&a, 0x9150);                         /* SUB.W D0, (A0) */
    ew16(&a, 0x4E72); ew16(&a, 0x2700);      /* STOP */
    sync_ram();
    run_pair(200);
    assert_equiv("test_alu_ccr");
    CHECK((g_cj.sr & M68K_SR_X) != 0 || (g_ci.sr & M68K_SR_X) == 0, "X flag matches");
    /* Dedicated CMP X-preservation check */
    setup_pair(0x1000, 0x00010000);
    a.p = 0x1000;
    ew16(&a, 0x7000); /* MOVEQ #0, D0 */
    ew16(&a, 0x5380); /* SUBQ.L #1, D0 -> C=1,X=1 */
    ew16(&a, 0x7205); /* MOVEQ #5, D1 */
    ew16(&a, 0xB201); /* CMP.B D1, D1 -> C=0, Z=1, X MUST STAY 1! */
    sync_ram();
    run_pair(4);
    assert_equiv("test_cmp_preserves_x");
    CHECK((g_cj.sr & M68K_SR_X) != 0 && (g_cj.sr & M68K_SR_C) == 0 && (g_cj.sr & M68K_SR_Z) != 0,
          "CMP preserves X=1 while setting Z=1 C=0");
}

/* 2. Data movement & addressing modes (MOVEA, LEA, SWAP, EXT*, EXG, byte A7, indexed, mem->mem) */
static void test_moves_eas(void) {
    setup_pair(0x1000, 0x00010000);
    asm_t a = { g_ram_i, 0x1000 };
    ew16(&a, 0x70FB);                         /* MOVEQ #-5, D0 */
    ew16(&a, 0x203C); ew32(&a, 0x123456FBU); /* MOVE.L #0x123456FB, D0 */
    ew16(&a, 0x287C); ew32(&a, 0xDEADBEEFU); /* MOVEA.L #0xDEADBEEF, A4 (sentinel) */
    ew16(&a, 0x49C0);                         /* EXTB.L D0 -> 0xFFFFFFFB */
    ew16(&a, 0x4880);                         /* EXT.W D0 */
    ew16(&a, 0x48C0);                         /* EXT.L D0 */
    ew16(&a, 0x4840);                         /* SWAP D0 */
    ew16(&a, 0x307C); ew16(&a, 0x8000);      /* MOVEA.W #0x8000, A0 -> 0xFFFF8000, CCR untouched */
    ew16(&a, 0xC148);                         /* EXG A0, A0 (actually D0/A0? 0xC188=D0/A0, 0xC148=A0/A0) */
    ew16(&a, 0xC189);                         /* EXG D0, A1 */
    ew16(&a, 0x41F9); ew32(&a, 0x00002000U); /* LEA $2000, A0 */
    ew16(&a, 0x43F9); ew32(&a, 0x00002100U); /* LEA $2100, A1 */
    ew16(&a, 0x20FC); ew32(&a, 0xCAFEBABEU); /* MOVE.L #0xCAFEBABE, (A0)+ */
    ew16(&a, 0x20FC); ew32(&a, 0x11223344U); /* MOVE.L #0x11223344, (A0)+ */
    ew16(&a, 0x41F9); ew32(&a, 0x00002000U); /* LEA $2000, A0 */
    ew16(&a, 0x22D8);                         /* MOVE.L (A0)+, (A1)+ */
    ew16(&a, 0x7401);                         /* MOVEQ #1, D2 */
    ew16(&a, 0x2630); ew16(&a, 0x2C00);      /* MOVE.L 0(A0, D2.L*4), D3? idx=0x2A00 */
    /* Byte push/pop on A7 MUST step by 2! */
    ew16(&a, 0x1F3C); ew16(&a, 0x00AB);      /* MOVE.B #0xAB, -(A7) */
    ew16(&a, 0x1A1F);                         /* MOVE.B (A7)+, D5 */
    /* (d16, PC) read */
    ew16(&a, 0x2C3A); ew16(&a, 0x0004);      /* MOVE.L (pc+4), D6 */
    ew16(&a, 0x4E72); ew16(&a, 0x2700);      /* STOP */
    ew32(&a, 0x55667788U);
    sync_ram();
    run_pair(200);
    assert_equiv("test_moves_eas");
    CHECK(g_cj.a[4] == 0xDEADBEEFU, "EXTB.L does not clobber A4");
    CHECK(r32(g_ram_j, 0x2100) == 0xCAFEBABEU, "mem->mem MOVE.L (A0)+, (A1)+");
    CHECK(g_cj.a[7] == 0x00010000U, "A7 byte push/pop keeps even alignment");
}

/* 3. Shifts (LSL/LSR/ASR/ASL#1 + ASL#3 interpreter fallback) and MULU.W/MULS.W */
static void test_shifts_mul(void) {
    setup_pair(0x1000, 0x00010000);
    asm_t a = { g_ram_i, 0x1000 };
    ew16(&a, 0x203C); ew32(&a, 0x80001235U);
    ew16(&a, 0xE288); /* LSR.L #1, D0 -> C=1,X=1 */
    ew16(&a, 0xE388); /* LSL.L #1, D0 */
    ew16(&a, 0xE880); /* ASR.L #4, D0 */
    ew16(&a, 0xE180); /* ASL.L #8, D0 (fallback to interp) */
    ew16(&a, 0xE380); /* ASL.L #1, D0 */
    ew16(&a, 0x223C); ew32(&a, 0x40000000U);
    ew16(&a, 0xE381); /* ASL.L #1, D1 -> V=1! */
    ew16(&a, 0x343C); ew16(&a, 0xFFFE); /* -2 */
    ew16(&a, 0xC5FC); ew16(&a, 0x0007); /* MULS.W #7, D2 -> -14 */
    ew16(&a, 0x363C); ew16(&a, 0xFFFF); /* 65535 */
    ew16(&a, 0xC6FC); ew16(&a, 0xFFFF); /* MULU.W #65535, D3 -> 0xFFFE0001 */
    ew16(&a, 0x4E72); ew16(&a, 0x2700);
    sync_ram();
    run_pair(200);
    assert_equiv("test_shifts_mul");
    CHECK(g_cj.d[2] == (uint32_t)-14, "MULS.W -2 * 7 == -14");
    CHECK(g_cj.d[3] == 0xFFFE0001U, "MULU.W 65535 * 65535 == 0xFFFE0001");
}

/* 4. All 16 Bcc condition codes and self-looping DBcc (preserving upper 16 bits) */
static void test_bcc_dbcc(void) {
    setup_pair(0x1000, 0x00010000);
    asm_t a = { g_ram_i, 0x1000 };
    ew16(&a, 0x203C); ew32(&a, 0xABCD0005U); /* upper 16 bits 0xABCD must survive DBRA! */
    ew16(&a, 0x7200);                         /* MOVEQ #0, D1 */
    uint32_t loop = a.p;
    ew16(&a, 0x5281);                         /* ADDQ.L #1, D1 */
    ew16(&a, 0x51C8); ew16(&a, (uint16_t)(int16_t)(loop - a.p)); /* DBRA D0, loop */
    /* Test signed comparisons LT/LE/GT/GE/HI/LS/CS/CC/EQ/NE/MI/PL/VS/VC */
    ew16(&a, 0x7400); /* D2 bitmask of taken branches */
    for (int cc = 2; cc <= 15; cc++) {
        ew16(&a, 0x76FE); /* MOVEQ #-2, D3 */
        ew16(&a, 0xB63C); ew16(&a, 0x0003); /* CMP.B #3, D3 (-2 < 3 signed, 0xFE > 3 unsigned) */
        ew16(&a, (uint16_t)(0x6000U | (cc << 8) | 0x02)); /* Bcc.S +2 (skip next) */
        ew16(&a, 0x5282); /* ADDQ.L #1, D2 (not taken) */
        ew16(&a, 0xE38A); /* LSL.L #1, D2 */
    }
    ew16(&a, 0x4E72); ew16(&a, 0x2700);
    sync_ram();
    run_pair(1000);
    assert_equiv("test_bcc_dbcc");
    CHECK(g_cj.d[1] == 6, "DBRA D0=5 ran 6 iterations");
    CHECK((g_cj.d[0] & 0xFFFF0000U) == 0xABCD0000U, "DBRA preserves upper 16 bits of D0");
}

/* 5. Recursive BSR/LINK.W/UNLK/RTS computing fib(15) == 610 */
static void test_fib_calls(void) {
    setup_pair(0x1000, 0x00010000);
    asm_t a = { g_ram_i, 0x1000 };
    ew16(&a, 0x700F); /* MOVEQ #15, D0 */
    ew16(&a, 0x6100); ew16(&a, 0x0006); /* BSR.W fib (0x1008) */
    ew16(&a, 0x4E72); ew16(&a, 0x2700); /* STOP (0x1006) */
    /* fib(n in D0 -> D0) at 0x1008? actually 0x1002+2=0x1004+6=0x100A */
    uint32_t fib = a.p;
    w16(g_ram_i, 0x1004, (uint16_t)(int16_t)(fib - 0x1004));
    ew16(&a, 0x4E56); ew16(&a, 0xFFFC); /* LINK.W A6, #-4 */
    ew16(&a, 0x0C80); ew32(&a, 2);      /* CMPI.L #2, D0 */
    uint32_t br_base = a.p;
    ew16(&a, 0x6D00); ew16(&a, 0x0000); /* BLT.W ret */
    ew16(&a, 0x2D40); ew16(&a, 0xFFFC); /* MOVE.L D0, -4(A6) */
    ew16(&a, 0x5380);                   /* SUBQ.L #1, D0 */
    ew16(&a, 0x6100); ew16(&a, (uint16_t)(int16_t)(fib - a.p)); /* BSR fib(n-1) */
    ew16(&a, 0x2F00);                   /* MOVE.L D0, -(A7) */
    ew16(&a, 0x202E); ew16(&a, 0xFFFC); /* MOVE.L -4(A6), D0 */
    ew16(&a, 0x5580);                   /* SUBQ.L #2, D0 */
    ew16(&a, 0x6100); ew16(&a, (uint16_t)(int16_t)(fib - a.p)); /* BSR fib(n-2) */
    ew16(&a, 0xD09F);                   /* ADD.L (A7)+, D0 */
    uint32_t ret = a.p;
    w16(g_ram_i, br_base + 2, (uint16_t)(int16_t)(ret - (br_base + 2)));
    ew16(&a, 0x4E5E);                   /* UNLK A6 */
    ew16(&a, 0x4E75);                   /* RTS */
    sync_ram();
    run_pair(50000);
    assert_equiv("test_fib_calls");
    CHECK(g_cj.d[0] == 610, "Recursive fib(15) == 610");
}

/* 6. Exact max_insns budget stepping on self-looping block */
static void test_exact_budget(void) {
    setup_pair(0x1000, 0x00010000);
    asm_t a = { g_ram_i, 0x1000 };
    ew16(&a, 0x7E63); /* MOVEQ #99, D7 */
    uint32_t loop = a.p;
    ew16(&a, 0x5280); /* ADDQ.L #1, D0 */
    ew16(&a, 0x5281); /* ADDQ.L #1, D1 */
    ew16(&a, 0x51CF); ew16(&a, (uint16_t)(int16_t)(loop - a.p)); /* DBRA D7, loop */
    ew16(&a, 0x4E72); ew16(&a, 0x2700);
    sync_ram();
    uint64_t steps[] = { 1, 3, 7, 13, 100, 500 };
    for (size_t i = 0; i < sizeof(steps) / sizeof(steps[0]); i++) {
        run_pair(steps[i]);
        assert_equiv("test_exact_budget_step");
    }
}

/* 7. Self-modifying code invalidation (both cold atc_w and warm atc_w) */
static void test_smc_invalidation(void) {
    setup_pair(0x1000, 0x00010000);
    asm_t a = { g_ram_i, 0x1000 };
    /* Warm atc_w on code page $1000 first by writing dummy word at $1800 */
    ew16(&a, 0x31FC); ew16(&a, 0x1234); ew16(&a, 0x1800); /* MOVE.W #0x1234, ($1800).W */
    uint32_t func = a.p;
    ew16(&a, 0x5280); /* ADDQ.L #1, D0 (will be patched to ADDQ.L #5, D0 = 0x5A80) */
    ew16(&a, 0x4E75); /* RTS */
    /* Main calls func, patches opcode at func, calls func again! */
    uint32_t entry = a.p;
    w32(g_ram_i, 4, entry);
    ew16(&a, 0x7000);                         /* MOVEQ #0, D0 */
    ew16(&a, 0x31FC); ew16(&a, 0x1234); ew16(&a, 0x1800); /* warm atc_w on page $1000 */
    ew16(&a, 0x6100); ew16(&a, (uint16_t)(int16_t)(func - a.p)); /* call 1 -> D0=1 */
    ew16(&a, 0x31FC); ew16(&a, 0x5A80); ew16(&a, (uint16_t)func); /* patch ADDQ #5, D0! */
    ew16(&a, 0x6100); ew16(&a, (uint16_t)(int16_t)(func - a.p)); /* call 2 -> D0=6 */
    ew16(&a, 0x4E72); ew16(&a, 0x2700);
    sync_ram();
    g_ci.pc = g_cj.pc = entry;
    run_pair(500);
    assert_equiv("test_smc_invalidation");
    CHECK(g_cj.d[0] == 6, "SMC patch ADDQ #1 -> #5 yields D0 == 6");
    m68k_jit_stats_t js;
    m68060_jit_get_stats(&g_cj, &js);
    if (js.flushes < 1) {
        fprintf(stderr, "SMC stats: blocks=%llu hits=%llu jit_insns=%llu interp=%llu flushes=%llu\n",
                (unsigned long long)js.blocks_compiled, (unsigned long long)js.jit_hits,
                (unsigned long long)js.jit_insns, (unsigned long long)js.interp_insns,
                (unsigned long long)js.flushes);
    }
    CHECK(js.flushes >= 1, "SMC invalidation recorded flush");
}

/* 8. Cross-page 32-bit read/write bailout ($2FFE straddling $2000/$3000) */
static void test_cross_page(void) {
    setup_pair(0x1000, 0x00010000);
    asm_t a = { g_ram_i, 0x1000 };
    ew16(&a, 0x41F8); ew16(&a, 0x2FFE);
    ew16(&a, 0x203C); ew32(&a, 0x11223344U);
    ew16(&a, 0x2080); /* MOVE.L D0, ($2FFE) -> straddles page boundary */
    ew16(&a, 0x2210); /* MOVE.L ($2FFE), D1 */
    ew16(&a, 0x4E72); ew16(&a, 0x2700);
    sync_ram();
    run_pair(100);
    assert_equiv("test_cross_page");
    CHECK(g_cj.d[1] == 0x11223344U, "Cross-page MOVE.L == 0x11223344");
}

/* 9. MMU enabled + User WP=1 COW Format $4 Access Fault bailout (pre-commit A0!) */
static void test_mmu_cow_fault(void) {
    setup_pair(0x1000, 0x00010000);
    /* Page tables: Root @ 0x20000, Ptr @ 0x21000, Page @ 0x22000 */
    w32(g_ram_i, 0x20000 + 0 * 4, 0x21000 | 3); /* ri=0 -> 0x21000 (resident) */
    w32(g_ram_i, 0x21000 + 0 * 4, 0x22000 | 3); /* pi=0 -> 0x22000 (resident) */
    /* Map VA 0x00000000..0x0001FFFF identity RW (user accessible) */
    for (uint32_t p = 0; p < 32; p++) {
        w32(g_ram_i, 0x22000 + p * 4, (p << 12) | 1);
    }
    /* Map VA 0x00005000 WP=1 (bit 2 = COW!) */
    w32(g_ram_i, 0x22000 + 5 * 4, 0x00005000U | 0x05U);
    /* Access fault handler (vector 2 = 0x0008) -> stops cleanly */
    w32(g_ram_i, 0x0008, 0x00003000U);
    asm_t fh = { g_ram_i, 0x3000 };
    ew16(&fh, 0x4E72); ew16(&fh, 0x2700);

    asm_t a = { g_ram_i, 0x1000 };
    ew16(&a, 0x203C); ew32(&a, 0x00020000U);
    ew16(&a, 0x4E7B); ew16(&a, 0x0806); /* MOVEC D0, URP */
    ew16(&a, 0x4E7B); ew16(&a, 0x0807); /* MOVEC D0, SRP */
    ew16(&a, 0x203C); ew32(&a, 0x00008000U);
    ew16(&a, 0x4E7B); ew16(&a, 0x0003); /* MOVEC D0, TC (enable MMU!) */
    ew16(&a, 0x41F8); ew16(&a, 0x5000); /* LEA $5000, A0 */
    ew16(&a, 0x223C); ew32(&a, 0xDEADBEEFU);
    /* Drop to user mode via RTE? Or test directly via WP in supervisor (68060 checks W bit in sup too!) */
    ew16(&a, 0x20C1); /* MOVE.L D1, (A0)+ -> MUST fault with Format $4, FSLW_WP, A0 STILL 0x5000! */
    ew16(&a, 0x4E72); ew16(&a, 0x2700);
    sync_ram();
    run_pair(200);
    CHECK(g_cj.a[0] == 0x5000U && g_ci.a[0] == 0x5000U, "COW fault did not prematurely increment A0");
    CHECK(g_cj.bus_error_addr == 0x5000U, "COW fault FA == 0x5000");
    CHECK((g_cj.bus_error_fslw & (FSLW_WP | FSLW_WRITE)) == (FSLW_WP | FSLW_WRITE),
          "COW fault FSLW has WP|WRITE");
    CHECK(g_cj.a[7] == 0x00010000U - 16U, "Format $4 frame is 16 bytes on SSP");
    CHECK((r32(g_ram_j, g_cj.a[7] + 6) >> 16) == 0x4008U, "Format $4 frame header is 0x4008");
}

/* 10. Trace (SR.T1) and Pending Interrupt yield */
static void test_trace_and_irq_yield(void) {
    setup_pair(0x1000, 0x00010000);
    w32(g_ram_i, VEC_AUTO_IRQ_BASE * 4 + 6 * 4, 0x00003100U);
    asm_t ih = { g_ram_i, 0x3100 };
    ew16(&ih, 0x5285); /* ADDQ.L #1, D5 */
    ew16(&ih, 0x4E73); /* RTE */
    asm_t a = { g_ram_i, 0x1000 };
    ew16(&a, 0x46FC); ew16(&a, 0x2000); /* MOVE #0x2000, SR (IPL=0) */
    uint32_t loop = a.p;
    ew16(&a, 0x5280); /* ADDQ.L #1, D0 */
    ew16(&a, 0x51C9); ew16(&a, (uint16_t)(int16_t)(loop - a.p));
    ew16(&a, 0x4E72); ew16(&a, 0x2700);
    sync_ram();
    g_ci.d[1] = g_cj.d[1] = 1000;
    run_pair(20);
    m68060_set_irq(&g_ci, 6);
    m68060_set_irq(&g_cj, 6);
    run_pair(20);
    assert_equiv("test_irq_yield");
    CHECK(g_cj.d[5] == 1, "IRQ level 6 delivered promptly from JIT loop");

    /* Trace SR.T1 yields cleanly to interpreter (zero JIT instructions run while T1=1) */
    m68k_jit_stats_t js_before, js_after;
    m68060_jit_get_stats(&g_cj, &js_before);
    g_ci.sr |= M68K_SR_T1;
    g_cj.sr |= M68K_SR_T1;
    run_pair(10);
    m68060_jit_get_stats(&g_cj, &js_after);
    assert_equiv("test_trace_yield");
    CHECK(js_after.jit_insns == js_before.jit_insns &&
          js_after.interp_insns == js_before.interp_insns + 10ULL,
          "SR.T1 yields all 10 instructions to interpreter");
}

/* 11. Performance Benchmark: 2M-iteration compute + memory transform loop */
static void test_benchmark(void) {
    setup_pair(0x1000, 0x00010000);
    asm_t a = { g_ram_i, 0x1000 };
    /* Process 256-word buffer repeatedly for 2,000,000 inner iterations */
    ew16(&a, 0x2E3C); ew32(&a, 2000000U);      /* outer/inner count = 2,000,000 via BNE */
    ew16(&a, 0x41F9); ew32(&a, 0x00020000U);   /* A0 = src */
    ew16(&a, 0x43F9); ew32(&a, 0x00021000U);   /* A1 = dst */
    ew16(&a, 0x7000);                           /* D0 = checksum */
    ew16(&a, 0x763F);                           /* D3 = 63 mask */
    uint32_t loop = a.p;
    ew16(&a, 0x2210);                           /* MOVE.L (A0), D1 */
    ew16(&a, 0xD287);                           /* ADD.L D7, D1 */
    ew16(&a, 0xE289);                           /* LSR.L #1, D1 */
    ew16(&a, 0xD081);                           /* ADD.L D1, D0 */
    ew16(&a, 0x2281);                           /* MOVE.L D1, (A1) */
    ew16(&a, 0x5387);                           /* SUBQ.L #1, D7 */
    ew16(&a, 0x6600); ew16(&a, (uint16_t)(int16_t)(loop - a.p)); /* BNE.W loop */
    ew16(&a, 0x4E72); ew16(&a, 0x2700);
    w32(g_ram_i, 0x20000, 0x12345678U);
    sync_ram();

    double t0 = mono_sec();
    m68060_run(&g_ci, 20000000ULL);
    double ti = mono_sec() - t0;

    double t1 = mono_sec();
    m68060_run(&g_cj, 20000000ULL);
    double tj = mono_sec() - t1;

    assert_equiv("test_benchmark");
    m68k_jit_stats_t js;
    m68060_jit_get_stats(&g_cj, &js);
    double speedup = (tj > 1e-6) ? (ti / tj) : 999.0;
    double total = (double)(js.jit_insns + js.interp_insns);
    double ratio = (total > 0.0) ? ((double)js.jit_insns / total) : 0.0;
    printf("[68060-JIT Bench] 2M iters (%llu insns): interp=%.4fs jit=%.4fs speedup=%.2fx jit_ratio=%.2f%% blocks=%llu hits=%llu\n",
           (unsigned long long)g_cj.insns, ti, tj, speedup, ratio * 100.0,
           (unsigned long long)js.blocks_compiled, (unsigned long long)js.jit_hits);
#if defined(__x86_64__) || defined(_M_X64)
    CHECK(speedup >= 3.0, "JIT speedup >= 3.0x on x86_64");
    CHECK(ratio >= 0.95, "JIT instruction ratio >= 95%");
#endif
}

/* 12. GCC rotated loop superblock: body; BRA.S cond; cond: CMP.L D0,D1; BGT.S body */
static void test_rotated_superblock(void) {
    setup_pair(0x1000, 0x00010000);
    asm_t a = { g_ram_i, 0x1000 };
    ew16(&a, 0x41F9); ew32(&a, 0x00004000U); /* LEA $4000, A0 */
    ew16(&a, 0x7000);                         /* MOVEQ #0, D0 */
    ew16(&a, 0x7264);                         /* MOVEQ #100, D1 */
    ew16(&a, 0x243C); ew32(&a, 0xAABBCCDDU);  /* MOVE.L #0xAABBCCDD, D2 */
    uint32_t cond = a.p;
    ew16(&a, 0xB280);                         /* CMP.L D0, D1 (D1 - D0) */
    uint32_t bgt_pos = a.p;
    ew16(&a, 0x6E00);                         /* BGT.S body (patched below) */
    ew16(&a, 0x4E72); ew16(&a, 0x2700);       /* STOP */
    uint32_t body = a.p;
    w16(g_ram_i, bgt_pos, (uint16_t)(0x6E00U | (uint8_t)(int8_t)(body - (bgt_pos + 2))));
    ew16(&a, 0x20C2);                         /* MOVE.L D2, (A0)+ */
    ew16(&a, 0x5280);                         /* ADDQ.L #1, D0 */
    uint32_t bra_pos = a.p;
    ew16(&a, (uint16_t)(0x6000U | (uint8_t)(int8_t)(cond - (bra_pos + 2)))); /* BRA.S cond */
    sync_ram();

    uint64_t steps[] = { 1, 3, 7, 50, 500, 1000 };
    for (size_t i = 0; i < sizeof(steps) / sizeof(steps[0]); i++) {
        run_pair(steps[i]);
        assert_equiv("test_rotated_superblock_step");
    }
    CHECK(g_cj.d[0] == 100 && g_cj.a[0] == 0x4000U + 400U,
          "Rotated loop filled 100 longs cleanly");

    /* Verify SMC write on the cond side (lower address than body!) invalidates the superblock */
    m68k_jit_stats_t j0, j1;
    m68060_jit_get_stats(&g_cj, &j0);
    /* Reset both CPUs to run body once, then patch cond from CMP.L D0,D1 (0xB280) to SUB.L D0,D1?
     * Even cleaner: patch cond (0xB280) -> CMPI/BGT -> BLE (0x6Fxx) so loop exits immediately! */
    g_ci.pc = g_cj.pc = body;
    g_ci.stopped = g_cj.stopped = false;
    g_ci.d[0] = g_cj.d[0] = 0;
    g_ci.d[1] = g_cj.d[1] = 10;
    run_pair(12); /* warms body->BRA->cond superblock */
    m68060_jit_get_stats(&g_cj, &j0);
    /* Overwrite cond's BGT.S with BRA.S +0? No, write BGT->BLT (0x6D) via m68k_write16 on cond side! */
    uint16_t new_op = (uint16_t)(0x6D00U | (uint8_t)(int8_t)(body - (bgt_pos + 2)));
    m68k_write16(&g_ci, bgt_pos, new_op);
    m68k_write16(&g_cj, bgt_pos, new_op);
    m68060_jit_get_stats(&g_cj, &j1);
    CHECK(j1.flushes > j0.flushes, "SMC write on cond side of followed BRA invalidates superblock");
    g_ci.pc = g_cj.pc = body;
    g_ci.d[0] = g_cj.d[0] = 0;
    g_ci.d[1] = g_cj.d[1] = 10;
    run_pair(10);
    assert_equiv("test_rotated_superblock_smc");
    CHECK(g_cj.d[0] == 1, "Patched BLT exited rotated loop after 1 iteration");
}

/* 13. MMU VA->PA remapping + PFLUSHA works bit-exact with zero full-arena JIT flushes */
static void test_mmu_va_remap_without_flush(void) {
    setup_pair(0x1000, 0x00010000);
    w32(g_ram_i, 0x20000 + 0 * 4, 0x21000 | 3);
    w32(g_ram_i, 0x21000 + 0 * 4, 0x22000 | 3);
    for (uint32_t p = 0; p < 32; p++) {
        w32(g_ram_i, 0x22000 + p * 4, (p << 12) | 1);
    }
    /* Map VA 0x5000 -> PA 0x6000 initially */
    w32(g_ram_i, 0x22000 + 5 * 4, 0x00006000U | 1U);
    /* PA 0x6000: ADDQ.L #1, D0; RTS */
    w16(g_ram_i, 0x6000, 0x5280);
    w16(g_ram_i, 0x6002, 0x4E75);
    /* PA 0x7000: ADDQ.L #7, D0; RTS */
    w16(g_ram_i, 0x7000, 0x5E80);
    w16(g_ram_i, 0x7002, 0x4E75);

    asm_t a = { g_ram_i, 0x1000 };
    ew16(&a, 0x203C); ew32(&a, 0x00020000U);
    ew16(&a, 0x4E7B); ew16(&a, 0x0806); /* MOVEC D0, URP */
    ew16(&a, 0x4E7B); ew16(&a, 0x0807); /* MOVEC D0, SRP */
    ew16(&a, 0x203C); ew32(&a, 0x00008000U);
    ew16(&a, 0x4E7B); ew16(&a, 0x0003); /* MOVEC D0, TC (enable MMU) */
    ew16(&a, 0x7000);                   /* MOVEQ #0, D0 */
    ew16(&a, 0x4EB8); ew16(&a, 0x5000); /* JSR ($5000).W -> PA 0x6000 -> D0 = 1 */
    ew16(&a, 0x4E72); ew16(&a, 0x2700); /* STOP (phase 1) */
    uint32_t phase2 = a.p;
    ew16(&a, 0xF518);                   /* PFLUSHA */
    ew16(&a, 0x4EB8); ew16(&a, 0x5000); /* JSR ($5000).W -> PA 0x7000 -> D0 = 8 */
    ew16(&a, 0x4E72); ew16(&a, 0x2700); /* STOP (phase 2) */
    sync_ram();

    run_pair(100);
    assert_equiv("test_mmu_va_remap_phase1");
    CHECK(g_cj.d[0] == 1, "Initial VA 0x5000 -> PA 0x6000 gave D0 == 1");

    m68k_jit_stats_t j0, j1;
    m68060_jit_get_stats(&g_cj, &j0);

    /* Remap VA 0x5000 -> PA 0x7000 directly in PTE */
    w32(g_ram_i, 0x22000 + 5 * 4, 0x00007000U | 1U);
    w32(g_ram_j, 0x22000 + 5 * 4, 0x00007000U | 1U);
    g_ci.pc = g_cj.pc = phase2;
    g_ci.stopped = g_cj.stopped = false;
    run_pair(100);
    assert_equiv("test_mmu_va_remap_phase2");
    m68060_jit_get_stats(&g_cj, &j1);
    CHECK(g_cj.d[0] == 8, "Remapped VA 0x5000 -> PA 0x7000 gave D0 == 8");
    CHECK(j1.flushes == j0.flushes, "PFLUSHA did not trigger a full-arena JIT flush");
}

int main(void) {
    test_alu_ccr();
    test_moves_eas();
    test_shifts_mul();
    test_bcc_dbcc();
    test_fib_calls();
    test_exact_budget();
    test_smc_invalidation();
    test_cross_page();
    test_mmu_cow_fault();
    test_trace_and_irq_yield();
    test_rotated_superblock();
    test_mmu_va_remap_without_flush();
    test_benchmark();
    m68060_jit_destroy(&g_cj);
    printf("[68060-JIT Test] %d checks, %d failed\n", g_tests, g_fails);
    return g_fails ? 1 : 0;
}
