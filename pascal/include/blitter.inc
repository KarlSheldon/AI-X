{ blitter.inc - Unified Amiga Blitter Minterm Constants (Planar & RTG) }
const
  BLT_MINTERM_CLEAR   = $00;  { D = 0 }
  BLT_MINTERM_INV_SRC = $30;  { D = ~S }
  BLT_MINTERM_INV_DST = $50;  { D = ~D }
  BLT_MINTERM_XOR     = $60;  { D = S xor D }
  BLT_MINTERM_AND     = $80;  { D = S and D }
  BLT_MINTERM_COPY    = $C0;  { D = S }
  BLT_MINTERM_OR      = $E0;  { D = S or D (cookie-cut on transparent pen/alpha) }
  BLT_MINTERM_FILL    = $F0;  { D = 1 (all ones / white) }

  { Draw modes (SetDrMd) }
  GFX_JAM1       = 0;
  GFX_JAM2       = 1;
  GFX_COMPLEMENT = 2;
  GFX_INVERSVID  = 4;
