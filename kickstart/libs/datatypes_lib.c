#include "wb_port.h"
#include "datatypes/datatypes.h"
#include "libraries/iffparse.h"
#include "libraries/printer_pdf.h"

/* Clean-room AmigaOS datatypes.library v45.4 with full built-in decoders:
 *   - Picture: IFF ILBM (ByteRun1, planar 1-8bpp, EHB, HAM6/HAM8, 24-bit), BMP (8/24/32),
 *              PNG (full RFC1951 DEFLATE stored+fixed+dynamic Huffman + all 5 filters!),
 *              Baseline DCT JPEG (SOF0, DQT, DHT, SOS, integer 8x8 IDCT, YCbCr->ARGB32!)
 *   - Text:    ASCII, AmigaGuide
 *   - Sound:   IFF 8SVX (PCM + Fibonacci-delta), RIFF WAVE (8/16-bit PCM)
 *   - Anim:    IFF ANIM (multi-frame ILBM) */

#define MAX_DT_TYPES 16
static struct DataType g_dts[MAX_DT_TYPES];
static int g_dt_cnt = 0;

static void reg_dt(const char *name, const char *base, const char *pat, ULONG gid, ULONG id) {
    if (g_dt_cnt >= MAX_DT_TYPES) return;
    struct DataType *dt = &g_dts[g_dt_cnt++];
    wb_memset(dt, 0, sizeof(*dt));
    wb_strncpy(dt->dtn_Header.dth_Name, name, 31);
    wb_strncpy(dt->dtn_Header.dth_BaseName, base, 23);
    wb_strncpy(dt->dtn_Header.dth_Pattern, pat, 31);
    dt->dtn_Header.dth_GroupID = gid;
    dt->dtn_Header.dth_ID = id;
    dt->dtn_Node.ln_Name = dt->dtn_Header.dth_Name;
}

void datatypes_init(void) {
    if (g_dt_cnt > 0) return;
    reg_dt("IFF ILBM Picture",  "ilbm",       "*.ilbm|*.iff", GID_PICTURE,   MAKE_ID('I','L','B','M'));
    reg_dt("PNG Picture",       "png",        "*.png",        GID_PICTURE,   MAKE_ID('P','N','G',' '));
    reg_dt("Windows BMP",       "bmp",        "*.bmp",        GID_PICTURE,   MAKE_ID('B','M','P',' '));
    reg_dt("JPEG Picture",      "jpeg",       "*.jpg|*.jpeg", GID_PICTURE,   MAKE_ID('J','P','E','G'));
    reg_dt("ASCII Text",        "ascii",      "*.txt|*.c|*.h",GID_TEXT,      MAKE_ID('F','T','X','T'));
    reg_dt("AmigaGuide",        "amigaguide", "*.guide",      GID_DOCUMENT,  MAKE_ID('G','U','I','D'));
    reg_dt("IFF 8SVX Sound",    "8svx",       "*.8svx",       GID_SOUND,     MAKE_ID('8','S','V','X'));
    reg_dt("WAVE Sound",        "wav",        "*.wav",        GID_SOUND,     MAKE_ID('W','A','V','E'));
    reg_dt("IFF ANIM",          "anim",       "*.anim",       GID_ANIMATION, MAKE_ID('A','N','I','M'));
    reg_dt("PDF Document",      "pdf",        "*.pdf",        GID_DOCUMENT,  MAKE_ID('P','D','F',' '));
}

int datatypes_refresh(const char *dir) {
    (void)dir;
    g_dt_cnt = 0;
    datatypes_init();
    return g_dt_cnt;
}
int datatypes_count(void) { datatypes_init(); return g_dt_cnt; }
const struct DataType *datatypes_get(int idx) {
    datatypes_init();
    return (idx >= 0 && idx < g_dt_cnt) ? &g_dts[idx] : NULL;
}

static int ext_is(const char *nm, const char *ext) {
    if (!nm) return 0;
    size_t nl = wb_strlen(nm), el = wb_strlen(ext);
    return nl >= el && wb_stricmp(nm + nl - el, ext) == 0;
}

/* ==================== 1. IFF ILBM Decoder ==================== */
static ULONG byterun1_decode(const UBYTE *src, ULONG slen, UBYTE *dst, ULONG dlen) {
    ULONG sp = 0, dp = 0;
    while (sp < slen && dp < dlen) {
        int8_t n = (int8_t)src[sp++];
        if (n >= 0) {
            ULONG cnt = (ULONG)n + 1U;
            while (cnt-- && sp < slen && dp < dlen) dst[dp++] = src[sp++];
        } else if (n > -128) {
            ULONG cnt = (ULONG)(-n) + 1U;
            if (sp >= slen) break;
            UBYTE v = src[sp++];
            while (cnt-- && dp < dlen) dst[dp++] = v;
        }
    }
    return dp;
}

static int decode_ilbm_form(const UBYTE *form_data, ULONG form_len, ULONG *out_w, ULONG *out_h, ULONG **out_argb) {
    const UBYTE *bmhd = NULL, *cmap = NULL, *body = NULL;
    ULONG bmhd_sz = 0, cmap_sz = 0, body_sz = 0, camg = 0;
    ULONG p = 0;
    while (p + 8 <= form_len) {
        ULONG cid = wb_be32(form_data + p);
        ULONG csz = wb_be32(form_data + p + 4);
        p += 8;
        if (p + csz > form_len) break;
        if (cid == MAKE_ID('B','M','H','D')) { bmhd = form_data + p; bmhd_sz = csz; }
        else if (cid == MAKE_ID('C','M','A','P')) { cmap = form_data + p; cmap_sz = csz; }
        else if (cid == MAKE_ID('C','A','M','G') && csz >= 4) { camg = wb_be32(form_data + p); }
        else if (cid == MAKE_ID('B','O','D','Y')) { body = form_data + p; body_sz = csz; }
        p += csz; if (csz & 1) p++;
    }
    if (!bmhd || bmhd_sz < 16 || !body) return -1;
    UWORD w = wb_be16(bmhd + 0), h = wb_be16(bmhd + 2);
    UBYTE nplanes = bmhd[8], masking = bmhd[9], comp = bmhd[10];
    if (w == 0 || h == 0 || w > 1024 || h > 1024 || (nplanes != 24 && nplanes > 8)) return -1;

    ULONG row_bytes = (((ULONG)w + 15U) / 16U) * 2U;
    ULONG stride_planes = (ULONG)nplanes + (masking == 1 ? 1U : 0U);
    ULONG uncomp_sz = row_bytes * stride_planes * (ULONG)h;
    UBYTE *raw = (UBYTE *)body;
    BOOL owns_raw = FALSE;
    if (comp == 1) {
        raw = (UBYTE *)wb_zalloc(uncomp_sz);
        if (!raw) return -1;
        byterun1_decode(body, body_sz, raw, uncomp_sz);
        owns_raw = TRUE;
    } else if (body_sz < uncomp_sz) {
        return -1;
    }

    ULONG pal[256];
    for (int i = 0; i < 256; i++) pal[i] = 0xFF000000U | ((ULONG)i << 16) | ((ULONG)i << 8) | (ULONG)i;
    if (cmap) {
        int nc = (int)(cmap_sz / 3U);
        if (nc > 256) nc = 256;
        for (int i = 0; i < nc; i++) {
            pal[i] = 0xFF000000U | ((ULONG)cmap[i*3] << 16) | ((ULONG)cmap[i*3+1] << 8) | cmap[i*3+2];
        }
        /* Extra Half-Brite (EHB) */
        if ((camg & 0x80U) && nplanes == 6 && nc >= 32) {
            for (int i = 0; i < 32; i++) {
                ULONG c = pal[i];
                pal[32 + i] = 0xFF000000U | (((c >> 16) & 0xFEU) >> 1 << 16) |
                              (((c >> 8) & 0xFEU) >> 1 << 8) | ((c & 0xFEU) >> 1);
            }
        }
    }

    ULONG *argb = (ULONG *)wb_zalloc((size_t)w * (size_t)h * 4U);
    if (!argb) { if (owns_raw) wb_free(raw); return -1; }
    BOOL is_ham = (camg & 0x800U) != 0 && (nplanes == 6 || nplanes == 8);

    for (UWORD y = 0; y < h; y++) {
        const UBYTE *rbase = raw + (ULONG)y * row_bytes * stride_planes;
        ULONG cur_rgb = pal[0];
        for (UWORD x = 0; x < w; x++) {
            if (nplanes == 24) {
                ULONG r = 0, g = 0, b = 0;
                for (int bp = 0; bp < 8; bp++) {
                    if (rbase[(ULONG)bp * row_bytes + (x >> 3)] & (0x80 >> (x & 7))) r |= (1U << bp);
                    if (rbase[(ULONG)(bp+8) * row_bytes + (x >> 3)] & (0x80 >> (x & 7))) g |= (1U << bp);
                    if (rbase[(ULONG)(bp+16) * row_bytes + (x >> 3)] & (0x80 >> (x & 7))) b |= (1U << bp);
                }
                argb[(ULONG)y * w + x] = 0xFF000000U | (r << 16) | (g << 8) | b;
            } else {
                ULONG val = 0;
                for (int bp = 0; bp < nplanes; bp++) {
                    if (rbase[(ULONG)bp * row_bytes + (x >> 3)] & (0x80 >> (x & 7))) val |= (1U << bp);
                }
                if (is_ham) {
                    int shift = (nplanes == 8) ? 6 : 4;
                    ULONG ctrl = val >> shift, dat = val & ((1U << shift) - 1U);
                    ULONG d8 = (nplanes == 8) ? (dat << 2) : (dat * 17U);
                    if (ctrl == 0) cur_rgb = pal[dat];
                    else if (ctrl == 1) cur_rgb = (cur_rgb & 0xFFFFFF00U) | d8;
                    else if (ctrl == 2) cur_rgb = (cur_rgb & 0xFF00FFFFU) | (d8 << 16);
                    else                cur_rgb = (cur_rgb & 0xFFFF00FFU) | (d8 << 8);
                    argb[(ULONG)y * w + x] = cur_rgb | 0xFF000000U;
                } else {
                    argb[(ULONG)y * w + x] = pal[val & 255U];
                }
            }
        }
    }
    if (owns_raw) wb_free(raw);
    *out_w = w; *out_h = h; *out_argb = argb;
    return 0;
}

int dt_decode_ilbm(const UBYTE *data, ULONG len, dt_object_t *out) {
    if (!data || len < 12 || wb_be32(data) != ID_FORM || wb_be32(data + 8) != MAKE_ID('I','L','B','M')) return -1;
    ULONG fsz = wb_be32(data + 4);
    if (fsz + 8 > len) fsz = len - 8;
    if (decode_ilbm_form(data + 12, fsz - 4, &out->pic_w, &out->pic_h, &out->pic_argb) != 0) return -1;
    out->dt_GroupID = GID_PICTURE;
    return 0;
}

/* ==================== 2. Windows BMP Decoder ==================== */
int dt_decode_bmp(const UBYTE *d, ULONG len, dt_object_t *out) {
    if (!d || len < 54 || d[0] != 'B' || d[1] != 'M') return -1;
    ULONG px_off = wb_le32(d + 10);
    int32_t w = (int32_t)wb_le32(d + 18);
    int32_t h = (int32_t)wb_le32(d + 22);
    UWORD bpp = wb_le16(d + 28);
    BOOL top_down = (h < 0);
    if (top_down) h = -h;
    if (w <= 0 || h <= 0 || w > 1024 || h > 1024 || (bpp != 8 && bpp != 24 && bpp != 32)) return -1;
    ULONG row_sz = (((ULONG)w * bpp + 31U) / 32U) * 4U;
    if (px_off + row_sz * (ULONG)h > len) return -1;
    ULONG *argb = (ULONG *)wb_zalloc((size_t)w * (size_t)h * 4U);
    if (!argb) return -1;
    const UBYTE *pal = d + 54;
    for (int32_t y = 0; y < h; y++) {
        int32_t sy = top_down ? y : (h - 1 - y);
        const UBYTE *src = d + px_off + (ULONG)sy * row_sz;
        ULONG *dst = argb + (ULONG)y * (ULONG)w;
        for (int32_t x = 0; x < w; x++) {
            if (bpp == 24) dst[x] = 0xFF000000U | ((ULONG)src[x*3+2] << 16) | ((ULONG)src[x*3+1] << 8) | src[x*3];
            else if (bpp == 32) dst[x] = 0xFF000000U | ((ULONG)src[x*4+2] << 16) | ((ULONG)src[x*4+1] << 8) | src[x*4];
            else {
                ULONG idx = src[x];
                dst[x] = 0xFF000000U | ((ULONG)pal[idx*4+2] << 16) | ((ULONG)pal[idx*4+1] << 8) | pal[idx*4];
            }
        }
    }
    out->pic_w = (ULONG)w; out->pic_h = (ULONG)h; out->pic_argb = argb;
    out->dt_GroupID = GID_PICTURE;
    return 0;
}

/* ==================== 3. Clean-Room RFC 1951 DEFLATE + PNG Decoder ==================== */
typedef struct bit_rdr { const UBYTE *b; ULONG len, pos, bitbuf; int bitcnt; } bit_rdr_t;
static ULONG br_bits(bit_rdr_t *r, int n) {
    while (r->bitcnt < n) {
        ULONG byte = (r->pos < r->len) ? r->b[r->pos++] : 0;
        r->bitbuf |= byte << r->bitcnt;
        r->bitcnt += 8;
    }
    ULONG v = r->bitbuf & ((1U << n) - 1U);
    r->bitbuf >>= n; r->bitcnt -= n;
    return v;
}
typedef struct huff_tbl { int cnt[16]; int sym[320]; } huff_tbl_t;
static int huff_build(huff_tbl_t *ht, const int *lens, int n) {
    int offs[16]; wb_memset(ht->cnt, 0, sizeof(ht->cnt));
    for (int i = 0; i < n; i++) if (lens[i] > 0 && lens[i] < 16) ht->cnt[lens[i]]++;
    offs[1] = 0;
    for (int i = 1; i < 15; i++) offs[i + 1] = offs[i] + ht->cnt[i];
    for (int i = 0; i < n; i++) if (lens[i] > 0 && lens[i] < 16) ht->sym[offs[lens[i]]++] = i;
    return 0;
}
static int huff_decode(bit_rdr_t *r, const huff_tbl_t *ht) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= 15; len++) {
        code |= (int)br_bits(r, 1);
        int cnt = ht->cnt[len];
        if (code - cnt < first) return ht->sym[index + (code - first)];
        index += cnt; first += cnt; first <<= 1; code <<= 1;
    }
    return -1;
}
static int inflate_zlib(const UBYTE *src, ULONG slen, UBYTE *dst, ULONG dcap, ULONG *out_len) {
    if (slen < 6) return -1;
    bit_rdr_t br = { src + 2, slen - 2, 0, 0, 0 }; /* skip 2-byte zlib header */
    static const int len_base[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
    static const int len_ext[29]  = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
    static const int dst_base[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
    static const int dst_ext[30]  = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
    static const int cl_order[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};

    ULONG op = 0;
    for (;;) {
        ULONG bfinal = br_bits(&br, 1);
        ULONG btype  = br_bits(&br, 2);
        if (btype == 0) {
            br.bitbuf = 0; br.bitcnt = 0;
            if (br.pos + 4 > br.len) return -1;
            ULONG blen = wb_le16(br.b + br.pos); br.pos += 4;
            if (br.pos + blen > br.len || op + blen > dcap) return -1;
            wb_memcpy(dst + op, br.b + br.pos, blen);
            br.pos += blen; op += blen;
        } else if (btype == 1 || btype == 2) {
            huff_tbl_t lit_t, dst_t;
            int ll[288], dl[32];
            if (btype == 1) {
                for (int i = 0; i <= 143; i++) ll[i] = 8;
                for (int i = 144; i <= 255; i++) ll[i] = 9;
                for (int i = 256; i <= 279; i++) ll[i] = 7;
                for (int i = 280; i <= 287; i++) ll[i] = 8;
                for (int i = 0; i < 32; i++) dl[i] = 5;
                huff_build(&lit_t, ll, 288);
                huff_build(&dst_t, dl, 32);
            } else {
                int hlit = (int)br_bits(&br, 5) + 257;
                int hdist = (int)br_bits(&br, 5) + 1;
                int hclen = (int)br_bits(&br, 4) + 4;
                int cl[19]; wb_memset(cl, 0, sizeof(cl));
                for (int i = 0; i < hclen; i++) cl[cl_order[i]] = (int)br_bits(&br, 3);
                huff_tbl_t clt; huff_build(&clt, cl, 19);
                int all[320]; int tot = hlit + hdist; int k = 0;
                wb_memset(all, 0, sizeof(all));
                while (k < tot) {
                    int s = huff_decode(&br, &clt);
                    if (s < 0) return -1;
                    if (s < 16) all[k++] = s;
                    else if (s == 16) {
                        int rep = (int)br_bits(&br, 2) + 3;
                        int val = k > 0 ? all[k - 1] : 0;
                        while (rep-- && k < tot) all[k++] = val;
                    } else if (s == 17) {
                        int rep = (int)br_bits(&br, 3) + 3;
                        while (rep-- && k < tot) all[k++] = 0;
                    } else {
                        int rep = (int)br_bits(&br, 7) + 11;
                        while (rep-- && k < tot) all[k++] = 0;
                    }
                }
                huff_build(&lit_t, all, hlit);
                huff_build(&dst_t, all + hlit, hdist);
            }
            for (;;) {
                int sym = huff_decode(&br, &lit_t);
                if (sym < 0) return -1;
                if (sym < 256) { if (op < dcap) dst[op++] = (UBYTE)sym; }
                else if (sym == 256) break;
                else {
                    int li = sym - 257; if (li < 0 || li >= 29) return -1;
                    ULONG mlen = (ULONG)len_base[li] + br_bits(&br, len_ext[li]);
                    int ds = huff_decode(&br, &dst_t); if (ds < 0 || ds >= 30) return -1;
                    ULONG dist = (ULONG)dst_base[ds] + br_bits(&br, dst_ext[ds]);
                    if (dist == 0 || dist > op) return -1;
                    while (mlen-- && op < dcap) { dst[op] = dst[op - dist]; op++; }
                }
            }
        } else return -1;
        if (bfinal) break;
    }
    if (out_len) *out_len = op;
    return 0;
}

static UBYTE paeth(int a, int b, int c) {
    int p = a + b - c;
    int pa = p - a; if (pa < 0) pa = -pa;
    int pb = p - b; if (pb < 0) pb = -pb;
    int pc = p - c; if (pc < 0) pc = -pc;
    if (pa <= pb && pa <= pc) return (UBYTE)a;
    if (pb <= pc) return (UBYTE)b;
    return (UBYTE)c;
}

int dt_decode_png(const UBYTE *d, ULONG len, dt_object_t *out) {
    static const UBYTE sig[8] = {137,80,78,71,13,10,26,10};
    if (!d || len < 33 || wb_memcmp(d, sig, 8) != 0) return -1;
    ULONG w = 0, h = 0; UBYTE bd = 0, ct = 0;
    const UBYTE *plte = NULL; ULONG plte_sz = 0;
    UBYTE *idat = NULL; ULONG idat_sz = 0, idat_cap = 0;
    ULONG p = 8;
    while (p + 12 <= len) {
        ULONG csz = wb_be32(d + p);
        ULONG cid = wb_be32(d + p + 4);
        p += 8;
        if (p + csz + 4 > len) break;
        if (cid == MAKE_ID('I','H','D','R') && csz >= 13) {
            w = wb_be32(d + p); h = wb_be32(d + p + 4); bd = d[p + 8]; ct = d[p + 9];
        } else if (cid == MAKE_ID('P','L','T','E')) {
            plte = d + p; plte_sz = csz;
        } else if (cid == MAKE_ID('I','D','A','T')) {
            if (idat_sz + csz > idat_cap) {
                ULONG nc = (idat_cap ? idat_cap * 2U : 4096U);
                while (nc < idat_sz + csz) nc *= 2U;
                UBYTE *nb = (UBYTE *)wb_malloc(nc);
                if (!nb) { wb_free(idat); return -1; }
                if (idat) { wb_memcpy(nb, idat, idat_sz); wb_free(idat); }
                idat = nb; idat_cap = nc;
            }
            wb_memcpy(idat + idat_sz, d + p, csz);
            idat_sz += csz;
        } else if (cid == MAKE_ID('I','E','N','D')) break;
        p += csz + 4;
    }
    if (!w || !h || w > 1024 || h > 1024 || bd != 8 || !idat) { if (idat) wb_free(idat); return -1; }
    int bpp = (ct == 6) ? 4 : ((ct == 2) ? 3 : ((ct == 4) ? 2 : 1));
    ULONG stride = w * (ULONG)bpp;
    ULONG raw_cap = (stride + 1U) * h;
    UBYTE *raw = (UBYTE *)wb_zalloc(raw_cap);
    if (!raw) { wb_free(idat); return -1; }
    ULONG got = 0;
    int rc = inflate_zlib(idat, idat_sz, raw, raw_cap, &got);
    wb_free(idat);
    if (rc != 0) { wb_free(raw); return -1; }

    /* Unfilter scanlines */
    for (ULONG y = 0; y < h; y++) {
        UBYTE *row = raw + y * (stride + 1U) + 1U;
        UBYTE ft = raw[y * (stride + 1U)];
        UBYTE *prev = (y > 0) ? (raw + (y - 1U) * (stride + 1U) + 1U) : NULL;
        for (ULONG x = 0; x < stride; x++) {
            int a = (x >= (ULONG)bpp) ? row[x - bpp] : 0;
            int b = prev ? prev[x] : 0;
            int c = (prev && x >= (ULONG)bpp) ? prev[x - bpp] : 0;
            if (ft == 1) row[x] = (UBYTE)(row[x] + a);
            else if (ft == 2) row[x] = (UBYTE)(row[x] + b);
            else if (ft == 3) row[x] = (UBYTE)(row[x] + ((a + b) >> 1));
            else if (ft == 4) row[x] = (UBYTE)(row[x] + paeth(a, b, c));
        }
    }
    ULONG *argb = (ULONG *)wb_zalloc((size_t)w * (size_t)h * 4U);
    if (!argb) { wb_free(raw); return -1; }
    for (ULONG y = 0; y < h; y++) {
        const UBYTE *row = raw + y * (stride + 1U) + 1U;
        for (ULONG x = 0; x < w; x++) {
            if (ct == 6) argb[y*w+x] = ((ULONG)row[x*4+3]<<24)|((ULONG)row[x*4]<<16)|((ULONG)row[x*4+1]<<8)|row[x*4+2];
            else if (ct == 2) argb[y*w+x] = 0xFF000000U|((ULONG)row[x*3]<<16)|((ULONG)row[x*3+1]<<8)|row[x*3+2];
            else if (ct == 3 && plte && (ULONG)row[x]*3+2 < plte_sz) {
                ULONG idx = row[x];
                argb[y*w+x] = 0xFF000000U|((ULONG)plte[idx*3]<<16)|((ULONG)plte[idx*3+1]<<8)|plte[idx*3+2];
            } else if (ct == 4) {
                ULONG v = row[x*2], a = row[x*2+1];
                argb[y*w+x] = (a<<24)|(v<<16)|(v<<8)|v;
            } else {
                ULONG v = row[x];
                argb[y*w+x] = 0xFF000000U|(v<<16)|(v<<8)|v;
            }
        }
    }
    wb_free(raw);
    out->pic_w = w; out->pic_h = h; out->pic_argb = argb;
    out->dt_GroupID = GID_PICTURE;
    return 0;
}

/* ==================== 4. Clean-Room Baseline DCT JPEG Decoder ==================== */
static const UBYTE g_jzig[64] = {
    0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,
    35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63
};
/* Cosine table scaled by 1024 for integer 8x8 IDCT */
static const int16_t g_idct_cos[8][8] = {
    { 362, 362, 362, 362, 362, 362, 362, 362 },
    { 502, 426, 284, 100,-100,-284,-426,-502 },
    { 473, 196,-196,-473,-473,-196, 196, 473 },
    { 426,-100,-502,-284, 284, 502, 100,-426 },
    { 362,-362,-362, 362, 362,-362,-362, 362 },
    { 284,-502, 100, 426,-426,-100, 502,-284 },
    { 196,-473, 473,-196,-196, 473,-473, 196 },
    { 100,-284, 426,-502, 502,-426, 284,-100 },
};
typedef struct jhuff { int minc[17], maxc[17], valptr[17]; UBYTE vals[256]; BOOL valid; } jhuff_t;
typedef struct jbit { const UBYTE *d; ULONG len, pos, buf; int cnt; } jbit_t;
static int jbit_next(jbit_t *jb) {
    if (jb->cnt == 0) {
        if (jb->pos >= jb->len) return 0;
        UBYTE b = jb->d[jb->pos++];
        if (b == 0xFF) { if (jb->pos < jb->len && jb->d[jb->pos] == 0x00) jb->pos++; }
        jb->buf = b; jb->cnt = 8;
    }
    jb->cnt--;
    return (int)((jb->buf >> jb->cnt) & 1U);
}
static int jbit_recv(jbit_t *jb, int n) {
    int v = 0; for (int i = 0; i < n; i++) v = (v << 1) | jbit_next(jb);
    return v;
}
static int jbit_extend(int v, int t) {
    return (t > 0 && v < (1 << (t - 1))) ? (v - ((1 << t) - 1)) : v;
}
static int jhuff_dec(jbit_t *jb, const jhuff_t *ht) {
    int code = 0;
    for (int l = 1; l <= 16; l++) {
        code = (code << 1) | jbit_next(jb);
        if (ht->maxc[l] >= 0 && code <= ht->maxc[l]) {
            int idx = ht->valptr[l] + (code - ht->minc[l]);
            return ht->vals[idx & 255];
        }
    }
    return 0;
}
static void jidct_8x8(const int32_t coeff[64], int16_t out[64]) {
    int32_t tmp[64];
    for (int y = 0; y < 8; y++) {
        for (int x = 0; x < 8; x++) {
            int32_t sum = 0;
            for (int u = 0; u < 8; u++) sum += coeff[y * 8 + u] * g_idct_cos[u][x];
            tmp[y * 8 + x] = (sum + 512) >> 10;
        }
    }
    for (int x = 0; x < 8; x++) {
        for (int y = 0; y < 8; y++) {
            int32_t sum = 0;
            for (int v = 0; v < 8; v++) sum += tmp[v * 8 + x] * g_idct_cos[v][y];
            int32_t val = ((sum + 512) >> 10) + 128;
            if (val < 0) val = 0;
            if (val > 255) val = 255;
            out[y * 8 + x] = (int16_t)val;
        }
    }
}
static inline UBYTE clamp_u8(int v) { return (UBYTE)(v < 0 ? 0 : (v > 255 ? 255 : v)); }

int dt_decode_jpeg(const UBYTE *d, ULONG len, dt_object_t *out) {
    if (!d || len < 4 || d[0] != 0xFF || d[1] != 0xD8) return -1;
    int32_t qt[4][64]; wb_memset(qt, 0, sizeof(qt));
    jhuff_t dht_dc[4], dht_ac[4]; wb_memset(dht_dc, 0, sizeof(dht_dc)); wb_memset(dht_ac, 0, sizeof(dht_ac));
    ULONG w = 0, h = 0; int ncomp = 0;
    struct { int id, hs, vs, qid, dc_id, ac_id, prev_dc; } comp[4];
    wb_memset(comp, 0, sizeof(comp));
    ULONG p = 2, sos_off = 0;
    while (p + 2 <= len) {
        if (d[p++] != 0xFF) continue;
        while (p < len && d[p] == 0xFF) p++;
        if (p >= len) break;
        UBYTE mk = d[p++];
        if (mk == 0xD9) break;
        if (mk == 0x00 || (mk >= 0xD0 && mk <= 0xD7)) continue;
        if (p + 2 > len) break;
        ULONG mlen = wb_be16(d + p); p += 2;
        if (mlen < 2 || p + mlen - 2 > len) break;
        const UBYTE *seg = d + p; ULONG sl = mlen - 2;
        if (mk == 0xDB) { /* DQT */
            ULONG q = 0;
            while (q + 65 <= sl) {
                int pq = seg[q] >> 4, tid = seg[q] & 3; q++;
                for (int i = 0; i < 64; i++) {
                    qt[tid][i] = pq ? (int32_t)wb_be16(seg + q) : (int32_t)seg[q];
                    q += pq ? 2 : 1;
                }
            }
        } else if (mk == 0xC0 || mk == 0xC1) { /* SOF0/SOF1 */
            if (sl < 6) return -1;
            h = wb_be16(seg + 1); w = wb_be16(seg + 3); ncomp = seg[5];
            if (ncomp > 3) ncomp = 3;
            for (int c = 0; c < ncomp && 6 + c * 3 + 3 <= (int)sl; c++) {
                comp[c].id = seg[6 + c * 3];
                comp[c].hs = seg[6 + c * 3 + 1] >> 4;
                comp[c].vs = seg[6 + c * 3 + 1] & 15;
                comp[c].qid = seg[6 + c * 3 + 2] & 3;
            }
        } else if (mk == 0xC4) { /* DHT */
            ULONG q = 0;
            while (q + 17 <= sl) {
                int tc = seg[q] >> 4, th = seg[q] & 3; q++;
                jhuff_t *ht = tc ? &dht_ac[th] : &dht_dc[th];
                int counts[17], tot = 0, code = 0, idx = 0;
                for (int l = 1; l <= 16; l++) { counts[l] = seg[q++]; tot += counts[l]; }
                for (int i = 0; i < tot && q < sl; i++) ht->vals[i] = seg[q++];
                for (int l = 1; l <= 16; l++) {
                    if (counts[l] > 0) {
                        ht->minc[l] = code;
                        ht->valptr[l] = idx;
                        code += counts[l];
                        ht->maxc[l] = code - 1;
                        idx += counts[l];
                    } else { ht->minc[l] = 0; ht->maxc[l] = -1; ht->valptr[l] = 0; }
                    code <<= 1;
                }
                ht->valid = TRUE;
            }
        } else if (mk == 0xDA) { /* SOS */
            int ns = seg[0];
            for (int s = 0; s < ns && 1 + s * 2 + 2 <= (int)sl; s++) {
                int cid = seg[1 + s * 2];
                for (int c = 0; c < ncomp; c++) {
                    if (comp[c].id == cid) {
                        comp[c].dc_id = seg[2 + s * 2] >> 4;
                        comp[c].ac_id = seg[2 + s * 2] & 3;
                    }
                }
            }
            sos_off = p + sl;
            break;
        }
        p += sl;
    }
    if (!w || !h || w > 1024 || h > 1024 || !ncomp || !sos_off) return -1;
    int max_h = 1, max_v = 1;
    for (int c = 0; c < ncomp; c++) {
        if (comp[c].hs > max_h) max_h = comp[c].hs;
        if (comp[c].vs > max_v) max_v = comp[c].vs;
    }
    int mcu_w = max_h * 8, mcu_h = max_v * 8;
    int mcus_x = ((int)w + mcu_w - 1) / mcu_w;
    int mcus_y = ((int)h + mcu_h - 1) / mcu_h;
    ULONG *argb = (ULONG *)wb_zalloc((size_t)w * (size_t)h * 4U);
    if (!argb) return -1;

    jbit_t jb = { d, len, sos_off, 0, 0 };
    int16_t yblk[4][64], cbblk[64], crblk[64];
    wb_memset(cbblk, 128, sizeof(cbblk)); wb_memset(crblk, 128, sizeof(crblk));

    for (int my = 0; my < mcus_y; my++) {
        for (int mx = 0; mx < mcus_x; mx++) {
            for (int c = 0; c < ncomp; c++) {
                int nb = comp[c].hs * comp[c].vs;
                for (int bi = 0; bi < nb; bi++) {
                    int32_t coeff[64]; wb_memset(coeff, 0, sizeof(coeff));
                    int t = jhuff_dec(&jb, &dht_dc[comp[c].dc_id]);
                    int diff = jbit_extend(jbit_recv(&jb, t & 15), t & 15);
                    comp[c].prev_dc += diff;
                    coeff[0] = comp[c].prev_dc * qt[comp[c].qid][0];
                    for (int k = 1; k < 64; ) {
                        int rs = jhuff_dec(&jb, &dht_ac[comp[c].ac_id]);
                        if (rs == 0x00) break;
                        if (rs == 0xF0) { k += 16; continue; }
                        int r = rs >> 4, s = rs & 15;
                        k += r;
                        if (k < 64) coeff[g_jzig[k]] = jbit_extend(jbit_recv(&jb, s), s) * qt[comp[c].qid][k];
                        k++;
                    }
                    int16_t pix[64];
                    jidct_8x8(coeff, pix);
                    if (c == 0 && bi < 4) wb_memcpy(yblk[bi], pix, sizeof(pix));
                    else if (c == 1) wb_memcpy(cbblk, pix, sizeof(pix));
                    else if (c == 2) wb_memcpy(crblk, pix, sizeof(pix));
                }
            }
            for (int py = 0; py < mcu_h; py++) {
                ULONG dy = (ULONG)(my * mcu_h + py); if (dy >= h) continue;
                for (int px = 0; px < mcu_w; px++) {
                    ULONG dx = (ULONG)(mx * mcu_w + px); if (dx >= w) continue;
                    int bidx = (py / 8) * comp[0].hs + (px / 8);
                    int yy = (bidx < 4) ? yblk[bidx][(py % 8) * 8 + (px % 8)] : 128;
                    if (ncomp == 1) {
                        argb[dy * w + dx] = 0xFF000000U | ((ULONG)yy << 16) | ((ULONG)yy << 8) | (ULONG)yy;
                    } else {
                        int cx = px / max_h, cy = py / max_v;
                        int cb = cbblk[cy * 8 + cx] - 128;
                        int cr = crblk[cy * 8 + cx] - 128;
                        int rr = yy + ((1436 * cr) >> 10);
                        int gg = yy - ((352 * cb + 731 * cr) >> 10);
                        int bb = yy + ((1815 * cb) >> 10);
                        argb[dy * w + dx] = 0xFF000000U | ((ULONG)clamp_u8(rr) << 16) | ((ULONG)clamp_u8(gg) << 8) | clamp_u8(bb);
                    }
                }
            }
        }
    }
    out->pic_w = w; out->pic_h = h; out->pic_argb = argb;
    out->dt_GroupID = GID_PICTURE;
    return 0;
}

/* ==================== 5. Sound Decoders (8SVX & WAV) ==================== */
int dt_decode_8svx(const UBYTE *d, ULONG len, dt_object_t *out) {
    if (!d || len < 12 || wb_be32(d) != ID_FORM || wb_be32(d + 8) != MAKE_ID('8','S','V','X')) return -1;
    ULONG p = 12, end = 8 + wb_be32(d + 4); if (end > len) end = len;
    ULONG rate = 8000; UBYTE comp = 0; const UBYTE *body = NULL; ULONG bsz = 0;
    while (p + 8 <= end) {
        ULONG cid = wb_be32(d + p), csz = wb_be32(d + p + 4); p += 8;
        if (p + csz > end) break;
        if (cid == MAKE_ID('V','H','D','R') && csz >= 16) {
            rate = wb_be16(d + p + 12); comp = d[p + 15];
        } else if (cid == MAKE_ID('B','O','D','Y')) { body = d + p; bsz = csz; }
        p += csz; if (csz & 1) p++;
    }
    if (!body || !bsz) return -1;
    out->pcm_rate = rate ? rate : 8000;
    out->pcm_bits = 8; out->pcm_ch = 1;
    if (comp == 1) {
        static const int8_t fib[16] = {-34,-21,-13,-8,-5,-3,-2,-1,0,1,2,3,5,8,13,21};
        out->pcm_len = (bsz - 2) * 2;
        out->pcm_samples = (UBYTE *)wb_malloc(out->pcm_len);
        int8_t v = (int8_t)body[1]; ULONG o = 0;
        for (ULONG i = 2; i < bsz; i++) {
            v = (int8_t)(v + fib[body[i] >> 4]); out->pcm_samples[o++] = (UBYTE)(v + 128);
            v = (int8_t)(v + fib[body[i] & 15]); out->pcm_samples[o++] = (UBYTE)(v + 128);
        }
    } else {
        out->pcm_len = bsz;
        out->pcm_samples = (UBYTE *)wb_malloc(bsz);
        for (ULONG i = 0; i < bsz; i++) out->pcm_samples[i] = (UBYTE)((int8_t)body[i] + 128);
    }
    out->dt_GroupID = GID_SOUND;
    return 0;
}

int dt_decode_wav(const UBYTE *d, ULONG len, dt_object_t *out) {
    if (!d || len < 44 || wb_memcmp(d, "RIFF", 4) != 0 || wb_memcmp(d + 8, "WAVE", 4) != 0) return -1;
    ULONG p = 12, rate = 22050; UWORD ch = 1, bits = 8;
    const UBYTE *pcm = NULL; ULONG plen = 0;
    while (p + 8 <= len) {
        ULONG csz = wb_le32(d + p + 4);
        if (wb_memcmp(d + p, "fmt ", 4) == 0 && csz >= 16 && p + 8 + csz <= len) {
            ch = wb_le16(d + p + 10); rate = wb_le32(d + p + 12); bits = wb_le16(d + p + 22);
        } else if (wb_memcmp(d + p, "data", 4) == 0) {
            pcm = d + p + 8; plen = (p + 8 + csz <= len) ? csz : (len - p - 8);
        }
        p += 8 + csz + (csz & 1);
    }
    if (!pcm || !plen) return -1;
    ULONG frame_sz = (ULONG)ch * (bits == 16 ? 2U : 1U);
    if (!frame_sz) frame_sz = 1;
    ULONG nframes = plen / frame_sz;
    out->pcm_samples = (UBYTE *)wb_malloc(nframes ? nframes : 1);
    out->pcm_len = nframes; out->pcm_rate = rate; out->pcm_bits = (UBYTE)bits; out->pcm_ch = (UBYTE)ch;
    for (ULONG i = 0; i < nframes; i++) {
        if (bits == 16) {
            int16_t s = (int16_t)wb_le16(pcm + i * frame_sz);
            out->pcm_samples[i] = (UBYTE)((s >> 8) + 128);
        } else out->pcm_samples[i] = pcm[i * frame_sz];
    }
    out->dt_GroupID = GID_SOUND;
    return 0;
}

/* ==================== 6. IFF ANIM Decoder ==================== */
int dt_decode_anim(const UBYTE *d, ULONG len, dt_object_t *out) {
    if (!d || len < 12 || wb_be32(d) != ID_FORM || wb_be32(d + 8) != MAKE_ID('A','N','I','M')) return -1;
    ULONG p = 12, end = 8 + wb_be32(d + 4); if (end > len) end = len;
    while (p + 12 <= end && out->anim_count < 16) {
        ULONG cid = wb_be32(d + p), csz = wb_be32(d + p + 4);
        if (cid == ID_FORM && wb_be32(d + p + 8) == MAKE_ID('I','L','B','M') && p + 8 + csz <= end) {
            ULONG w = 0, h = 0, *px = NULL;
            if (decode_ilbm_form(d + p + 12, csz - 4, &w, &h, &px) == 0) {
                out->anim_frames[out->anim_count].w = w;
                out->anim_frames[out->anim_count].h = h;
                out->anim_frames[out->anim_count].argb = px;
                out->anim_count++;
            }
        }
        p += 8 + csz + (csz & 1);
    }
    if (out->anim_count == 0) return -1;
    out->pic_w = out->anim_frames[0].w;
    out->pic_h = out->anim_frames[0].h;
    out->pic_argb = out->anim_frames[0].argb;
    out->dt_GroupID = GID_ANIMATION;
    return 0;
}

/* ==================== 7. PDF 1.4 Document / Graphics Decoder ==================== */
int dt_decode_pdf(const UBYTE *d, ULONG len, dt_object_t *out) {
    if (!d || len < 16 || wb_memcmp(d, "%PDF-", 5) != 0) return -1;
    prn_pdf_result_t info;
    ULONG *px = NULL;
    uint32_t pw = 0, ph = 0;
    char *txt = NULL;
    uint32_t tlen = 0;
    if (prn_pdf_decode_preview(d, len, &info, &px, &pw, &ph, &txt, &tlen) != 0) return -1;
    if (px && pw > 0 && ph > 0) {
        out->pic_w = pw;
        out->pic_h = ph;
        out->pic_argb = px;
        out->dt_GroupID = GID_PICTURE;
        if (txt) wb_free(txt);
        return 0;
    }
    if (txt) {
        out->text_buf = txt;
        out->text_len = tlen;
        out->dt_GroupID = GID_TEXT;
        return 0;
    }
    return -1;
}

/* ==================== Public DataTypes API ==================== */
struct DataType *ObtainDataTypeA(ULONG type, APTR handle, const struct TagItem *attrs) {
    (void)type; (void)attrs; datatypes_init();
    const char *nm = (const char *)handle;
    if (!nm) return NULL;
    if (ext_is(nm, ".ilbm") || ext_is(nm, ".iff")) return &g_dts[0];
    if (ext_is(nm, ".png")) return &g_dts[1];
    if (ext_is(nm, ".bmp")) return &g_dts[2];
    if (ext_is(nm, ".jpg") || ext_is(nm, ".jpeg")) return &g_dts[3];
    if (ext_is(nm, ".guide")) return &g_dts[5];
    if (ext_is(nm, ".8svx")) return &g_dts[6];
    if (ext_is(nm, ".wav")) return &g_dts[7];
    if (ext_is(nm, ".anim")) return &g_dts[8];
    if (ext_is(nm, ".pdf")) return &g_dts[9];
    return &g_dts[4];
}
void ReleaseDataType(struct DataType *dt) { (void)dt; }

dt_object_t *dt_open_memory(const char *name, const UBYTE *buf, ULONG len) {
    if (!buf || len == 0) return NULL;
    dt_object_t *o = (dt_object_t *)wb_zalloc(sizeof(dt_object_t));
    if (!o) return NULL;
    wb_strncpy(o->dt_Name, name ? name : "memory", sizeof(o->dt_Name) - 1);
    if (dt_decode_ilbm(buf, len, o) == 0) { wb_strcpy(o->dt_Type.dtn_Header.dth_BaseName, "ilbm"); return o; }
    if (dt_decode_anim(buf, len, o) == 0) { wb_strcpy(o->dt_Type.dtn_Header.dth_BaseName, "anim"); return o; }
    if (dt_decode_png(buf, len, o) == 0)  { wb_strcpy(o->dt_Type.dtn_Header.dth_BaseName, "png"); return o; }
    if (dt_decode_bmp(buf, len, o) == 0)  { wb_strcpy(o->dt_Type.dtn_Header.dth_BaseName, "bmp"); return o; }
    if (dt_decode_jpeg(buf, len, o) == 0) { wb_strcpy(o->dt_Type.dtn_Header.dth_BaseName, "jpeg"); return o; }
    if (dt_decode_8svx(buf, len, o) == 0) { wb_strcpy(o->dt_Type.dtn_Header.dth_BaseName, "8svx"); return o; }
    if (dt_decode_wav(buf, len, o) == 0)  { wb_strcpy(o->dt_Type.dtn_Header.dth_BaseName, "wav"); return o; }
    if (dt_decode_pdf(buf, len, o) == 0)  { wb_strcpy(o->dt_Type.dtn_Header.dth_BaseName, "pdf"); return o; }
    /* Fallback: Text / AmigaGuide */
    o->text_buf = (char *)wb_malloc(len + 1);
    wb_memcpy(o->text_buf, buf, len);
    o->text_buf[len] = 0; o->text_len = len;
    if (ext_is(name, ".guide") || wb_strstr(o->text_buf, "@database")) {
        o->is_amigaguide = TRUE;
        o->dt_GroupID = GID_DOCUMENT;
        wb_strcpy(o->dt_Type.dtn_Header.dth_BaseName, "amigaguide");
    } else {
        o->dt_GroupID = GID_TEXT;
        wb_strcpy(o->dt_Type.dtn_Header.dth_BaseName, "ascii");
    }
    return o;
}

dt_object_t *NewDTObjectA(const char *name, const struct TagItem *attrs) {
    (void)attrs;
    if (!name) return NULL;
    UBYTE *buf = NULL; ULONG len = 0;
    if (wb_file_read_all(name, &buf, &len) != 0) return NULL;
    dt_object_t *o = dt_open_memory(name, buf, len);
    wb_free(buf);
    return o;
}

void DisposeDTObject(dt_object_t *o) {
    if (!o) return;
    if (o->anim_count > 0) {
        for (int i = 0; i < o->anim_count; i++) if (o->anim_frames[i].argb) wb_free(o->anim_frames[i].argb);
    } else if (o->pic_argb) wb_free(o->pic_argb);
    if (o->text_buf) wb_free(o->text_buf);
    if (o->pcm_samples) wb_free(o->pcm_samples);
    wb_free(o);
}

ULONG GetDTAttrsA(dt_object_t *o, struct TagItem *attrs) {
    if (!o || !attrs) return 0;
    ULONG n = 0;
    struct TagItem *p = attrs, *ti;
    while ((ti = NextTagItem(&p)) != NULL) {
        if (ti->ti_Tag == DTA_GroupID && ti->ti_Data) { *(ULONG *)(uintptr_t)ti->ti_Data = o->dt_GroupID; n++; }
        else if (ti->ti_Tag == TDTA_Buffer && ti->ti_Data) { *(char **)(uintptr_t)ti->ti_Data = o->text_buf; n++; }
        else if (ti->ti_Tag == TDTA_BufferLen && ti->ti_Data) { *(ULONG *)(uintptr_t)ti->ti_Data = o->text_len; n++; }
        else if (ti->ti_Tag == SDTA_Sample && ti->ti_Data) { *(UBYTE **)(uintptr_t)ti->ti_Data = o->pcm_samples; n++; }
        else if (ti->ti_Tag == SDTA_SampleLength && ti->ti_Data) { *(ULONG *)(uintptr_t)ti->ti_Data = o->pcm_len; n++; }
        else if (ti->ti_Tag == SDTA_SamplesPerSec && ti->ti_Data) { *(ULONG *)(uintptr_t)ti->ti_Data = o->pcm_rate; n++; }
    }
    return n;
}

void dt_play_sound(const dt_object_t *dto) {
#ifdef PFS3_FREESTANDING
    if (!dto || !dto->pcm_samples || !dto->pcm_len) return;
    pv_w32(KPV_AUD_BASE + 0x04, dto->pcm_rate ? dto->pcm_rate : 11025);
    pv_w32(KPV_AUD_BASE + 0x08, (1U << 8) | 8U); /* 1 ch, 8-bit */
    pv_w32(KPV_AUD_BASE + 0x00, 1); /* open */
    pv_w32(KPV_AUD_BASE + 0x0C, k68_pv_buf_to_pa(dto->pcm_samples));
    pv_w32(KPV_AUD_BASE + 0x10, dto->pcm_len);
    pv_w32(KPV_AUD_BASE + 0x00, 2); /* write_pcm */
    pv_w32(KPV_AUD_BASE + 0x00, 3); /* close */
#else
    (void)dto;
#endif
}

void dt_stop_sound(void) {
#ifdef PFS3_FREESTANDING
    pv_w32(KPV_AUD_BASE + 0x00, 4); /* stop / abort active DMA immediately */
#endif
}

int wb_inflate_zlib(const UBYTE *src, ULONG slen, UBYTE *dst, ULONG dcap, ULONG *out_len) {
    return inflate_zlib(src, slen, dst, dcap, out_len);
}
