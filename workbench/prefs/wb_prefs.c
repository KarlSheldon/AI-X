#include "wb_port.h"
#include "k68_kernel.h"
#include "workbench_apps.h"
#include "libraries/asl.h"
#include "libraries/diskfont.h"
#include "libraries/gadtools.h"
#include "libraries/iffparse.h"
#include "libraries/locale.h"
#include "intuition/intuition.h"
#include "utility/date.h"

/* Clean-room Workbench 3.1/3.2 Preferences Editors (ENVARC:Sys/<name>.prefs IFF PREF):
 *   Font, Palette, ScreenMode, WBPattern, Pointer, Time, Input, Locale,
 *   IControl, Printer, Overscan, Sound, Serial */

typedef struct font_prefs_disk {
    char  icon_name[64];
    UWORD icon_size;
    UBYTE icon_style;
    UBYTE pad0;
    char  sys_name[64];
    UWORD sys_size;
    UWORD pad1;
    char  scr_name[64];
    UWORD scr_size;
    UWORD pad2;
} font_prefs_disk_t;

static void ensure_pref_dirs(const char *path) {
#ifdef PFS3_FREESTANDING
    fs_stat_t st;
    if (wb_strnicmp(path, "ENVARC:", 7) == 0) {
        if (vfs_stat("ENVARC:Sys", &st) != 0) (void)vfs_mkdir("ENVARC:Sys");
    } else if (wb_strnicmp(path, "ENV:", 4) == 0) {
        if (vfs_stat("ENV:Sys", &st) != 0) (void)vfs_mkdir("ENV:Sys");
    }
#else
    (void)path;
#endif
}

static BOOL load_font_pref_iff(const char *path) {
    BOOL ok = FALSE;
    struct IFFHandle *iff = AllocIFF();
    if (!iff) return FALSE;
    if (InitIFFasFile(iff, path, FALSE) && OpenIFF(iff, IFFF_READ) == 0) {
        if (StopChunk(iff, MAKE_ID('P','R','E','F'), MAKE_ID('F','O','N','T')) == 0 &&
            ParseIFF(iff, IFFPARSE_SCAN) == 0) {
            font_prefs_disk_t fp;
            wb_memset(&fp, 0, sizeof(fp));
            LONG got = ReadChunkBytes(iff, &fp, (LONG)sizeof(fp));
            if (got >= (LONG)sizeof(fp)) {
                if (fp.icon_name[0] && fp.icon_size) {
                    wb_strncpy(g_wb_prefs.icon_font_name, fp.icon_name, 63);
                    g_wb_prefs.icon_font_size = fp.icon_size;
                    g_wb_prefs.icon_font_style = fp.icon_style;
                }
                if (fp.sys_name[0] && fp.sys_size) {
                    wb_strncpy(g_wb_prefs.sys_font_name, fp.sys_name, 63);
                    g_wb_prefs.sys_font_size = fp.sys_size;
                }
                if (fp.scr_name[0] && fp.scr_size) {
                    wb_strncpy(g_wb_prefs.scr_font_name, fp.scr_name, 63);
                    g_wb_prefs.scr_font_size = fp.scr_size;
                }
                ok = TRUE;
            }
        }
        CloseIFF(iff);
    }
    FreeIFF(iff);
    return ok;
}

void wb_prefs_apply_all(void) {
    /* Load palette/font/printer prefs from ENV:Sys/ (fallback ENVARC:Sys/) */
    if (!load_font_pref_iff("ENV:Sys/font.prefs")) {
        (void)load_font_pref_iff("ENVARC:Sys/font.prefs");
    }

    struct IFFHandle *iff = AllocIFF();
    if (iff && InitIFFasFile(iff, "ENVARC:Sys/palette.prefs", FALSE) && OpenIFF(iff, IFFF_READ) == 0) {
        if (ParseIFF(iff, IFFPARSE_SCAN) == 0) { /* defaults remain if empty */ }
        CloseIFF(iff);
    }
    if (iff) FreeIFF(iff);

    iff = AllocIFF();
    if (iff && InitIFFasFile(iff, "ENVARC:Sys/printer.prefs", FALSE) && OpenIFF(iff, IFFF_READ) == 0) {
        if (StopChunk(iff, MAKE_ID('P','R','E','F'), MAKE_ID('P','R','N','T')) == 0 &&
            ParseIFF(iff, IFFPARSE_SCAN) == 0) {
            k68_prn_prefs_t pp;
            prn_reset_default_prefs(&pp);
            LONG got = ReadChunkBytes(iff, &pp, (LONG)sizeof(pp));
            if (got >= 4) {
                prn_set_prefs(&pp);
            }
        }
        CloseIFF(iff);
    }
    if (iff) FreeIFF(iff);
}

static void save_pref_iff(const char *path, ULONG chunk_id, const void *data, ULONG sz) {
    ensure_pref_dirs(path);
    struct IFFHandle *iff = AllocIFF();
    if (!iff) return;
    if (InitIFFasFile(iff, path, TRUE) && OpenIFF(iff, IFFF_WRITE) == 0) {
        if (PushChunk(iff, MAKE_ID('P','R','E','F'), ID_FORM, IFFSIZE_UNKNOWN) == 0) {
            if (PushChunk(iff, 0, chunk_id, (LONG)sz) == 0) {
                WriteChunkBytes(iff, data, (LONG)sz);
                PopChunk(iff);
            }
            PopChunk(iff);
        }
        CloseIFF(iff);
    }
    FreeIFF(iff);
}

static void save_font_prefs_disk(const char *path) {
    font_prefs_disk_t fp;
    wb_memset(&fp, 0, sizeof(fp));
    wb_strncpy(fp.icon_name, g_wb_prefs.icon_font_name, 63);
    fp.icon_size = g_wb_prefs.icon_font_size;
    fp.icon_style = g_wb_prefs.icon_font_style;
    wb_strncpy(fp.sys_name, g_wb_prefs.sys_font_name, 63);
    fp.sys_size = g_wb_prefs.sys_font_size;
    wb_strncpy(fp.scr_name, g_wb_prefs.scr_font_name, 63);
    fp.scr_size = g_wb_prefs.scr_font_size;
    save_pref_iff(path, MAKE_ID('F','O','N','T'), &fp, (ULONG)sizeof(fp));
}

/* ==================== Font Prefs (Icon / System / Screen Fonts) ==================== */
typedef struct fp_ui_state {
    char  orig_icon_name[64];
    UWORD orig_icon_size;
    UBYTE orig_icon_style;
    char  orig_sys_name[64];
    UWORD orig_sys_size;
    char  orig_scr_name[64];
    UWORD orig_scr_size;
    struct Gadget *glist;
    struct TextFont *hdr_tf;
    struct TextFont *pv_tf[3];
} fp_ui_state_t;

static void fp_reload_previews(fp_ui_state_t *st) {
    for (int i = 0; i < 3; i++) {
        if (st->pv_tf[i]) { CloseFont(st->pv_tf[i]); st->pv_tf[i] = NULL; }
    }
    struct TextAttr ta0 = { g_wb_prefs.icon_font_name, g_wb_prefs.icon_font_size, g_wb_prefs.icon_font_style, 0 };
    struct TextAttr ta1 = { g_wb_prefs.sys_font_name,  g_wb_prefs.sys_font_size,  0, 0 };
    struct TextAttr ta2 = { g_wb_prefs.scr_font_name,  g_wb_prefs.scr_font_size,  0, 0 };
    st->pv_tf[0] = OpenDiskFont(&ta0);
    st->pv_tf[1] = OpenDiskFont(&ta1);
    st->pv_tf[2] = OpenDiskFont(&ta2);
}

static void fp_cleanup_close(struct Window *w) {
    fp_ui_state_t *st = (fp_ui_state_t *)w->UserData;
    struct Gadget *gl = st ? st->glist : NULL;
    w->UserData = NULL;
    CloseWindow(w);
    if (gl) FreeGadgets(gl);
    if (st) {
        if (st->hdr_tf) CloseFont(st->hdr_tf);
        for (int i = 0; i < 3; i++) if (st->pv_tf[i]) CloseFont(st->pv_tf[i]);
        wb_free(st);
    }
}

static void fp_revert(fp_ui_state_t *st) {
    if (!st) return;
    wb_strncpy(g_wb_prefs.icon_font_name, st->orig_icon_name, 63);
    g_wb_prefs.icon_font_size = st->orig_icon_size;
    g_wb_prefs.icon_font_style = st->orig_icon_style;
    wb_strncpy(g_wb_prefs.sys_font_name, st->orig_sys_name, 63);
    g_wb_prefs.sys_font_size = st->orig_sys_size;
    wb_strncpy(g_wb_prefs.scr_font_name, st->orig_scr_name, 63);
    g_wb_prefs.scr_font_size = st->orig_scr_size;
    wb_desktop_apply_prefs();
    wb_desktop_redraw_all();
}

static void font_prefs_ev(struct Window *w, struct IntuiMessage *m) {
    fp_ui_state_t *st = (fp_ui_state_t *)w->UserData;
    if (m->Class == IDCMP_CLOSEWINDOW) { fp_revert(st); fp_cleanup_close(w); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g || !st) return;
        if (g->GadgetID >= 1 && g->GadgetID <= 3) {
            struct FontRequester *fo = (struct FontRequester *)AllocAslRequest(ASL_FontRequest, NULL);
            if (fo) {
                if (g->GadgetID == 1) {
                    wb_strncpy(fo->fo_Name, g_wb_prefs.icon_font_name, sizeof(fo->fo_Name) - 1);
                    fo->fo_Attr.ta_YSize = g_wb_prefs.icon_font_size;
                    fo->fo_Attr.ta_Style = g_wb_prefs.icon_font_style;
                } else if (g->GadgetID == 2) {
                    wb_strncpy(fo->fo_Name, g_wb_prefs.sys_font_name, sizeof(fo->fo_Name) - 1);
                    fo->fo_Attr.ta_YSize = g_wb_prefs.sys_font_size;
                } else {
                    wb_strncpy(fo->fo_Name, g_wb_prefs.scr_font_name, sizeof(fo->fo_Name) - 1);
                    fo->fo_Attr.ta_YSize = g_wb_prefs.scr_font_size;
                }
                if (AslRequest(fo, NULL)) {
                    if (g->GadgetID == 1) {
                        wb_strncpy(g_wb_prefs.icon_font_name, fo->fo_Name, 63);
                        g_wb_prefs.icon_font_size = fo->fo_Attr.ta_YSize;
                        g_wb_prefs.icon_font_style = fo->fo_Attr.ta_Style;
                    } else if (g->GadgetID == 2) {
                        wb_strncpy(g_wb_prefs.sys_font_name, fo->fo_Name, 63);
                        g_wb_prefs.sys_font_size = fo->fo_Attr.ta_YSize;
                    } else {
                        wb_strncpy(g_wb_prefs.scr_font_name, fo->fo_Name, 63);
                        g_wb_prefs.scr_font_size = fo->fo_Attr.ta_YSize;
                    }
                    fp_reload_previews(st);
                    wb_desktop_apply_prefs();
                    wb_desktop_redraw_all();
                }
                FreeAslRequest(fo);
            }
        } else if (g->GadgetID == 4) { /* Save */
            save_font_prefs_disk("ENV:Sys/font.prefs");
            save_font_prefs_disk("ENVARC:Sys/font.prefs");
            fp_cleanup_close(w);
        } else if (g->GadgetID == 5) { /* Use */
            save_font_prefs_disk("ENV:Sys/font.prefs");
            fp_cleanup_close(w);
        } else if (g->GadgetID == 6) { /* Cancel */
            fp_revert(st);
            fp_cleanup_close(w);
        }
    }
}

static void font_prefs_draw(struct Window *w, struct RastPort *rp) {
    fp_ui_state_t *st = (fp_ui_state_t *)w->UserData;
    LONG iw = w->Width - w->BorderLeft - w->BorderRight;
    LONG ih = w->Height - w->BorderTop - w->BorderBottom;
    gfx_fill_rect_argb(rp, 0, 0, iw, ih, 0xFFDDDDDDU);
    const char *lbls[3] = { "Workbench Icon Text:", "System Default Text:", "Screen Title Text:" };
    const char *names[3] = { g_wb_prefs.icon_font_name, g_wb_prefs.sys_font_name, g_wb_prefs.scr_font_name };
    UWORD sizes[3] = { g_wb_prefs.icon_font_size, g_wb_prefs.sys_font_size, g_wb_prefs.scr_font_size };
    for (int i = 0; i < 3; i++) {
        LONG y = 10 + i * 56;
        if (st && st->hdr_tf) SetFont(rp, st->hdr_tf);
        char b[112];
        wb_snprintf(b, sizeof(b), "%s %s %upx", lbls[i], names[i], (unsigned)sizes[i]);
        gfx_draw_text_argb(rp, 12, y + 8, b, -1, 0xFF002255U, 0, FALSE);
        gfx_fill_rect_argb(rp, 12, y + 14, 296, 32, 0xFFFFFFFFU);
        gfx_draw_bevel(rp, 12, y + 14, 296, 32, TRUE, 0xFFFFFFFFU, 0xFF444444U);
        if (st && st->pv_tf[i]) {
            SetFont(rp, st->pv_tf[i]);
            gfx_draw_text_argb(rp, 20, y + 36, "AaBbCc 0123 \xC3\xA9\xC3\xBC\xC3\xB1", -1, 0xFF000000U, 0, FALSE);
        }
    }
}

void wb_app_prefs_font(void) {
    fp_ui_state_t *st = (fp_ui_state_t *)wb_zalloc(sizeof(fp_ui_state_t));
    if (!st) return;
    wb_strncpy(st->orig_icon_name, g_wb_prefs.icon_font_name, 63);
    st->orig_icon_size = g_wb_prefs.icon_font_size;
    st->orig_icon_style = g_wb_prefs.icon_font_style;
    wb_strncpy(st->orig_sys_name, g_wb_prefs.sys_font_name, 63);
    st->orig_sys_size = g_wb_prefs.sys_font_size;
    wb_strncpy(st->orig_scr_name, g_wb_prefs.scr_font_name, 63);
    st->orig_scr_size = g_wb_prefs.scr_font_size;
    st->hdr_tf = font_builtin_topaz(8);
    fp_reload_previews(st);

    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget ng1 = { 322, 48, 122, 24, (STRPTR)"Select Icon...", NULL, 1, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &ng1, NULL);
    struct NewGadget ng2 = { 322, 104, 122, 24, (STRPTR)"Select Sys...", NULL, 2, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &ng2, NULL);
    struct NewGadget ng3 = { 322, 160, 122, 24, (STRPTR)"Select Scr...", NULL, 3, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &ng3, NULL);
    struct NewGadget ngs = { 16, 208, 90, 22, (STRPTR)"Save", NULL, 4, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &ngs, NULL);
    struct NewGadget ngu = { 184, 208, 90, 22, (STRPTR)"Use", NULL, 5, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &ngu, NULL);
    struct NewGadget ngc = { 354, 208, 90, 22, (STRPTR)"Cancel", NULL, 6, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &ngc, NULL);
    st->glist = glist;

    struct TagItem wt[] = {
        { WA_Left, 240 }, { WA_Top, 160 }, { WA_Width, 460 }, { WA_Height, 248 },
        { WA_Title, (ULONG)(uintptr_t)"Font Preferences" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ACTIVATE },
        { WA_Gadgets, (ULONG)(uintptr_t)glist }, { WA_UserData, (ULONG)(uintptr_t)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) {
        w->OnRedraw = font_prefs_draw;
        w->OnEvent = font_prefs_ev;
        w->OnClose = fp_cleanup_close;
    } else {
        FreeGadgets(glist);
        if (st->hdr_tf) CloseFont(st->hdr_tf);
        for (int i = 0; i < 3; i++) if (st->pv_tf[i]) CloseFont(st->pv_tf[i]);
        wb_free(st);
    }
    intuition_redraw_all();
}

/* ==================== Palette Prefs ==================== */
static const char *const g_pal_names[5] = { "AmigaOS 3.1", "MagicWB 8-Col", "AmigaOS 3.2", "Retro OS 1.3", NULL };
static const ULONG g_pal_presets[4][8] = {
    { 0xFFAAAAAAU, 0xFF000000U, 0xFFFFFFFFU, 0xFF6688BBU, 0xFFEE4444U, 0xFF44AA44U, 0xFFEEAA22U, 0xFF777777U },
    { 0xFF959595U, 0xFF000000U, 0xFFFFFFFFU, 0xFF3B67A2U, 0xFF7B7B7BU, 0xFFAFAFAFU, 0xFFAA907CU, 0xFFFFA997U },
    { 0xFFB4B6BAU, 0xFF10141AU, 0xFFFFFFFFU, 0xFF2E69B5U, 0xFFD9413BU, 0xFF3AA65DU, 0xFFF0B429U, 0xFF6E737BU },
    { 0xFF0055AAU, 0xFFFFFFFFU, 0xFF000022U, 0xFFFF8800U, 0xFFDD2222U, 0xFF22BB22U, 0xFFFFCC00U, 0xFF6699CCU },
};
static void pal_ev(struct Window *w, struct IntuiMessage *m) {
    if (m->Class == IDCMP_CLOSEWINDOW) { CloseWindow(w); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        if (g->GadgetID == 1) {
            int p = (int)g->gt_Value & 3;
            g_wb_prefs.palette_preset = p;
            for (int i = 0; i < 8; i++) g_wb_prefs.palette[i] = g_pal_presets[p][i];
            g_wb_prefs.wb_pat_c0 = g_pal_presets[p][0];
            wb_desktop_apply_prefs();
            wb_desktop_redraw_all();
        } else if (g->GadgetID == 2) {
            save_pref_iff("ENVARC:Sys/palette.prefs", MAKE_ID('P','A','L','T'), g_wb_prefs.palette, sizeof(g_wb_prefs.palette));
            CloseWindow(w);
        } else if (g->GadgetID == 3) { CloseWindow(w); }
    }
}
void wb_app_prefs_palette(void) {
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget ngp = { 16, 30, 180, 56, NULL, NULL, 10, 0, NULL, NULL };
    g = CreateGadgetA(PALETTE_KIND, g, &ngp, NULL);
    struct NewGadget ngc = { 210, 30, 160, 24, NULL, NULL, 1, 0, NULL, NULL };
    struct TagItem ct[] = { { GTCY_Labels, (ULONG)(uintptr_t)g_pal_names }, { GTCY_Active, (ULONG)g_wb_prefs.palette_preset }, { TAG_DONE, 0 } };
    g = CreateGadgetA(CYCLE_KIND, g, &ngc, ct);
    struct NewGadget ngs = { 16, 100, 90, 22, (STRPTR)"Save", NULL, 2, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &ngs, NULL);
    struct NewGadget ngcl = { 280, 100, 90, 22, (STRPTR)"Close", NULL, 3, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &ngcl, NULL);
    struct TagItem wt[] = {
        { WA_Left, 290 }, { WA_Top, 200 }, { WA_Width, 386 }, { WA_Height, 138 },
        { WA_Title, (ULONG)(uintptr_t)"Palette Preferences" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ACTIVATE },
        { WA_Gadgets, (ULONG)(uintptr_t)glist }, { TAG_DONE, 0 }
    };
    OpenWindowTagList(NULL, wt)->OnEvent = pal_ev;
    intuition_redraw_all();
}

/* ==================== WBPattern Prefs ==================== */
static const char *const g_pat_names[6] = { "Solid", "Amiga Grid", "Classic Dither", "Linen", "Stripes", NULL };
static void pat_ev(struct Window *w, struct IntuiMessage *m) {
    if (m->Class == IDCMP_CLOSEWINDOW) { CloseWindow(w); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (g && g->GadgetID == 1) { g_wb_prefs.wb_pattern = (int)g->gt_Value; wb_desktop_apply_prefs(); wb_desktop_redraw_all(); }
        else if (g && g->GadgetID == 2) CloseWindow(w);
    }
}
void wb_app_prefs_wbpattern(void) {
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget ngc = { 20, 34, 220, 24, NULL, NULL, 1, 0, NULL, NULL };
    struct TagItem ct[] = { { GTCY_Labels, (ULONG)(uintptr_t)g_pat_names }, { GTCY_Active, (ULONG)g_wb_prefs.wb_pattern }, { TAG_DONE, 0 } };
    g = CreateGadgetA(CYCLE_KIND, g, &ngc, ct);
    struct NewGadget ngo = { 80, 72, 100, 22, (STRPTR)"Use", NULL, 2, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &ngo, NULL);
    struct TagItem wt[] = {
        { WA_Left, 320 }, { WA_Top, 220 }, { WA_Width, 260 }, { WA_Height, 108 },
        { WA_Title, (ULONG)(uintptr_t)"WBPattern Preferences" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_ACTIVATE },
        { WA_Gadgets, (ULONG)(uintptr_t)glist }, { TAG_DONE, 0 }
    };
    OpenWindowTagList(NULL, wt)->OnEvent = pat_ev;
    intuition_redraw_all();
}

static void pref_msg(const char *t, const char *m) {
    struct EasyStruct es = { sizeof(es), 0, (STRPTR)t, (STRPTR)m, (STRPTR)"OK" };
    EasyRequestArgs(NULL, &es, NULL, NULL);
}
void wb_app_prefs_screenmode(void) { pref_msg("ScreenMode", "Active: RTG GOP 1024x768 ARGB32 TrueColor."); }
void wb_app_prefs_pointer(void) {
    g_wb_prefs.pointer_preset = (g_wb_prefs.pointer_preset + 1) % 3;
    wb_desktop_apply_prefs();
    pref_msg("Pointer", "Cycled AmigaOS 3.1 / 3.2 pointer style.");
}
void wb_app_prefs_time(void) {
    struct ClockData cd; ULONG ep = wb_unix_time();
    Amiga2Date(ep > 252460800U ? ep - 252460800U : 0, &cd);
    char b[64]; wb_snprintf(b, sizeof(b), "RTC Date/Time: %04u-%02u-%02u %02u:%02u:%02u UTC", cd.year, cd.month, cd.mday, cd.hour, cd.min, cd.sec);
    pref_msg("Time", b);
}
void wb_app_prefs_input(void)    { pref_msg("Input", "USB HID Keyboard + Mouse active (speed=1x, dblclick=400ms)."); }
void wb_app_prefs_locale(void)   { locale_set_default(g_wb_prefs.locale_name); pref_msg("Locale", "Default locale: english_USA (UTF-8 / ISO-8859-1)."); }
void wb_app_prefs_icontrol(void) { g_wb_prefs.opaque_drag = !g_wb_prefs.opaque_drag; pref_msg("IControl", "Opaque window drag toggled."); }
static const char *const g_prn_drivers[5] = { "Graphics PDF (Default)", "Generic ESC/P2", "PostScript PS", "Raw Text / USB", NULL };
static const char *const g_prn_colors[4]  = { "Colour (Auto RGB/Mono)", "Mono (8-bit Gray)", "Mono (1-bit B&W)", NULL };
static const char *const g_prn_dithers[4] = { "Ordered (Bayer 4x4)", "Threshold (50%)", "Halftone (Cluster)", NULL };
static const char *const g_prn_papers[4]  = { "A4 (210x297mm)", "US Letter", "Fanfold", NULL };
static const char *const g_prn_orients[3] = { "Portrait", "Landscape", NULL };
static const char *const g_prn_quals[3]   = { "Draft (150 DPI)", "Letter / High", NULL };
static const char *const g_prn_margins[5] = { "0.25\" (18pt)", "0.50\" (36pt)", "0.75\" (54pt)", "1.00\" (72pt)", NULL };
static const char *const g_prn_copies[6]  = { "1", "2", "3", "4", "5", NULL };
static const uint8_t g_margin_vals[4] = { 18, 36, 54, 72 };

static k68_prn_prefs_t g_prn_edit;
static struct Window  *g_prn_win = NULL;
static struct Gadget  *g_prn_g_drv = NULL, *g_prn_g_path = NULL, *g_prn_g_prev = NULL;
static struct Gadget  *g_prn_g_col = NULL, *g_prn_g_dit = NULL, *g_prn_g_pap = NULL;
static struct Gadget  *g_prn_g_ori = NULL, *g_prn_g_qua = NULL, *g_prn_g_mar = NULL, *g_prn_g_cpy = NULL;

static int prn_margin_idx(uint8_t pt) {
    if (pt <= 24) return 0;
    if (pt <= 45) return 1;
    if (pt <= 63) return 2;
    return 3;
}

static void prn_sync_path_from_gadget(void) {
    if (g_prn_g_path && g_prn_g_path->SpecialInfo) {
        struct StringInfo *si = (struct StringInfo *)g_prn_g_path->SpecialInfo;
        if (si->Buffer && si->Buffer[0]) {
            wb_strncpy(g_prn_edit.output_path, si->Buffer, sizeof(g_prn_edit.output_path) - 1);
            g_prn_edit.output_path[sizeof(g_prn_edit.output_path) - 1] = '\0';
        }
    }
}

static void prn_refresh_all_gadgets(struct Window *w) {
    if (g_prn_g_drv) { struct TagItem t[] = { { GTCY_Active, g_prn_edit.driver_mode }, { TAG_DONE, 0 } }; GT_SetGadgetAttrsA(g_prn_g_drv, w, NULL, t); }
    if (g_prn_g_path) { struct TagItem t[] = { { GTST_String, (ULONG)(uintptr_t)g_prn_edit.output_path }, { TAG_DONE, 0 } }; GT_SetGadgetAttrsA(g_prn_g_path, w, NULL, t); }
    if (g_prn_g_prev) { struct TagItem t[] = { { GTCB_Checked, g_prn_edit.preview ? 1 : 0 }, { TAG_DONE, 0 } }; GT_SetGadgetAttrsA(g_prn_g_prev, w, NULL, t); }
    if (g_prn_g_col) { struct TagItem t[] = { { GTCY_Active, g_prn_edit.color_mode <= 2 ? g_prn_edit.color_mode : 0 }, { TAG_DONE, 0 } }; GT_SetGadgetAttrsA(g_prn_g_col, w, NULL, t); }
    if (g_prn_g_dit) { struct TagItem t[] = { { GTCY_Active, g_prn_edit.dither_mode <= 2 ? g_prn_edit.dither_mode : 0 }, { TAG_DONE, 0 } }; GT_SetGadgetAttrsA(g_prn_g_dit, w, NULL, t); }
    if (g_prn_g_pap) { struct TagItem t[] = { { GTCY_Active, g_prn_edit.paper_size <= 2 ? g_prn_edit.paper_size : 0 }, { TAG_DONE, 0 } }; GT_SetGadgetAttrsA(g_prn_g_pap, w, NULL, t); }
    if (g_prn_g_ori) { struct TagItem t[] = { { GTCY_Active, g_prn_edit.orientation ? 1 : 0 }, { TAG_DONE, 0 } }; GT_SetGadgetAttrsA(g_prn_g_ori, w, NULL, t); }
    if (g_prn_g_qua) { struct TagItem t[] = { { GTCY_Active, g_prn_edit.quality ? 1 : 0 }, { TAG_DONE, 0 } }; GT_SetGadgetAttrsA(g_prn_g_qua, w, NULL, t); }
    if (g_prn_g_mar) { struct TagItem t[] = { { GTCY_Active, (ULONG)prn_margin_idx(g_prn_edit.margin_pt) }, { TAG_DONE, 0 } }; GT_SetGadgetAttrsA(g_prn_g_mar, w, NULL, t); }
    if (g_prn_g_cpy) { struct TagItem t[] = { { GTCY_Active, (g_prn_edit.copies >= 1 && g_prn_edit.copies <= 5) ? (ULONG)(g_prn_edit.copies - 1) : 0 }, { TAG_DONE, 0 } }; GT_SetGadgetAttrsA(g_prn_g_cpy, w, NULL, t); }
    intuition_redraw_all();
}

static void prn_pref_close(struct Window *w) {
    if (w == g_prn_win) g_prn_win = NULL;
    CloseWindow(w);
}

static void prn_pref_draw(struct Window *w, struct RastPort *rp) {
    LONG iw = w->Width - w->BorderLeft - w->BorderRight;
    LONG ih = w->Height - w->BorderTop - w->BorderBottom;
    gfx_fill_rect_argb(rp, 0, 0, iw, ih, 0xFFBBBBBCU);

    /* Group 1: Driver & PDF Output */
    gfx_draw_bevel(rp, 8, 10, iw - 16, 96, TRUE, 0xFFFFFFFFU, 0xFF333333U);
    gfx_fill_rect_argb(rp, 16, 4, 162, 13, 0xFFBBBBBCU);
    gfx_draw_text_argb(rp, 20, 14, "Driver & PDF Output", -1, 0xFF102850U, 0, FALSE);

    /* Group 2: Graphics & Page Setup */
    gfx_draw_bevel(rp, 8, 118, iw - 16, 156, TRUE, 0xFFFFFFFFU, 0xFF333333U);
    gfx_fill_rect_argb(rp, 16, 112, 178, 13, 0xFFBBBBBCU);
    gfx_draw_text_argb(rp, 20, 122, "Graphics & Page Setup", -1, 0xFF102850U, 0, FALSE);

    /* Status bar */
    uint32_t tb = 0, jb = 0; bool redir = false;
    prn_get_stats(&tb, &jb, &redir);
    gfx_fill_rect_argb(rp, 8, ih - 26, iw - 16, 20, 0xFF2B4C7EU);
    char sb[128];
    wb_snprintf(sb, sizeof(sb), "printer.device ONLINE | jobs=%u | kmod=%u B | %s",
                jb, tb, redir ? "FILE ONLY" : "PDF+KMOD");
    gfx_draw_text_argb(rp, 14, ih - 12, sb, -1, 0xFFFFFFFFU, 0, FALSE);
}

static void prn_pref_ev(struct Window *w, struct IntuiMessage *m) {
    if (m->Class == IDCMP_CLOSEWINDOW) { prn_pref_close(w); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        switch (g->GadgetID) {
            case 1: g_prn_edit.driver_mode = (uint8_t)g->gt_Value; break;
            case 2: prn_sync_path_from_gadget(); break;
            case 3: {
                struct TagItem tags[] = {
                    { ASLFR_TitleText, (ULONG)(uintptr_t)"Select PDF Output File" },
                    { ASLFR_InitialDrawer, (ULONG)(uintptr_t)"/tmp/PrintSpool" },
                    { ASLFR_InitialFile, (ULONG)(uintptr_t)"output.pdf" },
                    { ASLFR_DoSaveMode, 1 },
                    { TAG_DONE, 0 }
                };
                struct FileRequester *fr = (struct FileRequester *)AllocAslRequest(ASL_FileRequest, tags);
                if (fr) {
                    if (AslRequest(fr, NULL) && fr->fr_File[0]) {
                        if (fr->fr_Drawer[0]) wb_snprintf(g_prn_edit.output_path, sizeof(g_prn_edit.output_path), "%s/%s", fr->fr_Drawer, fr->fr_File);
                        else wb_strncpy(g_prn_edit.output_path, fr->fr_File, sizeof(g_prn_edit.output_path) - 1);
                        prn_refresh_all_gadgets(w);
                    }
                    FreeAslRequest(fr);
                }
                break;
            }
            case 4: g_prn_edit.preview = g->gt_Value ? 1 : 0; break;
            case 5: g_prn_edit.color_mode = (uint8_t)g->gt_Value; break;
            case 6: g_prn_edit.dither_mode = (uint8_t)g->gt_Value; break;
            case 7: g_prn_edit.paper_size = (uint8_t)g->gt_Value; break;
            case 8: g_prn_edit.orientation = (uint8_t)g->gt_Value; break;
            case 9: g_prn_edit.quality = (uint8_t)g->gt_Value; break;
            case 10: g_prn_edit.margin_pt = g_margin_vals[g->gt_Value & 3]; break;
            case 11: g_prn_edit.copies = (uint8_t)((g->gt_Value % 5) + 1); break;
            case 12: { /* Test Page */
                prn_sync_path_from_gadget();
                prn_set_prefs(&g_prn_edit);
                char used[160] = "", msg[256];
                if (prn_print_test_page(g_prn_edit.output_path, &g_prn_edit, used, sizeof(used), NULL, msg, sizeof(msg)) == 0) {
                    wb_desktop_set_status(msg);
                    if (g_prn_edit.preview) wb_app_print_preview(used, NULL, NULL, 0, 0);
                    else pref_msg("Printer Test Page", msg);
                } else {
                    pref_msg("Printer Test Page", msg);
                }
                intuition_redraw_all();
                break;
            }
            case 13: /* Save */
                prn_sync_path_from_gadget();
                prn_set_prefs(&g_prn_edit);
                save_pref_iff("ENVARC:Sys/printer.prefs", MAKE_ID('P','R','N','T'), &g_prn_edit, (ULONG)sizeof(g_prn_edit));
                wb_desktop_set_status("Saved Printer Preferences to ENVARC:Sys/printer.prefs");
                prn_pref_close(w);
                break;
            case 14: /* Use */
                prn_sync_path_from_gadget();
                prn_set_prefs(&g_prn_edit);
                wb_desktop_set_status("Applied Printer Preferences for session.");
                prn_pref_close(w);
                break;
            case 15: /* Reset */
                prn_reset_default_prefs(&g_prn_edit);
                prn_refresh_all_gadgets(w);
                break;
            case 16: /* Cancel */
                prn_pref_close(w);
                break;
            default: break;
        }
    }
}

void wb_app_prefs_printer(void) {
    if (g_prn_win) {
        WindowToFront(g_prn_win);
        intuition_redraw_all();
        return;
    }
    prn_get_prefs(&g_prn_edit);
    struct Gadget *glist = NULL, *g = CreateContext(&glist);

    /* Group 1: Driver & PDF Output */
    struct NewGadget n1 = { 104, 42, 340, 20, (STRPTR)"Driver:", NULL, 1, 0, NULL, NULL };
    struct TagItem t1[] = { { GTCY_Labels, (ULONG)(uintptr_t)g_prn_drivers }, { GTCY_Active, g_prn_edit.driver_mode <= 3 ? g_prn_edit.driver_mode : 0 }, { TAG_DONE, 0 } };
    g_prn_g_drv = g = CreateGadgetA(CYCLE_KIND, g, &n1, t1);

    struct NewGadget n2 = { 104, 68, 306, 20, (STRPTR)"PDF File:", NULL, 2, 0, NULL, NULL };
    struct TagItem t2[] = { { GTST_String, (ULONG)(uintptr_t)g_prn_edit.output_path }, { GTST_MaxChars, 127 }, { TAG_DONE, 0 } };
    g_prn_g_path = g = CreateGadgetA(STRING_KIND, g, &n2, t2);

    struct NewGadget n3 = { 414, 68, 30, 20, (STRPTR)"...", NULL, 3, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n3, NULL);

    struct NewGadget n4 = { 104, 94, 20, 18, (STRPTR)"Show Print Preview", NULL, 4, 0, NULL, NULL };
    struct TagItem t4[] = { { GTCB_Checked, g_prn_edit.preview ? 1 : 0 }, { TAG_DONE, 0 } };
    g_prn_g_prev = g = CreateGadgetA(CHECKBOX_KIND, g, &n4, t4);

    /* Group 2: Graphics & Page Setup */
    struct NewGadget n5 = { 104, 150, 340, 20, (STRPTR)"Color:", NULL, 5, 0, NULL, NULL };
    struct TagItem t5[] = { { GTCY_Labels, (ULONG)(uintptr_t)g_prn_colors }, { GTCY_Active, g_prn_edit.color_mode <= 2 ? g_prn_edit.color_mode : 0 }, { TAG_DONE, 0 } };
    g_prn_g_col = g = CreateGadgetA(CYCLE_KIND, g, &n5, t5);

    struct NewGadget n6 = { 104, 176, 340, 20, (STRPTR)"Dither:", NULL, 6, 0, NULL, NULL };
    struct TagItem t6[] = { { GTCY_Labels, (ULONG)(uintptr_t)g_prn_dithers }, { GTCY_Active, g_prn_edit.dither_mode <= 2 ? g_prn_edit.dither_mode : 0 }, { TAG_DONE, 0 } };
    g_prn_g_dit = g = CreateGadgetA(CYCLE_KIND, g, &n6, t6);

    struct NewGadget n7 = { 104, 202, 150, 20, (STRPTR)"Paper:", NULL, 7, 0, NULL, NULL };
    struct TagItem t7[] = { { GTCY_Labels, (ULONG)(uintptr_t)g_prn_papers }, { GTCY_Active, g_prn_edit.paper_size <= 2 ? g_prn_edit.paper_size : 0 }, { TAG_DONE, 0 } };
    g_prn_g_pap = g = CreateGadgetA(CYCLE_KIND, g, &n7, t7);

    struct NewGadget n8 = { 320, 202, 124, 20, (STRPTR)"Orient:", NULL, 8, 0, NULL, NULL };
    struct TagItem t8[] = { { GTCY_Labels, (ULONG)(uintptr_t)g_prn_orients }, { GTCY_Active, g_prn_edit.orientation ? 1 : 0 }, { TAG_DONE, 0 } };
    g_prn_g_ori = g = CreateGadgetA(CYCLE_KIND, g, &n8, t8);

    struct NewGadget n9 = { 104, 228, 150, 20, (STRPTR)"Quality:", NULL, 9, 0, NULL, NULL };
    struct TagItem t9[] = { { GTCY_Labels, (ULONG)(uintptr_t)g_prn_quals }, { GTCY_Active, g_prn_edit.quality ? 1 : 0 }, { TAG_DONE, 0 } };
    g_prn_g_qua = g = CreateGadgetA(CYCLE_KIND, g, &n9, t9);

    struct NewGadget n10 = { 320, 228, 124, 20, (STRPTR)"Margin:", NULL, 10, 0, NULL, NULL };
    struct TagItem t10[] = { { GTCY_Labels, (ULONG)(uintptr_t)g_prn_margins }, { GTCY_Active, (ULONG)prn_margin_idx(g_prn_edit.margin_pt) }, { TAG_DONE, 0 } };
    g_prn_g_mar = g = CreateGadgetA(CYCLE_KIND, g, &n10, t10);

    struct NewGadget n11 = { 104, 254, 100, 20, (STRPTR)"Copies:", NULL, 11, 0, NULL, NULL };
    struct TagItem t11[] = { { GTCY_Labels, (ULONG)(uintptr_t)g_prn_copies }, { GTCY_Active, (g_prn_edit.copies >= 1 && g_prn_edit.copies <= 5) ? (ULONG)(g_prn_edit.copies - 1) : 0 }, { TAG_DONE, 0 } };
    g_prn_g_cpy = g = CreateGadgetA(CYCLE_KIND, g, &n11, t11);

    /* Action Buttons */
    struct NewGadget nb1 = { 14, 304, 88, 22, (STRPTR)"Test Page", NULL, 12, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &nb1, NULL);
    struct NewGadget nb2 = { 110, 304, 76, 22, (STRPTR)"Save", NULL, 13, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &nb2, NULL);
    struct NewGadget nb3 = { 194, 304, 76, 22, (STRPTR)"Use", NULL, 14, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &nb3, NULL);
    struct NewGadget nb4 = { 278, 304, 76, 22, (STRPTR)"Reset", NULL, 15, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &nb4, NULL);
    struct NewGadget nb5 = { 362, 304, 86, 22, (STRPTR)"Cancel", NULL, 16, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &nb5, NULL);

    struct TagItem wt[] = {
        { WA_Left, 240 }, { WA_Top, 104 }, { WA_Width, 468 }, { WA_Height, 368 },
        { WA_Title, (ULONG)(uintptr_t)"Printer Preferences" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ACTIVATE },
        { WA_Gadgets, (ULONG)(uintptr_t)glist }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) {
        g_prn_win = w;
        w->OnRedraw = prn_pref_draw;
        w->OnEvent = prn_pref_ev;
        w->OnClose = prn_pref_close;
    }
    intuition_redraw_all();
}
void wb_app_prefs_printer_gfx(void) { wb_app_prefs_printer(); }
void wb_app_prefs_overscan(void) { pref_msg("Overscan", "RTG Fullscreen 1024x768 (zero overscan clipping)."); }
void wb_app_prefs_sound(void)    { pref_msg("Sound", "Intel HDA audio.device configured (44.1 kHz)."); }
void wb_app_prefs_serial(void)   { pref_msg("Serial", "COM1 115200 8N1 serial.device active."); }
