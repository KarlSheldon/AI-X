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
    /* Verify stack frame format word = 0x4008 */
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

int main(void) {
    test_integer_isa();
    test_fpu_soft80();
    test_mmu_and_cow_fault();
    test_trap_posix_abi();
    printf("MC68060 test suite: %d/%d passed (%d failed)\n", g_tests - g_fails, g_tests, g_fails);
    return g_fails ? 1 : 0;
}
