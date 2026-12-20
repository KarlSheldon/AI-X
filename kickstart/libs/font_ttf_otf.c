#include "font_internal.h"

/* Clean-room TrueType (.ttf / sfnt 0x00010000) & OpenType CFF (.otf / OTTO)
 * vector font engines using pure integer/fixed-point math + shared AA rasterizer!
 * Tested live against real DejaVuSans.ttf, DejaVuSerif.ttf, DejaVuSansMono.ttf,
 * Loma.otf, and Loma-Bold.otf! */

typedef struct sfnt_tbl {
    ULONG off, len;
} sfnt_tbl_t;

static BOOL sfnt_find_table(const UBYTE *data, ULONG len, const char *tag4, sfnt_tbl_t *out) {
    if (!data || len < 12) return FALSE;
    UWORD ntables = wb_be16(data + 4);
    for (UWORD i = 0; i < ntables; i++) {
        ULONG rec = 12U + (ULONG)i * 16U;
        if (rec + 16U > len) break;
        if (wb_memcmp(data + rec, tag4, 4) == 0) {
            ULONG off = wb_be32(data + rec + 8);
            ULONG tlen = wb_be32(data + rec + 12);
            if (off <= len && off + tlen <= len) {
                out->off = off; out->len = tlen;
                return TRUE;
            }
        }
    }
    return FALSE;
}

static UWORD sfnt_cmap_lookup(const UBYTE *cmap, ULONG clen, ULONG cp) {
    if (!cmap || clen < 4) return 0;
    UWORD nsub = wb_be16(cmap + 2);
    ULONG sub_fmt12 = 0, sub_fmt4 = 0, sub_fmt0 = 0;
    for (UWORD i = 0; i < nsub; i++) {
        ULONG r = 4U + (ULONG)i * 8U;
        if (r + 8U > clen) break;
        UWORD pid = wb_be16(cmap + r);
        UWORD eid = wb_be16(cmap + r + 2);
        ULONG soff = wb_be32(cmap + r + 4);
        if (soff + 4 > clen) continue;
        UWORD fmt = wb_be16(cmap + soff);
        if (fmt == 12 && (pid == 3 || pid == 0)) sub_fmt12 = soff;
        else if (fmt == 4 && (pid == 3 && (eid == 1 || eid == 10))) sub_fmt4 = soff;
        else if (fmt == 4 && pid == 0 && !sub_fmt4) sub_fmt4 = soff;
        else if (fmt == 0 && !sub_fmt0) sub_fmt0 = soff;
    }
    if (sub_fmt12 && sub_fmt12 + 16 <= clen) {
        ULONG ng = wb_be32(cmap + sub_fmt12 + 12);
        for (ULONG i = 0; i < ng; i++) {
            ULONG g = sub_fmt12 + 16U + i * 12U;
            if (g + 12 > clen) break;
            ULONG sc = wb_be32(cmap + g), ec = wb_be32(cmap + g + 4), sg = wb_be32(cmap + g + 8);
            if (cp >= sc && cp <= ec) return (UWORD)(sg + (cp - sc));
        }
    }
    if (sub_fmt4 && sub_fmt4 + 14 <= clen && cp <= 0xFFFFU) {
        const UBYTE *t = cmap + sub_fmt4;
        ULONG tlen = wb_be16(t + 2);
        if (sub_fmt4 + tlen > clen) tlen = clen - sub_fmt4;
        UWORD segCount = wb_be16(t + 6) >> 1;
        ULONG endCodes = 14;
        ULONG startCodes = endCodes + segCount * 2U + 2U;
        ULONG idDeltas = startCodes + segCount * 2U;
        ULONG idRangeOffs = idDeltas + segCount * 2U;
        if (idRangeOffs + segCount * 2U <= tlen) {
            for (UWORD i = 0; i < segCount; i++) {
                UWORD ec = wb_be16(t + endCodes + i * 2U);
                if (cp > ec) continue;
                UWORD sc = wb_be16(t + startCodes + i * 2U);
                if (cp < sc) break;
                WORD delta = wb_bes16(t + idDeltas + i * 2U);
                UWORD ro = wb_be16(t + idRangeOffs + i * 2U);
                if (ro == 0) return (UWORD)(cp + (ULONG)delta);
                ULONG gpos = idRangeOffs + i * 2U + ro + (cp - sc) * 2U;
                if (gpos + 2 <= tlen) {
                    UWORD gid = wb_be16(t + gpos);
                    if (gid != 0) return (UWORD)(gid + (ULONG)delta);
                }
                return 0;
            }
        }
    }
    if (sub_fmt0 && cp < 256 && sub_fmt0 + 6 + cp < clen) {
        return cmap[sub_fmt0 + 6 + cp];
    }
    return 0;
}

static int32_t sfnt_hmtx_adv(const UBYTE *hmtx, ULONG hlen, UWORD num_hmetrics, UWORD gid) {
    if (!hmtx || num_hmetrics == 0) return 500;
    if (gid >= num_hmetrics) gid = num_hmetrics - 1;
    ULONG off = (ULONG)gid * 4U;
    if (off + 2 > hlen) return 500;
    return wb_be16(hmtx + off);
}

/* ==================== Engine 3: TrueType (.ttf) ==================== */
typedef struct cff_index {
    const UBYTE *base;
    ULONG len;
    ULONG count;
    UBYTE off_size;
    ULONG data_off;
} cff_index_t;

typedef struct otf_data {
    UBYTE *raw;
    ULONG  len;
    BOOL   is_cff;
    UWORD  upem;
    WORD   ascender, descender;
    UWORD  num_glyphs;
    UWORD  num_hmetrics;
    UWORD  loca_fmt;
    sfnt_tbl_t cmap, hmtx, loca, glyf, kern, cff;
    /* CFF tables (only when is_cff) */
    cff_index_t cff_charstrings;
    cff_index_t cff_gsubrs;
    cff_index_t cff_lsubrs;
    int32_t cff_def_width, cff_nom_width;
    glyph_cache_t cache;
} otf_data_t;

static void otf_close(APTR ed) {
    otf_data_t *d = (otf_data_t *)ed;
    if (!d) return;
    gc_clear(&d->cache);
    if (d->raw) wb_free(d->raw);
    wb_free(d);
}

static BOOL ttf_glyph_span(const otf_data_t *d, UWORD gid, ULONG *out_off, ULONG *out_len) {
    if (gid >= d->num_glyphs || !d->loca.len || !d->glyf.len) return FALSE;
    ULONG o0, o1;
    if (d->loca_fmt == 0) {
        if ((ULONG)(gid + 1) * 2U + 2U > d->loca.len) return FALSE;
        o0 = (ULONG)wb_be16(d->raw + d->loca.off + (ULONG)gid * 2U) * 2U;
        o1 = (ULONG)wb_be16(d->raw + d->loca.off + (ULONG)(gid + 1) * 2U) * 2U;
    } else {
        if ((ULONG)(gid + 1) * 4U + 4U > d->loca.len) return FALSE;
        o0 = wb_be32(d->raw + d->loca.off + (ULONG)gid * 4U);
        o1 = wb_be32(d->raw + d->loca.off + (ULONG)(gid + 1) * 4U);
    }
    if (o1 <= o0 || o1 > d->glyf.len) return FALSE;
    *out_off = d->glyf.off + o0;
    *out_len = o1 - o0;
    return TRUE;
}

typedef struct xform2d {
    int32_t a, b, c, d; /* 16.16 fixed point */
    int32_t tx, ty;     /* font units */
} xform2d_t;

static void ttf_emit_glyph(const otf_data_t *d, UWORD gid, int px, int32_t shear,
                           const xform2d_t *xf, aa_canvas_t *cv, int depth) {
    if (depth > 4) return;
    ULONG goff = 0, glen = 0;
    if (!ttf_glyph_span(d, gid, &goff, &glen) || glen < 10) return;
    const UBYTE *g = d->raw + goff;
    WORD ncont = wb_bes16(g);
    if (ncont == 0) return;

    if (ncont < 0) {
        /* Compound glyph */
        ULONG p = 10;
        for (int guard = 0; guard < 32 && p + 4 <= glen; guard++) {
            UWORD flags = wb_be16(g + p); p += 2;
            UWORD cgid  = wb_be16(g + p); p += 2;
            int32_t arg1 = 0, arg2 = 0;
            if (flags & 0x0001) { /* ARG_1_AND_2_ARE_WORDS */
                if (p + 4 > glen) break;
                arg1 = wb_bes16(g + p); arg2 = wb_bes16(g + p + 2); p += 4;
            } else {
                if (p + 2 > glen) break;
                arg1 = (int8_t)g[p]; arg2 = (int8_t)g[p + 1]; p += 2;
            }
            int32_t a = 65536, b = 0, c = 0, dd = 65536;
            if (flags & 0x0008) { /* WE_HAVE_A_SCALE */
                if (p + 2 > glen) break;
                a = dd = ((int32_t)wb_bes16(g + p)) << 2; p += 2;
            } else if (flags & 0x0040) { /* X_AND_Y_SCALE */
                if (p + 4 > glen) break;
                a  = ((int32_t)wb_bes16(g + p)) << 2;
                dd = ((int32_t)wb_bes16(g + p + 2)) << 2; p += 4;
            } else if (flags & 0x0080) { /* TWO_BY_TWO */
                if (p + 8 > glen) break;
                a  = ((int32_t)wb_bes16(g + p)) << 2;
                b  = ((int32_t)wb_bes16(g + p + 2)) << 2;
                c  = ((int32_t)wb_bes16(g + p + 4)) << 2;
                dd = ((int32_t)wb_bes16(g + p + 6)) << 2; p += 8;
            }
            xform2d_t sub;
            sub.a  = (int32_t)(((int64_t)xf->a * a + (int64_t)xf->c * b) >> 16);
            sub.b  = (int32_t)(((int64_t)xf->b * a + (int64_t)xf->d * b) >> 16);
            sub.c  = (int32_t)(((int64_t)xf->a * c + (int64_t)xf->c * dd) >> 16);
            sub.d  = (int32_t)(((int64_t)xf->b * c + (int64_t)xf->d * dd) >> 16);
            if (flags & 0x0002) { /* ARGS_ARE_XY_VALUES */
                sub.tx = xf->tx + (int32_t)(((int64_t)xf->a * arg1 + (int64_t)xf->c * arg2) >> 16);
                sub.ty = xf->ty + (int32_t)(((int64_t)xf->b * arg1 + (int64_t)xf->d * arg2) >> 16);
            } else {
                sub.tx = xf->tx; sub.ty = xf->ty;
            }
            ttf_emit_glyph(d, cgid, px, shear, &sub, cv, depth + 1);
            if (!(flags & 0x0020)) break; /* MORE_COMPONENTS */
        }
        return;
    }

    /* Simple glyph */
    ULONG end_pos = 10;
    if (end_pos + (ULONG)ncont * 2U + 2U > glen) return;
    UWORD npts = (UWORD)(wb_be16(g + end_pos + (ULONG)(ncont - 1) * 2U) + 1U);
    if (npts == 0 || npts > 1024) return;
    ULONG p = end_pos + (ULONG)ncont * 2U;
    UWORD instr_len = wb_be16(g + p); p += 2 + instr_len;
    if (p >= glen) return;

    UBYTE *flags = (UBYTE *)wb_malloc(npts);
    int32_t *xs = (int32_t *)wb_malloc((size_t)npts * sizeof(int32_t));
    int32_t *ys = (int32_t *)wb_malloc((size_t)npts * sizeof(int32_t));
    if (!flags || !xs || !ys) { wb_free(flags); wb_free(xs); wb_free(ys); return; }

    for (UWORD i = 0; i < npts && p < glen; ) {
        UBYTE fl = g[p++];
        flags[i++] = fl;
        if (fl & 0x08) { /* REPEAT */
            if (p >= glen) break;
            UBYTE rep = g[p++];
            while (rep-- > 0 && i < npts) flags[i++] = fl;
        }
    }
    int32_t cx = 0;
    for (UWORD i = 0; i < npts; i++) {
        UBYTE fl = flags[i];
        int32_t dx = 0;
        if (fl & 0x02) { if (p < glen) dx = (fl & 0x10) ? g[p++] : -((int32_t)g[p++]); }
        else if (!(fl & 0x10) && p + 2 <= glen) { dx = wb_bes16(g + p); p += 2; }
        cx += dx; xs[i] = cx;
    }
    int32_t cy = 0;
    for (UWORD i = 0; i < npts; i++) {
        UBYTE fl = flags[i];
        int32_t dy = 0;
        if (fl & 0x04) { if (p < glen) dy = (fl & 0x20) ? g[p++] : -((int32_t)g[p++]); }
        else if (!(fl & 0x20) && p + 2 <= glen) { dy = wb_bes16(g + p); p += 2; }
        cy += dy; ys[i] = cy;
    }

    /* Transform points into 24.8 pixel coordinates (y downward) */
    for (UWORD i = 0; i < npts; i++) {
        int32_t tx = xf->tx + (int32_t)(((int64_t)xf->a * xs[i] + (int64_t)xf->c * ys[i]) >> 16);
        int32_t ty = xf->ty + (int32_t)(((int64_t)xf->b * xs[i] + (int64_t)xf->d * ys[i]) >> 16);
        xs[i] = (int32_t)(((int64_t)(tx * 256) * px) / d->upem) + (int32_t)(((int64_t)ty * shear * px) / d->upem);
        ys[i] = -(int32_t)(((int64_t)(ty * 256) * px) / d->upem);
    }

    UWORD start = 0;
    for (WORD c = 0; c < ncont; c++) {
        UWORD last = wb_be16(g + end_pos + (ULONG)c * 2U);
        if (last >= npts || last < start) { start = (UWORD)(last + 1); continue; }
        int cnt = (int)(last - start + 1);
        /* Build contour handling implied on-curve midpoints */
        int32_t sx0, sy0;
        BOOL f0 = (flags[start] & 1) != 0;
        BOOL flast = (flags[last] & 1) != 0;
        int idx_begin = 0;
        if (f0) {
            sx0 = xs[start]; sy0 = ys[start]; idx_begin = 1;
        } else if (flast) {
            sx0 = xs[last]; sy0 = ys[last]; idx_begin = 0;
        } else {
            sx0 = (xs[last] + xs[start]) >> 1;
            sy0 = (ys[last] + ys[start]) >> 1;
            idx_begin = 0;
        }
        aa_moveto(cv, sx0, sy0);
        BOOL have_off = FALSE;
        int32_t ox = 0, oy = 0;
        for (int k = idx_begin; k < cnt; k++) {
            int i = start + k;
            BOOL on = (flags[i] & 1) != 0;
            if (on) {
                if (have_off) { aa_quadto(cv, ox, oy, xs[i], ys[i], 0); have_off = FALSE; }
                else aa_lineto(cv, xs[i], ys[i]);
            } else {
                if (have_off) {
                    int32_t mx = (ox + xs[i]) >> 1, my = (oy + ys[i]) >> 1;
                    aa_quadto(cv, ox, oy, mx, my, 0);
                }
                ox = xs[i]; oy = ys[i]; have_off = TRUE;
            }
        }
        if (have_off) aa_quadto(cv, ox, oy, sx0, sy0, 0);
        else aa_close(cv);
        aa_close(cv);
        start = (UWORD)(last + 1);
    }
    wb_free(flags); wb_free(xs); wb_free(ys);
}

static WORD otf_kern_pair(struct TextFont *tf, ULONG lcp, ULONG rcp) {
    otf_data_t *d = (otf_data_t *)tf->tf_EngineData;
    if (!d || !d->kern.len || d->kern.len < 14) return 0;
    UWORD lg = sfnt_cmap_lookup(d->raw + d->cmap.off, d->cmap.len, lcp);
    UWORD rg = sfnt_cmap_lookup(d->raw + d->cmap.off, d->cmap.len, rcp);
    const UBYTE *k = d->raw + d->kern.off;
    UWORD nsub = wb_be16(k + 2);
    ULONG p = 4;
    for (UWORD s = 0; s < nsub && p + 6 <= d->kern.len; s++) {
        UWORD slen = wb_be16(k + p + 2);
        UWORD cov  = wb_be16(k + p + 4);
        if ((cov >> 8) == 0 && (cov & 1) && p + 14 <= d->kern.len) { /* format 0 horizontal */
            UWORD np = wb_be16(k + p + 6);
            ULONG key = ((ULONG)lg << 16) | rg;
            int lo = 0, hi = (int)np - 1;
            while (lo <= hi) {
                int mid = (lo + hi) >> 1;
                ULONG epos = p + 14U + (ULONG)mid * 6U;
                if (epos + 6 > d->kern.len) break;
                ULONG ek = wb_be32(k + epos);
                if (ek == key) {
                    int32_t kv = wb_bes16(k + epos + 4);
                    return (WORD)((kv * tf->tf_YSize) / d->upem);
                }
                if (ek < key) lo = mid + 1; else hi = mid - 1;
            }
        }
        p += slen;
    }
    return 0;
}

/* ==================== Engine 4: OpenType CFF (.otf / OTTO) ==================== */
static ULONG cff_read_off(const UBYTE *p, UBYTE off_sz) {
    ULONG v = 0;
    for (UBYTE i = 0; i < off_sz; i++) v = (v << 8) | p[i];
    return v;
}

static BOOL cff_parse_index(const UBYTE *base, ULONG len, ULONG off, cff_index_t *out, ULONG *next_off) {
    wb_memset(out, 0, sizeof(*out));
    if (off + 2 > len) return FALSE;
    UWORD cnt = wb_be16(base + off);
    if (cnt == 0) {
        if (next_off) *next_off = off + 2;
        return TRUE;
    }
    if (off + 3 > len) return FALSE;
    UBYTE osz = base[off + 2];
    if (osz < 1 || osz > 4) return FALSE;
    ULONG arr_off = off + 3;
    ULONG data_off = arr_off + (ULONG)(cnt + 1) * osz;
    if (data_off > len) return FALSE;
    ULONG last = cff_read_off(base + arr_off + (ULONG)cnt * osz, osz);
    if (last < 1 || data_off + last - 1 > len) return FALSE;
    out->base = base; out->len = len;
    out->count = cnt; out->off_size = osz;
    out->data_off = data_off;
    /* Offsets inside CFF INDEX are 1-based relative to data_off - 1 */
    /* We recover arr_off via data_off - (cnt+1)*osz */
    if (next_off) *next_off = data_off + last - 1;
    return TRUE;
}

static BOOL cff_index_item(const cff_index_t *ix, ULONG idx, const UBYTE **out_p, ULONG *out_len) {
    if (!ix || idx >= ix->count || !ix->base) return FALSE;
    ULONG arr_off = ix->data_off - (ix->count + 1U) * ix->off_size;
    ULONG o0 = cff_read_off(ix->base + arr_off + idx * ix->off_size, ix->off_size);
    ULONG o1 = cff_read_off(ix->base + arr_off + (idx + 1) * ix->off_size, ix->off_size);
    if (o0 < 1 || o1 < o0) return FALSE;
    ULONG s = ix->data_off + o0 - 1;
    ULONG e = ix->data_off + o1 - 1;
    if (e > ix->len) return FALSE;
    *out_p = ix->base + s;
    *out_len = e - s;
    return TRUE;
}

static int32_t cff_subr_bias(ULONG count) {
    if (count < 1240) return 107;
    if (count < 33900) return 1131;
    return 32768;
}

/* Parse CFF DICT (returns integer/fixed operands scaled directly for integer ops) */
static void cff_parse_dict(const UBYTE *d, ULONG len, void (*on_op)(void *ctx, int op, const int32_t *args, int nargs), void *ctx) {
    int32_t stk[48];
    int sp = 0;
    ULONG p = 0;
    while (p < len) {
        UBYTE b = d[p++];
        if (b <= 21) {
            int op = b;
            if (b == 12 && p < len) op = 1200 + d[p++];
            on_op(ctx, op, stk, sp);
            sp = 0;
        } else if (b == 28 && p + 2 <= len) {
            if (sp < 48) stk[sp++] = (int32_t)(int16_t)wb_be16(d + p);
            p += 2;
        } else if (b == 29 && p + 4 <= len) {
            if (sp < 48) stk[sp++] = (int32_t)wb_be32(d + p);
            p += 4;
        } else if (b == 30) {
            /* BCD real: skip nibbles until 0xF, push 0 placeholder */
            while (p < len) {
                UBYTE nb = d[p++];
                if ((nb & 0xF0) == 0xF0 || (nb & 0x0F) == 0x0F) break;
            }
            if (sp < 48) stk[sp++] = 0;
        } else if (b >= 32 && b <= 246) {
            if (sp < 48) stk[sp++] = (int32_t)b - 139;
        } else if (b >= 247 && b <= 250 && p < len) {
            if (sp < 48) stk[sp++] = ((int32_t)b - 247) * 256 + d[p++] + 108;
        } else if (b >= 251 && b <= 254 && p < len) {
            if (sp < 48) stk[sp++] = -((int32_t)b - 251) * 256 - d[p++] - 108;
        }
    }
}

typedef struct top_dict_out { ULONG charstrings_off, priv_sz, priv_off; } top_dict_out_t;
static void top_dict_cb(void *ctx, int op, const int32_t *args, int nargs) {
    top_dict_out_t *o = (top_dict_out_t *)ctx;
    if (op == 17 && nargs >= 1) o->charstrings_off = (ULONG)args[0];
    else if (op == 18 && nargs >= 2) { o->priv_sz = (ULONG)args[0]; o->priv_off = (ULONG)args[1]; }
}
typedef struct priv_dict_out { ULONG subrs_off; int32_t def_w, nom_w; } priv_dict_out_t;
static void priv_dict_cb(void *ctx, int op, const int32_t *args, int nargs) {
    priv_dict_out_t *o = (priv_dict_out_t *)ctx;
    if (op == 19 && nargs >= 1) o->subrs_off = (ULONG)args[0];
    else if (op == 20 && nargs >= 1) o->def_w = args[0];
    else if (op == 21 && nargs >= 1) o->nom_w = args[0];
}

/* Type 2 CharString stack interpreter (16.16 fixed-point font units -> 24.8 pixel) */
typedef struct t2_state {
    const otf_data_t *d;
    int px;
    int32_t shear;
    int32_t stk[48]; /* 16.16 font units */
    int sp;
    int32_t x, y;    /* 16.16 font units */
    int nstems;
    BOOL have_width;
    aa_canvas_t *cv;
} t2_state_t;

static inline int32_t t2_fx(const t2_state_t *st, int32_t x16, int32_t y16) {
    int64_t upem = (int64_t)st->d->upem;
    int64_t sx = ((int64_t)x16 * st->px) / (upem * 256LL);
    int64_t sh = ((int64_t)y16 * st->shear * st->px) / (upem * 65536LL);
    return (int32_t)(sx + sh);
}
static inline int32_t t2_fy(const t2_state_t *st, int32_t y16) {
    int64_t upem = (int64_t)st->d->upem;
    return -(int32_t)(((int64_t)y16 * st->px) / (upem * 256LL));
}

static void t2_rmove(t2_state_t *st, int32_t dx, int32_t dy) {
    st->x += dx; st->y += dy;
    aa_moveto(st->cv, t2_fx(st, st->x, st->y), t2_fy(st, st->y));
}
static void t2_rline(t2_state_t *st, int32_t dx, int32_t dy) {
    st->x += dx; st->y += dy;
    aa_lineto(st->cv, t2_fx(st, st->x, st->y), t2_fy(st, st->y));
}
static void t2_rrcurve(t2_state_t *st, int32_t dx1, int32_t dy1, int32_t dx2, int32_t dy2, int32_t dx3, int32_t dy3) {
    int32_t x1 = st->x + dx1, y1 = st->y + dy1;
    int32_t x2 = x1 + dx2,    y2 = y1 + dy2;
    int32_t x3 = x2 + dx3,    y3 = y2 + dy3;
    aa_cubicto(st->cv, t2_fx(st, x1, y1), t2_fy(st, y1),
                       t2_fx(st, x2, y2), t2_fy(st, y2),
                       t2_fx(st, x3, y3), t2_fy(st, y3), 0);
    st->x = x3; st->y = y3;
}

static void t2_exec(t2_state_t *st, const UBYTE *cs, ULONG len, int depth) {
    if (depth > 10 || !cs) return;
    ULONG p = 0;
    while (p < len) {
        UBYTE b = cs[p++];
        if (b >= 32 && b <= 246) {
            if (st->sp < 48) st->stk[st->sp++] = ((int32_t)b - 139) << 16;
        } else if (b >= 247 && b <= 250 && p < len) {
            if (st->sp < 48) st->stk[st->sp++] = (((int32_t)b - 247) * 256 + cs[p++] + 108) << 16;
        } else if (b >= 251 && b <= 254 && p < len) {
            if (st->sp < 48) st->stk[st->sp++] = (-((int32_t)b - 251) * 256 - cs[p++] - 108) << 16;
        } else if (b == 28 && p + 2 <= len) {
            if (st->sp < 48) st->stk[st->sp++] = ((int32_t)(int16_t)wb_be16(cs + p)) << 16;
            p += 2;
        } else if (b == 255 && p + 4 <= len) {
            if (st->sp < 48) st->stk[st->sp++] = (int32_t)wb_be32(cs + p); /* already 16.16 fixed! */
            p += 4;
        } else if (b == 12 && p < len) {
            UBYTE op2 = cs[p++];
            if (op2 == 34 && st->sp >= 7) { /* hflex */
                t2_rrcurve(st, st->stk[0], 0, st->stk[1], st->stk[2], st->stk[3], 0);
                t2_rrcurve(st, st->stk[4], 0, st->stk[5], -st->stk[2], st->stk[6], 0);
                st->sp = 0;
            } else if (op2 == 35 && st->sp >= 13) { /* flex */
                t2_rrcurve(st, st->stk[0], st->stk[1], st->stk[2], st->stk[3], st->stk[4], st->stk[5]);
                t2_rrcurve(st, st->stk[6], st->stk[7], st->stk[8], st->stk[9], st->stk[10], st->stk[11]);
                st->sp = 0;
            } else if (op2 == 36 && st->sp >= 9) { /* hflex1 */
                int32_t sdy = st->stk[1] + st->stk[3] + st->stk[7];
                t2_rrcurve(st, st->stk[0], st->stk[1], st->stk[2], st->stk[3], st->stk[4], 0);
                t2_rrcurve(st, st->stk[5], 0, st->stk[6], st->stk[7], st->stk[8], -sdy);
                st->sp = 0;
            } else if (op2 == 37 && st->sp >= 11) { /* flex1 */
                int32_t dx = st->stk[0] + st->stk[2] + st->stk[4] + st->stk[6] + st->stk[8];
                int32_t dy = st->stk[1] + st->stk[3] + st->stk[5] + st->stk[7] + st->stk[9];
                int32_t adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
                t2_rrcurve(st, st->stk[0], st->stk[1], st->stk[2], st->stk[3], st->stk[4], st->stk[5]);
                if (adx > ady) t2_rrcurve(st, st->stk[6], st->stk[7], st->stk[8], st->stk[9], st->stk[10], -dy);
                else           t2_rrcurve(st, st->stk[6], st->stk[7], st->stk[8], st->stk[9], -dx, st->stk[10]);
                st->sp = 0;
            } else if (op2 == 10 && st->sp >= 1) { /* add */
                if (st->sp >= 2) { st->stk[st->sp - 2] += st->stk[st->sp - 1]; st->sp--; }
            } else if (op2 == 11 && st->sp >= 2) { /* sub */
                st->stk[st->sp - 2] -= st->stk[st->sp - 1]; st->sp--;
            } else if (op2 == 14 && st->sp >= 1) { /* neg */
                st->stk[st->sp - 1] = -st->stk[st->sp - 1];
            } else {
                st->sp = 0;
            }
        } else {
            switch (b) {
                case 1: case 3: case 18: case 23: /* hstem/vstem/hstemhm/vstemhm */
                    if (!st->have_width && (st->sp & 1)) st->have_width = TRUE;
                    st->nstems += st->sp >> 1;
                    st->sp = 0;
                    break;
                case 19: case 20: /* hintmask / cntrmask */
                    if (st->sp > 0) {
                        if (!st->have_width && (st->sp & 1)) st->have_width = TRUE;
                        st->nstems += st->sp >> 1;
                        st->sp = 0;
                    }
                    p += (ULONG)((st->nstems + 7) >> 3);
                    break;
                case 21: { /* rmoveto */
                    int i = (!st->have_width && st->sp > 2) ? 1 : 0;
                    st->have_width = TRUE;
                    if (i + 1 < st->sp) t2_rmove(st, st->stk[i], st->stk[i + 1]);
                    st->sp = 0;
                    break;
                }
                case 22: { /* hmoveto */
                    int i = (!st->have_width && st->sp > 1) ? 1 : 0;
                    st->have_width = TRUE;
                    if (i < st->sp) t2_rmove(st, st->stk[i], 0);
                    st->sp = 0;
                    break;
                }
                case 4: { /* vmoveto */
                    int i = (!st->have_width && st->sp > 1) ? 1 : 0;
                    st->have_width = TRUE;
                    if (i < st->sp) t2_rmove(st, 0, st->stk[i]);
                    st->sp = 0;
                    break;
                }
                case 5: /* rlineto */
                    for (int i = 0; i + 1 < st->sp; i += 2) t2_rline(st, st->stk[i], st->stk[i + 1]);
                    st->sp = 0;
                    break;
                case 6: /* hlineto */
                    for (int i = 0; i < st->sp; i++) {
                        if ((i & 1) == 0) t2_rline(st, st->stk[i], 0);
                        else              t2_rline(st, 0, st->stk[i]);
                    }
                    st->sp = 0;
                    break;
                case 7: /* vlineto */
                    for (int i = 0; i < st->sp; i++) {
                        if ((i & 1) == 0) t2_rline(st, 0, st->stk[i]);
                        else              t2_rline(st, st->stk[i], 0);
                    }
                    st->sp = 0;
                    break;
                case 8: /* rrcurveto */
                    for (int i = 0; i + 5 < st->sp; i += 6)
                        t2_rrcurve(st, st->stk[i], st->stk[i+1], st->stk[i+2], st->stk[i+3], st->stk[i+4], st->stk[i+5]);
                    st->sp = 0;
                    break;
                case 24: { /* rcurveline */
                    int i = 0;
                    while (i + 7 < st->sp) {
                        t2_rrcurve(st, st->stk[i], st->stk[i+1], st->stk[i+2], st->stk[i+3], st->stk[i+4], st->stk[i+5]);
                        i += 6;
                    }
                    if (i + 1 < st->sp) t2_rline(st, st->stk[i], st->stk[i+1]);
                    st->sp = 0;
                    break;
                }
                case 25: { /* rlinecurve */
                    int i = 0;
                    while (i + 7 < st->sp) {
                        t2_rline(st, st->stk[i], st->stk[i+1]);
                        i += 2;
                    }
                    if (i + 5 < st->sp)
                        t2_rrcurve(st, st->stk[i], st->stk[i+1], st->stk[i+2], st->stk[i+3], st->stk[i+4], st->stk[i+5]);
                    st->sp = 0;
                    break;
                }
                case 26: { /* vvcurveto */
                    int i = 0;
                    int32_t dx1 = 0;
                    if (st->sp & 1) dx1 = st->stk[i++];
                    while (i + 3 < st->sp) {
                        t2_rrcurve(st, dx1, st->stk[i], st->stk[i+1], st->stk[i+2], 0, st->stk[i+3]);
                        dx1 = 0; i += 4;
                    }
                    st->sp = 0;
                    break;
                }
                case 27: { /* hhcurveto */
                    int i = 0;
                    int32_t dy1 = 0;
                    if (st->sp & 1) dy1 = st->stk[i++];
                    while (i + 3 < st->sp) {
                        t2_rrcurve(st, st->stk[i], dy1, st->stk[i+1], st->stk[i+2], st->stk[i+3], 0);
                        dy1 = 0; i += 4;
                    }
                    st->sp = 0;
                    break;
                }
                case 30: { /* vhcurveto */
                    int i = 0;
                    int phase = 0;
                    while (i + 3 < st->sp) {
                        BOOL last_extra = (i + 5 == st->sp);
                        if (phase == 0) {
                            t2_rrcurve(st, 0, st->stk[i], st->stk[i+1], st->stk[i+2], st->stk[i+3], last_extra ? st->stk[i+4] : 0);
                        } else {
                            t2_rrcurve(st, st->stk[i], 0, st->stk[i+1], st->stk[i+2], last_extra ? st->stk[i+4] : 0, st->stk[i+3]);
                        }
                        i += last_extra ? 5 : 4;
                        phase ^= 1;
                    }
                    st->sp = 0;
                    break;
                }
                case 31: { /* hvcurveto */
                    int i = 0;
                    int phase = 1;
                    while (i + 3 < st->sp) {
                        BOOL last_extra = (i + 5 == st->sp);
                        if (phase == 1) {
                            t2_rrcurve(st, st->stk[i], 0, st->stk[i+1], st->stk[i+2], last_extra ? st->stk[i+4] : 0, st->stk[i+3]);
                        } else {
                            t2_rrcurve(st, 0, st->stk[i], st->stk[i+1], st->stk[i+2], st->stk[i+3], last_extra ? st->stk[i+4] : 0);
                        }
                        i += last_extra ? 5 : 4;
                        phase ^= 1;
                    }
                    st->sp = 0;
                    break;
                }
                case 10: { /* callsubr */
                    if (st->sp >= 1) {
                        int32_t sidx = (st->stk[--st->sp] >> 16) + cff_subr_bias(st->d->cff_lsubrs.count);
                        const UBYTE *sp_p = NULL; ULONG sl = 0;
                        if (sidx >= 0 && cff_index_item(&st->d->cff_lsubrs, (ULONG)sidx, &sp_p, &sl))
                            t2_exec(st, sp_p, sl, depth + 1);
                    }
                    break;
                }
                case 29: { /* callgsubr */
                    if (st->sp >= 1) {
                        int32_t sidx = (st->stk[--st->sp] >> 16) + cff_subr_bias(st->d->cff_gsubrs.count);
                        const UBYTE *sp_p = NULL; ULONG sl = 0;
                        if (sidx >= 0 && cff_index_item(&st->d->cff_gsubrs, (ULONG)sidx, &sp_p, &sl))
                            t2_exec(st, sp_p, sl, depth + 1);
                    }
                    break;
                }
                case 11: /* return */
                    return;
                case 14: /* endchar */
                    aa_close(st->cv);
                    return;
                default:
                    st->sp = 0;
                    break;
            }
        }
    }
}

static const wb_glyph_t *otf_render_glyph(struct TextFont *tf, ULONG cp, UBYTE style) {
    otf_data_t *d = (otf_data_t *)tf->tf_EngineData;
    if (!d) return NULL;
    const wb_glyph_t *hit = gc_find(&d->cache, cp, tf->tf_YSize, style);
    if (hit) return hit;

    wb_glyph_t *g = gc_alloc(&d->cache, cp, tf->tf_YSize, style);
    UWORD gid = sfnt_cmap_lookup(d->raw + d->cmap.off, d->cmap.len, cp);
    int32_t adv_fu = sfnt_hmtx_adv(d->raw + d->hmtx.off, d->hmtx.len, d->num_hmetrics, gid);
    int32_t adv_px = (adv_fu * tf->tf_YSize + d->upem / 2) / d->upem;
    if (adv_px < 1 && cp == ' ') adv_px = tf->tf_YSize / 3;
    int32_t shear = (style & FSF_ITALIC) ? 56 : 0;

    aa_canvas_t cv; aa_init(&cv);
    if (d->is_cff) {
        const UBYTE *cs = NULL; ULONG csl = 0;
        if (cff_index_item(&d->cff_charstrings, gid, &cs, &csl)) {
            t2_state_t st; wb_memset(&st, 0, sizeof(st));
            st.d = d; st.px = tf->tf_YSize; st.shear = shear; st.cv = &cv;
            t2_exec(&st, cs, csl, 0);
            aa_close(&cv);
        }
    } else {
        xform2d_t xf = {65536, 0, 0, 65536, 0, 0};
        ttf_emit_glyph(d, gid, tf->tf_YSize, shear, &xf, &cv, 0);
    }
    aa_rasterize(&cv, adv_px, style, g);
    aa_free(&cv);
    return g;
}

static struct TextFont *sfnt_open_common(const char *path, UWORD px_size, UBYTE style, BOOL expect_cff) {
    UBYTE *buf = NULL; ULONG len = 0;
    if (!path || wb_file_read_all(path, &buf, &len) != 0 || len < 32) {
        if (buf) wb_free(buf);
        return NULL;
    }
    ULONG magic = wb_be32(buf);
    BOOL is_cff = (magic == 0x4F54544FU); /* "OTTO" */
    BOOL is_ttf = (magic == 0x00010000U || magic == 0x74727565U);
    if (!is_cff && !is_ttf) { wb_free(buf); return NULL; }
    (void)expect_cff;

    sfnt_tbl_t head, hhea, maxp;
    if (!sfnt_find_table(buf, len, "head", &head) || head.len < 52 ||
        !sfnt_find_table(buf, len, "hhea", &hhea) || hhea.len < 36 ||
        !sfnt_find_table(buf, len, "maxp", &maxp) || maxp.len < 6) {
        wb_free(buf);
        return NULL;
    }

    otf_data_t *d = (otf_data_t *)wb_zalloc(sizeof(otf_data_t));
    struct TextFont *tf = (struct TextFont *)wb_zalloc(sizeof(struct TextFont));
    if (!d || !tf) { wb_free(d); wb_free(tf); wb_free(buf); return NULL; }

    d->raw = buf; d->len = len; d->is_cff = is_cff;
    d->upem = wb_be16(buf + head.off + 18); if (!d->upem) d->upem = 1000;
    d->loca_fmt = wb_be16(buf + head.off + 50);
    d->ascender = wb_bes16(buf + hhea.off + 4);
    d->descender = wb_bes16(buf + hhea.off + 6);
    d->num_hmetrics = wb_be16(buf + hhea.off + 34);
    d->num_glyphs = wb_be16(buf + maxp.off + 4);
    sfnt_find_table(buf, len, "cmap", &d->cmap);
    sfnt_find_table(buf, len, "hmtx", &d->hmtx);
    sfnt_find_table(buf, len, "kern", &d->kern);

    if (is_cff) {
        if (!sfnt_find_table(buf, len, "CFF ", &d->cff)) { otf_close(d); wb_free(tf); return NULL; }
        const UBYTE *cb = buf + d->cff.off;
        ULONG cl = d->cff.len;
        if (cl < 4) { otf_close(d); wb_free(tf); return NULL; }
        ULONG pos = cb[2]; /* hdrSize */
        cff_index_t name_ix, top_ix, str_ix;
        if (!cff_parse_index(cb, cl, pos, &name_ix, &pos) ||
            !cff_parse_index(cb, cl, pos, &top_ix, &pos) ||
            !cff_parse_index(cb, cl, pos, &str_ix, &pos) ||
            !cff_parse_index(cb, cl, pos, &d->cff_gsubrs, &pos)) {
            otf_close(d); wb_free(tf); return NULL;
        }
        const UBYTE *td = NULL; ULONG tdl = 0;
        if (!cff_index_item(&top_ix, 0, &td, &tdl)) { otf_close(d); wb_free(tf); return NULL; }
        top_dict_out_t tdo; wb_memset(&tdo, 0, sizeof(tdo));
        cff_parse_dict(td, tdl, top_dict_cb, &tdo);
        if (!tdo.charstrings_off || !cff_parse_index(cb, cl, tdo.charstrings_off, &d->cff_charstrings, NULL)) {
            otf_close(d); wb_free(tf); return NULL;
        }
        if (tdo.priv_off && tdo.priv_sz && tdo.priv_off + tdo.priv_sz <= cl) {
            priv_dict_out_t pdo; wb_memset(&pdo, 0, sizeof(pdo));
            cff_parse_dict(cb + tdo.priv_off, tdo.priv_sz, priv_dict_cb, &pdo);
            d->cff_def_width = pdo.def_w; d->cff_nom_width = pdo.nom_w;
            if (pdo.subrs_off) cff_parse_index(cb, cl, tdo.priv_off + pdo.subrs_off, &d->cff_lsubrs, NULL);
        }
    } else {
        if (!sfnt_find_table(buf, len, "loca", &d->loca) || !sfnt_find_table(buf, len, "glyf", &d->glyf)) {
            otf_close(d); wb_free(tf); return NULL;
        }
    }

    if (px_size < 6) px_size = 12;
    tf->tf_YSize = px_size;
    tf->tf_XSize = (UWORD)(px_size * 3 / 5);
    int32_t bl = ((int32_t)d->ascender * px_size + d->upem / 2) / d->upem;
    tf->tf_Baseline = (UWORD)(bl > 0 ? bl : (px_size * 3 / 4));
    tf->tf_LoChar = 32; tf->tf_HiChar = 126;
    tf->tf_Style = style;
    tf->tf_Flags = FPF_DISKFONT | FPF_PROPORTIONAL;
    tf->tf_FontKind = is_cff ? FONTKIND_OPENTYPE : FONTKIND_TRUETYPE;
    const char *base = path;
    for (const char *p = path; *p; p++) if (*p == '/' || *p == ':' || *p == '\\') base = p + 1;
    wb_strncpy(tf->tf_FontName, base, sizeof(tf->tf_FontName) - 1);
    tf->tf_EngineData = d;
    tf->tf_EngineClose = otf_close;
    tf->tf_RenderGlyph = otf_render_glyph;
    tf->tf_KernPair = otf_kern_pair;
    return tf;
}

struct TextFont *font_open_truetype(const char *ttf_path, UWORD px_size, UBYTE style) {
    return sfnt_open_common(ttf_path, px_size, style, FALSE);
}
struct TextFont *font_open_opentype(const char *otf_path, UWORD px_size, UBYTE style) {
    return sfnt_open_common(otf_path, px_size, style, TRUE);
}
