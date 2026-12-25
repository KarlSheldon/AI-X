/* Clean-room Borland Pascal 7.0 / Free Pascal classic blue IDE (/usr/bin/bp, /usr/bin/fp).
 * Dual renderer sharing one 96x34 CP437 cell buffer:
 *   - Workbench GUI mode (default): amiga_wb_win_open / blit / poll_event (768x544 ARGB)
 *   - VT100 TUI mode (--tui or headless fallback): ANSI 16-color terminal escapes
 */
#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "amigaos68k/amiga_lvo.h"
#include "bp_font_cp437.h"

#define COLS 96
#define ROWS 34
#define CELL_W 8
#define CELL_H 16
#define WIN_W (COLS * CELL_W) /* 768 */
#define WIN_H (ROWS * CELL_H) /* 544 */

#define MAX_LINES 1024
#define MAX_LINE_LEN 160
#define MAX_MSGS 256

/* Classic CGA/VGA 16-color Borland Pascal palette */
static const uint32_t g_pal[16] = {
    0xFF000000U, /* 0 Black */
    0xFF0000AAU, /* 1 Borland Blue */
    0xFF00AA00U, /* 2 Green */
    0xFF00AAAAU, /* 3 Cyan */
    0xFFAA0000U, /* 4 Red (hotkeys!) */
    0xFFAA00AAU, /* 5 Magenta */
    0xFFAA5500U, /* 6 Brown */
    0xFFAAAAAAU, /* 7 LightGray (menus/status) */
    0xFF555555U, /* 8 DarkGray (shadows) */
    0xFF5555FFU, /* 9 LightBlue */
    0xFF55FF55U, /* 10 LightGreen */
    0xFF55FFFFU, /* 11 LightCyan */
    0xFFFF5555U, /* 12 LightRed */
    0xFFFF55FFU, /* 13 LightMagenta */
    0xFFFFFF55U, /* 14 Yellow */
    0xFFFFFFFFU  /* 15 White */
};

enum {
    C_BLK = 0, C_BLU = 1, C_GRN = 2, C_CYN = 3, C_RED = 4, C_MAG = 5,
    C_BRN = 6, C_LGY = 7, C_DGY = 8, C_LBL = 9, C_LGN = 10, C_LCY = 11,
    C_LRD = 12, C_LMG = 13, C_YEL = 14, C_WHT = 15
};

typedef struct {
    uint8_t ch;
    uint8_t fg;
    uint8_t bg;
} cell_t;

typedef struct {
    cell_t grid[ROWS][COLS];
    uint32_t fb[WIN_W * WIN_H];
    char lines[MAX_LINES][MAX_LINE_LEN];
    int line_cnt;
    int cur_line;
    int cur_col;
    int scroll_y;
    char msgs[MAX_MSGS][128];
    int msg_cnt;
    int msg_scroll;
    int active_pane; /* 0=editor, 1=messages */
    int open_menu;   /* -1 none, 0..7 menu index */
    char file_path[256];
    char out_bin[256];
    bool is_fpc;
    bool mode_objfpc;
    bool target_posix;
    bool modified;
    bool running;
    bool dirty;
    bool tui_mode;
    int last_rc;
    int wb_win;
    int hold_ms;
    bool auto_compile;
    bool auto_run;
} ide_t;

static const char *g_menus[8] = {
    "File", "Edit", "Search", "Run", "Compile", "Options", "Window", "Help"
};
static const int g_menu_x[8] = { 3, 10, 17, 26, 32, 42, 52, 61 };

static const char *g_pas_kws[] = {
    "program", "unit", "interface", "implementation", "initialization", "finalization",
    "uses", "const", "type", "var", "out", "procedure", "function", "constructor",
    "destructor", "property", "read", "write", "begin", "end", "if", "then", "else",
    "case", "of", "for", "to", "downto", "do", "while", "repeat", "until", "with",
    "break", "continue", "exit", "and", "or", "xor", "not", "shl", "shr", "div",
    "mod", "in", "is", "as", "nil", "true", "false", "array", "record", "set",
    "file", "object", "class", "virtual", "override", "inherited", "forward",
    "external", "name", "inline", "asm", "public", "private", "protected", "string",
    "try", "except", "finally", "raise", "on", "generic", "specialize", "text",
    "writeln", "readln", "new", "dispose", "inc", "dec", "halt", "assign", "reset",
    "rewrite", "close", "length", "copy", "pos", "abs", "sqrt", "cos", "sin",
    NULL
};

static uint32_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000ULL + ts.tv_nsec / 1000000ULL);
}

static bool is_kw(const char *w) {
    for (int i = 0; g_pas_kws[i]; i++) {
        if (strcasecmp(g_pas_kws[i], w) == 0) return true;
    }
    return false;
}

static void put_ch(ide_t *st, int r, int c, uint8_t ch, uint8_t fg, uint8_t bg) {
    if (r < 0 || r >= ROWS || c < 0 || c >= COLS) return;
    st->grid[r][c].ch = ch;
    st->grid[r][c].fg = fg;
    st->grid[r][c].bg = bg;
}

static void put_str(ide_t *st, int r, int c, const char *s, uint8_t fg, uint8_t bg) {
    while (*s && c < COLS) {
        put_ch(st, r, c++, (uint8_t)*s++, fg, bg);
    }
}

static void fill_rect(ide_t *st, int r0, int c0, int r1, int c1, uint8_t ch, uint8_t fg, uint8_t bg) {
    for (int r = r0; r <= r1; r++) {
        for (int c = c0; c <= c1; c++) put_ch(st, r, c, ch, fg, bg);
    }
}

static void draw_box(ide_t *st, int r0, int c0, int r1, int c1, bool dbl, uint8_t fg, uint8_t bg, const char *title) {
    uint8_t tl = dbl ? BP_CH_DTL : BP_CH_STL;
    uint8_t tr = dbl ? BP_CH_DTR : BP_CH_STR;
    uint8_t bl = dbl ? BP_CH_DBL : BP_CH_SBL;
    uint8_t br = dbl ? BP_CH_DBR : BP_CH_SBR;
    uint8_t hz = dbl ? BP_CH_DH : BP_CH_SH;
    uint8_t vt = dbl ? BP_CH_DV : BP_CH_SV;
    put_ch(st, r0, c0, tl, fg, bg);
    put_ch(st, r0, c1, tr, fg, bg);
    put_ch(st, r1, c0, bl, fg, bg);
    put_ch(st, r1, c1, br, fg, bg);
    for (int c = c0 + 1; c < c1; c++) { put_ch(st, r0, c, hz, fg, bg); put_ch(st, r1, c, hz, fg, bg); }
    for (int r = r0 + 1; r < r1; r++) { put_ch(st, r, c0, vt, fg, bg); put_ch(st, r, c1, vt, fg, bg); }
    if (title && title[0]) {
        int tl_len = (int)strlen(title) + 2;
        int tc = c0 + (c1 - c0 + 1 - tl_len) / 2;
        if (tc > c0 + 1) {
            put_ch(st, r0, tc, ' ', fg, bg);
            put_str(st, r0, tc + 1, title, fg, bg);
            put_ch(st, r0, tc + tl_len - 1, ' ', fg, bg);
        }
    }
}

static void add_msg(ide_t *st, const char *line) {
    if (st->msg_cnt >= MAX_MSGS) {
        for (int i = 0; i < MAX_MSGS - 1; i++) memcpy(st->msgs[i], st->msgs[i + 1], 128);
        st->msg_cnt = MAX_MSGS - 1;
    }
    snprintf(st->msgs[st->msg_cnt], 128, "%s", line);
    st->msg_cnt++;
}

static void load_file(ide_t *st, const char *path) {
    snprintf(st->file_path, sizeof(st->file_path), "%s", path);
    st->line_cnt = 0;
    st->cur_line = 0;
    st->cur_col = 0;
    st->scroll_y = 0;
    FILE *fp = fopen(path, "r");
    if (!fp) {
        snprintf(st->lines[0], MAX_LINE_LEN, "program Hello;");
        snprintf(st->lines[1], MAX_LINE_LEN, "{$MODE %s}", st->mode_objfpc ? "OBJFPC" : "TP");
        snprintf(st->lines[2], MAX_LINE_LEN, "begin");
        snprintf(st->lines[3], MAX_LINE_LEN, "  WriteLn('Hello from Borland Pascal 7.0 on MC68060!');");
        snprintf(st->lines[4], MAX_LINE_LEN, "end.");
        st->line_cnt = 5;
        return;
    }
    char buf[256];
    while (fgets(buf, sizeof(buf), fp) && st->line_cnt < MAX_LINES) {
        size_t l = strlen(buf);
        while (l > 0 && (buf[l - 1] == '\n' || buf[l - 1] == '\r')) buf[--l] = '\0';
        snprintf(st->lines[st->line_cnt++], MAX_LINE_LEN, "%s", buf);
    }
    fclose(fp);
    if (st->line_cnt == 0) { st->lines[0][0] = '\0'; st->line_cnt = 1; }
    st->modified = false;
}

static void save_file(ide_t *st) {
    if (!st->file_path[0]) snprintf(st->file_path, sizeof(st->file_path), "/tmp/untitled.pas");
    FILE *fp = fopen(st->file_path, "w");
    if (!fp) {
        add_msg(st, "Error: Could not save file.");
        return;
    }
    for (int i = 0; i < st->line_cnt; i++) {
        fputs(st->lines[i], fp);
        fputc('\n', fp);
    }
    fclose(fp);
    st->modified = false;
    char m[128];
    snprintf(m, sizeof(m), "Saved %.80s (%d lines).", st->file_path, st->line_cnt);
    add_msg(st, m);
    st->dirty = true;
}

static void do_compile(ide_t *st, bool and_run) {
    save_file(st);
    st->msg_cnt = 0;
    st->msg_scroll = 0;
    snprintf(st->out_bin, sizeof(st->out_bin), "/tmp/bp_ide_out");
    const char *comp = st->is_fpc ? "/usr/bin/fpc" : "/usr/bin/bpc";
    char cmd[640];
    snprintf(cmd, sizeof(cmd), "%s %s %s \"%s\" -o \"%s\" 2>&1",
             comp,
             st->mode_objfpc ? "-Mobjfpc" : "-Mtp",
             st->target_posix ? "-Tposix" : "-Tamiga",
             st->file_path, st->out_bin);
    char hdr[128];
    snprintf(hdr, sizeof(hdr), "Compiling: %.72s (%s / %s)",
             st->file_path,
             st->mode_objfpc ? "OBJFPC" : "TP",
             st->target_posix ? "POSIX" : "Amiga Hunk");
    add_msg(st, hdr);

    FILE *pp = popen(cmd, "r");
    int rc = -1;
    if (pp) {
        char buf[256];
        while (fgets(buf, sizeof(buf), pp)) {
            size_t l = strlen(buf);
            while (l > 0 && (buf[l - 1] == '\n' || buf[l - 1] == '\r')) buf[--l] = '\0';
            if (l > 0) add_msg(st, buf);
        }
        rc = pclose(pp);
    }
    st->last_rc = rc;
    if (rc == 0) {
        add_msg(st, "Compile successful: 0 error(s).");
        if (and_run) {
            add_msg(st, "--- Program Output ---");
            const char *run_path = st->out_bin;
            char pcmd[640];
            if (!st->target_posix) {
                snprintf(pcmd, sizeof(pcmd), "%s %s -Tposix \"%s\" -o /tmp/bp_ide_run >/dev/null 2>&1",
                         comp, st->mode_objfpc ? "-Mobjfpc" : "-Mtp", st->file_path);
                if (system(pcmd) == 0) run_path = "/tmp/bp_ide_run";
            }
            char rcmd[320];
            snprintf(rcmd, sizeof(rcmd), "\"%s\" 2>&1", run_path);
            FILE *rp = popen(rcmd, "r");
            if (rp) {
                char buf[256];
                while (fgets(buf, sizeof(buf), rp)) {
                    size_t l = strlen(buf);
                    while (l > 0 && (buf[l - 1] == '\n' || buf[l - 1] == '\r')) buf[--l] = '\0';
                    if (l > 0) add_msg(st, buf);
                }
                int rrc = pclose(rp);
                if (rrc != 0) st->last_rc = rrc;
            }
        }
    } else {
        add_msg(st, "Compile FAILED (press Enter on error line to jump).");
    }
    st->active_pane = 1;
    if (st->msg_cnt > 7) st->msg_scroll = st->msg_cnt - 7;
    st->dirty = true;
}

static void render_pascal_line(ide_t *st, int row, int c_start, int max_w, const char *s, bool is_cur_line) {
    int c = 0;
    int i = 0;
    int n = (int)strlen(s);
    uint8_t bg = is_cur_line ? C_CYN : C_BLU;
    if (is_cur_line) {
        for (int k = 0; k < max_w; k++) put_ch(st, row, c_start + k, ' ', C_BLK, bg);
    }
    while (i < n && c < max_w) {
        char ch = s[i];
        /* Comments { ... } and {$ ... } */
        if (ch == '{') {
            bool dir = (i + 1 < n && s[i + 1] == '$');
            uint8_t fg = dir ? C_LGN : C_LGY;
            while (i < n && c < max_w) {
                char cc = s[i++];
                put_ch(st, row, c_start + c++, (uint8_t)cc, fg, bg);
                if (cc == '}') break;
            }
            continue;
        }
        /* Line comment // */
        if (ch == '/' && i + 1 < n && s[i + 1] == '/') {
            while (i < n && c < max_w) put_ch(st, row, c_start + c++, (uint8_t)s[i++], C_LGY, bg);
            continue;
        }
        /* String literal '...' */
        if (ch == '\'') {
            put_ch(st, row, c_start + c++, '\'', C_LCY, bg);
            i++;
            while (i < n && c < max_w) {
                char cc = s[i++];
                put_ch(st, row, c_start + c++, (uint8_t)cc, C_LCY, bg);
                if (cc == '\'') break;
            }
            continue;
        }
        /* Numbers */
        if (isdigit((unsigned char)ch) || (ch == '$' && i + 1 < n && isxdigit((unsigned char)s[i + 1]))) {
            uint8_t fg = is_cur_line ? C_BLK : C_YEL;
            put_ch(st, row, c_start + c++, (uint8_t)s[i++], fg, bg);
            while (i < n && c < max_w && (isxdigit((unsigned char)s[i]) || s[i] == '.')) {
                put_ch(st, row, c_start + c++, (uint8_t)s[i++], fg, bg);
            }
            continue;
        }
        /* Identifiers & keywords */
        if (isalpha((unsigned char)ch) || ch == '_') {
            char w[64]; int wi = 0;
            int si = i;
            while (i < n && (isalnum((unsigned char)s[i]) || s[i] == '_')) {
                if (wi < 63) w[wi++] = s[i];
                i++;
            }
            w[wi] = '\0';
            uint8_t fg = is_cur_line ? C_BLK : (is_kw(w) ? C_WHT : C_YEL);
            for (int k = si; k < i && c < max_w; k++) put_ch(st, row, c_start + c++, (uint8_t)s[k], fg, bg);
            continue;
        }
        put_ch(st, row, c_start + c++, (uint8_t)ch, is_cur_line ? C_BLK : C_WHT, bg);
        i++;
    }
}

static void compose_screen(ide_t *st) {
    /* 1. Top menu bar (row 0) - classic LightGray with Red hotkeys */
    fill_rect(st, 0, 0, 0, COLS - 1, ' ', C_BLK, C_LGY);
    put_str(st, 0, 1, "\x20", C_GRN, C_LGY);
    for (int i = 0; i < 8; i++) {
        bool sel = (st->open_menu == i);
        uint8_t mbg = sel ? C_GRN : C_LGY;
        uint8_t mfg = sel ? C_BLK : C_BLK;
        put_ch(st, 0, g_menu_x[i] - 1, ' ', mfg, mbg);
        put_ch(st, 0, g_menu_x[i], (uint8_t)g_menus[i][0], sel ? C_YEL : C_RED, mbg);
        put_str(st, 0, g_menu_x[i] + 1, g_menus[i] + 1, mfg, mbg);
        put_ch(st, 0, g_menu_x[i] + (int)strlen(g_menus[i]), ' ', mfg, mbg);
    }
    char badge[32];
    snprintf(badge, sizeof(badge), "[%s:%s]",
             st->mode_objfpc ? "OBJFPC" : "TP7",
             st->target_posix ? "POSIX" : "AMIGA");
    put_str(st, 0, COLS - (int)strlen(badge) - 1, badge, C_BLU, C_LGY);

    /* 2. Editor pane (rows 1..22) - iconic Borland Blue (#0000AA)! */
    fill_rect(st, 1, 0, 22, COLS - 1, ' ', C_YEL, C_BLU);
    const char *bn = strrchr(st->file_path, '/');
    bn = bn ? bn + 1 : st->file_path;
    char title[64];
    snprintf(title, sizeof(title), "%.56s%s", bn[0] ? bn : "NONAME00.PAS", st->modified ? " *" : "");
    draw_box(st, 1, 0, 22, COLS - 1, true, st->active_pane == 0 ? C_WHT : C_LGY, C_BLU, title);
    /* Close box [■] and zoom/number badge */
    put_ch(st, 1, 2, '[', C_WHT, C_BLU);
    put_ch(st, 1, 3, BP_CH_BLOCK, C_LGN, C_BLU);
    put_ch(st, 1, 4, ']', C_WHT, C_BLU);
    put_str(st, 1, COLS - 6, " 1 ", C_WHT, C_BLU);
    /* Vertical scrollbar */
    put_ch(st, 2, COLS - 1, BP_CH_UP, C_BLU, C_CYN);
    for (int r = 3; r <= 20; r++) put_ch(st, r, COLS - 1, BP_CH_SHADE1, C_BLU, C_CYN);
    int thumb_r = 3 + (st->line_cnt > 1 ? (st->cur_line * 17) / st->line_cnt : 0);
    if (thumb_r > 20) thumb_r = 20;
    put_ch(st, thumb_r, COLS - 1, BP_CH_BLOCK, C_WHT, C_CYN);
    put_ch(st, 21, COLS - 1, BP_CH_DN, C_BLU, C_CYN);
    /* Cursor pos badge in bottom border */
    char pos[32];
    snprintf(pos, sizeof(pos), " %d:%d ", st->cur_line + 1, st->cur_col + 1);
    put_str(st, 22, 4, pos, C_WHT, C_BLU);

    /* Editor source lines */
    int ed_rows = 20;
    for (int i = 0; i < ed_rows; i++) {
        int li = st->scroll_y + i;
        if (li >= st->line_cnt) break;
        render_pascal_line(st, 2 + i, 2, COLS - 4, st->lines[li], (st->active_pane == 0 && li == st->cur_line));
    }

    /* 3. Messages / Output pane (rows 23..32) */
    fill_rect(st, 23, 0, 32, COLS - 1, ' ', C_WHT, C_BLU);
    draw_box(st, 23, 0, 32, COLS - 1, true, st->active_pane == 1 ? C_WHT : C_LGY, C_BLU, "Messages / Output");
    put_ch(st, 23, 2, '[', C_WHT, C_BLU);
    put_ch(st, 23, 3, BP_CH_BLOCK, C_LGN, C_BLU);
    put_ch(st, 23, 4, ']', C_WHT, C_BLU);
    int mr = 8;
    for (int i = 0; i < mr; i++) {
        int mi = st->msg_scroll + i;
        if (mi >= st->msg_cnt) break;
        uint8_t fg = C_WHT;
        if (strstr(st->msgs[mi], "PASSED") || strstr(st->msgs[mi], "successful")) fg = C_LGN;
        else if (strstr(st->msgs[mi], "Error:") || strstr(st->msgs[mi], "FAILED")) fg = C_LRD;
        else if (strstr(st->msgs[mi], "---")) fg = C_LCY;
        else if (strstr(st->msgs[mi], "Compiling:")) fg = C_YEL;
        char cut[COLS - 3];
        snprintf(cut, sizeof(cut), "%s", st->msgs[mi]);
        put_str(st, 24 + i, 2, cut, fg, C_BLU);
    }

    /* 4. Optional open drop-down menu */
    if (st->open_menu == 0) {
        fill_rect(st, 1, 2, 7, 19, ' ', C_BLK, C_LGY);
        draw_box(st, 1, 2, 7, 19, false, C_BLK, C_LGY, NULL);
        put_str(st, 2, 4, "New", C_BLK, C_LGY);
        put_str(st, 3, 4, "Open...     F3", C_BLK, C_LGY);
        put_str(st, 4, 4, "Save        F2", C_BLK, C_LGY);
        put_str(st, 5, 4, "Compile     F9", C_BLK, C_LGY);
        put_str(st, 6, 4, "Exit     Alt+X", C_BLK, C_LGY);
        for (int r = 2; r <= 8; r++) put_ch(st, r, 20, BP_CH_SHADE2, C_DGY, C_BLK);
        for (int c = 3; c <= 20; c++) put_ch(st, 8, c, BP_CH_SHADE2, C_DGY, C_BLK);
    }

    /* 5. Bottom status bar (row 33) - LightGray with Red hotkeys! */
    fill_rect(st, 33, 0, 33, COLS - 1, ' ', C_BLK, C_LGY);
    static const struct { const char *key; const char *lbl; } hints[] = {
        {"F1", " Help "}, {"F2", " Save "}, {"F6", " Pane "},
        {"F9", " Compile "}, {"Ctrl+F9", " Run "}, {"F10", " Menu "}, {NULL, NULL}
    };
    int sc = 1;
    for (int i = 0; hints[i].key; i++) {
        put_str(st, 33, sc, hints[i].key, C_RED, C_LGY); sc += (int)strlen(hints[i].key);
        put_str(st, 33, sc, hints[i].lbl, C_BLK, C_LGY); sc += (int)strlen(hints[i].lbl);
    }
    const char *brand = st->is_fpc ? "Free Pascal 3.2.2 MC68060" : "Borland Pascal 7.0 MC68060";
    put_str(st, 33, COLS - (int)strlen(brand) - 1, brand, C_BLU, C_LGY);
}

static void render_fb(ide_t *st) {
    for (int r = 0; r < ROWS; r++) {
        for (int c = 0; c < COLS; c++) {
            cell_t cl = st->grid[r][c];
            uint32_t fg = g_pal[cl.fg & 15];
            uint32_t bg = g_pal[cl.bg & 15];
            uint8_t rows[16];
            bp_glyph_rows(cl.ch, rows);
            int py = r * CELL_H;
            int px = c * CELL_W;
            for (int y = 0; y < CELL_H; y++) {
                uint8_t bits = rows[y];
                uint32_t *dst = st->fb + (py + y) * WIN_W + px;
                for (int x = 0; x < CELL_W; x++) {
                    dst[x] = (bits & (0x80U >> x)) ? fg : bg;
                }
            }
        }
    }
}

static void render_tui(ide_t *st) {
    printf("\033[H");
    int last_fg = -1, last_bg = -1;
    static const int afg[16] = {30,34,32,36,31,35,33,37,90,94,92,96,91,95,93,97};
    static const int abg[8]  = {40,44,42,46,41,45,43,47};
    for (int r = 0; r < ROWS; r++) {
        for (int c = 0; c < COLS; c++) {
            cell_t cl = st->grid[r][c];
            if (cl.fg != last_fg || cl.bg != last_bg) {
                printf("\033[%d;%dm", afg[cl.fg & 15], abg[cl.bg & 7]);
                last_fg = cl.fg; last_bg = cl.bg;
            }
            if (cl.ch >= 0x20 && cl.ch <= 0x7E) putchar(cl.ch);
            else fputs(bp_utf8_glyph(cl.ch), stdout);
        }
        printf("\033[0m\n");
        last_fg = last_bg = -1;
    }
    fflush(stdout);
}

static void handle_key(ide_t *st, uint32_t code, bool raw) {
    if (raw) {
        if (code == 0x4C) { /* Up */
            if (st->cur_line > 0) st->cur_line--;
            if (st->cur_line < st->scroll_y) st->scroll_y = st->cur_line;
        } else if (code == 0x4D) { /* Down */
            if (st->cur_line + 1 < st->line_cnt) st->cur_line++;
            if (st->cur_line >= st->scroll_y + 20) st->scroll_y = st->cur_line - 19;
        } else if (code == 0x4F) { if (st->cur_col > 0) st->cur_col--; }
        else if (code == 0x4E) { if (st->cur_col < (int)strlen(st->lines[st->cur_line])) st->cur_col++; }
        else if (code == 0x51) save_file(st);          /* F2 */
        else if (code == 0x55) st->active_pane ^= 1;   /* F6 */
        else if (code == 0x58) do_compile(st, true);   /* F9 -> compile & run */
        else if (code == 0x59) st->open_menu = (st->open_menu == 0) ? -1 : 0; /* F10 */
        st->dirty = true;
        return;
    }
    if (code == 27) { st->running = false; return; }
    if (st->active_pane == 0 && code >= 32 && code < 127) {
        char *ln = st->lines[st->cur_line];
        int l = (int)strlen(ln);
        if (l + 1 < MAX_LINE_LEN) {
            if (st->cur_col > l) st->cur_col = l;
            memmove(ln + st->cur_col + 1, ln + st->cur_col, (size_t)(l - st->cur_col + 1));
            ln[st->cur_col++] = (char)code;
            st->modified = true;
        }
    } else if (st->active_pane == 0 && (code == 8 || code == 127)) {
        char *ln = st->lines[st->cur_line];
        if (st->cur_col > 0) {
            int l = (int)strlen(ln);
            memmove(ln + st->cur_col - 1, ln + st->cur_col, (size_t)(l - st->cur_col + 1));
            st->cur_col--;
            st->modified = true;
        }
    }
    st->dirty = true;
}

static void handle_click(ide_t *st, int px, int py) {
    int col = px / CELL_W;
    int row = py / CELL_H;
    if (row == 0) {
        for (int i = 0; i < 8; i++) {
            int w = (int)strlen(g_menus[i]);
            if (col >= g_menu_x[i] - 1 && col <= g_menu_x[i] + w) {
                st->open_menu = (st->open_menu == i) ? -1 : i;
                st->dirty = true;
                return;
            }
        }
    } else if (row == 33) {
        if (col >= 25 && col <= 35) do_compile(st, false);
        else if (col >= 36 && col <= 47) do_compile(st, true);
        else if (col >= 9 && col <= 16) save_file(st);
    } else if (row >= 2 && row <= 21) {
        st->open_menu = -1;
        st->active_pane = 0;
        int li = st->scroll_y + (row - 2);
        if (li >= 0 && li < st->line_cnt) st->cur_line = li;
        st->dirty = true;
    } else if (row >= 24 && row <= 31) {
        st->open_menu = -1;
        st->active_pane = 1;
        st->dirty = true;
    }
}

int main(int argc, char **argv) {
    ide_t *st = (ide_t *)calloc(1, sizeof(ide_t));
    if (!st) return 1;

    const char *base = strrchr(argv[0], '/');
    base = base ? base + 1 : argv[0];
    st->is_fpc = (strcasecmp(base, "fp") == 0 || strstr(base, "fp") != NULL);
    st->mode_objfpc = st->is_fpc;
    st->target_posix = st->is_fpc;
    st->open_menu = -1;
    st->running = true;
    st->dirty = true;
    st->wb_win = -1;

    const char *open_file = NULL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--tui") == 0) st->tui_mode = true;
        else if (strcmp(argv[i], "--compile") == 0) st->auto_compile = true;
        else if (strcmp(argv[i], "--run") == 0) { st->auto_compile = true; st->auto_run = true; }
        else if (strcmp(argv[i], "--hold-ms") == 0 && i + 1 < argc) st->hold_ms = atoi(argv[++i]);
        else if (strcmp(argv[i], "--mode") == 0 && i + 1 < argc) {
            i++;
            st->mode_objfpc = (strcasecmp(argv[i], "objfpc") == 0);
        } else if (strcmp(argv[i], "--target") == 0 && i + 1 < argc) {
            i++;
            st->target_posix = (strcasecmp(argv[i], "posix") == 0);
        } else if (argv[i][0] != '-') {
            open_file = argv[i];
        }
    }

    if (!open_file) open_file = "/usr/share/bp7/examples/hello_bp7.pas";
    load_file(st, open_file);
    add_msg(st, st->is_fpc ? "Free Pascal 3.2.2 IDE ready (MC68060)." : "Borland Pascal 7.0 IDE ready (MC68060).");
    add_msg(st, "Keys: F2=Save  F6=Switch Pane  F9=Compile&Run  Esc=Quit");

    if (st->auto_compile) do_compile(st, st->auto_run);

    if (st->tui_mode) {
        compose_screen(st);
        render_tui(st);
        printf("[BP-IDE-READY] mode=tui file='%s' rc=%d\n", st->file_path, st->last_rc);
        fflush(stdout);
        int ret = (st->last_rc == 0) ? 0 : 1;
        free(st);
        return ret;
    }

    const char *wtitle = st->is_fpc ? "Free Pascal 3.2.2 IDE (MC68060)" : "Borland Pascal 7.0 IDE (MC68060)";
    st->wb_win = amiga_wb_win_open(wtitle, WIN_W, WIN_H, 0);
    if (st->wb_win < 0) {
        /* Headless fallback */
        compose_screen(st);
        render_tui(st);
        printf("[BP-IDE-READY] mode=headless file='%s' rc=%d\n", st->file_path, st->last_rc);
        fflush(stdout);
        int ret = (st->last_rc == 0) ? 0 : 1;
        free(st);
        return ret;
    }

    uint32_t t0 = now_ms();
    bool printed = false;
    while (st->running) {
        if (st->dirty) {
            compose_screen(st);
            render_fb(st);
            amiga_wb_win_blit(st->wb_win, st->fb, WIN_W, WIN_H);
            st->dirty = false;
            if (!printed) {
                printed = true;
                printf("[BP-IDE-READY] mode=gui file='%s' rc=%d\n", st->file_path, st->last_rc);
                fflush(stdout);
            }
        }
        amiga_wb_event_t ev;
        if (amiga_wb_win_poll_event(st->wb_win, &ev, 50) > 0) {
            if (ev.type == AMIGA_WB_EV_CLOSE) st->running = false;
            else if (ev.type == AMIGA_WB_EV_MOUSE_DOWN) handle_click(st, ev.x, ev.y);
            else if (ev.type == AMIGA_WB_EV_KEY) handle_key(st, ev.code, false);
            else if (ev.type == AMIGA_WB_EV_RAWKEY) handle_key(st, ev.code, true);
        }
        if (st->hold_ms > 0 && (int)(now_ms() - t0) >= st->hold_ms) st->running = false;
    }

    amiga_wb_win_close(st->wb_win);
    int ret = (st->last_rc == 0) ? 0 : 1;
    free(st);
    return ret;
}
