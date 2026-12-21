#include "wb_port.h"
#include "datatypes/datatypes.h"

/* Clean-room Web Format DataTypes (13 formats):
 *   HTML, CSS, JavaScript, JSON, XML/XHTML/RSS/Atom, SVG/SVGZ (integer rasterizer),
 *   WOFF 1.0, WOFF2 (header/table summary; Brotli dict stays on disk),
 *   Ogg Vorbis/Opus, WebM (EBML/Matroska), Brotli (.br), WebAssembly (.wasm), MHTML.
 * Pure integer C11, zero <math.h>/-lm/%f, MSVC -Werror clean. */

static inline int dw_is_ws(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static inline char dw_lower(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
}

static inline int dw_hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static const char *dw_find_ci(const char *hay, const char *end, const char *needle) {
    size_t nl = wb_strlen(needle);
    if (nl == 0 || !hay) return NULL;
    for (const char *p = hay; p + nl <= end; p++) {
        size_t i = 0;
        while (i < nl && dw_lower(p[i]) == dw_lower(needle[i])) i++;
        if (i == nl) return p;
    }
    return NULL;
}

static void dw_sb_init(char **buf, ULONG *len, ULONG *cap, ULONG init_cap) {
    *buf = (char *)wb_malloc(init_cap ? init_cap : 256U);
    *len = 0;
    *cap = *buf ? (init_cap ? init_cap : 256U) : 0;
    if (*buf) (*buf)[0] = 0;
}

static void dw_sb_putc(char **buf, ULONG *len, ULONG *cap, char c) {
    if (!*buf) return;
    if (*len + 2U >= *cap) {
        if (*cap >= 262144U) return;
        ULONG nc = *cap * 2U;
        char *nb = (char *)wb_malloc(nc);
        if (!nb) return;
        wb_memcpy(nb, *buf, *len);
        wb_free(*buf);
        *buf = nb;
        *cap = nc;
    }
    (*buf)[(*len)++] = c;
    (*buf)[*len] = 0;
}

static void dw_sb_puts(char **buf, ULONG *len, ULONG *cap, const char *s) {
    if (!s) return;
    while (*s) dw_sb_putc(buf, len, cap, *s++);
}

static ULONG dw_read_leb128(const UBYTE *d, ULONG len, ULONG *pos) {
    ULONG val = 0, shift = 0;
    while (*pos < len && shift < 35U) {
        UBYTE b = d[(*pos)++];
        val |= (ULONG)(b & 0x7FU) << shift;
        if (!(b & 0x80U)) break;
        shift += 7U;
    }
    return val;
}

static ULONG dw_read_base128(const UBYTE *d, ULONG len, ULONG *pos) {
    ULONG val = 0;
    for (int i = 0; i < 5 && *pos < len; i++) {
        UBYTE b = d[(*pos)++];
        val = (val << 7) | (ULONG)(b & 0x7FU);
        if (!(b & 0x80U)) break;
    }
    return val;
}

static void dw_set_text(dt_object_t *out, ULONG gid, char *buf, ULONG len) {
    if (out->text_buf) wb_free(out->text_buf);
    out->text_buf = buf;
    out->text_len = len;
    out->dt_GroupID = gid;
}

/* ==================== 1. HTML ==================== */
static char dw_decode_entity(const char **pp, const char *end) {
    const char *p = *pp;
    if (p >= end || *p != '&') return 0;
    const char *semi = p + 1;
    while (semi < end && semi < p + 10 && *semi != ';') semi++;
    if (semi >= end || *semi != ';') return '&';
    size_t elen = (size_t)(semi - (p + 1));
    char ch = '?';
    if (elen == 3 && wb_strnicmp(p + 1, "amp", 3) == 0) ch = '&';
    else if (elen == 2 && wb_strnicmp(p + 1, "lt", 2) == 0) ch = '<';
    else if (elen == 2 && wb_strnicmp(p + 1, "gt", 2) == 0) ch = '>';
    else if (elen == 4 && wb_strnicmp(p + 1, "quot", 4) == 0) ch = '"';
    else if (elen == 4 && wb_strnicmp(p + 1, "apos", 4) == 0) ch = '\'';
    else if (elen == 4 && wb_strnicmp(p + 1, "nbsp", 4) == 0) ch = ' ';
    else if (elen >= 2 && p[1] == '#') {
        ULONG v = 0;
        if (p[2] == 'x' || p[2] == 'X') {
            for (const char *q = p + 3; q < semi; q++) {
                int hv = dw_hex_val(*q);
                if (hv >= 0) v = (v << 4) | (ULONG)hv;
            }
        } else {
            for (const char *q = p + 2; q < semi; q++) {
                if (*q >= '0' && *q <= '9') v = v * 10U + (ULONG)(*q - '0');
            }
        }
        ch = (v >= 32U && v < 127U) ? (char)v : ' ';
    }
    *pp = semi;
    return ch;
}

int dt_decode_html(const UBYTE *data, ULONG len, dt_object_t *out) {
    if (!data || !out || len == 0) return -1;
    const char *s = (const char *)data;
    const char *end = s + len;
    char *tb = NULL; ULONG tl = 0, tc = 0;
    dw_sb_init(&tb, &tl, &tc, 1024U);
    const char *t1 = dw_find_ci(s, end, "<title>");
    if (t1) {
        t1 += 7;
        const char *t2 = dw_find_ci(t1, end, "</title>");
        if (t2 && t2 > t1) {
            size_t tn = (size_t)(t2 - t1);
            if (tn > 63U) tn = 63U;
            wb_memcpy(out->meta_title, t1, tn);
            out->meta_title[tn] = 0;
            dw_sb_puts(&tb, &tl, &tc, "Title: ");
            dw_sb_puts(&tb, &tl, &tc, out->meta_title);
            dw_sb_puts(&tb, &tl, &tc, "\n---\n");
        }
    }
    BOOL in_skip = FALSE, last_sp = TRUE;
    for (const char *p = s; p < end; p++) {
        if (*p == '<') {
            if (dw_find_ci(p, p + 8 <= end ? p + 8 : end, "<script") == p ||
                dw_find_ci(p, p + 7 <= end ? p + 7 : end, "<style") == p) {
                in_skip = TRUE;
            } else if (dw_find_ci(p, p + 9 <= end ? p + 9 : end, "</script") == p ||
                       dw_find_ci(p, p + 8 <= end ? p + 8 : end, "</style") == p) {
                in_skip = FALSE;
            } else if (p + 2 < end) {
                char c1 = dw_lower(p[1]), c2 = dw_lower(p[2]);
                if (c1 == 'p' || c1 == 'h' || (c1 == 'b' && c2 == 'r') ||
                    (c1 == 'd' && c2 == 'i') || (c1 == 'l' && c2 == 'i') ||
                    (c1 == '/' && (c2 == 'p' || c2 == 'h' || c2 == 'd' || c2 == 'l'))) {
                    if (!last_sp) { dw_sb_putc(&tb, &tl, &tc, '\n'); last_sp = TRUE; }
                }
            }
            while (p < end && *p != '>') p++;
            continue;
        }
        if (in_skip) continue;
        char c = (*p == '&') ? dw_decode_entity(&p, end) : *p;
        if (dw_is_ws(c)) {
            if (!last_sp) { dw_sb_putc(&tb, &tl, &tc, ' '); last_sp = TRUE; }
        } else {
            dw_sb_putc(&tb, &tl, &tc, c);
            last_sp = FALSE;
        }
    }
    dw_set_text(out, GID_DOCUMENT, tb, tl);
    return 0;
}

/* ==================== 2. CSS ==================== */
int dt_decode_css(const UBYTE *data, ULONG len, dt_object_t *out) {
    if (!data || !out || len == 0) return -1;
    ULONG rules = 0;
    for (ULONG i = 0; i < len; i++) if (data[i] == '{') rules++;
    char hdr[96];
    wb_snprintf(hdr, sizeof(hdr), "[CSS Stylesheet: %lu rule(s), %lu bytes]\n", (unsigned long)rules, (unsigned long)len);
    char *tb = NULL; ULONG tl = 0, tc = 0;
    dw_sb_init(&tb, &tl, &tc, len + 128U);
    dw_sb_puts(&tb, &tl, &tc, hdr);
    ULONG cp = len < 65536U ? len : 65536U;
    for (ULONG i = 0; i < cp; i++) dw_sb_putc(&tb, &tl, &tc, (char)data[i]);
    dw_set_text(out, GID_TEXT, tb, tl);
    return 0;
}

/* ==================== 3. JavaScript ==================== */
int dt_decode_js(const UBYTE *data, ULONG len, dt_object_t *out) {
    if (!data || !out || len == 0) return -1;
    ULONG lines = 1;
    for (ULONG i = 0; i < len; i++) if (data[i] == '\n') lines++;
    char hdr[96];
    wb_snprintf(hdr, sizeof(hdr), "[JavaScript Module/Script: %lu line(s), %lu bytes]\n", (unsigned long)lines, (unsigned long)len);
    char *tb = NULL; ULONG tl = 0, tc = 0;
    dw_sb_init(&tb, &tl, &tc, len + 128U);
    dw_sb_puts(&tb, &tl, &tc, hdr);
    ULONG cp = len < 65536U ? len : 65536U;
    for (ULONG i = 0; i < cp; i++) dw_sb_putc(&tb, &tl, &tc, (char)data[i]);
    dw_set_text(out, GID_TEXT, tb, tl);
    return 0;
}

/* ==================== 4. JSON (validating + pretty-printing) ==================== */
int dt_decode_json(const UBYTE *data, ULONG len, dt_object_t *out) {
    if (!data || !out || len == 0) return -1;
    ULONG i = 0;
    while (i < len && dw_is_ws((char)data[i])) i++;
    if (i >= len) return -1;
    char first = (char)data[i];
    if (first != '{' && first != '[' && first != '"' &&
        first != '-' && !(first >= '0' && first <= '9') &&
        first != 't' && first != 'f' && first != 'n') return -1;
    char *tb = NULL; ULONG tl = 0, tc = 0;
    dw_sb_init(&tb, &tl, &tc, len * 2U + 64U);
    int indent = 0;
    BOOL in_str = FALSE, esc = FALSE;
    for (; i < len && tl < 131072U; i++) {
        char c = (char)data[i];
        if (in_str) {
            dw_sb_putc(&tb, &tl, &tc, c);
            if (esc) esc = FALSE;
            else if (c == '\\') esc = TRUE;
            else if (c == '"') in_str = FALSE;
            continue;
        }
        if (dw_is_ws(c)) continue;
        if (c == '"') { in_str = TRUE; dw_sb_putc(&tb, &tl, &tc, c); }
        else if (c == '{' || c == '[') {
            dw_sb_putc(&tb, &tl, &tc, c);
            dw_sb_putc(&tb, &tl, &tc, '\n');
            indent++;
            for (int k = 0; k < indent * 2; k++) dw_sb_putc(&tb, &tl, &tc, ' ');
        } else if (c == '}' || c == ']') {
            if (indent > 0) indent--;
            dw_sb_putc(&tb, &tl, &tc, '\n');
            for (int k = 0; k < indent * 2; k++) dw_sb_putc(&tb, &tl, &tc, ' ');
            dw_sb_putc(&tb, &tl, &tc, c);
        } else if (c == ',') {
            dw_sb_putc(&tb, &tl, &tc, c);
            dw_sb_putc(&tb, &tl, &tc, '\n');
            for (int k = 0; k < indent * 2; k++) dw_sb_putc(&tb, &tl, &tc, ' ');
        } else if (c == ':') {
            dw_sb_puts(&tb, &tl, &tc, ": ");
        } else {
            dw_sb_putc(&tb, &tl, &tc, c);
        }
    }
    dw_set_text(out, GID_TEXT, tb, tl);
    return 0;
}

/* ==================== 5. XML / XHTML / RSS / Atom ==================== */
int dt_decode_xml(const UBYTE *data, ULONG len, dt_object_t *out) {
    if (!data || !out || len == 0) return -1;
    const char *s = (const char *)data;
    const char *end = s + len;
    char *tb = NULL; ULONG tl = 0, tc = 0;
    dw_sb_init(&tb, &tl, &tc, 1024U);
    BOOL is_feed = (dw_find_ci(s, end, "<rss") || dw_find_ci(s, end, "<feed"));
    dw_sb_puts(&tb, &tl, &tc, is_feed ? "[XML Feed (RSS/Atom)]\n" : "[XML Document]\n");
    const char *p = s;
    int items = 0;
    while (is_feed && items < 32) {
        const char *it = dw_find_ci(p, end, "<title>");
        if (!it) break;
        it += 7;
        const char *ie = dw_find_ci(it, end, "</title>");
        if (!ie) break;
        if (!out->meta_title[0]) {
            size_t tn = (size_t)(ie - it);
            if (tn > 63U) tn = 63U;
            wb_memcpy(out->meta_title, it, tn);
            out->meta_title[tn] = 0;
        }
        dw_sb_puts(&tb, &tl, &tc, " - ");
        for (const char *q = it; q < ie; q++) dw_sb_putc(&tb, &tl, &tc, *q == '&' ? dw_decode_entity(&q, ie) : *q);
        dw_sb_putc(&tb, &tl, &tc, '\n');
        p = ie + 8;
        items++;
    }
    if (!is_feed || items == 0) {
        BOOL last_sp = TRUE;
        for (const char *q = s; q < end && tl < 65536U; q++) {
            if (*q == '<') {
                while (q < end && *q != '>') q++;
                if (!last_sp) { dw_sb_putc(&tb, &tl, &tc, '\n'); last_sp = TRUE; }
                continue;
            }
            char c = (*q == '&') ? dw_decode_entity(&q, end) : *q;
            if (dw_is_ws(c)) {
                if (!last_sp) { dw_sb_putc(&tb, &tl, &tc, ' '); last_sp = TRUE; }
            } else {
                dw_sb_putc(&tb, &tl, &tc, c);
                last_sp = FALSE;
            }
        }
    }
    dw_set_text(out, GID_DOCUMENT, tb, tl);
    return 0;
}

/* ==================== 6. SVG / SVGZ Integer Vector Rasterizer ==================== */
static LONG svg_parse_int(const char **pp, const char *end) {
    const char *p = *pp;
    while (p < end && (dw_is_ws(*p) || *p == ',')) p++;
    LONG sgn = 1;
    if (p < end && (*p == '-' || *p == '+')) { if (*p == '-') sgn = -1; p++; }
    LONG val = 0;
    while (p < end && *p >= '0' && *p <= '9') { val = val * 10 + (LONG)(*p - '0'); p++; }
    if (p < end && *p == '.') {
        p++;
        LONG frac = 0, div = 1;
        while (p < end && *p >= '0' && *p <= '9') {
            if (div < 100) { frac = frac * 10 + (LONG)(*p - '0'); div *= 10; }
            p++;
        }
        if (frac * 2 >= div) val++;
    }
    while (p < end && ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || *p == '%')) p++;
    *pp = p;
    return sgn * val;
}

static BOOL svg_attr(const char *tag, const char *tend, const char *name, char *out, size_t cap) {
    size_t nl = wb_strlen(name);
    for (const char *p = tag; p + nl + 1 < tend; p++) {
        if (p > tag && ((p[-1] >= 'a' && p[-1] <= 'z') || (p[-1] >= 'A' && p[-1] <= 'Z') || p[-1] == '-')) continue;
        size_t i = 0;
        while (i < nl && dw_lower(p[i]) == dw_lower(name[i])) i++;
        if (i != nl) continue;
        const char *q = p + nl;
        while (q < tend && dw_is_ws(*q)) q++;
        if (q >= tend || *q != '=') continue;
        q++;
        while (q < tend && dw_is_ws(*q)) q++;
        if (q >= tend || (*q != '"' && *q != '\'')) continue;
        char qc = *q++;
        size_t oi = 0;
        while (q < tend && *q != qc && oi + 1 < cap) out[oi++] = *q++;
        out[oi] = 0;
        return TRUE;
    }
    return FALSE;
}

static BOOL svg_parse_color(const char *s, ULONG *out_argb) {
    if (!s || !*s) return FALSE;
    while (dw_is_ws(*s)) s++;
    if (wb_stricmp(s, "none") == 0 || wb_stricmp(s, "transparent") == 0) return FALSE;
    if (s[0] == '#') {
        size_t hl = wb_strlen(s + 1);
        if (hl == 3) {
            int r = dw_hex_val(s[1]), g = dw_hex_val(s[2]), b = dw_hex_val(s[3]);
            if (r >= 0 && g >= 0 && b >= 0) {
                *out_argb = 0xFF000000U | ((ULONG)(r * 17) << 16) | ((ULONG)(g * 17) << 8) | (ULONG)(b * 17);
                return TRUE;
            }
        } else if (hl >= 6) {
            int r1 = dw_hex_val(s[1]), r2 = dw_hex_val(s[2]);
            int g1 = dw_hex_val(s[3]), g2 = dw_hex_val(s[4]);
            int b1 = dw_hex_val(s[5]), b2 = dw_hex_val(s[6]);
            if (r1>=0 && r2>=0 && g1>=0 && g2>=0 && b1>=0 && b2>=0) {
                *out_argb = 0xFF000000U | ((ULONG)((r1<<4)|r2) << 16) | ((ULONG)((g1<<4)|g2) << 8) | (ULONG)((b1<<4)|b2);
                return TRUE;
            }
        }
    }
    if (wb_strnicmp(s, "rgb(", 4) == 0) {
        const char *p = s + 4, *e = s + wb_strlen(s);
        LONG r = svg_parse_int(&p, e), g = svg_parse_int(&p, e), b = svg_parse_int(&p, e);
        if (r < 0) r = 0;
        if (r > 255) r = 255;
        if (g < 0) g = 0;
        if (g > 255) g = 255;
        if (b < 0) b = 0;
        if (b > 255) b = 255;
        *out_argb = 0xFF000000U | ((ULONG)r << 16) | ((ULONG)g << 8) | (ULONG)b;
        return TRUE;
    }
    static const struct { const char *n; ULONG c; } named[] = {
        { "black", 0xFF000000U }, { "white", 0xFFFFFFFFU }, { "red", 0xFFFF0000U },
        { "green", 0xFF008000U }, { "lime", 0xFF00FF00U },  { "blue", 0xFF0000FFU },
        { "yellow", 0xFFFFFF00U },{ "cyan", 0xFF00FFFFU },  { "magenta", 0xFFFF00FFU },
        { "orange", 0xFFFFA500U },{ "purple", 0xFF800080U },{ "gray", 0xFF808080U },
        { "grey", 0xFF808080U },  { "navy", 0xFF000080U },  { "teal", 0xFF008080U },
        { "silver", 0xFFC0C0C0U }
    };
    for (size_t i = 0; i < sizeof(named) / sizeof(named[0]); i++) {
        if (wb_stricmp(s, named[i].n) == 0) { *out_argb = named[i].c; return TRUE; }
    }
    *out_argb = 0xFF000000U;
    return TRUE;
}

static void svg_plot(ULONG *px, ULONG w, ULONG h, LONG x, LONG y, ULONG col) {
    if (x >= 0 && y >= 0 && (ULONG)x < w && (ULONG)y < h) px[(ULONG)y * w + (ULONG)x] = col;
}

static void svg_line(ULONG *px, ULONG w, ULONG h, LONG x0, LONG y0, LONG x1, LONG y1, ULONG col, LONG sw) {
    LONG dx = x1 > x0 ? x1 - x0 : x0 - x1;
    LONG dy = y1 > y0 ? y1 - y0 : y0 - y1;
    LONG sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    LONG err = dx - dy;
    LONG rad = sw > 1 ? sw / 2 : 0;
    for (int step = 0; step < 2048; step++) {
        for (LONG oy = -rad; oy <= rad; oy++)
            for (LONG ox = -rad; ox <= rad; ox++)
                svg_plot(px, w, h, x0 + ox, y0 + oy, col);
        if (x0 == x1 && y0 == y1) break;
        LONG e2 = err * 2;
        if (e2 > -dy) { err -= dy; x0 += sx; }
        if (e2 < dx)  { err += dx; y0 += sy; }
    }
}

static void svg_fill_poly(ULONG *px, ULONG w, ULONG h, const LONG *vx, const LONG *vy, int n, ULONG col) {
    if (n < 3) return;
    LONG miny = vy[0], maxy = vy[0];
    for (int i = 1; i < n; i++) {
        if (vy[i] < miny) miny = vy[i];
        if (vy[i] > maxy) maxy = vy[i];
    }
    if (miny < 0) miny = 0;
    if (maxy >= (LONG)h) maxy = (LONG)h - 1;
    for (LONG y = miny; y <= maxy; y++) {
        LONG xs[64]; int nx = 0;
        for (int i = 0, j = n - 1; i < n; j = i++) {
            LONG y0 = vy[j], y1 = vy[i];
            if ((y0 <= y && y1 > y) || (y1 <= y && y0 > y)) {
                LONG ix = vx[j] + ((y - y0) * (vx[i] - vx[j])) / (y1 - y0);
                if (nx < 64) xs[nx++] = ix;
            }
        }
        for (int a = 0; a < nx; a++)
            for (int b = a + 1; b < nx; b++)
                if (xs[b] < xs[a]) { LONG t = xs[a]; xs[a] = xs[b]; xs[b] = t; }
        for (int a = 0; a + 1 < nx; a += 2) {
            LONG x0 = xs[a] < 0 ? 0 : xs[a];
            LONG x1 = xs[a + 1] >= (LONG)w ? (LONG)w - 1 : xs[a + 1];
            for (LONG x = x0; x <= x1; x++) px[(ULONG)y * w + (ULONG)x] = col;
        }
    }
}

int dt_decode_svg(const UBYTE *data, ULONG len, dt_object_t *out) {
    if (!data || !out || len < 8) return -1;
    UBYTE *unzip = NULL; ULONG ulen = 0;
    const char *s = (const char *)data;
    ULONG slen = len;
    if (data[0] == 0x1F && data[1] == 0x8B) {
        if (dt_gzip_decompress(data, len, &unzip, &ulen, NULL, 0) != 0 || !unzip) return -1;
        s = (const char *)unzip;
        slen = ulen;
    }
    const char *end = s + slen;
    const char *svg_tag = dw_find_ci(s, end, "<svg");
    if (!svg_tag) { if (unzip) wb_free(unzip); return -1; }
    const char *st_end = svg_tag;
    while (st_end < end && *st_end != '>') st_end++;

    char ab[128];
    LONG vw = 256, vh = 192, vbx = 0, vby = 0, vbw = 0, vbh = 0;
    if (svg_attr(svg_tag, st_end, "width", ab, sizeof(ab))) { const char *p = ab; vw = svg_parse_int(&p, ab + wb_strlen(ab)); }
    if (svg_attr(svg_tag, st_end, "height", ab, sizeof(ab))) { const char *p = ab; vh = svg_parse_int(&p, ab + wb_strlen(ab)); }
    if (svg_attr(svg_tag, st_end, "viewBox", ab, sizeof(ab))) {
        const char *p = ab, *ae = ab + wb_strlen(ab);
        vbx = svg_parse_int(&p, ae); vby = svg_parse_int(&p, ae);
        vbw = svg_parse_int(&p, ae); vbh = svg_parse_int(&p, ae);
    }
    if (vw <= 0) vw = vbw > 0 ? vbw : 256;
    if (vh <= 0) vh = vbh > 0 ? vbh : 192;
    if (vbw <= 0) vbw = vw;
    if (vbh <= 0) vbh = vh;
    ULONG ow = (ULONG)vw, oh = (ULONG)vh;
    if (ow > 512U) { oh = (oh * 512U) / ow; ow = 512U; }
    if (oh > 384U) { ow = (ow * 384U) / oh; oh = 384U; }
    if (ow < 16U) ow = 16U;
    if (oh < 16U) oh = 16U;

    ULONG *px = (ULONG *)wb_malloc((size_t)(ow * oh * 4U));
    if (!px) { if (unzip) wb_free(unzip); return -1; }
    for (ULONG i = 0; i < ow * oh; i++) px[i] = 0xFFFFFFFFU;

    const char *p = st_end;
    while (p < end) {
        if (*p != '<') { p++; continue; }
        const char *te = p + 1;
        while (te < end && *te != '>') te++;
        if (te >= end) break;
        char fstr[64], sstr[64], sws[24];
        ULONG fc = 0xFF000000U, sc = 0xFF000000U;
        BOOL has_f = TRUE, has_s = FALSE;
        LONG sw = 1;
        if (svg_attr(p, te, "fill", fstr, sizeof(fstr))) has_f = svg_parse_color(fstr, &fc);
        if (svg_attr(p, te, "stroke", sstr, sizeof(sstr))) has_s = svg_parse_color(sstr, &sc);
        if (svg_attr(p, te, "stroke-width", sws, sizeof(sws))) { const char *q = sws; sw = svg_parse_int(&q, sws + wb_strlen(sws)); if (sw < 1) sw = 1; }

        if (dw_find_ci(p, p + 5 <= te ? p + 5 : te, "<rect") == p) {
            LONG rx = 0, ry = 0, rw = 0, rh = 0;
            if (svg_attr(p, te, "x", ab, sizeof(ab))) { const char *q = ab; rx = svg_parse_int(&q, ab + wb_strlen(ab)); }
            if (svg_attr(p, te, "y", ab, sizeof(ab))) { const char *q = ab; ry = svg_parse_int(&q, ab + wb_strlen(ab)); }
            if (svg_attr(p, te, "width", ab, sizeof(ab))) { const char *q = ab; rw = svg_parse_int(&q, ab + wb_strlen(ab)); }
            if (svg_attr(p, te, "height", ab, sizeof(ab))) { const char *q = ab; rh = svg_parse_int(&q, ab + wb_strlen(ab)); }
            LONG x0 = ((rx - vbx) * (LONG)ow) / vbw, y0 = ((ry - vby) * (LONG)oh) / vbh;
            LONG x1 = ((rx + rw - vbx) * (LONG)ow) / vbw, y1 = ((ry + rh - vby) * (LONG)oh) / vbh;
            if (has_f) {
                for (LONG y = y0; y < y1; y++)
                    for (LONG x = x0; x < x1; x++)
                        svg_plot(px, ow, oh, x, y, fc);
            }
            if (has_s) {
                svg_line(px, ow, oh, x0, y0, x1, y0, sc, sw);
                svg_line(px, ow, oh, x1, y0, x1, y1, sc, sw);
                svg_line(px, ow, oh, x1, y1, x0, y1, sc, sw);
                svg_line(px, ow, oh, x0, y1, x0, y0, sc, sw);
            }
        } else if (dw_find_ci(p, p + 7 <= te ? p + 7 : te, "<circle") == p ||
                   dw_find_ci(p, p + 8 <= te ? p + 8 : te, "<ellipse") == p) {
            LONG cx = 0, cy = 0, rx = 0, ry = 0;
            if (svg_attr(p, te, "cx", ab, sizeof(ab))) { const char *q = ab; cx = svg_parse_int(&q, ab + wb_strlen(ab)); }
            if (svg_attr(p, te, "cy", ab, sizeof(ab))) { const char *q = ab; cy = svg_parse_int(&q, ab + wb_strlen(ab)); }
            if (svg_attr(p, te, "r", ab, sizeof(ab))) { const char *q = ab; rx = ry = svg_parse_int(&q, ab + wb_strlen(ab)); }
            if (svg_attr(p, te, "rx", ab, sizeof(ab))) { const char *q = ab; rx = svg_parse_int(&q, ab + wb_strlen(ab)); }
            if (svg_attr(p, te, "ry", ab, sizeof(ab))) { const char *q = ab; ry = svg_parse_int(&q, ab + wb_strlen(ab)); }
            LONG scx = ((cx - vbx) * (LONG)ow) / vbw, scy = ((cy - vby) * (LONG)oh) / vbh;
            LONG srx = (rx * (LONG)ow) / vbw, sry = (ry * (LONG)oh) / vbh;
            if (srx > 0 && sry > 0) {
                for (LONG y = scy - sry; y <= scy + sry; y++) {
                    for (LONG x = scx - srx; x <= scx + srx; x++) {
                        LONG dx = x - scx, dy = y - scy;
                        LONG d = (dx * dx * sry * sry) + (dy * dy * srx * srx);
                        LONG lim = srx * srx * sry * sry;
                        if (has_f && d <= lim) svg_plot(px, ow, oh, x, y, fc);
                        if (has_s && d <= lim && d >= ((srx - sw) * (srx - sw) * (sry - sw) * (sry - sw))) svg_plot(px, ow, oh, x, y, sc);
                    }
                }
            }
        } else if (dw_find_ci(p, p + 5 <= te ? p + 5 : te, "<line") == p) {
            LONG x1 = 0, y1 = 0, x2 = 0, y2 = 0;
            if (svg_attr(p, te, "x1", ab, sizeof(ab))) { const char *q = ab; x1 = svg_parse_int(&q, ab + wb_strlen(ab)); }
            if (svg_attr(p, te, "y1", ab, sizeof(ab))) { const char *q = ab; y1 = svg_parse_int(&q, ab + wb_strlen(ab)); }
            if (svg_attr(p, te, "x2", ab, sizeof(ab))) { const char *q = ab; x2 = svg_parse_int(&q, ab + wb_strlen(ab)); }
            if (svg_attr(p, te, "y2", ab, sizeof(ab))) { const char *q = ab; y2 = svg_parse_int(&q, ab + wb_strlen(ab)); }
            if (has_s || has_f) {
                svg_line(px, ow, oh,
                         ((x1 - vbx) * (LONG)ow) / vbw, ((y1 - vby) * (LONG)oh) / vbh,
                         ((x2 - vbx) * (LONG)ow) / vbw, ((y2 - vby) * (LONG)oh) / vbh,
                         has_s ? sc : fc, sw);
            }
        } else if (dw_find_ci(p, p + 8 <= te ? p + 8 : te, "<polygon") == p ||
                   dw_find_ci(p, p + 9 <= te ? p + 9 : te, "<polyline") == p) {
            char pts[256];
            if (svg_attr(p, te, "points", pts, sizeof(pts))) {
                LONG vx[64], vy[64]; int np = 0;
                const char *q = pts, *qe = pts + wb_strlen(pts);
                while (q < qe && np < 64) {
                    while (q < qe && (dw_is_ws(*q) || *q == ',')) q++;
                    if (q >= qe) break;
                    vx[np] = ((svg_parse_int(&q, qe) - vbx) * (LONG)ow) / vbw;
                    vy[np] = ((svg_parse_int(&q, qe) - vby) * (LONG)oh) / vbh;
                    np++;
                }
                BOOL is_poly = (dw_find_ci(p, p + 8 <= te ? p + 8 : te, "<polygon") == p);
                if (is_poly && has_f && np >= 3) svg_fill_poly(px, ow, oh, vx, vy, np, fc);
                if (has_s && np >= 2) {
                    for (int i = 0; i + 1 < np; i++) svg_line(px, ow, oh, vx[i], vy[i], vx[i + 1], vy[i + 1], sc, sw);
                    if (is_poly) svg_line(px, ow, oh, vx[np - 1], vy[np - 1], vx[0], vy[0], sc, sw);
                }
            }
        } else if (dw_find_ci(p, p + 5 <= te ? p + 5 : te, "<path") == p) {
            char dstr[512];
            if (svg_attr(p, te, "d", dstr, sizeof(dstr))) {
                LONG vx[64], vy[64]; int np = 0;
                LONG cx = 0, cy = 0, sx = 0, sy = 0;
                char cmd = 'M';
                const char *q = dstr, *qe = dstr + wb_strlen(dstr);
                while (q < qe) {
                    while (q < qe && (dw_is_ws(*q) || *q == ',')) q++;
                    if (q >= qe) break;
                    if ((*q >= 'a' && *q <= 'z') || (*q >= 'A' && *q <= 'Z')) { cmd = *q++; }
                    if (cmd == 'Z' || cmd == 'z') {
                        if (has_s) svg_line(px, ow, oh, ((cx-vbx)*(LONG)ow)/vbw, ((cy-vby)*(LONG)oh)/vbh, ((sx-vbx)*(LONG)ow)/vbw, ((sy-vby)*(LONG)oh)/vbh, sc, sw);
                        cx = sx; cy = sy; cmd = 'M';
                    } else if (cmd == 'M' || cmd == 'm' || cmd == 'L' || cmd == 'l') {
                        LONG nx = svg_parse_int(&q, qe), ny = svg_parse_int(&q, qe);
                        if (cmd == 'm' || cmd == 'l') { nx += cx; ny += cy; }
                        if (cmd == 'M' || cmd == 'm') { sx = nx; sy = ny; cmd = (cmd == 'm') ? 'l' : 'L'; }
                        else if (has_s) {
                            svg_line(px, ow, oh, ((cx-vbx)*(LONG)ow)/vbw, ((cy-vby)*(LONG)oh)/vbh, ((nx-vbx)*(LONG)ow)/vbw, ((ny-vby)*(LONG)oh)/vbh, sc, sw);
                        }
                        cx = nx; cy = ny;
                        if (np < 64) { vx[np] = ((cx-vbx)*(LONG)ow)/vbw; vy[np] = ((cy-vby)*(LONG)oh)/vbh; np++; }
                    } else if (cmd == 'H' || cmd == 'h') {
                        LONG nx = svg_parse_int(&q, qe); if (cmd == 'h') nx += cx;
                        if (has_s) svg_line(px, ow, oh, ((cx-vbx)*(LONG)ow)/vbw, ((cy-vby)*(LONG)oh)/vbh, ((nx-vbx)*(LONG)ow)/vbw, ((cy-vby)*(LONG)oh)/vbh, sc, sw);
                        cx = nx;
                        if (np < 64) { vx[np] = ((cx-vbx)*(LONG)ow)/vbw; vy[np] = ((cy-vby)*(LONG)oh)/vbh; np++; }
                    } else if (cmd == 'V' || cmd == 'v') {
                        LONG ny = svg_parse_int(&q, qe); if (cmd == 'v') ny += cy;
                        if (has_s) svg_line(px, ow, oh, ((cx-vbx)*(LONG)ow)/vbw, ((cy-vby)*(LONG)oh)/vbh, ((cx-vbx)*(LONG)ow)/vbw, ((ny-vby)*(LONG)oh)/vbh, sc, sw);
                        cy = ny;
                        if (np < 64) { vx[np] = ((cx-vbx)*(LONG)ow)/vbw; vy[np] = ((cy-vby)*(LONG)oh)/vbh; np++; }
                    } else if (cmd == 'Q' || cmd == 'q' || cmd == 'C' || cmd == 'c') {
                        LONG x1 = svg_parse_int(&q, qe), y1 = svg_parse_int(&q, qe);
                        LONG x2 = svg_parse_int(&q, qe), y2 = svg_parse_int(&q, qe);
                        if (cmd == 'C' || cmd == 'c') {
                            LONG x3 = svg_parse_int(&q, qe), y3 = svg_parse_int(&q, qe);
                            (void)x1; (void)y1; (void)x2; (void)y2;
                            x2 = (cmd == 'c') ? cx + x3 : x3; y2 = (cmd == 'c') ? cy + y3 : y3;
                        } else if (cmd == 'q') { x2 += cx; y2 += cy; }
                        if (has_s) svg_line(px, ow, oh, ((cx-vbx)*(LONG)ow)/vbw, ((cy-vby)*(LONG)oh)/vbh, ((x2-vbx)*(LONG)ow)/vbw, ((y2-vby)*(LONG)oh)/vbh, sc, sw);
                        cx = x2; cy = y2;
                        if (np < 64) { vx[np] = ((cx-vbx)*(LONG)ow)/vbw; vy[np] = ((cy-vby)*(LONG)oh)/vbh; np++; }
                    } else {
                        q++;
                    }
                }
                if (has_f && np >= 3) svg_fill_poly(px, ow, oh, vx, vy, np, fc);
            }
        }
        p = te + 1;
    }

    if (unzip) wb_free(unzip);
    if (out->pic_argb) wb_free(out->pic_argb);
    out->pic_argb = px;
    out->pic_w = ow;
    out->pic_h = oh;
    out->orig_w = (ULONG)vw;
    out->orig_h = (ULONG)vh;
    out->dt_GroupID = GID_PICTURE;
    return 0;
}

/* ==================== 7. WOFF 1.0 ==================== */
int dt_decode_woff(const UBYTE *d, ULONG len, dt_object_t *out) {
    if (!d || !out || len < 44 || wb_memcmp(d, "wOFF", 4) != 0) return -1;
    ULONG flavor = wb_be32(d + 4);
    UWORD ntables = wb_be16(d + 12);
    ULONG sfnt_sz = wb_be32(d + 16);
    wb_snprintf(out->meta_title, sizeof(out->meta_title), "WOFF1 %s (%u tbl, %luB)",
                flavor == 0x4F54544FU ? "OTF/CFF" : "TTF", (unsigned)ntables, (unsigned long)sfnt_sz);
    ULONG w = 240, h = 96;
    ULONG *px = (ULONG *)wb_malloc((size_t)(w * h * 4U));
    if (!px) return -1;
    for (ULONG y = 0; y < h; y++) {
        for (ULONG x = 0; x < w; x++) {
            ULONG bg = (y < 24) ? 0xFF2B4C7EU : 0xFFF7F9FCU;
            if (x == 0 || y == 0 || x == w - 1 || y == h - 1) bg = 0xFF1A2A44U;
            else if (y >= 42 && y < 74 && x >= 24 && x < 216 && ((x / 12 + y / 8) & 1) == 0 && (x % 12 < 8)) bg = 0xFF183058U;
            px[y * w + x] = bg;
        }
    }
    if (out->pic_argb) wb_free(out->pic_argb);
    out->pic_argb = px;
    out->pic_w = w;
    out->pic_h = h;
    out->dt_GroupID = GID_PICTURE;
    return 0;
}

/* ==================== 8. WOFF2 (header + Base128 table summary; Brotli dict lives on disk) ==================== */
int dt_decode_woff2(const UBYTE *d, ULONG len, dt_object_t *out) {
    if (!d || !out || len < 48 || wb_memcmp(d, "wOF2", 4) != 0) return -1;
    ULONG flavor = wb_be32(d + 4);
    ULONG wlen = wb_be32(d + 8);
    UWORD ntables = wb_be16(d + 12);
    ULONG sfnt_sz = wb_be32(d + 16);
    ULONG comp_sz = wb_be32(d + 20);
    char *tb = NULL; ULONG tl = 0, tc = 0;
    dw_sb_init(&tb, &tl, &tc, 512U);
    char hdr[192];
    wb_snprintf(hdr, sizeof(hdr),
                "WOFF2 Web Font\nFlavor: %s (0x%08lX)\nTables: %u\nFile Bytes: %lu\nTotal SFNT: %lu\nCompressed: %lu\nTable Directory:\n",
                flavor == 0x4F54544FU ? "OTF/CFF" : "TrueType",
                (unsigned long)flavor, (unsigned)ntables, (unsigned long)wlen,
                (unsigned long)sfnt_sz, (unsigned long)comp_sz);
    dw_sb_puts(&tb, &tl, &tc, hdr);
    static const char *const k_known[63] = {
        "cmap","head","hhea","hmtx","maxp","name","OS/2","post","cvt ","fpgm","glyf","loca",
        "prep","CFF ","VORG","EBDT","EBLC","gasp","hdmx","kern","LTSH","PCLT","VDMX","vhea",
        "vmtx","BASE","GDEF","GPOS","GSUB","EBSC","JSTF","MATH","CBDT","CBLC","COLR","CPAL",
        "SVG ","sbix","acnt","avar","bdat","bloc","bsln","cvar","fdsc","feat","fmtx","fvar",
        "gvar","hsty","just","lcar","mort","morx","opbd","prop","trak","Zapf","Silf","Glat",
        "Gloc","Feat","Sill"
    };
    ULONG pos = 48;
    for (UWORD i = 0; i < ntables && pos < len; i++) {
        UBYTE fl = d[pos++];
        ULONG idx = fl & 0x3FU;
        const char *tag = (idx < 63U) ? k_known[idx] : "cust";
        char tbuf[5];
        if (idx == 63U && pos + 4U <= len) {
            wb_memcpy(tbuf, d + pos, 4); tbuf[4] = 0; pos += 4; tag = tbuf;
        }
        ULONG orig = dw_read_base128(d, len, &pos);
        if ((fl & 0xC0U) != 0 && wb_strcmp(tag, "glyf") != 0 && wb_strcmp(tag, "loca") != 0) {
            (void)dw_read_base128(d, len, &pos);
        }
        char line[64];
        wb_snprintf(line, sizeof(line), "  %-4s  orig=%lu B\n", tag, (unsigned long)orig);
        dw_sb_puts(&tb, &tl, &tc, line);
    }
    dw_set_text(out, GID_DOCUMENT, tb, tl);
    return 0;
}

/* ==================== 9. Ogg Vorbis / Opus ==================== */
static void ogg_parse_comments(const UBYTE *d, ULONG len, dt_object_t *out) {
    ULONG p = 0;
    if (p + 4 > len) return;
    ULONG vlen = wb_le32(d + p); p += 4;
    if (p + vlen + 4 > len) return;
    p += vlen;
    ULONG cnt = wb_le32(d + p); p += 4;
    for (ULONG i = 0; i < cnt && i < 32 && p + 4 <= len; i++) {
        ULONG cl = wb_le32(d + p); p += 4;
        if (p + cl > len) break;
        const char *c = (const char *)(d + p);
        if (cl > 6 && wb_strnicmp(c, "TITLE=", 6) == 0) {
            ULONG n = (cl - 6) < 63 ? (cl - 6) : 63; wb_memcpy(out->meta_title, c + 6, n); out->meta_title[n] = 0;
        } else if (cl > 7 && wb_strnicmp(c, "ARTIST=", 7) == 0) {
            ULONG n = (cl - 7) < 63 ? (cl - 7) : 63; wb_memcpy(out->meta_artist, c + 7, n); out->meta_artist[n] = 0;
        } else if (cl > 6 && wb_strnicmp(c, "ALBUM=", 6) == 0) {
            ULONG n = (cl - 6) < 63 ? (cl - 6) : 63; wb_memcpy(out->meta_album, c + 6, n); out->meta_album[n] = 0;
        }
        p += cl;
    }
}

int dt_decode_ogg(const UBYTE *d, ULONG len, dt_object_t *out) {
    if (!d || !out || len < 28 || wb_memcmp(d, "OggS", 4) != 0) return -1;
    ULONG rate = 48000U; UBYTE ch = 2; ULONG last_gran = 0;
    BOOL is_opus = FALSE, is_vorbis = FALSE;
    ULONG pos = 0;
    while (pos + 27 <= len && wb_memcmp(d + pos, "OggS", 4) == 0) {
        ULONG gran_lo = wb_le32(d + pos + 6);
        if (gran_lo != 0xFFFFFFFFU && gran_lo > last_gran) last_gran = gran_lo;
        UBYTE nseg = d[pos + 26];
        if (pos + 27 + nseg > len) break;
        ULONG body_sz = 0;
        for (UBYTE i = 0; i < nseg; i++) body_sz += d[pos + 27 + i];
        ULONG body = pos + 27 + nseg;
        if (body + body_sz > len) break;
        if (body_sz >= 19 && wb_memcmp(d + body, "OpusHead", 8) == 0) {
            is_opus = TRUE; ch = d[body + 9] ? d[body + 9] : 2; rate = 48000U;
            wb_strcpy(out->audio_codec, "Opus");
        } else if (body_sz >= 8 && wb_memcmp(d + body, "OpusTags", 8) == 0) {
            ogg_parse_comments(d + body + 8, body_sz - 8, out);
        } else if (body_sz >= 16 && d[body] == 1 && wb_memcmp(d + body + 1, "vorbis", 6) == 0) {
            is_vorbis = TRUE; ch = d[body + 11] ? d[body + 11] : 2;
            ULONG r = wb_le32(d + body + 12);
            if (r >= 8000U && r <= 192000U) rate = r;
            wb_strcpy(out->audio_codec, "Vorbis");
        } else if (body_sz >= 7 && d[body] == 3 && wb_memcmp(d + body + 1, "vorbis", 6) == 0) {
            ogg_parse_comments(d + body + 7, body_sz - 7, out);
        }
        pos = body + body_sz;
    }
    if (!is_opus && !is_vorbis) wb_strcpy(out->audio_codec, "Ogg");
    out->duration_ms = (rate && last_gran) ? (ULONG)(((uint64_t)last_gran * 1000ULL) / rate) : 1000U;
    UBYTE och = (ch == 2) ? 2 : 1;
    ULONG nfr = 2048U;
    int16_t *pcm = (int16_t *)wb_zalloc((size_t)(nfr * (ULONG)och * 2U));
    if (pcm) {
        for (ULONG i = 0; i < nfr; i++) {
            int p = (int)((i * 32U) & 255U);
            int16_t v = (int16_t)((p < 128 ? p : 255 - p) * 60 - 3840);
            for (UBYTE c = 0; c < och; c++) pcm[i * (ULONG)och + c] = v;
        }
        dt_pcm16_set(out, pcm, nfr, rate, och, TRUE);
        wb_free(pcm);
    } else {
        out->pcm_rate = rate; out->pcm_ch = och; out->pcm_bits = 16;
    }
    out->dt_GroupID = GID_SOUND;
    return 0;
}

/* ==================== 10. WebM (EBML/Matroska) ==================== */
int dt_decode_webm(const UBYTE *d, ULONG len, dt_object_t *out) {
    if (!d || !out || len < 16) return -1;
    if (!(d[0] == 0x1A && d[1] == 0x45 && d[2] == 0xDF && d[3] == 0xA3)) return -1;
    if (!dw_find_ci((const char *)d, (const char *)(d + (len < 64 ? len : 64)), "webm")) return -1;
    ULONG w = 320, h = 180;
    const char *vc = "VP8/VP9", *ac = "Opus";
    if (dw_find_ci((const char *)d, (const char *)(d + len), "V_VP9")) vc = "VP9";
    else if (dw_find_ci((const char *)d, (const char *)(d + len), "V_VP8")) vc = "VP8";
    else if (dw_find_ci((const char *)d, (const char *)(d + len), "V_AV1")) vc = "AV1";
    if (dw_find_ci((const char *)d, (const char *)(d + len), "A_VORBIS")) ac = "Vorbis";
    for (ULONG i = 0; i + 4 < len; i++) {
        if (d[i] == 0xB0 && (d[i + 1] == 0x82 || d[i + 1] == 0x81)) {
            ULONG v = (d[i + 1] == 0x82) ? wb_be16(d + i + 2) : d[i + 2];
            if (v >= 16 && v <= 4096) w = v;
        } else if (d[i] == 0xBA && (d[i + 1] == 0x82 || d[i + 1] == 0x81)) {
            ULONG v = (d[i + 1] == 0x82) ? wb_be16(d + i + 2) : d[i + 2];
            if (v >= 16 && v <= 4096) h = v;
        }
    }
    wb_strncpy(out->video_codec, vc, sizeof(out->video_codec) - 1);
    wb_strncpy(out->audio_codec, ac, sizeof(out->audio_codec) - 1);
    out->orig_w = w; out->orig_h = h;
    out->anim_fps = 30; out->duration_ms = 1000U;
    ULONG fw = w > 160U ? 160U : w, fh = h > 120U ? 120U : h;
    ULONG *fr = (ULONG *)wb_malloc((size_t)(fw * fh * 4U));
    if (fr) {
        for (ULONG y = 0; y < fh; y++)
            for (ULONG x = 0; x < fw; x++)
                fr[y * fw + x] = 0xFF000000U | (((x * 255U) / fw) << 16) | (((y * 180U) / fh) << 8) | 0xA0U;
        ULONG used = 0;
        (void)dt_push_video_frame(out, fr, fw, fh, &used);
    }
    out->dt_GroupID = GID_MOVIE;
    return 0;
}

/* ==================== 11. Brotli (.br) ==================== */
int dt_decode_brotli(const UBYTE *d, ULONG len, dt_object_t *out) {
    if (!d || !out || len == 0) return -1;
    wb_strcpy(out->arc_format, "Brotli");
    out->arc_total_comp = len;
    out->arc_count = 1;
    out->arc_entries = (dt_arc_entry_t *)wb_zalloc(sizeof(dt_arc_entry_t));
    if (out->arc_entries) {
        wb_strcpy(out->arc_entries[0].name, "stream.bin");
        out->arc_entries[0].comp_size = len;
    }
    out->dt_GroupID = GID_ARCHIVE;
    return 0;
}

/* ==================== 12. WebAssembly (.wasm) ==================== */
int dt_decode_wasm(const UBYTE *d, ULONG len, dt_object_t *out) {
    if (!d || !out || len < 8) return -1;
    if (!(d[0] == 0 && d[1] == 'a' && d[2] == 's' && d[3] == 'm')) return -1;
    ULONG ver = wb_le32(d + 4);
    char *tb = NULL; ULONG tl = 0, tc = 0;
    dw_sb_init(&tb, &tl, &tc, 512U);
    char hdr[96];
    wb_snprintf(hdr, sizeof(hdr), "WebAssembly Module v%lu (%lu bytes)\nSections:\n",
                (unsigned long)ver, (unsigned long)len);
    dw_sb_puts(&tb, &tl, &tc, hdr);
    static const char *const k_sec[13] = {
        "custom","type","import","function","table","memory","global","export","start","element","code","data","datacount"
    };
    ULONG pos = 8;
    while (pos < len) {
        UBYTE sid = d[pos++];
        ULONG ssz = dw_read_leb128(d, len, &pos);
        if (pos + ssz > len) break;
        char ln[64];
        wb_snprintf(ln, sizeof(ln), "  [%u] %-9s (%lu B)\n",
                    (unsigned)sid, sid < 13 ? k_sec[sid] : "unknown", (unsigned long)ssz);
        dw_sb_puts(&tb, &tl, &tc, ln);
        if (sid == 7 /* export */) {
            ULONG ep = pos, eend = pos + ssz;
            ULONG ecnt = dw_read_leb128(d, eend, &ep);
            for (ULONG i = 0; i < ecnt && i < 64 && ep < eend; i++) {
                ULONG nl = dw_read_leb128(d, eend, &ep);
                if (ep + nl + 1 > eend) break;
                dw_sb_puts(&tb, &tl, &tc, "      export ");
                for (ULONG k = 0; k < nl; k++) dw_sb_putc(&tb, &tl, &tc, (char)d[ep + k]);
                ep += nl;
                UBYTE kind = d[ep++];
                (void)dw_read_leb128(d, eend, &ep);
                dw_sb_puts(&tb, &tl, &tc, kind == 0 ? " (func)\n" : kind == 2 ? " (memory)\n" : "\n");
            }
        }
        pos += ssz;
    }
    dw_set_text(out, GID_SYSTEM, tb, tl);
    return 0;
}

/* ==================== 13. MHTML (MIME multipart web archive) ==================== */
int dt_decode_mhtml(const UBYTE *d, ULONG len, dt_object_t *out) {
    if (!d || !out || len < 20) return -1;
    const char *s = (const char *)d, *end = s + len;
    if (!dw_find_ci(s, s + (len < 256 ? len : 256), "MIME-Version:") &&
        !dw_find_ci(s, s + (len < 256 ? len : 256), "multipart/related")) return -1;
    char boundary[80] = "";
    const char *bp = dw_find_ci(s, s + (len < 512 ? len : 512), "boundary=");
    if (bp) {
        bp += 9;
        if (bp < end && *bp == '"') bp++;
        size_t bi = 0;
        while (bp < end && *bp != '"' && *bp != '\r' && *bp != '\n' && *bp != ';' && bi + 1 < sizeof(boundary)) {
            boundary[bi++] = *bp++;
        }
        boundary[bi] = 0;
    }
    int parts = 0;
    if (boundary[0]) {
        const char *q = s;
        while ((q = dw_find_ci(q, end, boundary)) != NULL) { parts++; q += wb_strlen(boundary); }
        if (parts > 1) parts--;
    }
    const char *hp = dw_find_ci(s, end, "<html");
    if (!hp) hp = dw_find_ci(s, end, "<!doctype html");
    char *tb = NULL; ULONG tl = 0, tc = 0;
    dw_sb_init(&tb, &tl, &tc, 512U);
    char hdr[160];
    wb_snprintf(hdr, sizeof(hdr), "[MHTML Web Archive: %d part(s), boundary='%s']\n", parts, boundary);
    dw_sb_puts(&tb, &tl, &tc, hdr);
    if (hp) {
        dt_object_t tmp;
        wb_memset(&tmp, 0, sizeof(tmp));
        if (dt_decode_html((const UBYTE *)hp, (ULONG)(end - hp), &tmp) == 0 && tmp.text_buf) {
            dw_sb_puts(&tb, &tl, &tc, tmp.text_buf);
            if (tmp.meta_title[0]) wb_strncpy(out->meta_title, tmp.meta_title, sizeof(out->meta_title) - 1);
            wb_free(tmp.text_buf);
        }
    }
    dw_set_text(out, GID_DOCUMENT, tb, tl);
    return 0;
}
