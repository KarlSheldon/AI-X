#ifndef GRAPHICS_VIEW_H
#define GRAPHICS_VIEW_H
#include "exec/types.h"
#include "graphics/gfx.h"

struct ColorMap {
    UBYTE Flags;
    UBYTE Type;
    UWORD Count;
    ULONG *ColorTable;   /* ARGB32 entries (clean-room RTG) */
    UBYTE *PenLocked;
};

struct ViewPort {
    struct ViewPort *Next;
    struct ColorMap *ColorMap;
    APTR  DspIns;
    APTR  SprIns;
    APTR  ClrIns;
    APTR  UCopIns;
    WORD  DWidth, DHeight;
    WORD  DxOffset, DyOffset;
    UWORD Modes;
    UBYTE SpritePriorities;
    UBYTE ExtendedModes;
    APTR  RasInfo;
};

struct ColorMap *GetColorMap(LONG entries);
void FreeColorMap(struct ColorMap *cm);
void SetRGB32(struct ViewPort *vp, ULONG n, ULONG r, ULONG g, ULONG b);
void GetRGB32(const struct ColorMap *cm, ULONG firstcolor, ULONG ncolors, ULONG *table);
LONG ObtainBestPenA(struct ColorMap *cm, ULONG r, ULONG g, ULONG b, const struct TagItem *tags);
void ReleasePen(struct ColorMap *cm, ULONG n);

#endif
