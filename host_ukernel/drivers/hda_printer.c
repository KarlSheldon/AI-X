#include "ukernel.h"

/* Clean-room Intel HDA Audio + USB/Spooler Printer drivers */
static uint8_t g_prn_spool[4096];
static uint32_t g_prn_spool_len = 0;

static int spool_write(const void *data, uint32_t len) {
    const uint8_t *p = (const uint8_t *)data;
    for (uint32_t i = 0; i < len; i++) {
        if (g_prn_spool_len < sizeof(g_prn_spool)) {
            g_prn_spool[g_prn_spool_len++] = p[i];
        }
    }
    kprintf("[PRN] Spooled %u byte(s) (total %u)\n", len, g_prn_spool_len);
    return (int)len;
}
static int spool_status(void) { return 0; /* ready/online */ }

static const uk_printer_ops_t g_default_prn = {
    .name = "spooler_prt",
    .write_bytes = spool_write,
    .get_status = spool_status,
};

static uint32_t g_hda_samples = 0;
static int hda_open(uint32_t rate, uint8_t ch, uint8_t bits) {
    kprintf("[HDA] Audio stream opened: %u Hz, %u ch, %u-bit\n", rate, ch, bits);
    return 0;
}
static int hda_write_pcm(const void *samples, uint32_t bytes) {
    (void)samples;
    g_hda_samples += bytes;
    return (int)bytes;
}
static void hda_close(void) {}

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
                volatile uint32_t *mmio = (volatile uint32_t *)(uintptr_t)d->bar[0];
                if (d->subclass == 0x03) {
                    /* Bring HDA out of reset (GCTL.CRST = 1) */
                    mmio[0x08 / 4] |= 1U;
                    for (int t = 0; t < 100000 && !(mmio[0x08 / 4] & 1U); t++) cpu_pause();
                    uint16_t statests = (uint16_t)(mmio[0x0E / 4] >> 16);
                    kprintf("[HDA] Intel HD Audio %02x:%02x.%u ven=%04x dev=%04x STATESTS=0x%x\n",
                            d->bus, d->dev, d->func, d->vendor_id, d->device_id, statests);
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
