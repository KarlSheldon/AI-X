#define _POSIX_C_SOURCE 200809L
#include "aw_common.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <time.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <png.h>
#include <jpeglib.h>
#include <webp/decode.h>
#define NANOSVG_IMPLEMENTATION
#include <nanosvg/nanosvg.h>
#define NANOSVGRAST_IMPLEMENTATION
#include <nanosvg/nanosvgrast.h>
#include <amigaos68k/amiga_lvo.h>

static uint32_t aw_ren_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL);
}

static FT_Library g_ft = NULL;
static FT_Face    g_face_sans = NULL;
static FT_Face    g_face_mono = NULL;
static bool       g_mono_tried = false;
static int        g_last_sans_px = 0;
static int        g_last_mono_px = 0;

/* 2-way set-associative 512-slot FreeType Glyph Cache backed by a single 96 KiB slab */
#define AW_GLYPH_SETS        256
#define AW_GLYPH_WAYS        2
#define AW_GLYPH_SLAB_BYTES  (96U * 1024U)

typedef struct aw_glyph_entry {
    uint32_t key; /* (mono<<16) | (px<<8) | ch, 0 = empty */
    int16_t  bmp_left;
    int16_t  bmp_top;
    uint16_t w;
    uint16_t h;
    int16_t  adv_x;
    uint16_t pad;
    uint32_t slab_off;
} aw_glyph_entry_t;

static aw_glyph_entry_t g_glyph_tab[AW_GLYPH_SETS][AW_GLYPH_WAYS];
static uint8_t          g_glyph_lru[AW_GLYPH_SETS];
static uint8_t         *g_glyph_slab = NULL;
static size_t           g_glyph_used = 0;
static uint32_t         g_glyph_hits = 0;
static uint32_t         g_glyph_misses = 0;

void aw_glyph_cache_clear(void) {
    memset(g_glyph_tab, 0, sizeof(g_glyph_tab));
    memset(g_glyph_lru, 0, sizeof(g_glyph_lru));
    g_glyph_used = 0;
}

void aw_glyph_cache_stats(uint32_t *hits, uint32_t *misses, size_t *bytes) {
    if (hits) *hits = g_glyph_hits;
    if (misses) *misses = g_glyph_misses;
    if (bytes) *bytes = g_glyph_used;
}

static FT_Face aw_get_mono_face(void);

int aw_render_init(void) {
    if (FT_Init_FreeType(&g_ft) == 0) {
        if (FT_New_Face(g_ft, "/sys/Fonts/_TrueType/DejaVuSans.ttf", 0, &g_face_sans) != 0) {
            (void)FT_New_Face(g_ft, "/sys/Fonts/_TrueType/LiberationSans-Regular.ttf", 0, &g_face_sans);
        }
        (void)aw_get_mono_face();
    }
    g_last_sans_px = 0;
    g_last_mono_px = 0;
    if (!g_glyph_slab) g_glyph_slab = (uint8_t *)malloc(AW_GLYPH_SLAB_BYTES);
    aw_glyph_cache_clear();
    return 0;
}

static FT_Face aw_get_mono_face(void) {
    if (!g_mono_tried) {
        g_mono_tried = true;
        if (g_ft && FT_New_Face(g_ft, "/sys/Fonts/_TrueType/DejaVuSansMono.ttf", 0, &g_face_mono) != 0) {
            g_face_mono = NULL;
        }
        g_last_mono_px = 0;
    }
    return g_face_mono ? g_face_mono : g_face_sans;
}

void aw_render_shutdown(void) {
    aw_glyph_cache_clear();
    free(g_glyph_slab);
    g_glyph_slab = NULL;
    if (g_face_mono && g_face_mono != g_face_sans) FT_Done_Face(g_face_mono);
    if (g_face_sans) FT_Done_Face(g_face_sans);
    g_face_mono = g_face_sans = NULL;
    g_mono_tried = false;
    g_last_sans_px = 0;
    g_last_mono_px = 0;
    if (g_ft) { FT_Done_FreeType(g_ft); g_ft = NULL; }
}

/* ==================== Shared Bounded LRU Image Cache ==================== */
static void aw_img_free_slot(aw_app_t *app, int i) {
    if (app->img_cache[i].argb) {
        if (app->img_cache_bytes >= app->img_cache[i].bytes)
            app->img_cache_bytes -= app->img_cache[i].bytes;
        else
            app->img_cache_bytes = 0;
        free(app->img_cache[i].argb);
        app->img_cache[i].argb = NULL;
    }
    free(app->img_cache[i].key);
    app->img_cache[i].key = NULL;
    app->img_cache[i].w = 0;
    app->img_cache[i].h = 0;
    app->img_cache[i].bytes = 0;
    app->img_cache[i].last_tick = 0;
}

void aw_img_cache_clear(aw_app_t *app) {
    if (!app) return;
    for (int i = 0; i < AW_IMG_CACHE_SLOTS; i++) {
        if (app->img_cache[i].argb || app->img_cache[i].key) {
            aw_img_free_slot(app, i);
        }
    }
    app->img_cache_bytes = 0;
}

int aw_img_cache_get(aw_app_t *app, const char *key) {
    if (!app || !key || !key[0]) return -1;
    for (int i = 0; i < AW_IMG_CACHE_SLOTS; i++) {
        if (app->img_cache[i].key && app->img_cache[i].argb &&
            strcmp(app->img_cache[i].key, key) == 0) {
            app->img_cache[i].last_tick = ++app->img_cache_tick;
            app->img_cache_hits++;
            return i;
        }
    }
    return -1;
}

int aw_img_cache_put(aw_app_t *app, const char *key, uint32_t *argb, int w, int h) {
    if (!app || !key || !argb || w <= 0 || h <= 0) {
        free(argb);
        return -1;
    }
    size_t bytes = (size_t)w * (size_t)h * 4U;
    size_t budget = app->img_cache_budget ? app->img_cache_budget : AW_IMG_CACHE_DEF;
    if (bytes > budget) {
        free(argb);
        return -1;
    }
    /* Evict LRU entries until bytes fit within budget */
    while (app->img_cache_bytes + bytes > budget) {
        int victim = -1;
        uint32_t oldest = UINT32_MAX;
        for (int i = 0; i < AW_IMG_CACHE_SLOTS; i++) {
            if (app->img_cache[i].argb && app->img_cache[i].last_tick < oldest) {
                oldest = app->img_cache[i].last_tick;
                victim = i;
            }
        }
        if (victim < 0) break;
        aw_img_free_slot(app, victim);
        app->img_cache_evictions++;
    }
    int slot = -1;
    for (int i = 0; i < AW_IMG_CACHE_SLOTS; i++) {
        if (!app->img_cache[i].argb) { slot = i; break; }
    }
    if (slot < 0) {
        int victim = 0;
        uint32_t oldest = app->img_cache[0].last_tick;
        for (int i = 1; i < AW_IMG_CACHE_SLOTS; i++) {
            if (app->img_cache[i].last_tick < oldest) {
                oldest = app->img_cache[i].last_tick;
                victim = i;
            }
        }
        aw_img_free_slot(app, victim);
        app->img_cache_evictions++;
        slot = victim;
    }
    app->img_cache[slot].key = strdup(key);
    if (!app->img_cache[slot].key) { free(argb); return -1; }
    app->img_cache[slot].argb = argb;
    app->img_cache[slot].w = w;
    app->img_cache[slot].h = h;
    app->img_cache[slot].bytes = bytes;
    app->img_cache[slot].last_tick = ++app->img_cache_tick;
    app->img_cache_bytes += bytes;
    return slot;
}

/* ==================== Single-Buffer Pixel Helpers ==================== */
static inline uint32_t aw_div255(uint32_t v) {
    return (v + 1U + (v >> 8)) >> 8;
}

static void aw_swizzle_rgba_to_argb_inplace(uint8_t *buf, size_t n_pixels) {
    uint32_t *out = (uint32_t *)buf;
    for (size_t i = 0; i < n_pixels; i++) {
        uint8_t r = buf[i * 4 + 0];
        uint8_t g = buf[i * 4 + 1];
        uint8_t b = buf[i * 4 + 2];
        uint8_t a = buf[i * 4 + 3];
        out[i] = aw_argb(a, r, g, b);
    }
}

static void aw_downscale_argb_inplace(uint32_t **argb, int *w, int *h, int max_w, int max_h) {
    int sw = *w, sh = *h;
    if (!*argb || sw <= 0 || sh <= 0) return;
    if (sw <= max_w && sh <= max_h) return;
    int dw = sw, dh = sh;
    if (dw > max_w) { dh = (int)(((long long)dh * max_w) / dw); dw = max_w; }
    if (dh > max_h) { dw = (int)(((long long)dw * max_h) / dh); dh = max_h; }
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;
    uint32_t *dst = (uint32_t *)malloc((size_t)dw * (size_t)dh * 4U);
    if (!dst) return;
    uint32_t step_x = ((uint32_t)sw << 16) / (uint32_t)dw;
    uint32_t step_y = ((uint32_t)sh << 16) / (uint32_t)dh;
    uint32_t sy_fp = 0;
    for (int y = 0; y < dh; y++, sy_fp += step_y) {
        const uint32_t *sr = (*argb) + (size_t)(sy_fp >> 16) * (size_t)sw;
        uint32_t *dr = dst + (size_t)y * (size_t)dw;
        uint32_t sx_fp = 0;
        for (int x = 0; x < dw; x++, sx_fp += step_x) {
            dr[x] = sr[sx_fp >> 16];
        }
    }
    free(*argb);
    *argb = dst;
    *w = dw;
    *h = dh;
}

static inline void aw_put_px_fast(uint32_t *dst_ptr, uint32_t c) {
    uint32_t a = c >> 24;
    if (a == 255U) { *dst_ptr = c; return; }
    if (a == 0U) return;
    uint32_t dst = *dst_ptr;
    uint32_t ia = 255U - a;
    uint32_t r = aw_div255(((c >> 16) & 255U) * a + ((dst >> 16) & 255U) * ia);
    uint32_t g = aw_div255(((c >> 8) & 255U) * a + ((dst >> 8) & 255U) * ia);
    uint32_t b = aw_div255((c & 255U) * a + (dst & 255U) * ia);
    *dst_ptr = 0xFF000000U | (r << 16) | (g << 8) | b;
}

static void aw_fill_rect(uint32_t *fb, int fw, int fh, int x, int y, int w, int h, uint32_t c) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > fw) w = fw - x;
    if (y + h > fh) h = fh - y;
    if (w <= 0 || h <= 0) return;
    int end = x + w;
    for (int j = y; j < y + h; j++) {
        uint32_t *row = fb + j * fw;
        int i = x;
        for (; i + 4 <= end; i += 4) {
            row[i]     = c;
            row[i + 1] = c;
            row[i + 2] = c;
            row[i + 3] = c;
        }
        for (; i < end; i++) row[i] = c;
    }
}

static void aw_draw_rect(uint32_t *fb, int fw, int fh, int x, int y, int w, int h, int bw, uint32_t c) {
    aw_fill_rect(fb, fw, fh, x, y, w, bw, c);
    aw_fill_rect(fb, fw, fh, x, y + h - bw, w, bw, c);
    aw_fill_rect(fb, fw, fh, x, y, bw, h, c);
    aw_fill_rect(fb, fw, fh, x + w - bw, y, bw, h, c);
}

static void aw_blit_img(uint32_t *fb, int fw, int fh, int dx, int dy,
                        const uint32_t *src, int sw, int sh, int clip_y0, int clip_y1) {
    if (!src || sw <= 0 || sh <= 0) return;
    int y0 = dy < clip_y0 ? clip_y0 : dy;
    if (y0 < 0) y0 = 0;
    int y1 = dy + sh;
    if (y1 > clip_y1) y1 = clip_y1;
    if (y1 > fh) y1 = fh;
    int x0 = dx < 0 ? 0 : dx;
    int x1 = dx + sw;
    if (x1 > fw) x1 = fw;
    if (x0 >= x1 || y0 >= y1) return;
    int sx0 = x0 - dx;
    for (int py = y0; py < y1; py++) {
        const uint32_t *sr = src + (size_t)(py - dy) * (size_t)sw + (size_t)sx0;
        uint32_t *dr = fb + (size_t)py * (size_t)fw + (size_t)x0;
        int n = x1 - x0;
        for (int i = 0; i < n; i++) {
            uint32_t c = sr[i];
            if ((c >> 24) == 255U) dr[i] = c;
            else if (c >> 24) aw_put_px_fast(&dr[i], c);
        }
    }
}

static const aw_glyph_entry_t *aw_glyph_get(FT_Face face, bool mono, int px, uint32_t ch) {
    uint32_t key = ((uint32_t)(mono ? 1U : 0U) << 24) | ((uint32_t)(px & 0xFF) << 16) | (ch & 0xFFFFU);
    if (key == 0U) key = 1U;
    uint32_t set = ((key * 2654435761U) >> 24) & (AW_GLYPH_SETS - 1U);
    if (g_glyph_slab) {
        if (g_glyph_tab[set][0].key == key) {
            g_glyph_hits++;
            g_glyph_lru[set] = 1U;
            return &g_glyph_tab[set][0];
        }
        if (g_glyph_tab[set][1].key == key) {
            g_glyph_hits++;
            g_glyph_lru[set] = 0U;
            return &g_glyph_tab[set][1];
        }
    }
    g_glyph_misses++;
    int *last_px = (face == g_face_mono) ? &g_last_mono_px : &g_last_sans_px;
    if (*last_px != px) {
        FT_Set_Pixel_Sizes(face, 0, (FT_UInt)px);
        *last_px = px;
    }
    if (FT_Load_Char(face, (FT_ULong)ch, FT_LOAD_RENDER | FT_LOAD_NO_HINTING) != 0) return NULL;
    FT_GlyphSlot g = face->glyph;
    size_t gw = g->bitmap.width;
    size_t gh = g->bitmap.rows;
    size_t need = gw * gh;
    if (!g_glyph_slab || need > 2048U) return NULL;
    if (g_glyph_used + need > AW_GLYPH_SLAB_BYTES) aw_glyph_cache_clear();
    uint32_t off = (uint32_t)g_glyph_used;
    for (size_t r = 0; r < gh; r++) {
        memcpy(g_glyph_slab + off + r * gw, g->bitmap.buffer + r * (size_t)g->bitmap.pitch, gw);
    }
    g_glyph_used += need;
    uint8_t way = (g_glyph_tab[set][0].key == 0U) ? 0U :
                  ((g_glyph_tab[set][1].key == 0U) ? 1U : g_glyph_lru[set]);
    g_glyph_lru[set] = (uint8_t)(way ^ 1U);
    aw_glyph_entry_t *e = &g_glyph_tab[set][way];
    e->key = key;
    e->bmp_left = (int16_t)g->bitmap_left;
    e->bmp_top = (int16_t)g->bitmap_top;
    e->w = (uint16_t)gw;
    e->h = (uint16_t)gh;
    e->adv_x = (int16_t)(g->advance.x >> 6);
    e->slab_off = off;
    return e;
}

static uint32_t aw_utf8_next(const char **pp) {
    const unsigned char *s = (const unsigned char *)*pp;
    unsigned char c = *s;
    if (c == 0) return 0;
    if (c < 0x80U) { *pp = (const char *)(s + 1); return c; }
    if ((c & 0xE0U) == 0xC0U && (s[1] & 0xC0U) == 0x80U) {
        uint32_t cp = ((uint32_t)(c & 0x1FU) << 6) | (uint32_t)(s[1] & 0x3FU);
        *pp = (const char *)(s + 2);
        return cp;
    }
    if ((c & 0xF0U) == 0xE0U && (s[1] & 0xC0U) == 0x80U && (s[2] & 0xC0U) == 0x80U) {
        uint32_t cp = ((uint32_t)(c & 0x0FU) << 12) | ((uint32_t)(s[1] & 0x3FU) << 6) | (uint32_t)(s[2] & 0x3FU);
        *pp = (const char *)(s + 3);
        return cp;
    }
    if ((c & 0xF8U) == 0xF0U && s[1] && s[2] && s[3]) {
        *pp = (const char *)(s + 4);
        return '?';
    }
    *pp = (const char *)(s + 1);
    return (uint32_t)c;
}

static int aw_draw_text(uint32_t *fb, int fw, int fh, int x, int y, const char *s,
                        int px_size, uint32_t color, bool mono, int max_w, int clip_y0, int clip_y1) {
    if (!s || !s[0]) return 0;
    FT_Face face = mono ? aw_get_mono_face() : g_face_sans;
    if (!face) face = g_face_sans;
    if (!face) {
        int cx = x;
        for (const char *p = s; *p && (max_w <= 0 || cx - x + 7 <= max_w); p++) {
            if (*p != ' ') aw_fill_rect(fb, fw, fh, cx + 1, y - 6, 4, 6, color);
            cx += 6;
        }
        return cx - x;
    }
    int px = px_size > 8 ? px_size : 12;
    if (px > 48) px = 48;
    bool use_mono = (face == g_face_mono);
    uint32_t opaque_c = 0xFF000000U | (color & 0x00FFFFFFU);
    uint32_t fg_rb = color & 0x00FF00FFU;
    uint32_t fg_g  = color & 0x0000FF00U;
    int cy0 = clip_y0 < 0 ? 0 : clip_y0;
    int cy1 = clip_y1 > fh ? fh : clip_y1;
    int cx = x;
    const char *p = s;
    while (*p) {
        if (*p == '\n') break;
        uint32_t ch = aw_utf8_next(&p);
        if (ch < 32U) continue;
        if (max_w > 0 && cx - x + px / 2 > max_w) break;
        const aw_glyph_entry_t *ge = aw_glyph_get(face, use_mono, px, ch);
        if (!ge) {
            if (g_glyph_slab) { cx += px / 2; continue; }
            continue;
        }
        int gx = cx + ge->bmp_left;
        int gy = y - ge->bmp_top;
        int ry0 = gy < cy0 ? cy0 - gy : 0;
        int ry1 = gy + (int)ge->h > cy1 ? cy1 - gy : (int)ge->h;
        int rx0 = gx < 0 ? -gx : 0;
        int rx1 = gx + (int)ge->w > fw ? fw - gx : (int)ge->w;
        const uint8_t *bmp = g_glyph_slab + ge->slab_off;
        for (int r = ry0; r < ry1; r++) {
            uint32_t *drow = fb + (size_t)(gy + r) * (size_t)fw + (size_t)gx;
            const uint8_t *srow = bmp + (size_t)r * (size_t)ge->w;
            for (int c = rx0; c < rx1; c++) {
                uint32_t a = srow[c];
                if (a > 8U) {
                    if (a == 255U) {
                        drow[c] = opaque_c;
                    } else {
                        uint32_t dst = drow[c];
                        uint32_t ia = 255U - a;
                        uint32_t rb = ((fg_rb * a + (dst & 0x00FF00FFU) * ia + 0x00800080U) >> 8) & 0x00FF00FFU;
                        uint32_t gg = ((fg_g  * a + (dst & 0x0000FF00U) * ia + 0x00008000U) >> 8) & 0x0000FF00U;
                        drow[c] = 0xFF000000U | rb | gg;
                    }
                }
            }
        }
        cx += ge->adv_x;
    }
    return cx - x;
}

static int aw_draw_text_wrap(uint32_t *fb, int fw, int fh, int x, int y, const char *s,
                             int px_size, uint32_t color, bool mono, int max_w, int clip_y0, int clip_y1) {
    if (!s || !s[0]) return 0;
    int lh = px_size + 5;
    int cw = (px_size * (mono ? 62 : 64)) / 100;
    if (cw < 6) cw = 6;
    int max_chars = max_w / cw;
    if (max_chars < 16) max_chars = 16;
    const char *p = s;
    int row = 0;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t seg_len = nl ? (size_t)(nl - p) : strlen(p);
        if (seg_len == 0 && nl) { row++; p = nl + 1; if (row > 36) break; continue; }
        size_t take = seg_len < (size_t)max_chars ? seg_len : (size_t)max_chars;
        if (!mono && take < seg_len) {
            size_t sp = take;
            while (sp > 0 && p[sp] != ' ') sp--;
            if (sp > 0) take = sp;
        }
        char line[256];
        size_t cp = take < sizeof(line) - 1 ? take : sizeof(line) - 1;
        memcpy(line, p, cp);
        line[cp] = 0;
        aw_draw_text(fb, fw, fh, x, y + row * lh + px_size, line, px_size, color, mono, max_w, clip_y0, clip_y1);
        p += take;
        if (take == seg_len && nl) p = nl + 1;
        else if (!mono) while (*p == ' ') p++;
        row++;
        if (row > 36) break;
    }
    return row * lh;
}

/* ==================== Single-Buffer Image Decoders ==================== */
typedef struct aw_png_src { const uint8_t *d; size_t len, pos; } aw_png_src_t;
static void aw_png_read(png_structp png, png_bytep out, png_size_t n) {
    aw_png_src_t *s = (aw_png_src_t *)png_get_io_ptr(png);
    if (s->pos + n > s->len) png_error(png, "EOF");
    memcpy(out, s->d + s->pos, n);
    s->pos += n;
}

static int aw_dec_png(const uint8_t *d, size_t len, uint32_t **out, int *ow, int *oh) {
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!png) return -1;
    png_infop info = png_create_info_struct(png);
    if (!info) { png_destroy_read_struct(&png, NULL, NULL); return -1; }
    if (setjmp(png_jmpbuf(png))) { png_destroy_read_struct(&png, &info, NULL); return -1; }
    aw_png_src_t src = { d, len, 0 };
    png_set_read_fn(png, &src, aw_png_read);
    png_read_info(png, info);
    png_uint_32 w = png_get_image_width(png, info);
    png_uint_32 h = png_get_image_height(png, info);
    if (w == 0 || h == 0 || w > 4096 || h > 4096) {
        png_destroy_read_struct(&png, &info, NULL);
        return -1;
    }
    int ct = png_get_color_type(png, info);
    int bd = png_get_bit_depth(png, info);
    if (bd == 16) png_set_strip_16(png);
    if (ct == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(png);
    if (ct == PNG_COLOR_TYPE_GRAY && bd < 8) png_set_expand_gray_1_2_4_to_8(png);
    if (png_get_valid(png, info, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(png);
    if (ct == PNG_COLOR_TYPE_RGB || ct == PNG_COLOR_TYPE_GRAY || ct == PNG_COLOR_TYPE_PALETTE)
        png_set_filler(png, 0xFF, PNG_FILLER_AFTER);
    if (ct == PNG_COLOR_TYPE_GRAY || ct == PNG_COLOR_TYPE_GRAY_ALPHA) png_set_gray_to_rgb(png);
    png_read_update_info(png, info);

    uint8_t *buf = (uint8_t *)malloc((size_t)w * (size_t)h * 4U);
    png_bytep *rows = (png_bytep *)malloc((size_t)h * sizeof(png_bytep));
    if (!buf || !rows) { free(buf); free(rows); png_destroy_read_struct(&png, &info, NULL); return -1; }
    for (png_uint_32 y = 0; y < h; y++) rows[y] = buf + (size_t)y * (size_t)w * 4U;
    png_read_image(png, rows);
    png_destroy_read_struct(&png, &info, NULL);
    free(rows);
    /* Single-buffer in-place swizzle + viewport cap downscale */
    aw_swizzle_rgba_to_argb_inplace(buf, (size_t)w * (size_t)h);
    uint32_t *argb = (uint32_t *)buf;
    int iw = (int)w, ih = (int)h;
    aw_downscale_argb_inplace(&argb, &iw, &ih, AW_IMG_MAX_W, AW_IMG_MAX_H);
    *out = argb; *ow = iw; *oh = ih;
    return 0;
}

static int aw_dec_jpeg(const uint8_t *d, size_t len, uint32_t **out, int *ow, int *oh) {
    struct jpeg_decompress_struct cinfo;
    struct jpeg_error_mgr jerr;
    cinfo.err = jpeg_std_error(&jerr);
    jpeg_create_decompress(&cinfo);
    jpeg_mem_src(&cinfo, d, len);
    if (jpeg_read_header(&cinfo, TRUE) != JPEG_HEADER_OK) { jpeg_destroy_decompress(&cinfo); return -1; }
    cinfo.out_color_space = JCS_RGB;
    /* Hardware-friendly libjpeg DCT downscale when image exceeds viewport */
    cinfo.scale_num = 1;
    if (cinfo.image_width > (JDIMENSION)(AW_IMG_MAX_W * 4) || cinfo.image_height > (JDIMENSION)(AW_IMG_MAX_H * 4))
        cinfo.scale_denom = 8;
    else if (cinfo.image_width > (JDIMENSION)(AW_IMG_MAX_W * 2) || cinfo.image_height > (JDIMENSION)(AW_IMG_MAX_H * 2))
        cinfo.scale_denom = 4;
    else if (cinfo.image_width > (JDIMENSION)AW_IMG_MAX_W || cinfo.image_height > (JDIMENSION)AW_IMG_MAX_H)
        cinfo.scale_denom = 2;
    else
        cinfo.scale_denom = 1;

    jpeg_start_decompress(&cinfo);
    int w = (int)cinfo.output_width, h = (int)cinfo.output_height;
    uint32_t *argb = (uint32_t *)malloc((size_t)w * (size_t)h * 4U);
    uint8_t *row = (uint8_t *)malloc((size_t)w * 3U);
    if (!argb || !row) { free(argb); free(row); jpeg_destroy_decompress(&cinfo); return -1; }
    while (cinfo.output_scanline < cinfo.output_height) {
        int y = (int)cinfo.output_scanline;
        JSAMPROW rp = row;
        jpeg_read_scanlines(&cinfo, &rp, 1);
        for (int x = 0; x < w; x++) {
            argb[y * w + x] = aw_argb(255, row[x * 3], row[x * 3 + 1], row[x * 3 + 2]);
        }
    }
    free(row);
    jpeg_finish_decompress(&cinfo);
    jpeg_destroy_decompress(&cinfo);
    aw_downscale_argb_inplace(&argb, &w, &h, AW_IMG_MAX_W, AW_IMG_MAX_H);
    *out = argb; *ow = w; *oh = h;
    return 0;
}

static int aw_dec_webp(const uint8_t *d, size_t len, uint32_t **out, int *ow, int *oh) {
    int w = 0, h = 0;
    if (!WebPGetInfo(d, len, &w, &h) || w <= 0 || h <= 0 || w > 4096 || h > 4096) return -1;
    size_t sz = (size_t)w * (size_t)h * 4U;
    uint8_t *buf = (uint8_t *)malloc(sz);
    if (!buf) return -1;
    if (!WebPDecodeRGBAInto(d, len, buf, sz, w * 4)) { free(buf); return -1; }
    aw_swizzle_rgba_to_argb_inplace(buf, (size_t)w * (size_t)h);
    uint32_t *argb = (uint32_t *)buf;
    aw_downscale_argb_inplace(&argb, &w, &h, AW_IMG_MAX_W, AW_IMG_MAX_H);
    *out = argb; *ow = w; *oh = h;
    return 0;
}

int aw_decode_svg_bytes(const char *svg_text, uint32_t **out_argb, int *out_w, int *out_h) {
    if (!svg_text) return -1;
    char *copy = strdup(svg_text);
    if (!copy) return -1;
    NSVGimage *img = nsvgParse(copy, "px", 96.0f);
    free(copy);
    if (!img) return -1;
    int w = (int)img->width, h = (int)img->height;
    if (w <= 0) w = 240;
    if (h <= 0) h = 100;
    if (w > 640) { h = (h * 640) / w; w = 640; }
    if (h > 320) { w = (w * 320) / h; h = 320; }
    float scale = (img->width > 0) ? ((float)w / img->width) : 1.0f;
    NSVGrasterizer *rast = nsvgCreateRasterizer();
    uint8_t *buf = (uint8_t *)calloc((size_t)w * (size_t)h * 4U, 1);
    if (!rast || !buf) {
        free(buf);
        if (rast) nsvgDeleteRasterizer(rast);
        nsvgDelete(img);
        return -1;
    }
    nsvgRasterize(rast, img, 0, 0, scale, buf, w, h, w * 4);
    nsvgDeleteRasterizer(rast);
    nsvgDelete(img);
    aw_swizzle_rgba_to_argb_inplace(buf, (size_t)w * (size_t)h);
    *out_argb = (uint32_t *)buf; *out_w = w; *out_h = h;
    return 0;
}

static bool aw_buf_contains_svg(const uint8_t *data, size_t len) {
    size_t scan = len < 2048U ? len : 2048U;
    if (scan < 4U) return false;
    for (size_t i = 0; i + 4U <= scan; i++) {
        if (data[i] == '<' && (data[i + 1] == 's' || data[i + 1] == 'S') &&
            (data[i + 2] == 'v' || data[i + 2] == 'V') &&
            (data[i + 3] == 'g' || data[i + 3] == 'G')) return true;
    }
    return false;
}

int aw_decode_image_bytes(const uint8_t *data, size_t len, const char *hint,
                          uint32_t **out_argb, int *out_w, int *out_h) {
    (void)hint;
    if (!data || len < 8) return -1;
    if (memcmp(data, "\x89PNG\r\n\x1a\n", 8) == 0) return aw_dec_png(data, len, out_argb, out_w, out_h);
    if (data[0] == 0xFF && data[1] == 0xD8) return aw_dec_jpeg(data, len, out_argb, out_w, out_h);
    if (len >= 12 && memcmp(data, "RIFF", 4) == 0 && memcmp(data + 8, "WEBP", 4) == 0)
        return aw_dec_webp(data, len, out_argb, out_w, out_h);
    if (aw_buf_contains_svg(data, len)) {
        char *tmp = (char *)malloc(len + 1U);
        if (!tmp) return -1;
        memcpy(tmp, data, len);
        tmp[len] = 0;
        int rc = aw_decode_svg_bytes(tmp, out_argb, out_w, out_h);
        free(tmp);
        return rc;
    }
    /* Fallback to AmigaOS68k DataType bridge for GIF/BMP/ILBM/TGA/QOI/PDF */
    const char *tp = "/tmp/aw_dt_img";
    FILE *fp = fopen(tp, "wb");
    if (fp) { fwrite(data, 1, len, fp); fclose(fp); }
    amiga_dt_info_t info;
    uint32_t cap = 640U * 400U * 4U;
    uint32_t *buf = (uint32_t *)malloc(cap);
    int rc = -1;
    if (buf && amiga_dt_decode_argb(tp, &info, buf, cap) == 0 && info.w > 0 && info.h > 0) {
        size_t need = (size_t)info.w * (size_t)info.h * 4U;
        uint32_t *shrunk = (uint32_t *)realloc(buf, need);
        *out_argb = shrunk ? shrunk : buf;
        *out_w = (int)info.w;
        *out_h = (int)info.h;
        rc = 0;
    } else {
        free(buf);
    }
    unlink(tp);
    return rc;
}

int aw_hit_test_box(aw_tab_t *tab, int vx, int vy) {
    if (!tab) return -1;
    int sy = vy + tab->scroll_y;
    for (int i = tab->box_count - 1; i >= 0; i--) {
        aw_layout_box_t *b = &tab->boxes[i];
        if ((b->flags & (AW_BOX_IS_INPUT | AW_BOX_IS_BUTTON | AW_BOX_IS_LINK)) &&
            vx >= b->x && vx < b->x + b->w && sy >= b->y && sy < b->y + b->h) {
            return i;
        }
    }
    return -1;
}

const char *aw_hit_test_link(aw_tab_t *tab, int vx, int vy) {
    int bi = aw_hit_test_box(tab, vx, vy);
    if (bi >= 0 && (tab->boxes[bi].flags & AW_BOX_IS_LINK)) return tab->boxes[bi].href;
    return NULL;
}

void aw_render_frame(aw_app_t *app) {
    if (!app || !app->fb) return;
    uint32_t t_r0 = aw_ren_now_ms();
    uint32_t *fb = app->fb;
    int W = app->win_w, H = app->win_h;
    aw_tab_t *tab = &app->tabs[app->active_tab];

    /* 1. Chrome Top: Tab Strip */
    aw_fill_rect(fb, W, H, 0, 0, W, AW_TABBAR_H, 0xFF1E222AU);
    int tx = 6, tw = 152;
    for (int i = 0; i < app->tab_count; i++) {
        bool act = (i == app->active_tab);
        aw_fill_rect(fb, W, H, tx, 4, tw - 4, AW_TABBAR_H - 4, act ? 0xFF2D333EU : 0xFF252A33U);
        if (act) aw_fill_rect(fb, W, H, tx, 4, tw - 4, 2, 0xFF63B3EDU);
        aw_draw_text(fb, W, H, tx + 8, 21, app->tabs[i].title[0] ? app->tabs[i].title : "New Tab",
                     11, act ? 0xFFFFFFFFU : 0xFFA0AEC0U, false, tw - 34, 0, AW_TABBAR_H);
        aw_draw_text(fb, W, H, tx + tw - 20, 20, "x", 11, 0xFFA0AEC0U, true, 16, 0, AW_TABBAR_H);
        tx += tw;
    }
    aw_fill_rect(fb, W, H, tx + 2, 6, 24, 20, 0xFF2D333EU);
    aw_draw_text(fb, W, H, tx + 9, 21, "+", 14, 0xFFE2E8F0U, true, 16, 0, AW_TABBAR_H);

    /* 2. Navigation Bar */
    aw_fill_rect(fb, W, H, 0, AW_TABBAR_H, W, AW_NAVBAR_H, 0xFF2D333EU);
    static const char *nav_lbl[] = { "<", ">", "R", "H" };
    for (int i = 0; i < 4; i++) {
        int bx = 6 + i * 28;
        aw_fill_rect(fb, W, H, bx, AW_TABBAR_H + 6, 24, 26, 0xFF394150U);
        aw_draw_text(fb, W, H, bx + 7, AW_TABBAR_H + 24, nav_lbl[i], 12, 0xFFE2E8F0U, true, 18, AW_TABBAR_H, AW_CHROME_TOP);
    }
    int ux = 122, uw = W - 122 - 196;
    if (uw < 160) uw = 160;
    aw_fill_rect(fb, W, H, ux, AW_TABBAR_H + 5, uw, 28, 0xFF191C22U);
    aw_draw_rect(fb, W, H, ux, AW_TABBAR_H + 5, uw, 28, 1, app->url_focused ? 0xFF63B3EDU : 0xFF4A5568U);
    const char *badge = tab->is_tls ? "TLS" :
                        (strncasecmp(tab->url, "ftp://", 6) == 0 ? "FTP" :
                         (strncasecmp(tab->url, "http://", 7) == 0 ? "HTTP" :
                          (strncasecmp(tab->url, "about:", 6) == 0 ? "SYS" : "FILE")));
    uint32_t bcol = tab->is_tls ? 0xFF2F855AU :
                    (strncasecmp(tab->url, "ftp://", 6) == 0 ? 0xFF2B6CB0U : 0xFF4A5568U);
    aw_fill_rect(fb, W, H, ux + 4, AW_TABBAR_H + 9, 36, 20, bcol);
    aw_draw_text(fb, W, H, ux + 8, AW_TABBAR_H + 23, badge, 10, 0xFFFFFFFFU, true, 32, AW_TABBAR_H, AW_CHROME_TOP);
    aw_draw_text(fb, W, H, ux + 46, AW_TABBAR_H + 23,
                 app->url_focused ? app->url_edit : tab->url,
                 12, 0xFFE2E8F0U, true, uw - 54, AW_TABBAR_H, AW_CHROME_TOP);

    static const char *rb[] = { "BM", "DL", "Dev" };
    for (int i = 0; i < 3; i++) {
        int bx = W - 186 + i * 60;
        bool hi = (i == 2 && app->show_devtools) || (i == 0 && app->show_bookmarks);
        aw_fill_rect(fb, W, H, bx, AW_TABBAR_H + 6, 54, 26, hi ? 0xFF2B6CB0U : 0xFF394150U);
        aw_draw_text(fb, W, H, bx + 12, AW_TABBAR_H + 23, rb[i], 11, 0xFFFFFFFFU, true, 44, AW_TABBAR_H, AW_CHROME_TOP);
    }

    /* 3. Viewport (respects page's body background color!) */
    int dt_h = app->show_devtools ? AW_DEVTOOLS_H : 0;
    int sh_h = (app->download_count > 0) ? AW_SHELF_H : 0;
    int vy0 = AW_CHROME_TOP;
    int vy1 = H - dt_h - sh_h;
    uint32_t vbg = tab->page_bg ? tab->page_bg : 0xFF101C2EU;
    aw_fill_rect(fb, W, H, 0, vy0, W, vy1 - vy0, vbg);

    for (int i = 0; i < tab->box_count; i++) {
        aw_layout_box_t *b = &tab->boxes[i];
        int dy = vy0 + b->y - tab->scroll_y;
        if (dy + b->h < vy0 || dy >= vy1) continue;
        if (b->flags & AW_BOX_HAS_BG) {
            int y_top = dy < vy0 ? vy0 : dy;
            int y_bot = dy + b->h > vy1 ? vy1 : dy + b->h;
            aw_fill_rect(fb, W, H, b->x, y_top, b->w, y_bot - y_top, b->bg);
        }
        if (b->flags & AW_BOX_HAS_BORDER) {
            uint32_t bc = b->border_color;
            if ((b->flags & AW_BOX_IS_INPUT) && tab->focused_field == b->img_idx) bc = 0xFF3182CEU;
            aw_draw_rect(fb, W, H, b->x, dy, b->w, b->h, b->border_w > 0 ? b->border_w : 1, bc);
        }
        if (b->flags & AW_BOX_IS_INPUT) {
            const char *val = (tab->forms && b->img_idx >= 0 && b->img_idx < tab->form_count)
                              ? tab->forms[b->img_idx].value : "";
            bool is_pw = (tab->forms && b->img_idx >= 0 && b->img_idx < tab->form_count)
                         && tab->forms[b->img_idx].is_password;
            char mask[192];
            if (is_pw) {
                size_t ml = strlen(val);
                if (ml >= sizeof(mask)) ml = sizeof(mask) - 1;
                memset(mask, '*', ml);
                mask[ml] = 0;
                val = mask;
            }
            int tw_px = aw_draw_text(fb, W, H, b->x + 8, dy + 19, val, 13, b->fg, false, b->w - 16, vy0, vy1);
            if (tab->focused_field == b->img_idx && dy + 5 >= vy0 && dy + 22 < vy1) {
                aw_fill_rect(fb, W, H, b->x + 9 + tw_px, dy + 6, 2, 16, 0xFF1A202CU);
            }
        } else if (b->flags & AW_BOX_IS_BUTTON) {
            const char *lbl = b->text ? b->text : "Submit";
            int est = (int)strlen(lbl) * 7;
            int lx = b->x + (b->w > est ? (b->w - est) / 2 : 6);
            aw_draw_text(fb, W, H, lx, dy + 17, lbl, 12, b->fg, false, b->w - 8, vy0, vy1);
        } else if ((b->flags & AW_BOX_IS_IMAGE) && b->img_idx >= 0 && b->img_idx < AW_IMG_CACHE_SLOTS) {
            aw_img_entry_t *im = &app->img_cache[b->img_idx];
            if (im->argb) aw_blit_img(fb, W, H, b->x, dy, im->argb, im->w, im->h, vy0, vy1);
        } else if (b->text && b->text[0]) {
            int fs = b->font_size ? b->font_size : 13;
            int tx_draw = b->x;
            if (b->flags & (AW_BOX_CENTER | AW_BOX_RIGHT)) {
                int est = (int)strlen(b->text) * ((fs * 56) / 100);
                if (est < b->w) {
                    if (b->flags & AW_BOX_CENTER) tx_draw = b->x + (b->w - est) / 2;
                    else tx_draw = b->x + b->w - est - 2;
                }
            }
            aw_draw_text_wrap(fb, W, H, tx_draw, dy, b->text, fs,
                              b->fg, (b->flags & AW_BOX_MONO) != 0, b->w - (tx_draw - b->x), vy0, vy1);
        }
    }

    /* Proportional vertical scrollbar when content overflows viewport */
    {
        int vh = vy1 - vy0;
        if (vh > 16 && tab->content_h > vh) {
            int track_x = W - 8;
            int track_y = vy0 + 2;
            int track_h = vh - 4;
            aw_fill_rect(fb, W, H, track_x, track_y, 6, track_h, 0xFF2A3140U);
            int thumb_h = (int)(((int64_t)track_h * (int64_t)vh) / (int64_t)tab->content_h);
            if (thumb_h < 20) thumb_h = 20;
            if (thumb_h > track_h) thumb_h = track_h;
            int max_scroll = tab->content_h - vh;
            int sy = tab->scroll_y;
            if (sy < 0) sy = 0;
            if (sy > max_scroll) sy = max_scroll;
            int thumb_y = track_y + (max_scroll > 0 ? (int)(((int64_t)(track_h - thumb_h) * (int64_t)sy) / (int64_t)max_scroll) : 0);
            aw_fill_rect(fb, W, H, track_x + 1, thumb_y, 4, thumb_h, 0xFF63B3EDU);
        }
    }

    /* Optional Bookmarks dropdown */
    if (app->show_bookmarks && app->bookmark_count > 0) {
        int bw = 240, bh = app->bookmark_count * 22 + 8;
        int bx = W - 260, by = vy0 + 2;
        aw_fill_rect(fb, W, H, bx, by, bw, bh, 0xFF1E222AU);
        aw_draw_rect(fb, W, H, bx, by, bw, bh, 1, 0xFF63B3EDU);
        for (int i = 0; i < app->bookmark_count; i++) {
            aw_draw_text(fb, W, H, bx + 10, by + 18 + i * 22, app->bookmarks[i][0],
                         12, 0xFFE2E8F0U, false, bw - 20, by, by + bh);
        }
    }

    /* 4. Downloads Shelf */
    if (sh_h > 0) {
        int sy = vy1;
        aw_fill_rect(fb, W, H, 0, sy, W, sh_h, 0xFF252A33U);
        aw_fill_rect(fb, W, H, 0, sy, W, 1, 0xFF4A5568U);
        aw_download_entry_t *dl = &app->downloads[app->download_count - 1];
        char dtxt[192];
        snprintf(dtxt, sizeof(dtxt), "Downloaded: %s (%lu B) [%s]", dl->filename, (unsigned long)dl->bytes, dl->status);
        aw_draw_text(fb, W, H, 10, sy + 21, dtxt, 11, 0xFF9AE6B4U, true, W - 200, sy, sy + sh_h);
        aw_fill_rect(fb, W, H, W - 160, sy + 6, 68, 22, 0xFF2B6CB0U);
        aw_draw_text(fb, W, H, W - 144, sy + 21, "Open", 11, 0xFFFFFFFFU, true, 56, sy, sy + sh_h);
        aw_fill_rect(fb, W, H, W - 82, sy + 6, 74, 22, 0xFF4A5568U);
        aw_draw_text(fb, W, H, W - 68, sy + 21, "Folder", 11, 0xFFFFFFFFU, true, 64, sy, sy + sh_h);
    }

    /* 5. Collapsible DevTools Drawer (Console | Network | Memory + [Trim]) */
    if (dt_h > 0) {
        int dy = H - dt_h;
        aw_fill_rect(fb, W, H, 0, dy, W, dt_h, 0xFF181B20U);
        aw_fill_rect(fb, W, H, 0, dy, W, 24, 0xFF232730U);
        aw_fill_rect(fb, W, H, 0, dy, W, 1, 0xFF4A5568U);

        static const char *dt_tabs[] = { "Console", "Network", "Memory" };
        for (int i = 0; i < 3; i++) {
            int dx = 6 + i * 78;
            aw_fill_rect(fb, W, H, dx, dy + 2, 74, 20, app->devtools_tab == i ? 0xFF2B6CB0U : 0xFF2D333EU);
            aw_draw_text(fb, W, H, dx + 12, dy + 16, dt_tabs[i], 11, 0xFFFFFFFFU, true, 62, dy, dy + 24);
        }
        aw_fill_rect(fb, W, H, W - 70, dy + 2, 62, 20, 0xFF2F855AU);
        aw_draw_text(fb, W, H, W - 56, dy + 16, "Trim", 11, 0xFFFFFFFFU, true, 50, dy, dy + 24);
        char info[192];
        snprintf(info, sizeof(info), "AmigaWeb 1.4 | DL: %s", app->downloads_dir_amiga);
        aw_draw_text(fb, W, H, 248, dy + 16, info, 11, 0xFFA0AEC0U, true, W - 328, dy, dy + 24);

        int ry = dy + 40;
        if (app->devtools_tab == 0) {
            int start = app->console_count > 8 ? app->console_count - 8 : 0;
            for (int i = start; i < app->console_count && ry < H - 4; i++) {
                aw_console_entry_t *ce = &app->console[i];
                uint32_t col = 0xFFE2E8F0U;
                const char *pfx = "[JS] ";
                if (ce->level == 'E') { col = 0xFFFC8181U; pfx = "[ERR] "; }
                else if (ce->level == 'W') { col = 0xFFF6E05EU; pfx = "[WRN] "; }
                else if (ce->level == 'L') { col = 0xFF9AE6B4U; pfx = "[LUA] "; }
                else if (ce->level == 'M') { col = 0xFF63B3EDU; pfx = "[WASM] "; }
                char line[256];
                snprintf(line, sizeof(line), "%s%s", pfx, ce->text);
                aw_draw_text(fb, W, H, 10, ry, line, 11, col, true, W - 20, dy + 24, H);
                ry += 15;
            }
        } else if (app->devtools_tab == 1) {
            int start = app->netlog_count > 8 ? app->netlog_count - 8 : 0;
            for (int i = start; i < app->netlog_count && ry < H - 4; i++) {
                aw_netlog_entry_t *ne = &app->netlog[i];
                char line[256];
                snprintf(line, sizeof(line), "%-4s %3ld %-7s %-8s %6luB %4lums %s",
                         ne->method, ne->status, ne->proto, ne->enc,
                         (unsigned long)ne->bytes, (unsigned long)ne->ms, ne->url);
                aw_draw_text(fb, W, H, 10, ry, line, 11, 0xFF90CDF4U, true, W - 20, dy + 24, H);
                ry += 15;
            }
        } else {
            aw_mem_stats_t ms;
            aw_collect_mem_stats(app, &ms);
            uint32_t frame_ms = ms.last_render_ms ? ms.last_render_ms : (aw_ren_now_ms() - t_r0);
            char lines[7][160];
            snprintf(lines[0], sizeof(lines[0]), "App struct : %lu B (was 8,353,032 B | %.1fx smaller) | Frame: %ums Blit: %ums",
                     (unsigned long)ms.app_struct_bytes,
                     ms.app_struct_bytes ? (8353032.0 / (double)ms.app_struct_bytes) : 0.0,
                     (unsigned)frame_ms, (unsigned)ms.last_blit_ms);
            snprintf(lines[1], sizeof(lines[1]), "DOM/CSS    : %d/%d nodes, %d rules, %d/%d boxes | arenas=%lu B",
                     ms.total_nodes, app->max_nodes, ms.total_rules, ms.total_boxes, app->max_boxes,
                     (unsigned long)(ms.arena_doc_bytes + ms.arena_layout_bytes));
            snprintf(lines[2], sizeof(lines[2]), "Image cache: %lu/%lu B (%d/%d, hits=%u, ev=%u) | Shed=%d",
                     (unsigned long)ms.img_cache_bytes, (unsigned long)app->img_cache_budget,
                     ms.img_slots_used, AW_IMG_CACHE_SLOTS, ms.img_hits, ms.img_evictions, ms.inactive_shed);
            snprintf(lines[3], sizeof(lines[3]), "HTTP cache : %lu/%lu B (%d/%d, hits=%u, rad=%u, miss=%u, ev=%u)",
                     (unsigned long)ms.http_cache_bytes, (unsigned long)app->http_cache_budget,
                     ms.http_slots_used, AW_HTTP_CACHE_SLOTS, ms.http_hits, ms.rad_hits, ms.http_misses, ms.http_evictions);
            snprintf(lines[4], sizeof(lines[4]), "Glyph cache: %lu/98304 B (2-way UTF8, hits=%u, miss=%u) | heap=%lu free=%lu",
                     (unsigned long)ms.glyph_cache_bytes, ms.glyph_hits, ms.glyph_misses,
                     (unsigned long)ms.heap_used, (unsigned long)ms.heap_free);
            snprintf(lines[5], sizeof(lines[5]), "68060/HMEM : Exec=%lu KiB | HighMem=%u/%u MiB | RAD=%u | Tabs=%d/%d",
                     (unsigned long)(ms.exec_free_bytes / 1024U),
                     (unsigned)ms.hmem_free_mib, (unsigned)ms.hmem_total_mib,
                     (unsigned)ms.rad_count, app->tab_count, AW_MAX_TABS);
            snprintf(lines[6], sizeof(lines[6]), "Profile    : %s | JS=%s (%luMiB) | CA=%s | [Trim] flushes caches",
                     app->low_mem ? "LOW-MEM" : (app->high_mem ? "HIGH-MEM" : "STANDARD"),
                     app->js_engine == AW_JS_ENGINE_MUJS ? "MuJS" :
                     (app->js_engine == AW_JS_ENGINE_OFF ? "OFF" : "QuickJS"),
                     (unsigned long)(app->js_mem_limit >> 20),
                     app->use_full_ca ? "full" : "fast");
            for (int i = 0; i < 7 && ry < H - 4; i++) {
                aw_draw_text(fb, W, H, 10, ry, lines[i], 11,
                             i == 0 ? 0xFF9AE6B4U : (i == 4 || i == 5 ? 0xFF63B3EDU : 0xFFE2E8F0U),
                             true, W - 20, dy + 24, H);
                ry += 17;
            }
        }
    }
}
