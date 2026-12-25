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

int main(int argc, char **argv) {
    const char *file = NULL;
    int do_info = 0, do_text = 0, hold_ms = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--version") == 0) { puts("AmigaPDF 1.0 (MC68060, AmigaOS68k)"); return 0; }
        else if (strcmp(argv[i], "--info") == 0) do_info = 1;
        else if (strcmp(argv[i], "--text") == 0) do_text = 1;
        else if (strcmp(argv[i], "--hold-ms") == 0 && i + 1 < argc) hold_ms = atoi(argv[++i]);
        else if (argv[i][0] != '-') file = argv[i];
    }
    if (!file) { puts("AmigaPDF 1.0 — usage: AmigaPDF [--info|--text|--hold-ms MS] <file.pdf>"); return 0; }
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
    int win = amiga_wb_win_open("AmigaPDF 1.0", W, H, 0);
    if (win < 0) { printf("PDF version=%s pages=%d size=%lu\n", ver, pages, (unsigned long)len); free(d); return 0; }
    uint32_t *fb = (uint32_t *)calloc((size_t)(W * H), 4);
    uint32_t *pic = (uint32_t *)malloc(640U * 400U * 4U);
    if (!fb) { amiga_wb_win_close(win); free(pic); free(d); return 1; }
    for (int i = 0; i < W * H; i++) fb[i] = 0xFF20242CU;
    for (int y = 0; y < 24; y++) for (int x = 0; x < W; x++) fb[y * W + x] = 0xFF1E3A5FU;
    char hdr[192];
    snprintf(hdr, sizeof(hdr), "PDF %s | %d page(s) | %lu B | %s", ver, pages, (unsigned long)len, file);
    draw_str(fb, W, H, 8, 5, hdr, 0xFFFFFFFFU);

    amiga_dt_info_t info;
    if (pic && amiga_dt_decode_argb(file, &info, pic, 640U * 400U * 4U) == 0 && info.w > 0 && info.h > 0) {
        int ox = (W - (int)info.w) / 2; if (ox < 8) ox = 8;
        int oy = 32;
        for (int j = 0; j < (int)info.h && oy + j < H; j++) {
            for (int i = 0; i < (int)info.w && ox + i < W; i++) {
                fb[(oy + j) * W + (ox + i)] = pic[j * (int)info.w + i];
            }
        }
    } else {
        draw_str(fb, W, H, 16, 48, "PDF raster preview unavailable; text strings follow.", 0xFFF6E05EU);
    }
    free(pic);
    amiga_wb_win_blit(win, fb, W, H);
    uint32_t t0 = p_now_ms();
    int running = 1;
    while (running) {
        amiga_wb_event_t ev;
        if (amiga_wb_win_poll_event(win, &ev, 50) > 0 && ev.type == AMIGA_WB_EV_CLOSE) running = 0;
        if (hold_ms > 0 && (int)(p_now_ms() - t0) >= hold_ms) running = 0;
    }
    amiga_wb_win_close(win);
    free(fb);
    free(d);
    return 0;
}
