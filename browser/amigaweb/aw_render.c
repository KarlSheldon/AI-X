#define _POSIX_C_SOURCE 200809L
#include "aw_common.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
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

static FT_Library g_ft = NULL;
static FT_Face    g_face_sans = NULL;
static FT_Face    g_face_mono = NULL;

int aw_render_init(void) {
    if (FT_Init_FreeType(&g_ft) == 0) {
        if (FT_New_Face(g_ft, "/sys/Fonts/_TrueType/DejaVuSans.ttf", 0, &g_face_sans) != 0) {
            (void)FT_New_Face(g_ft, "/sys/Fonts/_TrueType/LiberationSans-Regular.ttf", 0, &g_face_sans);
        }
        if (FT_New_Face(g_ft, "/sys/Fonts/_TrueType/DejaVuSansMono.ttf", 0, &g_face_mono) != 0) {
            g_face_mono = g_face_sans;
        }
    }
    return 0;
}

void aw_render_shutdown(void) {
    if (g_face_mono && g_face_mono != g_face_sans) FT_Done_Face(g_face_mono);
    if (g_face_sans) FT_Done_Face(g_face_sans);
    g_face_mono = g_face_sans = NULL;
    if (g_ft) { FT_Done_FreeType(g_ft); g_ft = NULL; }
}

static inline void aw_put_px(uint32_t *fb, int fw, int fh, int x, int y, uint32_t c) {
    if (x < 0 || y < 0 || x >= fw || y >= fh) return;
    uint32_t a = (c >> 24) & 0xFFU;
    if (a == 255) { fb[y * fw + x] = c; return; }
    if (a == 0) return;
    uint32_t dst = fb[y * fw + x];
    uint32_t ia = 255U - a;
    uint32_t r = (((c >> 16) & 255U) * a + ((dst >> 16) & 255U) * ia) / 255U;
    uint32_t g = (((c >> 8) & 255U) * a + ((dst >> 8) & 255U) * ia) / 255U;
    uint32_t b = ((c & 255U) * a + (dst & 255U) * ia) / 255U;
    fb[y * fw + x] = 0xFF000000U | (r << 16) | (g << 8) | b;
}

static void aw_fill_rect(uint32_t *fb, int fw, int fh, int x, int y, int w, int h, uint32_t c) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > fw) w = fw - x;
    if (y + h > fh) h = fh - y;
    if (w <= 0 || h <= 0) return;
    for (int j = y; j < y + h; j++) {
        uint32_t *row = fb + j * fw;
        for (int i = x; i < x + w; i++) row[i] = c;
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
    for (int j = 0; j < sh; j++) {
        int py = dy + j;
        if (py < clip_y0 || py >= clip_y1 || py < 0 || py >= fh) continue;
        for (int i = 0; i < sw; i++) {
            int px = dx + i;
            if (px < 0 || px >= fw) continue;
            aw_put_px(fb, fw, fh, px, py, src[j * sw + i]);
        }
    }
}

static int aw_draw_text(uint32_t *fb, int fw, int fh, int x, int y, const char *s,
                        int px_size, uint32_t color, bool mono, int max_w, int clip_y0, int clip_y1) {
    if (!s || !s[0]) return 0;
    FT_Face face = mono ? g_face_mono : g_face_sans;
    if (!face) face = g_face_sans;
    if (!face) {
        /* Fallback block-mark text indicator if no TTF font exists */
        int cx = x;
        for (const char *p = s; *p && (max_w <= 0 || cx - x + 7 <= max_w); p++) {
            if (*p != ' ') {
                aw_fill_rect(fb, fw, fh, cx + 1, y - 6, 4, 6, color);
            }
            cx += 6;
        }
        return cx - x;
    }
    FT_Set_Pixel_Sizes(face, 0, (FT_UInt)(px_size > 8 ? px_size : 12));
    int cx = x;
    for (const char *p = s; *p; p++) {
        if (*p == '\n') break;
        unsigned char ch = (unsigned char)*p;
        if (ch < 32) continue;
        if (max_w > 0 && cx - x + px_size / 2 > max_w) break;
        if (FT_Load_Char(face, ch, FT_LOAD_RENDER) != 0) { cx += px_size / 2; continue; }
        FT_GlyphSlot g = face->glyph;
        int gx = cx + g->bitmap_left;
        int gy = y - g->bitmap_top;
        for (unsigned int r = 0; r < g->bitmap.rows; r++) {
            int py = gy + (int)r;
            if (py < clip_y0 || py >= clip_y1 || py < 0 || py >= fh) continue;
            for (unsigned int c = 0; c < g->bitmap.width; c++) {
                uint8_t a = g->bitmap.buffer[r * (unsigned int)g->bitmap.pitch + c];
                if (a > 8) {
                    uint32_t pix = ((uint32_t)a << 24) | (color & 0x00FFFFFFU);
                    aw_put_px(fb, fw, fh, gx + (int)c, py, pix);
                }
            }
        }
        cx += (int)(g->advance.x >> 6);
    }
    return cx - x;
}

static int aw_draw_text_wrap(uint32_t *fb, int fw, int fh, int x, int y, const char *s,
                             int px_size, uint32_t color, int max_w, int clip_y0, int clip_y1) {
    if (!s || !s[0]) return 0;
    int lh = px_size + 5;
    int cw = (px_size * 55) / 100;
    if (cw < 6) cw = 6;
    int max_chars = max_w / cw;
    if (max_chars < 16) max_chars = 16;
    const char *p = s;
    int row = 0;
    while (*p) {
        size_t rem = strlen(p);
        size_t take = rem < (size_t)max_chars ? rem : (size_t)max_chars;
        if (take < rem) {
            size_t sp = take;
            while (sp > 0 && p[sp] != ' ') sp--;
            if (sp > 0) take = sp;
        }
        char line[256];
        size_t cp = take < sizeof(line) - 1 ? take : sizeof(line) - 1;
        memcpy(line, p, cp);
        line[cp] = 0;
        aw_draw_text(fb, fw, fh, x, y + row * lh + px_size, line, px_size, color, false, max_w, clip_y0, clip_y1);
        p += take;
        while (*p == ' ') p++;
        row++;
        if (row > 24) break;
    }
    return row * lh;
}

/* ==================== Image Decoders (PNG / JPEG / WebP / NanoSVG / DT Fallback) ==================== */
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
    uint8_t *rgba = (uint8_t *)malloc((size_t)w * (size_t)h * 4U);
    png_bytep *rows = (png_bytep *)malloc((size_t)h * sizeof(png_bytep));
    if (!rgba || !rows) { free(rgba); free(rows); png_destroy_read_struct(&png, &info, NULL); return -1; }
    for (png_uint_32 y = 0; y < h; y++) rows[y] = rgba + y * w * 4U;
    png_read_image(png, rows);
    png_destroy_read_struct(&png, &info, NULL);
    free(rows);
    uint32_t *argb = (uint32_t *)malloc((size_t)w * (size_t)h * 4U);
    if (!argb) { free(rgba); return -1; }
    for (size_t i = 0; i < (size_t)w * (size_t)h; i++) {
        argb[i] = aw_argb(rgba[i * 4 + 3], rgba[i * 4], rgba[i * 4 + 1], rgba[i * 4 + 2]);
    }
    free(rgba);
    *out = argb; *ow = (int)w; *oh = (int)h;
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
    *out = argb; *ow = w; *oh = h;
    return 0;
}

static int aw_dec_webp(const uint8_t *d, size_t len, uint32_t **out, int *ow, int *oh) {
    int w = 0, h = 0;
    uint8_t *rgba = WebPDecodeRGBA(d, len, &w, &h);
    if (!rgba || w <= 0 || h <= 0) { if (rgba) WebPFree(rgba); return -1; }
    uint32_t *argb = (uint32_t *)malloc((size_t)w * (size_t)h * 4U);
    if (!argb) { WebPFree(rgba); return -1; }
    for (int i = 0; i < w * h; i++) {
        argb[i] = aw_argb(rgba[i * 4 + 3], rgba[i * 4], rgba[i * 4 + 1], rgba[i * 4 + 2]);
    }
    WebPFree(rgba);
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
    uint8_t *rgba = (uint8_t *)calloc((size_t)w * (size_t)h * 4U, 1);
    uint32_t *argb = (uint32_t *)malloc((size_t)w * (size_t)h * 4U);
    if (!rast || !rgba || !argb) {
        free(rgba); free(argb);
        if (rast) nsvgDeleteRasterizer(rast);
        nsvgDelete(img);
        return -1;
    }
    nsvgRasterize(rast, img, 0, 0, scale, rgba, w, h, w * 4);
    for (int i = 0; i < w * h; i++) {
        argb[i] = aw_argb(rgba[i * 4 + 3], rgba[i * 4], rgba[i * 4 + 1], rgba[i * 4 + 2]);
    }
    free(rgba);
    nsvgDeleteRasterizer(rast);
    nsvgDelete(img);
    *out_argb = argb; *out_w = w; *out_h = h;
    return 0;
}

int aw_decode_image_bytes(const uint8_t *data, size_t len, const char *hint,
                          uint32_t **out_argb, int *out_w, int *out_h) {
    (void)hint;
    if (!data || len < 8) return -1;
    if (memcmp(data, "\x89PNG\r\n\x1a\n", 8) == 0) return aw_dec_png(data, len, out_argb, out_w, out_h);
    if (data[0] == 0xFF && data[1] == 0xD8) return aw_dec_jpeg(data, len, out_argb, out_w, out_h);
    if (len >= 12 && memcmp(data, "RIFF", 4) == 0 && memcmp(data + 8, "WEBP", 4) == 0)
        return aw_dec_webp(data, len, out_argb, out_w, out_h);
    if (strstr((const char *)data, "<svg")) return aw_decode_svg_bytes((const char *)data, out_argb, out_w, out_h);
    /* Fallback to AmigaOS68k DataType bridge for GIF/BMP/ILBM/TGA/QOI */
    const char *tp = "/tmp/aw_dt_img";
    FILE *fp = fopen(tp, "wb");
    if (fp) { fwrite(data, 1, len, fp); fclose(fp); }
    amiga_dt_info_t info;
    uint32_t cap = 640U * 400U * 4U;
    uint32_t *buf = (uint32_t *)malloc(cap);
    if (buf && amiga_dt_decode_argb(tp, &info, buf, cap) == 0 && info.w > 0 && info.h > 0) {
        *out_argb = buf; *out_w = (int)info.w; *out_h = (int)info.h;
        return 0;
    }
    free(buf);
    return -1;
}

const char *aw_hit_test_link(aw_tab_t *tab, int vx, int vy) {
    if (!tab) return NULL;
    int sy = vy + tab->scroll_y;
    for (int i = tab->box_count - 1; i >= 0; i--) {
        aw_layout_box_t *b = &tab->boxes[i];
        if (b->is_link && vx >= b->x && vx < b->x + b->w && sy >= b->y && sy < b->y + b->h) {
            return b->href;
        }
    }
    return NULL;
}

void aw_render_frame(aw_app_t *app) {
    if (!app || !app->fb) return;
    uint32_t *fb = app->fb;
    int W = app->win_w, H = app->win_h;
    aw_tab_t *tab = &app->tabs[app->active_tab];

    /* 1. Chrome Top: Tab Strip */
    aw_fill_rect(fb, W, H, 0, 0, W, AW_TABBAR_H, 0xFF1E222AU);
    int tx = 6;
    int tw = 152;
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
    /* URL Omnibox */
    int ux = 122, uw = W - 122 - 196;
    if (uw < 160) uw = 160;
    aw_fill_rect(fb, W, H, ux, AW_TABBAR_H + 5, uw, 28, 0xFF191C22U);
    aw_draw_rect(fb, W, H, ux, AW_TABBAR_H + 5, uw, 28, 1, app->url_focused ? 0xFF63B3EDU : 0xFF4A5568U);
    const char *badge = tab->is_tls ? "TLS" : (strncasecmp(tab->url, "http://", 7) == 0 ? "HTTP" : "FILE");
    uint32_t bcol = tab->is_tls ? 0xFF2F855AU : 0xFF4A5568U;
    aw_fill_rect(fb, W, H, ux + 4, AW_TABBAR_H + 9, 36, 20, bcol);
    aw_draw_text(fb, W, H, ux + 8, AW_TABBAR_H + 23, badge, 10, 0xFFFFFFFFU, true, 32, AW_TABBAR_H, AW_CHROME_TOP);
    aw_draw_text(fb, W, H, ux + 46, AW_TABBAR_H + 23,
                 app->url_focused ? app->url_edit : tab->url,
                 12, 0xFFE2E8F0U, true, uw - 54, AW_TABBAR_H, AW_CHROME_TOP);

    /* Right Nav buttons: BM, DL, Dev */
    static const char *rb[] = { "BM", "DL", "Dev" };
    for (int i = 0; i < 3; i++) {
        int bx = W - 186 + i * 60;
        bool hi = (i == 2 && app->show_devtools) || (i == 0 && app->show_bookmarks);
        aw_fill_rect(fb, W, H, bx, AW_TABBAR_H + 6, 54, 26, hi ? 0xFF2B6CB0U : 0xFF394150U);
        aw_draw_text(fb, W, H, bx + 12, AW_TABBAR_H + 23, rb[i], 11, 0xFFFFFFFFU, true, 44, AW_TABBAR_H, AW_CHROME_TOP);
    }

    /* 3. Viewport */
    int dt_h = app->show_devtools ? AW_DEVTOOLS_H : 0;
    int sh_h = (app->download_count > 0) ? AW_SHELF_H : 0;
    int vy0 = AW_CHROME_TOP;
    int vy1 = H - dt_h - sh_h;
    aw_fill_rect(fb, W, H, 0, vy0, W, vy1 - vy0, 0xFF101C2EU);

    for (int i = 0; i < tab->box_count; i++) {
        aw_layout_box_t *b = &tab->boxes[i];
        int dy = vy0 + b->y - tab->scroll_y;
        if (dy + b->h < vy0 || dy >= vy1) continue;
        if (b->has_bg) aw_fill_rect(fb, W, H, b->x, dy < vy0 ? vy0 : dy, b->w,
                                    (dy + b->h > vy1 ? vy1 : dy + b->h) - (dy < vy0 ? vy0 : dy), b->bg);
        if (b->has_border) aw_draw_rect(fb, W, H, b->x, dy, b->w, b->h, b->border_w > 0 ? b->border_w : 1, b->border_color);
        if (b->is_image && b->img_idx >= 0 && b->img_idx < tab->image_count) {
            aw_img_cache_t *im = &tab->images[b->img_idx];
            aw_blit_img(fb, W, H, b->x, dy, im->argb, im->w, im->h, vy0, vy1);
        } else if (b->text[0]) {
            aw_draw_text_wrap(fb, W, H, b->x, dy, b->text, b->font_size ? b->font_size : 14, b->fg, b->w, vy0, vy1);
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

    /* 5. Collapsible DevTools Drawer (Console + Network) */
    if (dt_h > 0) {
        int dy = H - dt_h;
        aw_fill_rect(fb, W, H, 0, dy, W, dt_h, 0xFF181B20U);
        aw_fill_rect(fb, W, H, 0, dy, W, 24, 0xFF232730U);
        aw_fill_rect(fb, W, H, 0, dy, W, 1, 0xFF4A5568U);
        aw_fill_rect(fb, W, H, 6, dy + 2, 84, 20, app->devtools_tab == 0 ? 0xFF2B6CB0U : 0xFF2D333EU);
        aw_draw_text(fb, W, H, 20, dy + 16, "Console", 11, 0xFFFFFFFFU, true, 74, dy, dy + 24);
        aw_fill_rect(fb, W, H, 96, dy + 2, 84, 20, app->devtools_tab == 1 ? 0xFF2B6CB0U : 0xFF2D333EU);
        aw_draw_text(fb, W, H, 110, dy + 16, "Network", 11, 0xFFFFFFFFU, true, 74, dy, dy + 24);
        char info[224];
        snprintf(info, sizeof(info), "AmigaWeb DevTools | Downloads: %s", app->downloads_dir_amiga);
        aw_draw_text(fb, W, H, 200, dy + 16, info, 11, 0xFFA0AEC0U, true, W - 210, dy, dy + 24);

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
        } else {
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
        }
    }
}
