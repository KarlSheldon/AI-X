#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "wb_port.h"
#include "utility/tagitem.h"
#include "utility/date.h"
#include "utility/hooks.h"
#include "libraries/iffparse.h"
#include "workbench/workbench.h"
#include "libraries/diskfont.h"
#include "graphics/gfx.h"
#include "graphics/rastport.h"
#include "graphics/layers.h"
#include "datatypes/datatypes.h"
#include "libraries/commodities.h"
#include "libraries/amigaguide.h"
#include "libraries/keymap.h"
#include "libraries/locale.h"

/* Host CTest suite verifying ALL Stage 2 clean-room Workbench subsystems! */

static int g_passed = 0;
#define CHECK(cond, msg) do { \
    if (!(cond)) { fprintf(stderr, "FAIL: %s\n", msg); exit(1); } \
    g_passed++; \
} while (0)

static ULONG test_hook_fn(struct Hook *h, APTR obj, APTR msg) {
    (void)h; (void)obj;
    return *(ULONG *)msg + 10U;
}

static int count_ink(const wb_glyph_t *g) {
    if (!g || !g->alpha) return 0;
    int ink = 0;
    for (int i = 0; i < (int)g->width * (int)g->height; i++) if (g->alpha[i] > 32) ink++;
    return ink;
}

static void save_test_ppm(const char *path, struct BitMap *bm) {
    FILE *fp = fopen(path, "wb");
    if (!fp) return;
    fprintf(fp, "P6\n%u %u\n255\n", bm->bm_Width, bm->bm_Height);
    for (ULONG y = 0; y < bm->bm_Height; y++) {
        for (ULONG x = 0; x < bm->bm_Width; x++) {
            ULONG c = bm->bm_ARGB[y * bm->bm_Stride + x];
            fputc((int)((c >> 16) & 0xFF), fp);
            fputc((int)((c >> 8) & 0xFF), fp);
            fputc((int)(c & 0xFF), fp);
        }
    }
    fclose(fp);
}

int main(int argc, char **argv) {
    const char *assets_dir = (argc > 1) ? argv[1] : NULL;
    printf("[workbench_subsystems] Running clean-room Stage 2 tests...\n");

    /* 1. utility.library */
    struct TagItem tags[] = { { TAG_USER + 1, 42 }, { TAG_IGNORE, 0 }, { TAG_USER + 2, 99 }, { TAG_DONE, 0 } };
    CHECK(GetTagData(TAG_USER + 1, 0, tags) == 42, "GetTagData 1");
    CHECK(GetTagData(TAG_USER + 2, 0, tags) == 99, "GetTagData 2");
    CHECK(Util_Stricmp("AmigaOS", "amigaos") == 0, "Stricmp");
    struct ClockData cd;
    Amiga2Date(86400 * 365, &cd);
    CHECK(cd.year == 1979 && cd.month == 1 && cd.mday == 1, "Amiga2Date 1979-01-01");
    CHECK(Date2Amiga(&cd) == 86400 * 365, "Date2Amiga roundtrip");
    struct Hook hk; memset(&hk, 0, sizeof(hk)); hk.h_Entry = test_hook_fn;
    ULONG hv = 32;
    CHECK(CallHookPkt(&hk, NULL, &hv) == 42, "CallHookPkt");

    /* 2. keymap.library / locale.library / colorwheel.library */
    char kbuf[8];
    CHECK(MapRawKey(0x20, 0, kbuf, 8, NULL) == 1 && kbuf[0] == 'a', "MapRawKey 'a'");
    CHECK(MapRawKey(0x20, 0x01, kbuf, 8, NULL) == 1 && kbuf[0] == 'A', "MapRawKey 'A'");
    struct Locale *loc = OpenLocale("english_UK");
    CHECK(loc && strcmp(loc->loc_DateFormat, "%d/%m/%Y") == 0, "OpenLocale UK");
    CloseLocale(loc);
    ULONG rgb = ConvertHSBToRGB(0, 255, 255);
    CHECK(rgb == 0xFFFF0000U, "ConvertHSBToRGB red");

    /* 3. iffparse.library round-trip */
    UBYTE iff_buf[512];
    struct IFFHandle *iff = AllocIFF();
    InitIFFasBuf(iff, iff_buf, sizeof(iff_buf), TRUE);
    CHECK(OpenIFF(iff, IFFF_WRITE) == 0, "IFF Open write");
    CHECK(PushChunk(iff, MAKE_ID('T','E','S','T'), ID_FORM, IFFSIZE_UNKNOWN) == 0, "IFF Push FORM");
    CHECK(PushChunk(iff, 0, MAKE_ID('H','E','L','O'), IFFSIZE_UNKNOWN) == 0, "IFF Push HELO");
    const char *msg = "Amiga!";
    CHECK(WriteChunkBytes(iff, msg, 6) == 6, "IFF Write");
    CHECK(PopChunk(iff) == 0 && PopChunk(iff) == 0, "IFF Pop");
    ULONG written = iff->iff_BufSize;
    CloseIFF(iff);
    InitIFFasBuf(iff, iff_buf, written, FALSE);
    CHECK(OpenIFF(iff, IFFF_READ) == 0, "IFF Open read");
    PropChunk(iff, MAKE_ID('T','E','S','T'), MAKE_ID('H','E','L','O'));
    ParseIFF(iff, IFFPARSE_SCAN);
    struct StoredProperty *sp = FindProp(iff, MAKE_ID('T','E','S','T'), MAKE_ID('H','E','L','O'));
    CHECK(sp && sp->sp_Size == 6 && memcmp(sp->sp_Data, "Amiga!", 6) == 0, "IFF FindProp roundtrip");
    FreeIFF(iff);

    /* 4. icon.library binary .info + GlowIcons ARGB round-trip */
    struct DiskObject *dob = icon_make_deficon_for_path("SYS:Tools/Calculator", FALSE, WBTOOL);
    CHECK(dob && dob->do_ARGBNormal && dob->do_ARGBSelected, "icon deficon");
    dob->do_DefaultTool = (STRPTR)malloc(16); strcpy(dob->do_DefaultTool, "SYS:MyTool");
    dob->do_ToolTypes = (STRPTR *)calloc(3, sizeof(STRPTR));
    dob->do_ToolTypes[0] = (STRPTR)malloc(16); strcpy(dob->do_ToolTypes[0], "MODE=FAST|SAFE");
    dob->do_ToolTypeCount = 1;
    CHECK(MatchToolValue(FindToolType(dob->do_ToolTypes, "MODE"), "FAST") == TRUE, "FindToolType/MatchToolValue");
    UBYTE *ibuf = NULL; ULONG ilen = 0;
    CHECK(icon_write_info_buf(dob, &ibuf, &ilen) == TRUE && ilen > 100, "icon_write_info_buf");
    struct DiskObject *dob2 = icon_read_info_buf(ibuf, ilen);
    CHECK(dob2 && dob2->do_Magic == WB_DISKMAGIC && dob2->do_HasGlow == TRUE && dob2->do_Type == WBTOOL, "icon_read_info_buf Glow");
    CHECK(dob2->do_DefaultTool && strcmp(dob2->do_DefaultTool, "SYS:MyTool") == 0, "icon DefaultTool roundtrip");
    free(ibuf); FreeDiskObject(dob); FreeDiskObject(dob2);

    /* 5. ALL 4 Font Engines rendered onto a test BitMap! */
    struct BitMap *bm = AllocBitMap(640, 220, 32, BMF_CLEAR, NULL);
    struct RastPort rp; InitRastPort(&rp); rp.BitMap = bm;
    gfx_fill_rect_argb(&rp, 0, 0, 640, 220, 0xFFFFFFFFU);

    /* Engine 1: Amiga Bitmap (topaz 8/9) */
    struct TextFont *tf_bmp = font_builtin_topaz(8);
    CHECK(tf_bmp && count_ink(tf_bmp->tf_RenderGlyph(tf_bmp, 'A', 0)) > 5, "Engine 1: Topaz bitmap 'A'");
    SetFont(&rp, tf_bmp);
    gfx_draw_text_argb(&rp, 16, 30, "1. Amiga Bitmap (topaz 8): AmigaOS68k 3.2!", -1, 0xFF0055AAU, 0, FALSE);
    CloseFont(tf_bmp);

    /* Engine 3: Real TrueType DejaVuSans.ttf */
    struct TextFont *tf_ttf = font_open_truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", 22, 0);
    CHECK(tf_ttf != NULL, "Engine 3: Open real DejaVuSans.ttf");
    const wb_glyph_t *ga_ttf = tf_ttf->tf_RenderGlyph(tf_ttf, 'A', 0);
    CHECK(ga_ttf && count_ink(ga_ttf) > 40, "Engine 3: TrueType 'A' AA ink");
    SetFont(&rp, tf_ttf);
    gfx_draw_text_argb(&rp, 16, 118, "3. TrueType (DejaVuSans.ttf): Workbench 3.2!", -1, 0xFF003366U, 0, FALSE);
    CloseFont(tf_ttf);

    /* Engine 4: Real OpenType CFF Loma.otf */
    struct TextFont *tf_otf = font_open_opentype("/usr/share/fonts/opentype/tlwg/Loma.otf", 22, 0);
    CHECK(tf_otf != NULL, "Engine 4: Open real Loma.otf (OTTO/CFF)");
    const wb_glyph_t *ga_otf = tf_otf->tf_RenderGlyph(tf_otf, 'A', 0);
    CHECK(ga_otf && count_ink(ga_otf) > 30, "Engine 4: OpenType CFF 'A' AA ink");
    SetFont(&rp, tf_otf);
    gfx_draw_text_argb(&rp, 16, 164, "4. OpenType CFF (Loma.otf): Type 2 CharStrings!", -1, 0xFF226622U, 0, FALSE);
    CloseFont(tf_otf);

    /* Engine 2: Compugraphic Intellifont (if generated asset dir supplied) */
    if (assets_dir) {
        char tp[256];
        snprintf(tp, sizeof(tp), "%s/Fonts/_Bullet/CGTimes.type", assets_dir);
        struct TextFont *tf_cg = font_open_intellifont(NULL, tp, 22, 0);
        CHECK(tf_cg != NULL, "Engine 2: Open CGTimes.type Intellifont");
        const wb_glyph_t *ga_cg = tf_cg->tf_RenderGlyph(tf_cg, 'A', 0);
        CHECK(ga_cg && count_ink(ga_cg) > 20, "Engine 2: Intellifont 'A' AA ink");
        SetFont(&rp, tf_cg);
        gfx_draw_text_argb(&rp, 16, 74, "2. Intellifont (CGTimes): AaBbCc 0123!", -1, 0xFF883300U, 0, FALSE);
        CloseFont(tf_cg);

        /* Also test Amiga AMBF disk bitmap font */
        snprintf(tp, sizeof(tp), "%s/Fonts/helvetica/13", assets_dir);
        struct TextFont *tf_h = font_load_amiga_bitmap(tp, "helvetica.font", 13, 0);
        CHECK(tf_h && tf_h->tf_YSize == 13 && count_ink(tf_h->tf_RenderGlyph(tf_h, 'W', 0)) > 10, "AMBF helvetica/13");
        CloseFont(tf_h);

        /* 6. DataTypes decoding ALL sample media files! */
        const char *samples[] = { "boing.ilbm", "amiga_logo.png", "palette_test.bmp", "workbench_demo.jpg", "bounce.anim", "chime.8svx", "tone.wav", "welcome.guide" };
        for (int i = 0; i < 8; i++) {
            snprintf(tp, sizeof(tp), "%s/Samples/%s", assets_dir, samples[i]);
            dt_object_t *dto = NewDTObjectA(tp, NULL);
            CHECK(dto != NULL, samples[i]);
            if (i < 5) CHECK(dto->pic_w > 0 && dto->pic_h > 0 && dto->pic_argb != NULL, "DT picture pixels");
            else if (i < 7) CHECK(dto->pcm_samples != NULL && dto->pcm_len > 100, "DT audio samples");
            else CHECK(dto->is_amigaguide == TRUE, "DT AmigaGuide");
            DisposeDTObject(dto);
        }
        /* AmigaGuide link navigation */
        snprintf(tp, sizeof(tp), "%s/Samples/welcome.guide", assets_dir);
        ag_doc_t *ag = ag_load_file(tp);
        CHECK(ag && ag->node_count >= 4 && ag_goto_node(ag, "FONTS") && ag_retrace(ag), "AmigaGuide nav");
        ag_free(ag);
    }

    save_test_ppm("/tmp/wb_4font_test.ppm", bm);
    FreeBitMap(bm);

    /* 7. layers.library z-order overlap clipping + LAYERHIDDEN + clipped draw */
    struct Layer_Info *li = NewLayerInfo();
    struct Layer *lback = CreateUpfrontLayer(li, NULL, 10, 10, 200, 200, LAYERSMART, NULL);
    struct Layer *lfront = CreateUpfrontLayer(li, NULL, 50, 50, 120, 120, LAYERSMART, NULL);
    CHECK(Layer_PointVisible(lfront, 80, 80) == TRUE, "layers front visible");
    CHECK(Layer_PointVisible(lback, 80, 80) == FALSE, "layers back occluded");
    CHECK(Layer_PointVisible(lback, 20, 20) == TRUE, "layers back exposed corner");

    /* LAYERHIDDEN skips occlusion and WhichLayer when set */
    lfront->Flags |= LAYERHIDDEN;
    Layer_RebuildClipRects(li);
    CHECK(Layer_PointVisible(lback, 80, 80) == TRUE, "layers LAYERHIDDEN exposes back");
    CHECK(WhichLayer(li, 80, 80) == lback, "layers WhichLayer skips hidden");
    lfront->Flags &= ~LAYERHIDDEN;
    Layer_RebuildClipRects(li);
    CHECK(Layer_PointVisible(lback, 80, 80) == FALSE, "layers unhide re-occludes back");
    CHECK(WhichLayer(li, 80, 80) == lfront, "layers WhichLayer hits front");

    /* Drawing rect/text/alpha-blit onto background layer leaves front pixels untouched */
    struct BitMap *lbm = AllocBitMap(220, 220, 32, BMF_CLEAR, NULL);
    struct RastPort lrp; InitRastPort(&lrp); lrp.BitMap = lbm;
    gfx_fill_rect_argb(&lrp, 0, 0, 220, 220, 0xFF112233U);
    lrp.Layer = lback;
    gfx_fill_rect_argb(&lrp, 15, 15, 170, 170, 0xFF00AA00U);
    struct TextFont *lfont = font_builtin_topaz(8);
    SetFont(&lrp, lfont);
    gfx_draw_text_argb(&lrp, 16, 26, "EXPOSED", -1, 0xFFFFFFFFU, 0xFFFF0000U, TRUE);
    gfx_draw_text_argb(&lrp, 55, 70, "OCCLUDED_TEXT", -1, 0xFFFFFFFFU, 0xFFFF0000U, TRUE);
    ULONG red_tile[16 * 16];
    for (int i = 0; i < 16 * 16; i++) red_tile[i] = 0xFFFF00FFU;
    gfx_blit_argb_alpha(&lrp, 20, 25, 16, 16, red_tile, 16);
    gfx_blit_argb_alpha(&lrp, 60, 60, 16, 16, red_tile, 16);
    CloseFont(lfont);
    CHECK(lbm->bm_ARGB[26 * lbm->bm_Stride + 22] == 0xFFFF00FFU, "layers exposed alpha blit painted");
    CHECK(lbm->bm_ARGB[16 * lbm->bm_Stride + 16] != 0xFF112233U, "layers exposed rect/text painted");
    int front_dirty = 0;
    for (int y = 50; y <= 120; y++) {
        for (int x = 50; x <= 120; x++) {
            if (lbm->bm_ARGB[y * lbm->bm_Stride + x] != 0xFF112233U) front_dirty++;
        }
    }
    CHECK(front_dirty == 0, "layers background draw left front untouched");
    FreeBitMap(lbm);

    UpfrontLayer(0, lback);
    CHECK(Layer_PointVisible(lback, 80, 80) == TRUE, "layers UpfrontLayer swaps z-order");
    DisposeLayerInfo(li);

    /* 8. commodities.library ParseIX & Broker registry */
    commodities_init();
    struct NewBroker nb = { 5, 0, "TestCx", "TestCx v40", "Unit test", 0, 0, 0, 0, NULL, 0 };
    LONG cerr = 0;
    struct CxObj *br = CxBroker(&nb, &cerr);
    struct IX ix;
    CHECK(br && cerr == 0 && cx_broker_count() == 1, "CxBroker register");
    CHECK(ParseIX("rawkey lshift f1", &ix) == 0 && ix.ix_Code == 0x50, "ParseIX lshift f1");
    struct InputEvent ie; memset(&ie, 0, sizeof(ie));
    ie.ie_Class = IECLASS_RAWKEY; ie.ie_Code = 0x50; ie.ie_Qualifier = 0x02;
    CHECK(cx_match_ix(&ix, &ie) == TRUE, "cx_match_ix");
    DeleteCxObjAll(br);

    /* 9. iffparse.library FORM PREF / PRNT printer prefs round-trip */
    {
        UBYTE prnt_in[4] = { 1, 1, 0, 1 }; /* PostScript, US Letter, Portrait, Letter */
        UBYTE prnt_out[4] = { 0, 0, 0, 0 };
        const char *pf = "/tmp/test_printer.prefs";
        struct IFFHandle *iw = AllocIFF();
        CHECK(iw && InitIFFasFile(iw, pf, TRUE) && OpenIFF(iw, IFFF_WRITE) == 0, "IFF PRNT open write");
        CHECK(PushChunk(iw, MAKE_ID('P','R','E','F'), ID_FORM, IFFSIZE_UNKNOWN) == 0 &&
              PushChunk(iw, 0, MAKE_ID('P','R','N','T'), 4) == 0 &&
              WriteChunkBytes(iw, prnt_in, 4) == 4 &&
              PopChunk(iw) == 0 && PopChunk(iw) == 0, "IFF PRNT write chunk");
        CloseIFF(iw); FreeIFF(iw);

        struct IFFHandle *ir = AllocIFF();
        CHECK(ir && InitIFFasFile(ir, pf, FALSE) && OpenIFF(ir, IFFF_READ) == 0 &&
              StopChunk(ir, MAKE_ID('P','R','E','F'), MAKE_ID('P','R','N','T')) == 0 &&
              ParseIFF(ir, IFFPARSE_SCAN) == 0 &&
              ReadChunkBytes(ir, prnt_out, 4) == 4 &&
              memcmp(prnt_in, prnt_out, 4) == 0, "IFF PRNT round-trip verify");
        if (ir) { CloseIFF(ir); FreeIFF(ir); }
    }

    printf("[workbench_subsystems] ALL %d CHECKS PASSED!\n", g_passed);
    return 0;
}
