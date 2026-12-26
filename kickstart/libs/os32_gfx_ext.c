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
void QBSBlit(APTR blit) { (void)blit; }

/* ==================== GELs & Hardware Sprites ==================== */
static ULONG g_sprite_mask = 0;

void InitGels(APTR head, APTR tail, APTR gelsInfo) {
    (void)head; (void)tail; (void)gelsInfo;
}
void AddVSprite(APTR vSprite, struct RastPort *rp) { (void)vSprite; (void)rp; }
void RemVSprite(APTR vSprite) { (void)vSprite; }
void AddBob(APTR bob, struct RastPort *rp) { (void)bob; (void)rp; }
void RemIBob(APTR bob, struct RastPort *rp, struct ViewPort *vp) { (void)bob; (void)rp; (void)vp; }
void SortGList(struct RastPort *rp) { (void)rp; }
void DrawGList(struct RastPort *rp, struct ViewPort *vp) { (void)rp; (void)vp; }
void DoCollision(struct RastPort *rp) { (void)rp; }
void SetCollision(ULONG num, APTR routine, APTR gelsInfo) { (void)num; (void)routine; (void)gelsInfo; }
void InitMasks(APTR vSprite) { (void)vSprite; }
void AddAnimOb(APTR anOb, APTR anKey, struct RastPort *rp) { (void)anOb; (void)anKey; (void)rp; }
void Animate(APTR anKey, struct RastPort *rp) { (void)anKey; (void)rp; }
BOOL GetGBuffers(APTR anOb, struct RastPort *rp, BOOL flag) { (void)anOb; (void)rp; (void)flag; return TRUE; }
void FreeGBuffers(APTR anOb, struct RastPort *rp, BOOL flag) { (void)anOb; (void)rp; (void)flag; }
void InitGMasks(APTR anOb) { (void)anOb; }

WORD GetSprite(APTR sprite, WORD num) {
    (void)sprite;
    if (num >= 0 && num < 8) {
        ULONG bit = 1U << (ULONG)num;
        if (g_sprite_mask & bit) return -1;
        g_sprite_mask |= bit;
        return num;
    }
    for (WORD i = 7; i >= 1; i--) {
        ULONG bit = 1U << (ULONG)i;
        if (!(g_sprite_mask & bit)) { g_sprite_mask |= bit; return i; }
    }
    return -1;
}

void FreeSprite(WORD num) {
    if (num >= 0 && num < 8) g_sprite_mask &= ~(1U << (ULONG)num);
}

void ChangeSprite(struct ViewPort *vp, APTR sprite, APTR newData) {
    (void)vp; (void)sprite; (void)newData;
}

void MoveSprite(struct ViewPort *vp, APTR sprite, WORD x, WORD y) {
    (void)vp; (void)sprite; (void)x; (void)y;
}

APTR AllocSpriteDataA(const struct BitMap *bm, const struct TagItem *tags) {
    (void)bm; (void)tags;
    return wb_zalloc(48);
}

void FreeSpriteData(APTR sp) {
    if (sp) wb_free(sp);
}

LONG GetExtSpriteA(APTR ss, const struct TagItem *tags) {
    (void)tags;
    return (LONG)GetSprite(ss, -1);
}

ULONG ChangeExtSpriteA(struct ViewPort *vp, APTR oldsp, APTR newsp, const struct TagItem *tags) {
    (void)vp; (void)oldsp; (void)newsp; (void)tags;
    return 1;
}
