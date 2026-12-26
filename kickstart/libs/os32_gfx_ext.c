/* Clean-room AmigaOS 3.1/3.2 graphics.library extended LVOs (74 functions)
 * Host-safe C11: zero VLAs, zero __attribute__, zero <math.h>.
 * Links into .extrom (m68k) and test_workbench_subsystems (host).
 */
#include "wb_port.h"
#include "graphics/gfx.h"
#include "graphics/rastport.h"
#include "graphics/view.h"
#include "graphics/text.h"
#include "utility/tagitem.h"

/* External graphics_layers.c helpers */
extern LONG ReadPixel(struct RastPort *rp, LONG x, LONG y);
extern LONG WritePixel(struct RastPort *rp, LONG x, LONG y);
extern void SetAPen(struct RastPort *rp, ULONG pen);
extern void SetBPen(struct RastPort *rp, ULONG pen);
extern void SetDrMd(struct RastPort *rp, ULONG drmd);
extern void RectFill(struct RastPort *rp, LONG x0, LONG y0, LONG x1, LONG y1);
extern void ScrollRaster(struct RastPort *rp, LONG dx, LONG dy, LONG xMin, LONG yMin, LONG xMax, LONG yMax);
extern void Move(struct RastPort *rp, LONG x, LONG y);
extern void Draw(struct RastPort *rp, LONG x, LONG y);
extern void DrawEllipse(struct RastPort *rp, LONG xCenter, LONG yCenter, LONG a, LONG b);
extern void BltBitMapRastPort(const struct BitMap *srcBM, LONG xSrc, LONG ySrc,
                              struct RastPort *destRP, LONG xDest, LONG yDest,
                              LONG xSize, LONG ySize, ULONG minterm);
extern void SetRGB32(struct ViewPort *vp, ULONG n, ULONG r, ULONG g, ULONG b);
extern void LockLayerRom(struct Layer *l);
extern void UnlockLayerRom(struct Layer *l);

/* ==================== RPTAG constants (NDK graphics/rpattr.h) ==================== */
#define OS32_RPTAG_Font            0x80000000U
#define OS32_RPTAG_APen            0x80000001U
#define OS32_RPTAG_BPen            0x80000002U
#define OS32_RPTAG_DrMd            0x80000003U
#define OS32_RPTAG_OutLinePen      0x80000004U
#define OS32_RPTAG_WriteMask       0x80000005U
#define OS32_RPTAG_MaxPen          0x80000006U
#define OS32_RPTAG_DrawBounds      0x80000007U

/* ==================== GfxNew / GfxAssociate / GfxLookUp / GfxFree ==================== */
#define GFX_ASSOC_MAX 64
typedef struct gfx_ext_node {
    struct Node ln;
    ULONG       type;
    APTR        assoc;
    ULONG       magic;
} gfx_ext_node_t;

static struct {
    APTR assoc;
    APTR node;
} g_gfx_assoc[GFX_ASSOC_MAX];

APTR GfxNew(ULONG gfxNodeType) {
    gfx_ext_node_t *n = (gfx_ext_node_t *)wb_zalloc(sizeof(gfx_ext_node_t));
    if (!n) return NULL;
    n->type = gfxNodeType;
    n->magic = 0x4746584EU; /* 'GFXN' */
    return n;
}

void GfxFree(APTR gfxNodePtr) {
    if (!gfxNodePtr) return;
    for (int i = 0; i < GFX_ASSOC_MAX; i++) {
        if (g_gfx_assoc[i].node == gfxNodePtr) {
            g_gfx_assoc[i].assoc = NULL;
            g_gfx_assoc[i].node = NULL;
        }
    }
    wb_free(gfxNodePtr);
}

void GfxAssociate(APTR associateNode, APTR gfxNodePtr) {
    if (!associateNode || !gfxNodePtr) return;
    for (int i = 0; i < GFX_ASSOC_MAX; i++) {
        if (g_gfx_assoc[i].assoc == associateNode) {
            g_gfx_assoc[i].node = gfxNodePtr;
            return;
        }
    }
    for (int i = 0; i < GFX_ASSOC_MAX; i++) {
        if (!g_gfx_assoc[i].assoc) {
            g_gfx_assoc[i].assoc = associateNode;
            g_gfx_assoc[i].node = gfxNodePtr;
            return;
        }
    }
}

APTR GfxLookUp(APTR associateNode) {
    if (!associateNode) return NULL;
    for (int i = 0; i < GFX_ASSOC_MAX; i++) {
        if (g_gfx_assoc[i].assoc == associateNode) return g_gfx_assoc[i].node;
    }
    return NULL;
}

/* ==================== Color / Pen / RastPort Attributes ==================== */
void SetOutlinePen(struct RastPort *rp, ULONG pen) {
    if (rp) rp->AOlPen = (UBYTE)pen;
}

void SetWriteMask(struct RastPort *rp, ULONG msk) {
    if (rp) rp->Mask = (UBYTE)msk;
}

void SetMaxPen(struct RastPort *rp, ULONG maxpen) {
    if (rp) rp->Mask = (UBYTE)(maxpen ? maxpen : 0xFFU);
}

void SetRGB32CM(struct ColorMap *cm, ULONG n, ULONG r, ULONG g, ULONG b) {
    if (!cm || !cm->ColorTable || n >= (ULONG)cm->Count) return;
    ULONG rr = (r >> 24) & 0xFFU;
    ULONG gg = (g >> 24) & 0xFFU;
    ULONG bb = (b >> 24) & 0xFFU;
    cm->ColorTable[n] = 0xFF000000U | (rr << 16) | (gg << 8) | bb;
}

/* FindColor (-1008, a3/d1/d2/d3/d4): nearest Euclidean RGB pen in ColorMap */
LONG FindColor(const struct ColorMap *cm, ULONG r, ULONG g, ULONG b, LONG maxcolor) {
    if (!cm || !cm->ColorTable || cm->Count == 0) return -1;
    LONG limit = (maxcolor < 0 || maxcolor >= (LONG)cm->Count) ? (LONG)cm->Count - 1 : maxcolor;
    LONG tr = (LONG)((r >> 24) & 0xFFU);
    LONG tg = (LONG)((g >> 24) & 0xFFU);
    LONG tb = (LONG)((b >> 24) & 0xFFU);
    LONG best_idx = 0;
    ULONG best_dist = 0xFFFFFFFFU;
    for (LONG i = 0; i <= limit; i++) {
        ULONG c = cm->ColorTable[i];
        LONG dr = (LONG)((c >> 16) & 0xFFU) - tr;
        LONG dg = (LONG)((c >> 8) & 0xFFU) - tg;
        LONG db = (LONG)(c & 0xFFU) - tb;
        ULONG dist = (ULONG)(dr * dr + dg * dg + db * db);
        if (dist < best_dist) {
            best_dist = dist;
            best_idx = i;
            if (dist == 0) break;
        }
    }
    return best_idx;
}

void SetRPAttrsA(struct RastPort *rp, const struct TagItem *tags) {
    if (!rp || !tags) return;
    struct TagItem *p = (struct TagItem *)tags;
    struct TagItem *ti;
    while ((ti = NextTagItem(&p)) != NULL) {
        switch (ti->ti_Tag) {
            case OS32_RPTAG_Font:       rp->Font = (struct TextFont *)(uintptr_t)ti->ti_Data; break;
            case OS32_RPTAG_APen:       SetAPen(rp, (ULONG)ti->ti_Data); break;
            case OS32_RPTAG_BPen:       SetBPen(rp, (ULONG)ti->ti_Data); break;
            case OS32_RPTAG_DrMd:       SetDrMd(rp, (ULONG)ti->ti_Data); break;
            case OS32_RPTAG_OutLinePen: rp->AOlPen = (UBYTE)ti->ti_Data; break;
            case OS32_RPTAG_WriteMask:  rp->Mask = (UBYTE)ti->ti_Data; break;
            case OS32_RPTAG_MaxPen:     rp->Mask = (UBYTE)(ti->ti_Data ? ti->ti_Data : 0xFFU); break;
            default: break;
        }
    }
}

void GetRPAttrsA(const struct RastPort *rp, const struct TagItem *tags) {
    if (!rp || !tags) return;
    struct TagItem *p = (struct TagItem *)tags;
    struct TagItem *ti;
    while ((ti = NextTagItem(&p)) != NULL) {
        if (!ti->ti_Data) continue;
        ULONG *out = (ULONG *)(uintptr_t)ti->ti_Data;
        switch (ti->ti_Tag) {
            case OS32_RPTAG_Font:       *(IPTR *)(uintptr_t)ti->ti_Data = (IPTR)(uintptr_t)rp->Font; break;
            case OS32_RPTAG_APen:       *out = (ULONG)rp->FgPen; break;
            case OS32_RPTAG_BPen:       *out = (ULONG)rp->BgPen; break;
            case OS32_RPTAG_DrMd:       *out = (ULONG)rp->DrawMode; break;
            case OS32_RPTAG_OutLinePen: *out = (ULONG)rp->AOlPen; break;
            case OS32_RPTAG_WriteMask:  *out = (ULONG)rp->Mask; break;
            case OS32_RPTAG_MaxPen:     *out = (ULONG)rp->Mask; break;
            case OS32_RPTAG_DrawBounds: {
                struct Rectangle *r = (struct Rectangle *)(uintptr_t)ti->ti_Data;
                r->MinX = 0; r->MinY = 0;
                r->MaxX = rp->BitMap ? (WORD)(rp->BitMap->bm_Width - 1) : 0;
                r->MaxY = rp->BitMap ? (WORD)(rp->BitMap->bm_Height - 1) : 0;
                break;
            }
            default: break;
        }
    }
}

/* ==================== Scaling & Font Matching ==================== */
UWORD ScalerDiv(UWORD factor, UWORD numerator, UWORD denominator) {
    if (denominator == 0) return 0;
    ULONG num = (ULONG)factor * (ULONG)numerator;
    return (UWORD)(num / (ULONG)denominator);
}

/* NDK struct BitScaleArgs layout (big-endian on m68k, native struct on host) */
struct os32_bsa {
    UWORD bsa_SrcX, bsa_SrcY;
    UWORD bsa_SrcWidth, bsa_SrcHeight;
    UWORD bsa_XSrcFactor, bsa_YSrcFactor;
    UWORD bsa_DestX, bsa_DestY;
    UWORD bsa_DestWidth, bsa_DestHeight;
    UWORD bsa_XDestFactor, bsa_YDestFactor;
    struct BitMap *bsa_SrcBitMap;
    struct BitMap *bsa_DestBitMap;
    ULONG bsa_Flags;
    UWORD bsa_XDDA, bsa_YDDA;
    LONG  bsa_Reserved1, bsa_Reserved2;
};

void BitMapScale(APTR bitScaleArgs) {
    struct os32_bsa *bsa = (struct os32_bsa *)bitScaleArgs;
    if (!bsa || !bsa->bsa_SrcBitMap || !bsa->bsa_DestBitMap) return;
    struct BitMap *sbm = bsa->bsa_SrcBitMap;
    struct BitMap *dbm = bsa->bsa_DestBitMap;
    UWORD dw = bsa->bsa_DestWidth ? bsa->bsa_DestWidth
             : ScalerDiv(bsa->bsa_SrcWidth, bsa->bsa_XDestFactor, bsa->bsa_XSrcFactor);
    UWORD dh = bsa->bsa_DestHeight ? bsa->bsa_DestHeight
             : ScalerDiv(bsa->bsa_SrcHeight, bsa->bsa_YDestFactor, bsa->bsa_YSrcFactor);
    bsa->bsa_DestWidth = dw;
    bsa->bsa_DestHeight = dh;
    if (dw == 0 || dh == 0 || bsa->bsa_SrcWidth == 0 || bsa->bsa_SrcHeight == 0) return;
    if (!sbm->bm_ARGB || !dbm->bm_ARGB) return;
    for (UWORD y = 0; y < dh; y++) {
        UWORD sy = (UWORD)(bsa->bsa_SrcY + ((ULONG)y * bsa->bsa_SrcHeight) / dh);
        UWORD dy = (UWORD)(bsa->bsa_DestY + y);
        if (sy >= sbm->bm_Height || dy >= dbm->bm_Height) continue;
        for (UWORD x = 0; x < dw; x++) {
            UWORD sx = (UWORD)(bsa->bsa_SrcX + ((ULONG)x * bsa->bsa_SrcWidth) / dw);
            UWORD dx = (UWORD)(bsa->bsa_DestX + x);
            if (sx >= sbm->bm_Width || dx >= dbm->bm_Width) continue;
            dbm->bm_ARGB[(ULONG)dy * dbm->bm_Width + dx] =
                sbm->bm_ARGB[(ULONG)sy * sbm->bm_Width + sx];
        }
    }
}

WORD WeighTAMatch(const struct TextAttr *req, const struct TextAttr *target, const struct TagItem *tags) {
    (void)tags;
    if (!req || !target) return 0;
    WORD score = 1000;
    if (req->ta_YSize != target->ta_YSize) {
        WORD diff = (WORD)(req->ta_YSize - target->ta_YSize);
        if (diff < 0) diff = (WORD)-diff;
        score -= (WORD)(diff * 20);
    }
    if ((req->ta_Style & 0x07U) != (target->ta_Style & 0x07U)) score -= 50;
    if (score < 0) score = 0;
    return score;
}

void AskFont(struct RastPort *rp, struct TextAttr *ta) {
    if (!rp || !ta) return;
    wb_memset(ta, 0, sizeof(*ta));
    if (rp->Font) {
        ta->ta_Name  = rp->Font->tf_Message.mn_Node.ln_Name;
        ta->ta_YSize = rp->Font->tf_YSize;
        ta->ta_Style = rp->Font->tf_Style;
        ta->ta_Flags = rp->Font->tf_Flags;
    } else {
        ta->ta_Name  = (STRPTR)"topaz.font";
        ta->ta_YSize = rp->TxHeight ? rp->TxHeight : 8;
    }
}

/* ==================== Drawing, Flood, Scroll & Regions ==================== */
void AreaEllipse(struct RastPort *rp, LONG xCenter, LONG yCenter, LONG a, LONG b) {
    DrawEllipse(rp, xCenter, yCenter, a, b);
}

/* Bounded iterative scanline flood-fill (zero recursion, zero VLAs) */
void Flood(struct RastPort *rp, ULONG mode, LONG x, LONG y) {
    if (!rp || !rp->BitMap) return;
    LONG w = (LONG)rp->BitMap->bm_Width;
    LONG h = (LONG)rp->BitMap->bm_Height;
    if (x < 0 || y < 0 || x >= w || y >= h) return;
    LONG target_pen = ReadPixel(rp, x, y);
    LONG fill_pen = (LONG)rp->FgPen;
    LONG outline_pen = (LONG)rp->AOlPen;
    if (mode == 0 && target_pen == outline_pen) return;
    if (mode != 0 && target_pen == fill_pen) return;

    enum { STACK_MAX = 2048 };
    WORD *sx = (WORD *)wb_malloc(STACK_MAX * sizeof(WORD));
    WORD *sy = (WORD *)wb_malloc(STACK_MAX * sizeof(WORD));
    if (!sx || !sy) { wb_free(sx); wb_free(sy); return; }

    int sp = 0;
    sx[sp] = (WORD)x; sy[sp] = (WORD)y; sp++;
    int guard = 0;
    while (sp > 0 && guard < 131072) {
        guard++;
        sp--;
        LONG cx = sx[sp], cy = sy[sp];
        if (cx < 0 || cy < 0 || cx >= w || cy >= h) continue;
        LONG p = ReadPixel(rp, cx, cy);
        if (mode == 0 ? (p == outline_pen || p == fill_pen) : (p != target_pen)) continue;
        WritePixel(rp, cx, cy);
        if (sp + 4 < STACK_MAX) {
            if (cx + 1 < w) { sx[sp] = (WORD)(cx + 1); sy[sp] = (WORD)cy; sp++; }
            if (cx - 1 >= 0){ sx[sp] = (WORD)(cx - 1); sy[sp] = (WORD)cy; sp++; }
            if (cy + 1 < h) { sx[sp] = (WORD)cx; sy[sp] = (WORD)(cy + 1); sp++; }
            if (cy - 1 >= 0){ sx[sp] = (WORD)cx; sy[sp] = (WORD)(cy - 1); sp++; }
        }
    }
    wb_free(sx);
    wb_free(sy);
}

void ScrollRasterBF(struct RastPort *rp, LONG dx, LONG dy, LONG xMin, LONG yMin, LONG xMax, LONG yMax) {
    if (!rp) return;
    UBYTE old_fg = rp->FgPen;
    ScrollRaster(rp, dx, dy, xMin, yMin, xMax, yMax);
    SetAPen(rp, rp->BgPen);
    if (dx > 0) RectFill(rp, xMax - dx + 1, yMin, xMax, yMax);
    else if (dx < 0) RectFill(rp, xMin, yMin, xMin - dx - 1, yMax);
    if (dy > 0) RectFill(rp, xMin, yMax - dy + 1, xMax, yMax);
    else if (dy < 0) RectFill(rp, xMin, yMin, xMax, yMin - dy - 1);
    SetAPen(rp, old_fg);
}

void BltMaskBitMapRastPort(const struct BitMap *srcBM, LONG xSrc, LONG ySrc,
                          struct RastPort *destRP, LONG xDest, LONG yDest,
                          LONG xSize, LONG ySize, ULONG minterm, CONST_APTR bltMask) {
    gfx_flush_hw_blitter();
    if (!srcBM || !destRP || !destRP->BitMap || xSize <= 0 || ySize <= 0) return;
    if (!bltMask) {
        BltBitMapRastPort(srcBM, xSrc, ySrc, destRP, xDest, yDest, xSize, ySize, minterm);
        return;
    }
    BOOL is_rtg = ((srcBM->Flags & BMF_RTG_ARGB32) && srcBM->bm_ARGB) ? TRUE : FALSE;
    LONG src_w = is_rtg ? (LONG)srcBM->bm_Width : (LONG)srcBM->BytesPerRow * 8;
    LONG src_h = is_rtg ? (LONG)srcBM->bm_Height : (LONG)srcBM->Rows;
    LONG bpr = (LONG)(srcBM->BytesPerRow ? srcBM->BytesPerRow : (((src_w + 15) / 16) * 2));
    ULONG depth = (srcBM->Depth > 8) ? 8U : (ULONG)srcBM->Depth;
    const UBYTE *mask = (const UBYTE *)bltMask;
    UBYTE old_fg = destRP->FgPen;
    BOOL old_use_argb = destRP->UseFgARGB;
    ULONG old_fg_argb = destRP->FgARGB;
    UBYTE old_dm = destRP->DrawMode;
    destRP->DrawMode = JAM1;
    for (LONG y = 0; y < ySize; y++) {
        LONG sy = ySrc + y;
        if (sy < 0 || sy >= src_h) continue;
        const UBYTE *mrow = mask + (ULONG)sy * (ULONG)bpr;
        for (LONG x = 0; x < xSize; x++) {
            LONG sx = xSrc + x;
            if (sx < 0 || sx >= src_w) continue;
            if ((mrow[sx >> 3] & (0x80U >> (sx & 7))) != 0) {
                if (is_rtg) {
                    ULONG argb = srcBM->bm_ARGB[(ULONG)sy * srcBM->bm_Stride + (ULONG)sx];
                    gfx_set_fg_argb(destRP, argb);
                    WritePixel(destRP, xDest + x, yDest + y);
                } else {
                    ULONG pen = 0;
                    ULONG boff = (ULONG)sy * (ULONG)srcBM->BytesPerRow + (ULONG)(sx >> 3);
                    UBYTE bmsk = (UBYTE)(0x80U >> (sx & 7));
                    for (ULONG p = 0; p < depth; p++) {
                        const UBYTE *pl = srcBM->Planes[p];
                        if (pl == (const UBYTE *)(uintptr_t)0xFFFFFFFFUL) pen |= (1UL << p);
                        else if (pl && (pl[boff] & bmsk)) pen |= (1UL << p);
                    }
                    SetAPen(destRP, pen);
                    WritePixel(destRP, xDest + x, yDest + y);
                }
            }
        }
    }
    destRP->FgPen = old_fg;
    destRP->UseFgARGB = old_use_argb;
    destRP->FgARGB = old_fg_argb;
    destRP->DrawMode = old_dm;
    if ((destRP->BitMap->Flags & BMF_RTG_ARGB32) && destRP->BitMap->bm_ARGB) {
        gfx_invalidate_rect(xDest + destRP->OriginX, yDest + destRP->OriginY, xSize, ySize);
    }
}

BOOL AttemptLockLayerRom(struct Layer *layer) {
    if (!layer) return FALSE;
    LockLayerRom(layer);
    return TRUE;
}

static BOOL rect_intersects(const struct Rectangle *a, const struct Rectangle *b) {
    return (a->MinX <= b->MaxX && a->MaxX >= b->MinX &&
            a->MinY <= b->MaxY && a->MaxY >= b->MinY);
}

static void reg_recompute_bounds(struct Region *r) {
    if (!r) return;
    struct RegionRectangle *rr = r->RegionRectangle;
    if (!rr) {
        r->bounds.MinX = r->bounds.MinY = 0;
        r->bounds.MaxX = r->bounds.MaxY = -1;
        return;
    }
    r->bounds = rr->bounds;
    for (rr = rr->Next; rr; rr = rr->Next) {
        if (rr->bounds.MinX < r->bounds.MinX) r->bounds.MinX = rr->bounds.MinX;
        if (rr->bounds.MinY < r->bounds.MinY) r->bounds.MinY = rr->bounds.MinY;
        if (rr->bounds.MaxX > r->bounds.MaxX) r->bounds.MaxX = rr->bounds.MaxX;
        if (rr->bounds.MaxY > r->bounds.MaxY) r->bounds.MaxY = rr->bounds.MaxY;
    }
}

BOOL XorRectRegion(struct Region *region, const struct Rectangle *rect) {
    if (!region || !rect) return FALSE;
    /* Clean-room: if rect already equals an entry, remove it; otherwise add it */
    struct RegionRectangle **pp = &region->RegionRectangle;
    while (*pp) {
        if ((*pp)->bounds.MinX == rect->MinX && (*pp)->bounds.MinY == rect->MinY &&
            (*pp)->bounds.MaxX == rect->MaxX && (*pp)->bounds.MaxY == rect->MaxY) {
            struct RegionRectangle *rm = *pp;
            *pp = rm->Next;
            wb_free(rm);
            reg_recompute_bounds(region);
            return TRUE;
        }
        pp = &(*pp)->Next;
    }
    return OrRectRegion(region, rect);
}

BOOL OrRegionRegion(const struct Region *srcRegion, struct Region *destRegion) {
    if (!srcRegion || !destRegion) return FALSE;
    for (struct RegionRectangle *rr = srcRegion->RegionRectangle; rr; rr = rr->Next) {
        if (!OrRectRegion(destRegion, &rr->bounds)) return FALSE;
    }
    return TRUE;
}

BOOL XorRegionRegion(const struct Region *srcRegion, struct Region *destRegion) {
    if (!srcRegion || !destRegion) return FALSE;
    for (struct RegionRectangle *rr = srcRegion->RegionRectangle; rr; rr = rr->Next) {
        if (!XorRectRegion(destRegion, &rr->bounds)) return FALSE;
    }
    return TRUE;
}

BOOL AndRegionRegion(const struct Region *srcRegion, struct Region *destRegion) {
    if (!srcRegion || !destRegion) return FALSE;
    struct Region *tmp = NewRegion();
    if (!tmp) return FALSE;
    for (struct RegionRectangle *a = destRegion->RegionRectangle; a; a = a->Next) {
        for (struct RegionRectangle *b = srcRegion->RegionRectangle; b; b = b->Next) {
            if (rect_intersects(&a->bounds, &b->bounds)) {
                struct Rectangle isec;
                isec.MinX = (a->bounds.MinX > b->bounds.MinX) ? a->bounds.MinX : b->bounds.MinX;
                isec.MinY = (a->bounds.MinY > b->bounds.MinY) ? a->bounds.MinY : b->bounds.MinY;
                isec.MaxX = (a->bounds.MaxX < b->bounds.MaxX) ? a->bounds.MaxX : b->bounds.MaxX;
                isec.MaxY = (a->bounds.MaxY < b->bounds.MaxY) ? a->bounds.MaxY : b->bounds.MaxY;
                OrRectRegion(tmp, &isec);
            }
        }
    }
    ClearRegion(destRegion);
    OrRegionRegion(tmp, destRegion);
    DisposeRegion(tmp);
    return TRUE;
}

/* ==================== View / ViewPort / Copper / DBuf ==================== */
static ULONG g_vbeam_counter = 0;

void InitView(APTR view) {
    if (view) wb_memset(view, 0, 18);
}

void InitVPort(struct ViewPort *vp) {
    if (vp) wb_memset(vp, 0, sizeof(*vp));
}

ULONG MakeVPort(APTR view, struct ViewPort *vp) {
    (void)view; (void)vp;
    return 0; /* MVP_OK */
}

ULONG MrgCop(APTR view) {
    (void)view;
    return 0; /* MCOP_OK */
}

void LoadView(APTR view) {
    (void)view;
}

void ScrollVPort(struct ViewPort *vp) {
    (void)vp;
}

LONG VBeamPos(void) {
    g_vbeam_counter = (g_vbeam_counter + 17U) % 312U;
    return (LONG)g_vbeam_counter;
}

void FreeVPortCopLists(struct ViewPort *vp) {
    if (!vp) return;
    vp->DspIns = NULL;
    vp->SprIns = NULL;
    vp->ClrIns = NULL;
}

void FreeCopList(APTR copList) { (void)copList; }
void FreeCprList(APTR cprList) { (void)cprList; }

APTR UCopperListInit(APTR uCopList, WORD n) {
    (void)n;
    if (uCopList) wb_memset(uCopList, 0, 16);
    return uCopList;
}

void CBump(APTR copList) { (void)copList; }
void CMove(APTR copList, APTR destination, LONG data) { (void)copList; (void)destination; (void)data; }
void CWait(APTR copList, LONG v, LONG h) { (void)copList; (void)v; (void)h; }

ULONG VideoControl(struct ColorMap *cm, struct TagItem *tags) {
    (void)cm; (void)tags;
    return 0;
}

WORD CalcIVG(APTR view, struct ViewPort *vp) {
    (void)view; (void)vp;
    return 0;
}

APTR AttachPalExtra(struct ColorMap *cm, struct ViewPort *vp) {
    (void)vp;
    return (APTR)cm;
}

ULONG SetChipRev(ULONG want) {
    return want ? want : 0x0FU; /* SETCHIPREV_AA */
}

ULONG CoerceMode(struct ViewPort *vp, ULONG monitorid, ULONG flags) {
    (void)vp; (void)flags;
    return monitorid;
}

void ChangeVPBitMap(struct ViewPort *vp, struct BitMap *bm, APTR dbi) {
    (void)vp; (void)bm; (void)dbi;
}

APTR AllocDBufInfo(struct ViewPort *vp) {
    (void)vp;
    return wb_zalloc(64);
}

void FreeDBufInfo(APTR dbi) {
    if (dbi) wb_free(dbi);
}

void SyncSBitMap(struct Layer *layer) { (void)layer; }
void CopySBitMap(struct Layer *layer) { (void)layer; }

APTR InitTmpRas(APTR tmpRas, APTR buffer, LONG size) {
    if (tmpRas) {
        ULONG *p = (ULONG *)tmpRas;
        p[0] = (ULONG)(uintptr_t)buffer;
        p[1] = (ULONG)size;
    }
    return tmpRas;
}

void QBlit(APTR blit) { (void)blit; }
void QBSBlit(APTR blit) {
    gfx_flush_hw_blitter();
    /* Standard Amiga struct bltnode: ln_Succ(0), fn(4), stat(8), blitsize(10), beamsync(12), cleanup(14) */
    if (!blit) return;
    typedef int (*bltn_fn_t)(APTR);
    union { bltn_fn_t fn; UBYTE bytes[sizeof(bltn_fn_t)]; } pun;
    UBYTE *raw = (UBYTE *)blit;
    for (size_t i = 0; i < sizeof(bltn_fn_t); i++) pun.bytes[i] = raw[4 + i];
    if (pun.fn) {
        int guard = 0;
        while (guard++ < 16 && pun.fn(blit) != 0) { }
    }
}

/* ==================== Real Sprite (0..7 + Ext 8..31) & GELs Engine ==================== */
#define MAX_SPRITE_SLOTS 32
#define SPR_MAX_PIX_SAVE (128U * 128U)

typedef struct sprite_slot {
    BOOL    used;
    BOOL    active;
    WORD    num;
    WORD    x, y;
    UWORD   w, h;
    UBYTE   depth;       /* 2 = classic 4-col, 4 = attached 16-col, 32 = RTG ARGB */
    UBYTE   pad;
    UWORD  *data;        /* classic Amiga posctldata words if owned or referenced */
    ULONG  *argb;        /* owned decoded ARGB pixel cache (w * h) */
    ULONG   palette[16];
    /* Non-destructive compositor save state */
    BOOL    saved;
    WORD    save_x, save_y;
    UWORD   save_w, save_h;
    ULONG  *save_buf;
} sprite_slot_t;

typedef struct spr_data_hdr {
    ULONG  magic;        /* 'SPRD' */
    UWORD  w, h;
    UBYTE  depth;
    UBYTE  pad[3];
    ULONG *argb;
} spr_data_hdr_t;

static ULONG         g_sprite_mask = 0;
static sprite_slot_t g_sprites[MAX_SPRITE_SLOTS];
static ULONG         g_default_spr_pal[16] = {
    0x00000000U, 0xFFFF4444U, 0xFF111111U, 0xFFFFEEAAU,
    0xFF44AAFFU, 0xFF44FF88U, 0xFFFFAA00U, 0xFFCCCCCCU,
    0xFF222244U, 0xFFAA44FFU, 0xFF00DDDDU, 0xFFFFFF44U,
    0xFFFF66CCU, 0xFF88FF44U, 0xFF6688FFU, 0xFFFFFFFFU,
};

static WORD spr_rd_be16(const UWORD *p) { return (WORD)(*p); }

static void spr_decode_classic(sprite_slot_t *sl, const UWORD *words) {
    if (!sl || !words) return;
    UWORD h = sl->h ? sl->h : 16U;
    if (h > 64U) h = 64U;
    sl->w = 16U;
    sl->h = h;
    sl->depth = 2U;
    ULONG npix = (ULONG)sl->w * (ULONG)sl->h;
    if (sl->argb) { wb_free(sl->argb); sl->argb = NULL; }
    sl->argb = (ULONG *)wb_zalloc(npix * 4U);
    if (!sl->argb) return;
    for (UWORD row = 0; row < h; row++) {
        UWORD p0 = (UWORD)spr_rd_be16(words + 2U + row * 2U);
        UWORD p1 = (UWORD)spr_rd_be16(words + 3U + row * 2U);
        for (UWORD col = 0; col < 16U; col++) {
            UWORD bit = (UWORD)(0x8000U >> col);
            ULONG ci = ((p0 & bit) ? 1U : 0U) | ((p1 & bit) ? 2U : 0U);
            sl->argb[(ULONG)row * 16U + col] = ci ? (sl->palette[ci] | 0xFF000000U) : 0x00000000U;
        }
    }
}

BOOL gfx_has_active_sprites(void) {
    for (int i = 0; i < MAX_SPRITE_SLOTS; i++) {
        if (g_sprites[i].used && g_sprites[i].active && g_sprites[i].argb) return TRUE;
    }
    return FALSE;
}

void gfx_composite_sprites_before_present(struct BitMap *scr_bm) {
    if (!scr_bm || !scr_bm->bm_ARGB) return;
    LONG sw = (LONG)scr_bm->bm_Width, sh = (LONG)scr_bm->bm_Height;
    ULONG st = scr_bm->bm_Stride;
    for (int i = 0; i < MAX_SPRITE_SLOTS; i++) {
        sprite_slot_t *sl = &g_sprites[i];
        sl->saved = FALSE;
        if (!sl->used || !sl->active || !sl->argb || sl->w == 0 || sl->h == 0) continue;
        LONG x0 = sl->x < 0 ? 0 : (LONG)sl->x;
        LONG y0 = sl->y < 0 ? 0 : (LONG)sl->y;
        LONG x1 = (LONG)sl->x + (LONG)sl->w;
        LONG y1 = (LONG)sl->y + (LONG)sl->h;
        if (x1 > sw) x1 = sw;
        if (y1 > sh) y1 = sh;
        if (x1 <= x0 || y1 <= y0) continue;
        UWORD cw = (UWORD)(x1 - x0), ch = (UWORD)(y1 - y0);
        ULONG need = (ULONG)cw * (ULONG)ch;
        if (need > SPR_MAX_PIX_SAVE) continue;
        if (!sl->save_buf) sl->save_buf = (ULONG *)wb_malloc(need * 4U);
        else if (need > (ULONG)sl->save_w * (ULONG)sl->save_h) {
            wb_free(sl->save_buf);
            sl->save_buf = (ULONG *)wb_malloc(need * 4U);
        }
        if (!sl->save_buf) continue;
        sl->save_x = (WORD)x0; sl->save_y = (WORD)y0;
        sl->save_w = cw; sl->save_h = ch;
        sl->saved = TRUE;
        for (LONG py = y0; py < y1; py++) {
            ULONG *drow = scr_bm->bm_ARGB + (ULONG)py * st + (ULONG)x0;
            ULONG *srow = sl->save_buf + (ULONG)(py - y0) * cw;
            const ULONG *pix = sl->argb + (ULONG)(py - sl->y) * sl->w + (ULONG)(x0 - sl->x);
            for (LONG c = 0; c < (LONG)cw; c++) {
                srow[c] = drow[c];
                ULONG sp = pix[c];
                ULONG a = (sp >> 24) & 0xFFU;
                if (a == 255U) {
                    drow[c] = sp;
                } else if (a > 0U) {
                    ULONG dp = drow[c];
                    ULONG inv = 256U - a;
                    ULONG r = (((sp >> 16) & 255U) * a + ((dp >> 16) & 255U) * inv) >> 8;
                    ULONG g = (((sp >> 8) & 255U) * a + ((dp >> 8) & 255U) * inv) >> 8;
                    ULONG b = ((sp & 255U) * a + (dp & 255U) * inv) >> 8;
                    drow[c] = 0xFF000000U | (r << 16) | (g << 8) | b;
                }
            }
        }
    }
}

void gfx_restore_sprites_after_present(struct BitMap *scr_bm) {
    if (!scr_bm || !scr_bm->bm_ARGB) return;
    ULONG st = scr_bm->bm_Stride;
    for (int i = MAX_SPRITE_SLOTS - 1; i >= 0; i--) {
        sprite_slot_t *sl = &g_sprites[i];
        if (!sl->saved || !sl->save_buf) continue;
        for (UWORD r = 0; r < sl->save_h; r++) {
            ULONG *drow = scr_bm->bm_ARGB + (ULONG)(sl->save_y + r) * st + (ULONG)sl->save_x;
            const ULONG *srow = sl->save_buf + (ULONG)r * sl->save_w;
            wb_memcpy(drow, srow, (ULONG)sl->save_w * 4U);
        }
        sl->saved = FALSE;
    }
}

/* ==================== GELs (VSprite / Bob / Collision / AnimOb) ==================== */
#define MAX_GELS_OBJS 32
typedef struct gel_rec {
    BOOL    used;
    BOOL    is_bob;
    APTR    obj;        /* VSprite* or Bob* */
    WORD    x, y;
    UWORD   w_px, h_px;
    UBYTE   depth;
    UWORD   me_mask, hit_mask;
    const UWORD *img;
    ULONG  *argb;       /* optional RTG ARGB image */
    struct RastPort *rp;
} gel_rec_t;

typedef struct gel_coll_fn {
    void (*fn)(APTR, APTR);
} gel_coll_fn_t;

static gel_rec_t     g_gels[MAX_GELS_OBJS];
static void        (*g_coll_table[16])(APTR, APTR);
void InitGels(APTR head, APTR tail, APTR gelsInfo) {
    (void)head; (void)tail; (void)gelsInfo;
    for (int i = 0; i < MAX_GELS_OBJS; i++) g_gels[i].used = FALSE;
    for (int i = 0; i < 16; i++) g_coll_table[i] = NULL;
}

static void gel_read_vsprite_fields(APTR vSprite, gel_rec_t *g) {
    /* Clean-room host/m68k safe layout reading via known Simple/VSprite compact fields:
     * Wait: on m68k, NDK offsets are exact (Y@22, X@24, Height@26, WidthWords@28, Depth@30, Me@32, Hit@34, ImageData@36).
     * On host tests, use the same byte offsets inside a packed byte array. */
    const UBYTE *b = (const UBYTE *)vSprite;
    g->y        = (WORD)(((UWORD)b[22] << 8) | b[23]);
    g->x        = (WORD)(((UWORD)b[24] << 8) | b[25]);
    UWORD hw    = (UWORD)(((UWORD)b[26] << 8) | b[27]);
    UWORD ww    = (UWORD)(((UWORD)b[28] << 8) | b[29]);
    UWORD dp    = (UWORD)(((UWORD)b[30] << 8) | b[31]);
    g->me_mask  = (UWORD)(((UWORD)b[32] << 8) | b[33]);
    g->hit_mask = (UWORD)(((UWORD)b[34] << 8) | b[35]);
    g->h_px     = hw ? hw : 16U;
    g->w_px     = ww ? (UWORD)(ww * 16U) : 16U;
    g->depth    = (UBYTE)(dp ? (dp > 8U ? 8U : dp) : 2U);
#ifdef __m68k__
    ULONG ptr = ((ULONG)b[36] << 24) | ((ULONG)b[37] << 16) | ((ULONG)b[38] << 8) | b[39];
    g->img = (const UWORD *)(uintptr_t)ptr;
#else
    g->img = NULL;
    wb_memcpy(&g->img, b + 36, sizeof(g->img));
#endif
}

void AddVSprite(APTR vSprite, struct RastPort *rp) {
    if (!vSprite) return;
    for (int i = 0; i < MAX_GELS_OBJS; i++) {
        if (!g_gels[i].used || g_gels[i].obj == vSprite) {
            g_gels[i].used = TRUE;
            g_gels[i].is_bob = FALSE;
            g_gels[i].obj = vSprite;
            g_gels[i].rp = rp;
            g_gels[i].argb = NULL;
            gel_read_vsprite_fields(vSprite, &g_gels[i]);
            return;
        }
    }
}

void RemVSprite(APTR vSprite) {
    for (int i = 0; i < MAX_GELS_OBJS; i++) {
        if (g_gels[i].used && g_gels[i].obj == vSprite) { g_gels[i].used = FALSE; return; }
    }
}

void AddBob(APTR bob, struct RastPort *rp) {
    if (!bob) return;
    const UBYTE *b = (const UBYTE *)bob;
    APTR vs = NULL;
#ifdef __m68k__
    ULONG ptr = ((ULONG)b[18] << 24) | ((ULONG)b[19] << 16) | ((ULONG)b[20] << 8) | b[21];
    vs = (APTR)(uintptr_t)ptr;
#else
    wb_memcpy(&vs, b + 18, sizeof(vs));
#endif
    if (!vs) vs = bob;
    for (int i = 0; i < MAX_GELS_OBJS; i++) {
        if (!g_gels[i].used || g_gels[i].obj == bob) {
            g_gels[i].used = TRUE;
            g_gels[i].is_bob = TRUE;
            g_gels[i].obj = bob;
            g_gels[i].rp = rp;
            g_gels[i].argb = NULL;
            gel_read_vsprite_fields(vs, &g_gels[i]);
            return;
        }
    }
}

void RemIBob(APTR bob, struct RastPort *rp, struct ViewPort *vp) {
    (void)rp; (void)vp;
    RemVSprite(bob);
}

void SortGList(struct RastPort *rp) {
    (void)rp;
    for (int i = 0; i < MAX_GELS_OBJS - 1; i++) {
        if (!g_gels[i].used) continue;
        for (int j = i + 1; j < MAX_GELS_OBJS; j++) {
            if (!g_gels[j].used) continue;
            if (g_gels[j].y < g_gels[i].y || (g_gels[j].y == g_gels[i].y && g_gels[j].x < g_gels[i].x)) {
                gel_rec_t tmp = g_gels[i];
                g_gels[i] = g_gels[j];
                g_gels[j] = tmp;
            }
        }
    }
}

void DrawGList(struct RastPort *rp, struct ViewPort *vp) {
    (void)vp;
    if (!rp || !rp->BitMap) return;
    UBYTE old_fg = rp->FgPen;
    UBYTE old_dm = rp->DrawMode;
    rp->DrawMode = JAM1;
    for (int i = 0; i < MAX_GELS_OBJS; i++) {
        gel_rec_t *g = &g_gels[i];
        if (!g->used) continue;
        if (!g->img) {
            SetAPen(rp, (ULONG)((i % 6) + 1));
            RectFill(rp, g->x, g->y, g->x + g->w_px - 1, g->y + g->h_px - 1);
            continue;
        }
        UWORD wwords = (UWORD)((g->w_px + 15U) / 16U);
        ULONG plane_words = (ULONG)wwords * (ULONG)g->h_px;
        for (UWORD row = 0; row < g->h_px; row++) {
            for (UWORD col = 0; col < g->w_px; col++) {
                ULONG wi = (ULONG)row * wwords + (col >> 4);
                UWORD bit = (UWORD)(0x8000U >> (col & 15U));
                ULONG pen = 0;
                for (UBYTE pl = 0; pl < g->depth; pl++) {
                    if (g->img[(ULONG)pl * plane_words + wi] & bit) pen |= (1UL << pl);
                }
                if (pen != 0) {
                    SetAPen(rp, pen);
                    WritePixel(rp, (LONG)g->x + (LONG)col, (LONG)g->y + (LONG)row);
                }
            }
        }
    }
    rp->FgPen = old_fg;
    rp->DrawMode = old_dm;
    gfx_invalidate_rect(0, 0, (LONG)rp->BitMap->bm_Width, (LONG)rp->BitMap->bm_Height);
}

void DoCollision(struct RastPort *rp) {
    (void)rp;
    for (int i = 0; i < MAX_GELS_OBJS; i++) {
        if (!g_gels[i].used) continue;
        for (int j = i + 1; j < MAX_GELS_OBJS; j++) {
            if (!g_gels[j].used) continue;
            gel_rec_t *a = &g_gels[i], *b = &g_gels[j];
            if (!(a->hit_mask & b->me_mask) && !(b->hit_mask & a->me_mask)) continue;
            int overlap = (a->x < b->x + (WORD)b->w_px) && (a->x + (WORD)a->w_px > b->x) &&
                          (a->y < b->y + (WORD)b->h_px) && (a->y + (WORD)a->h_px > b->y);
            if (overlap && g_coll_table[1]) {
                g_coll_table[1](a->obj, b->obj);
            }
        }
    }
}

void SetCollision(ULONG num, APTR routine, APTR gelsInfo) {
    (void)gelsInfo;
    if (num < 16U) g_coll_table[num] = (void (*)(APTR, APTR))routine;
}

void InitMasks(APTR vSprite) { (void)vSprite; }
void AddAnimOb(APTR anOb, APTR anKey, struct RastPort *rp) { (void)anOb; (void)anKey; (void)rp; }
void Animate(APTR anKey, struct RastPort *rp) { (void)anKey; DrawGList(rp, NULL); }
BOOL GetGBuffers(APTR anOb, struct RastPort *rp, BOOL flag) { (void)anOb; (void)rp; (void)flag; return TRUE; }
void FreeGBuffers(APTR anOb, struct RastPort *rp, BOOL flag) { (void)anOb; (void)rp; (void)flag; }
void InitGMasks(APTR anOb) { (void)anOb; }

static void spr_write_num(APTR sprite, WORD num) {
    if (!sprite) return;
    UBYTE *b = (UBYTE *)sprite;
    b[10] = (UBYTE)(((UWORD)num >> 8) & 0xFFU);
    b[11] = (UBYTE)((UWORD)num & 0xFFU);
}

WORD GetSprite(APTR sprite, WORD num) {
    WORD picked = -1;
    if (num >= 0 && num < 8) {
        ULONG bit = 1U << (ULONG)num;
        if (g_sprite_mask & bit) return -1;
        g_sprite_mask |= bit;
        picked = num;
    } else if (num >= 8 && num < MAX_SPRITE_SLOTS) {
        if (g_sprites[num].used) return -1;
        picked = num;
    } else {
        for (WORD i = 7; i >= 1; i--) {
            ULONG bit = 1U << (ULONG)i;
            if (!(g_sprite_mask & bit)) { g_sprite_mask |= bit; picked = i; break; }
        }
        if (picked < 0) {
            for (WORD i = 8; i < MAX_SPRITE_SLOTS; i++) {
                if (!g_sprites[i].used) { picked = i; break; }
            }
        }
    }
    if (picked < 0) return -1;
    sprite_slot_t *sl = &g_sprites[picked];
    if (sl->argb) { wb_free(sl->argb); sl->argb = NULL; }
    if (sl->save_buf) { wb_free(sl->save_buf); sl->save_buf = NULL; }
    wb_memset(sl, 0, sizeof(*sl));
    sl->used = TRUE;
    sl->num = picked;
    wb_memcpy(sl->palette, g_default_spr_pal, sizeof(sl->palette));
    spr_write_num(sprite, picked);
    return picked;
}

void FreeSprite(WORD num) {
    if (num >= 0 && num < 8) g_sprite_mask &= ~(1U << (ULONG)num);
    if (num >= 0 && num < MAX_SPRITE_SLOTS) {
        sprite_slot_t *sl = &g_sprites[num];
        if (sl->argb) { wb_free(sl->argb); sl->argb = NULL; }
        if (sl->save_buf) { wb_free(sl->save_buf); sl->save_buf = NULL; }
        sl->used = FALSE;
        sl->active = FALSE;
    }
}

void ChangeSprite(struct ViewPort *vp, APTR sprite, APTR newData) {
    (void)vp;
    if (!sprite || !newData) return;
    const UBYTE *b = (const UBYTE *)sprite;
    WORD num = (WORD)(((UWORD)b[10] << 8) | b[11]);
    UWORD h  = (UWORD)(((UWORD)b[4] << 8) | b[5]);
    if (num < 0 || num >= MAX_SPRITE_SLOTS || !g_sprites[num].used) return;
    sprite_slot_t *sl = &g_sprites[num];
    sl->h = h ? h : 16U;
    sl->data = (UWORD *)newData;
    /* Check if passed an AllocSpriteDataA() header ('SPRD') */
    const spr_data_hdr_t *dh = (const spr_data_hdr_t *)newData;
    if (dh->magic == 0x53505244U && dh->argb && dh->w && dh->h) {
        ULONG npix = (ULONG)dh->w * (ULONG)dh->h;
        if (sl->argb) wb_free(sl->argb);
        sl->argb = (ULONG *)wb_malloc(npix * 4U);
        if (sl->argb) {
            wb_memcpy(sl->argb, dh->argb, npix * 4U);
            sl->w = dh->w; sl->h = dh->h; sl->depth = dh->depth;
            sl->active = TRUE;
        }
    } else {
        spr_decode_classic(sl, (const UWORD *)newData);
        sl->active = (sl->argb != NULL);
    }
}

void MoveSprite(struct ViewPort *vp, APTR sprite, WORD x, WORD y) {
    (void)vp;
    if (!sprite) return;
    UBYTE *b = (UBYTE *)sprite;
    WORD num = (WORD)(((UWORD)b[10] << 8) | b[11]);
    b[6] = (UBYTE)(((UWORD)x >> 8) & 0xFFU); b[7] = (UBYTE)((UWORD)x & 0xFFU);
    b[8] = (UBYTE)(((UWORD)y >> 8) & 0xFFU); b[9] = (UBYTE)((UWORD)y & 0xFFU);
    if (num >= 0 && num < MAX_SPRITE_SLOTS && g_sprites[num].used) {
        g_sprites[num].x = x;
        g_sprites[num].y = y;
    }
}

APTR AllocSpriteDataA(const struct BitMap *bm, const struct TagItem *tags) {
    (void)tags;
    spr_data_hdr_t *dh = (spr_data_hdr_t *)wb_zalloc(sizeof(*dh));
    if (!dh) return NULL;
    dh->magic = 0x53505244U;
    if (!bm) { dh->w = 16U; dh->h = 16U; dh->depth = 2U; return dh; }
    BOOL is_rtg = ((bm->Flags & BMF_RTG_ARGB32) && bm->bm_ARGB) ? TRUE : FALSE;
    UWORD w = is_rtg ? (UWORD)bm->bm_Width : (UWORD)(bm->BytesPerRow * 8U);
    UWORD h = is_rtg ? (UWORD)bm->bm_Height : (UWORD)bm->Rows;
    if (w > 128U) w = 128U;
    if (h > 128U) h = 128U;
    dh->w = w; dh->h = h;
    dh->depth = is_rtg ? 32U : (UBYTE)(bm->Depth ? bm->Depth : 2U);
    if (w && h) {
        dh->argb = (ULONG *)wb_zalloc((ULONG)w * (ULONG)h * 4U);
        if (dh->argb) {
            for (UWORD r = 0; r < h; r++) {
                for (UWORD c = 0; c < w; c++) {
                    if (is_rtg) {
                        dh->argb[(ULONG)r * w + c] = bm->bm_ARGB[(ULONG)r * bm->bm_Stride + c];
                    } else {
                        ULONG pen = 0;
                        ULONG off = (ULONG)r * bm->BytesPerRow + (c >> 3);
                        UBYTE msk = (UBYTE)(0x80U >> (c & 7));
                        for (ULONG p = 0; p < (ULONG)dh->depth && p < 8U; p++) {
                            if (bm->Planes[p] && (bm->Planes[p][off] & msk)) pen |= (1UL << p);
                        }
                        dh->argb[(ULONG)r * w + c] = pen ? g_default_spr_pal[pen & 15U] : 0U;
                    }
                }
            }
        }
    }
    return dh;
}

void FreeSpriteData(APTR sp) {
    if (!sp) return;
    spr_data_hdr_t *dh = (spr_data_hdr_t *)sp;
    if (dh->magic == 0x53505244U) {
        if (dh->argb) wb_free(dh->argb);
        dh->magic = 0;
    }
    wb_free(sp);
}

LONG GetExtSpriteA(APTR ss, const struct TagItem *tags) {
    (void)tags;
    return (LONG)GetSprite(ss, -1);
}

ULONG ChangeExtSpriteA(struct ViewPort *vp, APTR oldsp, APTR newsp, const struct TagItem *tags) {
    (void)tags;
    if (!oldsp || !newsp) return 0;
    ChangeSprite(vp, oldsp, newsp);
    return 1;
}
