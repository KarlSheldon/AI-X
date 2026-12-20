#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include <assert.h>
#include "m68060.h"

#define RAM_SZ (4U * 1024U * 1024U)
static uint8_t g_ram[RAM_SZ];
static int g_tests = 0, g_fails = 0;

#define CHECK(cond, msg) do { \
    g_tests++; \
    if (!(cond)) { fprintf(stderr, "FAIL: %s (line %d)\n", msg, __LINE__); g_fails++; } \
} while (0)

static uint8_t *host_p2h(void *ctx, uint32_t pa, uint32_t sz, bool *ro) {
    (void)ctx;
    if (pa < RAM_SZ && (uint64_t)pa + sz <= RAM_SZ) {
        if (ro) *ro = false;
        return g_ram + pa;
    }
    return NULL;
}

static void w16(uint32_t a, uint16_t v) { g_ram[a] = (uint8_t)(v >> 8); g_ram[a+1] = (uint8_t)v; }
static void w32(uint32_t a, uint32_t v) {
    g_ram[a] = (uint8_t)(v >> 24); g_ram[a+1] = (uint8_t)(v >> 16);
    g_ram[a+2] = (uint8_t)(v >> 8); g_ram[a+3] = (uint8_t)v;
}

static m68060_cpu_t g_cpu;
static void setup(uint32_t pc) {
    memset(g_ram, 0, sizeof(g_ram));
    w32(0x0000, 0x00010000); /* SSP */
    w32(0x0004, pc);         /* PC */
    m68k_host_ops_t ops = { host_p2h, NULL, NULL, NULL, NULL, NULL };
    m68060_init(&g_cpu, &ops);
}

static void test_integer_isa(void) {
    /* Verify PCR=MC68060, MOVEQ, ADD.L, MULU.L 64-bit, DIVU.L, BSR/RTS, EXTB.L, BFEXTU, CAS, DBcc, TRAP #0 */
    setup(0x1000);
    uint32_t p = 0x1000;
    w16(p, 0x4E7A); p += 2; w16(p, 0x0808); p += 2; /* MOVEC PCR, D0 */
    w16(p, 0x722A); p += 2;                         /* MOVEQ #42, D1 */
    w16(p, 0x74FB); p += 2;                         /* MOVEQ #-5, D2 */
    w16(p, 0xD282); p += 2;                         /* ADD.L D2, D1 -> 37 */
    /* MULU.L #0x10000000, D4:D3 (with D3=0x20 -> D4=2, D3=0) */
    w16(p, 0x7620); p += 2;                         /* MOVEQ #0x20, D3 */
    w16(p, 0x4C3C); p += 2; w16(p, 0x3404); p += 2; w32(p, 0x10000000); p += 4;
    /* BFEXTU D0{4:8}, D5 -> PCR bits 27..20 = 0x43 */
    w16(p, 0xE9C0); p += 2; w16(p, 0x5108); p += 2;
    /* Loop sum 1..10 via DBRA into D6 */
    w16(p, 0x7C00); p += 2;                         /* MOVEQ #0, D6 */
    w16(p, 0x7E09); p += 2;                         /* MOVEQ #9, D7 (10 iters) */
    uint32_t loop = p;
    w16(p, 0xDC87); p += 2;                         /* ADD.L D7, D6 */
    w16(p, 0x51CF); p += 2; w16(p, (uint16_t)(int16_t)(loop - p)); p += 2; /* DBRA D7, loop */
    /* EXTB.L D2 with upper bytes set & sentinel A4 to guard against LEA hijack */
    w16(p, 0x243C); p += 2; w32(p, 0x123456FBU); p += 4; /* MOVE.L #0x123456FB, D2 */
    w16(p, 0x287C); p += 2; w32(p, 0xDEADBEEFU); p += 4; /* MOVEA.L #0xDEADBEEF, A4 */
    w16(p, 0x49C2); p += 2;                              /* EXTB.L D2 */
    /* CAS.L D1, D5, ($2000) -> opcode 0x0EF9 (0x0CF9 is CAS.W!) */
    w32(0x2000, 37);
    w16(p, 0x0EF9); p += 2; w16(p, 0x0141); p += 2; w32(p, 0x2000); p += 4;
    /* BSET #3, D7 (0x08C7 0x0003) -> guards against CAS hijacking BSET #imm */
    w16(p, 0x7E00); p += 2;                              /* MOVEQ #0, D7 */
    w16(p, 0x08C7); p += 2; w16(p, 0x0003); p += 2;      /* BSET #3, D7 */
    /* STOP */
    w16(p, 0x4E72); p += 2; w16(p, 0x2700); p += 2;

    m68060_run(&g_cpu, 500);
    CHECK(g_cpu.d[0] == M68060_PCR_DEFAULT, "MOVEC PCR returns MC68060 ID");
    CHECK(g_cpu.d[1] == 37, "ADD.L 42 + (-5) == 37");
    CHECK(g_cpu.d[2] == 0xFFFFFFFBU, "EXTB.L preserves -5 and clears upper garbage");
    CHECK(g_cpu.a[4] == 0xDEADBEEFU, "EXTB.L does not clobber A4");
    CHECK(g_cpu.d[3] == 0 && g_cpu.d[4] == 2, "64-bit MULU.L produces D4:D3 = 2:0");
    CHECK(g_cpu.d[5] == 0x43, "BFEXTU extracts PCR byte 0x43");
    CHECK(g_cpu.d[6] == 45, "DBRA sum 9..0 == 45");
    CHECK(g_cpu.d[7] == 8, "BSET #3, D7 sets bit 3 (not hijacked by CAS)");
    uint32_t m = ((uint32_t)g_ram[0x2000]<<24)|((uint32_t)g_ram[0x2001]<<16)|((uint32_t)g_ram[0x2002]<<8)|g_ram[0x2003];
    CHECK(m == 0x43, "CAS.L swapped memory atomically to 0x43");
}

static void test_fpu_soft80(void) {
    fp80_t a = fp80_from_int32(3);
    fp80_t b = fp80_from_int32(4);
    fp80_t h = fp80_sqrt(fp80_add(fp80_mul(a, a), fp80_mul(b, b)));
    CHECK(fp80_to_int32(h, 0) == 5, "FPU soft80 sqrt(3^2 + 4^2) == 5");

    fp80_t pi = fp80_const(0x00);
    fp80_t s = fp80_sin(fp80_div(pi, fp80_from_int32(2)));
    fp80_t c = fp80_cos(fp80_from_int32(0));
    uint64_t s64 = fp80_to_f64(s), c64 = fp80_to_f64(c);
    double sd, cd;
    memcpy(&sd, &s64, 8); memcpy(&cd, &c64, 8);
    if (fabs(sd - 1.0) >= 1e-10) fprintf(stderr, "  DEBUG sin(pi/2)=%.15f\n", sd);
    CHECK(fabs(sd - 1.0) < 1e-10, "060FPSP FSIN(pi/2) ~= 1.0");
    CHECK(fabs(cd - 1.0) < 1e-10, "060FPSP FCOS(0) ~= 1.0");

    fp80_t e2 = fp80_exp(fp80_from_int32(2));
    uint64_t e2_64 = fp80_to_f64(e2); double e2d; memcpy(&e2d, &e2_64, 8);
    fp80_t l = fp80_log(e2);
    uint64_t l64 = fp80_to_f64(l);
    double ld; memcpy(&ld, &l64, 8);
    if (fabs(ld - 2.0) >= 1e-9) fprintf(stderr, "  DEBUG exp(2)=%.15f log(exp(2))=%.15f\n", e2d, ld);
    CHECK(fabs(ld - 2.0) < 1e-9, "060FPSP FLOGN(FETOX(2)) ~= 2.0");

    fp80_t at = fp80_atan(fp80_from_int32(1));
    uint64_t at64 = fp80_to_f64(at);
    double atd; memcpy(&atd, &at64, 8);
    if (fabs(atd - (3.14159265358979323846 / 4.0)) >= 1e-6) fprintf(stderr, "  DEBUG atan(1)=%.15f\n", atd);
    CHECK(fabs(atd - (3.14159265358979323846 / 4.0)) < 1e-6, "060FPSP FATAN(1) ~= pi/4");
}

static void test_mmu_and_cow_fault(void) {
    setup(0x1000);
    /* Vector 2 (Access Fault) -> handler at $1800 */
    w32(0x0008, 0x1800);
    /* Build minimal 3-level 68060 4KB page tables at $20000 (Root), $21000 (Ptr), $22000 (Page) */
    uint32_t rt = 0x20000, pt = 0x21000, pg = 0x22000;
    /* Map VA $00000000..$0000FFFF (ri=0, pi=0, pgi=0..15) */
    w32(rt + 0, pt | 0x02U);
    w32(pt + 0, pg | 0x02U);
    for (uint32_t i = 0; i < 16; i++) {
        uint32_t pte = (i * 0x1000U) | 0x01U; /* Resident, U/S RW */
        if (i == 5) pte |= (1U << 2);         /* VA $5000: Write-Protected (COW!) */
        if (i == 6) pte |= (1U << 7);         /* VA $6000: Supervisor-only */
        w32(pg + i * 4, pte);
    }
    /* Map SSP stack at $10000 (pgi=16) */
    w32(pg + 16 * 4, 0x10000 | 0x01U);

    g_cpu.srp = rt;
    g_cpu.urp = rt;
    g_cpu.tc  = 0x8000U; /* Enable 4KB paged MMU */
    m68060_atc_flush_all(&g_cpu);

    /* Read from $5000 succeeds */
    w32(0x5000, 0xCAFEBABEU);
    CHECK(m68k_read32(&g_cpu, 0x5000) == 0xCAFEBABEU, "MMU read from COW page succeeds");

    /* Write to $5000 raises Format $4 Access Fault with FSLW_WP! */
    g_cpu.faulted = false;
    g_cpu.fault_pc = 0x1000;
    m68k_write32(&g_cpu, 0x5000, 0x12345678U);
    CHECK(g_cpu.faulted, "MMU write to WP page triggers Format $4 access fault");
    CHECK(g_cpu.bus_error_addr == 0x5000, "Access fault records exact FA=$5000");
    CHECK((g_cpu.bus_error_fslw & FSLW_WP) != 0, "Access fault sets FSLW_WP for COW");
    CHECK(g_cpu.pc == 0x1800, "Access fault vectors to VBR+8 handler");
    /* Verify stack frame format word = 0x4008 (next instruction inside handler) */
    g_cpu.faulted = false;
    uint16_t fvo = m68k_read16(&g_cpu, g_cpu.a[7] + 6);
    CHECK(fvo == 0x4008U, "MC68060 exception stack frame is Format $4 (0x4008)");
}

static void test_trap_posix_abi(void) {
    setup(0x1000);
    w32(0x0080, 0x2000); /* TRAP #0 vector (32*4 = 0x80) */
    uint32_t p = 0x1000;
    w16(p, 0x7027); p += 2; /* MOVEQ #39 (getpid), D0 */
    w16(p, 0x4E40); p += 2; /* TRAP #0 */
    w16(p, 0x4E72); p += 2; w16(p, 0x2700); p += 2; /* STOP */

    uint32_t h = 0x2000;
    w16(h, 0x707B); h += 2; /* MOVEQ #123, D0 */
    w16(h, 0x4E73); h += 2; /* RTE */

    m68060_run(&g_cpu, 50);
    CHECK(g_cpu.d[0] == 123, "TRAP #0 dispatches and returns via RTE");
}

static void test_fmovem_and_split_atc(void) {
    /* 1. FMOVEM.X FP2-FP3, -24(A6) (mode=5, reg=6) and restore */
    setup(0x1000);
    g_cpu.a[6] = 0x3000;
    g_cpu.fp[2] = fp80_from_int32(12345);
    g_cpu.fp[3] = fp80_from_int32(-6789);
    uint32_t p = 0x1000;
    w16(p, 0xF22E); p += 2; w16(p, 0xF030); p += 2; w16(p, (uint16_t)(int16_t)-24); p += 2;
    m68060_run(&g_cpu, 1);
    g_cpu.fp[2] = fp80_from_int32(0);
    g_cpu.fp[3] = fp80_from_int32(0);
    w16(p, 0xF22E); p += 2; w16(p, 0xD030); p += 2; w16(p, (uint16_t)(int16_t)-24); p += 2;
    w16(p, 0x4E72); p += 2; w16(p, 0x2700); p += 2;
    m68060_run(&g_cpu, 20);
    CHECK(fp80_to_int32(g_cpu.fp[2], 0) == 12345 && fp80_to_int32(g_cpu.fp[3], 0) == -6789,
          "FMOVEM.X with d16(An) saves and restores FP2/FP3");

    /* 1b. FMOVEM.X FP2-FP3, -(SP) / (SP)+ matching GCC ABI (0xF227 0xE00C / 0xF21F 0xD030) */
    setup(0x1000);
    g_cpu.a[7] = 0x4000;
    g_cpu.fp[2] = fp80_from_int32(11111);
    g_cpu.fp[3] = fp80_from_int32(-22222);
    p = 0x1000;
    w16(p, 0xF227); p += 2; w16(p, 0xE00C); p += 2;
    m68060_run(&g_cpu, 1);
    g_cpu.fp[2] = fp80_from_int32(0);
    g_cpu.fp[3] = fp80_from_int32(0);
    w16(p, 0xF21F); p += 2; w16(p, 0xD030); p += 2;
    w16(p, 0x4E72); p += 2; w16(p, 0x2700); p += 2;
    m68060_run(&g_cpu, 20);
    CHECK(g_cpu.a[7] == 0x4000 && fp80_to_int32(g_cpu.fp[2], 0) == 11111 && fp80_to_int32(g_cpu.fp[3], 0) == -22222,
          "FMOVEM.X -(SP)/(SP)+ preserves FP2/FP3 order");

    /* 2. Split User/Supervisor ATC isolation at identical VA ($04000000) */
    setup(0x1000);
    uint32_t srt = 0x20000, spt = 0x21000, spg = 0x22000;
    uint32_t urt = 0x24000, upt = 0x25000, upg = 0x26000;
    /* VA $04000000 -> ri=2, pi=0, pgi=0 */
    w32(srt + 2 * 4, spt | 0x02U);
    w32(spt + 0, spg | 0x02U);
    w32(spg + 0, 0x30000 | 0x01U); /* supervisor maps VA $04000000 -> PA $30000 */
    w32(urt + 2 * 4, upt | 0x02U);
    w32(upt + 0, upg | 0x02U);
    w32(upg + 0, 0x34000 | 0x01U); /* user maps VA $04000000 -> PA $34000 */
    w32(0x30000, 0x51515151U);
    w32(0x34000, 0xA2A2A2A2U);
    g_cpu.srp = srt;
    g_cpu.urp = urt;
    g_cpu.tc = 0x8000U;
    m68060_atc_flush_all(&g_cpu);

    uint32_t pa_s = 0, pa_u = 0; uint8_t *hp = NULL; bool mm = false;
    bool ok_s = m68060_translate(&g_cpu, 0x04000000U, false, false, true, &pa_s, &hp, &mm);
    bool ok_u = m68060_translate(&g_cpu, 0x04000000U, false, false, false, &pa_u, &hp, &mm);
    /* Re-translate from ATC to verify neither bank overwrote the other */
    bool ok_s2 = m68060_translate(&g_cpu, 0x04000000U, false, false, true, &pa_s, &hp, &mm);
    bool ok_u2 = m68060_translate(&g_cpu, 0x04000000U, false, false, false, &pa_u, &hp, &mm);
    CHECK(ok_s && ok_u && ok_s2 && ok_u2 && pa_s == 0x30000U && pa_u == 0x34000U,
          "Split User/Supervisor ATC isolates identical VA across URP/SRP");

    /* 3. FSGLMUL, FSCALE, and multi-reg FMOVEM.L %fpcr/%fpsr, -(SP)/(SP)+ */
    setup(0x1000);
    g_cpu.a[7] = 0x4000;
    g_cpu.fp[0] = fp80_from_int32(7);
    g_cpu.fp[1] = fp80_from_int32(6);
    g_cpu.d[0] = 3;
    g_cpu.fpcr = 0x12340000U;
    g_cpu.fpsr = 0x05000000U;
    p = 0x1000;
    w16(p, 0xF200); p += 2; w16(p, 0x0427); p += 2; /* FSGLMUL.X FP1, FP0 -> 42 */
    w16(p, 0xF200); p += 2; w16(p, 0x4026); p += 2; /* FSCALE.L D0, FP0 -> 42*8 = 336 */
    w16(p, 0xF227); p += 2; w16(p, 0xB800); p += 2; /* FMOVEM.L FPCR/FPSR, -(SP) */
    m68060_run(&g_cpu, 3);
    uint32_t saved_fpcr = g_cpu.fpcr, saved_fpsr = g_cpu.fpsr;
    g_cpu.fpcr = 0; g_cpu.fpsr = 0;
    w16(p, 0xF21F); p += 2; w16(p, 0x9800); p += 2; /* FMOVEM.L (SP)+, FPCR/FPSR */
    w16(p, 0x4E72); p += 2; w16(p, 0x2700); p += 2;
    m68060_run(&g_cpu, 10);
    CHECK(fp80_to_int32(g_cpu.fp[0], 0) == 336, "FSGLMUL + FSCALE yield 7*6*2^3 = 336");
    CHECK(g_cpu.a[7] == 0x4000 && g_cpu.fpcr == saved_fpcr && g_cpu.fpsr == saved_fpsr,
          "Multi-reg FMOVEM.L FPCR/FPSR -(SP)/(SP)+ round-trips cleanly");
}

int main(void) {
    test_integer_isa();
    test_fpu_soft80();
    test_mmu_and_cow_fault();
    test_trap_posix_abi();
    test_fmovem_and_split_atc();
    printf("MC68060 test suite: %d/%d passed (%d failed)\n", g_tests - g_fails, g_tests, g_fails);
    return g_fails ? 1 : 0;
}
