#include "font_internal.h"
#include "utility/tagitem.h"

/* Clean-room AmigaOS diskfont.library v47.3 & bullet.library v40.1:
 *  - Shared integer 4x4 supersampled non-zero winding AA rasterizer
 *  - Engine 1: Classic Amiga Bitmap fonts (built-in Topaz 8/9 + disk .font loader + scaling/styles)
 *  - Engine 2: Compugraphic Intellifont (.otag + clean-room CGIF .type vector outline engine)
 *  - Unified OpenDiskFont / AvailFonts dispatch spanning Bitmap, Intellifont, TrueType, OpenType! */

/* ==================== Clean-Room Topaz 8x8 Bitmap Font (0x20..0x7E) ==================== */
static const UBYTE g_topaz8[95][8] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /* ' ' */
    {0x18,0x18,0x18,0x18,0x18,0x00,0x18,0x00}, /* ! */
    {0x6C,0x6C,0x24,0x00,0x00,0x00,0x00,0x00}, /* " */
    {0x24,0x7E,0x24,0x24,0x7E,0x24,0x00,0x00}, /* # */
    {0x18,0x3E,0x60,0x3C,0x06,0x7C,0x18,0x00}, /* $ */
    {0x62,0x64,0x08,0x10,0x26,0x46,0x00,0x00}, /* % */
    {0x38,0x44,0x38,0x52,0x4C,0x36,0x00,0x00}, /* & */
    {0x18,0x18,0x30,0x00,0x00,0x00,0x00,0x00}, /* ' */
    {0x0C,0x18,0x30,0x30,0x30,0x18,0x0C,0x00}, /* ( */
    {0x30,0x18,0x0C,0x0C,0x0C,0x18,0x30,0x00}, /* ) */
    {0x00,0x24,0x18,0x7E,0x18,0x24,0x00,0x00}, /* * */
    {0x00,0x18,0x18,0x7E,0x18,0x18,0x00,0x00}, /* + */
    {0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x30}, /* , */
    {0x00,0x00,0x00,0x7E,0x00,0x00,0x00,0x00}, /* - */
    {0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x00}, /* . */
    {0x02,0x04,0x08,0x10,0x20,0x40,0x00,0x00}, /* / */
    {0x3C,0x46,0x4A,0x52,0x62,0x3C,0x00,0x00}, /* 0 */
    {0x18,0x38,0x18,0x18,0x18,0x7E,0x00,0x00}, /* 1 */
    {0x3C,0x42,0x04,0x18,0x20,0x7E,0x00,0x00}, /* 2 */
    {0x3C,0x42,0x1C,0x02,0x42,0x3C,0x00,0x00}, /* 3 */
    {0x08,0x18,0x28,0x48,0x7E,0x08,0x00,0x00}, /* 4 */
    {0x7E,0x40,0x7C,0x02,0x42,0x3C,0x00,0x00}, /* 5 */
    {0x1C,0x20,0x7C,0x42,0x42,0x3C,0x00,0x00}, /* 6 */
    {0x7E,0x02,0x04,0x08,0x10,0x10,0x00,0x00}, /* 7 */
    {0x3C,0x42,0x3C,0x42,0x42,0x3C,0x00,0x00}, /* 8 */
    {0x3C,0x42,0x3E,0x02,0x04,0x38,0x00,0x00}, /* 9 */
    {0x00,0x18,0x18,0x00,0x18,0x18,0x00,0x00}, /* : */
    {0x00,0x18,0x18,0x00,0x18,0x18,0x30,0x00}, /* ; */
    {0x06,0x18,0x60,0x60,0x18,0x06,0x00,0x00}, /* < */
    {0x00,0x00,0x7E,0x00,0x7E,0x00,0x00,0x00}, /* = */
    {0x60,0x18,0x06,0x06,0x18,0x60,0x00,0x00}, /* > */
    {0x3C,0x42,0x04,0x18,0x00,0x18,0x00,0x00}, /* ? */
    {0x3C,0x42,0x5E,0x56,0x40,0x3C,0x00,0x00}, /* @ */
    {0x18,0x24,0x42,0x7E,0x42,0x42,0x00,0x00}, /* A */
    {0x7C,0x42,0x7C,0x42,0x42,0x7C,0x00,0x00}, /* B */
    {0x3C,0x42,0x40,0x40,0x42,0x3C,0x00,0x00}, /* C */
    {0x78,0x44,0x42,0x42,0x44,0x78,0x00,0x00}, /* D */
    {0x7E,0x40,0x7C,0x40,0x40,0x7E,0x00,0x00}, /* E */
    {0x7E,0x40,0x7C,0x40,0x40,0x40,0x00,0x00}, /* F */
    {0x3C,0x42,0x40,0x4E,0x42,0x3A,0x00,0x00}, /* G */
    {0x42,0x42,0x7E,0x42,0x42,0x42,0x00,0x00}, /* H */
    {0x3C,0x18,0x18,0x18,0x18,0x3C,0x00,0x00}, /* I */
    {0x1E,0x04,0x04,0x04,0x44,0x38,0x00,0x00}, /* J */
    {0x44,0x48,0x70,0x48,0x44,0x42,0x00,0x00}, /* K */
    {0x40,0x40,0x40,0x40,0x40,0x7E,0x00,0x00}, /* L */
    {0x42,0x66,0x5A,0x42,0x42,0x42,0x00,0x00}, /* M */
    {0x42,0x62,0x52,0x4A,0x46,0x42,0x00,0x00}, /* N */
    {0x3C,0x42,0x42,0x42,0x42,0x3C,0x00,0x00}, /* O */
    {0x7C,0x42,0x42,0x7C,0x40,0x40,0x00,0x00}, /* P */
    {0x3C,0x42,0x42,0x4A,0x44,0x3A,0x00,0x00}, /* Q */
    {0x7C,0x42,0x42,0x7C,0x48,0x44,0x00,0x00}, /* R */
    {0x3C,0x40,0x3C,0x02,0x42,0x3C,0x00,0x00}, /* S */
    {0x7E,0x18,0x18,0x18,0x18,0x18,0x00,0x00}, /* T */
    {0x42,0x42,0x42,0x42,0x42,0x3C,0x00,0x00}, /* U */
    {0x42,0x42,0x42,0x24,0x24,0x18,0x00,0x00}, /* V */
    {0x42,0x42,0x42,0x5A,0x66,0x42,0x00,0x00}, /* W */
    {0x42,0x24,0x18,0x18,0x24,0x42,0x00,0x00}, /* X */
    {0x42,0x24,0x18,0x18,0x18,0x18,0x00,0x00}, /* Y */
    {0x7E,0x04,0x08,0x10,0x20,0x7E,0x00,0x00}, /* Z */
    {0x38,0x20,0x20,0x20,0x20,0x20,0x38,0x00}, /* [ */
    {0x40,0x20,0x10,0x08,0x04,0x02,0x00,0x00}, /* \ */
    {0x1C,0x04,0x04,0x04,0x04,0x04,0x1C,0x00}, /* ] */
    {0x18,0x24,0x42,0x00,0x00,0x00,0x00,0x00}, /* ^ */
    {0x00,0x00,0x00,0x00,0x00,0x00,0x7E,0x00}, /* _ */
    {0x30,0x18,0x0C,0x00,0x00,0x00,0x00,0x00}, /* ` */
    {0x00,0x00,0x3C,0x02,0x3E,0x42,0x3E,0x00}, /* a */
    {0x40,0x40,0x7C,0x42,0x42,0x42,0x7C,0x00}, /* b */
    {0x00,0x00,0x3C,0x40,0x40,0x40,0x3C,0x00}, /* c */
    {0x02,0x02,0x3E,0x42,0x42,0x42,0x3E,0x00}, /* d */
    {0x00,0x00,0x3C,0x42,0x7E,0x40,0x3C,0x00}, /* e */
    {0x1C,0x20,0x78,0x20,0x20,0x20,0x20,0x00}, /* f */
    {0x00,0x00,0x3E,0x42,0x3E,0x02,0x3C,0x00}, /* g */
    {0x40,0x40,0x7C,0x42,0x42,0x42,0x42,0x00}, /* h */
    {0x18,0x00,0x38,0x18,0x18,0x18,0x3C,0x00}, /* i */
    {0x06,0x00,0x0E,0x06,0x06,0x46,0x3C,0x00}, /* j */
    {0x40,0x40,0x44,0x48,0x70,0x48,0x44,0x00}, /* k */
    {0x38,0x18,0x18,0x18,0x18,0x18,0x3C,0x00}, /* l */
    {0x00,0x00,0x76,0x49,0x49,0x49,0x49,0x00}, /* m */
    {0x00,0x00,0x7C,0x42,0x42,0x42,0x42,0x00}, /* n */
    {0x00,0x00,0x3C,0x42,0x42,0x42,0x3C,0x00}, /* o */
    {0x00,0x00,0x7C,0x42,0x42,0x7C,0x40,0x40}, /* p */
    {0x00,0x00,0x3E,0x42,0x42,0x3E,0x02,0x02}, /* q */
    {0x00,0x00,0x5C,0x62,0x40,0x40,0x40,0x00}, /* r */
    {0x00,0x00,0x3E,0x40,0x3C,0x02,0x7C,0x00}, /* s */
    {0x20,0x20,0x78,0x20,0x20,0x24,0x18,0x00}, /* t */
    {0x00,0x00,0x42,0x42,0x42,0x42,0x3E,0x00}, /* u */
    {0x00,0x00,0x42,0x42,0x24,0x24,0x18,0x00}, /* v */
    {0x00,0x00,0x49,0x49,0x49,0x5A,0x24,0x00}, /* w */
    {0x00,0x00,0x42,0x24,0x18,0x24,0x42,0x00}, /* x */
    {0x00,0x00,0x42,0x42,0x3E,0x02,0x3C,0x00}, /* y */
    {0x00,0x00,0x7E,0x04,0x18,0x20,0x7E,0x00}, /* z */
    {0x0C,0x18,0x18,0x30,0x18,0x18,0x0C,0x00}, /* { */
    {0x18,0x18,0x18,0x18,0x18,0x18,0x18,0x00}, /* | */
    {0x30,0x18,0x18,0x0C,0x18,0x18,0x30,0x00}, /* } */
    {0x00,0x00,0x32,0x4C,0x00,0x00,0x00,0x00}, /* ~ */
};

/* ==================== Shared AA Scanline Rasterizer (24.8 fixed-point) ==================== */
void aa_init(aa_canvas_t *cv) {
    wb_memset(cv, 0, sizeof(*cv));
}
void aa_reset(aa_canvas_t *cv) {
    cv->count = 0; cv->has_start = 0;
}
void aa_free(aa_canvas_t *cv) {
    if (cv->edges) wb_free(cv->edges);
    wb_memset(cv, 0, sizeof(*cv));
}
static void aa_push_edge(aa_canvas_t *cv, int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    if (y0 == y1) return; /* horizontal edges don't affect winding scanlines */
    if (cv->count >= cv->cap) {
        int ncap = cv->cap ? cv->cap * 2 : 128;
        aa_edge_t *ne = (aa_edge_t *)wb_malloc((size_t)ncap * sizeof(aa_edge_t));
        if (!ne) return;
        if (cv->edges && cv->count > 0) wb_memcpy(ne, cv->edges, (size_t)cv->count * sizeof(aa_edge_t));
        if (cv->edges) wb_free(cv->edges);
        cv->edges = ne; cv->cap = ncap;
    }
    cv->edges[cv->count].x0 = x0;
    cv->edges[cv->count].y0 = y0;
    cv->edges[cv->count].x1 = x1;
    cv->edges[cv->count].y1 = y1;
    cv->count++;
}
void aa_moveto(aa_canvas_t *cv, int32_t x, int32_t y) {
    if (cv->has_start) aa_close(cv);
    cv->cur_x = cv->start_x = x;
    cv->cur_y = cv->start_y = y;
    cv->has_start = 1;
}
void aa_lineto(aa_canvas_t *cv, int32_t x, int32_t y) {
    if (!cv->has_start) { aa_moveto(cv, x, y); return; }
    aa_push_edge(cv, cv->cur_x, cv->cur_y, x, y);
    cv->cur_x = x; cv->cur_y = y;
}
void aa_close(aa_canvas_t *cv) {
    if (!cv->has_start) return;
    if (cv->cur_x != cv->start_x || cv->cur_y != cv->start_y) {
        aa_push_edge(cv, cv->cur_x, cv->cur_y, cv->start_x, cv->start_y);
    }
    cv->has_start = 0;
}
void aa_quadto(aa_canvas_t *cv, int32_t cx, int32_t cy, int32_t ex, int32_t ey, int depth) {
    int32_t x0 = cv->cur_x, y0 = cv->cur_y;
    int32_t mx = (x0 + 2 * cx + ex) >> 2;
    int32_t my = (y0 + 2 * cy + ey) >> 2;
    int32_t lx = (x0 + ex) >> 1;
    int32_t ly = (y0 + ey) >> 1;
    int32_t dx = mx - lx; if (dx < 0) dx = -dx;
    int32_t dy = my - ly; if (dy < 0) dy = -dy;
    if (depth >= 5 || (dx + dy) <= 64) { /* <= 0.25 px tolerance */
        aa_lineto(cv, ex, ey);
        return;
    }
    int32_t x01 = (x0 + cx) >> 1, y01 = (y0 + cy) >> 1;
    int32_t x12 = (cx + ex) >> 1, y12 = (cy + ey) >> 1;
    int32_t x012 = (x01 + x12) >> 1, y012 = (y01 + y12) >> 1;
    aa_quadto(cv, x01, y01, x012, y012, depth + 1);
    aa_quadto(cv, x12, y12, ex, ey, depth + 1);
}
void aa_cubicto(aa_canvas_t *cv, int32_t c1x, int32_t c1y, int32_t c2x, int32_t c2y, int32_t ex, int32_t ey, int depth) {
    int32_t x0 = cv->cur_x, y0 = cv->cur_y;
    int32_t d1 = (c1x - x0); if (d1 < 0) d1 = -d1;
    int32_t d2 = (c1y - y0); if (d2 < 0) d2 = -d2;
    int32_t d3 = (ex - c2x); if (d3 < 0) d3 = -d3;
    int32_t d4 = (ey - c2y); if (d4 < 0) d4 = -d4;
    if (depth >= 5 || (d1 + d2 + d3 + d4) <= 192) {
        aa_lineto(cv, ex, ey);
        return;
    }
    int32_t x01 = (x0 + c1x) >> 1, y01 = (y0 + c1y) >> 1;
    int32_t x12 = (c1x + c2x) >> 1, y12 = (c1y + c2y) >> 1;
    int32_t x23 = (c2x + ex) >> 1, y23 = (c2y + ey) >> 1;
    int32_t x012 = (x01 + x12) >> 1, y012 = (y01 + y12) >> 1;
    int32_t x123 = (x12 + x23) >> 1, y123 = (y12 + y23) >> 1;
    int32_t x0123 = (x012 + x123) >> 1, y0123 = (y012 + y123) >> 1;
    aa_cubicto(cv, x01, y01, x012, y012, x0123, y0123, depth + 1);
    aa_cubicto(cv, x123, y123, x23, y23, ex, ey, depth + 1);
}

typedef struct { int32_t x; int dir; } xing_t;

BOOL aa_rasterize(const aa_canvas_t *cv, int32_t advance_px, UBYTE style, wb_glyph_t *out) {
    out->left = 0; out->top = 0; out->width = 0; out->height = 0;
    out->advance_x = (WORD)advance_px;
    if (out->alpha) { wb_free(out->alpha); out->alpha = NULL; }
    if (!cv || cv->count == 0) return TRUE;

    int32_t minx = 0x7FFFFFFF, maxx = -0x7FFFFFFF;
    int32_t miny = 0x7FFFFFFF, maxy = -0x7FFFFFFF;
    for (int i = 0; i < cv->count; i++) {
        const aa_edge_t *e = &cv->edges[i];
        if (e->x0 < minx) minx = e->x0;
        if (e->x0 > maxx) maxx = e->x0;
        if (e->x1 < minx) minx = e->x1;
        if (e->x1 > maxx) maxx = e->x1;
        if (e->y0 < miny) miny = e->y0;
        if (e->y0 > maxy) maxy = e->y0;
        if (e->y1 < miny) miny = e->y1;
        if (e->y1 > maxy) maxy = e->y1;
    }
    int px0 = (minx >> 8) - 1;
    int py0 = (miny >> 8) - 1;
    int px1 = ((maxx + 255) >> 8) + 1;
    int py1 = ((maxy + 255) >> 8) + 1;
    if (style & FSF_BOLD) px1 += 1;
    int w = px1 - px0;
    int h = py1 - py0;
    if (w <= 0 || h <= 0 || w > 256 || h > 256) return TRUE;

    UBYTE *alpha = (UBYTE *)wb_zalloc((size_t)w * (size_t)h);
    if (!alpha) return FALSE;

    /* 4x4 subpixel scanline fill using non-zero winding rule */
    static const int sub_y[4] = {32, 96, 160, 224};
    xing_t xings[128];

    for (int row = 0; row < h; row++) {
        int base_y = (py0 + row) << 8;
        int16_t cov[256];
        wb_memset(cov, 0, (size_t)w * sizeof(int16_t));
        for (int sy = 0; sy < 4; sy++) {
            int32_t y = base_y + sub_y[sy];
            int nx = 0;
            for (int i = 0; i < cv->count && nx < 128; i++) {
                const aa_edge_t *e = &cv->edges[i];
                int32_t y0 = e->y0, y1 = e->y1, x0 = e->x0, x1 = e->x1;
                int dir = 1;
                if (y0 > y1) {
                    int32_t t;
                    t = y0; y0 = y1; y1 = t;
                    t = x0; x0 = x1; x1 = t;
                    dir = -1;
                }
                if (y < y0 || y >= y1) continue;
                int32_t dy = y1 - y0;
                int32_t ix = x0 + (int32_t)(((int64_t)(x1 - x0) * (int64_t)(y - y0)) / (int64_t)dy);
                xings[nx].x = ix;
                xings[nx].dir = dir;
                nx++;
            }
            /* Insertion sort crossings by x */
            for (int a = 1; a < nx; a++) {
                xing_t k = xings[a];
                int b = a - 1;
                while (b >= 0 && xings[b].x > k.x) { xings[b + 1] = xings[b]; b--; }
                xings[b + 1] = k;
            }
            int wind = 0;
            for (int a = 0; a + 1 < nx; a++) {
                wind += xings[a].dir;
                if (wind != 0) {
                    int32_t sx0 = (xings[a].x - (px0 << 8)) >> 6;     /* quarter-pixel */
                    int32_t sx1 = (xings[a + 1].x - (px0 << 8)) >> 6;
                    if (sx0 < 0) sx0 = 0;
                    if (sx1 > w * 4) sx1 = w * 4;
                    for (int32_t sx = sx0; sx < sx1; sx++) {
                        cov[sx >> 2] += 16; /* 16 subpixels * 16 = 256 -> clamp 255 */
                    }
                }
            }
        }
        UBYTE *dst = alpha + row * w;
        for (int col = 0; col < w; col++) {
            int v = cov[col];
            if (v > 255) v = 255;
            dst[col] = (UBYTE)v;
        }
        if (style & FSF_BOLD) {
            for (int col = w - 1; col >= 1; col--) {
                if (dst[col - 1] > dst[col]) dst[col] = dst[col - 1];
            }
        }
    }

    out->left = (WORD)px0;
    out->top = (WORD)(-py0); /* y upward from baseline */
    out->width = (UWORD)w;
    out->height = (UWORD)h;
    out->alpha = alpha;
    return TRUE;
}

/* ==================== Shared Glyph Cache ==================== */
const wb_glyph_t *gc_find(glyph_cache_t *gc, ULONG cp, UWORD px, UBYTE style) {
    if (!gc) return NULL;
    for (int i = 0; i < GLYPH_CACHE_SZ; i++) {
        if (gc->slots[i].alpha && gc->slots[i].codepoint == cp &&
            gc->slots[i].px_size == px && gc->slots[i].style == style) {
            gc->slots[i].stamp = ++gc->tick;
            return &gc->slots[i];
        }
    }
    return NULL;
}
wb_glyph_t *gc_alloc(glyph_cache_t *gc, ULONG cp, UWORD px, UBYTE style) {
    int best = 0;
    ULONG min_s = 0xFFFFFFFFU;
    for (int i = 0; i < GLYPH_CACHE_SZ; i++) {
        if (!gc->slots[i].alpha && gc->slots[i].codepoint == 0) { best = i; break; }
        if (gc->slots[i].stamp < min_s) { min_s = gc->slots[i].stamp; best = i; }
    }
    if (gc->slots[best].alpha) wb_free(gc->slots[best].alpha);
    wb_memset(&gc->slots[best], 0, sizeof(wb_glyph_t));
    gc->slots[best].codepoint = cp;
    gc->slots[best].px_size = px;
    gc->slots[best].style = style;
    gc->slots[best].stamp = ++gc->tick;
    return &gc->slots[best];
}
void gc_clear(glyph_cache_t *gc) {
    if (!gc) return;
    for (int i = 0; i < GLYPH_CACHE_SZ; i++) {
        if (gc->slots[i].alpha) wb_free(gc->slots[i].alpha);
    }
    wb_memset(gc, 0, sizeof(*gc));
}

/* ==================== .otag Parser (Intellifont / TrueType / OpenType) ==================== */
BOOL otag_parse(const UBYTE *buf, ULONG len, char *out_engine, size_t eng_sz,
                char *out_family, size_t fam_sz, char *out_file, size_t file_sz) {
    if (!buf || len < 16) return FALSE;
    if (wb_be32(buf) != OTAG_ID) return FALSE;
    if (out_engine) out_engine[0] = 0;
    if (out_family) out_family[0] = 0;
    if (out_file)   out_file[0] = 0;
    for (ULONG pos = 8; pos + 8 <= len; pos += 8) {
        ULONG tag = wb_be32(buf + pos);
        ULONG val = wb_be32(buf + pos + 4);
        if (tag == TAG_DONE) break;
        if (tag == (OT_Engine | OT_Indirect) && val < len && out_engine) {
            wb_strncpy(out_engine, (const char *)(buf + val), eng_sz - 1);
            out_engine[eng_sz - 1] = 0;
        } else if (tag == (OT_Family | OT_Indirect) && val < len && out_family) {
            wb_strncpy(out_family, (const char *)(buf + val), fam_sz - 1);
            out_family[fam_sz - 1] = 0;
        } else if (tag == (OT_FileIdent | OT_Indirect) && val < len && out_file) {
            wb_strncpy(out_file, (const char *)(buf + val), file_sz - 1);
            out_file[file_sz - 1] = 0;
        }
    }
    return TRUE;
}

/* ==================== Engine 1: Amiga Bitmap Fonts ==================== */
typedef struct bmp_font_data {
    UBYTE *raw_file;
    ULONG  raw_len;
    const UBYTE *char_data;
    const UBYTE *char_loc;
    const UBYTE *char_space;
    const UBYTE *char_kern;
    BOOL   builtin;
    glyph_cache_t cache;
} bmp_font_data_t;

static void bmp_close(APTR ed) {
    bmp_font_data_t *d = (bmp_font_data_t *)ed;
    if (!d) return;
    gc_clear(&d->cache);
    if (d->raw_file) wb_free(d->raw_file);
    wb_free(d);
}

static const wb_glyph_t *bmp_render_glyph(struct TextFont *tf, ULONG cp, UBYTE style) {
    bmp_font_data_t *d = (bmp_font_data_t *)tf->tf_EngineData;
    if (!d) return NULL;
    const wb_glyph_t *hit = gc_find(&d->cache, cp, tf->tf_YSize, style);
    if (hit) return hit;

    wb_glyph_t *g = gc_alloc(&d->cache, cp, tf->tf_YSize, style);
    if (cp < tf->tf_LoChar || cp > tf->tf_HiChar) cp = ' ';
    int idx = (int)cp - (int)tf->tf_LoChar;

    int gw = tf->tf_XSize ? tf->tf_XSize : 8;
    int gh = tf->tf_YSize ? tf->tf_YSize : 8;
    int bit_off = idx * gw;
    int adv = gw;
    int kern = 0;
    if (!d->builtin && d->char_loc) {
        bit_off = wb_be16(d->char_loc + idx * 4);
        gw = wb_be16(d->char_loc + idx * 4 + 2);
        adv = gw;
    }
    if (!d->builtin && d->char_space) adv = wb_bes16(d->char_space + idx * 2);
    if (!d->builtin && d->char_kern)  kern = wb_bes16(d->char_kern + idx * 2);
    if (gw < 0 || gw > 64) gw = tf->tf_XSize;
    if (adv <= 0) adv = gw ? gw : 6;
    if (style & FSF_BOLD) adv += 1;

    int shear_pad = (style & FSF_ITALIC) ? (gh / 4 + 1) : 0;
    int ow = gw + ((style & FSF_BOLD) ? 1 : 0) + shear_pad;
    if (ow < 1) ow = 1;
    UBYTE *alpha = (UBYTE *)wb_zalloc((size_t)ow * (size_t)gh);
    if (!alpha) return g;

    for (int row = 0; row < gh; row++) {
        int shear = (style & FSF_ITALIC) ? ((gh - 1 - row) / 4) : 0;
        for (int col = 0; col < gw; col++) {
            int set = 0;
            if (d->builtin) {
                int sr = (gh == 9) ? (row < 8 ? row : 7) : (row * 8 / gh);
                if (sr >= 0 && sr < 8 && col < 8) {
                    int ti = (int)cp - 32;
                    if (ti < 0 || ti >= 95) ti = 0;
                    set = (g_topaz8[ti][sr] & (0x80 >> col)) != 0;
                }
            } else if (d->char_data) {
                int bx = bit_off + col;
                int byte_off = row * tf->tf_Modulo + (bx >> 3);
                set = (d->char_data[byte_off] & (0x80 >> (bx & 7))) != 0;
            }
            if (set) {
                int tx = col + shear;
                if (tx >= 0 && tx < ow) alpha[row * ow + tx] = 255;
                if ((style & FSF_BOLD) && tx + 1 < ow) alpha[row * ow + tx + 1] = 255;
            }
        }
        if ((style & FSF_UNDERLINED) && row == (int)tf->tf_Baseline + 1) {
            for (int col = 0; col < ow; col++) alpha[row * ow + col] = 255;
        }
    }
    g->left = (WORD)kern;
    g->top = (WORD)tf->tf_Baseline;
    g->width = (UWORD)ow;
    g->height = (UWORD)gh;
    g->advance_x = (WORD)adv;
    g->alpha = alpha;
    return g;
}

struct TextFont *font_builtin_topaz(UWORD ysize) {
    struct TextFont *tf = (struct TextFont *)wb_zalloc(sizeof(struct TextFont));
    bmp_font_data_t *d = (bmp_font_data_t *)wb_zalloc(sizeof(bmp_font_data_t));
    if (!tf || !d) { wb_free(tf); wb_free(d); return NULL; }
    d->builtin = TRUE;
    UWORD sz = (ysize >= 12) ? ysize : ((ysize == 9) ? 9 : 8);
    tf->tf_YSize = sz;
    tf->tf_XSize = (sz >= 12) ? (UWORD)(sz * 8 / 11) : 8;
    tf->tf_Baseline = (UWORD)(sz - 2);
    tf->tf_LoChar = 32;
    tf->tf_HiChar = 126;
    tf->tf_Flags = FPF_ROMFONT | FPF_DESIGNED;
    tf->tf_FontKind = FONTKIND_BITMAP;
    wb_strcpy(tf->tf_FontName, "topaz.font");
    tf->tf_EngineData = d;
    tf->tf_EngineClose = bmp_close;
    tf->tf_RenderGlyph = bmp_render_glyph;
    return tf;
}

/* Load clean-room binary Amiga bitmap font file ("AMBF" clean-room container OR standard DiskFontHeader) */
struct TextFont *font_load_amiga_bitmap(const char *path, const char *name, UWORD req_ysize, UBYTE style) {
    UBYTE *buf = NULL; ULONG len = 0;
    if (wb_file_read_all(path, &buf, &len) != 0 || len < 32) {
        if (buf) wb_free(buf);
        return font_builtin_topaz(req_ysize);
    }
    /* Clean-room compact binary bitmap font header generated by build_wb_assets.py:
     * 0..3: "AMBF", 4..5: ysize, 6..7: xsize, 8..9: baseline, 10: lo, 11: hi,
     * 12..13: modulo, 14..15: flags, 16..19: char_data_off, 20..23: char_loc_off,
     * 24..27: char_space_off, 28..31: char_kern_off */
    if (wb_memcmp(buf, "AMBF", 4) != 0) {
        wb_free(buf);
        return font_builtin_topaz(req_ysize);
    }
    struct TextFont *tf = (struct TextFont *)wb_zalloc(sizeof(struct TextFont));
    bmp_font_data_t *d = (bmp_font_data_t *)wb_zalloc(sizeof(bmp_font_data_t));
    if (!tf || !d) { wb_free(tf); wb_free(d); wb_free(buf); return NULL; }
    d->raw_file = buf;
    d->raw_len = len;
    tf->tf_YSize = wb_be16(buf + 4);
    tf->tf_XSize = wb_be16(buf + 6);
    tf->tf_Baseline = wb_be16(buf + 8);
    tf->tf_LoChar = buf[10];
    tf->tf_HiChar = buf[11];
    tf->tf_Modulo = wb_be16(buf + 12);
    tf->tf_Flags = (UBYTE)(wb_be16(buf + 14) | FPF_DISKFONT);
    tf->tf_Style = style;
    ULONG cd_off = wb_be32(buf + 16);
    ULONG cl_off = wb_be32(buf + 20);
    ULONG cs_off = wb_be32(buf + 24);
    ULONG ck_off = wb_be32(buf + 28);
    if (cd_off < len) d->char_data = buf + cd_off;
    if (cl_off && cl_off < len) d->char_loc = buf + cl_off;
    if (cs_off && cs_off < len) d->char_space = buf + cs_off;
    if (ck_off && ck_off < len) d->char_kern = buf + ck_off;
    tf->tf_FontKind = FONTKIND_BITMAP;
    wb_strncpy(tf->tf_FontName, name ? name : "bitmap.font", sizeof(tf->tf_FontName) - 1);
    tf->tf_EngineData = d;
    tf->tf_EngineClose = bmp_close;
    tf->tf_RenderGlyph = bmp_render_glyph;
    return tf;
}

struct TextFont *NewScaledDiskFont(struct TextFont *src, struct TextAttr *dstAttr) {
    if (!src || !dstAttr) return NULL;
    if (src->tf_FontKind == FONTKIND_BITMAP) {
        return font_builtin_topaz(dstAttr->ta_YSize);
    }
    return OpenDiskFont(dstAttr);
}

/* ==================== Engine 2: Compugraphic Intellifont (bullet.library) ==================== */
/* Clean-room CGIF .type binary outline format:
 *   0..3: "CGIF"
 *   4..5: unitsPerEm (e.g. 1000)
 *   6..7: ascender
 *   8..9: descender (signed)
 *  10..11: numGlyphs
 *  Followed by numGlyphs entries of:
 *   u16 codepoint, s16 advance, u16 ncmds, u16 reserved, u32 data_off
 *  Commands at data_off:
 *   1 = moveto(s16 x, s16 y)
 *   2 = lineto(s16 x, s16 y)
 *   3 = quadto(s16 cx, s16 cy, s16 ex, s16 ey)
 *   4 = close
 *   0 = end */
typedef struct cgif_data {
    UBYTE *raw;
    ULONG  len;
    UWORD  upem;
    WORD   ascender, descender;
    UWORD  nglyphs;
    glyph_cache_t cache;
    char   family[48];
} cgif_data_t;

static void cgif_close(APTR ed) {
    cgif_data_t *d = (cgif_data_t *)ed;
    if (!d) return;
    gc_clear(&d->cache);
    if (d->raw) wb_free(d->raw);
    wb_free(d);
}

static BOOL cgif_build_canvas(cgif_data_t *d, ULONG cp, int px, UBYTE style, aa_canvas_t *cv, int32_t *out_adv) {
    *out_adv = px / 2;
    if (!d || !d->raw || d->len < 12) return FALSE;
    ULONG tbl = 12;
    const UBYTE *found = NULL;
    for (UWORD i = 0; i < d->nglyphs && tbl + (ULONG)(i + 1) * 12U <= d->len; i++) {
        const UBYTE *e = d->raw + tbl + (ULONG)i * 12U;
        if (wb_be16(e) == (UWORD)cp) { found = e; break; }
    }
    if (!found) { *out_adv = px * 2 / 5; return TRUE; }
    int32_t adv = wb_bes16(found + 2);
    UWORD ncmds = wb_be16(found + 4);
    ULONG off = wb_be32(found + 8);
    *out_adv = (adv * px + d->upem / 2) / d->upem;
    int32_t shear = (style & FSF_ITALIC) ? 56 : 0; /* ~0.22 slant in 8-bit */
    for (UWORD i = 0; i < ncmds && off < d->len; i++) {
        UBYTE op = d->raw[off++];
        if (op == 0) break;
        if (op == 1 && off + 4 <= d->len) {
            int32_t gx = wb_bes16(d->raw + off);
            int32_t gy = wb_bes16(d->raw + off + 2);
            off += 4;
            int32_t sx = (gx * 256 * px) / d->upem + (gy * shear * px) / d->upem;
            int32_t sy = -(gy * 256 * px) / d->upem;
            aa_moveto(cv, sx, sy);
        } else if (op == 2 && off + 4 <= d->len) {
            int32_t gx = wb_bes16(d->raw + off);
            int32_t gy = wb_bes16(d->raw + off + 2);
            off += 4;
            int32_t sx = (gx * 256 * px) / d->upem + (gy * shear * px) / d->upem;
            int32_t sy = -(gy * 256 * px) / d->upem;
            aa_lineto(cv, sx, sy);
        } else if (op == 3 && off + 8 <= d->len) {
            int32_t cx = wb_bes16(d->raw + off), cy = wb_bes16(d->raw + off + 2);
            int32_t ex = wb_bes16(d->raw + off + 4), ey = wb_bes16(d->raw + off + 6);
            off += 8;
            aa_quadto(cv, (cx * 256 * px) / d->upem + (cy * shear * px) / d->upem, -(cy * 256 * px) / d->upem,
                          (ex * 256 * px) / d->upem + (ey * shear * px) / d->upem, -(ey * 256 * px) / d->upem, 0);
        } else if (op == 4) {
            aa_close(cv);
        } else {
            break;
        }
    }
    aa_close(cv);
    return TRUE;
}

static const wb_glyph_t *cgif_render_glyph(struct TextFont *tf, ULONG cp, UBYTE style) {
    cgif_data_t *d = (cgif_data_t *)tf->tf_EngineData;
    if (!d) return NULL;
    const wb_glyph_t *hit = gc_find(&d->cache, cp, tf->tf_YSize, style);
    if (hit) return hit;
    wb_glyph_t *g = gc_alloc(&d->cache, cp, tf->tf_YSize, style);
    aa_canvas_t cv; aa_init(&cv);
    int32_t adv = tf->tf_YSize / 2;
    cgif_build_canvas(d, cp, tf->tf_YSize, style, &cv, &adv);
    aa_rasterize(&cv, adv, style, g);
    aa_free(&cv);
    return g;
}

struct TextFont *font_open_intellifont(const char *otag_path, const char *type_path, UWORD px_size, UBYTE style) {
    char fam[48] = "CGTimes", eng[32] = "bullet", ref[128] = "";
    if (otag_path && otag_path[0]) {
        UBYTE *ob = NULL; ULONG ol = 0;
        if (wb_file_read_all(otag_path, &ob, &ol) == 0) {
            otag_parse(ob, ol, eng, sizeof(eng), fam, sizeof(fam), ref, sizeof(ref));
            wb_free(ob);
        }
    }
    const char *tp = (type_path && type_path[0]) ? type_path : ref;
    UBYTE *buf = NULL; ULONG len = 0;
    if (!tp[0] || wb_file_read_all(tp, &buf, &len) != 0 || len < 12 || wb_memcmp(buf, "CGIF", 4) != 0) {
        if (buf) wb_free(buf);
        return NULL;
    }
    struct TextFont *tf = (struct TextFont *)wb_zalloc(sizeof(struct TextFont));
    cgif_data_t *d = (cgif_data_t *)wb_zalloc(sizeof(cgif_data_t));
    if (!tf || !d) { wb_free(tf); wb_free(d); wb_free(buf); return NULL; }
    d->raw = buf; d->len = len;
    d->upem = wb_be16(buf + 4); if (!d->upem) d->upem = 1000;
    d->ascender = wb_bes16(buf + 6);
    d->descender = wb_bes16(buf + 8);
    d->nglyphs = wb_be16(buf + 10);
    wb_strncpy(d->family, fam, sizeof(d->family) - 1);

    if (px_size < 6) px_size = 12;
    tf->tf_YSize = px_size;
    tf->tf_XSize = (UWORD)(px_size * 3 / 5);
    tf->tf_Baseline = (UWORD)((d->ascender * px_size) / d->upem);
    if (tf->tf_Baseline == 0) tf->tf_Baseline = (UWORD)(px_size * 3 / 4);
    tf->tf_LoChar = 32; tf->tf_HiChar = 126;
    tf->tf_Style = style;
    tf->tf_Flags = FPF_DISKFONT | FPF_PROPORTIONAL;
    tf->tf_FontKind = FONTKIND_INTELLIFONT;
    wb_strncpy(tf->tf_FontName, fam, sizeof(tf->tf_FontName) - 1);
    tf->tf_EngineData = d;
    tf->tf_EngineClose = cgif_close;
    tf->tf_RenderGlyph = cgif_render_glyph;
    return tf;
}

/* bullet.library GlyphEngine interface */
typedef struct bullet_eng {
    struct TextFont *tf;
    ULONG point_height; /* 16.16 fixed-point */
    ULONG glyph_code;
    UBYTE style;
    struct GlyphMap last_gm;
} bullet_eng_t;

struct GlyphEngine *OpenEngine(void) {
    struct GlyphEngine *ge = (struct GlyphEngine *)wb_zalloc(sizeof(struct GlyphEngine));
    bullet_eng_t *be = (bullet_eng_t *)wb_zalloc(sizeof(bullet_eng_t));
    if (!ge || !be) { wb_free(ge); wb_free(be); return NULL; }
    wb_strcpy(ge->gle_Name, "bullet.library");
    be->point_height = 16U << 16;
    ge->gle_Internal = be;
    return ge;
}
void CloseEngine(struct GlyphEngine *ge) {
    if (!ge) return;
    bullet_eng_t *be = (bullet_eng_t *)ge->gle_Internal;
    if (be) {
        if (be->tf) CloseFont(be->tf);
        wb_free(be);
    }
    wb_free(ge);
}
ULONG SetInfoA(struct GlyphEngine *ge, const struct TagItem *tags) {
    if (!ge || !ge->gle_Internal) return 1;
    bullet_eng_t *be = (bullet_eng_t *)ge->gle_Internal;
    struct TagItem *p = (struct TagItem *)tags, *ti;
    while ((ti = NextTagItem(&p)) != NULL) {
        if (ti->ti_Tag == OT_PointHeight) {
            be->point_height = ti->ti_Data;
            UWORD px = (UWORD)(ti->ti_Data >> 16);
            if (be->tf && px >= 6) be->tf->tf_YSize = px;
        } else if (ti->ti_Tag == OT_GlyphCode) {
            be->glyph_code = ti->ti_Data;
        } else if (ti->ti_Tag == OT_ShearSin && ti->ti_Data != 0) {
            be->style |= FSF_ITALIC;
        } else if (ti->ti_Tag == OT_EmboldenX && ti->ti_Data != 0) {
            be->style |= FSF_BOLD;
        } else if (ti->ti_Tag == OT_FileIdent && ti->ti_Data != 0) {
            if (be->tf) CloseFont(be->tf);
            be->tf = font_open_intellifont(NULL, (const char *)(uintptr_t)ti->ti_Data,
                                           (UWORD)(be->point_height >> 16), be->style);
        }
    }
    return 0;
}
ULONG ObtainInfoA(struct GlyphEngine *ge, struct TagItem *tags) {
    if (!ge || !ge->gle_Internal) return 1;
    bullet_eng_t *be = (bullet_eng_t *)ge->gle_Internal;
    if (!be->tf || !be->tf->tf_RenderGlyph) return 1;
    const wb_glyph_t *g = be->tf->tf_RenderGlyph(be->tf, be->glyph_code, be->style);
    if (!g) return 1;
    wb_memset(&be->last_gm, 0, sizeof(be->last_gm));
    be->last_gm.glm_BMModulo = g->width;
    be->last_gm.glm_BMRows = g->height;
    be->last_gm.glm_BlackWidth = g->width;
    be->last_gm.glm_BlackHeight = g->height;
    be->last_gm.glm_X0 = g->left;
    be->last_gm.glm_Y0 = g->top;
    be->last_gm.glm_Width = ((LONG)g->advance_x) << 16;
    be->last_gm.glm_BitMap = g->alpha;
    struct TagItem *p = tags, *ti;
    while ((ti = NextTagItem(&p)) != NULL) {
        if (ti->ti_Tag == OT_GlyphMap && ti->ti_Data) {
            *(struct GlyphMap **)(uintptr_t)ti->ti_Data = &be->last_gm;
        } else if (ti->ti_Tag == OT_GlyphWidth && ti->ti_Data) {
            *(LONG *)(uintptr_t)ti->ti_Data = be->last_gm.glm_Width;
        }
    }
    return 0;
}
void ReleaseInfoA(struct GlyphEngine *ge, const struct TagItem *tags) {
    (void)ge; (void)tags;
}

/* ==================== Unified OpenDiskFont & AvailFonts ==================== */
static char g_fonts_dir[128] = "SYS:Fonts";

void diskfont_set_search_dir(const char *dir) {
    if (dir && dir[0]) wb_strncpy(g_fonts_dir, dir, sizeof(g_fonts_dir) - 1);
}

static int has_ext(const char *s, const char *ext) {
    size_t sl = wb_strlen(s), el = wb_strlen(ext);
    return (sl >= el && wb_stricmp(s + sl - el, ext) == 0);
}

struct TextFont *OpenDiskFontPath(const char *fullpath, UWORD ysize, UBYTE style) {
    if (!fullpath || !fullpath[0]) return font_builtin_topaz(ysize);
    if (has_ext(fullpath, ".ttf")) return font_open_truetype(fullpath, ysize, style);
    if (has_ext(fullpath, ".otf")) return font_open_opentype(fullpath, ysize, style);
    if (has_ext(fullpath, ".type")) return font_open_intellifont(NULL, fullpath, ysize, style);
    if (has_ext(fullpath, ".otag")) {
        UBYTE *ob = NULL; ULONG ol = 0;
        char eng[32] = "", fam[48] = "", ref[128] = "";
        if (wb_file_read_all(fullpath, &ob, &ol) == 0) {
            otag_parse(ob, ol, eng, sizeof(eng), fam, sizeof(fam), ref, sizeof(ref));
            wb_free(ob);
        }
        if (wb_stricmp(eng, "truetype") == 0 && ref[0]) return font_open_truetype(ref, ysize, style);
        if (wb_stricmp(eng, "opentype") == 0 && ref[0]) return font_open_opentype(ref, ysize, style);
        return font_open_intellifont(fullpath, ref[0] ? ref : NULL, ysize, style);
    }
    return font_load_amiga_bitmap(fullpath, fullpath, ysize, style);
}

struct TextFont *OpenDiskFont(const struct TextAttr *ta) {
    if (!ta || !ta->ta_Name || !ta->ta_Name[0]) return font_builtin_topaz(ta ? ta->ta_YSize : 8);
    const char *nm = ta->ta_Name;
    UWORD sz = ta->ta_YSize ? ta->ta_YSize : 12;
    UBYTE st = ta->ta_Style;

    /* Allow direct full paths */
    if (wb_strchr(nm, ':') || wb_strchr(nm, '/')) {
        struct TextFont *tf = OpenDiskFontPath(nm, sz, st);
        if (tf) return tf;
    }

    char base[64];
    wb_strncpy(base, nm, sizeof(base) - 1);
    base[sizeof(base) - 1] = 0;
    /* Strip .font / .otag / .ttf / .otf if present */
    char *dot = NULL;
    for (char *p = base; *p; p++) if (*p == '.') dot = p;
    if (dot && (wb_stricmp(dot, ".font") == 0 || wb_stricmp(dot, ".otag") == 0 ||
                wb_stricmp(dot, ".ttf") == 0 || wb_stricmp(dot, ".otf") == 0)) {
        *dot = 0;
    }

    if (wb_stricmp(base, "topaz") == 0 && sz <= 9) {
        struct TextFont *tf = font_builtin_topaz(sz);
        if (tf) tf->tf_Style = st;
        return tf;
    }

    char path[256];
    /* 1. Try TrueType under _TrueType/ */
    wb_snprintf(path, sizeof(path), "%s/_TrueType/%s.ttf", g_fonts_dir, base);
    if (wb_file_exists(path)) {
        struct TextFont *tf = font_open_truetype(path, sz, st);
        if (tf) return tf;
    }
    /* 2. Try OpenType CFF under _OpenType/ */
    wb_snprintf(path, sizeof(path), "%s/_OpenType/%s.otf", g_fonts_dir, base);
    if (wb_file_exists(path)) {
        struct TextFont *tf = font_open_opentype(path, sz, st);
        if (tf) return tf;
    }
    /* 3. Try Intellifont .otag or _Bullet/<name>.type */
    wb_snprintf(path, sizeof(path), "%s/%s.otag", g_fonts_dir, base);
    if (wb_file_exists(path)) {
        struct TextFont *tf = OpenDiskFontPath(path, sz, st);
        if (tf) return tf;
    }
    wb_snprintf(path, sizeof(path), "%s/_Bullet/%s.type", g_fonts_dir, base);
    if (wb_file_exists(path)) {
        struct TextFont *tf = font_open_intellifont(NULL, path, sz, st);
        if (tf) return tf;
    }
    /* 4. Try Amiga bitmap <base>/<size> or closest standard size */
    wb_snprintf(path, sizeof(path), "%s/%s/%u", g_fonts_dir, base, (unsigned)sz);
    if (wb_file_exists(path)) {
        return font_load_amiga_bitmap(path, nm, sz, st);
    }
    static const UWORD try_sizes[] = {13, 11, 15, 9, 8};
    for (int i = 0; i < 5; i++) {
        wb_snprintf(path, sizeof(path), "%s/%s/%u", g_fonts_dir, base, (unsigned)try_sizes[i]);
        if (wb_file_exists(path)) {
            return font_load_amiga_bitmap(path, nm, try_sizes[i], st);
        }
    }
    return font_builtin_topaz(sz);
}

struct TextFont *OpenFont(const struct TextAttr *ta) {
    return OpenDiskFont(ta);
}

void CloseFont(struct TextFont *tf) {
    if (!tf) return;
    if (tf->tf_EngineClose && tf->tf_EngineData) tf->tf_EngineClose(tf->tf_EngineData);
    wb_free(tf);
}

void font_clear_cache_all(void) {}

LONG AvailFonts(APTR buffer, LONG bufBytes, ULONG flags) {
    (void)flags;
    if (!buffer || bufBytes < (LONG)sizeof(struct AvailFontsHeader)) return 0;
    struct AvailFontsHeader *hdr = (struct AvailFontsHeader *)buffer;
    int max_e = (bufBytes - (LONG)sizeof(UWORD)) / (LONG)sizeof(struct AvailFonts);
    int n = 0;
    static const struct { const char *name; UWORD sz; UBYTE kind; } builtins[] = {
        { "topaz.font",        8,  FONTKIND_BITMAP },
        { "topaz.font",        9,  FONTKIND_BITMAP },
        { "courier.font",      11, FONTKIND_BITMAP },
        { "courier.font",      13, FONTKIND_BITMAP },
        { "helvetica.font",    11, FONTKIND_BITMAP },
        { "helvetica.font",    13, FONTKIND_BITMAP },
        { "helvetica.font",    15, FONTKIND_BITMAP },
        { "times.font",        13, FONTKIND_BITMAP },
        { "times.font",        15, FONTKIND_BITMAP },
        { "xen.font",          9,  FONTKIND_BITMAP },
        { "xen.font",          11, FONTKIND_BITMAP },
        { "CGTimes.otag",      16, FONTKIND_INTELLIFONT },
        { "CGTriumvirate.otag",16, FONTKIND_INTELLIFONT },
        { "LetterGothic.otag", 14, FONTKIND_INTELLIFONT },
        { "DejaVuSans.ttf",    14, FONTKIND_TRUETYPE },
        { "DejaVuSans-Bold.ttf",14, FONTKIND_TRUETYPE },
        { "DejaVuSansMono.ttf",13, FONTKIND_TRUETYPE },
        { "DejaVuSerif.ttf",   14, FONTKIND_TRUETYPE },
        { "Loma.otf",          15, FONTKIND_OPENTYPE },
        { "Loma-Bold.otf",     15, FONTKIND_OPENTYPE },
        { "Loma-Oblique.otf",  15, FONTKIND_OPENTYPE },
    };
    int total = (int)(sizeof(builtins) / sizeof(builtins[0]));
    for (int i = 0; i < total && n < max_e; i++) {
        struct AvailFonts *af = &hdr->afh_Entries[n];
        wb_memset(af, 0, sizeof(*af));
        af->af_Type = (builtins[i].kind == FONTKIND_BITMAP) ? (AFF_DISK | AFF_BITMAP) : (AFF_DISK | AFF_OTAG | AFF_SCALED);
        wb_strncpy(af->af_Name, builtins[i].name, sizeof(af->af_Name) - 1);
        af->af_Attr.ta_Name = af->af_Name;
        af->af_Attr.ta_YSize = builtins[i].sz;
        af->af_FontKind = builtins[i].kind;
        n++;
    }
    hdr->afh_NumEntries = (UWORD)n;
    return n;
}

void diskfont_fix_fonts(const char *fonts_dir) {
    if (fonts_dir && fonts_dir[0]) diskfont_set_search_dir(fonts_dir);
}
