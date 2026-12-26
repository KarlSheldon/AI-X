unit Blitter;
interface
uses Exec, Graphics;

{$I blitter.inc}

{ Classic Amiga Blitter LVO calls (all screen modes + RTG) }
procedure OwnBlitter; external name 'bp7_blt_own';
procedure DisownBlitter; external name 'bp7_blt_disown';
procedure WaitBlit; external name 'bp7_blt_wait';
function  BltBitMap(SrcBM: Pointer; XS, YS: LongInt; DstBM: Pointer;
                    XD, YD, W, H: LongInt; Minterm: Cardinal): LongInt; external name 'bp7_blt_bitmap';
procedure BltBitMapRastPort(SrcBM: Pointer; XS, YS: LongInt; DstRP: Pointer;
                            XD, YD, W, H: LongInt; Minterm: Cardinal); external name 'bp7_blt_bitmap_rp';
procedure ClipBlit(SrcRP: Pointer; XS, YS: LongInt; DstRP: Pointer;
                   XD, YD, W, H: LongInt; Minterm: Cardinal); external name 'bp7_blt_clip';

{ Unified RTG ARGB Software Blitter (minterms, alpha, color-key, scaling) }
procedure RtgBlitMinterm(SrcBuf: Pointer; SW, SH, SX, SY: LongInt;
                         DstBuf: Pointer; DW, DH, DX, DY, BW, BH: LongInt;
                         Minterm: Cardinal); external name 'bp7_rtg_blit_mt';
procedure RtgBlitAlpha(SrcBuf: Pointer; SW, SH: LongInt;
                       DstBuf: Pointer; DW, DH, DX, DY: LongInt;
                       GlobalAlpha: Cardinal); external name 'bp7_rtg_blit_alpha';
procedure RtgBlitColorKey(SrcBuf: Pointer; SW, SH: LongInt;
                          DstBuf: Pointer; DW, DH, DX, DY: LongInt;
                          KeyRGB: Cardinal); external name 'bp7_rtg_blit_colorkey';
procedure RtgBlitScale(SrcBuf: Pointer; SW, SH: LongInt;
                       DstBuf: Pointer; DW, DH, DX, DY, TW, TH: LongInt); external name 'bp7_rtg_blit_scale';

implementation
end.
