/* Clean-room AmigaPDF 1.0 — PDF inspector, text extractor & Workbench previewer (MC68060). */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <amigaos68k/amiga_lvo.h>
#include "bp_font_cp437.h"

static uint32_t p_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL);
}

static unsigned char *read_all(const char *path, size_t *out_len) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    if (sz < 0) sz = 0;
    if (sz > 8 * 1024 * 1024) sz = 8 * 1024 * 1024;
    fseek(fp, 0, SEEK_SET);
    unsigned char *buf = (unsigned char *)malloc((size_t)sz + 1);
    if (!buf) { fclose(fp); return NULL; }
    size_t n = fread(buf, 1, (size_t)sz, fp);
    buf[n] = 0;
    fclose(fp);
    if (out_len) *out_len = n;
    return buf;
}

static void draw_str(uint32_t *fb, int fw, int fh, int x, int y, const char *s, uint32_t fg) {
    for (int i = 0; s[i] && x + i * 8 + 8 <= fw; i++) {
        unsigned char ch = (unsigned char)s[i];
        if (ch < 32 || ch > 126) ch = ' ';
        const uint8_t *g = g_bp_ascii_8x16[ch - 32];
        for (int r = 0; r < 16; r++) {
            int py = y + r; if (py < 0 || py >= fh) continue;
            for (int c = 0; c < 8; c++) {
                int px = x + i * 8 + c; if (px < 0 || px >= fw) continue;
                if (g[r] & (0x80U >> c)) fb[py * fw + px] = fg;
            }
        }
    }
}

static void pdf_stats(const unsigned char *d, size_t len, char *ver, size_t vcap, int *pages, char *title, size_t tcap) {
    snprintf(ver, vcap, "unknown");
    *pages = 0;
    title[0] = 0;
    if (len >= 8 && memcmp(d, "%PDF-", 5) == 0) {
        size_t k = 0;
        while (5 + k < len && k + 1 < vcap && d[5 + k] != '\r' && d[5 + k] != '\n') {
            ver[k] = (char)d[5 + k]; k++;
        }
        ver[k] = 0;
    }
    for (size_t i = 0; i + 11 < len; i++) {
        if ((memcmp(d + i, "/Type /Page", 11) == 0 || memcmp(d + i, "/Type/Page", 10) == 0) &&
            (i + 11 >= len || d[i + 11] != 's')) {
            (*pages)++;
        }
        if (!title[0] && memcmp(d + i, "/Title (", 8) == 0) {
            size_t j = i + 8, k = 0;
            while (j < len && d[j] != ')' && k + 1 < tcap) title[k++] = (char)d[j++];
            title[k] = 0;
        }
    }
    if (*pages < 1 && len >= 8 && memcmp(d, "%PDF-", 5) == 0) *pages = 1;
}

static void pdf_dump_text(const unsigned char *d, size_t len) {
    for (size_t i = 0; i < len; i++) {
        if (d[i] == '(' && i + 2 < len) {
            size_t j = i + 1, run = 0;
            char tmp[256];
            while (j < len && d[j] != ')' && run + 1 < sizeof(tmp)) {
                unsigned char c = d[j++];
                if (c == '\\' && j < len) c = d[j++];
                if (c >= 32 && c < 127) tmp[run++] = (char)c;
            }
            if (j < len && d[j] == ')' && run >= 3) {
                tmp[run] = 0;
                puts(tmp);
                i = j;
            }
        }
    }
}

#define PDF_MAX_LINES 256
static int pdf_collect_text(const unsigned char *d, size_t len, char lines[][96], int max_lines) {
    int cnt = 0;
    for (size_t i = 0; i < len && cnt < max_lines; i++) {
        if (d[i] == '(' && i + 2 < len) {
            size_t j = i + 1, run = 0;
            char tmp[96];
            while (j < len && d[j] != ')' && run + 1 < sizeof(tmp)) {
                unsigned char c = d[j++];
                if (c == '\\' && j < len) c = d[j++];
                if (c >= 32 && c < 127) tmp[run++] = (char)c;
            }
            if (j < len && d[j] == ')' && run >= 2) {
                tmp[run] = 0;
                memcpy(lines[cnt++], tmp, run + 1);
                i = j;
            }
        }
    }
    return cnt;
}

int main(int argc, char **argv) {
    const char *file = NULL;
    int do_info = 0, do_text = 0, hold_ms = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--version") == 0) { puts("AmigaPDF 1.1 (MC68060, AmigaOS68k)"); return 0; }
        else if (strcmp(argv[i], "--info") == 0) do_info = 1;
        else if (strcmp(argv[i], "--text") == 0) do_text = 1;
        else if (strcmp(argv[i], "--hold-ms") == 0 && i + 1 < argc) hold_ms = atoi(argv[++i]);
        else if (argv[i][0] != '-') file = argv[i];
    }
    if (!file) file = "/sys/Samples/Web/sample.pdf";
    size_t len = 0;
    unsigned char *d = read_all(file, &len);
    if (!d) { fprintf(stderr, "AmigaPDF: cannot open %s\n", file); return 1; }
    if (len < 5 || memcmp(d, "%PDF-", 5) != 0) {
        fprintf(stderr, "AmigaPDF: not a PDF file: %s\n", file);
        free(d);
        return 1;
    }
    char ver[16], title[128]; int pages = 0;
    pdf_stats(d, len, ver, sizeof(ver), &pages, title, sizeof(title));
    if (do_info || do_text) {
        if (do_info) printf("PDF version=%s pages=%d size=%lu title='%s'\n", ver, pages, (unsigned long)len, title);
        if (do_text) pdf_dump_text(d, len);
        free(d);
        return 0;
    }

    const int W = 680, H = 480;
    int win = amiga_wb_win_open("AmigaPDF 1.1", W, H, 0);
    if (win < 0) { printf("PDF version=%s pages=%d size=%lu\n", ver, pages, (unsigned long)len); free(d); return 0; }
    uint32_t *fb = (uint32_t *)calloc((size_t)(W * H), 4);
    uint32_t *pic = (uint32_t *)malloc(640U * 400U * 4U);
    char (*tlines)[96] = (char (*)[96])calloc(PDF_MAX_LINES, 96);
    if (!fb) { amiga_wb_win_close(win); free(tlines); free(pic); free(d); return 1; }

    amiga_dt_info_t info;
    memset(&info, 0, sizeof(info));
    int has_raster = (pic && amiga_dt_decode_argb(file, &info, pic, 640U * 400U * 4U) == 0 && info.w > 0 && info.h > 0);
    int nlines = tlines ? pdf_collect_text(d, len, tlines, PDF_MAX_LINES) : 0;
    int show_text = !has_raster;
    int scroll = 0, dirty = 1, running = 1, printed_ready = 0;
    uint32_t t0 = p_now_ms();
    char hdr[192];
    snprintf(hdr, sizeof(hdr), "PDF %s | %d page(s) | %lu B | %s", ver, pages, (unsigned long)len, file);
#ifdef __AMIGAOS68K_POSIX__
    char rx_port_name[32]; rx_port_name[0] = '\0';
    int rx_port = amiga_rexx_port_open("AMIGAPDF", rx_port_name, sizeof(rx_port_name));
    if (rx_port >= 0) { printf("[AMIGAPDF-AREXX] port='%s'\n", rx_port_name); fflush(stdout); }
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
                if (strcmp(verb, "INFO") == 0) snprintf(rres, sizeof(rres), "PDF %s pages=%d size=%lu", ver, pages, (unsigned long)len);
                else if (strcmp(verb, "FILE") == 0) snprintf(rres, sizeof(rres), "%s", file);
                else if (strcmp(verb, "PAGES") == 0) snprintf(rres, sizeof(rres), "%d", pages);
                else if (strcmp(verb, "MODE") == 0) {
                    if (rp[0] == 'T' || rp[0] == 't') show_text = 1;
                    else if (rp[0] == 'R' || rp[0] == 'r') show_text = 0;
                    else show_text = !show_text;
                    dirty = 1;
                    snprintf(rres, sizeof(rres), "%s", show_text ? "TEXT" : "RASTER");
                } else if (strcmp(verb, "SCROLL") == 0) {
                    int ns = atoi(rp); if (ns < 0) ns = 0;
                    if (nlines > 0 && ns >= nlines) ns = nlines - 1;
                    scroll = ns; dirty = 1;
                    snprintf(rres, sizeof(rres), "OK %d", scroll);
                } else if (strcmp(verb, "VERSION") == 0) snprintf(rres, sizeof(rres), "AmigaPDF 1.1");
                else if (strcmp(verb, "QUIT") == 0) { running = 0; snprintf(rres, sizeof(rres), "OK"); }
                else if (strcmp(verb, "HELP") == 0) snprintf(rres, sizeof(rres), "INFO FILE PAGES MODE SCROLL VERSION QUIT HELP");
                else { snprintf(rres, sizeof(rres), "ERR unknown command: %s", verb); rrc = 10; }
                amiga_rexx_port_reply(rx_port, mid, rrc, rres);
            }
        }
#endif
        if (dirty) {
            for (int i = 0; i < W * H; i++) fb[i] = 0xFF181E28U;
            for (int y = 0; y < 24; y++) for (int x = 0; x < W; x++) fb[y * W + x] = 0xFF1E3A5FU;
            draw_str(fb, W, H, 8, 4, hdr, 0xFFFFFFFFU);

            if (!show_text && has_raster) {
                int ox = (W - (int)info.w) / 2; if (ox < 8) ox = 8;
                int oy = 30;
                for (int j = 0; j < (int)info.h && oy + j < H - 22; j++) {
                    for (int i = 0; i < (int)info.w && ox + i < W; i++) {
                        fb[(oy + j) * W + (ox + i)] = pic[j * (int)info.w + i];
                    }
                }
            } else {
                if (title[0]) {
                    char tb[144];
                    snprintf(tb, sizeof(tb), "Title: %s", title);
                    draw_str(fb, W, H, 12, 30, tb, 0xFF63B3EDU);
                }
                int sy0 = title[0] ? 52 : 32;
                int vis = (H - 22 - sy0) / 18;
                if (nlines == 0) {
                    draw_str(fb, W, H, 12, sy0, "No uncompressed text strings found in this PDF.", 0xFFF6E05EU);
                } else {
                    for (int i = 0; i < vis && scroll + i < nlines; i++) {
                        draw_str(fb, W, H, 12, sy0 + i * 18, tlines[scroll + i], 0xFFE2E8F0U);
                    }
                }
            }

            for (int y = H - 22; y < H; y++) for (int x = 0; x < W; x++) fb[y * W + x] = 0xFF121822U;
            char st[128];
            snprintf(st, sizeof(st), "[%s] %d text line(s)  |  j/k:Scroll  t:Text/Raster  q/Esc:Quit",
                     show_text ? "TEXT" : "RASTER", nlines);
            draw_str(fb, W, H, 8, H - 19, st, 0xFF9AE6B4U);
            amiga_wb_win_blit(win, fb, W, H);
            dirty = 0;
            if (!printed_ready) {
                printed_ready = 1;
                puts("[AMIGAPDF-READY]");
                fflush(stdout);
                t0 = p_now_ms();
            }
        }
        amiga_wb_event_t ev;
        if (amiga_wb_win_poll_event(win, &ev, 50) > 0) {
            if (ev.type == AMIGA_WB_EV_CLOSE) running = 0;
            else if (ev.type == AMIGA_WB_EV_KEY) {
                if (ev.code == 'q' || ev.code == 'Q' || ev.code == 27) running = 0;
                else if (ev.code == 't' || ev.code == 'T') { show_text = !show_text; dirty = 1; }
                else if ((ev.code == 'j' || ev.code == 'J') && scroll + 1 < nlines) { scroll += 2; dirty = 1; }
                else if ((ev.code == 'k' || ev.code == 'K') && scroll > 0) { scroll = scroll > 2 ? scroll - 2 : 0; dirty = 1; }
            } else if (ev.type == AMIGA_WB_EV_RAWKEY) {
                if (ev.code == 0x4D && scroll + 1 < nlines) { scroll += 2; dirty = 1; }
                else if (ev.code == 0x4C && scroll > 0) { scroll = scroll > 2 ? scroll - 2 : 0; dirty = 1; }
            }
        }
        if (hold_ms > 0 && (int)(p_now_ms() - t0) >= hold_ms) running = 0;
    }
#ifdef __AMIGAOS68K_POSIX__
    if (rx_port >= 0) amiga_rexx_port_close(rx_port);
#endif
    amiga_wb_win_close(win);
    free(tlines);
    free(pic);
    free(fb);
    free(d);
    return 0;
}
