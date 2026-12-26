/* Clean-room AiXDev 1.0 — Unified GNU & Pascal GUI IDE + Legacy Amiga C/C++ Converter.
 * Features:
 *   - Window-attached menus + top icon toolbar via amiga_wb_win_chrome()
 *   - Toggleable Project Explorer (multi-file .aixproj) + single-file editing
 *   - Syntax highlighting: C, C++, Pascal/BP7, Fortran, Obj-C/C++, Modula-2, Ada, M68k ASM, Makefile, ARexx
 *   - Legacy Amiga C/C++ converter (Lattice, SAS/C, HiSoft, StormC, VBCC, Maxon, older Amiga GCC)
 *   - Bottom tabbed Build Output / Conversion Report console
 *   - ARexx port 'AIXDEV' (OPEN, OPEN_PROJECT, IMPORT, COMPILE, BUILD, RUN, STATUS, QUIT)
 *   - Keeps BP7IDE alongside it (accessible from Tools menu / toolbar)
 */
#define _POSIX_C_SOURCE 200809L
#include "aixdev.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include <amigaos68k/amiga_lvo.h>
#include "bp_font_cp437.h"

#define IDE_W 960
#define IDE_H 640
#define EXPL_W 196
#define CON_H 148
#define STAT_H 24

static uint32_t g_fb[IDE_W * IDE_H];
static aix_project_t g_proj;
static int g_has_proj = 0;
static int g_show_explorer = 1;
static int g_console_tab = 0; /* 0 = Build Output, 1 = Conversion Report */
static int g_sel_file = 0;
static char g_cur_file[256] = "";
static char g_buf[AIX_MAX_BUF];
static int g_buf_len = 0;
static int g_scroll_line = 0;
static int g_cursor_line = 0;
static int g_err_line = 0;
static aix_lang_t g_lang = AIX_LANG_AUTO;
static char g_build_log[AIX_MAX_LOG] = "AiXDev 1.0 Ready — GNU 13.3.0 (C/C++/Fortran/Obj-C/M2/Ada) + BP7 Pascal\n";
static char g_report_log[AIX_MAX_LOG] = "Use Project -> Import Legacy Amiga Project... or ARexx IMPORT.\n";
static char g_status[160] = "Ready | ARexx: AIXDEV | BP7IDE available on Tools menu";
static char g_last_bin[256] = "";

static uint32_t ide_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL);
}

static void ide_rect(int x, int y, int w, int h, uint32_t col) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > IDE_W) w = IDE_W - x;
    if (y + h > IDE_H) h = IDE_H - y;
    for (int yy = 0; yy < h; yy++) {
        uint32_t *row = g_fb + (y + yy) * IDE_W + x;
        for (int xx = 0; xx < w; xx++) row[xx] = col;
    }
}

static void ide_outline(int x, int y, int w, int h, uint32_t col) {
    ide_rect(x, y, w, 1, col);
    ide_rect(x, y + h - 1, w, 1, col);
    ide_rect(x, y, 1, h, col);
    ide_rect(x + w - 1, y, 1, h, col);
}

static void ide_ch(int x, int y, unsigned char c, uint32_t col) {
    if (c < 32 || c > 126) return;
    const uint8_t *g = g_bp_ascii_8x16[c - 32];
    for (int r = 0; r < 16; r++) {
        int py = y + r;
        if (py < 0 || py >= IDE_H) continue;
        uint8_t bits = g[r];
        for (int b = 0; b < 8; b++) {
            if (bits & (0x80U >> b)) {
                int px = x + b;
                if (px >= 0 && px < IDE_W) g_fb[py * IDE_W + px] = col;
            }
        }
    }
}

static void ide_str(int x, int y, const char *s, uint32_t col, int max_chars) {
    int n = 0;
    if (!s) return;
    while (*s && (max_chars < 0 || n < max_chars)) {
        ide_ch(x, y, (unsigned char)*s++, col);
        x += 8; n++;
    }
}

static void load_sample_buffer(void) {
    const char *smp =
        "/* AiXDev 1.0 - Unified GNU & Pascal IDE (Ai XBench 64 v0.7) */\n"
        "#include <stdio.h>\n"
        "#include <exec/types.h>\n"
        "\n"
        "int main(int argc, char **argv) {\n"
        "    LONG version = 47;\n"
        "    (void)argc; (void)argv;\n"
        "    printf(\"Hello from AiXDev MC68060! OS compat v%ld\\n\", (long)version);\n"
        "    return 0;\n"
        "}\n";
    strncpy(g_buf, smp, sizeof(g_buf) - 1);
    g_buf[sizeof(g_buf) - 1] = 0;
    g_buf_len = (int)strlen(g_buf);
    g_cur_file[0] = 0;
    g_lang = AIX_LANG_C;
    g_scroll_line = 0; g_err_line = 0;
}

static int open_source_file(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) {
        snprintf(g_status, sizeof(g_status), "Cannot open '%s'", path);
        return -1;
    }
    size_t n = fread(g_buf, 1, sizeof(g_buf) - 1, f);
    g_buf[n] = 0;
    g_buf_len = (int)n;
    fclose(f);
    strncpy(g_cur_file, path, sizeof(g_cur_file) - 1);
    g_lang = aix_detect_lang(path);
    g_scroll_line = 0; g_cursor_line = 0; g_err_line = 0;
    snprintf(g_status, sizeof(g_status), "Opened %s [%s, %d B]", path, aix_lang_label(g_lang), g_buf_len);
    return 0;
}

static int save_current_file(void) {
    const char *path = g_cur_file[0] ? g_cur_file : "/tmp/aixdev_untitled.c";
    FILE *f = fopen(path, "w");
    if (!f) { snprintf(g_status, sizeof(g_status), "Save failed: %s", path); return -1; }
    fwrite(g_buf, 1, (size_t)g_buf_len, f);
    fclose(f);
    strncpy(g_cur_file, path, sizeof(g_cur_file) - 1);
    snprintf(g_status, sizeof(g_status), "Saved %s (%d B)", path, g_buf_len);
    return 0;
}

static void open_project_file(const char *path) {
    if (aix_proj_load(path, &g_proj) == 0) {
        g_has_proj = 1; g_show_explorer = 1; g_sel_file = 0;
        if (g_proj.file_count > 0) {
            char fp[320];
            snprintf(fp, sizeof(fp), "%s/%s", g_proj.root_dir, g_proj.files[0]);
            open_source_file(fp);
        }
        snprintf(g_status, sizeof(g_status), "Project: %s (%d files, %s)", g_proj.name, g_proj.file_count, g_proj.origin_tc);
    } else {
        snprintf(g_status, sizeof(g_status), "Failed to open project '%s'", path);
    }
}

static void do_import(const char *src_dir, const char *out_dir, const char *tc_s) {
    aix_conv_stats_t st;
    if (aix_convert_project(src_dir, out_dir, aix_tc_from_str(tc_s), NULL, &st, g_report_log, sizeof(g_report_log)) == 0) {
        g_console_tab = 1;
        open_project_file(st.proj_path);
        snprintf(g_status, sizeof(g_status), "Imported %s -> %s (%d src, %d hdr)",
                 aix_tc_name(st.detected), out_dir, st.files_converted, st.headers_converted);
    } else {
        snprintf(g_report_log, sizeof(g_report_log), "Import failed for '%s' -> '%s'\n", src_dir, out_dir);
        g_console_tab = 1;
        snprintf(g_status, sizeof(g_status), "Import failed: %s", src_dir);
    }
}

static void do_compile(int as_project, int rebuild) {
    g_console_tab = 0;
    int rc;
    if (as_project && g_has_proj) {
        rc = aix_build_project(&g_proj, rebuild, g_build_log, sizeof(g_build_log), &g_err_line);
        snprintf(g_status, sizeof(g_status), "Build %s: %s (rc=%d)",
                 g_proj.name, rc == 0 ? "SUCCESS" : "ERROR", rc);
    } else {
        if (!g_cur_file[0]) (void)save_current_file();
        else (void)save_current_file();
        rc = aix_build_file(g_cur_file, g_lang, g_build_log, sizeof(g_build_log),
                            &g_err_line, g_last_bin, sizeof(g_last_bin));
        snprintf(g_status, sizeof(g_status), "Compile %s: %s (rc=%d, err_line=%d)",
                 aix_lang_label(g_lang), rc == 0 ? "OK" : "ERROR", rc, g_err_line);
    }
    if (!g_build_log[0]) strcpy(g_build_log, rc == 0 ? "Build succeeded with 0 errors.\n" : "Build failed.\n");
}

static void render_ide(int win) {
    int ed_x = g_show_explorer ? EXPL_W : 0;
    int ed_w = IDE_W - ed_x;
    int ed_h = IDE_H - CON_H - STAT_H;

    ide_rect(0, 0, IDE_W, IDE_H, 0xFF1E222AU);

    /* Left Project Explorer pane */
    if (g_show_explorer) {
        ide_rect(0, 0, EXPL_W, IDE_H - STAT_H, 0xFF252B36U);
        ide_rect(EXPL_W - 1, 0, 1, IDE_H - STAT_H, 0xFF3E4858U);
        ide_rect(0, 0, EXPL_W - 1, 22, 0xFF313948U);
        ide_str(8, 3, g_has_proj ? "PROJECT EXPLORER" : "MODE: SINGLE FILE", 0xFFDCE4F0U, 22);
        if (g_has_proj) {
            ide_str(8, 28, g_proj.name, 0xFF4EC9B0U, 22);
            ide_str(8, 44, g_proj.origin_tc, 0xFF8C98AAU, 22);
            for (int i = 0; i < g_proj.file_count && i < 24; i++) {
                int ry = 66 + i * 18;
                if (i == g_sel_file) ide_rect(4, ry, EXPL_W - 9, 17, 0xFF2C62B8U);
                ide_str(10, ry + 1, g_proj.files[i], (i == g_sel_file) ? 0xFFFFFFFFU : 0xFFD0D8E4U, 22);
            }
        } else {
            ide_str(8, 32, "No project loaded.", 0xFF8C98AAU, 22);
            ide_str(8, 52, "Open .aixproj or", 0xFF8C98AAU, 22);
            ide_str(8, 68, "Import Legacy Amiga", 0xFF569CD6U, 22);
            ide_str(8, 84, "Project (SAS/Lattice/", 0xFF8C98AAU, 22);
            ide_str(8, 100, "HiSoft/StormC/VBCC/", 0xFF8C98AAU, 22);
            ide_str(8, 116, "Maxon/Old GCC).", 0xFF8C98AAU, 22);
        }
    }

    /* Main Syntax-Highlighted Editor */
    ide_rect(ed_x, 0, ed_w, 22, 0xFF2B3240U);
    char hdr[128];
    snprintf(hdr, sizeof(hdr), " %s  [%s]", g_cur_file[0] ? g_cur_file : "untitled.c", aix_lang_label(g_lang));
    ide_str(ed_x + 4, 3, hdr, 0xFFE6EBF2U, (ed_w - 8) / 8);

    int gutter_w = 44;
    ide_rect(ed_x, 22, gutter_w, ed_h - 22, 0xFF212630U);
    aix_lang_t use_lang = (g_lang == AIX_LANG_AUTO) ? aix_detect_lang(g_cur_file) : g_lang;
    int max_rows = (ed_h - 26) / 16;
    int max_cols = (ed_w - gutter_w - 10) / 8;
    if (max_cols > 160) max_cols = 160;
    uint8_t cls[256];

    const char *p = g_buf;
    int cur_ln = 0;
    while (*p && cur_ln < g_scroll_line) {
        const char *nl = strchr(p, '\n');
        if (!nl) { p += strlen(p); break; }
        p = nl + 1; cur_ln++;
    }
    for (int r = 0; r < max_rows; r++) {
        int ln_no = g_scroll_line + r + 1;
        int ry = 24 + r * 16;
        if (ln_no == g_err_line) ide_rect(ed_x + gutter_w, ry, ed_w - gutter_w, 16, 0xFF4A2024U);
        char lnb[8];
        snprintf(lnb, sizeof(lnb), "%4d", ln_no);
        ide_str(ed_x + 4, ry, lnb, (ln_no == g_err_line) ? 0xFFFF8888U : 0xFF687488U, 4);
        if (!*p) continue;
        const char *nl = strchr(p, '\n');
        int ll = nl ? (int)(nl - p) : (int)strlen(p);
        if (ll > 0 && p[ll - 1] == '\r') ll--;
        int draw_len = ll < max_cols ? ll : max_cols;
        if (draw_len > 0) {
            aix_highlight_line(p, draw_len, use_lang, cls);
            for (int c = 0; c < draw_len; c++) {
                ide_ch(ed_x + gutter_w + 6 + c * 8, ry, (unsigned char)p[c], aix_tok_color(cls[c]));
            }
        }
        if (!nl) { p += strlen(p); } else { p = nl + 1; }
    }

    /* Bottom Console (Tabbed: Build Output / Conversion Report) */
    int cy = IDE_H - CON_H - STAT_H;
    ide_rect(ed_x, cy, ed_w, CON_H, 0xFF14181FU);
    ide_rect(ed_x, cy, ed_w, 22, 0xFF2B3240U);
    ide_outline(ed_x, cy, ed_w, CON_H, 0xFF3E4858U);
    ide_rect(ed_x + 2, cy + 2, 128, 19, g_console_tab == 0 ? 0xFF2C62B8U : 0xFF384152U);
    ide_str(ed_x + 12, cy + 3, "Build Output", 0xFFFFFFFFU, 14);
    ide_rect(ed_x + 134, cy + 2, 160, 19, g_console_tab == 1 ? 0xFF2C62B8U : 0xFF384152U);
    ide_str(ed_x + 144, cy + 3, "Conversion Report", 0xFFFFFFFFU, 18);

    const char *cp = (g_console_tab == 0) ? g_build_log : g_report_log;
    int crows = (CON_H - 26) / 16;
    for (int r = 0; r < crows && *cp; r++) {
        const char *nl = strchr(cp, '\n');
        int len = nl ? (int)(nl - cp) : (int)strlen(cp);
        if (len > (ed_w - 16) / 8) len = (ed_w - 16) / 8;
        ide_str(ed_x + 8, cy + 24 + r * 16, cp, g_console_tab == 0 ? 0xFFB8E8C0U : 0xFFDCE4F0U, len);
        if (!nl) break;
        cp = nl + 1;
    }

    /* Status bar */
    ide_rect(0, IDE_H - STAT_H, IDE_W, STAT_H, 0xFF005AA0U);
    ide_str(10, IDE_H - 20, g_status, 0xFFFFFFFFU, 114);
    amiga_wb_win_blit(win, g_fb, IDE_W, IDE_H);
}

int main(int argc, char **argv) {
    unsigned long hold_ms = 0;
    const char *open_arg = NULL;
    const char *imp_src = NULL, *imp_out = NULL;
    int imp_compile = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--hold-ms") == 0 && i + 1 < argc) hold_ms = strtoul(argv[++i], NULL, 10);
        else if (strcmp(argv[i], "--import") == 0 && i + 2 < argc) { imp_src = argv[++i]; imp_out = argv[++i]; }
        else if (strcmp(argv[i], "--compile") == 0) imp_compile = 1;
        else if (argv[i][0] != '-') open_arg = argv[i];
    }

    load_sample_buffer();
    if (imp_src && imp_out) {
        do_import(imp_src, imp_out, "auto");
    } else if (open_arg) {
        const char *ext = strrchr(open_arg, '.');
        if (ext && strcasecmp(ext, ".aixproj") == 0) open_project_file(open_arg);
        else open_source_file(open_arg);
    }

    int win = amiga_wb_win_open("AiXDev 1.0 - Unified GNU & Pascal IDE", IDE_W, IDE_H, AMIGA_WB_WIN_MENU);
    if (win < 0) return 1;

    amiga_wb_menu_spec_t ms;
    memset(&ms, 0, sizeof(ms));
    ms.attach_to_win = 1;
    ms.menu_count = 6;
    strcpy(ms.menu_titles[0], "File");
    strcpy(ms.menu_titles[1], "Project");
    strcpy(ms.menu_titles[2], "Build");
    strcpy(ms.menu_titles[3], "Language");
    strcpy(ms.menu_titles[4], "Tools");
    strcpy(ms.menu_titles[5], "Help");
    int k = 0;
    ms.items[k].menu_idx = 0; strcpy(ms.items[k++].label, "New Source");
    ms.items[k].menu_idx = 0; strcpy(ms.items[k++].label, "Save");
    ms.items[k].menu_idx = 0; strcpy(ms.items[k++].label, "Quit");
    ms.items[k].menu_idx = 1; strcpy(ms.items[k++].label, "Toggle Explorer");
    ms.items[k].menu_idx = 1; strcpy(ms.items[k++].label, "Import Legacy Project");
    ms.items[k].menu_idx = 2; strcpy(ms.items[k++].label, "Compile File");
    ms.items[k].menu_idx = 2; strcpy(ms.items[k++].label, "Build Project");
    ms.items[k].menu_idx = 2; strcpy(ms.items[k++].label, "Rebuild All");
    ms.items[k].menu_idx = 2; strcpy(ms.items[k++].label, "Run Binary");
    ms.items[k].menu_idx = 3; strcpy(ms.items[k++].label, "C / C++");
    ms.items[k].menu_idx = 3; strcpy(ms.items[k++].label, "Pascal / BP7");
    ms.items[k].menu_idx = 3; strcpy(ms.items[k++].label, "Fortran");
    ms.items[k].menu_idx = 3; strcpy(ms.items[k++].label, "Modula-2 / Ada");
    ms.items[k].menu_idx = 4; strcpy(ms.items[k++].label, "AminetSearch");
    ms.items[k].menu_idx = 4; strcpy(ms.items[k++].label, "BP7IDE");
    ms.items[k].menu_idx = 5; strcpy(ms.items[k++].label, "About AiXDev");
    ms.item_count = (uint32_t)k;
    (void)amiga_wb_win_chrome(win, 0, &ms, 1);

    amiga_wb_tb_strip_spec_t tb;
    memset(&tb, 0, sizeof(tb));
    tb.dock_edge = 0; tb.tile_w = 64; tb.tile_h = 28; tb.pad = 4; tb.gap = 4; tb.count = 8;
    const struct { uint16_t id, icon; const char *lbl; } btns[8] = {
        { 1, 1, "New" }, { 2, 3, "Save" }, { 3, 2, "Import" }, { 4, 15, "Compile" },
        { 5, 14, "Build" }, { 6, 15, "Run" }, { 7, 13, "Explor" }, { 8, 21, "BP7IDE" }
    };
    for (int i = 0; i < 8; i++) {
        tb.tiles[i].tile_id = btns[i].id;
        tb.tiles[i].menu_code = 0xFFFF;
        tb.tiles[i].flags = 0x0010;
        tb.tiles[i].gfx_type = 3;
        tb.tiles[i].gfx_ptr = btns[i].icon;
        strcpy(tb.tiles[i].label, btns[i].lbl);
    }
    (void)amiga_wb_win_chrome(win, 1, &tb, 0);

    char rx_name[32];
    int rx_h = amiga_rexx_port_open("AIXDEV", rx_name, sizeof(rx_name));
    render_ide(win);
    printf("[AIXDEV-READY] port=%s proj=%s\n", rx_h >= 0 ? rx_name : "none", g_has_proj ? g_proj.name : "none");
    fflush(stdout);
    if (imp_compile && g_has_proj) {
        do_compile(1, 0);
        render_ide(win);
    }

    uint32_t start_ms = ide_now_ms();
    int running = 1;
    while (running) {
        if (hold_ms > 0 && (ide_now_ms() - start_ms) >= hold_ms) break;
        if (rx_h >= 0) {
            char rx_cmd[512];
            int mid = amiga_rexx_port_poll(rx_h, rx_cmd, sizeof(rx_cmd));
            if (mid > 0) {
                if (strncasecmp(rx_cmd, "OPEN_PROJECT ", 13) == 0) {
                    open_project_file(rx_cmd + 13);
                    amiga_rexx_port_reply(rx_h, mid, 0, "OK");
                } else if (strncasecmp(rx_cmd, "OPEN ", 5) == 0) {
                    open_source_file(rx_cmd + 5);
                    amiga_rexx_port_reply(rx_h, mid, 0, "OK");
                } else if (strncasecmp(rx_cmd, "IMPORT ", 7) == 0) {
                    char s[200] = {0}, o[200] = {0}, tc[32] = "auto";
                    const char *p = rx_cmd + 7;
                    while (*p == ' ') p++;
                    if (*p == '"') { p++; char *e = strchr(p, '"'); if (e) { size_t l = (size_t)(e - p); if (l > 199) l = 199; memcpy(s, p, l); p = e + 1; } }
                    else { sscanf(p, "%199s", s); p += strlen(s); }
                    while (*p == ' ') p++;
                    if (*p == '"') { p++; char *e = strchr(p, '"'); if (e) { size_t l = (size_t)(e - p); if (l > 199) l = 199; memcpy(o, p, l); p = e + 1; } }
                    else { sscanf(p, "%199s", o); p += strlen(o); }
                    while (*p == ' ') p++;
                    if (*p) sscanf(p, "%31s", tc);
                    do_import(s, o, tc);
                    amiga_rexx_port_reply(rx_h, mid, 0, "OK");
                } else if (strcasecmp(rx_cmd, "COMPILE") == 0) {
                    do_compile(g_has_proj, 0);
                    amiga_rexx_port_reply(rx_h, mid, g_err_line, g_err_line == 0 ? "OK" : "ERR");
                } else if (strcasecmp(rx_cmd, "BUILD") == 0) {
                    do_compile(1, 0);
                    amiga_rexx_port_reply(rx_h, mid, g_err_line, g_err_line == 0 ? "OK" : "ERR");
                } else if (strcasecmp(rx_cmd, "STATUS") == 0) {
                    amiga_rexx_port_reply(rx_h, mid, 0, g_status);
                } else if (strcasecmp(rx_cmd, "QUIT") == 0) {
                    amiga_rexx_port_reply(rx_h, mid, 0, "BYE");
                    running = 0;
                } else {
                    amiga_rexx_port_reply(rx_h, mid, 10, "ERR");
                }
                render_ide(win);
            }
        }
        amiga_wb_event_t ev;
        if (amiga_wb_win_poll_event(win, &ev, 25) > 0) {
            if (ev.type == AMIGA_WB_EV_CLOSE) running = 0;
            else if (ev.type == AMIGA_WB_EV_TOOLBAR) {
                if (ev.code == 1) load_sample_buffer();
                else if (ev.code == 2) (void)save_current_file();
                else if (ev.code == 3) { strcpy(g_status, "ARexx: Send IMPORT <src> <out> or run amigaconv"); g_console_tab = 1; }
                else if (ev.code == 4) do_compile(0, 0);
                else if (ev.code == 5) do_compile(1, 0);
                else if (ev.code == 6 && g_last_bin[0]) { char rc_cmd[300]; snprintf(rc_cmd, sizeof(rc_cmd), "\"%s\" &", g_last_bin); (void)system(rc_cmd); }
                else if (ev.code == 7) g_show_explorer = !g_show_explorer;
                else if (ev.code == 8) (void)system("/usr/bin/bp &");
                render_ide(win);
            } else if (ev.type == AMIGA_WB_EV_MENUPICK) {
                uint16_t mn = (uint16_t)(ev.code & 0x1F);
                uint16_t it = (uint16_t)((ev.code >> 5) & 0x3F);
                if (mn == 0 && it == 0) load_sample_buffer();
                else if (mn == 0 && it == 1) (void)save_current_file();
                else if (mn == 0 && it == 2) running = 0;
                else if (mn == 1 && it == 0) g_show_explorer = !g_show_explorer;
                else if (mn == 2 && it == 0) do_compile(0, 0);
                else if (mn == 2 && it == 1) do_compile(1, 0);
                else if (mn == 2 && it == 2) do_compile(1, 1);
                else if (mn == 3 && it == 0) g_lang = AIX_LANG_C;
                else if (mn == 3 && it == 1) g_lang = AIX_LANG_PASCAL;
                else if (mn == 3 && it == 2) g_lang = AIX_LANG_FORTRAN;
                else if (mn == 3 && it == 3) g_lang = AIX_LANG_MODULA2;
                else if (mn == 4 && it == 0) (void)system("/usr/bin/aminetsearch &");
                else if (mn == 4 && it == 1) (void)system("/usr/bin/bp &");
                else if (mn == 5 && it == 0) strcpy(g_status, "AiXDev 1.0 - Ai XBench 64 v0.7 (GNU 13 + BP7 + amigaconv)");
                render_ide(win);
            } else if (ev.type == AMIGA_WB_EV_MOUSE_DOWN) {
                int cy = IDE_H - CON_H - STAT_H;
                int ex = g_show_explorer ? EXPL_W : 0;
                if (g_show_explorer && g_has_proj && ev.x < EXPL_W && ev.y >= 66) {
                    int row = (ev.y - 66) / 18;
                    if (row >= 0 && row < g_proj.file_count) {
                        g_sel_file = row;
                        char fp[320];
                        snprintf(fp, sizeof(fp), "%s/%s", g_proj.root_dir, g_proj.files[row]);
                        open_source_file(fp);
                    }
                } else if (ev.y >= cy && ev.y <= cy + 22 && ev.x >= ex) {
                    if (ev.x < ex + 132) g_console_tab = 0;
                    else if (ev.x < ex + 300) g_console_tab = 1;
                }
                render_ide(win);
            } else if (ev.type == AMIGA_WB_EV_KEY) {
                unsigned char ch = (unsigned char)ev.code;
                if (ch == 0x1B) running = 0;
                else if ((ch == 8 || ch == 127) && g_buf_len > 0) g_buf[--g_buf_len] = 0;
                else if (ch == '\r' || ch == '\n') {
                    if (g_buf_len < AIX_MAX_BUF - 2) { g_buf[g_buf_len++] = '\n'; g_buf[g_buf_len] = 0; }
                } else if (ch >= 32 && ch <= 126 && g_buf_len < AIX_MAX_BUF - 2) {
                    g_buf[g_buf_len++] = (char)ch; g_buf[g_buf_len] = 0;
                }
                render_ide(win);
            }
        }
    }
    if (rx_h >= 0) amiga_rexx_port_close(rx_h);
    amiga_wb_win_close(win);
    return 0;
}
