{ sprites.inc - Amiga Hardware/Ext Sprite & GEL Constants and Records }
const
  MAX_CLASSIC_SPRITES = 8;
  MAX_EXT_SPRITES     = 32;

  SPR_FLAG_ATTACHED = $0080;
  VSPRITE_FLAG      = $0001;
  SAVEBACK_FLAG     = $0002;
  OVERLAY_FLAG      = $0004;
  MUSTDRAW_FLAG     = $0008;

  SPRITEA_Width         = $81000000;
  SPRITEA_XReplication  = $81000002;
  SPRITEA_YReplication  = $81000004;
  SPRITEA_OutputHeight  = $81000006;
  SPRITEA_Attached      = $81000008;
  SPRITEA_OldDataFormat = $8100000A;

type
  TSimpleSprite = record
    posctldata: Pointer;
    height: Word;
    x: Word;
    y: Word;
    num: Word;
  end;

  TVSprite = record
    NextVSprite: Pointer;
    PrevVSprite: Pointer;
    DrawPath: Pointer;
    ClearPath: Pointer;
    OldY: SmallInt;
    OldX: SmallInt;
    Flags: SmallInt;
    Y: SmallInt;
    X: SmallInt;
    Height: SmallInt;
    Width: SmallInt;
    Depth: SmallInt;
    MeMask: SmallInt;
    HitMask: SmallInt;
    ImageData: Pointer;
    BorderLine: Pointer;
    CollMask: Pointer;
    SprColors: Pointer;
    VSBob: Pointer;
    PlanePick: ShortInt;
    PlaneOnOff: ShortInt;
  end;
