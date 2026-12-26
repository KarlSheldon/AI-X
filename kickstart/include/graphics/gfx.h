#ifndef GRAPHICS_GFX_H
#define GRAPHICS_GFX_H
#include "exec/types.h"

struct Rectangle {
    WORD MinX, MinY;
    WORD MaxX, MaxY;
};

struct Rect32 {
    LONG MinX, MinY;
    LONG MaxX, MaxY;
};

struct tPoint {
    WORD x, y;
};
typedef struct tPoint Point;

struct BitMap {
    UWORD  BytesPerRow;
    UWORD  Rows;
    UBYTE  Flags;
    UBYTE  Depth;
    UWORD  pad;
    UBYTE *Planes[8];
    /* Clean-room RTG extension: direct big-endian ARGB32 pixel buffer */
    ULONG  bm_Width;
    ULONG  bm_Height;
    ULONG  bm_Stride;
    ULONG *bm_ARGB;
    BOOL   bm_OwnsARGB;
};

#define BMF_CLEAR       0x01U
#define BMF_DISPLAYABLE 0x02U
#define BMF_INTERLEAVED 0x04U
#define BMF_STANDARD    0x08U
#define BMF_RTG_ARGB32  0x80U

struct RegionRectangle {
    struct RegionRectangle *Next;
    struct RegionRectangle *Prev;
    struct Rectangle bounds;
};

struct Region {
    struct Rectangle bounds;
    struct RegionRectangle *RegionRectangle;
};

struct Region *NewRegion(void);
void DisposeRegion(struct Region *region);
BOOL OrRectRegion(struct Region *region, const struct Rectangle *rect);
BOOL AndRectRegion(struct Region *region, const struct Rectangle *rect);
BOOL ClearRectRegion(struct Region *region, const struct Rectangle *rect);
void ClearRegion(struct Region *region);

struct BitMap *AllocBitMap(ULONG sizex, ULONG sizey, ULONG depth, ULONG flags, struct BitMap *friend_bm);
void FreeBitMap(struct BitMap *bm);
void InitBitMap(struct BitMap *bm, LONG depth, LONG width, LONG height);

/* OCS/ECS $00DFF000 software Blitter engine (host-testable) */
int  gfx_exec_hw_blitter_at(volatile UBYTE *regs, uintptr_t ptr_base);
void gfx_flush_hw_blitter(void);

#endif
