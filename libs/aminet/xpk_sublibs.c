/* Clean-room XPK sub-libraries: xpkNONE.library, xpkSQSH.library, xpkNUKE.library
 * Compiled 3 times with -DXPK_SUB_NONE, -DXPK_SUB_SQSH, or -DXPK_SUB_NUKE.
 * LVOs: -30 XpksPackerInfo, -36 XpksPackChunk, -42 XpksPackFree, -48 XpksPackReset, -54 XpksUnpackChunk, -60 XpksUnpackFree.
 */
#include "aminet_lib_common.h"

#if defined(XPK_SUB_SQSH)
#define SUB_NAME "xpkSQSH.library"
#define SUB_ID   "xpkSQSH 1.12 (Clean-Room LZ77)"
#define SUB_TAG  "SQSH"
#define SUB_VER  1
#define SUB_PFX  xsqsh
#elif defined(XPK_SUB_NUKE)
#define SUB_NAME "xpkNUKE.library"
#define SUB_ID   "xpkNUKE 1.1 (Clean-Room RLE+LZ)"
#define SUB_TAG  "NUKE"
#define SUB_VER  1
#define SUB_PFX  xnuke
#else
#define SUB_NAME "xpkNONE.library"
#define SUB_ID   "xpkNONE 1.0 (Clean-Room Store)"
#define SUB_TAG  "NONE"
#define SUB_VER  1
#define SUB_PFX  xnone
#endif

typedef struct {
    ULONG xpi_Pad;
    STRPTR xpi_Name;
    STRPTR xpi_LongName;
    STRPTR xpi_Description;
    ULONG xpi_ID;
    ULONG xpi_Flags;
    ULONG xpi_MaxChunk;
    ULONG xpi_DefChunk;
    UWORD xpi_PackMode;
    UWORD xpi_Pad2;
} xpk_packer_info_t;

typedef struct {
    APTR  xpar_InBuf;
    LONG  xpar_InLen;
    APTR  xpar_OutBuf;
    LONG  xpar_OutBufLen;
    LONG  xpar_OutLen;
    ULONG xpar_Flags;
    LONG  xpar_Mode;
    APTR  xpar_Sub[4];
} xpk_sub_params_t;

static xpk_packer_info_t g_info;

struct Library *xpksub_init(struct Library *lib, APTR seg, struct Library *sysbase) {
    (void)seg;
    g_sysbase = sysbase;
    g_info.xpi_Name = (STRPTR)SUB_TAG;
    g_info.xpi_LongName = (STRPTR)SUB_NAME;
    g_info.xpi_Description = (STRPTR)SUB_ID;
    g_info.xpi_ID = am_rd32be((const UBYTE *)SUB_TAG);
    g_info.xpi_Flags = 0x03U; /* packs & unpacks */
    g_info.xpi_MaxChunk = 65536U;
    g_info.xpi_DefChunk = 16384U;
    g_info.xpi_PackMode = 100U;
    return lib;
}

APTR c_sub_info(void) { return &g_info; }

LONG c_sub_pack(xpk_sub_params_t *p) {
    if (!p || !p->xpar_InBuf || !p->xpar_OutBuf || p->xpar_InLen < 0) return -1;
    const UBYTE *src = (const UBYTE *)p->xpar_InBuf;
    UBYTE *dst = (UBYTE *)p->xpar_OutBuf;
    LONG in_len = p->xpar_InLen;
    LONG out_max = p->xpar_OutBufLen;

#if defined(XPK_SUB_SQSH)
    /* Compact byte-oriented LZ77: [0x00..0x7F] len-1 literals, [0x80..0xFF] match len=(b&0x7F)+3, 16-bit dist */
    LONG si = 0, di = 0;
    while (si < in_len) {
        LONG best_len = 0, best_dist = 0;
        LONG wstart = (si > 4096) ? (si - 4096) : 0;
        for (LONG j = si - 1; j >= wstart; j--) {
            LONG l = 0;
            while (si + l < in_len && l < 130 && src[j + l] == src[si + l]) l++;
            if (l >= 4 && l > best_len) { best_len = l; best_dist = si - j; if (l == 130) break; }
        }
        if (best_len >= 4) {
            if (di + 3 > out_max) return -2;
            dst[di++] = (UBYTE)(0x80U | (ULONG)(best_len - 3));
            dst[di++] = (UBYTE)((best_dist >> 8) & 0xFF);
            dst[di++] = (UBYTE)(best_dist & 0xFF);
            si += best_len;
        } else {
            LONG lstart = si;
            while (si < in_len && (si - lstart) < 127) {
                if (si + 4 <= in_len && src[si] == src[si+1] && src[si] == src[si+2] && src[si] == src[si+3]) break;
                si++;
            }
            if (si == lstart) si++;
            LONG lit = si - lstart;
            if (di + 1 + lit > out_max) return -2;
            dst[di++] = (UBYTE)(lit - 1);
            memcpy(dst + di, src + lstart, (unsigned long)lit);
            di += lit;
        }
    }
    p->xpar_OutLen = di;
    return 0;
#elif defined(XPK_SUB_NUKE)
    /* PackBits-style RLE: [0..127] literal count-1, [128..255] repeat (257-b) times next byte */
    LONG si = 0, di = 0;
    while (si < in_len) {
        LONG run = 1;
        while (si + run < in_len && run < 128 && src[si + run] == src[si]) run++;
        if (run >= 3) {
            if (di + 2 > out_max) return -2;
            dst[di++] = (UBYTE)(257 - run);
            dst[di++] = src[si];
            si += run;
        } else {
            LONG lstart = si;
            while (si < in_len && (si - lstart) < 128) {
                if (si + 2 < in_len && src[si] == src[si+1] && src[si] == src[si+2]) break;
                si++;
            }
            if (si == lstart) si++;
            LONG lit = si - lstart;
            if (di + 1 + lit > out_max) return -2;
            dst[di++] = (UBYTE)(lit - 1);
            memcpy(dst + di, src + lstart, (unsigned long)lit);
            di += lit;
        }
    }
    p->xpar_OutLen = di;
    return 0;
#else
    if (in_len > out_max) return -2;
    memcpy(dst, src, (unsigned long)in_len);
    p->xpar_OutLen = in_len;
    return 0;
#endif
}

LONG c_sub_unpack(xpk_sub_params_t *p) {
    if (!p || !p->xpar_InBuf || !p->xpar_OutBuf || p->xpar_InLen < 0) return -1;
    const UBYTE *src = (const UBYTE *)p->xpar_InBuf;
    UBYTE *dst = (UBYTE *)p->xpar_OutBuf;
    LONG in_len = p->xpar_InLen;
    LONG out_max = p->xpar_OutBufLen;

#if defined(XPK_SUB_SQSH)
    LONG si = 0, di = 0;
    while (si < in_len) {
        UBYTE tag = src[si++];
        if (tag & 0x80U) {
            LONG mlen = (LONG)(tag & 0x7FU) + 3;
            if (si + 2 > in_len) return -3;
            LONG dist = ((LONG)src[si] << 8) | (LONG)src[si + 1];
            si += 2;
            if (dist <= 0 || dist > di || di + mlen > out_max) return -3;
            for (LONG k = 0; k < mlen; k++) dst[di + k] = dst[di - dist + k];
            di += mlen;
        } else {
            LONG lit = (LONG)tag + 1;
            if (si + lit > in_len || di + lit > out_max) return -3;
            memcpy(dst + di, src + si, (unsigned long)lit);
            si += lit; di += lit;
        }
    }
    p->xpar_OutLen = di;
    return 0;
#elif defined(XPK_SUB_NUKE)
    LONG si = 0, di = 0;
    while (si < in_len) {
        UBYTE tag = src[si++];
        if (tag >= 128U) {
            LONG run = 257 - (LONG)tag;
            if (si >= in_len || di + run > out_max) return -3;
            UBYTE v = src[si++];
            memset(dst + di, v, (unsigned long)run);
            di += run;
        } else {
            LONG lit = (LONG)tag + 1;
            if (si + lit > in_len || di + lit > out_max) return -3;
            memcpy(dst + di, src + si, (unsigned long)lit);
            si += lit; di += lit;
        }
    }
    p->xpar_OutLen = di;
    return 0;
#else
    if (in_len > out_max) return -3;
    memcpy(dst, src, (unsigned long)in_len);
    p->xpar_OutLen = in_len;
    return 0;
#endif
}

void c_sub_noop(APTR p) { (void)p; }

#if defined(XPK_SUB_SQSH)
AMINET_LIB_BASE_STUBS(xsqsh, xpksub_init)
#elif defined(XPK_SUB_NUKE)
AMINET_LIB_BASE_STUBS(xnuke, xpksub_init)
#else
AMINET_LIB_BASE_STUBS(xnone, xpksub_init)
#endif
LVO_FN0(_xs_info,   c_sub_info)
LVO_FN1(_xs_pack,   c_sub_pack,   "%a0")
LVO_FN1(_xs_pfree,  c_sub_noop,   "%a0")
LVO_FN1(_xs_preset, c_sub_noop,   "%a0")
LVO_FN1(_xs_unpack, c_sub_unpack, "%a0")
LVO_FN1(_xs_ufree,  c_sub_noop,   "%a0")

#define PASTE2(a, b) a##b
#define PASTE(a, b) PASTE2(a, b)
static const ULONG g_xpksub_functable[] __attribute__((used, section(".text.romtag"))) = {
    (ULONG)PASTE(PASTE(_, SUB_PFX), _open_entry),
    (ULONG)PASTE(PASTE(_, SUB_PFX), _close_entry),
    (ULONG)PASTE(PASTE(_, SUB_PFX), _expunge_entry),
    (ULONG)PASTE(PASTE(_, SUB_PFX), _extfunc_entry),
    (ULONG)_xs_info,   /* -30 */
    (ULONG)_xs_pack,   /* -36 */
    (ULONG)_xs_pfree,  /* -42 */
    (ULONG)_xs_preset, /* -48 */
    (ULONG)_xs_unpack, /* -54 */
    (ULONG)_xs_ufree,  /* -60 */
    0xFFFFFFFFUL
};
static const char g_xs_name[] __attribute__((section(".rodata"))) = SUB_NAME;
static const char g_xs_id[]   __attribute__((section(".rodata"))) = SUB_ID;
static const ULONG g_xs_autoinit[4] __attribute__((used, section(".text.romtag"))) = {
    sizeof(struct Library),
    (ULONG)g_xpksub_functable,
    0UL,
    (ULONG)PASTE(PASTE(_, SUB_PFX), _init_entry)
};
static const struct Resident g_xs_romtag __attribute__((used, section(".text.romtag"))) = {
    RTC_MATCHWORD,
    (struct Resident *)&g_xs_romtag,
    (APTR)(&g_xs_romtag + 1),
    RTF_AUTOINIT,
    SUB_VER,
    NT_LIBRARY,
    0,
    (STRPTR)g_xs_name,
    (STRPTR)g_xs_id,
    (APTR)g_xs_autoinit
};
