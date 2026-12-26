/* Clean-room ISO 32000-1 PDF 1.4 parser, FlateDecode/RLE decoder,
 * outline/link navigator, full-text search engine, and ARGB32 page renderer.
 * Shared by AmigaPDF 2.0 and AiXHelp 1.0 (strict C11, links -lz).
 */
#define _POSIX_C_SOURCE 200809L
#include "pdf_core.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <zlib.h>

#include "bp_font_cp437.h"

/* ---------------- Helpers ---------------- */

static void pc_copy_str(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static char *pc_strdup(const char *s, size_t n) {
    char *p = (char *)malloc(n + 1);
    if (!p) return NULL;
    if (n > 0) memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static int ci_find_substr(const char *hay, int hlen, const char *needle) {
    if (!hay || !needle || !needle[0]) return -1;
    int nlen = (int)strlen(needle);
    if (nlen <= 0 || nlen > hlen) return -1;
    for (int i = 0; i <= hlen - nlen; i++) {
        int j = 0;
        while (j < nlen &&
               tolower((unsigned char)hay[i + j]) == tolower((unsigned char)needle[j])) {
            j++;
        }
        if (j == nlen) return i;
    }
    return -1;
}

static unsigned char *read_file_all(const char *path, size_t *out_len) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    if (sz < 0) sz = 0;
    if (sz > 16L * 1024L * 1024L) sz = 16L * 1024L * 1024L;
    fseek(fp, 0, SEEK_SET);
    unsigned char *buf = (unsigned char *)malloc((size_t)sz + 1);
    if (!buf) {
        fclose(fp);
        return NULL;
    }
    size_t n = fread(buf, 1, (size_t)sz, fp);
    buf[n] = 0;
    fclose(fp);
    if (out_len) *out_len = n;
    return buf;
}

static int is_pdf_delim(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' ||
           c == '(' || c == ')' || c == '<' || c == '>' ||
           c == '[' || c == ']' || c == '/' || c == '%';
}

static uint32_t rgb_floats_to_argb(float r, float g, float b) {
    int ri = (int)(r * 255.0f + 0.5f);
    int gi = (int)(g * 255.0f + 0.5f);
    int bi = (int)(b * 255.0f + 0.5f);
    if (ri < 0) ri = 0; else if (ri > 255) ri = 255;
    if (gi < 0) gi = 0; else if (gi > 255) gi = 255;
    if (bi < 0) bi = 0; else if (bi > 255) bi = 255;
    return 0xFF000000U | ((uint32_t)ri << 16) | ((uint32_t)gi << 8) | (uint32_t)bi;
}

/* ---------------- Object Index & Dictionary Lookups ---------------- */

static int index_objects(pdf_doc_t *doc) {
    const unsigned char *d = doc->raw;
    size_t len = doc->raw_len;
    int cap = 128;
    int cnt = 0;
    pdf_obj_entry_t *arr = (pdf_obj_entry_t *)malloc((size_t)cap * sizeof(pdf_obj_entry_t));
    if (!arr) return -1;

    size_t i = 0;
    while (i + 7 < len) {
        int at_line = (i == 0 || d[i - 1] == '\n' || d[i - 1] == '\r');
        if (at_line && isdigit(d[i])) {
            size_t j = i;
            int obj_num = 0;
            while (j < len && isdigit(d[j])) {
                obj_num = obj_num * 10 + (int)(d[j] - '0');
                j++;
            }
            if (j < len && d[j] == ' ') {
                while (j < len && d[j] == ' ') j++;
                if (j < len && isdigit(d[j])) {
                    while (j < len && isdigit(d[j])) j++;
                    while (j < len && d[j] == ' ') j++;
                    if (j + 3 <= len && memcmp(d + j, "obj", 3) == 0 &&
                        (j + 3 == len || is_pdf_delim(d[j + 3]))) {
                        size_t body_start = j + 3;
                        /* Scan for matching endobj (skipping stream payloads cleanly) */
                        size_t k = body_start;
                        size_t body_end = len;
                        while (k + 6 <= len) {
                            if (memcmp(d + k, "stream", 6) == 0 &&
                                (k == body_start || is_pdf_delim(d[k - 1])) &&
                                (k + 6 < len && (d[k + 6] == '\n' || d[k + 6] == '\r'))) {
                                k += 6;
                                while (k + 9 <= len) {
                                    if (memcmp(d + k, "endstream", 9) == 0) {
                                        k += 9;
                                        break;
                                    }
                                    k++;
                                }
                                continue;
                            }
                            if (memcmp(d + k, "endobj", 6) == 0 &&
                                (k == body_start || d[k - 1] == '\n' || d[k - 1] == '\r' || d[k - 1] == ' ')) {
                                body_end = k;
                                break;
                            }
                            k++;
                        }
                        if (cnt >= cap) {
                            int ncap = cap * 2;
                            pdf_obj_entry_t *tmp = (pdf_obj_entry_t *)realloc(arr, (size_t)ncap * sizeof(pdf_obj_entry_t));
                            if (!tmp) break;
                            arr = tmp;
                            cap = ncap;
                        }
                        arr[cnt].obj_num = obj_num;
                        arr[cnt].body_off = body_start;
                        arr[cnt].body_len = (body_end > body_start) ? (body_end - body_start) : 0;
                        cnt++;
                        i = (body_end < len) ? body_end + 6 : len;
                        continue;
                    }
                }
            }
        }
        i++;
    }
    doc->objs = arr;
    doc->num_objs = cnt;
    return cnt;
}

static const pdf_obj_entry_t *find_obj(const pdf_doc_t *doc, int obj_num) {
    /* Last occurrence wins for incremental updates */
    for (int i = doc->num_objs - 1; i >= 0; i--) {
        if (doc->objs[i].obj_num == obj_num) return &doc->objs[i];
    }
    return NULL;
}

static const char *find_key(const char *s, size_t len, const char *key) {
    size_t klen = strlen(key);
    for (size_t i = 0; i + klen <= len; i++) {
        if (memcmp(s + i, key, klen) == 0) {
            if (i + klen == len || is_pdf_delim((unsigned char)s[i + klen])) {
                return s + i + klen;
            }
        }
    }
    return NULL;
}

static int parse_pdf_string(const char *s, const char *end, char *out, size_t cap, const char **out_next) {
    size_t k = 0;
    if (s >= end || *s != '(') {
        if (out && cap) out[0] = '\0';
        return 0;
    }
    s++;
    int depth = 1;
    while (s < end && depth > 0) {
        unsigned char c = (unsigned char)*s++;
        if (c == '\\' && s < end) {
            unsigned char n = (unsigned char)*s++;
            if (n == 'n') c = ' ';
            else if (n == 'r') c = ' ';
            else if (n == 't') c = ' ';
            else if (n == '(' || n == ')' || n == '\\') c = n;
            else if (n >= '0' && n <= '7') {
                int v = (int)(n - '0');
                for (int o = 0; o < 2 && s < end && *s >= '0' && *s <= '7'; o++) {
                    v = v * 8 + (int)(*s++ - '0');
                }
                c = (unsigned char)(v & 0xFF);
            } else {
                c = n;
            }
            if (out && k + 1 < cap && c >= 32 && c < 127) out[k++] = (char)c;
            continue;
        }
        if (c == '(') {
            depth++;
            if (out && k + 1 < cap) out[k++] = '(';
        } else if (c == ')') {
            depth--;
            if (depth > 0 && out && k + 1 < cap) out[k++] = ')';
        } else {
            if (out && k + 1 < cap) {
                out[k++] = (c >= 32 && c < 127) ? (char)c : ' ';
            }
        }
    }
    if (out && cap) out[k] = '\0';
    if (out_next) *out_next = s;
    return (int)k;
}

static int parse_hex_string(const char *s, const char *end, char *out, size_t cap, const char **out_next) {
    size_t k = 0;
    if (s >= end || *s != '<') {
        if (out && cap) out[0] = '\0';
        return 0;
    }
    s++;
    int hi = -1;
    while (s < end && *s != '>') {
        char c = *s++;
        int v = -1;
        if (c >= '0' && c <= '9') v = c - '0';
        else if (c >= 'a' && c <= 'f') v = 10 + (c - 'a');
        else if (c >= 'A' && c <= 'F') v = 10 + (c - 'A');
        else continue;
        if (hi < 0) hi = v;
        else {
            unsigned char b = (unsigned char)((hi << 4) | v);
            if (out && k + 1 < cap) out[k++] = (b >= 32 && b < 127) ? (char)b : ' ';
            hi = -1;
        }
    }
    if (s < end && *s == '>') s++;
    if (out && cap) out[k] = '\0';
    if (out_next) *out_next = s;
    return (int)k;
}

static int parse_ref_after(const char *s, const char *end) {
    while (s < end && (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n')) s++;
    if (s >= end || !isdigit((unsigned char)*s)) return -1;
    int num = 0;
    while (s < end && isdigit((unsigned char)*s)) {
        num = num * 10 + (int)(*s - '0');
        s++;
    }
    return num;
}

static int page_index_for_obj(const pdf_doc_t *doc, int obj_num) {
    for (int i = 0; i < doc->num_pages; i++) {
        if (doc->page_obj_nums[i] == obj_num) return i;
    }
    return -1;
}

static void parse_info_dict(pdf_doc_t *doc) {
    const char *raw = (const char *)doc->raw;
    const char *tr = find_key(raw, doc->raw_len, "/Info");
    if (!tr) return;
    int info_num = parse_ref_after(tr, raw + doc->raw_len);
    const pdf_obj_entry_t *e = find_obj(doc, info_num);
    if (!e) return;
    const char *b = raw + e->body_off;
    const char *end = b + e->body_len;
    const char *p;

    p = find_key(b, e->body_len, "/Title");
    if (p) {
        while (p < end && *p != '(' && *p != '<') p++;
        if (p < end && *p == '(') parse_pdf_string(p, end, doc->title, sizeof(doc->title), NULL);
    }
    p = find_key(b, e->body_len, "/Author");
    if (p) {
        while (p < end && *p != '(') p++;
        if (p < end && *p == '(') parse_pdf_string(p, end, doc->author, sizeof(doc->author), NULL);
    }
    p = find_key(b, e->body_len, "/Subject");
    if (p) {
        while (p < end && *p != '(') p++;
        if (p < end && *p == '(') parse_pdf_string(p, end, doc->subject, sizeof(doc->subject), NULL);
    }
}

static void collect_pages_rec(pdf_doc_t *doc, int obj_num, int depth) {
    if (depth > 16 || doc->num_pages >= PDF_MAX_PAGES) return;
    const pdf_obj_entry_t *e = find_obj(doc, obj_num);
    if (!e) return;
    const char *b = (const char *)doc->raw + e->body_off;
    const char *end = b + e->body_len;

    const char *kids = find_key(b, e->body_len, "/Kids");
    if (kids) {
        const char *lb = memchr(kids, '[', (size_t)(end - kids));
        const char *rb = lb ? memchr(lb, ']', (size_t)(end - lb)) : NULL;
        if (lb && rb) {
            const char *p = lb + 1;
            while (p < rb && doc->num_pages < PDF_MAX_PAGES) {
                while (p < rb && !isdigit((unsigned char)*p)) p++;
                if (p >= rb) break;
                int num = 0;
                while (p < rb && isdigit((unsigned char)*p)) { num = num * 10 + (int)(*p - '0'); p++; }
                /* skip gen + R */
                while (p < rb && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
                while (p < rb && isdigit((unsigned char)*p)) p++;
                while (p < rb && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
                if (p < rb && *p == 'R') p++;
                collect_pages_rec(doc, num, depth + 1);
            }
        }
        return;
    }

    const char *tp = find_key(b, e->body_len, "/Type");
    if (tp) {
        while (tp < end && (*tp == ' ' || *tp == '\t' || *tp == '\r' || *tp == '\n')) tp++;
        if (tp + 5 <= end && memcmp(tp, "/Page", 5) == 0 &&
            (tp + 5 == end || is_pdf_delim((unsigned char)tp[5]))) {
            doc->page_obj_nums[doc->num_pages++] = obj_num;
        }
    }
}

static void parse_page_tree(pdf_doc_t *doc) {
    const char *raw = (const char *)doc->raw;
    const char *root_k = find_key(raw, doc->raw_len, "/Root");
    if (root_k) {
        int cat_num = parse_ref_after(root_k, raw + doc->raw_len);
        const pdf_obj_entry_t *cat = find_obj(doc, cat_num);
        if (cat) {
            const char *cb = raw + cat->body_off;
            const char *pg_k = find_key(cb, cat->body_len, "/Pages");
            if (pg_k) {
                int pages_num = parse_ref_after(pg_k, cb + cat->body_len);
                collect_pages_rec(doc, pages_num, 0);
            }
        }
    }
    /* Fallback linear scan if /Pages tree missing or broken */
    if (doc->num_pages == 0) {
        for (int i = 0; i < doc->num_objs && doc->num_pages < PDF_MAX_PAGES; i++) {
            const char *b = raw + doc->objs[i].body_off;
            size_t bl = doc->objs[i].body_len;
            const char *tp = find_key(b, bl, "/Type");
            if (tp) {
                const char *end = b + bl;
                while (tp < end && (*tp == ' ' || *tp == '\t' || *tp == '\r' || *tp == '\n')) tp++;
                if (tp + 5 <= end && memcmp(tp, "/Page", 5) == 0 &&
                    (tp + 5 == end || is_pdf_delim((unsigned char)tp[5]))) {
                    doc->page_obj_nums[doc->num_pages++] = doc->objs[i].obj_num;
                }
            }
        }
    }
}

static void parse_outlines(pdf_doc_t *doc) {
    const char *raw = (const char *)doc->raw;
    const char *root_k = find_key(raw, doc->raw_len, "/Root");
    if (!root_k) return;
    int cat_num = parse_ref_after(root_k, raw + doc->raw_len);
    const pdf_obj_entry_t *cat = find_obj(doc, cat_num);
    if (!cat) return;
    const char *ok = find_key(raw + cat->body_off, cat->body_len, "/Outlines");
    if (!ok) return;
    int out_num = parse_ref_after(ok, raw + cat->body_off + cat->body_len);
    const pdf_obj_entry_t *oroot = find_obj(doc, out_num);
    if (!oroot) return;
    const char *fk = find_key(raw + oroot->body_off, oroot->body_len, "/First");
    if (!fk) return;
    int cur = parse_ref_after(fk, raw + oroot->body_off + oroot->body_len);
    int safety = 0;
    while (cur > 0 && doc->num_outlines < PDF_MAX_OUTLINES && safety++ < 256) {
        const pdf_obj_entry_t *oe = find_obj(doc, cur);
        if (!oe) break;
        const char *ob = raw + oe->body_off;
        const char *oend = ob + oe->body_len;
        pdf_outline_item_t *it = &doc->outlines[doc->num_outlines];
        memset(it, 0, sizeof(*it));
        const char *tk = find_key(ob, oe->body_len, "/Title");
        if (tk) {
            while (tk < oend && *tk != '(') tk++;
            if (tk < oend && *tk == '(') parse_pdf_string(tk, oend, it->title, sizeof(it->title), NULL);
        }
        /* Detect indent level (build_docs_pdf prefixes H2 with two spaces) */
        if (it->title[0] == ' ' && it->title[1] == ' ') {
            it->level = 2;
            memmove(it->title, it->title + 2, strlen(it->title + 2) + 1);
        } else {
            it->level = 1;
        }
        const char *dk = find_key(ob, oe->body_len, "/Dest");
        if (dk) {
            const char *lb = memchr(dk, '[', (size_t)(oend - dk));
            if (lb) {
                int tgt_obj = parse_ref_after(lb + 1, oend);
                int pidx = page_index_for_obj(doc, tgt_obj);
                it->page_idx = (pidx >= 0) ? pidx : 0;
            }
        }
        if (it->title[0]) doc->num_outlines++;
        const char *nk = find_key(ob, oe->body_len, "/Next");
        cur = nk ? parse_ref_after(nk, oend) : -1;
    }
}

/* ---------------- Stream Decompression ---------------- */

static int decode_rle(const unsigned char *src, size_t slen, unsigned char **out_buf, size_t *out_len) {
    size_t cap = slen * 2 + 256;
    if (cap > 4U * 1024U * 1024U) cap = 4U * 1024U * 1024U;
    unsigned char *dst = (unsigned char *)malloc(cap);
    if (!dst) return -1;
    size_t i = 0, o = 0;
    while (i < slen) {
        unsigned char b = src[i++];
        if (b == 128) break;
        if (b < 128) {
            size_t run = (size_t)b + 1;
            if (o + run > cap) {
                size_t ncap = cap * 2 + run;
                unsigned char *tmp = (unsigned char *)realloc(dst, ncap);
                if (!tmp) { free(dst); return -1; }
                dst = tmp; cap = ncap;
            }
            for (size_t r = 0; r < run && i < slen; r++) dst[o++] = src[i++];
        } else {
            size_t run = (size_t)(257 - b);
            unsigned char val = (i < slen) ? src[i++] : 0;
            if (o + run > cap) {
                size_t ncap = cap * 2 + run;
                unsigned char *tmp = (unsigned char *)realloc(dst, ncap);
                if (!tmp) { free(dst); return -1; }
                dst = tmp; cap = ncap;
            }
            for (size_t r = 0; r < run; r++) dst[o++] = val;
        }
    }
    *out_buf = dst;
    *out_len = o;
    return 0;
}

static int decode_flate(const unsigned char *src, size_t slen, unsigned char **out_buf, size_t *out_len) {
    z_stream zs;
    memset(&zs, 0, sizeof(zs));
    zs.next_in = (Bytef *)src;
    zs.avail_in = (uInt)slen;
    if (inflateInit(&zs) != Z_OK) return -1;
    size_t cap = slen * 4 + 4096;
    if (cap < 16384) cap = 16384;
    if (cap > 8U * 1024U * 1024U) cap = 8U * 1024U * 1024U;
    unsigned char *dst = (unsigned char *)malloc(cap + 1);
    if (!dst) { inflateEnd(&zs); return -1; }
    int rc = Z_OK;
    while (rc == Z_OK) {
        if (zs.total_out >= cap) {
            if (cap >= 8U * 1024U * 1024U) break;
            size_t ncap = cap * 2;
            unsigned char *tmp = (unsigned char *)realloc(dst, ncap + 1);
            if (!tmp) { free(dst); inflateEnd(&zs); return -1; }
            dst = tmp; cap = ncap;
        }
        zs.next_out = dst + zs.total_out;
        zs.avail_out = (uInt)(cap - zs.total_out);
        rc = inflate(&zs, Z_NO_FLUSH);
    }
    size_t total = zs.total_out;
    inflateEnd(&zs);
    if (rc != Z_STREAM_END && total == 0) {
        free(dst);
        return -1;
    }
    dst[total] = 0;
    *out_buf = dst;
    *out_len = total;
    return 0;
}

static unsigned char *extract_stream(const pdf_doc_t *doc, int obj_num, size_t *out_len) {
    const pdf_obj_entry_t *e = find_obj(doc, obj_num);
    if (!e) return NULL;
    const unsigned char *b = doc->raw + e->body_off;
    size_t bl = e->body_len;
    const char *st = NULL;
    for (size_t i = 0; i + 6 < bl; i++) {
        if (memcmp(b + i, "stream", 6) == 0 && (i == 0 || is_pdf_delim(b[i - 1])) &&
            (b[i + 6] == '\n' || b[i + 6] == '\r')) {
            st = (const char *)(b + i);
            break;
        }
    }
    if (!st) return NULL;
    const unsigned char *data = (const unsigned char *)(st + 6);
    if (*data == '\r') data++;
    if (*data == '\n') data++;
    const unsigned char *end_all = b + bl;
    const unsigned char *es = NULL;
    for (const unsigned char *p = data; p + 9 <= end_all; p++) {
        if (memcmp(p, "endstream", 9) == 0) {
            es = p;
            break;
        }
    }
    if (!es) return NULL;
    size_t dlen = (size_t)(es - data);
    while (dlen > 0 && (data[dlen - 1] == '\n' || data[dlen - 1] == '\r')) dlen--;

    size_t dict_len = (size_t)((const unsigned char *)st - b);
    const char *fk = find_key((const char *)b, dict_len, "/Filter");
    if (fk) {
        if (strstr(fk, "FlateDecode") && (size_t)(strstr(fk, "FlateDecode") - (const char *)b) < dict_len) {
            unsigned char *out = NULL;
            size_t olen = 0;
            if (decode_flate(data, dlen, &out, &olen) == 0) {
                if (out_len) *out_len = olen;
                return out;
            }
        }
        if (strstr(fk, "RunLengthDecode") && (size_t)(strstr(fk, "RunLengthDecode") - (const char *)b) < dict_len) {
            unsigned char *out = NULL;
            size_t olen = 0;
            if (decode_rle(data, dlen, &out, &olen) == 0) {
                if (out_len) *out_len = olen;
                return out;
            }
        }
    }
    unsigned char *cp = (unsigned char *)malloc(dlen + 1);
    if (!cp) return NULL;
    memcpy(cp, data, dlen);
    cp[dlen] = 0;
    if (out_len) *out_len = dlen;
    return cp;
}

/* ---------------- Content Stream Parser ---------------- */

static void page_add_rect(pdf_page_data_t *pg, const pdf_rect_cmd_t *r) {
    if (pg->num_rects >= pg->cap_rects) {
        int ncap = pg->cap_rects ? pg->cap_rects * 2 : 64;
        pdf_rect_cmd_t *tmp = (pdf_rect_cmd_t *)realloc(pg->rects, (size_t)ncap * sizeof(pdf_rect_cmd_t));
        if (!tmp) return;
        pg->rects = tmp;
        pg->cap_rects = ncap;
    }
    pg->rects[pg->num_rects++] = *r;
}

static void page_add_run(pdf_page_data_t *pg, float x, float y, float fsz, uint32_t argb,
                         int is_bold, int is_mono, const char *txt, int len) {
    if (len <= 0) return;
    if (pg->num_runs >= pg->cap_runs) {
        int ncap = pg->cap_runs ? pg->cap_runs * 2 : 128;
        pdf_text_run_t *tmp = (pdf_text_run_t *)realloc(pg->runs, (size_t)ncap * sizeof(pdf_text_run_t));
        if (!tmp) return;
        pg->runs = tmp;
        pg->cap_runs = ncap;
    }
    pdf_text_run_t *tr = &pg->runs[pg->num_runs++];
    tr->x = x;
    tr->y = y;
    tr->font_size = fsz > 1.0f ? fsz : 9.0f;
    tr->argb = argb;
    tr->is_bold = is_bold;
    tr->is_mono = is_mono;
    tr->text = pc_strdup(txt, (size_t)len);
    tr->len = tr->text ? len : 0;
}

static void parse_content_stream(pdf_page_data_t *pg, const unsigned char *cs, size_t len) {
    float nums[16];
    int nnums = 0;
    float fill_r = 0.0f, fill_g = 0.0f, fill_b = 0.0f;
    float stroke_r = 0.0f, stroke_g = 0.0f, stroke_b = 0.0f;
    int in_bt = 0;
    float tx = 0.0f, ty = 0.0f, tlm_x = 0.0f, tlm_y = 0.0f, tl = 12.0f;
    float cur_fsz = 9.5f;
    int cur_bold = 0, cur_mono = 0;
    int has_re = 0;
    float rx = 0.0f, ry = 0.0f, rw = 0.0f, rh = 0.0f;
    char last_str[512];
    int last_str_len = 0;
    char last_name[32];
    last_name[0] = '\0';

    const char *p = (const char *)cs;
    const char *end = p + len;

    while (p < end) {
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
        if (p >= end) break;
        if (*p == '%') {
            while (p < end && *p != '\n' && *p != '\r') p++;
            continue;
        }
        if (*p == '(') {
            last_str_len = parse_pdf_string(p, end, last_str, sizeof(last_str), &p);
            continue;
        }
        if (*p == '<' && p + 1 < end && p[1] != '<') {
            last_str_len = parse_hex_string(p, end, last_str, sizeof(last_str), &p);
            continue;
        }
        if (*p == '[') {
            /* TJ array: concatenate string segments */
            p++;
            last_str_len = 0;
            last_str[0] = '\0';
            while (p < end && *p != ']') {
                while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
                if (p < end && *p == '(') {
                    char part[256];
                    int plen = parse_pdf_string(p, end, part, sizeof(part), &p);
                    if (last_str_len + plen < (int)sizeof(last_str) - 1) {
                        memcpy(last_str + last_str_len, part, (size_t)plen);
                        last_str_len += plen;
                        last_str[last_str_len] = '\0';
                    }
                } else if (p < end && *p == '<') {
                    char part[256];
                    int plen = parse_hex_string(p, end, part, sizeof(part), &p);
                    if (last_str_len + plen < (int)sizeof(last_str) - 1) {
                        memcpy(last_str + last_str_len, part, (size_t)plen);
                        last_str_len += plen;
                        last_str[last_str_len] = '\0';
                    }
                } else if (p < end && *p != ']') {
                    /* Numeric kerning adjustment */
                    char *np = NULL;
                    float adj = strtof(p, &np);
                    if (np == p) p++;
                    else {
                        if (adj < -160.0f && last_str_len + 1 < (int)sizeof(last_str) - 1) {
                            last_str[last_str_len++] = ' ';
                            last_str[last_str_len] = '\0';
                        }
                        p = np;
                    }
                }
            }
            if (p < end && *p == ']') p++;
            continue;
        }
        if (*p == '/') {
            p++;
            size_t k = 0;
            while (p < end && !is_pdf_delim((unsigned char)*p) && k + 1 < sizeof(last_name)) {
                last_name[k++] = *p++;
            }
            last_name[k] = '\0';
            continue;
        }
        if (isdigit((unsigned char)*p) || *p == '-' || *p == '+' || *p == '.') {
            char *np = NULL;
            float val = strtof(p, &np);
            if (np != p) {
                if (nnums < 16) nums[nnums++] = val;
                p = np;
                continue;
            }
        }
        /* Operator token */
        char op[24];
        size_t ok = 0;
        while (p < end && !is_pdf_delim((unsigned char)*p) && ok + 1 < sizeof(op)) {
            op[ok++] = *p++;
        }
        op[ok] = '\0';
        if (ok == 0) {
            p++;
            continue;
        }

        if (strcmp(op, "BT") == 0) {
            in_bt = 1;
            tx = ty = tlm_x = tlm_y = 0.0f;
            nnums = 0;
        } else if (strcmp(op, "ET") == 0) {
            in_bt = 0;
            nnums = 0;
        } else if (strcmp(op, "rg") == 0 && nnums >= 3) {
            fill_r = nums[nnums - 3]; fill_g = nums[nnums - 2]; fill_b = nums[nnums - 1];
            nnums = 0;
        } else if (strcmp(op, "RG") == 0 && nnums >= 3) {
            stroke_r = nums[nnums - 3]; stroke_g = nums[nnums - 2]; stroke_b = nums[nnums - 1];
            nnums = 0;
        } else if (strcmp(op, "g") == 0 && nnums >= 1) {
            fill_r = fill_g = fill_b = nums[nnums - 1];
            nnums = 0;
        } else if (strcmp(op, "G") == 0 && nnums >= 1) {
            stroke_r = stroke_g = stroke_b = nums[nnums - 1];
            nnums = 0;
        } else if (strcmp(op, "re") == 0 && nnums >= 4) {
            rx = nums[nnums - 4]; ry = nums[nnums - 3]; rw = nums[nnums - 2]; rh = nums[nnums - 1];
            has_re = 1;
            nnums = 0;
        } else if ((strcmp(op, "f") == 0 || strcmp(op, "F") == 0 || strcmp(op, "f*") == 0) && has_re) {
            pdf_rect_cmd_t rc;
            memset(&rc, 0, sizeof(rc));
            rc.x = rx; rc.y = ry; rc.w = rw; rc.h = rh;
            rc.fill_argb = rgb_floats_to_argb(fill_r, fill_g, fill_b);
            rc.has_fill = 1;
            page_add_rect(pg, &rc);
            has_re = 0; nnums = 0;
        } else if (strcmp(op, "S") == 0 && has_re) {
            pdf_rect_cmd_t rc;
            memset(&rc, 0, sizeof(rc));
            rc.x = rx; rc.y = ry; rc.w = rw; rc.h = rh;
            rc.stroke_argb = rgb_floats_to_argb(stroke_r, stroke_g, stroke_b);
            rc.has_stroke = 1;
            page_add_rect(pg, &rc);
            has_re = 0; nnums = 0;
        } else if ((strcmp(op, "B") == 0 || strcmp(op, "B*") == 0) && has_re) {
            pdf_rect_cmd_t rc;
            memset(&rc, 0, sizeof(rc));
            rc.x = rx; rc.y = ry; rc.w = rw; rc.h = rh;
            rc.fill_argb = rgb_floats_to_argb(fill_r, fill_g, fill_b);
            rc.stroke_argb = rgb_floats_to_argb(stroke_r, stroke_g, stroke_b);
            rc.has_fill = 1; rc.has_stroke = 1;
            page_add_rect(pg, &rc);
            has_re = 0; nnums = 0;
        } else if (strcmp(op, "Tf") == 0 && nnums >= 1) {
            cur_fsz = nums[nnums - 1];
            cur_bold = (strcmp(last_name, "F2") == 0 || strcmp(last_name, "F5") == 0 ||
                        strstr(last_name, "Bold") != NULL);
            cur_mono = (strcmp(last_name, "F4") == 0 || strcmp(last_name, "F5") == 0 ||
                        strstr(last_name, "Cour") != NULL);
            nnums = 0;
        } else if (strcmp(op, "TL") == 0 && nnums >= 1) {
            tl = nums[nnums - 1];
            nnums = 0;
        } else if ((strcmp(op, "Td") == 0 || strcmp(op, "TD") == 0) && nnums >= 2) {
            float dx = nums[nnums - 2], dy = nums[nnums - 1];
            tlm_x += dx; tlm_y += dy;
            tx = tlm_x; ty = tlm_y;
            if (strcmp(op, "TD") == 0) tl = -dy;
            nnums = 0;
        } else if (strcmp(op, "Tm") == 0 && nnums >= 6) {
            tlm_x = nums[nnums - 2]; tlm_y = nums[nnums - 1];
            tx = tlm_x; ty = tlm_y;
            nnums = 0;
        } else if (strcmp(op, "T*") == 0) {
            tlm_y -= tl; tx = tlm_x; ty = tlm_y;
            nnums = 0;
        } else if (in_bt && (strcmp(op, "Tj") == 0 || strcmp(op, "TJ") == 0)) {
            if (last_str_len > 0) {
                page_add_run(pg, tx, ty, cur_fsz, rgb_floats_to_argb(fill_r, fill_g, fill_b),
                             cur_bold, cur_mono, last_str, last_str_len);
                tx += (float)last_str_len * cur_fsz * (cur_mono ? 0.58f : 0.48f);
            }
            last_str_len = 0; nnums = 0;
        } else if (in_bt && strcmp(op, "'") == 0) {
            tlm_y -= tl; tx = tlm_x; ty = tlm_y;
            if (last_str_len > 0) {
                page_add_run(pg, tx, ty, cur_fsz, rgb_floats_to_argb(fill_r, fill_g, fill_b),
                             cur_bold, cur_mono, last_str, last_str_len);
            }
            last_str_len = 0; nnums = 0;
        } else {
            if (strcmp(op, "n") == 0) has_re = 0;
            nnums = 0;
        }
    }
}

static void parse_page_annots(pdf_doc_t *doc, pdf_page_data_t *pg, const char *pb, size_t plen) {
    const char *pend = pb + plen;
    const char *ak = find_key(pb, plen, "/Annots");
    if (!ak) return;
    const char *lb = memchr(ak, '[', (size_t)(pend - ak));
    const char *rb = lb ? memchr(lb, ']', (size_t)(pend - lb)) : NULL;
    if (!lb || !rb) return;
    const char *p = lb + 1;
    while (p < rb && pg->num_links < PDF_MAX_LINKS) {
        while (p < rb && !isdigit((unsigned char)*p)) p++;
        if (p >= rb) break;
        int anum = 0;
        while (p < rb && isdigit((unsigned char)*p)) { anum = anum * 10 + (int)(*p - '0'); p++; }
        while (p < rb && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
        while (p < rb && isdigit((unsigned char)*p)) p++;
        while (p < rb && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
        if (p < rb && *p == 'R') p++;

        const pdf_obj_entry_t *ae = find_obj(doc, anum);
        if (!ae) continue;
        const char *ab = (const char *)doc->raw + ae->body_off;
        const char *aend = ab + ae->body_len;
        const char *rk = find_key(ab, ae->body_len, "/Rect");
        const char *dk = find_key(ab, ae->body_len, "/Dest");
        if (!rk || !dk) continue;
        const char *rlb = memchr(rk, '[', (size_t)(aend - rk));
        const char *dlb = memchr(dk, '[', (size_t)(aend - dk));
        if (!rlb || !dlb) continue;
        float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        if (sscanf(rlb + 1, "%f %f %f %f", &x0, &y0, &x1, &y1) != 4) continue;
        int tgt_obj = parse_ref_after(dlb + 1, aend);
        int pidx = page_index_for_obj(doc, tgt_obj);
        if (pidx >= 0) {
            pdf_link_annot_t *ln = &pg->links[pg->num_links++];
            ln->x0 = x0; ln->y0 = y0; ln->x1 = x1; ln->y1 = y1;
            ln->target_page = pidx;
        }
    }
}

/* ---------------- Public Document API ---------------- */

pdf_doc_t *pdf_doc_open(const char *path) {
    if (!path || !path[0]) return NULL;
    size_t len = 0;
    unsigned char *raw = read_file_all(path, &len);
    if (!raw) return NULL;
    if (len < 8 || memcmp(raw, "%PDF-", 5) != 0) {
        free(raw);
        return NULL;
    }
    pdf_doc_t *doc = (pdf_doc_t *)calloc(1, sizeof(pdf_doc_t));
    if (!doc) {
        free(raw);
        return NULL;
    }
    strncpy(doc->path, path, sizeof(doc->path) - 1);
    doc->raw = raw;
    doc->raw_len = len;
    size_t vk = 0;
    while (5 + vk < len && vk + 1 < sizeof(doc->version) &&
           raw[5 + vk] != '\r' && raw[5 + vk] != '\n') {
        doc->version[vk] = (char)raw[5 + vk];
        vk++;
    }
    doc->version[vk] = '\0';

    index_objects(doc);
    parse_info_dict(doc);
    parse_page_tree(doc);
    if (doc->num_pages < 1) doc->num_pages = 1;
    doc->pages = (pdf_page_data_t *)calloc((size_t)doc->num_pages, sizeof(pdf_page_data_t));
    if (!doc->pages) {
        pdf_doc_close(doc);
        return NULL;
    }
    for (int i = 0; i < doc->num_pages; i++) {
        doc->pages[i].media_w = 612.0f;
        doc->pages[i].media_h = 792.0f;
    }
    parse_outlines(doc);
    return doc;
}

void pdf_doc_close(pdf_doc_t *doc) {
    if (!doc) return;
    if (doc->pages) {
        for (int i = 0; i < doc->num_pages; i++) {
            pdf_page_data_t *pg = &doc->pages[i];
            for (int r = 0; r < pg->num_runs; r++) free(pg->runs[r].text);
            free(pg->runs);
            free(pg->rects);
        }
        free(doc->pages);
    }
    free(doc->objs);
    free(doc->raw);
    free(doc);
}

int pdf_doc_ensure_page(pdf_doc_t *doc, int page_idx) {
    if (!doc || page_idx < 0 || page_idx >= doc->num_pages) return -1;
    pdf_page_data_t *pg = &doc->pages[page_idx];
    if (pg->loaded) return 0;
    pg->loaded = 1;

    int pnum = doc->page_obj_nums[page_idx];
    const pdf_obj_entry_t *pe = find_obj(doc, pnum);
    if (!pe) {
        /* Simple fallback: collect raw string literals from whole PDF */
        return 0;
    }
    const char *pb = (const char *)doc->raw + pe->body_off;
    const char *pend = pb + pe->body_len;

    const char *mb = find_key(pb, pe->body_len, "/MediaBox");
    if (mb) {
        const char *lb = memchr(mb, '[', (size_t)(pend - mb));
        if (lb) {
            float x0 = 0, y0 = 0, x1 = 612, y1 = 792;
            if (sscanf(lb + 1, "%f %f %f %f", &x0, &y0, &x1, &y1) == 4) {
                if (x1 > x0 && y1 > y0) {
                    pg->media_w = x1 - x0;
                    pg->media_h = y1 - y0;
                }
            }
        }
    }

    parse_page_annots(doc, pg, pb, pe->body_len);

    const char *ck = find_key(pb, pe->body_len, "/Contents");
    if (!ck) return 0;
    while (ck < pend && (*ck == ' ' || *ck == '\t' || *ck == '\r' || *ck == '\n')) ck++;
    if (ck < pend && *ck == '[') {
        const char *rb = memchr(ck, ']', (size_t)(pend - ck));
        if (rb) {
            const char *p = ck + 1;
            while (p < rb) {
                while (p < rb && !isdigit((unsigned char)*p)) p++;
                if (p >= rb) break;
                int cid = 0;
                while (p < rb && isdigit((unsigned char)*p)) { cid = cid * 10 + (int)(*p - '0'); p++; }
                while (p < rb && (*p == ' ' || *p == '\t')) p++;
                while (p < rb && isdigit((unsigned char)*p)) p++;
                while (p < rb && (*p == ' ' || *p == '\t')) p++;
                if (p < rb && *p == 'R') p++;
                size_t clen = 0;
                unsigned char *cs = extract_stream(doc, cid, &clen);
                if (cs) {
                    parse_content_stream(pg, cs, clen);
                    free(cs);
                }
            }
        }
    } else {
        int cid = parse_ref_after(ck, pend);
        size_t clen = 0;
        unsigned char *cs = extract_stream(doc, cid, &clen);
        if (cs) {
            parse_content_stream(pg, cs, clen);
            free(cs);
        }
    }
    return 0;
}

int pdf_doc_search(pdf_doc_t *doc, int doc_idx, const char *query,
                   pdf_search_hit_t *hits, int max_hits) {
    if (!doc || !query || !query[0] || !hits || max_hits <= 0) return 0;
    int found = 0;
    int qlen = (int)strlen(query);
    const char *base_title = doc->title[0] ? doc->title : doc->path;

    for (int pi = 0; pi < doc->num_pages && found < max_hits; pi++) {
        pdf_doc_ensure_page(doc, pi);
        const pdf_page_data_t *pg = &doc->pages[pi];
        for (int ri = 0; ri < pg->num_runs && found < max_hits; ri++) {
            const pdf_text_run_t *tr = &pg->runs[ri];
            int col = ci_find_substr(tr->text, tr->len, query);
            if (col >= 0) {
                pdf_search_hit_t *h = &hits[found++];
                memset(h, 0, sizeof(*h));
                h->doc_idx = doc_idx;
                h->page_idx = pi;
                h->run_idx = ri;
                h->col = col;
                h->len = qlen;
                int s0 = col > 18 ? col - 18 : 0;
                int sl = tr->len - s0;
                if (sl > (int)sizeof(h->snippet) - 1) sl = (int)sizeof(h->snippet) - 1;
                memcpy(h->snippet, tr->text + s0, (size_t)sl);
                h->snippet[sl] = '\0';
                pc_copy_str(h->doc_title, sizeof(h->doc_title), base_title);
                pc_copy_str(h->doc_path, sizeof(h->doc_path), doc->path);
            }
        }
    }
    return found;
}

int pdf_doc_export_text(pdf_doc_t *doc, int single_page, char *out_buf, size_t cap) {
    if (!doc || !out_buf || cap == 0) return 0;
    size_t pos = 0;
    int p0 = single_page >= 0 ? single_page : 0;
    int p1 = single_page >= 0 ? single_page + 1 : doc->num_pages;
    if (p0 < 0) p0 = 0;
    if (p1 > doc->num_pages) p1 = doc->num_pages;
    for (int pi = p0; pi < p1 && pos + 32 < cap; pi++) {
        pdf_doc_ensure_page(doc, pi);
        pos += (size_t)snprintf(out_buf + pos, cap - pos, "--- Page %d ---\n", pi + 1);
        const pdf_page_data_t *pg = &doc->pages[pi];
        float prev_y = -9999.0f;
        for (int ri = 0; ri < pg->num_runs && pos + 4 < cap; ri++) {
            const pdf_text_run_t *tr = &pg->runs[ri];
            if (prev_y > -9000.0f && (prev_y - tr->y > 4.0f || tr->y - prev_y > 4.0f)) {
                out_buf[pos++] = '\n';
            } else if (ri > 0 && pos + 1 < cap) {
                out_buf[pos++] = ' ';
            }
            size_t cp = (size_t)tr->len;
            if (pos + cp + 2 >= cap) cp = cap - pos - 2;
            memcpy(out_buf + pos, tr->text, cp);
            pos += cp;
            prev_y = tr->y;
        }
        if (pos + 2 < cap) {
            out_buf[pos++] = '\n';
            out_buf[pos++] = '\n';
        }
    }
    out_buf[pos] = '\0';
    return (int)pos;
}

/* ---------------- Pixel Drawing & Page Renderer ---------------- */

static void clip_fill_rect(uint32_t *fb, int fw, int fh,
                           int cx0, int cy0, int cx1, int cy1,
                           int x, int y, int w, int h, uint32_t argb) {
    int x0 = x < cx0 ? cx0 : x;
    int y0 = y < cy0 ? cy0 : y;
    int x1 = (x + w) > cx1 ? cx1 : (x + w);
    int y1 = (y + h) > cy1 ? cy1 : (y + h);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > fw) x1 = fw;
    if (y1 > fh) y1 = fh;
    for (int py = y0; py < y1; py++) {
        uint32_t *row = fb + py * fw;
        for (int px = x0; px < x1; px++) row[px] = argb;
    }
}

static void clip_stroke_rect(uint32_t *fb, int fw, int fh,
                             int cx0, int cy0, int cx1, int cy1,
                             int x, int y, int w, int h, uint32_t argb) {
    clip_fill_rect(fb, fw, fh, cx0, cy0, cx1, cy1, x, y, w, 1, argb);
    clip_fill_rect(fb, fw, fh, cx0, cy0, cx1, cy1, x, y + h - 1, w, 1, argb);
    clip_fill_rect(fb, fw, fh, cx0, cy0, cx1, cy1, x, y, 1, h, argb);
    clip_fill_rect(fb, fw, fh, cx0, cy0, cx1, cy1, x + w - 1, y, 1, h, argb);
}

static void clip_draw_scaled_text(uint32_t *fb, int fw, int fh,
                                  int cx0, int cy0, int cx1, int cy1,
                                  int x, int y, const char *s, int len,
                                  int char_h, int is_bold, int is_mono, uint32_t argb) {
    if (char_h < 5) char_h = 5;
    if (char_h > 36) char_h = 36;
    int char_w = is_mono ? (char_h * 48) / 100 : (char_h * 43) / 100;
    if (char_w < 3) char_w = 3;
    int step_x = char_w;

    for (int i = 0; i < len; i++) {
        int gx = x + i * step_x;
        if (gx >= cx1) break;
        if (gx + char_w < cx0) continue;
        unsigned char ch = (unsigned char)s[i];
        if (ch < 32 || ch > 126) ch = ' ';
        const uint8_t *glyph = g_bp_ascii_8x16[ch - 32];
        for (int dy = 0; dy < char_h; dy++) {
            int py = y + dy;
            if (py < cy0 || py >= cy1 || py < 0 || py >= fh) continue;
            int sy = (dy * 16) / char_h;
            if (sy > 15) sy = 15;
            uint8_t bits = glyph[sy];
            if (!bits) continue;
            uint32_t *row = fb + py * fw;
            for (int dx = 0; dx < char_w; dx++) {
                int px = gx + dx;
                if (px < cx0 || px >= cx1 || px < 0 || px >= fw) continue;
                int sx = (dx * 8) / char_w;
                if (sx > 7) sx = 7;
                if (bits & (0x80U >> sx)) {
                    row[px] = argb;
                    if (is_bold && px + 1 < cx1 && px + 1 < fw) row[px + 1] = argb;
                }
            }
        }
    }
}

static uint32_t theme_map_bg(uint32_t argb, int theme) {
    if (theme == PDF_THEME_LIGHT) return argb;
    int r = (int)((argb >> 16) & 0xFFU);
    int g = (int)((argb >> 8) & 0xFFU);
    int b = (int)(argb & 0xFFU);
    if (theme == PDF_THEME_SEPIA) {
        int nr = (r * 98) / 100;
        int ng = (g * 93) / 100;
        int nb = (b * 80) / 100;
        return 0xFF000000U | ((uint32_t)nr << 16) | ((uint32_t)ng << 8) | (uint32_t)nb;
    }
    /* Night: invert light fills, keep dark accent banners dark */
    int luma = (r * 3 + g * 6 + b) / 10;
    if (luma > 180) return 0xFF1E2430U;
    if (luma > 120) return 0xFF2B3546U;
    return argb;
}

static uint32_t theme_map_fg(uint32_t argb, int theme) {
    if (theme == PDF_THEME_LIGHT) return argb;
    int r = (int)((argb >> 16) & 0xFFU);
    int g = (int)((argb >> 8) & 0xFFU);
    int b = (int)(argb & 0xFFU);
    if (theme == PDF_THEME_SEPIA) {
        if (r < 80 && g < 80 && b < 80) return 0xFF342718U;
        return argb;
    }
    /* Night: brighten dark text to soft off-white */
    int luma = (r * 3 + g * 6 + b) / 10;
    if (luma < 110) return 0xFFE2E8F0U;
    return argb;
}

static void transform_pt(float px, float py, float mw, float mh, int rot, float *ox, float *oy) {
    switch (rot) {
        case 90:
            *ox = py;
            *oy = px;
            break;
        case 180:
            *ox = mw - px;
            *oy = py;
            break;
        case 270:
            *ox = mh - py;
            *oy = mw - px;
            break;
        default:
            *ox = px;
            *oy = mh - py;
            break;
    }
}

void pdf_render_page(uint32_t *fb, int fw, int fh, int vx, int vy, int vw, int vh,
                     pdf_doc_t *doc, int page_idx, const pdf_render_opts_t *opts,
                     pdf_render_metrics_t *out_m) {
    if (!fb || !doc || page_idx < 0 || page_idx >= doc->num_pages) return;
    pdf_doc_ensure_page(doc, page_idx);
    const pdf_page_data_t *pg = &doc->pages[page_idx];

    int zoom = opts ? opts->zoom_pct : 100;
    if (zoom < 50) zoom = 50;
    if (zoom > 200) zoom = 200;
    int rot = opts ? (opts->rotate_deg % 360) : 0;
    if (rot < 0) rot += 360;
    int theme = opts ? opts->theme : PDF_THEME_LIGHT;
    int sx = opts ? opts->scroll_x : 0;
    int sy = opts ? opts->scroll_y : 0;

    float base_scale = ((float)(vw - 24) / ((rot == 90 || rot == 270) ? pg->media_h : pg->media_w));
    float scale = base_scale * ((float)zoom / 100.0f);
    if (scale < 0.25f) scale = 0.25f;

    float eff_w = (rot == 90 || rot == 270) ? pg->media_h : pg->media_w;
    float eff_h = (rot == 90 || rot == 270) ? pg->media_w : pg->media_h;
    int pw = (int)(eff_w * scale + 0.5f);
    int ph = (int)(eff_h * scale + 0.5f);

    int ox = vx + ((pw < vw) ? (vw - pw) / 2 : 12) - sx;
    int oy = vy + 10 - sy;

    if (out_m) {
        out_m->doc_pixel_w = pw;
        out_m->doc_pixel_h = ph + 20;
        out_m->page_ox = ox;
        out_m->page_oy = oy;
        out_m->page_pw = pw;
        out_m->page_ph = ph;
        out_m->scale = scale;
    }

    int cx0 = vx, cy0 = vy, cx1 = vx + vw, cy1 = vy + vh;
    uint32_t paper_bg = (theme == PDF_THEME_NIGHT) ? 0xFF1A202CU :
                        (theme == PDF_THEME_SEPIA) ? 0xFFF4ECD8U : 0xFFFFFFFFU;
    uint32_t shadow = (theme == PDF_THEME_NIGHT) ? 0xFF0A0D12U : 0xFF343E4CU;

    clip_fill_rect(fb, fw, fh, cx0, cy0, cx1, cy1, ox + 4, oy + 4, pw, ph, shadow);
    clip_fill_rect(fb, fw, fh, cx0, cy0, cx1, cy1, ox, oy, pw, ph, paper_bg);
    clip_stroke_rect(fb, fw, fh, cx0, cy0, cx1, cy1, ox, oy, pw, ph, 0xFF607080U);

    /* Background rectangles & rules */
    for (int i = 0; i < pg->num_rects; i++) {
        const pdf_rect_cmd_t *rc = &pg->rects[i];
        float ax, ay, bx, by;
        transform_pt(rc->x, rc->y, pg->media_w, pg->media_h, rot, &ax, &ay);
        transform_pt(rc->x + rc->w, rc->y + rc->h, pg->media_w, pg->media_h, rot, &bx, &by);
        float lx = ax < bx ? ax : bx;
        float rx = ax > bx ? ax : bx;
        float ty = ay < by ? ay : by;
        float by2 = ay > by ? ay : by;
        int ix = ox + (int)(lx * scale);
        int iy = oy + (int)(ty * scale);
        int iw = (int)((rx - lx) * scale);
        int ih = (int)((by2 - ty) * scale);
        if (iw < 1) iw = 1;
        if (ih < 1) ih = 1;
        if (rc->has_fill) {
            clip_fill_rect(fb, fw, fh, cx0, cy0, cx1, cy1, ix, iy, iw, ih, theme_map_bg(rc->fill_argb, theme));
        }
        if (rc->has_stroke) {
            clip_stroke_rect(fb, fw, fh, cx0, cy0, cx1, cy1, ix, iy, iw, ih, theme_map_fg(rc->stroke_argb, theme));
        }
    }

    /* Highlight query & text runs */
    const char *hl = (opts && opts->highlight && opts->highlight[0]) ? opts->highlight : NULL;
    int hl_len = hl ? (int)strlen(hl) : 0;

    for (int i = 0; i < pg->num_runs; i++) {
        const pdf_text_run_t *tr = &pg->runs[i];
        float px, py;
        transform_pt(tr->x, tr->y, pg->media_w, pg->media_h, rot, &px, &py);
        int ch = (int)(tr->font_size * scale * 1.15f + 0.5f);
        if (ch < 5) ch = 5;
        int cw = tr->is_mono ? (ch * 48) / 100 : (ch * 43) / 100;
        if (cw < 3) cw = 3;
        int step_x = cw;
        int ix = ox + (int)(px * scale);
        int iy = oy + (int)(py * scale) - ch + 2;

        if (hl) {
            int col = ci_find_substr(tr->text, tr->len, hl);
            if (col >= 0) {
                int is_active = (opts->active_hit_page == page_idx && opts->active_hit_run == i);
                uint32_t hcol = is_active ? 0xFFFFB703U : 0xFFFFF066U;
                clip_fill_rect(fb, fw, fh, cx0, cy0, cx1, cy1,
                               ix + col * step_x - 1, iy - 1,
                               hl_len * step_x + 2, ch + 2, hcol);
            }
        }
        uint32_t tcol = theme_map_fg(tr->argb, theme);
        if (hl && ci_find_substr(tr->text, tr->len, hl) >= 0) {
            tcol = 0xFF101010U;
        }
        clip_draw_scaled_text(fb, fw, fh, cx0, cy0, cx1, cy1,
                              ix, iy, tr->text, tr->len, ch, tr->is_bold, tr->is_mono, tcol);
    }
}

void pdf_render_thumb(uint32_t *fb, int fw, int fh, int tx, int ty, int tw, int th,
                      pdf_doc_t *doc, int page_idx, int theme) {
    if (!fb || !doc || page_idx < 0 || page_idx >= doc->num_pages) return;
    pdf_doc_ensure_page(doc, page_idx);
    const pdf_page_data_t *pg = &doc->pages[page_idx];
    uint32_t paper = (theme == PDF_THEME_NIGHT) ? 0xFF1E2430U :
                     (theme == PDF_THEME_SEPIA) ? 0xFFF4ECD8U : 0xFFFFFFFFU;
    clip_fill_rect(fb, fw, fh, tx, ty, tx + tw, ty + th, tx, ty, tw, th, paper);
    float sx = (float)tw / pg->media_w;
    float sy = (float)th / pg->media_h;
    for (int i = 0; i < pg->num_rects; i++) {
        const pdf_rect_cmd_t *rc = &pg->rects[i];
        if (!rc->has_fill) continue;
        int ix = tx + (int)(rc->x * sx);
        int iy = ty + (int)((pg->media_h - (rc->y + rc->h)) * sy);
        int iw = (int)(rc->w * sx);
        int ih = (int)(rc->h * sy);
        if (iw < 1) iw = 1;
        if (ih < 1) ih = 1;
        clip_fill_rect(fb, fw, fh, tx, ty, tx + tw, ty + th, ix, iy, iw, ih,
                       theme_map_bg(rc->fill_argb, theme));
    }
    for (int i = 0; i < pg->num_runs; i++) {
        const pdf_text_run_t *tr = &pg->runs[i];
        int ix = tx + (int)(tr->x * sx);
        int iy = ty + (int)((pg->media_h - tr->y) * sy);
        int iw = (int)((float)tr->len * tr->font_size * 0.45f * sx);
        if (iw < 2) iw = 2;
        uint32_t lc = (theme == PDF_THEME_NIGHT) ? 0xFF9FB0C8U : 0xFF556070U;
        clip_fill_rect(fb, fw, fh, tx, ty, tx + tw, ty + th, ix, iy, iw, 1, lc);
    }
    clip_stroke_rect(fb, fw, fh, tx, ty, tx + tw, ty + th, tx, ty, tw, th, 0xFF708090U);
}

int pdf_hit_link(pdf_doc_t *doc, int page_idx, const pdf_render_metrics_t *m,
                 int mx, int my) {
    if (!doc || !m || page_idx < 0 || page_idx >= doc->num_pages || m->scale <= 0.0f) return -1;
    const pdf_page_data_t *pg = &doc->pages[page_idx];
    float px = (float)(mx - m->page_ox) / m->scale;
    float py = pg->media_h - ((float)(my - m->page_oy) / m->scale);
    for (int i = 0; i < pg->num_links; i++) {
        const pdf_link_annot_t *ln = &pg->links[i];
        if (px >= ln->x0 && px <= ln->x1 && py >= ln->y0 && py <= ln->y1) {
            return ln->target_page;
        }
    }
    return -1;
}

/* ---------------- Catalog & Cross-Manual Search ---------------- */

int pdf_catalog_load(const char *dir_path, pdf_catalog_t *out_cat) {
    if (!dir_path || !out_cat) return 0;
    memset(out_cat, 0, sizeof(*out_cat));
    char cat_file[320];
    snprintf(cat_file, sizeof(cat_file), "%s/catalog.txt", dir_path);
    FILE *fp = fopen(cat_file, "r");
    if (fp) {
        char line[512];
        while (fgets(line, sizeof(line), fp) && out_cat->count < PDF_MAX_CATALOG) {
            size_t l = strlen(line);
            while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = '\0';
            if (!line[0]) continue;
            pdf_catalog_entry_t *e = &out_cat->items[out_cat->count];
            memset(e, 0, sizeof(*e));
            char *p = line;
            char *f1 = strchr(p, '|');
            if (!f1) continue;
            *f1 = '\0'; pc_copy_str(e->filename, sizeof(e->filename), p); p = f1 + 1;
            char *f2 = strchr(p, '|');
            if (f2) { *f2 = '\0'; pc_copy_str(e->slug, sizeof(e->slug), p); p = f2 + 1; }
            char *f3 = strchr(p, '|');
            if (f3) { *f3 = '\0'; pc_copy_str(e->category, sizeof(e->category), p); p = f3 + 1; }
            char *f4 = strchr(p, '|');
            if (f4) { *f4 = '\0'; pc_copy_str(e->title, sizeof(e->title), p); p = f4 + 1; }
            char *f5 = strchr(p, '|');
            if (f5) { *f5 = '\0'; e->pages = atoi(p); p = f5 + 1; }
            pc_copy_str(e->summary, sizeof(e->summary), p);
            char tmp_path[256];
            snprintf(tmp_path, sizeof(tmp_path), "%s/%s", dir_path, e->filename);
            pc_copy_str(e->path, sizeof(e->path), tmp_path);
            out_cat->count++;
        }
        fclose(fp);
    }

    /* Append any extra PDFs in directory not listed in catalog.txt */
    DIR *dp = opendir(dir_path);
    if (dp) {
        struct dirent *de;
        while ((de = readdir(dp)) != NULL && out_cat->count < PDF_MAX_CATALOG) {
            const char *nm = de->d_name;
            size_t nl = strlen(nm);
            if (nl < 5 || strcasecmp(nm + nl - 4, ".pdf") != 0) continue;
            int dup = 0;
            for (int i = 0; i < out_cat->count; i++) {
                if (strcmp(out_cat->items[i].filename, nm) == 0) { dup = 1; break; }
            }
            if (dup) continue;
            pdf_catalog_entry_t *e = &out_cat->items[out_cat->count++];
            memset(e, 0, sizeof(*e));
            pc_copy_str(e->filename, sizeof(e->filename), nm);
            pc_copy_str(e->slug, sizeof(e->slug), nm);
            pc_copy_str(e->category, sizeof(e->category), "Other");
            pc_copy_str(e->title, sizeof(e->title), nm);
            snprintf(e->path, sizeof(e->path), "%s/%s", dir_path, nm);
        }
        closedir(dp);
    }
    return out_cat->count;
}

int pdf_catalog_search(const pdf_catalog_t *cat, const char *query,
                       pdf_search_hit_t *hits, int max_hits) {
    if (!cat || !query || !query[0] || !hits || max_hits <= 0) return 0;
    int total = 0;
    for (int di = 0; di < cat->count && total < max_hits; di++) {
        pdf_doc_t *doc = pdf_doc_open(cat->items[di].path);
        if (!doc) continue;
        int n = pdf_doc_search(doc, di, query, hits + total, max_hits - total);
        for (int k = 0; k < n; k++) {
            strncpy(hits[total + k].doc_title, cat->items[di].title, sizeof(hits[total + k].doc_title) - 1);
        }
        total += n;
        pdf_doc_close(doc);
    }
    return total;
}
