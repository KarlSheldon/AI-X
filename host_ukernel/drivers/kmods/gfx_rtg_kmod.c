#include "ukernel.h"

/* Loadable ELF64 RTG Graphics Expansion Module (.kmod)
 * Accelerates GOP framebuffer clear/fill_rect/blit_argb via 64-bit paired-pixel writes. */

const char kmod_desc[] = "RTG GOP Accelerated Graphics Driver v1.0 (.kmod)";

static uint32_t *g_rtg_fb = NULL;
static uint32_t  g_rtg_w = 0, g_rtg_h = 0, g_rtg_pitch = 0, g_rtg_fmt = 0;

static inline uint32_t rtg_pack(uint32_t argb) {
    if (g_rtg_fmt == BI_FB_FMT_RGBX8888) {
        uint32_t r = (argb >> 16) & 0xFFU;
        uint32_t g = (argb >> 8) & 0xFFU;
        uint32_t b = argb & 0xFFU;
        return r | (g << 8) | (b << 16);
    }
    return argb & 0x00FFFFFFU;
}

static uint32_t rtg_w(void) { return g_rtg_w; }
static uint32_t rtg_h(void) { return g_rtg_h; }

static void rtg_fill_span(uint32_t *dst, uint32_t count, uint32_t px) {
    uint64_t p64 = ((uint64_t)px << 32) | (uint64_t)px;
    if (((uintptr_t)dst & 7U) && count > 0) {
        *dst++ = px;
        count--;
    }
    uint64_t *d64 = (uint64_t *)dst;
    while (count >= 2U) {
        *d64++ = p64;
        count -= 2U;
    }
    if (count) *((uint32_t *)d64) = px;
}

static void rtg_clear(uint32_t argb) {
    if (!g_rtg_fb) return;
    uint32_t px = rtg_pack(argb);
    if (g_rtg_pitch == g_rtg_w) {
        rtg_fill_span(g_rtg_fb, g_rtg_w * g_rtg_h, px);
        return;
    }
    for (uint32_t y = 0; y < g_rtg_h; y++) {
        rtg_fill_span(g_rtg_fb + (size_t)y * g_rtg_pitch, g_rtg_w, px);
    }
}

static void rtg_fill_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t argb) {
    if (!g_rtg_fb || x >= g_rtg_w || y >= g_rtg_h) return;
    if (x + w > g_rtg_w) w = g_rtg_w - x;
    if (y + h > g_rtg_h) h = g_rtg_h - y;
    uint32_t px = rtg_pack(argb);
    for (uint32_t r = 0; r < h; r++) {
        rtg_fill_span(g_rtg_fb + (size_t)(y + r) * g_rtg_pitch + x, w, px);
    }
}

static void rtg_blit_argb(uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                          const uint32_t *src, uint32_t src_pitch) {
    if (!g_rtg_fb || !src || x >= g_rtg_w || y >= g_rtg_h) return;
    if (src_pitch == 0) src_pitch = w;
    if (x + w > g_rtg_w) w = g_rtg_w - x;
    if (y + h > g_rtg_h) h = g_rtg_h - y;
    for (uint32_t r = 0; r < h; r++) {
        uint32_t *dst = g_rtg_fb + (size_t)(y + r) * g_rtg_pitch + x;
        const uint32_t *srow = src + (size_t)r * src_pitch;
        if (g_rtg_fmt != BI_FB_FMT_RGBX8888) {
            uint32_t c = 0;
            for (; c + 1U < w; c += 2U) {
                uint64_t v = ((uint64_t)(srow[c] & 0x00FFFFFFU)) |
                             ((uint64_t)(srow[c + 1U] & 0x00FFFFFFU) << 32);
                *(uint64_t *)(dst + c) = v;
            }
            if (c < w) dst[c] = srow[c] & 0x00FFFFFFU;
        } else {
            for (uint32_t c = 0; c < w; c++) dst[c] = rtg_pack(srow[c]);
        }
    }
}

static void rtg_reconfigure(uint32_t w, uint32_t h, uint32_t pitch) {
    g_rtg_w = w;
    g_rtg_h = h;
    g_rtg_pitch = pitch;
}

static const gpu_drv_ops_t g_rtg_ops = {
    .name = "gfx_rtg",
    .get_width = rtg_w,
    .get_height = rtg_h,
    .clear = rtg_clear,
    .fill_rect = rtg_fill_rect,
    .blit_argb = rtg_blit_argb,
    .reconfigure = rtg_reconfigure,
};

int kmod_init(void) {
    g_rtg_fb    = fb_ptr();
    g_rtg_w     = fb_width();
    g_rtg_h     = fb_height();
    g_rtg_pitch = fb_pitch();
    g_rtg_fmt   = fb_format();
    if (!g_rtg_fb || g_rtg_w == 0 || g_rtg_h == 0) {
        kprintf("[KMOD-GFX] No linear framebuffer available (standby).\n");
        return 0;
    }
    const char *adapter = "Generic GOP";
    for (int i = 0; i < pci_dev_count(); i++) {
        const pci_dev_t *d = pci_get_dev(i);
        if (!d || d->class_code != 0x03) continue;
        if (d->vendor_id == 0x1234U && d->device_id == 0x1111U) adapter = "QEMU/Bochs VGA";
        else if (d->vendor_id == 0x15ADU && d->device_id == 0x0405U) adapter = "VMware SVGA II";
        else if (d->vendor_id == 0x80EEU && d->device_id == 0xBEEFU) adapter = "VirtualBox VGA";
        break;
    }
    fb_register_gpu_ops(&g_rtg_ops);
    kprintf("[KMOD-GFX] RTG accelerated framebuffer ops online (%s, %ux%u pitch=%u)\n",
            adapter, g_rtg_w, g_rtg_h, g_rtg_pitch);
    return 0;
}

int kmod_exit(void) {
    fb_register_gpu_ops(NULL);
    kprintf("[KMOD-GFX] RTG accelerated framebuffer ops unloaded.\n");
    return 0;
}
