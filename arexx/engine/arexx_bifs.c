#include "arexx_int.h"

/* Clean-room ARexx 1.15 Built-in Functions (100+ BIFs), rexxsupport.library & rexxmathlib.library */

/* IEEE-754 double math functions exported by kickstart/libs/math_libs.c */
extern uint64_t idb_IEEEDPFloor(uint32_t hi, uint32_t lo);
extern uint64_t idb_IEEEDPCeil(uint32_t hi, uint32_t lo);
extern uint64_t idt_IEEEDPSin(uint32_t hi, uint32_t lo);
extern uint64_t idt_IEEEDPCos(uint32_t hi, uint32_t lo);
extern uint64_t idt_IEEEDPTan(uint32_t hi, uint32_t lo);
extern uint64_t idt_IEEEDPAsin(uint32_t hi, uint32_t lo);
extern uint64_t idt_IEEEDPAcos(uint32_t hi, uint32_t lo);
extern uint64_t idt_IEEEDPAtan(uint32_t hi, uint32_t lo);
extern uint64_t idt_IEEEDPSinh(uint32_t hi, uint32_t lo);
extern uint64_t idt_IEEEDPCosh(uint32_t hi, uint32_t lo);
extern uint64_t idt_IEEEDPTanh(uint32_t hi, uint32_t lo);
extern uint64_t idt_IEEEDPExp(uint32_t hi, uint32_t lo);
extern uint64_t idt_IEEEDPLog(uint32_t hi, uint32_t lo);
extern uint64_t idt_IEEEDPLog10(uint32_t hi, uint32_t lo);
extern uint64_t idt_IEEEDPSqrt(uint32_t hi, uint32_t lo);
extern uint64_t idt_IEEEDPPow(uint32_t eh, uint32_t el, uint32_t bh, uint32_t bl);

static double call_math1(uint64_t (*fn)(uint32_t, uint32_t), double x) {
    uint64_t bx = 0; k68_memcpy(&bx, &x, 8);
    uint64_t br = fn((uint32_t)(bx >> 32), (uint32_t)(bx & 0xFFFFFFFFU));
    double r = 0.0; k68_memcpy(&r, &br, 8);
    return r;
}
static double call_pow(double base, double exp) {
    uint64_t bb = 0, be = 0;
    k68_memcpy(&bb, &base, 8);
    k68_memcpy(&be, &exp, 8);
    uint64_t br = idt_IEEEDPPow((uint32_t)(be >> 32), (uint32_t)(be & 0xFFFFFFFFU),
                                (uint32_t)(bb >> 32), (uint32_t)(bb & 0xFFFFFFFFU));
    double r = 0.0; k68_memcpy(&r, &br, 8);
    return r;
}

static char to_up(char c) { return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c; }
static char to_lo(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }
static int  is_ws(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
static int  hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}
static const char HEX_DIGITS[] = "0123456789ABCDEF";

static double arg_num(int argc, char **argv, int idx, double def) {
    if (idx >= argc || !argv[idx][0]) return def;
    double v = def;
    return rx_is_num(argv[idx], &v) ? v : def;
}
static long arg_int(int argc, char **argv, int idx, long def) {
    if (idx >= argc || !argv[idx][0]) return def;
    double v = (double)def;
    return rx_is_num(argv[idx], &v) ? (long)v : def;
}
static const char *arg_str(int argc, char **argv, int idx) {
    return (idx < argc && argv[idx]) ? argv[idx] : "";
}

/* ==================== Data Stack (PUSH/QUEUE/PULL/QUEUED) ==================== */
static char *g_queue[RX_MAX_QUEUE];
static int   g_qcount = 0;

void rx_queue_push(const char *s) {
    char *copy = (char *)k68_malloc(k68_strlen(s) + 1);
    if (!copy) return;
    k68_strcpy(copy, s);
    if (g_qcount >= RX_MAX_QUEUE) { k68_free(g_queue[g_qcount - 1]); g_qcount--; }
    for (int i = g_qcount; i > 0; i--) g_queue[i] = g_queue[i - 1];
    g_queue[0] = copy;
    g_qcount++;
}
void rx_queue_append(const char *s) {
    if (g_qcount >= RX_MAX_QUEUE) return;
    char *copy = (char *)k68_malloc(k68_strlen(s) + 1);
    if (!copy) return;
    k68_strcpy(copy, s);
    g_queue[g_qcount++] = copy;
}
int rx_queue_pull(char *out, size_t osz) {
    if (g_qcount <= 0) { if (out && osz) out[0] = '\0'; return 0; }
    if (out && osz) k68_strncpy(out, g_queue[0], osz);
    k68_free(g_queue[0]);
    for (int i = 0; i + 1 < g_qcount; i++) g_queue[i] = g_queue[i + 1];
    g_qcount--;
    return 1;
}
int rx_queue_count(void) { return g_qcount; }

/* ==================== Logical File Table (OPEN/CLOSE/READLN/...) ==================== */
#define RX_FILE_CAP 8192
typedef struct {
    int   used;
    char  logical[24];
    char  path[128];
    char  mode; /* 'R','W','A' */
    char *buf;
    int   len;
    int   pos;
    int   dirty;
} rx_file_t;
static rx_file_t g_rx_files[RX_MAX_FILES];

static rx_file_t *find_rx_file(const char *logical) {
    for (int i = 0; i < RX_MAX_FILES; i++) {
        if (g_rx_files[i].used && k68_stricmp(g_rx_files[i].logical, logical) == 0) return &g_rx_files[i];
    }
    return NULL;
}
static int flush_rx_file(rx_file_t *f) {
    if (!f || !f->dirty || !f->buf) return 0;
    int rc = vfs_write_all(f->path, f->buf, (uint32_t)f->len);
    if (rc == 0) f->dirty = 0;
    return rc;
}
void rx_files_reset(void) {
    for (int i = 0; i < RX_MAX_FILES; i++) {
        if (g_rx_files[i].used) {
            flush_rx_file(&g_rx_files[i]);
            if (g_rx_files[i].buf) k68_free(g_rx_files[i].buf);
            g_rx_files[i].buf = NULL;
            g_rx_files[i].used = 0;
        }
    }
}

/* ==================== User Exec MsgPorts (rexxsupport OPENPORT/GETPKT/REPLY) ==================== */
typedef struct {
    int             used;
    char            name[32];
    struct MsgPort *port;
} rx_uport_t;
static rx_uport_t g_uports[RX_MAX_USER_PORTS];

static uint32_t g_rng_state = 0x12345678U;
static uint32_t rx_rand_next(void) {
    g_rng_state = g_rng_state * 1103515245U + 12345U;
    return (g_rng_state >> 1) & 0x7FFFFFFFU;
}

/* Word helpers */
static int word_locate(const char *s, int target, const char **start, int *wlen) {
    int idx = 0;
    const char *p = s;
    while (*p) {
        while (*p && is_ws(*p)) p++;
        if (!*p) break;
        idx++;
        const char *ws = p;
        while (*p && !is_ws(*p)) p++;
        if (idx == target) {
            if (start) *start = ws;
            if (wlen)  *wlen = (int)(p - ws);
            return 1;
        }
    }
    return 0;
}
static int word_count(const char *s) {
    int c = 0;
    const char *p = s;
    while (*p) {
        while (*p && is_ws(*p)) p++;
        if (!*p) break;
        c++;
        while (*p && !is_ws(*p)) p++;
    }
    return c;
}
static int word_pos(const char *phrase, const char *str, int start_w) {
    int pw = word_count(phrase);
    int sw = word_count(str);
    if (pw == 0 || sw < pw) return 0;
    if (start_w < 1) start_w = 1;
    for (int i = start_w; i + pw - 1 <= sw; i++) {
        int ok = 1;
        for (int k = 0; k < pw; k++) {
            const char *ps = NULL, *ss = NULL; int pl = 0, sl = 0;
            word_locate(phrase, 1 + k, &ps, &pl);
            word_locate(str, i + k, &ss, &sl);
            if (pl != sl || k68_memcmp(ps, ss, (size_t)pl) != 0) { ok = 0; break; }
        }
        if (ok) return i;
    }
    return 0;
}

static void put_pad(char *out, size_t osz, int n, char pad) {
    int cur = (int)k68_strlen(out);
    while (n > 0 && cur + 1 < (int)osz) { out[cur++] = pad; n--; }
    out[cur] = '\0';
}
static void put_ch(char *out, size_t osz, int *oi, char c) {
    if (*oi + 1 < (int)osz) out[(*oi)++] = c;
    out[*oi] = '\0';
}

/* ==================== String BIFs ==================== */
static int bif_string(const char *fn, int argc, char **argv, char *out, size_t osz) {
    const char *a0 = arg_str(argc, argv, 0);
    const char *a1 = arg_str(argc, argv, 1);
    const char *a2 = arg_str(argc, argv, 2);
    const char *a3 = arg_str(argc, argv, 3);
    int l0 = (int)k68_strlen(a0), l1 = (int)k68_strlen(a1);

    if (k68_strcmp(fn, "LENGTH") == 0) { k68_snprintf(out, osz, "%d", l0); return 1; }
    if (k68_strcmp(fn, "UPPER") == 0) {
        k68_strncpy(out, a0, osz); rx_str_upper(out); return 1;
    }
    if (k68_strcmp(fn, "LOWER") == 0) {
        size_t i = 0; for (; a0[i] && i + 1 < osz; i++) out[i] = to_lo(a0[i]);
        out[i] = '\0'; return 1;
    }
    if (k68_strcmp(fn, "REVERSE") == 0) {
        int n = l0 < (int)osz - 1 ? l0 : (int)osz - 1;
        for (int i = 0; i < n; i++) out[i] = a0[l0 - 1 - i];
        out[n] = '\0'; return 1;
    }
    if (k68_strcmp(fn, "TRIM") == 0) {
        k68_strncpy(out, a0, osz);
        size_t n = k68_strlen(out);
        while (n > 0 && out[n - 1] == ' ') out[--n] = '\0';
        return 1;
    }
    if (k68_strcmp(fn, "STRIP") == 0) {
        char opt = (argc >= 2 && a1[0]) ? to_up(a1[0]) : 'B';
        char pch = (argc >= 3 && a2[0]) ? a2[0] : ' ';
        const char *s = a0, *e = a0 + l0;
        if (opt == 'B' || opt == 'L') while (s < e && *s == pch) s++;
        if (opt == 'B' || opt == 'T') while (e > s && *(e - 1) == pch) e--;
        int n = (int)(e - s); if (n >= (int)osz) n = (int)osz - 1;
        k68_memcpy(out, s, (size_t)n); out[n] = '\0'; return 1;
    }
    if (k68_strcmp(fn, "LEFT") == 0) {
        int n = (int)arg_int(argc, argv, 1, 0); if (n < 0) n = 0;
        char pad = (argc >= 3 && a2[0]) ? a2[0] : ' ';
        int cp = l0 < n ? l0 : n; if (cp >= (int)osz) cp = (int)osz - 1;
        k68_memcpy(out, a0, (size_t)cp); out[cp] = '\0';
        if (n > cp) put_pad(out, osz, n - cp, pad);
        return 1;
    }
    if (k68_strcmp(fn, "RIGHT") == 0) {
        int n = (int)arg_int(argc, argv, 1, 0); if (n < 0) n = 0;
        char pad = (argc >= 3 && a2[0]) ? a2[0] : ' ';
        out[0] = '\0';
        if (n > l0) { put_pad(out, osz, n - l0, pad); k68_strncpy(out + k68_strlen(out), a0, osz - k68_strlen(out)); }
        else { int off = l0 - n; int cp = n < (int)osz - 1 ? n : (int)osz - 1; k68_memcpy(out, a0 + off, (size_t)cp); out[cp] = '\0'; }
        return 1;
    }
    if (k68_strcmp(fn, "CENTER") == 0 || k68_strcmp(fn, "CENTRE") == 0) {
        int n = (int)arg_int(argc, argv, 1, 0); if (n < 0) n = 0;
        char pad = (argc >= 3 && a2[0]) ? a2[0] : ' ';
        out[0] = '\0';
        if (n <= l0) { int off = (l0 - n) / 2; int cp = n < (int)osz - 1 ? n : (int)osz - 1; k68_memcpy(out, a0 + off, (size_t)cp); out[cp] = '\0'; }
        else { int left = (n - l0) / 2, right = n - l0 - left; put_pad(out, osz, left, pad); size_t cur = k68_strlen(out); int cp = l0 < (int)(osz - 1 - cur) ? l0 : (int)(osz - 1 - cur); k68_memcpy(out + cur, a0, (size_t)cp); out[cur + cp] = '\0'; put_pad(out, osz, right, pad); }
        return 1;
    }
    if (k68_strcmp(fn, "SUBSTR") == 0) {
        int pos = (int)arg_int(argc, argv, 1, 1); if (pos < 1) pos = 1;
        int n = (argc >= 3 && a2[0]) ? (int)arg_int(argc, argv, 2, l0) : (l0 - pos + 1);
        if (n < 0) n = 0;
        char pad = (argc >= 4 && a3[0]) ? a3[0] : ' ';
        int oi = 0; out[0] = '\0';
        for (int i = 0; i < n; i++) {
            int idx = pos - 1 + i;
            put_ch(out, osz, &oi, (idx >= 0 && idx < l0) ? a0[idx] : pad);
        }
        return 1;
    }
    if (k68_strcmp(fn, "COPIES") == 0) {
        int n = (int)arg_int(argc, argv, 1, 0); out[0] = '\0';
        size_t cur = 0;
        for (int i = 0; i < n && l0 > 0 && cur + (size_t)l0 < osz; i++) {
            k68_memcpy(out + cur, a0, (size_t)l0); cur += (size_t)l0; out[cur] = '\0';
        }
        return 1;
    }
    if (k68_strcmp(fn, "ABBREV") == 0) {
        int minl = (argc >= 3 && a2[0]) ? (int)arg_int(argc, argv, 2, l1) : l1;
        int ok = (l1 >= minl && l1 <= l0 && k68_memcmp(a0, a1, (size_t)l1) == 0);
        k68_strcpy(out, ok ? "1" : "0"); return 1;
    }
    if (k68_strcmp(fn, "COMPARE") == 0) {
        char pad = (argc >= 3 && a2[0]) ? a2[0] : ' ';
        int mx = l0 > l1 ? l0 : l1;
        for (int i = 0; i < mx; i++) {
            char c0 = i < l0 ? a0[i] : pad;
            char c1 = i < l1 ? a1[i] : pad;
            if (c0 != c1) { k68_snprintf(out, osz, "%d", i + 1); return 1; }
        }
        k68_strcpy(out, "0"); return 1;
    }
    if (k68_strcmp(fn, "COMPRESS") == 0) {
        const char *rm = (argc >= 2) ? a1 : " ";
        int oi = 0; out[0] = '\0';
        for (int i = 0; i < l0; i++) {
            if (!k68_strchr(rm, a0[i])) put_ch(out, osz, &oi, a0[i]);
        }
        return 1;
    }
    if (k68_strcmp(fn, "POS") == 0) {
        int start = (int)arg_int(argc, argv, 2, 1); if (start < 1) start = 1;
        if (start - 1 >= l1 || l0 == 0) { k68_strcpy(out, "0"); return 1; }
        const char *f = k68_strstr(a1 + (start - 1), a0);
        k68_snprintf(out, osz, "%d", f ? (int)(f - a1) + 1 : 0); return 1;
    }
    if (k68_strcmp(fn, "INDEX") == 0) {
        /* ARexx INDEX(haystack, needle [, start]) — reversed arg order vs POS */
        int start = (int)arg_int(argc, argv, 2, 1); if (start < 1) start = 1;
        if (start - 1 >= l0 || l1 == 0) { k68_strcpy(out, "0"); return 1; }
        const char *f = k68_strstr(a0 + (start - 1), a1);
        k68_snprintf(out, osz, "%d", f ? (int)(f - a0) + 1 : 0); return 1;
    }
    if (k68_strcmp(fn, "LASTPOS") == 0) {
        int start = (argc >= 3 && a2[0]) ? (int)arg_int(argc, argv, 2, l1) : l1;
        if (l0 == 0 || start < 1) { k68_strcpy(out, "0"); return 1; }
        if (start > l1) start = l1;
        for (int i = start - l0; i >= 0; i--) {
            if (k68_memcmp(a1 + i, a0, (size_t)l0) == 0) { k68_snprintf(out, osz, "%d", i + 1); return 1; }
        }
        k68_strcpy(out, "0"); return 1;
    }
    if (k68_strcmp(fn, "INSERT") == 0) {
        int n = (int)arg_int(argc, argv, 2, 0); if (n < 0) n = 0;
        int len = (argc >= 4 && a3[0]) ? (int)arg_int(argc, argv, 3, l0) : l0;
        char pad = (argc >= 5 && argv[4][0]) ? argv[4][0] : ' ';
        int oi = 0; out[0] = '\0';
        for (int i = 0; i < n; i++) put_ch(out, osz, &oi, i < l1 ? a1[i] : pad);
        for (int i = 0; i < len; i++) put_ch(out, osz, &oi, i < l0 ? a0[i] : pad);
        for (int i = n; i < l1; i++) put_ch(out, osz, &oi, a1[i]);
        return 1;
    }
    if (k68_strcmp(fn, "OVERLAY") == 0) {
        int n = (int)arg_int(argc, argv, 2, 1); if (n < 1) n = 1;
        int len = (argc >= 4 && a3[0]) ? (int)arg_int(argc, argv, 3, l0) : l0;
        char pad = (argc >= 5 && argv[4][0]) ? argv[4][0] : ' ';
        int total = l1 > (n - 1 + len) ? l1 : (n - 1 + len);
        int oi = 0; out[0] = '\0';
        for (int i = 0; i < total; i++) {
            if (i >= n - 1 && i < n - 1 + len) {
                int j = i - (n - 1);
                put_ch(out, osz, &oi, j < l0 ? a0[j] : pad);
            } else {
                put_ch(out, osz, &oi, i < l1 ? a1[i] : pad);
            }
        }
        return 1;
    }
    if (k68_strcmp(fn, "DELSTR") == 0) {
        int n = (int)arg_int(argc, argv, 1, 1); if (n < 1) n = 1;
        int len = (argc >= 3 && a2[0]) ? (int)arg_int(argc, argv, 2, l0) : (l0 - n + 1);
        int oi = 0; out[0] = '\0';
        for (int i = 0; i < l0; i++) {
            if (i >= n - 1 && i < n - 1 + len) continue;
            put_ch(out, osz, &oi, a0[i]);
        }
        return 1;
    }
    if (k68_strcmp(fn, "SPACE") == 0) {
        int gap = (argc >= 2 && a1[0]) ? (int)arg_int(argc, argv, 1, 1) : 1;
        if (gap < 0) gap = 0;
        char pad = (argc >= 3 && a2[0]) ? a2[0] : ' ';
        int wc = word_count(a0), oi = 0; out[0] = '\0';
        for (int w = 1; w <= wc; w++) {
            if (w > 1) for (int g = 0; g < gap; g++) put_ch(out, osz, &oi, pad);
            const char *ws = NULL; int wl = 0;
            word_locate(a0, w, &ws, &wl);
            for (int k = 0; k < wl; k++) put_ch(out, osz, &oi, ws[k]);
        }
        return 1;
    }
    if (k68_strcmp(fn, "TRANSLATE") == 0) {
        if (argc == 1) { k68_strncpy(out, a0, osz); rx_str_upper(out); return 1; }
        int l2 = (int)k68_strlen(a2);
        char pad = (argc >= 4 && a3[0]) ? a3[0] : ' ';
        int oi = 0; out[0] = '\0';
        for (int i = 0; i < l0; i++) {
            const char *f = l2 ? k68_strchr(a2, a0[i]) : NULL;
            if (f) { int idx = (int)(f - a2); put_ch(out, osz, &oi, idx < l1 ? a1[idx] : pad); }
            else put_ch(out, osz, &oi, a0[i]);
        }
        return 1;
    }
    if (k68_strcmp(fn, "VERIFY") == 0) {
        int match = (argc >= 3 && to_up(a2[0]) == 'M') ? 1 : 0;
        int start = (int)arg_int(argc, argv, 3, 1); if (start < 1) start = 1;
        for (int i = start - 1; i < l0; i++) {
            int in = (k68_strchr(a1, a0[i]) != NULL);
            if ((match && in) || (!match && !in)) { k68_snprintf(out, osz, "%d", i + 1); return 1; }
        }
        k68_strcpy(out, "0"); return 1;
    }
    if (k68_strcmp(fn, "WORDS") == 0) { k68_snprintf(out, osz, "%d", word_count(a0)); return 1; }
    if (k68_strcmp(fn, "WORD") == 0) {
        int n = (int)arg_int(argc, argv, 1, 1);
        const char *ws = NULL; int wl = 0;
        if (!word_locate(a0, n, &ws, &wl)) { out[0] = '\0'; return 1; }
        if (wl >= (int)osz) wl = (int)osz - 1;
        k68_memcpy(out, ws, (size_t)wl); out[wl] = '\0'; return 1;
    }
    if (k68_strcmp(fn, "WORDINDEX") == 0) {
        int n = (int)arg_int(argc, argv, 1, 1);
        const char *ws = NULL; int wl = 0;
        k68_snprintf(out, osz, "%d", word_locate(a0, n, &ws, &wl) ? (int)(ws - a0) + 1 : 0); return 1;
    }
    if (k68_strcmp(fn, "WORDLENGTH") == 0) {
        int n = (int)arg_int(argc, argv, 1, 1);
        const char *ws = NULL; int wl = 0;
        k68_snprintf(out, osz, "%d", word_locate(a0, n, &ws, &wl) ? wl : 0); return 1;
    }
    if (k68_strcmp(fn, "SUBWORD") == 0) {
        int n = (int)arg_int(argc, argv, 1, 1);
        int wc = word_count(a0);
        int cnt = (argc >= 3 && a2[0]) ? (int)arg_int(argc, argv, 2, wc) : (wc - n + 1);
        out[0] = '\0'; int oi = 0;
        for (int i = 0; i < cnt && n + i <= wc; i++) {
            const char *ws = NULL; int wl = 0;
            if (!word_locate(a0, n + i, &ws, &wl)) break;
            if (i > 0) put_ch(out, osz, &oi, ' ');
            for (int k = 0; k < wl; k++) put_ch(out, osz, &oi, ws[k]);
        }
        return 1;
    }
    if (k68_strcmp(fn, "DELWORD") == 0) {
        int n = (int)arg_int(argc, argv, 1, 1);
        int wc = word_count(a0);
        int cnt = (argc >= 3 && a2[0]) ? (int)arg_int(argc, argv, 2, wc) : (wc - n + 1);
        out[0] = '\0'; int oi = 0, first = 1;
        for (int i = 1; i <= wc; i++) {
            if (i >= n && i < n + cnt) continue;
            const char *ws = NULL; int wl = 0;
            word_locate(a0, i, &ws, &wl);
            if (!first) put_ch(out, osz, &oi, ' ');
            first = 0;
            for (int k = 0; k < wl; k++) put_ch(out, osz, &oi, ws[k]);
        }
        return 1;
    }
    if (k68_strcmp(fn, "FIND") == 0) {
        /* ARexx FIND(str, phrase) */
        k68_snprintf(out, osz, "%d", word_pos(a1, a0, 1)); return 1;
    }
    if (k68_strcmp(fn, "WORDPOS") == 0) {
        int st = (int)arg_int(argc, argv, 2, 1);
        k68_snprintf(out, osz, "%d", word_pos(a0, a1, st)); return 1;
    }
    if (k68_strcmp(fn, "HASH") == 0) {
        uint8_t h = 0; for (int i = 0; i < l0; i++) h = (uint8_t)(h + (uint8_t)a0[i]);
        k68_snprintf(out, osz, "%u", (unsigned)h); return 1;
    }
    return 0;
}

/* ==================== Conversion & Bitwise BIFs ==================== */
static int c2x_buf(const char *s, int slen, char *out, size_t osz) {
    int oi = 0; out[0] = '\0';
    for (int i = 0; i < slen && oi + 2 < (int)osz; i++) {
        uint8_t b = (uint8_t)s[i];
        out[oi++] = HEX_DIGITS[b >> 4];
        out[oi++] = HEX_DIGITS[b & 15];
    }
    out[oi] = '\0'; return oi;
}
static int x2c_buf(const char *s, uint8_t *out, int cap) {
    char clean[256]; int cl = 0;
    for (int i = 0; s[i] && cl < 255; i++) if (!is_ws(s[i])) clean[cl++] = s[i];
    clean[cl] = '\0';
    int oi = 0, i = 0;
    if (cl & 1) { int v = hex_val(clean[0]); if (v >= 0 && oi < cap) out[oi++] = (uint8_t)v; i = 1; }
    while (i + 1 < cl && oi < cap) {
        int hi = hex_val(clean[i]), lo = hex_val(clean[i + 1]);
        if (hi < 0 || lo < 0) break;
        out[oi++] = (uint8_t)((hi << 4) | lo); i += 2;
    }
    return oi;
}
static int b2c_buf(const char *s, uint8_t *out, int cap) {
    char clean[512]; int cl = 0;
    for (int i = 0; s[i] && cl < 511; i++) if (!is_ws(s[i])) clean[cl++] = s[i];
    int pad = (8 - (cl % 8)) % 8;
    int oi = 0, bit = 0, acc = 0;
    for (int i = 0; i < pad; i++) { acc <<= 1; bit++; }
    for (int i = 0; i < cl; i++) {
        if (clean[i] != '0' && clean[i] != '1') break;
        acc = (acc << 1) | (clean[i] - '0'); bit++;
        if (bit == 8) { if (oi < cap) out[oi++] = (uint8_t)acc; acc = 0; bit = 0; }
    }
    return oi;
}

static int bif_conv_bit(const char *fn, int argc, char **argv, char *out, size_t osz) {
    const char *a0 = arg_str(argc, argv, 0);
    const char *a1 = arg_str(argc, argv, 1);
    const char *a2 = arg_str(argc, argv, 2);
    int l0 = (int)k68_strlen(a0);

    if (k68_strcmp(fn, "D2X") == 0) {
        long v = arg_int(argc, argv, 0, 0);
        if (argc >= 2 && a1[0]) {
            int n = (int)arg_int(argc, argv, 1, 0);
            char tmp[20]; k68_snprintf(tmp, sizeof(tmp), "%X", (uint32_t)v);
            int tl = (int)k68_strlen(tmp), oi = 0; out[0] = '\0';
            if (n > tl) for (int i = 0; i < n - tl; i++) put_ch(out, osz, &oi, v < 0 ? 'F' : '0');
            int st = (tl > n) ? (tl - n) : 0;
            for (int i = st; i < tl; i++) put_ch(out, osz, &oi, tmp[i]);
        } else {
            k68_snprintf(out, osz, "%X", (uint32_t)v);
        }
        return 1;
    }
    if (k68_strcmp(fn, "X2D") == 0) {
        long v = k68_strtol(a0, NULL, 16);
        k68_snprintf(out, osz, "%d", (int)v); return 1;
    }
    if (k68_strcmp(fn, "C2X") == 0) { c2x_buf(a0, l0, out, osz); return 1; }
    if (k68_strcmp(fn, "X2C") == 0) {
        uint8_t buf[128]; int n = x2c_buf(a0, buf, (int)(osz - 1 < 127 ? osz - 1 : 127));
        k68_memcpy(out, buf, (size_t)n); out[n] = '\0'; return 1;
    }
    if (k68_strcmp(fn, "C2D") == 0) {
        uint32_t v = 0;
        for (int i = 0; i < l0 && i < 4; i++) v = (v << 8) | (uint8_t)a0[i];
        k68_snprintf(out, osz, "%u", (unsigned)v); return 1;
    }
    if (k68_strcmp(fn, "D2C") == 0) {
        uint32_t v = (uint32_t)arg_int(argc, argv, 0, 0);
        int n = (argc >= 2 && a1[0]) ? (int)arg_int(argc, argv, 1, 1) : 1;
        if (n < 0) n = 0;
        if (n > 4) n = 4;
        for (int i = 0; i < n && i + 1 < (int)osz; i++) out[i] = (char)((v >> (8 * (n - 1 - i))) & 0xFF);
        out[n] = '\0'; return 1;
    }
    if (k68_strcmp(fn, "C2B") == 0) {
        int oi = 0; out[0] = '\0';
        for (int i = 0; i < l0; i++) {
            uint8_t b = (uint8_t)a0[i];
            for (int k = 7; k >= 0; k--) put_ch(out, osz, &oi, (b & (1U << k)) ? '1' : '0');
        }
        return 1;
    }
    if (k68_strcmp(fn, "B2C") == 0) {
        uint8_t buf[128]; int n = b2c_buf(a0, buf, (int)(osz - 1 < 127 ? osz - 1 : 127));
        k68_memcpy(out, buf, (size_t)n); out[n] = '\0'; return 1;
    }
    if (k68_strcmp(fn, "X2B") == 0) {
        uint8_t buf[64]; int n = x2c_buf(a0, buf, 64), oi = 0; out[0] = '\0';
        for (int i = 0; i < n; i++) for (int k = 7; k >= 0; k--) put_ch(out, osz, &oi, (buf[i] & (1U << k)) ? '1' : '0');
        return 1;
    }
    if (k68_strcmp(fn, "B2X") == 0) {
        uint8_t buf[64]; int n = b2c_buf(a0, buf, 64);
        c2x_buf((const char *)buf, n, out, osz); return 1;
    }
    if (k68_strcmp(fn, "B2D") == 0) {
        uint32_t v = 0;
        for (int i = 0; a0[i]; i++) if (a0[i] == '0' || a0[i] == '1') v = (v << 1) | (uint32_t)(a0[i] - '0');
        k68_snprintf(out, osz, "%u", (unsigned)v); return 1;
    }
    if (k68_strcmp(fn, "D2B") == 0) {
        uint32_t v = (uint32_t)arg_int(argc, argv, 0, 0);
        int started = 0, oi = 0; out[0] = '\0';
        for (int k = 31; k >= 0; k--) {
            int bit = (v >> k) & 1;
            if (bit || started || k == 0) { started = 1; put_ch(out, osz, &oi, bit ? '1' : '0'); }
        }
        return 1;
    }
    if (k68_strcmp(fn, "BITAND") == 0 || k68_strcmp(fn, "BITOR") == 0 || k68_strcmp(fn, "BITXOR") == 0) {
        int l1 = (int)k68_strlen(a1);
        int mx = l0 > l1 ? l0 : l1;
        char pad = (argc >= 3 && a2[0]) ? a2[0] : (fn[3] == 'A' ? (char)0xFF : (char)0x00);
        int oi = 0; out[0] = '\0';
        for (int i = 0; i < mx; i++) {
            uint8_t b0 = (uint8_t)(i < l0 ? a0[i] : pad);
            uint8_t b1 = (uint8_t)(i < l1 ? a1[i] : pad);
            uint8_t r = (fn[3] == 'A') ? (uint8_t)(b0 & b1) : (fn[3] == 'O') ? (uint8_t)(b0 | b1) : (uint8_t)(b0 ^ b1);
            put_ch(out, osz, &oi, (char)r);
        }
        return 1;
    }
    if (k68_strcmp(fn, "BITCHG") == 0 || k68_strcmp(fn, "BITCLR") == 0 || k68_strcmp(fn, "BITSET") == 0) {
        int bit = (int)arg_int(argc, argv, 1, 0);
        int byte_i = bit / 8, mask = 1 << (bit % 8);
        k68_strncpy(out, a0, osz);
        if (byte_i >= 0 && byte_i < l0 && byte_i + 1 < (int)osz) {
            if (fn[3] == 'C' && fn[4] == 'H') out[byte_i] = (char)(out[byte_i] ^ mask);
            else if (fn[3] == 'C') out[byte_i] = (char)(out[byte_i] & ~mask);
            else out[byte_i] = (char)(out[byte_i] | mask);
        }
        return 1;
    }
    if (k68_strcmp(fn, "BITTST") == 0) {
        int bit = (int)arg_int(argc, argv, 1, 0);
        int byte_i = bit / 8, mask = 1 << (bit % 8);
        k68_strcpy(out, (byte_i >= 0 && byte_i < l0 && ((uint8_t)a0[byte_i] & mask)) ? "1" : "0"); return 1;
    }
    if (k68_strcmp(fn, "BITCOMP") == 0) {
        int l1 = (int)k68_strlen(a1);
        int mx = l0 > l1 ? l0 : l1;
        char pad = (argc >= 3 && a2[0]) ? a2[0] : 0;
        for (int i = 0; i < mx; i++) {
            uint8_t b0 = (uint8_t)(i < l0 ? a0[i] : pad);
            uint8_t b1 = (uint8_t)(i < l1 ? a1[i] : pad);
            if (b0 != b1) {
                for (int k = 0; k < 8; k++) if (((b0 ^ b1) >> k) & 1) { k68_snprintf(out, osz, "%d", i * 8 + k); return 1; }
            }
        }
        k68_strcpy(out, "-1"); return 1;
    }
    if (k68_strcmp(fn, "DATATYPE") == 0) {
        double dv = 0.0;
        if (argc >= 2 && a1[0]) {
            char opt = to_up(a1[0]);
            int ok = 0;
            if (opt == 'N') ok = rx_is_num(a0, &dv);
            else if (opt == 'W') ok = rx_is_num(a0, &dv) && (dv == (double)(long)dv);
            else if (opt == 'A') { ok = (l0 > 0); for (int i = 0; i < l0; i++) if (!((a0[i]>='0'&&a0[i]<='9')||(a0[i]>='A'&&a0[i]<='Z')||(a0[i]>='a'&&a0[i]<='z'))) ok = 0; }
            else if (opt == 'B') { ok = (l0 > 0); for (int i = 0; i < l0; i++) if (a0[i]!='0'&&a0[i]!='1'&&a0[i]!=' ') ok = 0; }
            else if (opt == 'X') { ok = (l0 > 0); for (int i = 0; i < l0; i++) if (hex_val(a0[i]) < 0 && a0[i] != ' ') ok = 0; }
            else if (opt == 'L') { ok = (l0 > 0); for (int i = 0; i < l0; i++) if (!(a0[i]>='a'&&a0[i]<='z')) ok = 0; }
            else if (opt == 'U') { ok = (l0 > 0); for (int i = 0; i < l0; i++) if (!(a0[i]>='A'&&a0[i]<='Z')) ok = 0; }
            else if (opt == 'M') { ok = (l0 > 0); for (int i = 0; i < l0; i++) if (!((a0[i]>='A'&&a0[i]<='Z')||(a0[i]>='a'&&a0[i]<='z'))) ok = 0; }
            else if (opt == 'S') { ok = (l0 > 0); }
            k68_strcpy(out, ok ? "1" : "0"); return 1;
        }
        k68_strcpy(out, rx_is_num(a0, &dv) ? "NUM" : "CHAR"); return 1;
    }
    return 0;
}

/* ==================== Math / Numeric & rexxmathlib BIFs ==================== */
static int bif_math(rx_ctx_t *ctx, const char *fn, int argc, char **argv, char *out, size_t osz) {
    int dig = ctx ? ctx->digits : 9;
    if (k68_strcmp(fn, "ABS") == 0) { double v = arg_num(argc, argv, 0, 0.0); rx_fmt_num(v < 0 ? -v : v, dig, out, osz); return 1; }
    if (k68_strcmp(fn, "SIGN") == 0) { double v = arg_num(argc, argv, 0, 0.0); k68_strcpy(out, v < 0 ? "-1" : v > 0 ? "1" : "0"); return 1; }
    if (k68_strcmp(fn, "MAX") == 0) {
        double m = arg_num(argc, argv, 0, 0.0);
        for (int i = 1; i < argc; i++) { double v = arg_num(argc, argv, i, m); if (v > m) m = v; }
        rx_fmt_num(m, dig, out, osz); return 1;
    }
    if (k68_strcmp(fn, "MIN") == 0) {
        double m = arg_num(argc, argv, 0, 0.0);
        for (int i = 1; i < argc; i++) { double v = arg_num(argc, argv, i, m); if (v < m) m = v; }
        rx_fmt_num(m, dig, out, osz); return 1;
    }
    if (k68_strcmp(fn, "TRUNC") == 0) {
        double v = arg_num(argc, argv, 0, 0.0);
        int places = (argc >= 2 && argv[1][0]) ? (int)arg_int(argc, argv, 1, 0) : 0;
        if (places <= 0) { rx_fmt_num((double)(long)v, dig, out, osz); return 1; }
        double p = 1.0; for (int i = 0; i < places && i < 9; i++) p *= 10.0;
        rx_fmt_num((double)(long)(v * p) / p, dig, out, osz); return 1;
    }
    if (k68_strcmp(fn, "DIGITS") == 0) { k68_snprintf(out, osz, "%d", dig); return 1; }
    if (k68_strcmp(fn, "FORM") == 0)   { k68_strcpy(out, "SCIENTIFIC"); return 1; }
    if (k68_strcmp(fn, "FUZZ") == 0)   { k68_strcpy(out, "0"); return 1; }
    if (k68_strcmp(fn, "RANDOM") == 0) {
        long lo = 0, hi = 999;
        if (argc == 1) hi = arg_int(argc, argv, 0, 999);
        else if (argc >= 2) { lo = arg_int(argc, argv, 0, 0); hi = arg_int(argc, argv, 1, 999); }
        if (argc >= 3 && argv[2][0]) g_rng_state = (uint32_t)arg_int(argc, argv, 2, 1);
        long span = (hi >= lo) ? (hi - lo + 1) : 1;
        k68_snprintf(out, osz, "%d", (int)(lo + (long)(rx_rand_next() % (uint32_t)span)));
        return 1;
    }
    if (k68_strcmp(fn, "RANDU") == 0) {
        if (argc >= 1 && argv[0][0]) g_rng_state = (uint32_t)arg_int(argc, argv, 0, 1);
        double u = (double)(rx_rand_next() % 1000000U) / 1000000.0;
        rx_fmt_num(u, dig, out, osz); return 1;
    }
    /* rexxmathlib.library (delegated to mathieeedoub* in math_libs.c) */
    if (!rx_lib_exists("rexxmathlib.library")) return 0;
    double x = arg_num(argc, argv, 0, 0.0);
    if (k68_strcmp(fn, "SIN") == 0)   { rx_fmt_num(call_math1(idt_IEEEDPSin, x), dig, out, osz); return 1; }
    if (k68_strcmp(fn, "COS") == 0)   { rx_fmt_num(call_math1(idt_IEEEDPCos, x), dig, out, osz); return 1; }
    if (k68_strcmp(fn, "TAN") == 0)   { rx_fmt_num(call_math1(idt_IEEEDPTan, x), dig, out, osz); return 1; }
    if (k68_strcmp(fn, "ASIN") == 0)  { rx_fmt_num(call_math1(idt_IEEEDPAsin, x), dig, out, osz); return 1; }
    if (k68_strcmp(fn, "ACOS") == 0)  { rx_fmt_num(call_math1(idt_IEEEDPAcos, x), dig, out, osz); return 1; }
    if (k68_strcmp(fn, "ATAN") == 0)  { rx_fmt_num(call_math1(idt_IEEEDPAtan, x), dig, out, osz); return 1; }
    if (k68_strcmp(fn, "SINH") == 0)  { rx_fmt_num(call_math1(idt_IEEEDPSinh, x), dig, out, osz); return 1; }
    if (k68_strcmp(fn, "COSH") == 0)  { rx_fmt_num(call_math1(idt_IEEEDPCosh, x), dig, out, osz); return 1; }
    if (k68_strcmp(fn, "TANH") == 0)  { rx_fmt_num(call_math1(idt_IEEEDPTanh, x), dig, out, osz); return 1; }
    if (k68_strcmp(fn, "EXP") == 0)   { rx_fmt_num(call_math1(idt_IEEEDPExp, x), dig, out, osz); return 1; }
    if (k68_strcmp(fn, "LOG") == 0)   { rx_fmt_num(call_math1(idt_IEEEDPLog, x), dig, out, osz); return 1; }
    if (k68_strcmp(fn, "LOG10") == 0) { rx_fmt_num(call_math1(idt_IEEEDPLog10, x), dig, out, osz); return 1; }
    if (k68_strcmp(fn, "SQRT") == 0)  { rx_fmt_num(call_math1(idt_IEEEDPSqrt, x), dig, out, osz); return 1; }
    if (k68_strcmp(fn, "POW") == 0)   { rx_fmt_num(call_pow(x, arg_num(argc, argv, 1, 1.0)), dig, out, osz); return 1; }
    if (k68_strcmp(fn, "FLOOR") == 0) { rx_fmt_num(call_math1(idb_IEEEDPFloor, x), dig, out, osz); return 1; }
    if (k68_strcmp(fn, "CEIL") == 0)  { rx_fmt_num(call_math1(idb_IEEEDPCeil, x), dig, out, osz); return 1; }
    if (k68_strcmp(fn, "INT") == 0)   { rx_fmt_num(call_math1(idb_IEEEDPFloor, x), dig, out, osz); return 1; }
    return 0;
}

/* ==================== VFS File I/O BIFs ==================== */
static int bif_io(const char *fn, int argc, char **argv, char *out, size_t osz) {
    const char *a0 = arg_str(argc, argv, 0);
    const char *a1 = arg_str(argc, argv, 1);
    const char *a2 = arg_str(argc, argv, 2);

    if (k68_strcmp(fn, "EXISTS") == 0) {
        fs_stat_t st;
        k68_strcpy(out, vfs_stat(a0, &st) == 0 ? "1" : "0"); return 1;
    }
    if (k68_strcmp(fn, "OPEN") == 0) {
        if (!a0[0] || !a1[0]) { k68_strcpy(out, "0"); return 1; }
        char mode = (argc >= 3 && a2[0]) ? to_up(a2[0]) : 'R';
        rx_file_t *old = find_rx_file(a0);
        if (old) { flush_rx_file(old); if (old->buf) k68_free(old->buf); old->used = 0; }
        rx_file_t *slot = NULL;
        for (int i = 0; i < RX_MAX_FILES; i++) if (!g_rx_files[i].used) { slot = &g_rx_files[i]; break; }
        if (!slot) { k68_strcpy(out, "0"); return 1; }
        slot->buf = (char *)k68_zalloc(RX_FILE_CAP);
        if (!slot->buf) { k68_strcpy(out, "0"); return 1; }
        uint32_t sz = 0;
        if (mode == 'R') {
            if (vfs_read_all(a1, slot->buf, RX_FILE_CAP - 1, &sz) != 0) {
                k68_free(slot->buf); slot->buf = NULL; k68_strcpy(out, "0"); return 1;
            }
            slot->len = (int)sz; slot->pos = 0; slot->dirty = 0;
        } else if (mode == 'A') {
            if (vfs_read_all(a1, slot->buf, RX_FILE_CAP - 1, &sz) == 0) slot->len = (int)sz;
            else slot->len = 0;
            slot->pos = slot->len; slot->dirty = 0;
        } else {
            mode = 'W'; slot->len = 0; slot->pos = 0; slot->dirty = 1;
        }
        slot->used = 1; slot->mode = mode;
        k68_strncpy(slot->logical, a0, sizeof(slot->logical));
        k68_strncpy(slot->path, a1, sizeof(slot->path));
        k68_strcpy(out, "1"); return 1;
    }
    if (k68_strcmp(fn, "CLOSE") == 0) {
        rx_file_t *f = find_rx_file(a0);
        if (!f) { k68_strcpy(out, "0"); return 1; }
        int rc = flush_rx_file(f);
        if (f->buf) k68_free(f->buf);
        f->buf = NULL; f->used = 0;
        k68_strcpy(out, rc == 0 ? "1" : "0"); return 1;
    }
    if (k68_strcmp(fn, "READLN") == 0) {
        rx_file_t *f = find_rx_file(a0);
        if (!f || !f->buf || f->pos >= f->len) { out[0] = '\0'; return 1; }
        int oi = 0; out[0] = '\0';
        while (f->pos < f->len) {
            char c = f->buf[f->pos++];
            if (c == '\n') break;
            if (c != '\r') put_ch(out, osz, &oi, c);
        }
        return 1;
    }
    if (k68_strcmp(fn, "WRITELN") == 0) {
        rx_file_t *f = find_rx_file(a0);
        if (!f || !f->buf || f->mode == 'R') { k68_strcpy(out, "0"); return 1; }
        int wl = (int)k68_strlen(a1);
        int wrote = 0;
        for (int i = 0; i < wl && f->pos < RX_FILE_CAP - 2; i++) { f->buf[f->pos++] = a1[i]; wrote++; }
        if (f->pos < RX_FILE_CAP - 1) { f->buf[f->pos++] = '\n'; wrote++; }
        if (f->pos > f->len) f->len = f->pos;
        f->buf[f->len] = '\0'; f->dirty = 1;
        flush_rx_file(f);
        k68_snprintf(out, osz, "%d", wrote); return 1;
    }
    if (k68_strcmp(fn, "READCH") == 0) {
        rx_file_t *f = find_rx_file(a0);
        int n = (argc >= 2 && a1[0]) ? (int)arg_int(argc, argv, 1, 1) : 1;
        if (!f || !f->buf || f->pos >= f->len || n <= 0) { out[0] = '\0'; return 1; }
        int oi = 0; out[0] = '\0';
        while (f->pos < f->len && oi < n) put_ch(out, osz, &oi, f->buf[f->pos++]);
        return 1;
    }
    if (k68_strcmp(fn, "WRITECH") == 0) {
        rx_file_t *f = find_rx_file(a0);
        if (!f || !f->buf || f->mode == 'R') { k68_strcpy(out, "0"); return 1; }
        int wl = (int)k68_strlen(a1), wrote = 0;
        for (int i = 0; i < wl && f->pos < RX_FILE_CAP - 1; i++) { f->buf[f->pos++] = a1[i]; wrote++; }
        if (f->pos > f->len) f->len = f->pos;
        f->buf[f->len] = '\0'; f->dirty = 1;
        flush_rx_file(f);
        k68_snprintf(out, osz, "%d", wrote); return 1;
    }
    if (k68_strcmp(fn, "SEEK") == 0) {
        rx_file_t *f = find_rx_file(a0);
        if (!f) { k68_strcpy(out, "0"); return 1; }
        long off = arg_int(argc, argv, 1, 0);
        char anc = (argc >= 3 && a2[0]) ? to_up(a2[0]) : 'C';
        long np = (anc == 'B') ? off : (anc == 'E') ? ((long)f->len + off) : ((long)f->pos + off);
        if (np < 0) np = 0;
        if (np > f->len) np = f->len;
        f->pos = (int)np;
        k68_snprintf(out, osz, "%d", f->pos); return 1;
    }
    if (k68_strcmp(fn, "EOF") == 0) {
        rx_file_t *f = find_rx_file(a0);
        k68_strcpy(out, (!f || f->pos >= f->len) ? "1" : "0"); return 1;
    }
    if (k68_strcmp(fn, "LINES") == 0) {
        rx_file_t *f = find_rx_file(a0);
        if (!f || !f->buf || f->pos >= f->len) { k68_strcpy(out, "0"); return 1; }
        int lc = 0;
        for (int i = f->pos; i < f->len; i++) if (f->buf[i] == '\n') lc++;
        if (f->len > f->pos && f->buf[f->len - 1] != '\n') lc++;
        k68_snprintf(out, osz, "%d", lc); return 1;
    }
    return 0;
}

/* ==================== System / Environment / IPC / rexxsupport BIFs ==================== */
static int bif_sys_support(rx_ctx_t *ctx, const char *fn, int argc, char **argv, char *out, size_t osz) {
    const char *a0 = arg_str(argc, argv, 0);
    const char *a1 = arg_str(argc, argv, 1);
    const char *a2 = arg_str(argc, argv, 2);

    if (k68_strcmp(fn, "ADDRESS") == 0) {
        k68_strncpy(out, ctx ? ctx->address : "COMMAND", osz); return 1;
    }
    if (k68_strcmp(fn, "ARG") == 0) {
        rx_frame_t *fr = (ctx && ctx->fp >= 0) ? ctx->frames[ctx->fp] : NULL;
        if (!fr) { out[0] = '\0'; return 1; }
        if (argc == 0 || !a0[0]) { k68_snprintf(out, osz, "%d", fr->nargs); return 1; }
        int idx = (int)arg_int(argc, argv, 0, 1);
        int has = (idx >= 1 && idx <= fr->nargs && fr->arg_strs[idx - 1][0]);
        if (argc >= 2 && a1[0]) {
            char opt = to_up(a1[0]);
            if (opt == 'E') { k68_strcpy(out, has ? "1" : "0"); return 1; }
            if (opt == 'O') { k68_strcpy(out, has ? "0" : "1"); return 1; }
        }
        k68_strncpy(out, (idx >= 1 && idx <= fr->nargs) ? fr->arg_strs[idx - 1] : "", osz); return 1;
    }
    if (k68_strcmp(fn, "DATE") == 0) {
        uint32_t sec = k68_rtc_now_sec();
        uint32_t days = sec / 86400U;
        char opt = (argc >= 1 && a0[0]) ? to_up(a0[0]) : 'N';
        if (opt == 'I') k68_snprintf(out, osz, "%u", (unsigned)days);
        else if (opt == 'S') k68_snprintf(out, osz, "20261220");
        else if (opt == 'U') k68_snprintf(out, osz, "12/20/26");
        else if (opt == 'E') k68_snprintf(out, osz, "20/12/26");
        else k68_snprintf(out, osz, "20 Dec 2026");
        return 1;
    }
    if (k68_strcmp(fn, "TIME") == 0) {
        uint32_t sec = k68_rtc_now_sec();
        uint32_t tod = sec % 86400U;
        uint32_t hh = tod / 3600U, mm = (tod % 3600U) / 60U, ss = tod % 60U;
        char opt = (argc >= 1 && a0[0]) ? to_up(a0[0]) : 'N';
        if (opt == 'S') k68_snprintf(out, osz, "%u", (unsigned)tod);
        else if (opt == 'M') k68_snprintf(out, osz, "%u", (unsigned)(tod / 60U));
        else if (opt == 'H') k68_snprintf(out, osz, "%u", (unsigned)hh);
        else k68_snprintf(out, osz, "%02u:%02u:%02u", (unsigned)hh, (unsigned)mm, (unsigned)ss);
        return 1;
    }
    if (k68_strcmp(fn, "ERRORTEXT") == 0) {
        int code = (int)arg_int(argc, argv, 0, 0);
        switch (code) {
            case 0:  k68_strcpy(out, "No error"); break;
            case 10: k68_strcpy(out, "Command returned error"); break;
            case 13: k68_strcpy(out, "Host environment not found"); break;
            case 14: k68_strcpy(out, "Requested library not found"); break;
            case 15: k68_strcpy(out, "Function not found"); break;
            case 18: k68_strcpy(out, "Invalid argument to function"); break;
            case 35: k68_strcpy(out, "Syntax error"); break;
            case 41: k68_strcpy(out, "Bad arithmetic conversion"); break;
            case 42: k68_strcpy(out, "Arithmetic overflow/underflow"); break;
            case 44: k68_strcpy(out, "Function did not return data"); break;
            default: k68_snprintf(out, osz, "ARexx error %d", code); break;
        }
        return 1;
    }
    if (k68_strcmp(fn, "GETCLIP") == 0) { rx_clip_get(a0, out, osz); return 1; }
    if (k68_strcmp(fn, "SETCLIP") == 0) {
        k68_strcpy(out, rx_clip_set(a0, argc >= 2 ? a1 : NULL) ? "1" : "0"); return 1;
    }
    if (k68_strcmp(fn, "SHOW") == 0) {
        out[0] = '\0';
        char opt = a0[0] ? to_up(a0[0]) : 'P';
        if (opt == 'P') {
            for (struct Node *n = g_sysbase->PortList.lh_Head; n && n->ln_Succ; n = n->ln_Succ) {
                const char *nm = n->ln_Name ? n->ln_Name : "";
                if (!nm[0]) continue;
                if (out[0] && k68_strlen(out) + 1 < osz) k68_strcat(out, " ");
                if (k68_strlen(out) + k68_strlen(nm) + 1 < osz) k68_strcat(out, nm);
            }
            if (argc >= 2 && a1[0]) {
                int found = exec_find_port(a1) ? 1 : 0;
                k68_strcpy(out, found ? "1" : "0");
            }
        } else if (opt == 'L') {
            if (argc >= 2 && a1[0]) k68_strcpy(out, rx_lib_exists(a1) ? "1" : "0");
            else rx_lib_list(out, osz);
        } else if (opt == 'C') {
            if (argc >= 2 && a1[0]) { char tmp[16]; k68_strcpy(out, rx_clip_get(a1, tmp, sizeof(tmp)) ? "1" : "0"); }
            else rx_clip_list(out, osz);
        } else if (opt == 'F') {
            for (int i = 0; i < RX_MAX_FILES; i++) {
                if (!g_rx_files[i].used) continue;
                if (out[0]) k68_strcat(out, " ");
                if (k68_strlen(out) + k68_strlen(g_rx_files[i].logical) + 1 < osz) k68_strcat(out, g_rx_files[i].logical);
            }
        }
        return 1;
    }
    if (k68_strcmp(fn, "ADDLIB") == 0) { k68_strcpy(out, rx_lib_add(a0) ? "1" : "0"); return 1; }
    if (k68_strcmp(fn, "REMLIB") == 0) { k68_strcpy(out, rx_lib_rem(a0) ? "1" : "0"); return 1; }
    if (k68_strcmp(fn, "PRAGMA") == 0) {
        if (k68_stricmp(a0, "D") == 0 || k68_stricmp(a0, "DIRECTORY") == 0) {
            k68_strncpy(out, g_cwd, osz);
            if (argc >= 2 && a1[0]) k68_strncpy(g_cwd, a1, 255);
            return 1;
        }
        if (k68_stricmp(a0, "ID") == 0) { k68_strcpy(out, "00010000"); return 1; }
        if (k68_stricmp(a0, "STACK") == 0) { k68_strcpy(out, "65536"); return 1; }
        if (k68_stricmp(a0, "PRIORITY") == 0) { k68_strcpy(out, "0"); return 1; }
        out[0] = '\0'; return 1;
    }
    if (k68_strcmp(fn, "QUEUED") == 0) { k68_snprintf(out, osz, "%d", rx_queue_count()); return 1; }
    if (k68_strcmp(fn, "SOURCELINE") == 0) {
        if (!ctx) { out[0] = '\0'; return 1; }
        if (argc == 0 || !a0[0]) { k68_snprintf(out, osz, "%d", ctx->nsrc_lines); return 1; }
        int ln = (int)arg_int(argc, argv, 0, 1);
        k68_strncpy(out, (ln >= 1 && ln <= ctx->nsrc_lines && ctx->src_lines[ln - 1]) ? ctx->src_lines[ln - 1] : "", osz);
        return 1;
    }
    if (k68_strcmp(fn, "TRACE") == 0) {
        k68_strcpy(out, (ctx && ctx->trace_on) ? "A" : "N");
        if (ctx && argc >= 1 && a0[0]) {
            char c = to_up(a0[0]);
            ctx->trace_on = (c == 'A' || c == 'R' || c == 'I' || c == 'C') ? 1 : 0;
        }
        return 1;
    }
    if (k68_strcmp(fn, "SYMBOL") == 0) {
        if (!a0[0]) { k68_strcpy(out, "BAD"); return 1; }
        k68_strcpy(out, (ctx && rx_var_exists(ctx, a0)) ? "VAR" : "LIT");
        return 1;
    }
    if (k68_strcmp(fn, "VALUE") == 0) {
        if (ctx) {
            char tmp[RX_VAL_SZ];
            k68_strncpy(out, rx_get_var(ctx, a0, tmp, sizeof(tmp)), osz);
            if (argc >= 2) rx_set_var(ctx, a0, a1);
        } else {
            out[0] = '\0';
        }
        return 1;
    }
    if (k68_strcmp(fn, "STORAGE") == 0) {
        k68_snprintf(out, osz, "%u", (unsigned)exec_avail_mem(MEMF_ANY));
        return 1;
    }
    if (k68_strcmp(fn, "EXPORT") == 0 || k68_strcmp(fn, "IMPORT") == 0) {
        k68_strcpy(out, "0"); return 1;
    }
    /* rexxsupport.library functions */
    if (!rx_lib_exists("rexxsupport.library")) return 0;
    if (k68_strcmp(fn, "SHOWDIR") == 0) {
        fs_dirent_t ents[32];
        int n = vfs_readdir(a0[0] ? a0 : g_cwd, ents, 32);
        char kind = (argc >= 2 && a1[0]) ? to_up(a1[0]) : 'A';
        out[0] = '\0';
        for (int i = 0; i < n; i++) {
            if (k68_strcmp(ents[i].name, ".") == 0 || k68_strcmp(ents[i].name, "..") == 0) continue;
            if (kind == 'F' && ents[i].is_dir) continue;
            if (kind == 'D' && !ents[i].is_dir) continue;
            if (out[0] && k68_strlen(out) + 1 < osz) k68_strcat(out, " ");
            if (k68_strlen(out) + k68_strlen(ents[i].name) + 1 < osz) k68_strcat(out, ents[i].name);
        }
        return 1;
    }
    if (k68_strcmp(fn, "SHOWLIST") == 0) {
        char opt = a0[0] ? to_up(a0[0]) : 'P';
        out[0] = '\0';
        struct List *lst = &g_sysbase->PortList;
        if (opt == 'L') lst = &g_sysbase->LibList;
        else if (opt == 'D') lst = &g_sysbase->DeviceList;
        else if (opt == 'R') lst = &g_sysbase->ResourceList;
        else if (opt == 'T') lst = &g_sysbase->TaskReady;
        if (opt == 'A') {
            k68_assign_t asg[16]; int na = vfs_assign_list(asg, 16);
            for (int i = 0; i < na; i++) {
                if (out[0]) k68_strcat(out, " ");
                if (k68_strlen(out) + k68_strlen(asg[i].name) + 1 < osz) k68_strcat(out, asg[i].name);
            }
            return 1;
        }
        if (opt == 'V') {
            int nm = vfs_mount_count();
            for (int i = 0; i < nm; i++) {
                k68_mount_t *m = vfs_get_mount(i);
                if (!m) continue;
                if (out[0]) k68_strcat(out, " ");
                if (k68_strlen(out) + k68_strlen(m->dev_name) + 1 < osz) k68_strcat(out, m->dev_name);
            }
            return 1;
        }
        for (struct Node *n = lst->lh_Head; n && n->ln_Succ; n = n->ln_Succ) {
            const char *nm = n->ln_Name ? n->ln_Name : "";
            if (!nm[0]) continue;
            if (out[0] && k68_strlen(out) + 1 < osz) k68_strcat(out, " ");
            if (k68_strlen(out) + k68_strlen(nm) + 1 < osz) k68_strcat(out, nm);
        }
        return 1;
    }
    if (k68_strcmp(fn, "STATEF") == 0) {
        fs_stat_t st;
        if (vfs_stat(a0, &st) != 0) { out[0] = '\0'; return 1; }
        k68_snprintf(out, osz, "%s %u %u %s",
                     ((st.mode & FS_MODE_IFMT) == FS_MODE_IFDIR) ? "DIR" : "FILE",
                     (unsigned)st.size,
                     (unsigned)((st.size + 511U) / 512U),
                     "----RWED");
        return 1;
    }
    if (k68_strcmp(fn, "DELETE") == 0) {
        int rc = vfs_unlink(a0);
        if (rc != 0) rc = vfs_rmdir(a0);
        k68_strcpy(out, rc == 0 ? "1" : "0"); return 1;
    }
    if (k68_strcmp(fn, "RENAME") == 0) {
        k68_strcpy(out, vfs_rename(a0, a1) == 0 ? "1" : "0"); return 1;
    }
    if (k68_strcmp(fn, "MAKEDIR") == 0) {
        k68_strcpy(out, vfs_mkdir(a0) == 0 ? "1" : "0"); return 1;
    }
    if (k68_strcmp(fn, "DELAY") == 0) {
        long ticks = arg_int(argc, argv, 0, 1);
        for (long i = 0; i < ticks * 500L; i++) __asm__ volatile("nop");
        k68_strcpy(out, "1"); return 1;
    }
    if (k68_strcmp(fn, "OPENPORT") == 0) {
        if (!a0[0] || exec_find_port(a0)) { k68_strcpy(out, "0"); return 1; }
        for (int i = 0; i < RX_MAX_USER_PORTS; i++) {
            if (!g_uports[i].used) {
                g_uports[i].port = exec_create_port(a0, 0);
                if (!g_uports[i].port) { k68_strcpy(out, "0"); return 1; }
                g_uports[i].used = 1;
                k68_strncpy(g_uports[i].name, a0, 31);
                k68_strcpy(out, "1"); return 1;
            }
        }
        k68_strcpy(out, "0"); return 1;
    }
    if (k68_strcmp(fn, "CLOSEPORT") == 0) {
        for (int i = 0; i < RX_MAX_USER_PORTS; i++) {
            if (g_uports[i].used && k68_stricmp(g_uports[i].name, a0) == 0) {
                exec_delete_port(g_uports[i].port);
                g_uports[i].port = NULL;
                g_uports[i].used = 0;
                k68_strcpy(out, "1"); return 1;
            }
        }
        k68_strcpy(out, "0"); return 1;
    }
    if (k68_strcmp(fn, "GETPKT") == 0) {
        struct MsgPort *mp = exec_find_port(a0);
        if (!mp) { k68_strcpy(out, "00000000"); return 1; }
        struct Message *m = exec_get_msg(mp);
        k68_snprintf(out, osz, "%08X", (unsigned)(uintptr_t)m);
        return 1;
    }
    if (k68_strcmp(fn, "REPLY") == 0) {
        uintptr_t p = (uintptr_t)k68_strtol(a0, NULL, 16);
        if (p) {
            struct RexxMsg *rm = (struct RexxMsg *)p;
            rm->rm_Result1 = (LONG)arg_int(argc, argv, 1, 0);
            if (argc >= 3 && a2[0]) {
                rm->rm_Result2 = (LONG)(uintptr_t)rxs_CreateArgstring(a2, (ULONG)k68_strlen(a2));
            }
            exec_reply_msg(&rm->rm_Node);
        }
        k68_strcpy(out, "1"); return 1;
    }
    return 0;
}

int rx_call_bif(rx_ctx_t *ctx, const char *fn, int argc, char **argv, char *out, size_t osz) {
    if (out && osz) out[0] = '\0';
    if (bif_string(fn, argc, argv, out, osz)) return 1;
    if (bif_conv_bit(fn, argc, argv, out, osz)) return 1;
    if (bif_math(ctx, fn, argc, argv, out, osz)) return 1;
    if (bif_io(fn, argc, argv, out, osz)) return 1;
    if (bif_sys_support(ctx, fn, argc, argv, out, osz)) return 1;
    return 0;
}
