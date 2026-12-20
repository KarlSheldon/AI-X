#include "ukernel.h"

/* Clean-room Intel HDA Audio + USB/Spooler Printer drivers */
static uint8_t g_prn_spool[4096];
static uint32_t g_prn_spool_len = 0;
static uint32_t g_prn_total = 0;
static uint32_t g_prn_jobs = 0;

static int spool_write(const void *data, uint32_t len) {
    const uint8_t *p = (const uint8_t *)data;
    for (uint32_t i = 0; i < len; i++) {
        if (g_prn_spool_len < sizeof(g_prn_spool)) {
            g_prn_spool[g_prn_spool_len++] = p[i];
        }
    }
    g_prn_total += len;
    kprintf("[PRN] Spooled %u byte(s) (total %u)\n", len, g_prn_total);
    return (int)len;
}
static int spool_status(void) { return 0; /* ready/online */ }
static int spool_reset(void) { g_prn_spool_len = 0; return 0; }
static int spool_flush(void) { g_prn_jobs++; return 0; }
static uint32_t spool_total(void) { return g_prn_total; }
static uint32_t spool_jobs(void) { return g_prn_jobs; }

static const uk_printer_ops_t g_default_prn = {
    .name = "spooler_prt",
    .write_bytes = spool_write,
    .get_status = spool_status,
    .reset = spool_reset,
    .flush_job = spool_flush,
    .total_bytes = spool_total,
    .job_count = spool_jobs,
};

static uint32_t g_hda_samples = 0;
static volatile uint8_t *g_hda_base = NULL;
static uint8_t  g_hda_iss = 0;
static uint8_t  g_hda_oss = 0;
static int      g_hda_codec = -1;
static uint16_t g_hda_afg = 0;
static uint16_t g_hda_dac = 0;
static uint16_t g_hda_pin = 0;
static uint32_t g_aud_rate = 48000;
static uint8_t  g_aud_ch = 2;
static uint8_t  g_aud_bits = 16;
static uint8_t *g_hda_pcm = NULL;
static uint64_t g_hda_pcm_phys = 0;
static uint32_t *g_hda_bdl = NULL;
static uint64_t g_hda_bdl_phys = 0;

static inline uint8_t  hda_r8(uint32_t off)  { return *(volatile uint8_t  *)(g_hda_base + off); }
static inline void     hda_w8(uint32_t off, uint8_t v)   { *(volatile uint8_t  *)(g_hda_base + off) = v; }
static inline uint16_t hda_r16(uint32_t off) { return *(volatile uint16_t *)(g_hda_base + off); }
static inline void     hda_w16(uint32_t off, uint16_t v) { *(volatile uint16_t *)(g_hda_base + off) = v; }
static inline uint32_t hda_r32(uint32_t off) { return *(volatile uint32_t *)(g_hda_base + off); }
static inline void     hda_w32(uint32_t off, uint32_t v) { *(volatile uint32_t *)(g_hda_base + off) = v; }

/* Intel HDA Immediate Command Interface (ICW/IRR/ICS) */
static uint32_t hda_verb(int cad, uint16_t nid, uint32_t verb) {
    if (!g_hda_base || cad < 0) return 0;
    for (int t = 0; t < 20000 && (hda_r16(0x68) & 1U); t++) cpu_pause();
    hda_w16(0x68, 0x0002U); /* clear IRV */
    uint32_t cmd = ((uint32_t)(cad & 0x0F) << 28) | ((uint32_t)(nid & 0xFF) << 20) | (verb & 0xFFFFFU);
    hda_w32(0x60, cmd);
    hda_w16(0x68, 0x0001U); /* ICB = 1 */
    for (int t = 0; t < 50000; t++) {
        uint16_t ics = hda_r16(0x68);
        if (ics & 2U) {
            uint32_t resp = hda_r32(0x64);
            hda_w16(0x68, 0x0002U);
            return resp;
        }
        cpu_pause();
    }
    return 0;
}

static void hda_setup_codec(int cad) {
    g_hda_codec = cad;
    uint32_t root_sub = hda_verb(cad, 0, 0xF0004U);
    uint16_t fg_start = (uint16_t)((root_sub >> 16) & 0xFFU);
    uint16_t fg_cnt   = (uint16_t)(root_sub & 0xFFU);
    for (uint16_t i = 0; i < fg_cnt; i++) {
        uint16_t nid = (uint16_t)(fg_start + i);
        uint32_t ftype = hda_verb(cad, nid, 0xF0005U) & 0xFFU;
        if (ftype == 0x01) { g_hda_afg = nid; break; }
    }
    if (!g_hda_afg) return;
    hda_verb(cad, g_hda_afg, 0x70500U); /* AFG power D0 */

    uint32_t wsub = hda_verb(cad, g_hda_afg, 0xF0004U);
    uint16_t w_start = (uint16_t)((wsub >> 16) & 0xFFU);
    uint16_t w_cnt   = (uint16_t)(wsub & 0xFFU);
    for (uint16_t i = 0; i < w_cnt; i++) {
        uint16_t nid = (uint16_t)(w_start + i);
        uint32_t wcap = hda_verb(cad, nid, 0xF0009U);
        uint32_t wtype = (wcap >> 20) & 0x0FU;
        if (wtype == 0x0 && !g_hda_dac) { /* Audio Output Converter (DAC) */
            g_hda_dac = nid;
            hda_verb(cad, nid, 0x70500U); /* D0 */
            hda_verb(cad, nid, 0x70610U); /* stream 1, ch 0 */
            hda_verb(cad, nid, 0x20011U); /* 48 kHz, 16-bit, stereo */
            uint32_t ampc = hda_verb(cad, nid, 0xF0012U);
            uint32_t gain = (ampc & 0x7F00U) ? ((ampc >> 8) & 0x7FU) : 0x40U;
            hda_verb(cad, nid, 0x3B000U | gain); /* set out amp L/R unmute */
        } else if (wtype == 0x4) { /* Pin Complex */
            uint32_t pcaps = hda_verb(cad, nid, 0xF000CU);
            if (pcaps & 0x10U) { /* output capable */
                if (!g_hda_pin) g_hda_pin = nid;
                hda_verb(cad, nid, 0x70500U); /* D0 */
                hda_verb(cad, nid, 0x70740U); /* OUT enable */
                hda_verb(cad, nid, 0x70C02U); /* EAPD enable */
                uint32_t ampc = hda_verb(cad, nid, 0xF0012U);
                uint32_t gain = (ampc & 0x7F00U) ? ((ampc >> 8) & 0x7FU) : 0x40U;
                hda_verb(cad, nid, 0x3B000U | gain); /* set out amp L/R unmute */
            }
        }
    }
}

static int hda_open(uint32_t rate, uint8_t ch, uint8_t bits) {
    g_aud_rate = (rate >= 4000U && rate <= 48000U) ? rate : 11025U;
    g_aud_ch   = (ch == 2) ? 2 : 1;
    g_aud_bits = (bits == 16) ? 16 : 8;
    kprintf("[HDA] Audio stream opened: %u Hz, %u ch, %u-bit\n", g_aud_rate, g_aud_ch, g_aud_bits);
    return 0;
}

static int hda_write_pcm(const void *samples, uint32_t bytes) {
    if (!samples || bytes == 0) return 0;
    g_hda_samples += bytes;
    if (!g_hda_base || g_hda_oss == 0 || !g_hda_pcm || !g_hda_bdl) return (int)bytes;

    uint32_t frame_bytes = (uint32_t)g_aud_ch * (uint32_t)(g_aud_bits / 8U);
    if (frame_bytes == 0) frame_bytes = 1;
    uint32_t in_frames = bytes / frame_bytes;
    if (in_frames == 0) return (int)bytes;

    /* Resample to 48 kHz 16-bit signed stereo LE (max 16384 stereo frames = 65536 bytes) */
    uint32_t out_frames = (uint32_t)(((uint64_t)in_frames * 48000ULL) / (uint64_t)g_aud_rate);
    if (out_frames > 16384U) out_frames = 16384U;
    if (out_frames < 64U) out_frames = 64U;
    uint32_t cbl = (out_frames * 4U + 127U) & ~127U;
    if (cbl > 65536U) cbl = 65536U;
    uint32_t active_frames = cbl / 4U;

    const uint8_t *in8 = (const uint8_t *)samples;
    int16_t *out16 = (int16_t *)g_hda_pcm;
    kmemset(g_hda_pcm, 0, cbl);
    for (uint32_t i = 0; i < out_frames && i < active_frames; i++) {
        uint32_t si = (uint32_t)(((uint64_t)i * (uint64_t)g_aud_rate) / 48000ULL);
        if (si >= in_frames) si = in_frames - 1U;
        const uint8_t *fp = in8 + si * frame_bytes;
        int16_t l = 0, r = 0;
        if (g_aud_bits == 16) {
            l = (int16_t)((uint16_t)fp[0] | ((uint16_t)fp[1] << 8));
            r = (g_aud_ch == 2) ? (int16_t)((uint16_t)fp[2] | ((uint16_t)fp[3] << 8)) : l;
        } else {
            l = (int16_t)(((int)fp[0] - 128) * 256);
            r = (g_aud_ch == 2) ? (int16_t)(((int)fp[1] - 128) * 256) : l;
        }
        out16[i * 2]     = l;
        out16[i * 2 + 1] = r;
    }

    /* Split CBL across 2 BDL entries (required by HDA LVI >= 1) */
    uint32_t half = (cbl / 2U) & ~127U;
    if (half < 128U) half = 128U;
    uint32_t rem = cbl - half;
    g_hda_bdl[0] = (uint32_t)g_hda_pcm_phys;
    g_hda_bdl[1] = (uint32_t)(g_hda_pcm_phys >> 32);
    g_hda_bdl[2] = half;
    g_hda_bdl[3] = 0;
    uint64_t p2 = g_hda_pcm_phys + half;
    g_hda_bdl[4] = (uint32_t)p2;
    g_hda_bdl[5] = (uint32_t)(p2 >> 32);
    g_hda_bdl[6] = rem;
    g_hda_bdl[7] = 0;

    /* Reset Output Stream 0 and start DMA (non-blocking) */
    uint32_t sd = 0x80U + (uint32_t)g_hda_iss * 0x20U;
    hda_w8(sd + 0x00, 0x00); /* RUN=0 */
    for (int t = 0; t < 10000 && (hda_r8(sd + 0x00) & 0x02U); t++) cpu_pause();
    hda_w8(sd + 0x00, 0x01); /* SRST=1 */
    for (int t = 0; t < 10000 && !(hda_r8(sd + 0x00) & 0x01U); t++) cpu_pause();
    hda_w8(sd + 0x00, 0x00); /* SRST=0 */
    for (int t = 0; t < 10000 && (hda_r8(sd + 0x00) & 0x01U); t++) cpu_pause();

    hda_w8(sd + 0x03, 0x1CU); /* clear SD_STS */
    hda_w32(sd + 0x08, cbl);  /* SD_CBL */
    hda_w16(sd + 0x0C, 1U);   /* SD_LVI = 1 (2 BDL entries) */
    hda_w16(sd + 0x12, 0x0011U); /* SD_FMT = 48 kHz, 16-bit, stereo */
    hda_w32(sd + 0x18, (uint32_t)g_hda_bdl_phys);
    hda_w32(sd + 0x1C, (uint32_t)(g_hda_bdl_phys >> 32));
    hda_w8(sd + 0x02, 0x10U); /* Stream tag 1 */
    hda_w8(sd + 0x00, 0x02U); /* RUN = 1 */

    kprintf("[HDA] DMA playback active: %u B input (%u Hz %uch %u-bit) -> %u B 48kHz S16LE stereo (dac=%u)\n",
            bytes, g_aud_rate, g_aud_ch, g_aud_bits, cbl, (unsigned)g_hda_dac);
    return (int)bytes;
}
static void hda_close(void) { /* Leave Output Stream 0 DMA running so short sounds finish cleanly */ }

static const uk_audio_ops_t g_hda_ops = {
    .name = "intel_hda",
    .open = hda_open,
    .write_pcm = hda_write_pcm,
    .close = hda_close,
};

int hda_driver_init(void) {
    int found = 0;
    for (int i = 0; i < pci_dev_count(); i++) {
        const pci_dev_t *d = pci_get_dev(i);
        if (d && d->class_code == 0x04 && (d->subclass == 0x03 || d->subclass == 0x01)) {
            if (d->bar[0]) {
                pci_enable_busmaster(d);
                vmm_map_mmio(d->bar[0], 0x4000);
                if (d->subclass == 0x03) {
                    g_hda_base = (volatile uint8_t *)(uintptr_t)d->bar[0];
                    /* Bring HDA out of reset (GCTL.CRST = 1) */
                    hda_w32(0x08, hda_r32(0x08) | 1U);
                    for (int t = 0; t < 100000 && !(hda_r32(0x08) & 1U); t++) cpu_pause();
                    uint16_t statests = 0;
                    for (int w = 0; w < 10; w++) {
                        statests = hda_r16(0x0E);
                        if (statests != 0) break;
                        timer_sleep_ms(2);
                    }
                    uint16_t gcap = hda_r16(0x00);
                    g_hda_iss = (uint8_t)((gcap >> 8) & 0x0FU);
                    g_hda_oss = (uint8_t)((gcap >> 12) & 0x0FU);
                    for (int cad = 0; cad < 15; cad++) {
                        if (statests & (1U << cad)) { hda_setup_codec(cad); break; }
                    }
                    g_hda_pcm = (uint8_t *)dma_alloc_coherent(65536, &g_hda_pcm_phys);
                    g_hda_bdl = (uint32_t *)dma_alloc_coherent(4096, &g_hda_bdl_phys);
                    kprintf("[HDA] Intel HD Audio %02x:%02x.%u ven=%04x dev=%04x STATESTS=0x%x codec=%d afg=%u dac=%u pin=%u iss=%u oss=%u\n",
                            d->bus, d->dev, d->func, d->vendor_id, d->device_id,
                            statests, g_hda_codec, (unsigned)g_hda_afg, (unsigned)g_hda_dac,
                            (unsigned)g_hda_pin, (unsigned)g_hda_iss, (unsigned)g_hda_oss);
                } else {
                    kprintf("[AUDIO] Legacy/AC97 audio controller %02x:%02x.%u\n", d->bus, d->dev, d->func);
                }
                found = 1;
            }
        }
    }
    if (found) uk_audio_register(&g_hda_ops);
    return 0;
}

int printer_driver_init(void) {
    uk_printer_register(&g_default_prn);
    return 0;
}

/* USB Printer class (0x07) hook */
static uk_usb_iface_t *g_usb_prn = NULL;
static int usb_prn_write(const void *data, uint32_t len) {
    if (!g_usb_prn || !g_usb_prn->ep_out) return spool_write(data, len);
    uint32_t act = 0;
    return xhci_bulk_xfer(g_usb_prn, false, (void *)data, len, &act) == 0 ? (int)act : -1;
}
static const uk_printer_ops_t g_usb_prn_ops = {
    .name = "usb_printer",
    .write_bytes = usb_prn_write,
    .get_status = spool_status,
};
void usb_printer_bind(uk_usb_iface_t *u) {
    g_usb_prn = u;
    uk_printer_register(&g_usb_prn_ops);
    kprintf("[USB-PRN] Bound USB Printer Class device slot=%u ep_out=%u\n", u->slot_id, u->ep_out);
}
