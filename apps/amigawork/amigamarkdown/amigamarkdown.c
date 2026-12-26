/* Clean-room AmigaMarkdown 1.0 — Markdown viewer & HTML/text converter (MC68060). */
#define _POSIX_C_SOURCE 200809L
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <amigaos68k/amiga_lvo.h>
#include "bp_font_cp437.h"

static uint32_t md_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL);
}

static char *read_all(const char *path, size_t *out_len) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    if (sz < 0) sz = 0;
    if (sz > 1024 * 1024) sz = 1024 * 1024;
    fseek(fp, 0, SEEK_SET);
    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) { fclose(fp); return NULL; }
    size_t n = fread(buf, 1, (size_t)sz, fp);
    buf[n] = 0;
    fclose(fp);
    if (out_len) *out_len = n;
    return buf;
}

static void print_html_esc(const char *s, size_t len) {
    for (size_t i = 0; i < len; i++) {
        char c = s[i];
        if (c == '&') fputs("&amp;", stdout);
        else if (c == '<') fputs("&lt;", stdout);
        else if (c == '>') fputs("&gt;", stdout);
        else fputc(c, stdout);
    }
}

static void md_to_html(const char *md, size_t len) {
    puts("<!DOCTYPE html><html><body>");
    int in_code = 0;
    size_t pos = 0;
    while (pos < len) {
        const char *nl = (const char *)memchr(md + pos, '\n', len - pos);
        size_t ll = nl ? (size_t)(nl - (md + pos)) : (len - pos);
        const char *ln = md + pos;
        pos = nl ? (size_t)(nl + 1 - md) : len;
        if (ll > 0 && ln[ll - 1] == '\r') ll--;
        if (ll >= 3 && memcmp(ln, "```", 3) == 0) {
            fputs(in_code ? "</pre>\n" : "<pre>\n", stdout);
            in_code = !in_code;
            continue;
        }
        if (in_code) { print_html_esc(ln, ll); fputc('\n', stdout); continue; }
        if (ll == 0) continue;
        if (ln[0] == '#') {
            int lvl = 0;
            while (lvl < 6 && (size_t)lvl < ll && ln[lvl] == '#') lvl++;
            if ((size_t)lvl < ll && ln[lvl] == ' ') {
                printf("<h%d>", lvl);
                print_html_esc(ln + lvl + 1, ll - (size_t)(lvl + 1));
                printf("</h%d>\n", lvl);
                continue;
            }
        }
        if (ll >= 2 && (ln[0] == '-' || ln[0] == '*') && ln[1] == ' ') {
            fputs("<li>", stdout); print_html_esc(ln + 2, ll - 2); fputs("</li>\n", stdout);
            continue;
        }
        if (ln[0] == '>' && (ll == 1 || ln[1] == ' ')) {
            fputs("<blockquote>", stdout);
            print_html_esc(ln + (ll > 1 ? 2 : 1), ll - (ll > 1 ? 2 : 1));
            fputs("</blockquote>\n", stdout);
            continue;
        }
        fputs("<p>", stdout); print_html_esc(ln, ll); fputs("</p>\n", stdout);
    }
    if (in_code) puts("</pre>");
    puts("</body></html>");
}

static void md_to_text(const char *md, size_t len) {
    size_t pos = 0;
    while (pos < len) {
        const char *nl = (const char *)memchr(md + pos, '\n', len - pos);
        size_t ll = nl ? (size_t)(nl - (md + pos)) : (len - pos);
        const char *ln = md + pos;
        pos = nl ? (size_t)(nl + 1 - md) : len;
        if (ll > 0 && ln[ll - 1] == '\r') ll--;
        if (ll >= 3 && memcmp(ln, "```", 3) == 0) continue;
        if (ln[0] == '#') {
            size_t k = 0;
            while (k < ll && ln[k] == '#') k++;
            if (k < ll && ln[k] == ' ') {
                fwrite(ln + k + 1, 1, ll - k - 1, stdout);
                fputc('\n', stdout);
                continue;
            }
        }
        fwrite(ln, 1, ll, stdout);
        fputc('\n', stdout);
    }
}

static void draw_glyph(uint32_t *fb, int fw, int fh, int x, int y, unsigned char ch, uint32_t fg) {
    if (ch < 32 || ch > 126) ch = ' ';
    const uint8_t *g = g_bp_ascii_8x16[ch - 32];
    for (int r = 0; r < 16; r++) {
        int py = y + r;
        if (py < 0 || py >= fh) continue;
        uint8_t bits = g[r];
        for (int c = 0; c < 8; c++) {
            int px = x + c;
            if (px < 0 || px >= fw) continue;
            if (bits & (0x80U >> c)) fb[py * fw + px] = fg;
        }
    }
}

static void draw_str(uint32_t *fb, int fw, int fh, int x, int y, const char *s, size_t n, uint32_t fg) {
    for (size_t i = 0; i < n && x + (int)i * 8 + 8 <= fw; i++) {
        draw_glyph(fb, fw, fh, x + (int)i * 8, y, (unsigned char)s[i], fg);
    }
}

int main(int argc, char **argv) {
    const char *file = NULL;
    int mode_html = 0, mode_text = 0, hold_ms = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--version") == 0) { puts("AmigaMarkdown 1.0 (MC68060, AmigaOS68k)"); return 0; }
        else if (strcmp(argv[i], "--to-html") == 0) mode_html = 1;
        else if (strcmp(argv[i], "--to-text") == 0) mode_text = 1;
        else if (strcmp(argv[i], "--hold-ms") == 0 && i + 1 < argc) hold_ms = atoi(argv[++i]);
        else if (argv[i][0] != '-') file = argv[i];
    }
    if (!file) file = "/sys/Samples/Web/sample.md";
    size_t len = 0;
    char *md = read_all(file, &len);
    if (!md) { fprintf(stderr, "AmigaMarkdown: cannot open %s\n", file); return 1; }
    if (mode_html) { md_to_html(md, len); free(md); return 0; }
    if (mode_text) { md_to_text(md, len); free(md); return 0; }

    const int W = 720, H = 460;
    int win = amiga_wb_win_open("AmigaMarkdown 1.0", W, H, 0);
    if (win < 0) { md_to_text(md, len); free(md); return 0; }
    uint32_t *fb = (uint32_t *)calloc((size_t)(W * H), 4);
    if (!fb) { amiga_wb_win_close(win); free(md); return 1; }

    int scroll = 0, dirty = 1, running = 1;
    uint32_t t0 = md_now_ms();
#ifdef __AMIGAOS68K_POSIX__
    char rx_port_name[32]; rx_port_name[0] = '\0';
    int rx_port = amiga_rexx_port_open("AMIGAMD", rx_port_name, sizeof(rx_port_name));
    if (rx_port >= 0) { printf("[AMIGAMD-AREXX] port='%s'\n", rx_port_name); fflush(stdout); }
#endif
    while (running) {
#ifdef __AMIGAOS68K_POSIX__
        if (rx_port >= 0) {
            char rx_cmd[256];
            int mid = amiga_rexx_port_poll(rx_port, rx_cmd, sizeof(rx_cmd));
            if (mid > 0) {
                char verb[32]; size_t vi = 0; const char *rp = rx_cmd;
                while (*rp == ' ' || *rp == '\t') rp++;
                while (*rp && *rp != ' ' && *rp != '\t' && vi + 1 < sizeof(verb)) verb[vi++] = (*rp >= 'a' && *rp <= 'z') ? (char)(*rp - 32) : *rp, rp++;
                verb[vi] = '\0';
                while (*rp == ' ' || *rp == '\t') rp++;
                char rres[256]; rres[0] = '\0'; int rrc = 0;
                if (strcmp(verb, "FILE") == 0) snprintf(rres, sizeof(rres), "%s", file);
                else if (strcmp(verb, "SIZE") == 0) snprintf(rres, sizeof(rres), "%lu", (unsigned long)len);
                else if (strcmp(verb, "SCROLL") == 0) {
                    int ns = atoi(rp); if (ns < 0) ns = 0;
                    scroll = ns; dirty = 1;
                    snprintf(rres, sizeof(rres), "OK %d", scroll);
                } else if (strcmp(verb, "VERSION") == 0) snprintf(rres, sizeof(rres), "AmigaMarkdown 1.0");
                else if (strcmp(verb, "QUIT") == 0) { running = 0; snprintf(rres, sizeof(rres), "OK"); }
                else if (strcmp(verb, "HELP") == 0) snprintf(rres, sizeof(rres), "FILE SIZE SCROLL VERSION QUIT HELP");
                else { snprintf(rres, sizeof(rres), "ERR unknown command: %s", verb); rrc = 10; }
                amiga_rexx_port_reply(rx_port, mid, rrc, rres);
            }
        }
#endif
        if (dirty) {
            for (int i = 0; i < W * H; i++) fb[i] = 0xFF121A28U;
            for (int y = 0; y < 24; y++) for (int x = 0; x < W; x++) fb[y * W + x] = 0xFF1F3654U;
            draw_str(fb, W, H, 8, 5, file, strlen(file), 0xFFFFFFFFU);

            size_t pos = 0; int line = 0, in_code = 0;
            while (pos < len) {
                const char *nl = (const char *)memchr(md + pos, '\n', len - pos);
                size_t ll = nl ? (size_t)(nl - (md + pos)) : (len - pos);
                const char *ln = md + pos;
                pos = nl ? (size_t)(nl + 1 - md) : len;
                if (ll > 0 && ln[ll - 1] == '\r') ll--;
                if (ll >= 3 && memcmp(ln, "```", 3) == 0) { in_code = !in_code; continue; }
                int dy = 32 + (line - scroll) * 16;
                line++;
                if (dy < 26 || dy + 14 >= H) continue;
                uint32_t col = 0xFFE2E8F0U;
                if (in_code) col = 0xFF9AE6B4U;
                else if (ll > 0 && ln[0] == '#') col = 0xFF63B3EDU;
                else if (ll > 0 && ln[0] == '>') col = 0xFFA0AEC0U;
                else if (ll >= 2 && (ln[0] == '-' || ln[0] == '*')) col = 0xFFF6E05EU;
                draw_str(fb, W, H, 12, dy, ln, ll, col);
            }
            amiga_wb_win_blit(win, fb, W, H);
            dirty = 0;
        }
        amiga_wb_event_t ev;
        if (amiga_wb_win_poll_event(win, &ev, 50) > 0) {
            if (ev.type == AMIGA_WB_EV_CLOSE) running = 0;
            else if (ev.type == AMIGA_WB_EV_KEY) {
                if (ev.code == 'j' || ev.code == 'J') { scroll += 2; dirty = 1; }
                else if (ev.code == 'k' || ev.code == 'K') { if (scroll > 0) scroll -= 2; dirty = 1; }
                else if (ev.code == 'q' || ev.code == 'Q') running = 0;
            }
        }
        if (hold_ms > 0 && (int)(md_now_ms() - t0) >= hold_ms) running = 0;
    }
#ifdef __AMIGAOS68K_POSIX__
    if (rx_port >= 0) amiga_rexx_port_close(rx_port);
#endif
    amiga_wb_win_close(win);
    free(fb);
    free(md);
    return 0;
}
