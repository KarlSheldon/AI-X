#include "wb_port.h"
#include "graphics/gfx.h"
#include "graphics/rastport.h"
#include "graphics/view.h"
#include "graphics/text.h"
#include "graphics/clip.h"
#include "graphics/layers.h"
#include "libraries/diskfont.h"

/* Clean-room graphics.library v40.24 (RTG 32-bit ARGB compositor) & layers.library v40.1 */

static struct BitMap g_scr_bm;
static ULONG g_scr_w = 1024, g_scr_h = 768;
static BOOL g_dirty = FALSE;
static LONG g_dx0 = 0, g_dy0 = 0, g_dx1 = 0, g_dy1 = 0;

/* Authentic AmigaOS 3.1/3.2 Palette Presets (first 16 pens + 240 RGB cube/ramp) */
static const ULONG g_preset_os31[8] = {
    0xFFAAAAAAU, /* 0: Background Grey */
    0xFF000000U, /* 1: Black (Shadow / Text) */
    0xFFFFFFFFU, /* 2: White (Shine) */
    0xFF6688BBU, /* 3: Amiga Active Blue */
    0xFFEE4444U, /* 4: Red */
    0xFF44AA44U, /* 5: Green */
    0xFFEEAA22U, /* 6: Gold/Orange */
    0xFF777777U, /* 7: Dark Grey */
};
static const ULONG g_preset_magicwb[8] = {
    0xFF959595U, 0xFF000000U, 0xFFFFFFFFU, 0xFF3B67A2U,
    0xFF7B7B7BU, 0xFFAFAFAFU, 0xFFAA907CU, 0xFFFFA997U,
};
static const ULONG g_preset_os32[8] = {
    0xFFB4B6BAU, 0xFF10141AU, 0xFFFFFFFFU, 0xFF2E69B5U,
    0xFFD9413BU, 0xFF3AA65DU, 0xFFF0B429U, 0xFF6E737BU,
};
static const ULONG g_preset_os13[8] = {
    0xFF0055AAU, 0xFFFFFFFFU, 0xFF000022U, 0xFFFF8800U,
    0xFFDD2222U, 0xFF22BB22U, 0xFFFFCC00U, 0xFF6699CCU,
};

static struct ColorMap *g_global_cm = NULL;

struct ColorMap *GetColorMap(LONG entries) {
    if (entries <= 0) entries = 256;
    struct ColorMap *cm = (struct ColorMap *)wb_zalloc(sizeof(struct ColorMap));
    if (!cm) return NULL;
    cm->Count = (UWORD)entries;
    cm->ColorTable = (ULONG *)wb_zalloc((size_t)entries * sizeof(ULONG));
    cm->PenLocked = (UBYTE *)wb_zalloc((size_t)entries);
    for (LONG i = 0; i < entries && i < 8; i++) cm->ColorTable[i] = g_preset_os31[i];
    for (LONG i = 8; i < entries; i++) {
        ULONG v = (ULONG)((i * 255) / entries);
        cm->ColorTable[i] = 0xFF000000U | (v << 16) | (v << 8) | v;
    }
    return cm;
}

void FreeColorMap(struct ColorMap *cm) {
    if (!cm) return;
    if (cm->ColorTable) wb_free(cm->ColorTable);
    if (cm->PenLocked) wb_free(cm->PenLocked);
    wb_free(cm);
}

void SetRGB32(struct ViewPort *vp, ULONG n, ULONG r, ULONG g, ULONG b) {
    if (!vp || !vp->ColorMap || n >= vp->ColorMap->Count) return;
    ULONG cr = r >> 24, cg = g >> 24, cb = b >> 24;
    vp->ColorMap->ColorTable[n] = 0xFF000000U | (cr << 16) | (cg << 8) | cb;
}

void GetRGB32(const struct ColorMap *cm, ULONG first, ULONG n, ULONG *table) {
    if (!cm || !table) return;
    for (ULONG i = 0; i < n && first + i < cm->Count; i++) {
        ULONG c = cm->ColorTable[first + i];
        table[i * 3 + 0] = ((c >> 16) & 0xFFU) * 0x01010101U;
        table[i * 3 + 1] = ((c >> 8)  & 0xFFU) * 0x01010101U;
        table[i * 3 + 2] = (c & 0xFFU) * 0x01010101U;
    }
}

LONG ObtainBestPenA(struct ColorMap *cm, ULONG r, ULONG g, ULONG b, const struct TagItem *tags) {
    (void)tags;
    if (!cm || cm->Count == 0) return 1;
    int cr = (int)(r >> 24), cg = (int)(g >> 24), cb = (int)(b >> 24);
    LONG best = 0, best_d = 0x7FFFFFFF;
    for (ULONG i = 0; i < cm->Count; i++) {
        ULONG c = cm->ColorTable[i];
        int pr = (int)((c >> 16) & 0xFFU), pg = (int)((c >> 8) & 0xFFU), pb = (int)(c & 0xFFU);
        int d = (cr - pr) * (cr - pr) + (cg - pg) * (cg - pg) + (cb - pb) * (cb - pb);
        if (d < best_d) { best_d = d; best = (LONG)i; }
    }
    return best;
}

void ReleasePen(struct ColorMap *cm, ULONG n) { (void)cm; (void)n; }

struct BitMap *AllocBitMap(ULONG sx, ULONG sy, ULONG depth, ULONG flags, struct BitMap *friend_bm) {
    (void)friend_bm;
    struct BitMap *bm = (struct BitMap *)wb_zalloc(sizeof(struct BitMap));
    if (!bm) return NULL;
    bm->bm_Width = sx;
    bm->bm_Height = sy;
    bm->bm_Stride = sx;
    bm->Rows = (UWORD)sy;
    bm->BytesPerRow = (UWORD)(sx * 4U);
    bm->Depth = (UBYTE)(depth ? depth : 32);
    bm->Flags = (UBYTE)(flags | BMF_RTG_ARGB32);
    bm->bm_ARGB = (ULONG *)wb_zalloc((size_t)sx * (size_t)sy * 4U);
    bm->bm_OwnsARGB = TRUE;
    return bm;
}

void FreeBitMap(struct BitMap *bm) {
    if (!bm) return;
    if (bm->bm_OwnsARGB && bm->bm_ARGB) wb_free(bm->bm_ARGB);
    wb_free(bm);
}

void gfx_init_compositor(void) {
#ifdef PFS3_FREESTANDING
    ULONG w = pv_r32(KPV_FB_BASE + 0x00);
    ULONG h = pv_r32(KPV_FB_BASE + 0x04);
    if (w >= 320 && w <= 1920 && h >= 200 && h <= 1200) {
        g_scr_w = w; g_scr_h = h;
    }
    if (!g_scr_bm.bm_ARGB) {
        g_scr_bm.bm_ARGB = (ULONG *)exec_alloc_mem(g_scr_w * g_scr_h * 4U, MEMF_PUBLIC | MEMF_CLEAR);
    }
#else
    if (!g_scr_bm.bm_ARGB) {
        g_scr_bm.bm_ARGB = (ULONG *)wb_zalloc((size_t)g_scr_w * (size_t)g_scr_h * 4U);
    }
#endif
    g_scr_bm.bm_Width = g_scr_w;
    g_scr_bm.bm_Height = g_scr_h;
    g_scr_bm.bm_Stride = g_scr_w;
    g_scr_bm.Rows = (UWORD)g_scr_h;
    g_scr_bm.BytesPerRow = (UWORD)(g_scr_w * 4U);
    g_scr_bm.Depth = 32;
    g_scr_bm.Flags = BMF_RTG_ARGB32;
    if (!g_global_cm) g_global_cm = GetColorMap(256);
    g_dirty = FALSE;
}

void gfx_set_palette_preset(int preset_id) {
    if (!g_global_cm) g_global_cm = GetColorMap(256);
    const ULONG *src = g_preset_os31;
    if (preset_id == 1) src = g_preset_magicwb;
    else if (preset_id == 2) src = g_preset_os32;
    else if (preset_id == 3) src = g_preset_os13;
    for (int i = 0; i < 8; i++) g_global_cm->ColorTable[i] = src[i];
}

struct BitMap *gfx_get_screen_bm(void) {
    if (!g_scr_bm.bm_ARGB) gfx_init_compositor();
    return &g_scr_bm;
}

const ULONG *gfx_get_screen_pixels(ULONG *out_w, ULONG *out_h) {
    if (!g_scr_bm.bm_ARGB) gfx_init_compositor();
    if (out_w) *out_w = g_scr_w;
    if (out_h) *out_h = g_scr_h;
    return g_scr_bm.bm_ARGB;
}

void gfx_invalidate_rect(LONG x, LONG y, LONG w, LONG h) {
    if (w <= 0 || h <= 0) return;
    LONG x0 = x < 0 ? 0 : x;
    LONG y0 = y < 0 ? 0 : y;
    LONG x1 = x + w; if (x1 > (LONG)g_scr_w) x1 = (LONG)g_scr_w;
    LONG y1 = y + h; if (y1 > (LONG)g_scr_h) y1 = (LONG)g_scr_h;
    if (x1 <= x0 || y1 <= y0) return;
    if (!g_dirty) {
        g_dirty = TRUE;
        g_dx0 = x0; g_dy0 = y0; g_dx1 = x1; g_dy1 = y1;
    } else {
        if (x0 < g_dx0) g_dx0 = x0;
        if (y0 < g_dy0) g_dy0 = y0;
        if (x1 > g_dx1) g_dx1 = x1;
        if (y1 > g_dy1) g_dy1 = y1;
    }
}

void gfx_present(void) {
#ifdef PFS3_FREESTANDING
    if (!g_dirty || !g_scr_bm.bm_ARGB) return;
    LONG w = g_dx1 - g_dx0, h = g_dy1 - g_dy0;
    if (w > 0 && h > 0) {
        ULONG *start = g_scr_bm.bm_ARGB + (ULONG)g_dy0 * g_scr_bm.bm_Stride + (ULONG)g_dx0;
        pv_w32(KPV_FB_BASE + 0x10, (ULONG)g_dx0);
        pv_w32(KPV_FB_BASE + 0x14, (ULONG)g_dy0);
        pv_w32(KPV_FB_BASE + 0x18, (ULONG)w);
        pv_w32(KPV_FB_BASE + 0x1C, (ULONG)h);
        pv_w32(KPV_FB_BASE + 0x2C, g_scr_bm.bm_Stride);
        pv_w32(KPV_FB_BASE + 0x28, k68_pv_buf_to_pa(start));
        pv_w32(KPV_FB_BASE + 0x0C, 4);
    }
#endif
    g_dirty = FALSE;
}

void gfx_present_full(void) {
    gfx_invalidate_rect(0, 0, (LONG)g_scr_w, (LONG)g_scr_h);
    gfx_present();
}

void InitRastPort(struct RastPort *rp) {
    if (!rp) return;
    wb_memset(rp, 0, sizeof(*rp));
    rp->BitMap = gfx_get_screen_bm();
    rp->ColorMap = g_global_cm ? g_global_cm : GetColorMap(256);
    rp->FgPen = 1;
    rp->BgPen = 0;
    rp->DrawMode = JAM1;
}

ULONG gfx_pen_to_argb(const struct RastPort *rp, ULONG pen) {
    const struct ColorMap *cm = (rp && rp->ColorMap) ? rp->ColorMap : g_global_cm;
    if (cm && pen < cm->Count) return cm->ColorTable[pen];
    return g_preset_os31[pen & 7U];
}

void SetAPen(struct RastPort *rp, ULONG pen) { if (rp) { rp->FgPen = (UBYTE)pen; rp->UseFgARGB = FALSE; } }
void SetBPen(struct RastPort *rp, ULONG pen) { if (rp) rp->BgPen = (UBYTE)pen; }
void SetDrMd(struct RastPort *rp, ULONG mode) { if (rp) rp->DrawMode = (UBYTE)mode; }
void SetABPenDrMd(struct RastPort *rp, ULONG a, ULONG b, ULONG m) {
    if (!rp) return;
    rp->FgPen = (UBYTE)a; rp->BgPen = (UBYTE)b; rp->DrawMode = (UBYTE)m; rp->UseFgARGB = FALSE;
}
void gfx_set_fg_argb(struct RastPort *rp, ULONG argb) { if (rp) { rp->UseFgARGB = TRUE; rp->FgARGB = argb; } }
void gfx_set_bg_argb(struct RastPort *rp, ULONG argb) { if (rp) rp->BgARGB = argb; }
void gfx_clear_argb_override(struct RastPort *rp) { if (rp) rp->UseFgARGB = FALSE; }

static struct TextFont *g_res_fonts[32];
static int g_res_font_cnt = 0;

int font_resident_list_count(void) { return g_res_font_cnt; }
struct TextFont *font_resident_list_get(int idx) {
    return (idx >= 0 && idx < g_res_font_cnt) ? g_res_fonts[idx] : NULL;
}

void AddFont(struct TextFont *tf) {
    if (!tf) return;
    for (int i = 0; i < g_res_font_cnt; i++) {
        if (g_res_fonts[i] == tf) return;
    }
    if (g_res_font_cnt < 32) g_res_fonts[g_res_font_cnt++] = tf;
}

void RemFont(struct TextFont *tf) {
    if (!tf) return;
    for (int i = 0; i < g_res_font_cnt; i++) {
        if (g_res_fonts[i] == tf) {
            for (int j = i; j + 1 < g_res_font_cnt; j++) g_res_fonts[j] = g_res_fonts[j + 1];
            g_res_font_cnt--;
            return;
        }
    }
}

void StripFont(struct TextFont *tf) {
    if (!tf) return;
    tf->tf_Style &= (UBYTE)~FSF_TAGGED;
}

ULONG ExtendFont(struct TextFont *tf, const struct TagItem *fontTags) {
    (void)fontTags;
    if (!tf) return 0;
    return 1;
}

void SetFont(struct RastPort *rp, struct TextFont *tf) {
    if (!rp || !tf) return;
    rp->Font = tf;
    rp->TxHeight = tf->tf_YSize;
    rp->TxWidth = tf->tf_XSize;
    rp->TxBaseline = tf->tf_Baseline;
}

ULONG AskSoftStyle(struct RastPort *rp) {
    ULONG all = FSF_BOLD | FSF_ITALIC | FSF_UNDERLINED | FSF_EXTENDED;
    if (!rp || !rp->Font) return all;
    return all & ~((ULONG)rp->Font->tf_Style & (FSF_BOLD | FSF_ITALIC));
}

ULONG SetSoftStyle(struct RastPort *rp, ULONG style, ULONG enable) {
    if (!rp) return 0;
    ULONG mask = enable & AskSoftStyle(rp);
    rp->AlgoStyle = (UBYTE)((rp->AlgoStyle & ~mask) | (style & mask));
    ULONG hard = rp->Font ? (ULONG)rp->Font->tf_Style : 0;
    return (ULONG)(rp->AlgoStyle | hard);
}

static inline ULONG active_fg(const struct RastPort *rp) {
    return rp->UseFgARGB ? rp->FgARGB : gfx_pen_to_argb(rp, rp->FgPen);
}

static inline BOOL clip_rect(const struct RastPort *rp, LONG *x0, LONG *y0, LONG *x1, LONG *y1) {
    if (!rp || !rp->BitMap || !rp->BitMap->bm_ARGB) return FALSE;
    LONG bx0 = 0, by0 = 0, bx1 = (LONG)rp->BitMap->bm_Width, by1 = (LONG)rp->BitMap->bm_Height;
    if (rp->HasClip) {
        if (rp->ClipBounds.MinX > bx0) bx0 = rp->ClipBounds.MinX;
        if (rp->ClipBounds.MinY > by0) by0 = rp->ClipBounds.MinY;
        if (rp->ClipBounds.MaxX + 1 < bx1) bx1 = rp->ClipBounds.MaxX + 1;
        if (rp->ClipBounds.MaxY + 1 < by1) by1 = rp->ClipBounds.MaxY + 1;
    }
    if (*x0 < bx0) *x0 = bx0;
    if (*y0 < by0) *y0 = by0;
    if (*x1 > bx1) *x1 = bx1;
    if (*y1 > by1) *y1 = by1;
    return (*x1 > *x0 && *y1 > *y0);
}

static inline void put_px_clip(struct RastPort *rp, LONG x, LONG y, ULONG argb) {
    if (!rp || !rp->BitMap || !rp->BitMap->bm_ARGB) return;
    if (x < 0 || y < 0 || x >= (LONG)rp->BitMap->bm_Width || y >= (LONG)rp->BitMap->bm_Height) return;
    if (rp->HasClip) {
        if (x < rp->ClipBounds.MinX || x > rp->ClipBounds.MaxX ||
            y < rp->ClipBounds.MinY || y > rp->ClipBounds.MaxY) return;
    }
    if (rp->Layer && !Layer_PointVisible(rp->Layer, x, y)) return;
    ULONG *px = &rp->BitMap->bm_ARGB[(ULONG)y * rp->BitMap->bm_Stride + (ULONG)x];
    if (rp->DrawMode & COMPLEMENT) {
        *px = 0xFF000000U | ((~(*px)) & 0x00FFFFFFU);
    } else {
        *px = argb;
    }
}

static inline ULONG blend_argb(ULONG dst, ULONG src, UBYTE alpha) {
    if (alpha == 0) return dst;
    if (alpha == 255) return src | 0xFF000000U;
    ULONG inv = 255U - alpha;
    ULONG r = (((src >> 16) & 0xFFU) * alpha + ((dst >> 16) & 0xFFU) * inv + 127U) / 255U;
    ULONG g = (((src >> 8)  & 0xFFU) * alpha + ((dst >> 8)  & 0xFFU) * inv + 127U) / 255U;
    ULONG b = ((src & 0xFFU) * alpha + (dst & 0xFFU) * inv + 127U) / 255U;
    return 0xFF000000U | (r << 16) | (g << 8) | b;
}

LONG WritePixel(struct RastPort *rp, LONG x, LONG y) {
    if (!rp) return -1;
    x += rp->OriginX; y += rp->OriginY;
    put_px_clip(rp, x, y, active_fg(rp));
    gfx_invalidate_rect(x, y, 1, 1);
    return 0;
}

LONG ReadPixel(struct RastPort *rp, LONG x, LONG y) {
    if (!rp || !rp->BitMap || !rp->BitMap->bm_ARGB) return -1;
    x += rp->OriginX; y += rp->OriginY;
    if (x < 0 || y < 0 || x >= (LONG)rp->BitMap->bm_Width || y >= (LONG)rp->BitMap->bm_Height) return -1;
    return (LONG)rp->BitMap->bm_ARGB[(ULONG)y * rp->BitMap->bm_Stride + (ULONG)x];
}

void Move(struct RastPort *rp, LONG x, LONG y) { if (rp) { rp->cp_x = (WORD)x; rp->cp_y = (WORD)y; } }

void gfx_draw_line_argb(struct RastPort *rp, LONG x0, LONG y0, LONG x1, LONG y1, ULONG argb) {
    if (!rp) return;
    x0 += rp->OriginX; y0 += rp->OriginY;
    x1 += rp->OriginX; y1 += rp->OriginY;
    LONG dx = x1 - x0; if (dx < 0) dx = -dx;
    LONG sx = x0 < x1 ? 1 : -1;
    LONG dy = y1 - y0; if (dy > 0) dy = -dy;
    LONG sy = y0 < y1 ? 1 : -1;
    LONG err = dx + dy;
    LONG minx = x0 < x1 ? x0 : x1, miny = y0 < y1 ? y0 : y1;
    LONG maxx = x0 > x1 ? x0 : x1, maxy = y0 > y1 ? y0 : y1;
    for (;;) {
        put_px_clip(rp, x0, y0, argb);
        if (x0 == x1 && y0 == y1) break;
        LONG e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
    gfx_invalidate_rect(minx, miny, maxx - minx + 1, maxy - miny + 1);
}

void Draw(struct RastPort *rp, LONG x, LONG y) {
    if (!rp) return;
    gfx_draw_line_argb(rp, rp->cp_x, rp->cp_y, x, y, active_fg(rp));
    rp->cp_x = (WORD)x; rp->cp_y = (WORD)y;
}

void gfx_fill_rect_argb(struct RastPort *rp, LONG x, LONG y, LONG w, LONG h, ULONG argb) {
    if (!rp || w <= 0 || h <= 0) return;
    LONG x0 = x + rp->OriginX, y0 = y + rp->OriginY;
    LONG x1 = x0 + w, y1 = y0 + h;
    if (!clip_rect(rp, &x0, &y0, &x1, &y1)) return;
    ULONG stride = rp->BitMap->bm_Stride;
    if (!rp->Layer && !(rp->DrawMode & COMPLEMENT)) {
        for (LONG py = y0; py < y1; py++) {
            ULONG *row = rp->BitMap->bm_ARGB + (ULONG)py * stride;
            for (LONG px = x0; px < x1; px++) row[px] = argb;
        }
    } else if (rp->Layer && !(rp->DrawMode & COMPLEMENT)) {
        for (struct ClipRect *cr = rp->Layer->ClipRect; cr; cr = cr->Next) {
            if (cr->lobs) continue;
            LONG rx0 = cr->bounds.MinX > x0 ? cr->bounds.MinX : x0;
            LONG ry0 = cr->bounds.MinY > y0 ? cr->bounds.MinY : y0;
            LONG rx1 = (cr->bounds.MaxX + 1) < x1 ? (cr->bounds.MaxX + 1) : x1;
            LONG ry1 = (cr->bounds.MaxY + 1) < y1 ? (cr->bounds.MaxY + 1) : y1;
            if (rx1 <= rx0 || ry1 <= ry0) continue;
            for (LONG py = ry0; py < ry1; py++) {
                ULONG *row = rp->BitMap->bm_ARGB + (ULONG)py * stride;
                for (LONG px = rx0; px < rx1; px++) row[px] = argb;
            }
        }
    } else {
        for (LONG py = y0; py < y1; py++) {
            for (LONG px = x0; px < x1; px++) put_px_clip(rp, px, py, argb);
        }
    }
    gfx_invalidate_rect(x0, y0, x1 - x0, y1 - y0);
}

void RectFill(struct RastPort *rp, LONG xMin, LONG yMin, LONG xMax, LONG yMax) {
    gfx_fill_rect_argb(rp, xMin, yMin, xMax - xMin + 1, yMax - yMin + 1, active_fg(rp));
}

void gfx_draw_bevel(struct RastPort *rp, LONG x, LONG y, LONG w, LONG h, BOOL recessed, ULONG shine, ULONG shadow) {
    if (!rp || w < 2 || h < 2) return;
    ULONG top = recessed ? shadow : shine;
    ULONG bot = recessed ? shine : shadow;
    gfx_fill_rect_argb(rp, x, y, w, 1, top);
    gfx_fill_rect_argb(rp, x, y, 1, h, top);
    gfx_fill_rect_argb(rp, x, y + h - 1, w, 1, bot);
    gfx_fill_rect_argb(rp, x + w - 1, y, 1, h, bot);
}

void gfx_draw_rect_xor(LONG x, LONG y, LONG w, LONG h) {
    struct RastPort rp; InitRastPort(&rp);
    SetDrMd(&rp, COMPLEMENT);
    gfx_draw_line_argb(&rp, x, y, x + w, y, 0xFFFFFFFFU);
    gfx_draw_line_argb(&rp, x, y + h, x + w, y + h, 0xFFFFFFFFU);
    gfx_draw_line_argb(&rp, x, y, x, y + h, 0xFFFFFFFFU);
    gfx_draw_line_argb(&rp, x + w, y, x + w, y + h, 0xFFFFFFFFU);
}

void gfx_draw_pattern_rect(struct RastPort *rp, LONG x, LONG y, LONG w, LONG h, int pattern_id, ULONG c0, ULONG c1) {
    if (!rp || w <= 0 || h <= 0) return;
    if (pattern_id == 0) { gfx_fill_rect_argb(rp, x, y, w, h, c0); return; }
    LONG x0 = x + rp->OriginX, y0 = y + rp->OriginY;
    LONG x1 = x0 + w, y1 = y0 + h;
    if (!clip_rect(rp, &x0, &y0, &x1, &y1)) return;
    ULONG stride = rp->BitMap->bm_Stride;
    if (pattern_id == 1) {
        for (LONG py = y0; py < y1; py++) {
            ULONG *row = rp->BitMap->bm_ARGB + (ULONG)py * stride;
            if ((py & 15) == 0) {
                for (LONG px = x0; px < x1; px++) row[px] = c1;
            } else {
                for (LONG px = x0; px < x1; px++) row[px] = c0;
                LONG first = (x0 + 15) & ~15L;
                for (LONG px = first; px < x1; px += 16) row[px] = c1;
            }
        }
        gfx_invalidate_rect(x0, y0, x1 - x0, y1 - y0);
        return;
    }
    for (LONG py = y0; py < y1; py++) {
        ULONG *row = rp->BitMap->bm_ARGB + (ULONG)py * stride;
        for (LONG px = x0; px < x1; px++) {
            BOOL alt = FALSE;
            if (pattern_id == 2) alt = (((px ^ py) & 1) != 0);                     /* classic dither */
            else if (pattern_id == 3) alt = (((px + py) & 7) == 0 || ((px - py) & 7) == 0); /* linen */
            else if (pattern_id == 4) alt = ((py & 3) == 0);                            /* subtle stripes */
            row[px] = alt ? c1 : c0;
        }
    }
    gfx_invalidate_rect(x0, y0, x1 - x0, y1 - y0);
}

void DrawEllipse(struct RastPort *rp, LONG xc, LONG yc, LONG a, LONG b) {
    if (!rp || a <= 0 || b <= 0) return;
    ULONG col = active_fg(rp);
    LONG ox = xc + rp->OriginX, oy = yc + rp->OriginY;
    /* Integer midpoint ellipse approximation */
    LONG x = 0, y = b;
    int64_t a2 = (int64_t)a * a, b2 = (int64_t)b * b;
    int64_t d1 = b2 - a2 * b + (a2 / 4);
    while (b2 * x <= a2 * y) {
        put_px_clip(rp, ox + x, oy + y, col);
        put_px_clip(rp, ox - x, oy + y, col);
        put_px_clip(rp, ox + x, oy - y, col);
        put_px_clip(rp, ox - x, oy - y, col);
        if (d1 < 0) { d1 += b2 * (2 * x + 3); }
        else { d1 += b2 * (2 * x + 3) + a2 * (-2 * y + 2); y--; }
        x++;
    }
    int64_t d2 = b2 * (x + 1) * (x + 1) + a2 * (y - 1) * (y - 1) - a2 * b2;
    while (y >= 0) {
        put_px_clip(rp, ox + x, oy + y, col);
        put_px_clip(rp, ox - x, oy + y, col);
        put_px_clip(rp, ox + x, oy - y, col);
        put_px_clip(rp, ox - x, oy - y, col);
        if (d2 > 0) { d2 += a2 * (-2 * y + 3); }
        else { d2 += b2 * (2 * x + 2) + a2 * (-2 * y + 3); x++; }
        y--;
    }
    gfx_invalidate_rect(ox - a, oy - b, a * 2 + 1, b * 2 + 1);
}

void AreaMove(struct RastPort *rp, LONG x, LONG y) {
    if (!rp) return;
    rp->AreaInfo.count = 1;
    rp->AreaInfo.x[0] = rp->AreaInfo.start_x = (WORD)x;
    rp->AreaInfo.y[0] = rp->AreaInfo.start_y = (WORD)y;
}
void AreaDraw(struct RastPort *rp, LONG x, LONG y) {
    if (!rp || rp->AreaInfo.count >= RP_MAX_AREA_PTS) return;
    rp->AreaInfo.x[rp->AreaInfo.count] = (WORD)x;
    rp->AreaInfo.y[rp->AreaInfo.count] = (WORD)y;
    rp->AreaInfo.count++;
}
void AreaEnd(struct RastPort *rp) {
    if (!rp || rp->AreaInfo.count < 3) return;
    int n = rp->AreaInfo.count;
    LONG miny = 9999, maxy = -9999;
    for (int i = 0; i < n; i++) {
        if (rp->AreaInfo.y[i] < miny) miny = rp->AreaInfo.y[i];
        if (rp->AreaInfo.y[i] > maxy) maxy = rp->AreaInfo.y[i];
    }
    ULONG col = active_fg(rp);
    LONG xs[RP_MAX_AREA_PTS];
    for (LONG y = miny; y <= maxy; y++) {
        int nx = 0;
        for (int i = 0, j = n - 1; i < n; j = i++) {
            LONG yi = rp->AreaInfo.y[i], yj = rp->AreaInfo.y[j];
            if ((yi <= y && yj > y) || (yj <= y && yi > y)) {
                xs[nx++] = rp->AreaInfo.x[i] + ((y - yi) * (rp->AreaInfo.x[j] - rp->AreaInfo.x[i])) / (yj - yi);
            }
        }
        for (int a = 1; a < nx; a++) { LONG k = xs[a], b = a - 1; while (b >= 0 && xs[b] > k) { xs[b+1] = xs[b]; b--; } xs[b+1] = k; }
        for (int a = 0; a + 1 < nx; a += 2) {
            gfx_fill_rect_argb(rp, xs[a], y, xs[a + 1] - xs[a] + 1, 1, col);
        }
    }
    rp->AreaInfo.count = 0;
}

void BltBitMap(const struct BitMap *src, LONG xs, LONG ys, struct BitMap *dst, LONG xd, LONG yd, LONG w, LONG h, ULONG mt) {
    (void)mt;
    if (!src || !dst || !src->bm_ARGB || !dst->bm_ARGB || w <= 0 || h <= 0) return;
    for (LONG r = 0; r < h; r++) {
        LONG sy = ys + r, dy = yd + r;
        if (sy < 0 || dy < 0 || sy >= (LONG)src->bm_Height || dy >= (LONG)dst->bm_Height) continue;
        for (LONG c = 0; c < w; c++) {
            LONG sx = xs + c, dx = xd + c;
            if (sx < 0 || dx < 0 || sx >= (LONG)src->bm_Width || dx >= (LONG)dst->bm_Width) continue;
            dst->bm_ARGB[(ULONG)dy * dst->bm_Stride + (ULONG)dx] = src->bm_ARGB[(ULONG)sy * src->bm_Stride + (ULONG)sx];
        }
    }
}

void BltBitMapRastPort(const struct BitMap *src, LONG xs, LONG ys, struct RastPort *rp, LONG xd, LONG yd, LONG w, LONG h, ULONG mt) {
    (void)mt;
    if (!src || !rp || !src->bm_ARGB || !rp->BitMap || !rp->BitMap->bm_ARGB) return;
    xd += rp->OriginX; yd += rp->OriginY;
    for (LONG r = 0; r < h; r++) {
        LONG sy = ys + r, dy = yd + r;
        if (sy < 0 || sy >= (LONG)src->bm_Height) continue;
        for (LONG c = 0; c < w; c++) {
            LONG sx = xs + c, dx = xd + c;
            if (sx < 0 || sx >= (LONG)src->bm_Width) continue;
            put_px_clip(rp, dx, dy, src->bm_ARGB[(ULONG)sy * src->bm_Stride + (ULONG)sx]);
        }
    }
    gfx_invalidate_rect(xd, yd, w, h);
}

void ClipBlit(struct RastPort *srcRP, LONG xs, LONG ys, struct RastPort *dstRP, LONG xd, LONG yd, LONG w, LONG h, ULONG mt) {
    if (!srcRP || !dstRP) return;
    BltBitMapRastPort(srcRP->BitMap, xs + srcRP->OriginX, ys + srcRP->OriginY, dstRP, xd, yd, w, h, mt);
}

void gfx_blit_argb_alpha(struct RastPort *rp, LONG x, LONG y, LONG w, LONG h, const ULONG *src, LONG src_stride) {
    if (!rp || !src || !rp->BitMap || !rp->BitMap->bm_ARGB || w <= 0 || h <= 0) return;
    if (!src_stride) src_stride = w;
    LONG ox = x + rp->OriginX, oy = y + rp->OriginY;
    for (LONG r = 0; r < h; r++) {
        LONG dy = oy + r;
        if (dy < 0 || dy >= (LONG)rp->BitMap->bm_Height) continue;
        if (rp->HasClip && (dy < rp->ClipBounds.MinY || dy > rp->ClipBounds.MaxY)) continue;
        const ULONG *srow = src + (ULONG)r * (ULONG)src_stride;
        ULONG *drow = rp->BitMap->bm_ARGB + (ULONG)dy * rp->BitMap->bm_Stride;
        for (LONG c = 0; c < w; c++) {
            LONG dx = ox + c;
            if (dx < 0 || dx >= (LONG)rp->BitMap->bm_Width) continue;
            if (rp->HasClip && (dx < rp->ClipBounds.MinX || dx > rp->ClipBounds.MaxX)) continue;
            if (rp->Layer && !Layer_PointVisible(rp->Layer, dx, dy)) continue;
            ULONG px = srow[c];
            UBYTE a = (UBYTE)(px >> 24);
            if (a == 0) continue;
            drow[dx] = blend_argb(drow[dx], px, a);
        }
    }
    gfx_invalidate_rect(ox, oy, w, h);
}

void gfx_blit_argb_scaled(struct RastPort *rp, LONG dx, LONG dy, LONG dw, LONG dh, const ULONG *src, LONG sw, LONG sh) {
    if (!rp || !src || !rp->BitMap || !rp->BitMap->bm_ARGB || dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0) return;
    LONG ox = dx + rp->OriginX, oy = dy + rp->OriginY;
    LONG bm_w = (LONG)rp->BitMap->bm_Width, bm_h = (LONG)rp->BitMap->bm_Height;
    ULONG stride = rp->BitMap->bm_Stride;
    for (LONG r = 0; r < dh; r++) {
        LONG py = oy + r;
        if (py < 0 || py >= bm_h) continue;
        if (rp->HasClip && (py < rp->ClipBounds.MinY || py > rp->ClipBounds.MaxY)) continue;
        LONG sy = (LONG)(((int64_t)r * sh) / dh);
        if (sy < 0) sy = 0;
        if (sy >= sh) sy = sh - 1;
        const ULONG *srow = src + (ULONG)sy * (ULONG)sw;
        ULONG *drow = rp->BitMap->bm_ARGB + (ULONG)py * stride;
        for (LONG c = 0; c < dw; c++) {
            LONG px = ox + c;
            if (px < 0 || px >= bm_w) continue;
            if (rp->HasClip && (px < rp->ClipBounds.MinX || px > rp->ClipBounds.MaxX)) continue;
            if (rp->Layer && !Layer_PointVisible(rp->Layer, px, py)) continue;
            LONG sx = (LONG)(((int64_t)c * sw) / dw);
            if (sx < 0) sx = 0;
            if (sx >= sw) sx = sw - 1;
            drow[px] = srow[sx] | 0xFF000000U;
        }
    }
    gfx_invalidate_rect(ox, oy, dw, dh);
}

void ScrollRaster(struct RastPort *rp, LONG dx, LONG dy, LONG xMin, LONG yMin, LONG xMax, LONG yMax) {
    if (!rp || !rp->BitMap || !rp->BitMap->bm_ARGB) return;
    LONG x0 = xMin + rp->OriginX, y0 = yMin + rp->OriginY;
    LONG x1 = xMax + rp->OriginX + 1, y1 = yMax + rp->OriginY + 1;
    if (!clip_rect(rp, &x0, &y0, &x1, &y1)) return;
    LONG w = x1 - x0, h = y1 - y0;
    ULONG stride = rp->BitMap->bm_Stride;
    ULONG bg = gfx_pen_to_argb(rp, rp->BgPen);
    if (dy > 0) {
        for (LONG y = y0; y < y1 - dy; y++) {
            wb_memmove(rp->BitMap->bm_ARGB + (ULONG)y * stride + (ULONG)x0,
                       rp->BitMap->bm_ARGB + (ULONG)(y + dy) * stride + (ULONG)x0, (size_t)w * 4U);
        }
        gfx_fill_rect_argb(rp, xMin, yMax - dy + 1, w, dy, bg);
    } else if (dy < 0) {
        LONG sdy = -dy;
        for (LONG y = y1 - 1; y >= y0 + sdy; y--) {
            wb_memmove(rp->BitMap->bm_ARGB + (ULONG)y * stride + (ULONG)x0,
                       rp->BitMap->bm_ARGB + (ULONG)(y - sdy) * stride + (ULONG)x0, (size_t)w * 4U);
        }
        gfx_fill_rect_argb(rp, xMin, yMin, w, sdy, bg);
    }
    (void)dx;
    gfx_invalidate_rect(x0, y0, w, h);
}

/* Unified Text Rendering across ALL 4 Font Engines! */
static struct TextFont *g_fallback_font = NULL;
static struct TextFont *get_rp_font(struct RastPort *rp) {
    if (rp && rp->Font) return rp->Font;
    if (!g_fallback_font) g_fallback_font = font_builtin_topaz(8);
    return g_fallback_font;
}

ULONG gfx_decode_utf8_or_latin1(const char *str, int len, int *idx) {
    int i = *idx;
    if (i >= len) return 0;
    UBYTE b0 = (UBYTE)str[i];
    if (b0 < 0x80U) { *idx = i + 1; return (ULONG)b0; }
    if ((b0 & 0xE0U) == 0xC0U && i + 1 < len) {
        UBYTE b1 = (UBYTE)str[i + 1];
        if ((b1 & 0xC0U) == 0x80U) {
            ULONG cp = (((ULONG)(b0 & 0x1FU)) << 6) | (ULONG)(b1 & 0x3FU);
            if (cp >= 0x80U) { *idx = i + 2; return cp; }
        }
    } else if ((b0 & 0xF0U) == 0xE0U && i + 2 < len) {
        UBYTE b1 = (UBYTE)str[i + 1], b2 = (UBYTE)str[i + 2];
        if ((b1 & 0xC0U) == 0x80U && (b2 & 0xC0U) == 0x80U) {
            ULONG cp = (((ULONG)(b0 & 0x0FU)) << 12) | (((ULONG)(b1 & 0x3FU)) << 6) | (ULONG)(b2 & 0x3FU);
            if (cp >= 0x800U && (cp < 0xD800U || cp > 0xDFFFU)) { *idx = i + 3; return cp; }
        }
    } else if ((b0 & 0xF8U) == 0xF0U && i + 3 < len) {
        UBYTE b1 = (UBYTE)str[i + 1], b2 = (UBYTE)str[i + 2], b3 = (UBYTE)str[i + 3];
        if ((b1 & 0xC0U) == 0x80U && (b2 & 0xC0U) == 0x80U && (b3 & 0xC0U) == 0x80U) {
            ULONG cp = (((ULONG)(b0 & 0x07U)) << 18) | (((ULONG)(b1 & 0x3FU)) << 12) |
                       (((ULONG)(b2 & 0x3FU)) << 6)  | (ULONG)(b3 & 0x3FU);
            if (cp >= 0x10000U && cp <= 0x10FFFFU) { *idx = i + 4; return cp; }
        }
    }
    *idx = i + 1;
    return (ULONG)b0;
}

static void gfx_draw_text_mode(struct RastPort *rp, LONG x, LONG y, const char *str, int count,
                               ULONG fg_argb, ULONG bg_argb, ULONG draw_mode) {
    if (!rp || !str || !rp->BitMap || !rp->BitMap->bm_ARGB) return;
    if (count < 0) count = (int)wb_strlen(str);
    if (count == 0) return;
    struct TextFont *tf = get_rp_font(rp);
    if (!tf || !tf->tf_RenderGlyph) return;
    BOOL draw_bg = (draw_mode & JAM2) != 0;
    BOOL inv = (draw_mode & INVERSVID) != 0;
    BOOL comp = (draw_mode & COMPLEMENT) != 0;
    if (inv && draw_bg) {
        ULONG tmp = fg_argb; fg_argb = bg_argb; bg_argb = tmp;
    }
    UBYTE style = (UBYTE)(tf->tf_Style | rp->AlgoStyle);
    LONG pen_x = x + rp->OriginX;
    LONG baseline_y = y + rp->OriginY;
    LONG start_x = pen_x;
    ULONG prev_cp = 0;
    for (int i = 0; i < count && str[i]; ) {
        ULONG cp = gfx_decode_utf8_or_latin1(str, count, &i);
        if (prev_cp && tf->tf_KernPair) pen_x += tf->tf_KernPair(tf, prev_cp, cp);
        const wb_glyph_t *g = tf->tf_RenderGlyph(tf, cp, style);
        if (!g) { pen_x += tf->tf_XSize ? tf->tf_XSize : 8; continue; }
        if (draw_bg) {
            LONG by0 = baseline_y - (LONG)tf->tf_Baseline;
            LONG by1 = by0 + (LONG)tf->tf_YSize;
            for (LONG ry = by0; ry < by1; ry++) {
                if (ry < 0 || ry >= (LONG)rp->BitMap->bm_Height) continue;
                if (rp->HasClip && (ry < rp->ClipBounds.MinY || ry > rp->ClipBounds.MaxY)) continue;
                for (LONG rx = pen_x; rx < pen_x + g->advance_x; rx++) {
                    if (rx < 0 || rx >= (LONG)rp->BitMap->bm_Width) continue;
                    if (rp->HasClip && (rx < rp->ClipBounds.MinX || rx > rp->ClipBounds.MaxX)) continue;
                    if (rp->Layer && !Layer_PointVisible(rp->Layer, rx, ry)) continue;
                    rp->BitMap->bm_ARGB[(ULONG)ry * rp->BitMap->bm_Stride + (ULONG)rx] = bg_argb;
                }
            }
        }
        if (g->alpha && g->width > 0 && g->height > 0) {
            LONG gx0 = pen_x + g->left;
            LONG gy0 = baseline_y - g->top;
            for (UWORD r = 0; r < g->height; r++) {
                LONG dy = gy0 + r;
                if (dy < 0 || dy >= (LONG)rp->BitMap->bm_Height) continue;
                if (rp->HasClip && (dy < rp->ClipBounds.MinY || dy > rp->ClipBounds.MaxY)) continue;
                ULONG *drow = rp->BitMap->bm_ARGB + (ULONG)dy * rp->BitMap->bm_Stride;
                const UBYTE *arow = g->alpha + (ULONG)r * g->width;
                for (UWORD c = 0; c < g->width; c++) {
                    UBYTE a = arow[c];
                    if (a == 0) continue;
                    LONG dx = gx0 + c;
                    if (dx < 0 || dx >= (LONG)rp->BitMap->bm_Width) continue;
                    if (rp->HasClip && (dx < rp->ClipBounds.MinX || dx > rp->ClipBounds.MaxX)) continue;
                    if (rp->Layer && !Layer_PointVisible(rp->Layer, dx, dy)) continue;
                    if (comp) {
                        if (a >= 128) drow[dx] ^= 0x00FFFFFFU;
                    } else {
                        drow[dx] = blend_argb(drow[dx], fg_argb, a);
                    }
                }
            }
        }
        pen_x += g->advance_x;
        prev_cp = cp;
    }
    if ((style & FSF_UNDERLINED) && pen_x > start_x && !comp) {
        gfx_fill_rect_argb(rp, start_x - rp->OriginX, y + 1, pen_x - start_x, 1, fg_argb);
    }
    gfx_invalidate_rect(start_x - 2, baseline_y - (LONG)tf->tf_Baseline - 2,
                        (pen_x - start_x) + 4, (LONG)tf->tf_YSize + 6);
}

void gfx_draw_text_argb(struct RastPort *rp, LONG x, LONG y, const char *str, int count,
                        ULONG fg_argb, ULONG bg_argb, BOOL draw_bg) {
    gfx_draw_text_mode(rp, x, y, str, count, fg_argb, bg_argb, draw_bg ? JAM2 : JAM1);
}

void GfxText(struct RastPort *rp, const char *str, ULONG count) {
    if (!rp || !str) return;
    ULONG fg = active_fg(rp);
    ULONG bg = gfx_pen_to_argb(rp, rp->BgPen);
    gfx_draw_text_mode(rp, rp->cp_x, rp->cp_y, str, (int)count, fg, bg, rp->DrawMode);
    rp->cp_x = (WORD)(rp->cp_x + TextLength(rp, str, count));
}

WORD TextLength(struct RastPort *rp, const char *str, ULONG count) {
    if (!str) return 0;
    struct TextFont *tf = get_rp_font(rp);
    if (!tf || !tf->tf_RenderGlyph) return (WORD)(count * 8);
    UBYTE style = (UBYTE)(tf->tf_Style | (rp ? rp->AlgoStyle : 0));
    LONG width = 0;
    ULONG prev = 0;
    int len = (int)count;
    for (int i = 0; i < len && str[i]; ) {
        ULONG cp = gfx_decode_utf8_or_latin1(str, len, &i);
        if (prev && tf->tf_KernPair) width += tf->tf_KernPair(tf, prev, cp);
        const wb_glyph_t *g = tf->tf_RenderGlyph(tf, cp, style);
        width += g ? g->advance_x : (tf->tf_XSize ? tf->tf_XSize : 8);
        prev = cp;
    }
    return (WORD)width;
}

void TextExtent(struct RastPort *rp, const char *str, ULONG count, struct TextExtent *te) {
    if (!te) return;
    wb_memset(te, 0, sizeof(*te));
    struct TextFont *tf = get_rp_font(rp);
    WORD w = TextLength(rp, str, count);
    UWORD h = tf ? tf->tf_YSize : 8;
    UWORD bl = tf ? tf->tf_Baseline : 6;
    te->te_Width = (UWORD)(w > 0 ? w : 0);
    te->te_Height = h;
    te->te_Extent.MinX = 0;
    te->te_Extent.MinY = (WORD)(-(WORD)bl);
    te->te_Extent.MaxX = w;
    te->te_Extent.MaxY = (WORD)(h - bl);
}

void FontExtent(const struct TextFont *tf, struct TextExtent *te) {
    if (!te) return;
    wb_memset(te, 0, sizeof(*te));
    if (!tf) return;
    te->te_Width = tf->tf_XSize;
    te->te_Height = tf->tf_YSize;
    te->te_Extent.MinX = 0;
    te->te_Extent.MinY = (WORD)(-(WORD)tf->tf_Baseline);
    te->te_Extent.MaxX = (WORD)(tf->tf_XSize ? (WORD)(tf->tf_XSize - 1) : 0);
    te->te_Extent.MaxY = (WORD)((WORD)tf->tf_YSize - (WORD)tf->tf_Baseline - 1);
}

ULONG TextFit(struct RastPort *rp, const char *str, ULONG strLen, struct TextExtent *te,
              const struct TextExtent *constrainingExtent, LONG strDirection,
              ULONG constrainingBitWidth, ULONG constrainingBitHeight) {
    if (te) wb_memset(te, 0, sizeof(*te));
    if (!str || strLen == 0) return 0;
    struct TextFont *tf = get_rp_font(rp);
    if (!tf || !tf->tf_RenderGlyph) return 0;
    UWORD h = tf->tf_YSize;
    UWORD bl = tf->tf_Baseline;
    ULONG max_w = constrainingBitWidth;
    ULONG max_h = constrainingBitHeight;
    if (constrainingExtent) {
        if (constrainingExtent->te_Width > 0 && constrainingExtent->te_Width < max_w)
            max_w = constrainingExtent->te_Width;
        if (constrainingExtent->te_Height > 0 && constrainingExtent->te_Height < max_h)
            max_h = constrainingExtent->te_Height;
    }
    if (max_h > 0 && h > max_h) return 0;
    UBYTE style = (UBYTE)(tf->tf_Style | (rp ? rp->AlgoStyle : 0));
    LONG width = 0;
    ULONG prev = 0;
    int fit_bytes = 0;
    int len = (int)strLen;
    (void)strDirection;
    for (int i = 0; i < len && str[i]; ) {
        int next_i = i;
        ULONG cp = gfx_decode_utf8_or_latin1(str, len, &next_i);
        LONG step = 0;
        if (prev && tf->tf_KernPair) step += tf->tf_KernPair(tf, prev, cp);
        const wb_glyph_t *g = tf->tf_RenderGlyph(tf, cp, style);
        step += g ? g->advance_x : (tf->tf_XSize ? tf->tf_XSize : 8);
        if (width + step > (LONG)max_w) break;
        width += step;
        prev = cp;
        fit_bytes = next_i;
        i = next_i;
    }
    if (te) {
        te->te_Width = (UWORD)(width > 0 ? width : 0);
        te->te_Height = h;
        te->te_Extent.MinX = 0;
        te->te_Extent.MinY = (WORD)(-(WORD)bl);
        te->te_Extent.MaxX = (WORD)(width > 0 ? width : 0);
        te->te_Extent.MaxY = (WORD)(h - bl);
    }
    return (ULONG)fit_bytes;
}

/* ==================== layers.library v40.1 ==================== */
struct Layer_Info *NewLayerInfo(void) {
    struct Layer_Info *li = (struct Layer_Info *)wb_zalloc(sizeof(struct Layer_Info));
    if (li) { li->ScreenW = (WORD)g_scr_w; li->ScreenH = (WORD)g_scr_h; }
    return li;
}
void DisposeLayerInfo(struct Layer_Info *li) {
    if (!li) return;
    while (li->top_layer) DeleteLayer(0, li->top_layer);
    wb_free(li);
}

static void free_cliprects(struct ClipRect *cr) {
    while (cr) { struct ClipRect *nx = cr->Next; wb_free(cr); cr = nx; }
}

static struct ClipRect *alloc_cr(LONG x0, LONG y0, LONG x1, LONG y1, struct Layer *obscured_by) {
    struct ClipRect *cr = (struct ClipRect *)wb_zalloc(sizeof(struct ClipRect));
    if (!cr) return NULL;
    cr->bounds.MinX = (WORD)x0; cr->bounds.MinY = (WORD)y0;
    cr->bounds.MaxX = (WORD)x1; cr->bounds.MaxY = (WORD)y1;
    cr->lobs = obscured_by;
    return cr;
}

static BOOL rects_overlap(const struct Rectangle *a, const struct Rectangle *b) {
    return !(a->MaxX < b->MinX || a->MinX > b->MaxX || a->MaxY < b->MinY || a->MinY > b->MaxY);
}

/* Recompute non-overlapping visible ClipRects for every layer in z-order (front->back) */
void Layer_RebuildClipRects(struct Layer_Info *li) {
    if (!li) return;
    for (struct Layer *l = li->top_layer; l; l = l->back) {
        free_cliprects(l->ClipRect);
        l->ClipRect = NULL;
        if (l->Flags & LAYERHIDDEN) continue;
        l->ClipRect = alloc_cr(l->bounds.MinX, l->bounds.MinY, l->bounds.MaxX, l->bounds.MaxY, NULL);
        /* Subtract every visible layer strictly in front of l */
        for (struct Layer *f = li->top_layer; f && f != l; f = f->back) {
            if (f->Flags & LAYERHIDDEN) continue;
            struct ClipRect *out_head = NULL;
            struct ClipRect *cur = l->ClipRect;
            while (cur) {
                struct ClipRect *nx = cur->Next;
                if (cur->lobs || !rects_overlap(&cur->bounds, &f->bounds)) {
                    cur->Next = out_head; out_head = cur;
                } else {
                    struct Rectangle r = cur->bounds;
                    struct Rectangle s = f->bounds;
                    wb_free(cur);
                    /* Top band */
                    if (s.MinY > r.MinY) {
                        struct ClipRect *c = alloc_cr(r.MinX, r.MinY, r.MaxX, s.MinY - 1, NULL);
                        c->Next = out_head; out_head = c;
                    }
                    /* Bottom band */
                    if (s.MaxY < r.MaxY) {
                        struct ClipRect *c = alloc_cr(r.MinX, s.MaxY + 1, r.MaxX, r.MaxY, NULL);
                        c->Next = out_head; out_head = c;
                    }
                    LONG my0 = s.MinY > r.MinY ? s.MinY : r.MinY;
                    LONG my1 = s.MaxY < r.MaxY ? s.MaxY : r.MaxY;
                    /* Left band */
                    if (s.MinX > r.MinX) {
                        struct ClipRect *c = alloc_cr(r.MinX, my0, s.MinX - 1, my1, NULL);
                        c->Next = out_head; out_head = c;
                    }
                    /* Right band */
                    if (s.MaxX < r.MaxX) {
                        struct ClipRect *c = alloc_cr(s.MaxX + 1, my0, r.MaxX, my1, NULL);
                        c->Next = out_head; out_head = c;
                    }
                }
                cur = nx;
            }
            l->ClipRect = out_head;
        }
    }
}

BOOL Layer_PointVisible(const struct Layer *layer, LONG x, LONG y) {
    if (!layer) return TRUE;
    if (x < layer->bounds.MinX || x > layer->bounds.MaxX || y < layer->bounds.MinY || y > layer->bounds.MaxY) return FALSE;
    for (struct ClipRect *cr = layer->ClipRect; cr; cr = cr->Next) {
        if (!cr->lobs && x >= cr->bounds.MinX && x <= cr->bounds.MaxX &&
            y >= cr->bounds.MinY && y <= cr->bounds.MaxY) return TRUE;
    }
    return FALSE;
}

static struct Layer *create_layer_common(struct Layer_Info *li, struct BitMap *bm, LONG x0, LONG y0, LONG x1, LONG y1, LONG flags, BOOL upfront) {
    if (!li) return NULL;
    struct Layer *l = (struct Layer *)wb_zalloc(sizeof(struct Layer));
    if (!l) return NULL;
    l->bounds.MinX = (WORD)x0; l->bounds.MinY = (WORD)y0;
    l->bounds.MaxX = (WORD)x1; l->bounds.MaxY = (WORD)y1;
    l->Flags = (UWORD)flags;
    l->LayerInfo = li;
    l->rp = (struct RastPort *)wb_zalloc(sizeof(struct RastPort));
    InitRastPort(l->rp);
    l->rp->BitMap = bm ? bm : gfx_get_screen_bm();
    l->rp->Layer = l;

    if (upfront || !li->top_layer) {
        l->front = NULL;
        l->back = li->top_layer;
        if (li->top_layer) li->top_layer->front = l;
        li->top_layer = l;
    } else {
        struct Layer *tail = li->top_layer;
        while (tail->back) tail = tail->back;
        tail->back = l;
        l->front = tail;
    }
    Layer_RebuildClipRects(li);
    return l;
}

struct Layer *CreateUpfrontLayer(struct Layer_Info *li, struct BitMap *bm, LONG x0, LONG y0, LONG x1, LONG y1, LONG flags, struct BitMap *bm2) {
    (void)bm2;
    return create_layer_common(li, bm, x0, y0, x1, y1, flags, TRUE);
}
struct Layer *CreateBehindLayer(struct Layer_Info *li, struct BitMap *bm, LONG x0, LONG y0, LONG x1, LONG y1, LONG flags, struct BitMap *bm2) {
    (void)bm2;
    return create_layer_common(li, bm, x0, y0, x1, y1, flags, FALSE);
}
BOOL DeleteLayer(LONG dummy, struct Layer *l) {
    (void)dummy;
    if (!l) return FALSE;
    struct Layer_Info *li = l->LayerInfo;
    if (l->front) l->front->back = l->back;
    else if (li) li->top_layer = l->back;
    if (l->back) l->back->front = l->front;
    free_cliprects(l->ClipRect);
    if (l->rp) wb_free(l->rp);
    wb_free(l);
    if (li) Layer_RebuildClipRects(li);
    return TRUE;
}
BOOL UpfrontLayer(LONG dummy, struct Layer *l) {
    (void)dummy;
    if (!l || !l->LayerInfo || l == l->LayerInfo->top_layer) return TRUE;
    struct Layer_Info *li = l->LayerInfo;
    if (l->front) l->front->back = l->back;
    if (l->back) l->back->front = l->front;
    l->front = NULL;
    l->back = li->top_layer;
    if (li->top_layer) li->top_layer->front = l;
    li->top_layer = l;
    Layer_RebuildClipRects(li);
    return TRUE;
}
BOOL BehindLayer(LONG dummy, struct Layer *l) {
    (void)dummy;
    if (!l || !l->LayerInfo || !l->back) return TRUE;
    struct Layer_Info *li = l->LayerInfo;
    if (l->front) l->front->back = l->back;
    else li->top_layer = l->back;
    l->back->front = l->front;
    struct Layer *tail = li->top_layer;
    while (tail->back) tail = tail->back;
    tail->back = l; l->front = tail; l->back = NULL;
    Layer_RebuildClipRects(li);
    return TRUE;
}
BOOL MoveLayer(LONG dummy, struct Layer *l, LONG dx, LONG dy) {
    (void)dummy; if (!l) return FALSE;
    l->bounds.MinX = (WORD)(l->bounds.MinX + dx); l->bounds.MaxX = (WORD)(l->bounds.MaxX + dx);
    l->bounds.MinY = (WORD)(l->bounds.MinY + dy); l->bounds.MaxY = (WORD)(l->bounds.MaxY + dy);
    Layer_RebuildClipRects(l->LayerInfo);
    return TRUE;
}
BOOL SizeLayer(LONG dummy, struct Layer *l, LONG dx, LONG dy) {
    (void)dummy; if (!l) return FALSE;
    l->bounds.MaxX = (WORD)(l->bounds.MaxX + dx);
    l->bounds.MaxY = (WORD)(l->bounds.MaxY + dy);
    Layer_RebuildClipRects(l->LayerInfo);
    return TRUE;
}
BOOL MoveSizeLayer(struct Layer *l, LONG dx, LONG dy, LONG dw, LONG dh) {
    if (!l) return FALSE;
    l->bounds.MinX = (WORD)(l->bounds.MinX + dx);
    l->bounds.MinY = (WORD)(l->bounds.MinY + dy);
    l->bounds.MaxX = (WORD)(l->bounds.MaxX + dx + dw);
    l->bounds.MaxY = (WORD)(l->bounds.MaxY + dy + dh);
    Layer_RebuildClipRects(l->LayerInfo);
    return TRUE;
}
struct Layer *WhichLayer(struct Layer_Info *li, LONG x, LONG y) {
    if (!li) return NULL;
    for (struct Layer *l = li->top_layer; l; l = l->back) {
        if (l->Flags & LAYERHIDDEN) continue;
        if (x >= l->bounds.MinX && x <= l->bounds.MaxX && y >= l->bounds.MinY && y <= l->bounds.MaxY) return l;
    }
    return NULL;
}
void LockLayer(LONG d, struct Layer *l) { (void)d; if (l) l->Locked = TRUE; }
void UnlockLayer(struct Layer *l) { if (l) l->Locked = FALSE; }
void LockLayers(struct Layer_Info *li) { (void)li; }
void UnlockLayers(struct Layer_Info *li) { (void)li; }
BOOL BeginUpdate(struct Layer *l) { if (l) l->Flags |= LAYERUPDATING; return TRUE; }
void EndUpdate(struct Layer *l, BOOL flag) { (void)flag; if (l) l->Flags &= ~LAYERUPDATING; }
struct Region *InstallClipRegion(struct Layer *l, struct Region *r) {
    if (!l) return NULL;
    struct Region *old = l->ClipRegion;
    l->ClipRegion = r;
    return old;
}

ULONG GetBitMapAttr(const struct BitMap *bm, ULONG attrnum) {
    if (!bm) return 0;
    switch (attrnum) {
        case 0: return bm->bm_Height ? bm->bm_Height : (ULONG)bm->Rows; /* BMA_HEIGHT */
        case 4: return bm->bm_Width ? bm->bm_Width : (ULONG)(bm->BytesPerRow * 8U); /* BMA_WIDTH */
        case 8: return (ULONG)bm->Depth; /* BMA_DEPTH */
        case 12: return (ULONG)bm->Flags; /* BMA_FLAGS */
        default: return 0;
    }
}

void InitBitMap(struct BitMap *bm, LONG depth, LONG width, LONG height) {
    if (!bm) return;
    wb_memset(bm, 0, sizeof(*bm));
    bm->BytesPerRow = (UWORD)((width + 15) / 16 * 2);
    bm->Rows = (UWORD)height;
    bm->Depth = (UBYTE)depth;
    bm->bm_Width = (ULONG)width;
    bm->bm_Height = (ULONG)height;
}

void SetRGB4(struct ViewPort *vp, LONG n, ULONG r, ULONG g, ULONG b) {
    SetRGB32(vp, (ULONG)n, (r & 0xFU) * 0x11111111U, (g & 0xFU) * 0x11111111U, (b & 0xFU) * 0x11111111U);
}

LONG GetRGB4(const struct ColorMap *cm, LONG entry) {
    if (!cm || entry < 0 || entry >= cm->Count) return -1;
    ULONG c = cm->ColorTable[entry];
    return (LONG)((((c >> 20) & 0xFU) << 8) | (((c >> 12) & 0xFU) << 4) | ((c >> 4) & 0xFU));
}

void LoadRGB4(struct ViewPort *vp, const UWORD *colors, LONG count) {
    if (!vp || !colors) return;
    for (LONG i = 0; i < count; i++) {
        UWORD c = colors[i];
        SetRGB4(vp, i, (c >> 8) & 0xFU, (c >> 4) & 0xFU, c & 0xFU);
    }
}

void WriteChunkyPixels(struct RastPort *rp, ULONG xstart, ULONG ystart, ULONG xstop, ULONG ystop,
                       const UBYTE *array, LONG bytesperrow) {
    if (!rp || !rp->BitMap || !rp->BitMap->bm_ARGB || !array || bytesperrow <= 0) return;
    struct ColorMap *cm = g_global_cm;
    for (ULONG y = ystart; y <= ystop && y < rp->BitMap->bm_Height; y++) {
        const UBYTE *row = array + (y - ystart) * (ULONG)bytesperrow;
        for (ULONG x = xstart; x <= xstop && x < rp->BitMap->bm_Width; x++) {
            UBYTE pen = row[x - xstart];
            ULONG col = (cm && pen < cm->Count) ? cm->ColorTable[pen] : g_preset_os31[pen & 7U];
            rp->BitMap->bm_ARGB[y * rp->BitMap->bm_Stride + x] = col;
        }
    }
}

ULONG BestModeIDA(const struct TagItem *tags) {
    (void)tags;
    return 0x00021000U; /* RTG 1024x768 default mode ID */
}

void LockLayerInfo(struct Layer_Info *li)   { (void)li; }
void UnlockLayerInfo(struct Layer_Info *li) { (void)li; }

