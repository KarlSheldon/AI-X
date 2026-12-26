#ifndef GRAPHICS_CLIP_H
#define GRAPHICS_CLIP_H
#include "exec/types.h"
#include "graphics/gfx.h"

struct ClipRect {
    struct ClipRect *Next;
    struct ClipRect *prev;
    struct Layer    *lobs;
    struct BitMap   *BitMap;
    struct Rectangle bounds;
    APTR _p1, _p2;
    LONG reserved;
};

#define LAYERSIMPLE      0x0001U
#define LAYERSMART       0x0002U
#define LAYERSUPER       0x0004U
#define LAYERUPDATING    0x0010U
#define LAYERBACKDROP    0x0040U
#define LAYERREFRESH     0x0080U
#define LAYER_CLIPRECTS_LOST 0x0100U
#define LAYERHIDDEN          0x0200U

struct Layer {
    struct Layer *front;
    struct Layer *back;
    struct ClipRect *ClipRect;
    struct RastPort *rp;
    struct Rectangle bounds;
    UBYTE  reserved[4];
    UWORD  priority;
    UWORD  Flags;
    struct BitMap *SuperBitMap;
    struct ClipRect *SuperClipRect;
    APTR   Window;
    WORD   Scroll_X, Scroll_Y;
    struct Region *DamageList;
    struct Region *ClipRegion;
    struct Layer_Info *LayerInfo;
    BOOL   Locked;
    struct Hook *BackFill;
};

struct Layer_Info {
    struct Layer *top_layer;
    struct Layer *check_lp;
    struct ClipRect *FreeClipRects;
    LONG   Flags;
    WORD   ScreenW;
    WORD   ScreenH;
    struct Hook *BlankHook;
};

#endif
