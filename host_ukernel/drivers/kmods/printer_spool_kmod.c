#include "ukernel.h"

/* Loadable ELF64 Printer Spooler Expansion Module (.kmod)
 * 64 KiB ring spooler with ESC/P2 & PostScript header detection, job counters,
 * and automatic chaining if a USB Printer Class (0x07) device is already bound. */

const char kmod_desc[] = "Printer Spooler Expansion Driver v1.1 (PDF + ESC/P2 + PS, .kmod)";

#define SPOOL_CAP 65536U

static uint8_t *g_ring = NULL;
static uint32_t g_wpos = 0;
static uint32_t g_total_bytes = 0;
static uint32_t g_job_count = 0;
static uint32_t g_job_bytes = 0;
static const char *g_last_fmt = "raw";
static const uk_printer_ops_t *g_prev_prn = NULL;
static bool g_chain_usb = false;

static int prnk_write(const void *data, uint32_t len) {
    if (!data || len == 0) return 0;
    const uint8_t *p = (const uint8_t *)data;
    if (g_job_bytes == 0) {
        if (len >= 5 && p[0] == '%' && p[1] == 'P' && p[2] == 'D' && p[3] == 'F' && p[4] == '-') g_last_fmt = "PDF";
        else if (len >= 2 && p[0] == 0x1B && p[1] == '@') g_last_fmt = "ESC/P2";
        else if (len >= 4 && p[0] == '%' && p[1] == '!' && p[2] == 'P' && p[3] == 'S') g_last_fmt = "PostScript";
        else if (len >= 2 && p[0] == 'P' && p[1] == '6') g_last_fmt = "PPM-P6";
        else g_last_fmt = "RawText";
    }
    if (g_ring) {
        for (uint32_t i = 0; i < len; i++) {
            g_ring[g_wpos] = p[i];
            g_wpos = (g_wpos + 1U) & (SPOOL_CAP - 1U);
        }
    }
    g_total_bytes += len;
    g_job_bytes += len;
    if (g_chain_usb && g_prev_prn && g_prev_prn->write_bytes) {
        return g_prev_prn->write_bytes(data, len);
    }
    return (int)len;
}

static int prnk_status(void) {
    if (g_chain_usb && g_prev_prn && g_prev_prn->get_status) return g_prev_prn->get_status();
    return 0; /* online & ready */
}

static int prnk_reset(void) {
    g_wpos = 0;
    g_job_bytes = 0;
    g_last_fmt = "ESC/P2";
    static const uint8_t esc_init[2] = { 0x1B, '@' };
    if (g_chain_usb && g_prev_prn && g_prev_prn->write_bytes) {
        (void)g_prev_prn->write_bytes(esc_init, 2);
    }
    kprintf("[PRN-KMOD] Printer reset (ESC @) — online, jobs=%u total=%u B\n",
            g_job_count, g_total_bytes);
    return 0;
}

static int prnk_flush_job(void) {
    g_job_count++;
    kprintf("[PRN-KMOD] Job #%u flushed (%s, %u B, cumulative=%u B)\n",
            g_job_count, g_last_fmt, g_job_bytes, g_total_bytes);
    g_job_bytes = 0;
    return 0;
}

static uint32_t prnk_total_bytes(void) { return g_total_bytes; }
static uint32_t prnk_job_count(void)   { return g_job_count; }

static const uk_printer_ops_t g_prnk_ops = {
    .name = "printer_spool_kmod",
    .write_bytes = prnk_write,
    .get_status = prnk_status,
    .reset = prnk_reset,
    .flush_job = prnk_flush_job,
    .total_bytes = prnk_total_bytes,
    .job_count = prnk_job_count,
};

int kmod_init(void) {
    g_ring = (uint8_t *)kzalloc(SPOOL_CAP);
    if (!g_ring) {
        kprintf("[PRN-KMOD] Failed to allocate 64 KiB spool ring!\n");
        return -1;
    }
    g_prev_prn = uk_printer_get();
    g_chain_usb = (g_prev_prn && g_prev_prn->name && kstrcmp(g_prev_prn->name, "usb_printer") == 0);
    uk_printer_register(&g_prnk_ops);
    kprintf("[PRN-KMOD] 64 KiB spooler online (chain_usb=%d)\n", g_chain_usb ? 1 : 0);
    return 0;
}

int kmod_exit(void) {
    if (g_prev_prn) uk_printer_register(g_prev_prn);
    if (g_ring) { kfree(g_ring); g_ring = NULL; }
    kprintf("[PRN-KMOD] Printer spooler unloaded.\n");
    return 0;
}
