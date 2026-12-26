/* Clean-room AmigaPDF 2.0 — Complete Modern GUI & CLI PDF 1.4 Viewer
 * Uses toolbar.library v47.1 window-attached menus & docked top icon toolbar,
 * shared pdf_core.c (FlateDecode/RLE, Outlines, Links, Search, Page Renderer),
 * Thumbnails, User Bookmarks, 2-Up Spread, Rotation, Light/Sepia/Night themes,
 * File Picker, Document Properties, Print Preview integration & ARexx port.
 */
#define _POSIX_C_SOURCE 200809L
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <amigaos68k/amiga_lvo.h>
#include "bp_font_cp437.h"
#include "pdf_core.h"

#define AP_W 920
#define AP_H 640
#define AP_BAR_H 32
#define AP_STATUS_H 24
#define AP_SIDE_W 224
#define AP_MAX_BMK 32
#define AP_MAX_HIST 32
#define AP_MAX_FILES 32
#define AP_BMK_PATH "/sys/Prefs/AmigaPDF.bmk"

#define SB_OFF    0
#define SB_OUTL   1
#define SB_THUMB  2
#define SB_BMK    3
#define SB_SEARCH 4

#define MODE_PAGE   0
#define MODE_TEXT   1
#define MODE_RASTER 2

#define OVL_NONE   0
#define OVL_PICKER 1
#define OVL_PROPS  2
#define OVL_HELP   3

typedef struct ap_bmk {
    char path[200];
    int  page;
    char label[64];
} ap_bmk_t;

static uint32_t g_fb[AP_W * AP_H];
static pdf_doc_t *g_doc = NULL;
static uint32_t *g_raster = NULL;
static int g_has_raster = 0;
static uint32_t g_rw = 0, g_rh = 0;

static int g_page = 0;
static int g_scroll_x = 0, g_scroll_y = 0;
static int g_zoom = 100;
static int g_rotate = 0;
static int g_theme = PDF_THEME_LIGHT;
static int g_two_up = 0;
static int g_sidebar = SB_OUTL;
static int g_side_scroll = 0;
static int g_mode = MODE_PAGE;
static int g_overlay = OVL_NONE;

static int g_hist[AP_MAX_HIST];
static int g_hist_len = 0;
static int g_hist_pos = -1;

static char g_query[96] = "";
static int g_find_focus = 0;
static pdf_search_hit_t g_hits[PDF_MAX_HITS];
static int g_num_hits = 0;
static int g_cur_hit = -1;

static ap_bmk_t g_bmks[AP_MAX_BMK];
static int g_num_bmks = 0;

static char g_picker_files[AP_MAX_FILES][256];
static char g_picker_names[AP_MAX_FILES][96];
static int g_picker_cnt = 0;
static int g_picker_sel = 0;

static char g_status[192] = "Ready.";
static char g_text_buf[32768];
static pdf_render_metrics_t g_last_m;

static void copy_str(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static uint32_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL);
}

static void rect_f(int x, int y, int w, int h, uint32_t col) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > AP_W) w = AP_W - x;
    if (y + h > AP_H) h = AP_H - y;
    for (int yy = 0; yy < h; yy++) {
        uint32_t *row = g_fb + (y + yy) * AP_W + x;
        for (int xx = 0; xx < w; xx++) row[xx] = col;
    }
}

static void rect_o(int x, int y, int w, int h, uint32_t col) {
    rect_f(x, y, w, 1, col);
    rect_f(x, y + h - 1, w, 1, col);
    rect_f(x, y, 1, h, col);
    rect_f(x + w - 1, y, 1, h, col);
}

static void draw_str(int x, int y, const char *s, uint32_t col, int max_chars) {
    if (!s) return;
    int n = 0;
    while (*s && (max_chars < 0 || n < max_chars)) {
        unsigned char c = (unsigned char)*s++;
        if (c < 32 || c > 126) c = ' ';
        const uint8_t *g = g_bp_ascii_8x16[c - 32];
        for (int r = 0; r < 16; r++) {
            int py = y + r;
            if (py < 0 || py >= AP_H) continue;
            uint8_t bits = g[r];
            for (int b = 0; b < 8; b++) {
                if (bits & (0x80U >> b)) {
                    int px = x + b;
                    if (px >= 0 && px < AP_W) g_fb[py * AP_W + px] = col;
                }
            }
        }
        x += 8;
        n++;
    }
}

static void hist_push(int page) {
    if (g_hist_pos >= 0 && g_hist[g_hist_pos] == page) return;
    if (g_hist_pos + 1 < AP_MAX_HIST) {
        g_hist_pos++;
        g_hist[g_hist_pos] = page;
        g_hist_len = g_hist_pos + 1;
    } else {
        memmove(g_hist, g_hist + 1, (AP_MAX_HIST - 1) * sizeof(int));
        g_hist[AP_MAX_HIST - 1] = page;
        g_hist_len = AP_MAX_HIST;
        g_hist_pos = AP_MAX_HIST - 1;
    }
}

static void goto_page(int p, int record_hist) {
    if (!g_doc) return;
    if (p < 0) p = 0;
    if (p >= g_doc->num_pages) p = g_doc->num_pages - 1;
    g_page = p;
    g_scroll_x = 0;
    g_scroll_y = 0;
    if (record_hist) hist_push(p);
    pdf_doc_export_text(g_doc, g_page, g_text_buf, sizeof(g_text_buf));
}

static void load_bmks(void) {
    g_num_bmks = 0;
    FILE *fp = fopen(AP_BMK_PATH, "r");
    if (!fp) return;
    char line[320];
    while (fgets(line, sizeof(line), fp) && g_num_bmks < AP_MAX_BMK) {
        size_t l = strlen(line);
        while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = '\0';
        char *f1 = strchr(line, '|');
        if (!f1) continue;
        *f1 = '\0';
        char *f2 = strchr(f1 + 1, '|');
        if (!f2) continue;
        *f2 = '\0';
        copy_str(g_bmks[g_num_bmks].path, sizeof(g_bmks[g_num_bmks].path), line);
        g_bmks[g_num_bmks].page = atoi(f1 + 1);
        copy_str(g_bmks[g_num_bmks].label, sizeof(g_bmks[g_num_bmks].label), f2 + 1);
        g_num_bmks++;
    }
    fclose(fp);
}

static void save_bmks(void) {
    FILE *fp = fopen(AP_BMK_PATH, "w");
    if (!fp) return;
    for (int i = 0; i < g_num_bmks; i++) {
        fprintf(fp, "%s|%d|%s\n", g_bmks[i].path, g_bmks[i].page, g_bmks[i].label);
    }
    fclose(fp);
}

static void toggle_bookmark(void) {
    if (!g_doc) return;
    for (int i = 0; i < g_num_bmks; i++) {
        if (strcmp(g_bmks[i].path, g_doc->path) == 0 && g_bmks[i].page == g_page) {
            memmove(&g_bmks[i], &g_bmks[i + 1], (size_t)(g_num_bmks - i - 1) * sizeof(ap_bmk_t));
            g_num_bmks--;
            save_bmks();
            snprintf(g_status, sizeof(g_status), "Bookmark removed (p.%d).", g_page + 1);
            return;
        }
    }
    if (g_num_bmks < AP_MAX_BMK) {
        copy_str(g_bmks[g_num_bmks].path, sizeof(g_bmks[g_num_bmks].path), g_doc->path);
        g_bmks[g_num_bmks].page = g_page;
        snprintf(g_bmks[g_num_bmks].label, sizeof(g_bmks[g_num_bmks].label), "Page %d", g_page + 1);
        g_num_bmks++;
        save_bmks();
        snprintf(g_status, sizeof(g_status), "Bookmarked page %d.", g_page + 1);
    }
}

static void scan_picker_dir(const char *dir) {
    DIR *dp = opendir(dir);
    if (!dp) return;
    struct dirent *de;
    while ((de = readdir(dp)) != NULL && g_picker_cnt < AP_MAX_FILES) {
        const char *nm = de->d_name;
        size_t nl = strlen(nm);
        if (nl < 5 || strcasecmp(nm + nl - 4, ".pdf") != 0) continue;
        snprintf(g_picker_files[g_picker_cnt], sizeof(g_picker_files[0]), "%s/%s", dir, nm);
        copy_str(g_picker_names[g_picker_cnt], sizeof(g_picker_names[0]), nm);
        g_picker_cnt++;
    }
    closedir(dp);
}

static void open_picker(void) {
    g_picker_cnt = 0;
    g_picker_sel = 0;
    scan_picker_dir("/sys/Documentation/PDF");
    scan_picker_dir("/sys/Downloads");
    scan_picker_dir("/sys/Samples/Web");
    g_overlay = OVL_PICKER;
}

static int run_search(const char *q) {
    if (!g_doc) return 0;
    if (q != g_query) copy_str(g_query, sizeof(g_query), q ? q : "");
    g_num_hits = 0;
    g_cur_hit = -1;
    if (!g_query[0]) {
        snprintf(g_status, sizeof(g_status), "Search cleared.");
        return 0;
    }
    g_num_hits = pdf_doc_search(g_doc, 0, g_query, g_hits, PDF_MAX_HITS);
    if (g_num_hits > 0) {
        g_cur_hit = 0;
        goto_page(g_hits[0].page_idx, 1);
        g_sidebar = SB_SEARCH;
        g_side_scroll = 0;
        snprintf(g_status, sizeof(g_status), "Found %d hit(s) for '%s' (showing 1/%d on p.%d).",
                 g_num_hits, g_query, g_num_hits, g_hits[0].page_idx + 1);
    } else {
        snprintf(g_status, sizeof(g_status), "No matches for '%s'.", g_query);
    }
    return g_num_hits;
}

static void step_hit(int dir) {
    if (g_num_hits <= 0) return;
    g_cur_hit = (g_cur_hit + dir + g_num_hits) % g_num_hits;
    goto_page(g_hits[g_cur_hit].page_idx, 1);
    snprintf(g_status, sizeof(g_status), "Hit %d/%d for '%s' (p.%d).",
             g_cur_hit + 1, g_num_hits, g_query, g_hits[g_cur_hit].page_idx + 1);
}

static int open_document(const char *path) {
    pdf_doc_t *nd = pdf_doc_open(path);
    if (!nd) {
        snprintf(g_status, sizeof(g_status), "Failed to open PDF: %s", path);
        return -1;
    }
    if (g_doc) pdf_doc_close(g_doc);
    g_doc = nd;
    g_hist_len = 0;
    g_hist_pos = -1;
    g_num_hits = 0;
    g_cur_hit = -1;
    g_side_scroll = 0;
    g_has_raster = 0;
    if (!g_raster) g_raster = (uint32_t *)malloc(640U * 480U * 4U);
    if (g_raster) {
        amiga_dt_info_t info;
        memset(&info, 0, sizeof(info));
        if (amiga_dt_decode_argb(path, &info, g_raster, 640U * 480U * 4U) == 0 && info.w > 0 && info.h > 0) {
            g_has_raster = 1;
            g_rw = info.w;
            g_rh = info.h;
        }
    }
    goto_page(0, 1);
    snprintf(g_status, sizeof(g_status), "Opened %s (%d page(s), PDF %s).",
             g_doc->title[0] ? g_doc->title : g_doc->path, g_doc->num_pages, g_doc->version);
    return 0;
}

static void render_ui(int win) {
    uint32_t bg_outer = (g_theme == PDF_THEME_NIGHT) ? 0xFF141820U :
                        (g_theme == PDF_THEME_SEPIA) ? 0xFFE2D6BDU : 0xFFCBD4DFU;
    rect_f(0, 0, AP_W, AP_H, bg_outer);

    /* Top inline navigation & search strip */
    rect_f(0, 0, AP_W, AP_BAR_H, 0xFF203452U);
    rect_f(0, AP_BAR_H - 1, AP_W, 1, 0xFF456692U);

    char pg_lbl[64];
    snprintf(pg_lbl, sizeof(pg_lbl), "Page %d / %d", g_doc ? g_page + 1 : 0, g_doc ? g_doc->num_pages : 0);
    rect_f(8, 5, 118, 22, 0xFF2D4A75U);
    draw_str(14, 8, pg_lbl, 0xFFFFFFFFU, 14);

    char zm_lbl[32];
    snprintf(zm_lbl, sizeof(zm_lbl), "%d%% %s %ddeg", g_zoom, g_two_up ? "2Up" : "1Up", g_rotate);
    rect_f(132, 5, 128, 22, 0xFF2D4A75U);
    draw_str(138, 8, zm_lbl, 0xFFBCE0FDU, 15);

    const char *th_lbl = (g_theme == PDF_THEME_NIGHT) ? "Night" : (g_theme == PDF_THEME_SEPIA) ? "Sepia" : "Light";
    rect_f(266, 5, 58, 22, 0xFF2D4A75U);
    draw_str(274, 8, th_lbl, 0xFFF6E05EU, 6);

    /* Inline Find input box */
    draw_str(340, 8, "Find:", 0xFFBCE0FDU, 6);
    rect_f(384, 5, 290, 22, g_find_focus ? 0xFFFFFFFFU : 0xFFEAF0F7U);
    rect_o(384, 5, 290, 22, g_find_focus ? 0xFF3FA9F5U : 0xFF607898U);
    if (g_query[0]) draw_str(390, 8, g_query, 0xFF102030U, 34);
    else draw_str(390, 8, "(type search, Enter)", 0xFF708090U, 34);

    rect_f(680, 5, 56, 22, 0xFF2B6CB0U);
    draw_str(692, 8, "Find", 0xFFFFFFFFU, 5);
    rect_f(742, 5, 36, 22, 0xFF2D4A75U);
    draw_str(754, 8, "<", 0xFFFFFFFFU, 2);
    rect_f(782, 5, 36, 22, 0xFF2D4A75U);
    draw_str(794, 8, ">", 0xFFFFFFFFU, 2);

    if (g_num_hits > 0) {
        char hc[24];
        snprintf(hc, sizeof(hc), "%d/%d", g_cur_hit + 1, g_num_hits);
        draw_str(828, 8, hc, 0xFF9AE6B4U, 10);
    }

    int sx = 0;
    int vx = 0, vy = AP_BAR_H, vw = AP_W, vh = AP_H - AP_BAR_H - AP_STATUS_H;

    /* Collapsible 4-tab Left Sidebar */
    if (g_sidebar != SB_OFF) {
        vx = AP_SIDE_W;
        vw = AP_W - AP_SIDE_W;
        rect_f(sx, vy, AP_SIDE_W, vh, 0xFFE8EEF5U);
        rect_f(sx + AP_SIDE_W - 1, vy, 1, vh, 0xFF7A8B9EU);

        const char *tabs[4] = {"Outl", "Thmb", "Bmk", "Find"};
        int tw = AP_SIDE_W / 4;
        for (int t = 0; t < 4; t++) {
            int act = (g_sidebar == t + 1);
            rect_f(sx + t * tw, vy, tw, 24, act ? 0xFF316AC5U : 0xFFC5D0DCU);
            rect_o(sx + t * tw, vy, tw, 24, 0xFF7A8B9EU);
            draw_str(sx + t * tw + 10, vy + 4, tabs[t], act ? 0xFFFFFFFFU : 0xFF1A2636U, 5);
        }

        int list_y = vy + 28;
        int list_h = vh - 30;
        if (g_sidebar == SB_OUTL && g_doc) {
            int rows = list_h / 20;
            for (int i = 0; i < rows && g_side_scroll + i < g_doc->num_outlines; i++) {
                const pdf_outline_item_t *it = &g_doc->outlines[g_side_scroll + i];
                int ry = list_y + i * 20;
                int sel = (it->page_idx == g_page);
                if (sel) rect_f(2, ry, AP_SIDE_W - 4, 19, 0xFFD0E3F8U);
                int ind = (it->level >= 2) ? 10 : 2;
                draw_str(sx + 4 + ind, ry + 2, it->title, 0xFF10243CU, (AP_SIDE_W - 44 - ind) / 8);
                char pnum[12];
                snprintf(pnum, sizeof(pnum), "%d", it->page_idx + 1);
                draw_str(AP_SIDE_W - 28, ry + 2, pnum, 0xFF406080U, 3);
            }
            if (g_doc->num_outlines == 0) draw_str(8, list_y + 8, "(no bookmarks in PDF)", 0xFF506070U, 24);
        } else if (g_sidebar == SB_THUMB && g_doc) {
            int cols = 2, thumb_w = 88, thumb_h = 114;
            int idx0 = g_side_scroll;
            for (int r = 0; r < 4; r++) {
                for (int c = 0; c < cols; c++) {
                    int pi = idx0 + r * cols + c;
                    if (pi >= g_doc->num_pages) break;
                    int tx = 14 + c * (thumb_w + 18);
                    int ty = list_y + 6 + r * (thumb_h + 22);
                    if (ty + thumb_h > vy + vh) break;
                    if (pi == g_page) rect_f(tx - 3, ty - 3, thumb_w + 6, thumb_h + 6, 0xFF316AC5U);
                    pdf_render_thumb(g_fb, AP_W, AP_H, tx, ty, thumb_w, thumb_h, g_doc, pi, g_theme);
                    char pl[12];
                    snprintf(pl, sizeof(pl), "p.%d", pi + 1);
                    draw_str(tx + 28, ty + thumb_h + 2, pl, 0xFF1A2838U, 5);
                }
            }
        } else if (g_sidebar == SB_BMK) {
            int rows = list_h / 20;
            for (int i = 0; i < rows && i < g_num_bmks; i++) {
                int ry = list_y + i * 20;
                char bl[32];
                snprintf(bl, sizeof(bl), "p.%d %s", g_bmks[i].page + 1, g_bmks[i].label);
                draw_str(8, ry + 2, bl, 0xFF10243CU, 25);
            }
            if (g_num_bmks == 0) draw_str(8, list_y + 8, "(press Ctrl+B to add)", 0xFF506070U, 24);
        } else if (g_sidebar == SB_SEARCH) {
            int rows = list_h / 32;
            for (int i = 0; i < rows && g_side_scroll + i < g_num_hits; i++) {
                int hi = g_side_scroll + i;
                int ry = list_y + i * 32;
                if (hi == g_cur_hit) rect_f(2, ry, AP_SIDE_W - 4, 30, 0xFFFFF2B0U);
                char hdr[32];
                snprintf(hdr, sizeof(hdr), "Page %d:", g_hits[hi].page_idx + 1);
                draw_str(6, ry + 1, hdr, 0xFF103868U, 12);
                draw_str(6, ry + 15, g_hits[hi].snippet, 0xFF222222U, 26);
            }
            if (g_num_hits == 0) draw_str(8, list_y + 8, "(no search hits)", 0xFF506070U, 24);
        }
    }

    /* Main Viewport */
    rect_f(vx, vy, vw, vh, (g_theme == PDF_THEME_NIGHT) ? 0xFF0E1218U : 0xFF6B7785U);
    if (g_doc) {
        if (g_mode == MODE_RASTER && g_has_raster && g_raster) {
            int ox = vx + (vw - (int)g_rw) / 2;
            if (ox < vx + 8) ox = vx + 8;
            int oy = vy + 12;
            for (int j = 0; j < (int)g_rh && oy + j < vy + vh; j++) {
                for (int i = 0; i < (int)g_rw && ox + i < vx + vw; i++) {
                    g_fb[(oy + j) * AP_W + (ox + i)] = g_raster[j * (int)g_rw + i];
                }
            }
        } else if (g_mode == MODE_TEXT) {
            rect_f(vx + 10, vy + 10, vw - 20, vh - 20, 0xFFFFFFFFU);
            const char *p = g_text_buf;
            int row = 0, skip = g_scroll_y / 16;
            while (*p && row < (vh - 30) / 16) {
                const char *eol = strchr(p, '\n');
                int len = eol ? (int)(eol - p) : (int)strlen(p);
                if (skip > 0) skip--;
                else {
                    int maxc = (vw - 36) / 8;
                    if (len > maxc) len = maxc;
                    draw_str(vx + 18, vy + 16 + row * 16, p, 0xFF151B24U, len);
                    row++;
                }
                if (!eol) break;
                p = eol + 1;
            }
        } else {
            pdf_render_opts_t ro;
            ro.zoom_pct = g_zoom;
            ro.rotate_deg = g_rotate;
            ro.theme = g_theme;
            ro.scroll_x = g_scroll_x;
            ro.scroll_y = g_scroll_y;
            ro.highlight = g_query[0] ? g_query : NULL;
            ro.active_hit_page = (g_cur_hit >= 0) ? g_hits[g_cur_hit].page_idx : -1;
            ro.active_hit_run = (g_cur_hit >= 0) ? g_hits[g_cur_hit].run_idx : -1;
            if (g_two_up && g_page + 1 < g_doc->num_pages) {
                int hw = vw / 2;
                pdf_render_page(g_fb, AP_W, AP_H, vx, vy, hw, vh, g_doc, g_page, &ro, &g_last_m);
                pdf_render_page(g_fb, AP_W, AP_H, vx + hw, vy, vw - hw, vh, g_doc, g_page + 1, &ro, NULL);
            } else {
                pdf_render_page(g_fb, AP_W, AP_H, vx, vy, vw, vh, g_doc, g_page, &ro, &g_last_m);
            }
        }
    }

    /* Overlays: File Picker / Properties / Help */
    if (g_overlay == OVL_PICKER) {
        int ox = 160, oy = 80, ow = 600, oh = 440;
        rect_f(ox, oy, ow, oh, 0xFF1E2D42U);
        rect_o(ox, oy, ow, oh, 0xFF63B3EDU);
        draw_str(ox + 16, oy + 12, "Open PDF File (Up/Down + Enter, Esc to cancel)", 0xFFFFFFFFU, 60);
        rect_f(ox + 12, oy + 36, ow - 24, oh - 48, 0xFFFFFFFFU);
        for (int i = 0; i < 19 && i < g_picker_cnt; i++) {
            int ry = oy + 40 + i * 20;
            if (i == g_picker_sel) rect_f(ox + 14, ry, ow - 28, 19, 0xFF316AC5U);
            draw_str(ox + 20, ry + 2, g_picker_names[i], (i == g_picker_sel) ? 0xFFFFFFFFU : 0xFF111111U, 68);
        }
    } else if (g_overlay == OVL_PROPS && g_doc) {
        int ox = 200, oy = 140, ow = 520, oh = 240;
        rect_f(ox, oy, ow, oh, 0xFF1E2D42U);
        rect_o(ox, oy, ow, oh, 0xFF63B3EDU);
        draw_str(ox + 16, oy + 14, "Document Properties (Esc to close)", 0xFFFFFFFFU, 50);
        rect_f(ox + 12, oy + 38, ow - 24, oh - 50, 0xFFF7FAFCU);
        char ln[128];
        snprintf(ln, sizeof(ln), "Title:   %s", g_doc->title); draw_str(ox + 20, oy + 52, ln, 0xFF102030U, 58);
        snprintf(ln, sizeof(ln), "Author:  %s", g_doc->author); draw_str(ox + 20, oy + 76, ln, 0xFF102030U, 58);
        snprintf(ln, sizeof(ln), "Subject: %s", g_doc->subject); draw_str(ox + 20, oy + 100, ln, 0xFF102030U, 58);
        snprintf(ln, sizeof(ln), "Version: PDF %s", g_doc->version); draw_str(ox + 20, oy + 124, ln, 0xFF102030U, 58);
        snprintf(ln, sizeof(ln), "Pages:   %d", g_doc->num_pages); draw_str(ox + 20, oy + 148, ln, 0xFF102030U, 58);
        snprintf(ln, sizeof(ln), "Size:    %lu bytes", (unsigned long)g_doc->raw_len); draw_str(ox + 20, oy + 172, ln, 0xFF102030U, 58);
        snprintf(ln, sizeof(ln), "Path:    %s", g_doc->path); draw_str(ox + 20, oy + 196, ln, 0xFF102030U, 58);
    } else if (g_overlay == OVL_HELP) {
        int ox = 180, oy = 120, ow = 560, oh = 320;
        rect_f(ox, oy, ow, oh, 0xFF1E2D42U);
        rect_o(ox, oy, ow, oh, 0xFF63B3EDU);
        draw_str(ox + 16, oy + 14, "AmigaPDF 2.0 Keyboard Shortcuts (Esc to close)", 0xFFFFFFFFU, 56);
        rect_f(ox + 12, oy + 38, ow - 24, oh - 50, 0xFFF7FAFCU);
        const char *hk[] = {
            "j/k, Up/Down  : Scroll page",
            "PgUp/PgDn, [ ]: Previous / Next page",
            "+ / - / 0     : Zoom In / Out / Reset 100%",
            "r             : Rotate 90 deg clockwise",
            "2             : Toggle 1-Up / 2-Up spread",
            "d             : Cycle Light / Sepia / Night theme",
            "s             : Cycle Sidebar (Outl/Thmb/Bmk/Find/Off)",
            "t             : Toggle Page / Text / Raster mode",
            "/             : Focus Find box  |  n / N : Next/Prev hit",
            "b             : Toggle Bookmark on current page",
            "o             : Open PDF File Picker",
            "p             : Print Preview & Output Requester",
            "q / Esc       : Close overlay or Quit",
        };
        for (int i = 0; i < 13; i++) draw_str(ox + 22, oy + 50 + i * 19, hk[i], 0xFF102030U, 62);
    }

    /* Status bar */
    rect_f(0, AP_H - AP_STATUS_H, AP_W, AP_STATUS_H, 0xFF142235U);
    draw_str(10, AP_H - AP_STATUS_H + 4, g_status, 0xFF9AE6B4U, 110);
    amiga_wb_win_blit(win, g_fb, AP_W, AP_H);
}

static void handle_toolbar_or_menu(int win, int is_tb, int code, int menu_idx, int item_idx) {
    if (is_tb) {
        switch (code) {
            case 1: open_picker(); break;
            case 2: goto_page(g_page - (g_two_up ? 2 : 1), 1); break;
            case 3: goto_page(g_page + (g_two_up ? 2 : 1), 1); break;
            case 4: g_zoom = g_zoom > 50 ? g_zoom - 25 : 50; break;
            case 5: g_zoom = g_zoom < 200 ? g_zoom + 25 : 200; break;
            case 6: g_zoom = 100; g_scroll_x = 0; break;
            case 7: g_rotate = (g_rotate + 90) % 360; break;
            case 8: g_two_up = !g_two_up; break;
            case 9: g_sidebar = (g_sidebar + 1) % 5; break;
            case 10: g_find_focus = 1; break;
            case 11: g_theme = (g_theme + 1) % 3; break;
            case 12: (void)amiga_wb_print_window(win, g_doc ? g_doc->title : "AmigaPDF", AP_BAR_H, AP_H - AP_BAR_H - AP_STATUS_H); break;
            default: break;
        }
        return;
    }
    if (menu_idx == 0) { /* File */
        if (item_idx == 0) open_picker();
        else if (item_idx == 1 && g_doc) {
            FILE *fp = fopen("/tmp/amigapdf_export.txt", "w");
            if (fp) {
                char *buf = (char *)malloc(262144);
                if (buf) {
                    int n = pdf_doc_export_text(g_doc, -1, buf, 262144);
                    fwrite(buf, 1, (size_t)n, fp);
                    free(buf);
                }
                fclose(fp);
                snprintf(g_status, sizeof(g_status), "Exported text to /tmp/amigapdf_export.txt");
            }
        } else if (item_idx == 2) {
            (void)amiga_wb_print_window(win, g_doc ? g_doc->title : "AmigaPDF", AP_BAR_H, AP_H - AP_BAR_H - AP_STATUS_H);
        } else if (item_idx == 3) g_overlay = OVL_PROPS;
    } else if (menu_idx == 1) { /* Edit */
        if (item_idx == 0) g_find_focus = 1;
        else if (item_idx == 1) step_hit(1);
        else if (item_idx == 2) step_hit(-1);
        else if (item_idx == 3) {
            FILE *fp = fopen("/tmp/amigapdf_clip.txt", "w");
            if (fp) { fputs(g_text_buf, fp); fclose(fp); snprintf(g_status, sizeof(g_status), "Copied page %d text.", g_page + 1); }
        } else if (item_idx == 4) toggle_bookmark();
    } else if (menu_idx == 2) { /* View */
        if (item_idx == 0) g_zoom = g_zoom < 200 ? g_zoom + 25 : 200;
        else if (item_idx == 1) g_zoom = g_zoom > 50 ? g_zoom - 25 : 50;
        else if (item_idx == 2) g_zoom = 100;
        else if (item_idx == 3) g_two_up = !g_two_up;
        else if (item_idx == 4) g_rotate = (g_rotate + 90) % 360;
        else if (item_idx == 5) g_rotate = (g_rotate + 270) % 360;
        else if (item_idx == 6) g_theme = PDF_THEME_LIGHT;
        else if (item_idx == 7) g_theme = PDF_THEME_SEPIA;
        else if (item_idx == 8) g_theme = PDF_THEME_NIGHT;
        else if (item_idx == 9) g_sidebar = (g_sidebar + 1) % 5;
        else if (item_idx == 10) g_mode = (g_mode + 1) % 3;
    } else if (menu_idx == 3) { /* Navigate */
        if (item_idx == 0) goto_page(0, 1);
        else if (item_idx == 1) goto_page(g_page - 1, 1);
        else if (item_idx == 2) goto_page(g_page + 1, 1);
        else if (item_idx == 3 && g_doc) goto_page(g_doc->num_pages - 1, 1);
        else if (item_idx == 4 && g_hist_pos > 0) goto_page(g_hist[--g_hist_pos], 0);
        else if (item_idx == 5 && g_hist_pos + 1 < g_hist_len) goto_page(g_hist[++g_hist_pos], 0);
    } else if (menu_idx == 4) { /* Help */
        if (item_idx == 0) (void)system("/usr/bin/aixhelp &");
        else if (item_idx == 1) g_overlay = OVL_HELP;
        else if (item_idx == 2) g_overlay = OVL_PROPS;
    }
}

int main(int argc, char **argv) {
    const char *file = NULL;
    const char *export_out = NULL;
    const char *cli_search = NULL;
    const char *init_find = NULL;
    int do_info = 0, do_text = 0, do_toc = 0, cli_page = -1, hold_ms = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--version") == 0) { puts("AmigaPDF 2.0 (MC68060, Ai XBench 64 v0.7)"); return 0; }
        else if (strcmp(argv[i], "--info") == 0) do_info = 1;
        else if (strcmp(argv[i], "--text") == 0) do_text = 1;
        else if (strcmp(argv[i], "--toc") == 0) do_toc = 1;
        else if (strcmp(argv[i], "--page") == 0 && i + 1 < argc) cli_page = atoi(argv[++i]) - 1;
        else if (strcmp(argv[i], "--search") == 0 && i + 1 < argc) cli_search = argv[++i];
        else if (strcmp(argv[i], "--find") == 0 && i + 1 < argc) init_find = argv[++i];
        else if (strcmp(argv[i], "--export-txt") == 0 && i + 1 < argc) export_out = argv[++i];
        else if (strcmp(argv[i], "--zoom") == 0 && i + 1 < argc) g_zoom = atoi(argv[++i]);
        else if (strcmp(argv[i], "--rotate") == 0 && i + 1 < argc) g_rotate = atoi(argv[++i]) % 360;
        else if (strcmp(argv[i], "--two-up") == 0) g_two_up = 1;
        else if (strcmp(argv[i], "--night") == 0) g_theme = PDF_THEME_NIGHT;
        else if (strcmp(argv[i], "--sepia") == 0) g_theme = PDF_THEME_SEPIA;
        else if (strcmp(argv[i], "--sidebar") == 0 && i + 1 < argc) {
            const char *s = argv[++i];
            if (strcasecmp(s, "off") == 0) g_sidebar = SB_OFF;
            else if (strcasecmp(s, "thumbs") == 0) g_sidebar = SB_THUMB;
            else if (strcasecmp(s, "bookmarks") == 0) g_sidebar = SB_BMK;
            else if (strcasecmp(s, "search") == 0) g_sidebar = SB_SEARCH;
            else g_sidebar = SB_OUTL;
        } else if (strcmp(argv[i], "--hold-ms") == 0 && i + 1 < argc) hold_ms = atoi(argv[++i]);
        else if (strcmp(argv[i], "--gui") == 0) { /* default */ }
        else if (argv[i][0] != '-') file = argv[i];
    }
    if (!file) file = "/sys/Samples/Web/sample.pdf";

    pdf_doc_t *doc = pdf_doc_open(file);
    if (!doc) {
        fprintf(stderr, "AmigaPDF: cannot open PDF %s\n", file);
        return 1;
    }

    if (do_info || do_text || do_toc || cli_search || export_out) {
        if (do_info) {
            printf("PDF version=%s pages=%d size=%lu title='%s'\n",
                   doc->version, doc->num_pages, (unsigned long)doc->raw_len, doc->title);
        }
        if (do_toc) {
            for (int i = 0; i < doc->num_outlines; i++) {
                printf("%s%s  (p.%d)\n", doc->outlines[i].level >= 2 ? "  " : "",
                       doc->outlines[i].title, doc->outlines[i].page_idx + 1);
            }
        }
        if (cli_search) {
            pdf_search_hit_t hits[64];
            int nh = pdf_doc_search(doc, 0, cli_search, hits, 64);
            printf("SEARCH '%s': %d hit(s)\n", cli_search, nh);
            for (int i = 0; i < nh && i < 25; i++) {
                printf("  p.%d: %s\n", hits[i].page_idx + 1, hits[i].snippet);
            }
        }
        if (do_text || export_out) {
            char *buf = (char *)malloc(262144);
            if (buf) {
                int n = pdf_doc_export_text(doc, cli_page, buf, 262144);
                if (do_text) fwrite(buf, 1, (size_t)n, stdout);
                if (export_out) {
                    FILE *fp = fopen(export_out, "w");
                    if (fp) { fwrite(buf, 1, (size_t)n, fp); fclose(fp); }
                }
                free(buf);
            }
        }
        pdf_doc_close(doc);
        return 0;
    }

    g_doc = doc;
    load_bmks();
    g_raster = (uint32_t *)malloc(640U * 480U * 4U);
    if (g_raster) {
        amiga_dt_info_t info;
        memset(&info, 0, sizeof(info));
        if (amiga_dt_decode_argb(file, &info, g_raster, 640U * 480U * 4U) == 0 && info.w > 0 && info.h > 0) {
            g_has_raster = 1; g_rw = info.w; g_rh = info.h;
        }
    }
    goto_page(cli_page >= 0 ? cli_page : 0, 1);
    if (init_find && init_find[0]) run_search(init_find);

    int win = amiga_wb_win_open("AmigaPDF 2.0", AP_W, AP_H, AMIGA_WB_WIN_MENU);
    if (win < 0) {
        printf("PDF version=%s pages=%d size=%lu\n", doc->version, doc->num_pages, (unsigned long)doc->raw_len);
        pdf_doc_close(g_doc);
        free(g_raster);
        return 0;
    }

    /* Window-attached Menu Bar (toolbar.library v47.1) */
    amiga_wb_menu_spec_t ms;
    memset(&ms, 0, sizeof(ms));
    ms.attach_to_win = 1;
    ms.menu_count = 5;
    strcpy(ms.menu_titles[0], "File");
    strcpy(ms.menu_titles[1], "Edit");
    strcpy(ms.menu_titles[2], "View");
    strcpy(ms.menu_titles[3], "Navigate");
    strcpy(ms.menu_titles[4], "Help");
    int k = 0;
    ms.items[k].menu_idx = 0; strcpy(ms.items[k++].label, "Open PDF...");
    ms.items[k].menu_idx = 0; strcpy(ms.items[k++].label, "Export Text...");
    ms.items[k].menu_idx = 0; strcpy(ms.items[k++].label, "Print...");
    ms.items[k].menu_idx = 0; strcpy(ms.items[k++].label, "Properties");
    ms.items[k].menu_idx = 0; strcpy(ms.items[k++].label, "Quit");
    ms.items[k].menu_idx = 1; strcpy(ms.items[k++].label, "Find...");
    ms.items[k].menu_idx = 1; strcpy(ms.items[k++].label, "Find Next");
    ms.items[k].menu_idx = 1; strcpy(ms.items[k++].label, "Find Prev");
    ms.items[k].menu_idx = 1; strcpy(ms.items[k++].label, "Copy Page Text");
    ms.items[k].menu_idx = 1; strcpy(ms.items[k++].label, "Toggle Bookmark");
    ms.items[k].menu_idx = 2; strcpy(ms.items[k++].label, "Zoom In");
    ms.items[k].menu_idx = 2; strcpy(ms.items[k++].label, "Zoom Out");
    ms.items[k].menu_idx = 2; strcpy(ms.items[k++].label, "Actual Size 100%");
    ms.items[k].menu_idx = 2; strcpy(ms.items[k++].label, "Two-Page Spread");
    ms.items[k].menu_idx = 2; strcpy(ms.items[k++].label, "Rotate CW 90");
    ms.items[k].menu_idx = 2; strcpy(ms.items[k++].label, "Rotate CCW 90");
    ms.items[k].menu_idx = 2; strcpy(ms.items[k++].label, "Theme: Light");
    ms.items[k].menu_idx = 2; strcpy(ms.items[k++].label, "Theme: Sepia");
    ms.items[k].menu_idx = 2; strcpy(ms.items[k++].label, "Theme: Night");
    ms.items[k].menu_idx = 2; strcpy(ms.items[k++].label, "Cycle Sidebar");
    ms.items[k].menu_idx = 2; strcpy(ms.items[k++].label, "Cycle Mode");
    ms.items[k].menu_idx = 3; strcpy(ms.items[k++].label, "First Page");
    ms.items[k].menu_idx = 3; strcpy(ms.items[k++].label, "Prev Page");
    ms.items[k].menu_idx = 3; strcpy(ms.items[k++].label, "Next Page");
    ms.items[k].menu_idx = 3; strcpy(ms.items[k++].label, "Last Page");
    ms.items[k].menu_idx = 3; strcpy(ms.items[k++].label, "Back");
    ms.items[k].menu_idx = 3; strcpy(ms.items[k++].label, "Forward");
    ms.items[k].menu_idx = 4; strcpy(ms.items[k++].label, "Open AiXHelp");
    ms.items[k].menu_idx = 4; strcpy(ms.items[k++].label, "Shortcuts");
    ms.items[k].menu_idx = 4; strcpy(ms.items[k++].label, "About AmigaPDF 2.0");
    ms.item_count = (uint32_t)k;
    (void)amiga_wb_win_chrome(win, 0, &ms, 1);

    /* Docked Top Icon Toolbar (12 buttons) */
    amiga_wb_tb_strip_spec_t tb;
    memset(&tb, 0, sizeof(tb));
    tb.dock_edge = 0; tb.tile_w = 68; tb.tile_h = 26; tb.pad = 4; tb.gap = 3; tb.count = 12;
    const struct { uint16_t id, icon; const char *lbl; } btns[12] = {
        { 1, 24, "Open" }, { 2, 8, "Prev" }, { 3, 15, "Next" }, { 4, 10, "Zm-" },
        { 5, 10, "Zm+" }, { 6, 13, "FitW" }, { 7, 14, "Rot" }, { 8, 2, "2Up" },
        { 9, 13, "Side" }, { 10, 10, "Find" }, { 11, 20, "Dark" }, { 12, 16, "Print" }
    };
    for (int i = 0; i < 12; i++) {
        tb.tiles[i].tile_id = btns[i].id;
        tb.tiles[i].menu_code = 0xFFFF;
        tb.tiles[i].flags = 0x0010;
        tb.tiles[i].gfx_type = 3;
        tb.tiles[i].gfx_ptr = btns[i].icon;
        strcpy(tb.tiles[i].label, btns[i].lbl);
    }
    (void)amiga_wb_win_chrome(win, 1, &tb, 0);

    char rx_port_name[32]; rx_port_name[0] = '\0';
    int rx_port = amiga_rexx_port_open("AMIGAPDF", rx_port_name, sizeof(rx_port_name));
    if (rx_port >= 0) { printf("[AMIGAPDF-AREXX] port='%s'\n", rx_port_name); fflush(stdout); }

    int dirty = 1, running = 1, printed_ready = 0;
    uint32_t t0 = now_ms();

    while (running) {
        if (rx_port >= 0) {
            char rx_cmd[256];
            int mid = amiga_rexx_port_poll(rx_port, rx_cmd, sizeof(rx_cmd));
            if (mid > 0) {
                char verb[32]; size_t vi = 0; const char *rp = rx_cmd;
                while (*rp == ' ' || *rp == '\t') rp++;
                while (*rp && *rp != ' ' && *rp != '\t' && vi + 1 < sizeof(verb))
                    verb[vi++] = (*rp >= 'a' && *rp <= 'z') ? (char)(*rp - 32) : *rp, rp++;
                verb[vi] = '\0';
                while (*rp == ' ' || *rp == '\t') rp++;
                char rres[256]; rres[0] = '\0'; int rrc = 0;
                if (strcmp(verb, "INFO") == 0)
                    snprintf(rres, sizeof(rres), "PDF %s pages=%d size=%lu", g_doc->version, g_doc->num_pages, (unsigned long)g_doc->raw_len);
                else if (strcmp(verb, "FILE") == 0) copy_str(rres, sizeof(rres), g_doc->path);
                else if (strcmp(verb, "PAGES") == 0) snprintf(rres, sizeof(rres), "%d", g_doc->num_pages);
                else if (strcmp(verb, "PAGE") == 0) { goto_page(atoi(rp) - 1, 1); dirty = 1; snprintf(rres, sizeof(rres), "%d", g_page + 1); }
                else if (strcmp(verb, "NEXT") == 0) { goto_page(g_page + 1, 1); dirty = 1; snprintf(rres, sizeof(rres), "%d", g_page + 1); }
                else if (strcmp(verb, "PREV") == 0) { goto_page(g_page - 1, 1); dirty = 1; snprintf(rres, sizeof(rres), "%d", g_page + 1); }
                else if (strcmp(verb, "FIRST") == 0) { goto_page(0, 1); dirty = 1; strcpy(rres, "1"); }
                else if (strcmp(verb, "LAST") == 0) { goto_page(g_doc->num_pages - 1, 1); dirty = 1; snprintf(rres, sizeof(rres), "%d", g_page + 1); }
                else if (strcmp(verb, "BACK") == 0) { if (g_hist_pos > 0) goto_page(g_hist[--g_hist_pos], 0); dirty = 1; strcpy(rres, "OK"); }
                else if (strcmp(verb, "FORWARD") == 0) { if (g_hist_pos + 1 < g_hist_len) goto_page(g_hist[++g_hist_pos], 0); dirty = 1; strcpy(rres, "OK"); }
                else if (strcmp(verb, "OPEN") == 0) { rrc = open_document(rp) == 0 ? 0 : 10; dirty = 1; strcpy(rres, rrc ? "ERR" : "OK"); }
                else if (strcmp(verb, "FIND") == 0 || strcmp(verb, "SEARCH") == 0) {
                    snprintf(rres, sizeof(rres), "%d", run_search(rp)); dirty = 1;
                } else if (strcmp(verb, "ZOOM") == 0) {
                    int z = atoi(rp); if (z >= 50 && z <= 200) g_zoom = z; dirty = 1; snprintf(rres, sizeof(rres), "%d", g_zoom);
                } else if (strcmp(verb, "ROTATE") == 0) {
                    g_rotate = (g_rotate + 90) % 360; dirty = 1; snprintf(rres, sizeof(rres), "%d", g_rotate);
                } else if (strcmp(verb, "TWOPAGE") == 0) {
                    g_two_up = !g_two_up; dirty = 1; strcpy(rres, g_two_up ? "ON" : "OFF");
                } else if (strcmp(verb, "NIGHT") == 0) {
                    g_theme = (g_theme == PDF_THEME_NIGHT) ? PDF_THEME_LIGHT : PDF_THEME_NIGHT; dirty = 1; strcpy(rres, "OK");
                } else if (strcmp(verb, "BOOKMARK") == 0) {
                    toggle_bookmark(); dirty = 1; strcpy(rres, "OK");
                } else if (strcmp(verb, "MODE") == 0) {
                    g_mode = (rp[0] == 'T' || rp[0] == 't') ? MODE_TEXT : (rp[0] == 'R' || rp[0] == 'r') ? MODE_RASTER : MODE_PAGE;
                    dirty = 1; strcpy(rres, g_mode == MODE_TEXT ? "TEXT" : g_mode == MODE_RASTER ? "RASTER" : "PAGE");
                } else if (strcmp(verb, "SCROLL") == 0) {
                    g_scroll_y = atoi(rp); if (g_scroll_y < 0) g_scroll_y = 0; dirty = 1; strcpy(rres, "OK");
                } else if (strcmp(verb, "TOC") == 0) {
                    snprintf(rres, sizeof(rres), "%d", g_doc->num_outlines);
                } else if (strcmp(verb, "PRINT") == 0) {
                    (void)amiga_wb_print_window(win, g_doc->title, AP_BAR_H, AP_H - AP_BAR_H - AP_STATUS_H);
                    strcpy(rres, "OK");
                } else if (strcmp(verb, "VERSION") == 0) strcpy(rres, "AmigaPDF 2.0");
                else if (strcmp(verb, "QUIT") == 0) { running = 0; strcpy(rres, "OK"); }
                else if (strcmp(verb, "HELP") == 0) strcpy(rres, "OPEN INFO FILE PAGES PAGE NEXT PREV FIRST LAST BACK FORWARD TOC FIND SEARCH ZOOM ROTATE TWOPAGE NIGHT BOOKMARK MODE PRINT VERSION QUIT");
                else { snprintf(rres, sizeof(rres), "ERR unknown: %s", verb); rrc = 10; }
                amiga_rexx_port_reply(rx_port, mid, rrc, rres);
            }
        }
        if (dirty) {
            render_ui(win);
            dirty = 0;
            if (!printed_ready) {
                printed_ready = 1;
                puts("[AMIGAPDF-READY]");
                fflush(stdout);
                t0 = now_ms();
            }
        }
        amiga_wb_event_t ev;
        if (amiga_wb_win_poll_event(win, &ev, 50) > 0) {
            if (ev.type == AMIGA_WB_EV_CLOSE) running = 0;
            else if (ev.type == AMIGA_WB_EV_TOOLBAR) {
                handle_toolbar_or_menu(win, 1, (int)ev.code, 0, 0);
                dirty = 1;
            } else if (ev.type == AMIGA_WB_EV_MENUPICK) {
                int mn = (int)(ev.code & 0x1FU);
                int it = (int)((ev.code >> 5) & 0x3FU);
                if (mn == 0 && it == 4) running = 0;
                else handle_toolbar_or_menu(win, 0, 0, mn, it);
                dirty = 1;
            } else if (ev.type == AMIGA_WB_EV_MOUSE_DOWN) {
                if (ev.y < AP_BAR_H) {
                    if (ev.x >= 384 && ev.x < 674) g_find_focus = 1;
                    else if (ev.x >= 680 && ev.x < 736) { run_search(g_query); g_find_focus = 0; }
                    else if (ev.x >= 742 && ev.x < 778) step_hit(-1);
                    else if (ev.x >= 782 && ev.x < 818) step_hit(1);
                    else if (ev.x >= 266 && ev.x < 324) g_theme = (g_theme + 1) % 3;
                    else g_find_focus = 0;
                } else if (g_sidebar != SB_OFF && ev.x < AP_SIDE_W) {
                    if (ev.y < AP_BAR_H + 24) {
                        int tab = ev.x / (AP_SIDE_W / 4);
                        if (tab >= 0 && tab < 4) { g_sidebar = tab + 1; g_side_scroll = 0; }
                    } else if (g_sidebar == SB_OUTL && g_doc) {
                        int idx = g_side_scroll + (ev.y - AP_BAR_H - 28) / 20;
                        if (idx >= 0 && idx < g_doc->num_outlines) goto_page(g_doc->outlines[idx].page_idx, 1);
                    } else if (g_sidebar == SB_BMK) {
                        int idx = (ev.y - AP_BAR_H - 28) / 20;
                        if (idx >= 0 && idx < g_num_bmks) {
                            if (strcmp(g_bmks[idx].path, g_doc->path) != 0) open_document(g_bmks[idx].path);
                            goto_page(g_bmks[idx].page, 1);
                        }
                    } else if (g_sidebar == SB_SEARCH) {
                        int idx = g_side_scroll + (ev.y - AP_BAR_H - 28) / 32;
                        if (idx >= 0 && idx < g_num_hits) { g_cur_hit = idx; goto_page(g_hits[idx].page_idx, 1); }
                    }
                } else {
                    g_find_focus = 0;
                    int tgt = pdf_hit_link(g_doc, g_page, &g_last_m, ev.x, ev.y);
                    if (tgt >= 0) goto_page(tgt, 1);
                }
                dirty = 1;
            } else if (ev.type == AMIGA_WB_EV_KEY) {
                char c = (char)ev.code;
                if (g_overlay == OVL_PICKER) {
                    if (c == 27) g_overlay = OVL_NONE;
                    else if (c == '\r' || c == '\n') {
                        if (g_picker_sel >= 0 && g_picker_sel < g_picker_cnt) open_document(g_picker_files[g_picker_sel]);
                        g_overlay = OVL_NONE;
                    } else if (c == 'j' && g_picker_sel + 1 < g_picker_cnt) g_picker_sel++;
                    else if (c == 'k' && g_picker_sel > 0) g_picker_sel--;
                    dirty = 1;
                } else if (g_overlay != OVL_NONE) {
                    if (c == 27 || c == 'q' || c == 'Q') { g_overlay = OVL_NONE; dirty = 1; }
                } else if (g_find_focus) {
                    if (c == 27) g_find_focus = 0;
                    else if (c == '\r' || c == '\n') { run_search(g_query); g_find_focus = 0; }
                    else if (c == 8 || c == 127) { size_t l = strlen(g_query); if (l) g_query[l - 1] = '\0'; }
                    else if (c >= 32 && c < 127 && strlen(g_query) + 1 < sizeof(g_query)) {
                        size_t l = strlen(g_query); g_query[l] = c; g_query[l + 1] = '\0';
                    }
                    dirty = 1;
                } else {
                    if (c == 'q' || c == 'Q' || c == 27) running = 0;
                    else if (c == '/') { g_find_focus = 1; }
                    else if (c == 'n') step_hit(1);
                    else if (c == 'N') step_hit(-1);
                    else if (c == 'j' || c == 'J') g_scroll_y += 40;
                    else if (c == 'k' || c == 'K') g_scroll_y = g_scroll_y > 40 ? g_scroll_y - 40 : 0;
                    else if (c == ']') goto_page(g_page + (g_two_up ? 2 : 1), 1);
                    else if (c == '[') goto_page(g_page - (g_two_up ? 2 : 1), 1);
                    else if (c == '+' || c == '=') g_zoom = g_zoom < 200 ? g_zoom + 25 : 200;
                    else if (c == '-') g_zoom = g_zoom > 50 ? g_zoom - 25 : 50;
                    else if (c == '0') { g_zoom = 100; g_scroll_x = 0; }
                    else if (c == 'r' || c == 'R') g_rotate = (g_rotate + 90) % 360;
                    else if (c == '2') g_two_up = !g_two_up;
                    else if (c == 'd' || c == 'D') g_theme = (g_theme + 1) % 3;
                    else if (c == 's' || c == 'S') g_sidebar = (g_sidebar + 1) % 5;
                    else if (c == 't' || c == 'T') g_mode = (g_mode + 1) % 3;
                    else if (c == 'b' || c == 'B') toggle_bookmark();
                    else if (c == 'o' || c == 'O') open_picker();
                    else if (c == 'p' || c == 'P') (void)amiga_wb_print_window(win, g_doc->title, AP_BAR_H, AP_H - AP_BAR_H - AP_STATUS_H);
                    dirty = 1;
                }
            } else if (ev.type == AMIGA_WB_EV_RAWKEY) {
                if (ev.code == 0x4D) { if (g_overlay == OVL_PICKER && g_picker_sel + 1 < g_picker_cnt) g_picker_sel++; else g_scroll_y += 40; dirty = 1; }
                else if (ev.code == 0x4C) { if (g_overlay == OVL_PICKER && g_picker_sel > 0) g_picker_sel--; else g_scroll_y = g_scroll_y > 40 ? g_scroll_y - 40 : 0; dirty = 1; }
                else if (ev.code == 0x4E) { goto_page(g_page + 1, 1); dirty = 1; }
                else if (ev.code == 0x4F) { goto_page(g_page - 1, 1); dirty = 1; }
            }
        }
        if (hold_ms > 0 && (int)(now_ms() - t0) >= hold_ms) running = 0;
    }

    if (rx_port >= 0) amiga_rexx_port_close(rx_port);
    amiga_wb_win_close(win);
    pdf_doc_close(g_doc);
    free(g_raster);
    return 0;
}
