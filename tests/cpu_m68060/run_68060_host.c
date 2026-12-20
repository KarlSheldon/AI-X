#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <time.h>
#include "m68060.h"

/* Fast native host MC68060 runner booting kickstart31.rom + disk image(s)
 * directly on cpu_m68060 (no QEMU TCG overhead) for rapid glibc/gcc testing!
 * Usage:
 *   run_68060_host --rom kickstart31.rom --ext kickstart31_ext.rom \
 *                  --disk AmigaOS68k-AmigaDOS-USB.img [--disk nvme.img] \
 *                  [--ram-mb 256] [--cmd "Info; Dir SYS:; Shutdown"] \
 *                  [--max-insns 2000000000]
 */

#define ROM_BASE 0x00F80000U
#define ROM_SIZE (512U * 1024U)
#define EXT_BASE 0x00E00000U
#define EXT_SIZE (512U * 1024U)
#define MAX_DISKS 4

typedef struct {
    FILE *fp;
    char name[24];
    char model[40];
    uint64_t total_sectors;
} host_disk_t;

typedef struct {
    uint8_t *ram;
    uint8_t *rom;
    uint8_t *ext;
    uint32_t ram_size;
    host_disk_t disks[MAX_DISKS];
    int disk_count;
    uint32_t blk_sel, blk_lba_lo, blk_lba_hi, blk_nsec, blk_buf_pa, blk_status;
    uint32_t fb_fg, fb_bg;
    uint64_t boot_epoch;
    uint64_t start_ms;
    uint32_t tmr_period_ms;
    uint64_t tmr_last_ms;
    const char *rx_buf;
    size_t rx_len, rx_pos;
    bool shutdown_req;
    int exit_rc;
} hrun_t;

static hrun_t g_hr;
static m68060_cpu_t g_cpu;

static uint64_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000ULL);
}

static uint8_t *hr_phys_to_host(void *ctx, uint32_t paddr, uint32_t size, bool *out_ro) {
    hrun_t *s = (hrun_t *)ctx;
    if (paddr >= PV_BASE) return NULL;
    if (paddr >= ROM_BASE && (paddr + size) <= (ROM_BASE + ROM_SIZE)) {
        if (out_ro) *out_ro = true;
        return s->rom + (paddr - ROM_BASE);
    }
    if (paddr >= EXT_BASE && (paddr + size) <= (EXT_BASE + EXT_SIZE)) {
        if (out_ro) *out_ro = true;
        return s->ext + (paddr - EXT_BASE);
    }
    if (paddr < s->ram_size && (uint64_t)paddr + size <= s->ram_size) {
        if (out_ro) *out_ro = false;
        return s->ram + paddr;
    }
    return NULL;
}

static uint32_t hr_mmio_read(void *ctx, uint32_t paddr, int size) {
    hrun_t *s = (hrun_t *)ctx;
    uint32_t page = paddr & 0xFFFFF000U;
    uint32_t off  = paddr & 0xFFFU;
    (void)size;
    if (page == PV_SYS_BASE) {
        switch (off) {
            case PV_SYS_MAGIC:      return 0x414D3036U;
            case PV_SYS_RAM_SIZE:   return s->ram_size;
            case PV_SYS_ROM_BASE:   return ROM_BASE;
            case PV_SYS_ROM_SIZE:   return ROM_SIZE;
            case PV_SYS_EXT_BASE:   return EXT_BASE;
            case PV_SYS_EXT_SIZE:   return EXT_SIZE;
            case PV_SYS_CPU_COUNT:  return 1;
            default:                return 0;
        }
    } else if (page == PV_SER_BASE) {
        if (off == PV_SER_RX) {
            if (s->rx_buf && s->rx_pos < s->rx_len) {
                return (uint8_t)s->rx_buf[s->rx_pos++];
            }
            return 0xFFFFFFFFU;
        }
        if (off == PV_SER_STATUS) return 2U;
    } else if (page == PV_FB_BASE) {
        if (off == PV_FB_WIDTH)  return 1024;
        if (off == PV_FB_HEIGHT) return 768;
        if (off == PV_FB_PITCH)  return 4096;
    } else if (page == PV_BLK_BASE) {
        host_disk_t *d = (s->blk_sel < (uint32_t)s->disk_count) ? &s->disks[s->blk_sel] : NULL;
        switch (off) {
            case PV_BLK_COUNT:    return (uint32_t)s->disk_count;
            case PV_BLK_SEL:      return s->blk_sel;
            case PV_BLK_SEC_SIZE: return d ? 512U : 0U;
            case PV_BLK_TOTAL_LO: return d ? (uint32_t)d->total_sectors : 0U;
            case PV_BLK_TOTAL_HI: return d ? (uint32_t)(d->total_sectors >> 32) : 0U;
            case PV_BLK_STATUS:   return s->blk_status;
        }
    } else if (page == PV_RTC_BASE) {
        uint64_t ms = now_ms() - s->start_ms;
        uint64_t ep = s->boot_epoch + ms / 1000ULL;
        if (off == PV_RTC_EPOCH_LO) return (uint32_t)ep;
        if (off == PV_RTC_EPOCH_HI) return (uint32_t)(ep >> 32);
        if (off == PV_RTC_MS_LO)    return (uint32_t)ms;
        if (off == PV_RTC_MS_HI)    return (uint32_t)(ms >> 32);
    } else if (page == PV_PRN_BASE) {
        return 1U;
    }
    return 0;
}

static void hr_mmio_write(void *ctx, uint32_t paddr, int size, uint32_t val) {
    hrun_t *s = (hrun_t *)ctx;
    uint32_t page = paddr & 0xFFFFF000U;
    uint32_t off  = paddr & 0xFFFU;
    (void)size;
    if (page == PV_SYS_BASE) {
        if (off == PV_SYS_CMD) {
            if (val == 1 || val == 2) {
                s->shutdown_req = true;
                g_cpu.halted = true;
            }
        }
    } else if (page == PV_SER_BASE) {
        if (off == PV_SER_TX) {
            putchar((char)(val & 0xFF));
            fflush(stdout);
        }
    } else if (page == PV_BLK_BASE) {
        switch (off) {
            case PV_BLK_SEL:    s->blk_sel = val; break;
            case PV_BLK_LBA_LO: s->blk_lba_lo = val; break;
            case PV_BLK_LBA_HI: s->blk_lba_hi = val; break;
            case PV_BLK_NSEC:   s->blk_nsec = val; break;
            case PV_BLK_BUF_PA: s->blk_buf_pa = val; break;
            case PV_BLK_CMD: {
                s->blk_status = 1;
                if (s->blk_sel >= (uint32_t)s->disk_count) break;
                host_disk_t *d = &s->disks[s->blk_sel];
                uint64_t lba = ((uint64_t)s->blk_lba_hi << 32) | s->blk_lba_lo;
                uint64_t bytes = (uint64_t)s->blk_nsec * 512ULL;
                if (val == 1 && (uint64_t)s->blk_buf_pa + bytes <= s->ram_size) {
                    if (fseeko(d->fp, (off_t)(lba * 512ULL), SEEK_SET) == 0 &&
                        fread(s->ram + s->blk_buf_pa, 512, s->blk_nsec, d->fp) == s->blk_nsec) {
                        s->blk_status = 0;
                    }
                } else if (val == 2 && (uint64_t)s->blk_buf_pa + bytes <= s->ram_size) {
                    if (fseeko(d->fp, (off_t)(lba * 512ULL), SEEK_SET) == 0 &&
                        fwrite(s->ram + s->blk_buf_pa, 512, s->blk_nsec, d->fp) == s->blk_nsec) {
                        s->blk_status = 0;
                    }
                } else if (val == 3) {
                    fflush(d->fp);
                    s->blk_status = 0;
                } else if (val == 4 && s->blk_buf_pa + 24 <= s->ram_size) {
                    strncpy((char *)(s->ram + s->blk_buf_pa), d->name, 24);
                    s->blk_status = 0;
                } else if (val == 5 && s->blk_buf_pa + 40 <= s->ram_size) {
                    strncpy((char *)(s->ram + s->blk_buf_pa), d->model, 40);
                    s->blk_status = 0;
                }
                break;
            }
        }
    } else if (page == PV_TIMER_BASE) {
        if (off == PV_TMR_PERIOD_MS) { s->tmr_period_ms = val; s->tmr_last_ms = now_ms(); }
    }
}

static void hr_on_halt(void *ctx, uint32_t reason) {
    hrun_t *s = (hrun_t *)ctx;
    if (!s->shutdown_req) {
        fprintf(stderr, "\n[run_68060_host] CPU halted unexpectedly (reason=0x%x pc=0x%08x sr=0x%04x fa=0x%08x fslw=0x%08x)\n",
                reason, g_cpu.pc, g_cpu.sr, g_cpu.bus_error_addr, g_cpu.bus_error_fslw);
        s->exit_rc = 2;
    }
}

static uint8_t *load_file(const char *path, size_t max_sz, size_t *out_sz) {
    FILE *fp = fopen(path, "rb");
    if (!fp) { perror(path); return NULL; }
    uint8_t *buf = (uint8_t *)calloc(1, max_sz);
    size_t got = fread(buf, 1, max_sz, fp);
    fclose(fp);
    if (out_sz) *out_sz = got;
    return buf;
}

int main(int argc, char **argv) {
    const char *rom_path = NULL, *ext_path = NULL;
    uint32_t ram_mb = 256;
    uint64_t max_insns = 4000000000ULL;
    char cmd_buf[16384]; cmd_buf[0] = '\0';
    memset(&g_hr, 0, sizeof(g_hr));

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--rom") == 0 && i + 1 < argc) rom_path = argv[++i];
        else if (strcmp(argv[i], "--ext") == 0 && i + 1 < argc) ext_path = argv[++i];
        else if (strcmp(argv[i], "--ram-mb") == 0 && i + 1 < argc) ram_mb = (uint32_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--max-insns") == 0 && i + 1 < argc) max_insns = strtoull(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--cmd") == 0 && i + 1 < argc) {
            size_t cur = strlen(cmd_buf);
            snprintf(cmd_buf + cur, sizeof(cmd_buf) - cur, "%s\n", argv[++i]);
        } else if (strcmp(argv[i], "--disk") == 0 && i + 1 < argc && g_hr.disk_count < MAX_DISKS) {
            const char *dp = argv[++i];
            FILE *fp = fopen(dp, "r+b");
            if (!fp) { perror(dp); return 1; }
            fseeko(fp, 0, SEEK_END);
            uint64_t fsz = (uint64_t)ftello(fp);
            host_disk_t *d = &g_hr.disks[g_hr.disk_count];
            d->fp = fp;
            snprintf(d->name, sizeof(d->name), g_hr.disk_count == 0 ? "usb0" : "nvme0n%d", g_hr.disk_count);
            snprintf(d->model, sizeof(d->model), "HostImage%d", g_hr.disk_count);
            d->total_sectors = fsz / 512ULL;
            g_hr.disk_count++;
        }
    }
    if (!rom_path) { fprintf(stderr, "Usage: %s --rom kickstart31.rom [--ext ext.rom] [--disk img] [--cmd line]\n", argv[0]); return 1; }

    g_hr.ram_size = ram_mb * 1024U * 1024U;
    g_hr.ram = (uint8_t *)calloc(1, g_hr.ram_size);
    g_hr.rom = load_file(rom_path, ROM_SIZE, NULL);
    g_hr.ext = ext_path ? load_file(ext_path, EXT_SIZE, NULL) : (uint8_t *)calloc(1, EXT_SIZE);
    if (!g_hr.ram || !g_hr.rom || !g_hr.ext) return 1;
    memcpy(g_hr.ram, g_hr.rom, 8);

    g_hr.boot_epoch = (uint64_t)time(NULL);
    g_hr.start_ms = now_ms();
    if (cmd_buf[0]) {
        g_hr.rx_buf = cmd_buf;
        g_hr.rx_len = strlen(cmd_buf);
    }

    m68k_host_ops_t ops;
    memset(&ops, 0, sizeof(ops));
    ops.phys_to_host = hr_phys_to_host;
    ops.mmio_read = hr_mmio_read;
    ops.mmio_write = hr_mmio_write;
    ops.on_halt = hr_on_halt;
    ops.ctx = &g_hr;
    m68060_init(&g_cpu, &ops);

    uint64_t executed = 0;
    while (!g_cpu.halted && executed < max_insns) {
        uint64_t ran = m68060_run(&g_cpu, 100000);
        executed += ran ? ran : 1;
        if (g_hr.tmr_period_ms > 0) {
            uint64_t t = now_ms();
            if (t - g_hr.tmr_last_ms >= g_hr.tmr_period_ms) {
                g_hr.tmr_last_ms = t;
                m68060_set_irq(&g_cpu, 6);
            }
        }
        if (g_cpu.stopped && g_cpu.pending_irq == 0 && (!g_hr.rx_buf || g_hr.rx_pos >= g_hr.rx_len)) {
            fprintf(stderr, "\n[run_68060_host] CPU stopped pc=0x%08x sr=0x%04x fa=0x%08x fslw=0x%08x sp=0x%08x (executed=%llu)\n",
                    g_cpu.pc, g_cpu.sr, g_cpu.bus_error_addr, g_cpu.bus_error_fslw, g_cpu.a[7], (unsigned long long)executed);
            for (int r = 0; r < 8; r++) fprintf(stderr, "  d%d=0x%08x a%d=0x%08x\n", r, g_cpu.d[r], r, g_cpu.a[r]);
            g_hr.exit_rc = 4;
            break;
        }
    }
    if (!g_hr.shutdown_req && executed >= max_insns) {
        fprintf(stderr, "\n[run_68060_host] Hit max_insns=%llu pc=0x%08x fa=0x%08x fslw=0x%08x sp=0x%08x\n",
                (unsigned long long)max_insns, g_cpu.pc, g_cpu.bus_error_addr, g_cpu.bus_error_fslw, g_cpu.a[7]);
        for (int r = 0; r < 8; r++) fprintf(stderr, "  d%d=0x%08x a%d=0x%08x\n", r, g_cpu.d[r], r, g_cpu.a[r]);
        if (g_cpu.a[7] + 32 <= g_hr.ram_size) {
            fprintf(stderr, "  stack:");
            for (int k = 0; k < 8; k++) fprintf(stderr, " %08x", m68k_phys_read32(&g_cpu, g_cpu.a[7] + k * 4));
            fprintf(stderr, "\n");
        }
        g_hr.exit_rc = 3;
    }
    for (int i = 0; i < g_hr.disk_count; i++) fclose(g_hr.disks[i].fp);
    return g_hr.exit_rc;
}
