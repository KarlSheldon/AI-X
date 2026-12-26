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
#include "graphics/displayinfo.h"
#include "libraries/keymap.h"
#include "datatypes/datatypes.h"
#include "rtg/rtg_api.h"
#include "devices/ahi_api.h"
#include "gdrive_ipc.h"

extern void gdrive_vfs_get_status(gdrive_ipc_status_t *out);

/* Clean-room Workbench 3.1/3.2 Preferences Editors (ENV:/ENVARC:Sys/<name>.prefs IFF PREF):
 *   Font, Palette, ScreenMode, WBPattern, Pointer, Time, Input, Locale,
 *   IControl, Printer, PrinterPS, Overscan, Sound, Serial, ASL, Workbench, ReAction */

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

typedef struct sm_disk     { ULONG mode_id, w, h, flags; UBYTE depth, pad[3]; } sm_disk_t;
typedef struct oscan_disk  { WORD ox, oy; ULONG bc; } oscan_disk_t;
typedef struct pat_disk    { LONG wb_pat, win_pat; ULONG c0, c1; } pat_disk_t;
typedef struct input_disk  { LONG speed, dbl_ms; char keymap[32]; } input_disk_t;
typedef struct ictl_disk   { UBYTE opaque_drag, show_clock, backdrop, pad; } ictl_disk_t;
typedef struct sound_disk  { LONG freq_hz, dur_ms; } sound_disk_t;
typedef struct prnps_disk  { LONG dpi, paper, scale, margin; } prnps_disk_t;
typedef struct asl_disk    { LONG sort; UBYTE dirs_first, show_hidden, pad[2]; } asl_disk_t;
typedef struct reac_disk   { LONG style; UBYTE title_grad, pad[3]; } reac_disk_t;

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

static BOOL load_pref_iff_path(const char *path, ULONG chunk_id, void *out, ULONG min_sz, ULONG max_sz) {
    BOOL ok = FALSE;
    struct IFFHandle *iff = AllocIFF();
    if (!iff) return FALSE;
    if (InitIFFasFile(iff, path, FALSE) && OpenIFF(iff, IFFF_READ) == 0) {
        if (StopChunk(iff, MAKE_ID('P','R','E','F'), chunk_id) == 0 &&
            ParseIFF(iff, IFFPARSE_SCAN) == 0) {
            LONG got = ReadChunkBytes(iff, out, (LONG)max_sz);
            if (got >= (LONG)min_sz) ok = TRUE;
        }
        CloseIFF(iff);
    }
    FreeIFF(iff);
    return ok;
}

static BOOL load_pref_iff(const char *rel, ULONG chunk_id, void *out, ULONG min_sz, ULONG max_sz) {
    char p[96];
    wb_snprintf(p, sizeof(p), "ENV:Sys/%s", rel);
    if (load_pref_iff_path(p, chunk_id, out, min_sz, max_sz)) return TRUE;
    wb_snprintf(p, sizeof(p), "ENVARC:Sys/%s", rel);
    return load_pref_iff_path(p, chunk_id, out, min_sz, max_sz);
}

void wb_prefs_apply_all(void) {
    font_prefs_disk_t fp;
    wb_memset(&fp, 0, sizeof(fp));
    if (load_pref_iff("font.prefs", MAKE_ID('F','O','N','T'), &fp, sizeof(fp), sizeof(fp))) {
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
    }

    ULONG pal[8];
    if (load_pref_iff("palette.prefs", MAKE_ID('P','A','L','T'), pal, sizeof(pal), sizeof(pal))) {
        for (int i = 0; i < 8; i++) g_wb_prefs.palette[i] = pal[i];
        g_wb_prefs.wb_pat_c0 = pal[0];
    }

    oscan_disk_t od;
    if (load_pref_iff("overscan.prefs", MAKE_ID('O','S','C','N'), &od, sizeof(od), sizeof(od))) {
        if (od.ox >= 0 && od.ox <= 64) g_wb_prefs.oscan_x = od.ox;
        if (od.oy >= 0 && od.oy <= 64) g_wb_prefs.oscan_y = od.oy;
        if (od.bc) { g_wb_prefs.border_color = od.bc; gfx_set_border_color(od.bc); }
    }

    sm_disk_t sd;
    if (load_pref_iff("screenmode.prefs", MAKE_ID('S','C','R','M'), &sd, sizeof(sd), sizeof(sd))) {
        if (sd.w >= 320U && sd.h >= 200U && sd.w <= 1920U && sd.h <= 1080U) {
            g_wb_prefs.mode_id = sd.mode_id;
            g_wb_prefs.scr_w = sd.w; g_wb_prefs.scr_h = sd.h;
            g_wb_prefs.scr_flags = sd.flags;
            g_wb_prefs.scr_depth = sd.depth ? sd.depth : 32;
            gfx_set_display_mode(sd.mode_id, sd.w, sd.h, g_wb_prefs.scr_depth, sd.flags, g_wb_prefs.oscan_x, g_wb_prefs.oscan_y);
        }
    }

    pat_disk_t pd;
    if (load_pref_iff("wbpattern.prefs", MAKE_ID('W','P','A','T'), &pd, sizeof(pd), sizeof(pd))) {
        g_wb_prefs.wb_pattern = (int)(pd.wb_pat % 5);
        g_wb_prefs.win_pattern = (int)(pd.win_pat % 5);
        if (pd.c0) g_wb_prefs.wb_pat_c0 = pd.c0;
        if (pd.c1) g_wb_prefs.wb_pat_c1 = pd.c1;
    }

    LONG ppreset = 0;
    if (load_pref_iff("pointer.prefs", MAKE_ID('P','N','T','R'), &ppreset, sizeof(ppreset), sizeof(ppreset))) {
        g_wb_prefs.pointer_preset = (int)(ppreset % 3);
    }

    input_disk_t inp; wb_memset(&inp, 0, sizeof(inp));
    if (load_pref_iff("input.prefs", MAKE_ID('I','N','P','T'), &inp, 8, sizeof(inp))) {
        if (inp.speed >= 1 && inp.speed <= 4) g_wb_prefs.mouse_speed = (int)inp.speed;
        if (inp.dbl_ms >= 150 && inp.dbl_ms <= 900) g_wb_prefs.dblclick_ms = (int)inp.dbl_ms;
        if (inp.keymap[0]) keymap_load_by_name(inp.keymap);
    }

    char loc[32]; wb_memset(loc, 0, sizeof(loc));
    if (load_pref_iff("locale.prefs", MAKE_ID('L','O','C','L'), loc, 2, sizeof(loc))) {
        loc[31] = 0;
        wb_strncpy(g_wb_prefs.locale_name, loc, 31);
        locale_set_default(g_wb_prefs.locale_name);
    }

    ictl_disk_t ic;
    if (load_pref_iff("icontrol.prefs", MAKE_ID('I','C','T','L'), &ic, sizeof(ic), sizeof(ic))) {
        g_wb_prefs.opaque_drag = ic.opaque_drag != 0;
        g_wb_prefs.show_clock_in_bar = ic.show_clock != 0;
        g_wb_prefs.backdrop = ic.backdrop != 0;
    }
    if (load_pref_iff("workbench.prefs", MAKE_ID('W','B','P','R'), &ic, sizeof(ic), sizeof(ic))) {
        g_wb_prefs.opaque_drag = ic.opaque_drag != 0;
        g_wb_prefs.show_clock_in_bar = ic.show_clock != 0;
        g_wb_prefs.backdrop = ic.backdrop != 0;
        wb_desktop_set_show_pc_vols(ic.pad == 0);
    }

    sound_disk_t snd;
    if (load_pref_iff("sound.prefs", MAKE_ID('S','O','N','D'), &snd, sizeof(snd), sizeof(snd))) {
        if (snd.freq_hz >= 100 && snd.freq_hz <= 4000) g_wb_prefs.beep_freq_hz = (int)snd.freq_hz;
        if (snd.dur_ms >= 20 && snd.dur_ms <= 1000) g_wb_prefs.beep_ms = (int)snd.dur_ms;
    }

    LONG baud = 0;
    if (load_pref_iff("serial.prefs", MAKE_ID('S','E','R','L'), &baud, sizeof(baud), sizeof(baud))) {
        if (baud >= 1200 && baud <= 921600) g_wb_prefs.serial_baud = (int)baud;
    }

    k68_prn_prefs_t pp;
    prn_reset_default_prefs(&pp);
    if (load_pref_iff("printer.prefs", MAKE_ID('P','R','N','T'), &pp, 4, sizeof(pp))) {
        prn_set_prefs(&pp);
    }

    prnps_disk_t pps;
    if (load_pref_iff("printerps.prefs", MAKE_ID('P','R','P','S'), &pps, sizeof(pps), sizeof(pps))) {
        g_wb_prefs.ps_dpi = (int)pps.dpi; g_wb_prefs.ps_paper = (int)pps.paper;
        g_wb_prefs.ps_scale = (int)pps.scale; g_wb_prefs.ps_margin = (int)pps.margin;
    }

    asl_disk_t asld;
    if (load_pref_iff("asl.prefs", MAKE_ID('A','S','L','P'), &asld, sizeof(asld), sizeof(asld))) {
        g_wb_prefs.asl_sort = (int)asld.sort;
        g_wb_prefs.asl_drawers_first = asld.dirs_first != 0;
        g_wb_prefs.asl_show_hidden = asld.show_hidden != 0;
    }

    reac_disk_t reac;
    if (load_pref_iff("reaction.prefs", MAKE_ID('R','E','A','C'), &reac, sizeof(reac), sizeof(reac))) {
        g_wb_prefs.reaction_style = (int)reac.style;
        g_wb_prefs.title_gradient = reac.title_grad != 0;
    }

    (void)ahi_load_prefs();

#ifdef PFS3_FREESTANDING
    {
        UBYTE *obuf = NULL; ULONG olen = 0;
        if (wb_file_read_all("ENVARC:Sys/rtc_offset", &obuf, &olen) == 0 && obuf && olen > 0) {
            char tmp[32]; ULONG cp = olen < 31 ? olen : 31;
            wb_memcpy(tmp, obuf, cp); tmp[cp] = 0;
            k68_rtc_set_offset((int64_t)k68_strtol(tmp, NULL, 10));
        }
        if (obuf) wb_free(obuf);
    }
#endif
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
        { WA_Left, 240 }, { WA_Top, 160 }, { WA_Width, 474 }, { WA_Height, 260 },
        { WA_Title, (ULONG)(uintptr_t)"Font Preferences" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ACTIVATE | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL },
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

typedef struct pal_st {
    ULONG edit[8], orig[8];
    int   orig_preset, preset, sel_pen;
    struct Gadget *glist, *g_r, *g_g, *g_b, *g_cyc;
} pal_st_t;

static void pal_sync_sliders(pal_st_t *st, struct Window *w) {
    ULONG c = st->edit[st->sel_pen & 7];
    if (st->g_r) { struct TagItem t[] = { { GTSL_Level, (c >> 16) & 0xFFU }, { TAG_DONE, 0 } }; GT_SetGadgetAttrsA(st->g_r, w, NULL, t); }
    if (st->g_g) { struct TagItem t[] = { { GTSL_Level, (c >> 8) & 0xFFU },  { TAG_DONE, 0 } }; GT_SetGadgetAttrsA(st->g_g, w, NULL, t); }
    if (st->g_b) { struct TagItem t[] = { { GTSL_Level, c & 0xFFU },         { TAG_DONE, 0 } }; GT_SetGadgetAttrsA(st->g_b, w, NULL, t); }
}
static void pal_apply(const ULONG pal[8], int preset) {
    g_wb_prefs.palette_preset = preset;
    for (int i = 0; i < 8; i++) g_wb_prefs.palette[i] = pal[i];
    g_wb_prefs.wb_pat_c0 = pal[0];
    wb_desktop_apply_prefs();
    wb_desktop_redraw_all();
}
static void pal_close(struct Window *w) {
    pal_st_t *st = (pal_st_t *)w->UserData;
    struct Gadget *gl = st ? st->glist : NULL;
    w->UserData = NULL; CloseWindow(w);
    if (gl) FreeGadgets(gl);
    if (st) wb_free(st);
}
static void pal_draw(struct Window *w, struct RastPort *rp) {
    pal_st_t *st = (pal_st_t *)w->UserData;
    LONG iw = w->Width - w->BorderLeft - w->BorderRight;
    LONG ih = w->Height - w->BorderTop - w->BorderBottom;
    gfx_fill_rect_argb(rp, 0, 0, iw, ih, 0xFFBBBBBCU);
    if (!st) return;
    for (int i = 0; i < 8; i++) {
        LONG sx = 14 + i * 30;
        gfx_fill_rect_argb(rp, sx, 10, 26, 24, st->edit[i]);
        gfx_draw_bevel(rp, sx, 10, 26, 24, (i == st->sel_pen), 0xFFFFFFFFU, 0xFF000000U);
        if (i == st->sel_pen) gfx_draw_bevel(rp, sx - 2, 8, 30, 28, FALSE, 0xFFFFFF00U, 0xFF222222U);
    }
    ULONG c = st->edit[st->sel_pen & 7];
    gfx_fill_rect_argb(rp, 264, 10, 108, 48, c);
    gfx_draw_bevel(rp, 264, 10, 108, 48, TRUE, 0xFFFFFFFFU, 0xFF000000U);
    char b[64];
    wb_snprintf(b, sizeof(b), "Pen %d: R=%u G=%u B=%u (#%06X)", st->sel_pen,
                (unsigned)((c >> 16) & 0xFFU), (unsigned)((c >> 8) & 0xFFU),
                (unsigned)(c & 0xFFU), (unsigned)(c & 0xFFFFFFU));
    gfx_draw_text_argb(rp, 14, 162, b, -1, 0xFF002255U, 0, FALSE);
}
static void pal_ev(struct Window *w, struct IntuiMessage *m) {
    pal_st_t *st = (pal_st_t *)w->UserData;
    if (!st) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { pal_apply(st->orig, st->orig_preset); pal_close(w); return; }
    if (m->Class == IDCMP_MOUSEBUTTONS && (m->Code & 0x7FFFU) == SELECTDOWN) {
        LONG ix = m->MouseX - w->BorderLeft, iy = m->MouseY - w->BorderTop;
        if (iy >= 8 && iy < 38 && ix >= 14 && ix < 14 + 8 * 30) {
            st->sel_pen = (int)((ix - 14) / 30);
            pal_sync_sliders(st, w);
            intuition_redraw_window(w);
        }
    } else if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        ULONG c = st->edit[st->sel_pen & 7];
        ULONG r = (c >> 16) & 0xFFU, gr = (c >> 8) & 0xFFU, b = c & 0xFFU;
        if (g->GadgetID == 1) {
            st->preset = (int)(gt_get_val(g) & 3U);
            for (int i = 0; i < 8; i++) st->edit[i] = g_pal_presets[st->preset][i];
            pal_sync_sliders(st, w);
            pal_apply(st->edit, st->preset);
        } else if (g->GadgetID == 2) { r = gt_get_val(g) & 0xFFU; st->edit[st->sel_pen & 7] = 0xFF000000U | (r << 16) | (gr << 8) | b; pal_apply(st->edit, st->preset); }
        else if (g->GadgetID == 3) { gr = gt_get_val(g) & 0xFFU; st->edit[st->sel_pen & 7] = 0xFF000000U | (r << 16) | (gr << 8) | b; pal_apply(st->edit, st->preset); }
        else if (g->GadgetID == 4) { b = gt_get_val(g) & 0xFFU; st->edit[st->sel_pen & 7] = 0xFF000000U | (r << 16) | (gr << 8) | b; pal_apply(st->edit, st->preset); }
        else if (g->GadgetID == 5 || g->GadgetID == 6) {
            BOOL sv = (g->GadgetID == 5);
            pal_apply(st->edit, st->preset);
            save_pref_iff("ENV:Sys/palette.prefs", MAKE_ID('P','A','L','T'), g_wb_prefs.palette, sizeof(g_wb_prefs.palette));
            if (sv) save_pref_iff("ENVARC:Sys/palette.prefs", MAKE_ID('P','A','L','T'), g_wb_prefs.palette, sizeof(g_wb_prefs.palette));
            pal_close(w); return;
        } else if (g->GadgetID == 7) { pal_apply(st->orig, st->orig_preset); pal_close(w); return; }
        intuition_redraw_window(w);
    }
}
void wb_app_prefs_palette(void) {
    pal_st_t *st = (pal_st_t *)wb_zalloc(sizeof(pal_st_t));
    if (!st) return;
    st->orig_preset = st->preset = g_wb_prefs.palette_preset;
    for (int i = 0; i < 8; i++) st->orig[i] = st->edit[i] = g_wb_prefs.palette[i];
    ULONG c = st->edit[0];
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget ngc = { 14, 62, 236, 22, NULL, NULL, 1, 0, NULL, NULL };
    struct TagItem ct[] = { { GTCY_Labels, (IPTR)g_pal_names }, { GTCY_Active, (IPTR)st->preset }, { TAG_DONE, 0 } };
    st->g_cyc = g = CreateGadgetA(CYCLE_KIND, g, &ngc, ct);
    struct NewGadget ngr = { 46, 94, 326, 18, (STRPTR)"R:", NULL, 2, 0, NULL, NULL };
    struct TagItem tr[] = { { GTSL_Min, 0 }, { GTSL_Max, 255 }, { GTSL_Level, (c >> 16) & 0xFFU }, { TAG_DONE, 0 } };
    st->g_r = g = CreateGadgetA(SLIDER_KIND, g, &ngr, tr);
    struct NewGadget ngg = { 46, 118, 326, 18, (STRPTR)"G:", NULL, 3, 0, NULL, NULL };
    struct TagItem tg[] = { { GTSL_Min, 0 }, { GTSL_Max, 255 }, { GTSL_Level, (c >> 8) & 0xFFU }, { TAG_DONE, 0 } };
    st->g_g = g = CreateGadgetA(SLIDER_KIND, g, &ngg, tg);
    struct NewGadget ngb = { 46, 142, 326, 18, (STRPTR)"B:", NULL, 4, 0, NULL, NULL };
    struct TagItem tb[] = { { GTSL_Min, 0 }, { GTSL_Max, 255 }, { GTSL_Level, c & 0xFFU }, { TAG_DONE, 0 } };
    st->g_b = g = CreateGadgetA(SLIDER_KIND, g, &ngb, tb);
    struct NewGadget ngs = { 14, 192, 90, 22, (STRPTR)"Save", NULL, 5, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &ngs, NULL);
    struct NewGadget ngu = { 148, 192, 90, 22, (STRPTR)"Use", NULL, 6, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &ngu, NULL);
    struct NewGadget ngcl = { 282, 192, 90, 22, (STRPTR)"Cancel", NULL, 7, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &ngcl, NULL);
    st->glist = glist;
    struct TagItem wt[] = {
        { WA_Left, 280 }, { WA_Top, 160 }, { WA_Width, 406 }, { WA_Height, 244 },
        { WA_Title, (IPTR)"Palette Preferences" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ACTIVATE | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL },
        { WA_Gadgets, (IPTR)glist }, { WA_UserData, (IPTR)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = pal_draw; w->OnEvent = pal_ev; w->OnClose = pal_close; }
    else { FreeGadgets(glist); wb_free(st); }
    intuition_redraw_all();
}

/* ==================== WBPattern Prefs ==================== */
static const char *const g_pat_names[6] = { "Solid", "Amiga Grid", "Classic Dither", "Linen", "Stripes", NULL };
static const char *const g_pat_place[3] = { "Workbench", "Windows", NULL };
typedef struct pat_st {
    int orig_wb, orig_win, wb_pat, win_pat, place;
    struct Gadget *glist, *g_pat;
} pat_st_t;
static void pat_close(struct Window *w) {
    pat_st_t *st = (pat_st_t *)w->UserData; struct Gadget *gl = st ? st->glist : NULL;
    w->UserData = NULL; CloseWindow(w); if (gl) FreeGadgets(gl); if (st) wb_free(st);
}
static void pat_draw(struct Window *w, struct RastPort *rp) {
    pat_st_t *st = (pat_st_t *)w->UserData;
    gfx_fill_rect_argb(rp, 0, 0, w->Width, w->Height, 0xFFBBBBBCU);
    if (!st) return;
    int pid = st->place ? st->win_pat : st->wb_pat;
    gfx_draw_pattern_rect(rp, 204, 14, 100, 62, pid, g_wb_prefs.wb_pat_c0, g_wb_prefs.wb_pat_c1);
    gfx_draw_bevel(rp, 204, 14, 100, 62, TRUE, 0xFFFFFFFFU, 0xFF000000U);
}
static void pat_ev(struct Window *w, struct IntuiMessage *m) {
    pat_st_t *st = (pat_st_t *)w->UserData;
    if (!st) return;
    if (m->Class == IDCMP_CLOSEWINDOW) {
        g_wb_prefs.wb_pattern = st->orig_wb; g_wb_prefs.win_pattern = st->orig_win;
        wb_desktop_apply_prefs(); wb_desktop_redraw_all(); pat_close(w); return;
    }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        if (g->GadgetID == 1) {
            st->place = (int)(gt_get_val(g) & 1U);
            struct TagItem t[] = { { GTCY_Active, (IPTR)(st->place ? st->win_pat : st->wb_pat) }, { TAG_DONE, 0 } };
            GT_SetGadgetAttrsA(st->g_pat, w, NULL, t);
            intuition_redraw_window(w);
        } else if (g->GadgetID == 2) {
            if (st->place) st->win_pat = (int)(gt_get_val(g) % 5U);
            else st->wb_pat = (int)(gt_get_val(g) % 5U);
            g_wb_prefs.wb_pattern = st->wb_pat; g_wb_prefs.win_pattern = st->win_pat;
            wb_desktop_apply_prefs(); wb_desktop_redraw_all();
            intuition_redraw_window(w);
        } else if (g->GadgetID == 3 || g->GadgetID == 4) {
            BOOL sv = (g->GadgetID == 3);
            g_wb_prefs.wb_pattern = st->wb_pat; g_wb_prefs.win_pattern = st->win_pat;
            pat_disk_t pd = { g_wb_prefs.wb_pattern, g_wb_prefs.win_pattern, g_wb_prefs.wb_pat_c0, g_wb_prefs.wb_pat_c1 };
            save_pref_iff("ENV:Sys/wbpattern.prefs", MAKE_ID('W','P','A','T'), &pd, sizeof(pd));
            if (sv) save_pref_iff("ENVARC:Sys/wbpattern.prefs", MAKE_ID('W','P','A','T'), &pd, sizeof(pd));
            wb_desktop_apply_prefs(); wb_desktop_redraw_all(); pat_close(w);
        } else if (g->GadgetID == 5) {
            g_wb_prefs.wb_pattern = st->orig_wb; g_wb_prefs.win_pattern = st->orig_win;
            wb_desktop_apply_prefs(); wb_desktop_redraw_all(); pat_close(w);
        }
    }
}
void wb_app_prefs_wbpattern(void) {
    pat_st_t *st = (pat_st_t *)wb_zalloc(sizeof(pat_st_t));
    if (!st) return;
    st->orig_wb = st->wb_pat = g_wb_prefs.wb_pattern;
    st->orig_win = st->win_pat = g_wb_prefs.win_pattern;
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget n1 = { 16, 30, 174, 22, NULL, NULL, 1, 0, NULL, NULL };
    struct TagItem t1[] = { { GTCY_Labels, (IPTR)g_pat_place }, { GTCY_Active, 0 }, { TAG_DONE, 0 } };
    g = CreateGadgetA(CYCLE_KIND, g, &n1, t1);
    struct NewGadget n2 = { 16, 62, 174, 22, NULL, NULL, 2, 0, NULL, NULL };
    struct TagItem t2[] = { { GTCY_Labels, (IPTR)g_pat_names }, { GTCY_Active, (IPTR)st->wb_pat }, { TAG_DONE, 0 } };
    st->g_pat = g = CreateGadgetA(CYCLE_KIND, g, &n2, t2);
    struct NewGadget n3 = { 16, 108, 86, 22, (STRPTR)"Save", NULL, 3, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n3, NULL);
    struct NewGadget n4 = { 116, 108, 86, 22, (STRPTR)"Use", NULL, 4, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n4, NULL);
    struct NewGadget n5 = { 216, 108, 86, 22, (STRPTR)"Cancel", NULL, 5, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &n5, NULL);
    st->glist = glist;
    struct TagItem wt[] = {
        { WA_Left, 300 }, { WA_Top, 200 }, { WA_Width, 334 }, { WA_Height, 158 },
        { WA_Title, (IPTR)"WBPattern Preferences" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_ACTIVATE | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL },
        { WA_Gadgets, (IPTR)glist }, { WA_UserData, (IPTR)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = pat_draw; w->OnEvent = pat_ev; w->OnClose = pat_close; }
    else { FreeGadgets(glist); wb_free(st); }
    intuition_redraw_all();
}

typedef struct sm_pref_st {
    ULONG ids[64];
    char  labels[64][44];
    const char *page_ptrs[11];
    UWORD w[64], h[64], max_d[64];
    ULONG flags[64];
    int   count, page_off, sel;
    ULONG orig_id, orig_w, orig_h, orig_flags;
    UBYTE orig_d, edit_d;
    ULONG edit_flags;
    WORD  orig_ox, orig_oy;
    struct Gadget *glist, *g_list, *g_dep, *g_43, *g_scan, *g_lace;
} sm_pref_st_t;

static const UWORD g_sm_depths[5] = { 2, 4, 8, 16, 32 };
static const char *const g_sm_depth_lbls[6] = { "2-bit (4 col)", "4-bit (16 col)", "8-bit (256 col)", "16-bit (HiColor)", "32-bit (TrueColor)", NULL };

static int sm_depth_idx(UBYTE d) {
    if (d <= 2) return 0;
    if (d <= 4) return 1;
    if (d <= 8) return 2;
    if (d <= 16) return 3;
    return 4;
}

static void sm_pref_fill_page(sm_pref_st_t *st) {
    int np = 0;
    for (int i = st->page_off; i < st->count && np < 10; i++) st->page_ptrs[np++] = st->labels[i];
    st->page_ptrs[np] = NULL;
}

static void sm_pref_sync_gadgets(sm_pref_st_t *st, struct Window *w) {
    if (st->g_list) {
        sm_pref_fill_page(st);
        int local_sel = (st->sel >= st->page_off && st->sel < st->page_off + 10) ? (st->sel - st->page_off) : 0;
        struct TagItem t[] = { { GTLV_Labels, (IPTR)st->page_ptrs }, { GTLV_Selected, (IPTR)local_sel }, { TAG_DONE, 0 } };
        GT_SetGadgetAttrsA(st->g_list, w, NULL, t);
    }
    if (st->g_dep) { struct TagItem t[] = { { GTCY_Active, (IPTR)sm_depth_idx(st->edit_d) }, { TAG_DONE, 0 } }; GT_SetGadgetAttrsA(st->g_dep, w, NULL, t); }
    if (st->g_43)  { struct TagItem t[] = { { GTCB_Checked, (st->edit_flags & GFX_MF_ASPECT_4_3) ? 1U : 0U }, { TAG_DONE, 0 } }; GT_SetGadgetAttrsA(st->g_43, w, NULL, t); }
    if (st->g_scan){ struct TagItem t[] = { { GTCB_Checked, (st->edit_flags & GFX_MF_SCANLINES) ? 1U : 0U }, { TAG_DONE, 0 } }; GT_SetGadgetAttrsA(st->g_scan, w, NULL, t); }
    if (st->g_lace){ struct TagItem t[] = { { GTCB_Checked, (st->edit_flags & GFX_MF_INTERLACE) ? 1U : 0U }, { TAG_DONE, 0 } }; GT_SetGadgetAttrsA(st->g_lace, w, NULL, t); }
}

static void save_sm_prefs(const char *path) {
    sm_disk_t sd;
    sd.mode_id = g_wb_prefs.mode_id;
    sd.w = g_wb_prefs.scr_w;
    sd.h = g_wb_prefs.scr_h;
    sd.flags = g_wb_prefs.scr_flags;
    sd.depth = g_wb_prefs.scr_depth;
    sd.pad[0] = sd.pad[1] = sd.pad[2] = 0;
    save_pref_iff(path, MAKE_ID('S','C','R','M'), &sd, (ULONG)sizeof(sd));
}

static void sm_pref_close(struct Window *w) {
    sm_pref_st_t *st = (sm_pref_st_t *)w->UserData;
    struct Gadget *gl = st ? st->glist : NULL;
    w->UserData = NULL;
    CloseWindow(w);
    if (gl) FreeGadgets(gl);
    if (st) wb_free(st);
}

static void sm_pref_draw(struct Window *w, struct RastPort *rp) {
    sm_pref_st_t *st = (sm_pref_st_t *)w->UserData;
    LONG iw = w->Width - w->BorderLeft - w->BorderRight;
    LONG ih = w->Height - w->BorderTop - w->BorderBottom;
    gfx_fill_rect_argb(rp, 0, 0, iw, ih, 0xFFBBBBBCU);
    gfx_draw_text_argb(rp, 12, 12, "Display Modes (RTG / VESA / PAL / NTSC / ...):", -1, 0xFF102850U, 0, FALSE);
    if (st && st->count > 0) {
        char pg[48];
        int hi = st->page_off + 10; if (hi > st->count) hi = st->count;
        wb_snprintf(pg, sizeof(pg), "%d-%d of %d", st->page_off + 1, hi, st->count);
        gfx_draw_text_argb(rp, 286, 152, pg, -1, 0xFF222222U, 0, FALSE);
        gfx_fill_rect_argb(rp, 12, 162, iw - 24, 54, 0xFFFFFFFFU);
        gfx_draw_bevel(rp, 12, 162, iw - 24, 54, TRUE, 0xFFFFFFFFU, 0xFF333333U);
        ULONG id = st->ids[st->sel];
        DisplayInfoHandle dh = FindDisplayInfo(id);
        struct MonitorInfo mi; wb_memset(&mi, 0, sizeof(mi));
        GetDisplayInfoData(dh, (UBYTE *)&mi, sizeof(mi), DTAG_MNTR, id);
        const struct MonitorSpec *ms = mi.Mspc;
        char b1[96], b2[96];
        wb_snprintf(b1, sizeof(b1), "Monitor: %s (%s)  %skHz / %sHz",
                    ms ? ms->ms_Name : "?", ms ? ms->ms_Chipset : "?",
                    ms ? ms->ms_HScanKHz : "?", ms ? ms->ms_VScanHz : "?");
        wb_snprintf(b2, sizeof(b2), "ID: 0x%08X  %ux%u  MaxDepth: %ubpp  Flags: 0x%X",
                    (unsigned)id, (unsigned)st->w[st->sel], (unsigned)st->h[st->sel],
                    (unsigned)st->max_d[st->sel], (unsigned)st->edit_flags);
        gfx_draw_text_argb(rp, 20, 180, b1, -1, 0xFF002255U, 0, FALSE);
        gfx_draw_text_argb(rp, 20, 202, b2, -1, 0xFF000000U, 0, FALSE);
    }
}

static void sm_pref_ev(struct Window *w, struct IntuiMessage *m) {
    sm_pref_st_t *st = (sm_pref_st_t *)w->UserData;
    if (!st) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { sm_pref_close(w); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        switch (g->GadgetID) {
            case 1: { /* ListView */
                int pick = st->page_off + (int)gt_get_val(g);
                if (pick >= 0 && pick < st->count) {
                    st->sel = pick;
                    st->edit_d = st->max_d[pick];
                    st->edit_flags = st->flags[pick];
                    sm_pref_sync_gadgets(st, w);
                    intuition_redraw_window(w);
                }
                break;
            }
            case 2: /* Prev Page */
                if (st->page_off >= 10) {
                    st->page_off -= 10;
                    st->sel = st->page_off;
                    st->edit_d = st->max_d[st->sel];
                    st->edit_flags = st->flags[st->sel];
                    sm_pref_sync_gadgets(st, w);
                    intuition_redraw_window(w);
                }
                break;
            case 3: /* Next Page */
                if (st->page_off + 10 < st->count) {
                    st->page_off += 10;
                    st->sel = st->page_off;
                    st->edit_d = st->max_d[st->sel];
                    st->edit_flags = st->flags[st->sel];
                    sm_pref_sync_gadgets(st, w);
                    intuition_redraw_window(w);
                }
                break;
            case 4: st->edit_d = (UBYTE)g_sm_depths[gt_get_val(g) % 5U]; break;
            case 5: if (gt_get_val(g)) st->edit_flags |= GFX_MF_ASPECT_4_3; else st->edit_flags &= ~GFX_MF_ASPECT_4_3; break;
            case 6: if (gt_get_val(g)) st->edit_flags |= GFX_MF_SCANLINES; else st->edit_flags &= ~GFX_MF_SCANLINES; break;
            case 7: if (gt_get_val(g)) st->edit_flags |= GFX_MF_INTERLACE; else st->edit_flags &= ~GFX_MF_INTERLACE; break;
            case 8: /* Save */
            case 9: { /* Use */
                ULONG mid = st->ids[st->sel], mw = st->w[st->sel], mh = st->h[st->sel];
                UBYTE md = st->edit_d;
                ULONG mf = st->edit_flags;
                BOOL save = (g->GadgetID == 8);
                sm_pref_close(w);
                wb_reconfigure_screen(mid, mw, mh, md, mf, g_wb_prefs.oscan_x, g_wb_prefs.oscan_y);
                save_sm_prefs("ENV:Sys/screenmode.prefs");
                if (save) save_sm_prefs("ENVARC:Sys/screenmode.prefs");
                return;
            }
            case 10: { /* Cancel */
                ULONG oid = st->orig_id, ow = st->orig_w, oh = st->orig_h, ofl = st->orig_flags;
                UBYTE od = st->orig_d; WORD oox = st->orig_ox, ooy = st->orig_oy;
                sm_pref_close(w);
                wb_reconfigure_screen(oid, ow, oh, od, ofl, oox, ooy);
                return;
            }
            default: break;
        }
    }
}

void wb_app_prefs_screenmode(void) {
    sm_pref_st_t *st = (sm_pref_st_t *)wb_zalloc(sizeof(sm_pref_st_t));
    if (!st) return;
    gfx_get_active_mode(&st->orig_id, &st->orig_w, &st->orig_h, &st->orig_d, &st->orig_flags, &st->orig_ox, &st->orig_oy);
    ULONG id = NextDisplayInfo(INVALID_ID);
    while (id != INVALID_ID && st->count < 64) {
        DisplayInfoHandle dh = FindDisplayInfo(id);
        struct NameInfo ni; struct DimensionInfo di;
        wb_memset(&ni, 0, sizeof(ni)); wb_memset(&di, 0, sizeof(di));
        GetDisplayInfoData(dh, (UBYTE *)&ni, sizeof(ni), DTAG_NAME, id);
        GetDisplayInfoData(dh, (UBYTE *)&di, sizeof(di), DTAG_DIMS, id);
        st->ids[st->count] = id;
        st->w[st->count] = (UWORD)(di.Nominal.MaxX - di.Nominal.MinX + 1);
        st->h[st->count] = (UWORD)(di.Nominal.MaxY - di.Nominal.MinY + 1);
        st->max_d[st->count] = di.MaxDepth;
        st->flags[st->count] = gfx_get_mode_flags(id);
        wb_snprintf(st->labels[st->count], sizeof(st->labels[st->count]), "%s (%ux%u)",
                    (const char *)ni.Name, (unsigned)st->w[st->count], (unsigned)st->h[st->count]);
        if (id == st->orig_id) st->sel = st->count;
        st->count++;
        id = NextDisplayInfo(id);
    }
    if (st->sel >= 10) st->page_off = (st->sel / 10) * 10;
    st->edit_d = st->orig_d ? st->orig_d : 32;
    st->edit_flags = st->orig_flags;
    sm_pref_fill_page(st);

    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget ngl = { 16, 40, 444, 120, NULL, NULL, 1, 0, NULL, NULL };
    struct TagItem lt[] = { { GTLV_Labels, (IPTR)st->page_ptrs }, { GTLV_Selected, (IPTR)(st->sel - st->page_off) }, { TAG_DONE, 0 } };
    st->g_list = g = CreateGadgetA(LISTVIEW_KIND, g, &ngl, lt);
    struct NewGadget ngp = { 16, 164, 96, 20, (STRPTR)"Prev Page", NULL, 2, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &ngp, NULL);
    struct NewGadget ngn = { 120, 164, 96, 20, (STRPTR)"Next Page", NULL, 3, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &ngn, NULL);
    struct NewGadget ngd = { 76, 250, 168, 20, (STRPTR)"Depth", NULL, 4, 0, NULL, NULL };
    struct TagItem dt[] = { { GTCY_Labels, (IPTR)g_sm_depth_lbls }, { GTCY_Active, (IPTR)sm_depth_idx(st->edit_d) }, { TAG_DONE, 0 } };
    st->g_dep = g = CreateGadgetA(CYCLE_KIND, g, &ngd, dt);
    struct NewGadget ng43 = { 260, 250, 18, 18, (STRPTR)"4:3", NULL, 5, 0, NULL, NULL };
    struct TagItem t43[] = { { GTCB_Checked, (st->edit_flags & GFX_MF_ASPECT_4_3) ? 1U : 0U }, { TAG_DONE, 0 } };
    st->g_43 = g = CreateGadgetA(CHECKBOX_KIND, g, &ng43, t43);
    struct NewGadget ngsc = { 318, 250, 18, 18, (STRPTR)"Scan", NULL, 6, 0, NULL, NULL };
    struct TagItem tsc[] = { { GTCB_Checked, (st->edit_flags & GFX_MF_SCANLINES) ? 1U : 0U }, { TAG_DONE, 0 } };
    st->g_scan = g = CreateGadgetA(CHECKBOX_KIND, g, &ngsc, tsc);
    struct NewGadget nglc = { 382, 250, 18, 18, (STRPTR)"Lace", NULL, 7, 0, NULL, NULL };
    struct TagItem tlc[] = { { GTCB_Checked, (st->edit_flags & GFX_MF_INTERLACE) ? 1U : 0U }, { TAG_DONE, 0 } };
    st->g_lace = g = CreateGadgetA(CHECKBOX_KIND, g, &nglc, tlc);
    struct NewGadget ngsv = { 16, 286, 90, 22, (STRPTR)"Save", NULL, 8, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &ngsv, NULL);
    struct NewGadget ngu = { 193, 286, 90, 22, (STRPTR)"Use", NULL, 9, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &ngu, NULL);
    struct NewGadget ngc = { 370, 286, 90, 22, (STRPTR)"Cancel", NULL, 10, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &ngc, NULL);
    st->glist = glist;

    struct Screen *scr = intuition_get_wb_screen();
    WORD wx = (scr && scr->Width > 492) ? (WORD)((scr->Width - 476) / 2) : 16;
    WORD wy = (scr && scr->Height > 340) ? (WORD)((scr->Height - 324) / 2) : 24;
    struct TagItem wt[] = {
        { WA_Left, (IPTR)wx }, { WA_Top, (IPTR)wy }, { WA_Width, 490 }, { WA_Height, 336 },
        { WA_Title, (IPTR)"ScreenMode Preferences" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ACTIVATE | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL },
        { WA_Gadgets, (IPTR)glist }, { WA_UserData, (IPTR)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = sm_pref_draw; w->OnEvent = sm_pref_ev; w->OnClose = sm_pref_close; }
    else { FreeGadgets(glist); wb_free(st); }
    intuition_redraw_all();
}
/* ==================== Pointer Prefs ==================== */
static const char *const g_ptr_names[4] = { "AmigaOS 3.1 Arrow", "AmigaOS 3.2 Modern", "Classic OS 1.3", NULL };
typedef struct ptr_st { int orig, cur; struct Gadget *glist; } ptr_st_t;
static void ptr_close(struct Window *w) {
    ptr_st_t *st = (ptr_st_t *)w->UserData; struct Gadget *gl = st ? st->glist : NULL;
    w->UserData = NULL; CloseWindow(w); if (gl) FreeGadgets(gl); if (st) wb_free(st);
}
static void ptr_draw(struct Window *w, struct RastPort *rp) {
    ptr_st_t *st = (ptr_st_t *)w->UserData;
    gfx_fill_rect_argb(rp, 0, 0, w->Width, w->Height, 0xFFBBBBBCU);
    gfx_fill_rect_argb(rp, 224, 14, 52, 42, 0xFF6688BBU);
    gfx_draw_bevel(rp, 224, 14, 52, 42, TRUE, 0xFFFFFFFFU, 0xFF000000U);
    ULONG c = (st && st->cur == 2) ? 0xFFFF8800U : ((st && st->cur == 1) ? 0xFF101828U : 0xFFEE3333U);
    for (int i = 0; i < 16; i++) {
        gfx_fill_rect_argb(rp, 238, 20 + i, (i < 10 ? i + 1 : 6), 1, c);
        if (i > 0 && i < 10) gfx_fill_rect_argb(rp, 238, 20 + i, i, 1, 0xFF000000U);
    }
}
static void ptr_ev(struct Window *w, struct IntuiMessage *m) {
    ptr_st_t *st = (ptr_st_t *)w->UserData;
    if (!st) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { g_wb_prefs.pointer_preset = st->orig; wb_desktop_apply_prefs(); ptr_close(w); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        if (g->GadgetID == 1) { st->cur = (int)(gt_get_val(g) % 3U); g_wb_prefs.pointer_preset = st->cur; wb_desktop_apply_prefs(); intuition_redraw_window(w); }
        else if (g->GadgetID == 2 || g->GadgetID == 3) {
            LONG val = (LONG)st->cur; BOOL sv = (g->GadgetID == 2);
            save_pref_iff("ENV:Sys/pointer.prefs", MAKE_ID('P','N','T','R'), &val, sizeof(val));
            if (sv) save_pref_iff("ENVARC:Sys/pointer.prefs", MAKE_ID('P','N','T','R'), &val, sizeof(val));
            ptr_close(w);
        } else if (g->GadgetID == 4) { g_wb_prefs.pointer_preset = st->orig; wb_desktop_apply_prefs(); ptr_close(w); }
    }
}
void wb_app_prefs_pointer(void) {
    ptr_st_t *st = (ptr_st_t *)wb_zalloc(sizeof(ptr_st_t));
    if (!st) return;
    st->orig = st->cur = g_wb_prefs.pointer_preset % 3;
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget n1 = { 16, 36, 198, 22, NULL, NULL, 1, 0, NULL, NULL };
    struct TagItem t1[] = { { GTCY_Labels, (IPTR)g_ptr_names }, { GTCY_Active, (IPTR)st->cur }, { TAG_DONE, 0 } };
    g = CreateGadgetA(CYCLE_KIND, g, &n1, t1);
    struct NewGadget n2 = { 16, 86, 80, 22, (STRPTR)"Save", NULL, 2, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n2, NULL);
    struct NewGadget n3 = { 108, 86, 80, 22, (STRPTR)"Use", NULL, 3, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n3, NULL);
    struct NewGadget n4 = { 200, 86, 80, 22, (STRPTR)"Cancel", NULL, 4, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &n4, NULL);
    st->glist = glist;
    struct TagItem wt[] = {
        { WA_Left, 300 }, { WA_Top, 200 }, { WA_Width, 310 }, { WA_Height, 138 },
        { WA_Title, (IPTR)"Pointer Preferences" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_ACTIVATE | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL },
        { WA_Gadgets, (IPTR)glist }, { WA_UserData, (IPTR)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = ptr_draw; w->OnEvent = ptr_ev; w->OnClose = ptr_close; }
    else { FreeGadgets(glist); wb_free(st); }
    intuition_redraw_all();
}

/* ==================== Time Prefs ==================== */
typedef struct time_st {
    struct Gadget *glist, *g_yr, *g_mo, *g_dy, *g_hr, *g_mn;
    char msg[64];
} time_st_t;
static void time_close(struct Window *w) {
    time_st_t *st = (time_st_t *)w->UserData; struct Gadget *gl = st ? st->glist : NULL;
    w->UserData = NULL; CloseWindow(w); if (gl) FreeGadgets(gl); if (st) wb_free(st);
}
static void time_draw(struct Window *w, struct RastPort *rp) {
    time_st_t *st = (time_st_t *)w->UserData;
    gfx_fill_rect_argb(rp, 0, 0, w->Width, w->Height, 0xFFBBBBBCU);
    struct ClockData cd; ULONG ep = wb_unix_time();
    Amiga2Date(ep > 252460800U ? ep - 252460800U : 0, &cd);
    char b[64]; wb_snprintf(b, sizeof(b), "Current: %04u-%02u-%02u %02u:%02u:%02u UTC", cd.year, cd.month, cd.mday, cd.hour, cd.min, cd.sec);
    gfx_draw_text_argb(rp, 14, 16, b, -1, 0xFF002255U, 0, FALSE);
    if (st && st->msg[0]) gfx_draw_text_argb(rp, 14, 96, st->msg, -1, 0xFF225522U, 0, FALSE);
}
static void time_ev(struct Window *w, struct IntuiMessage *m) {
    time_st_t *st = (time_st_t *)w->UserData;
    if (!st) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { time_close(w); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        if (g->GadgetID == 6 || g->GadgetID == 7) {
            struct ClockData cd; wb_memset(&cd, 0, sizeof(cd));
            cd.year  = (UWORD)wb_atoi(((struct StringInfo *)st->g_yr->SpecialInfo)->Buffer);
            cd.month = (UWORD)wb_atoi(((struct StringInfo *)st->g_mo->SpecialInfo)->Buffer);
            cd.mday  = (UWORD)wb_atoi(((struct StringInfo *)st->g_dy->SpecialInfo)->Buffer);
            cd.hour  = (UWORD)wb_atoi(((struct StringInfo *)st->g_hr->SpecialInfo)->Buffer);
            cd.min   = (UWORD)wb_atoi(((struct StringInfo *)st->g_mn->SpecialInfo)->Buffer);
            if (cd.year < 1978) cd.year = 2026;
            if (cd.month < 1 || cd.month > 12) cd.month = 1;
            if (cd.mday < 1 || cd.mday > 31) cd.mday = 1;
            ULONG target_unix = Date2Amiga(&cd) + 252460800U;
#ifdef PFS3_FREESTANDING
            int64_t hw = (int64_t)wb_unix_time() - k68_rtc_get_offset();
            int64_t delta = (int64_t)target_unix - hw;
            k68_rtc_set_offset(delta);
            if (g->GadgetID == 6) {
                char ob[32]; wb_snprintf(ob, sizeof(ob), "%lld\n", (long long)delta);
                ensure_pref_dirs("ENVARC:Sys/rtc_offset");
                wb_file_write_all("ENVARC:Sys/rtc_offset", ob, (uint32_t)wb_strlen(ob));
            }
#else
            (void)target_unix;
#endif
            wb_strcpy(st->msg, g->GadgetID == 6 ? "Saved RTC offset." : "Applied RTC offset.");
            intuition_redraw_window(w);
        } else if (g->GadgetID == 8) time_close(w);
    }
}
void wb_app_prefs_time(void) {
    time_st_t *st = (time_st_t *)wb_zalloc(sizeof(time_st_t));
    if (!st) return;
    struct ClockData cd; ULONG ep = wb_unix_time();
    Amiga2Date(ep > 252460800U ? ep - 252460800U : 0, &cd);
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget n1 = { 48, 46, 56, 20, (STRPTR)"Y:", NULL, 1, 0, NULL, NULL };
    struct TagItem t1[] = { { GTIN_Number, cd.year }, { GTIN_MaxChars, 6 }, { TAG_DONE, 0 } };
    st->g_yr = g = CreateGadgetA(INTEGER_KIND, g, &n1, t1);
    struct NewGadget n2 = { 132, 46, 40, 20, (STRPTR)"M:", NULL, 2, 0, NULL, NULL };
    struct TagItem t2[] = { { GTIN_Number, cd.month }, { GTIN_MaxChars, 4 }, { TAG_DONE, 0 } };
    st->g_mo = g = CreateGadgetA(INTEGER_KIND, g, &n2, t2);
    struct NewGadget n3 = { 200, 46, 40, 20, (STRPTR)"D:", NULL, 3, 0, NULL, NULL };
    struct TagItem t3[] = { { GTIN_Number, cd.mday }, { GTIN_MaxChars, 4 }, { TAG_DONE, 0 } };
    st->g_dy = g = CreateGadgetA(INTEGER_KIND, g, &n3, t3);
    struct NewGadget n4 = { 48, 72, 48, 20, (STRPTR)"H:", NULL, 4, 0, NULL, NULL };
    struct TagItem t4[] = { { GTIN_Number, cd.hour }, { GTIN_MaxChars, 4 }, { TAG_DONE, 0 } };
    st->g_hr = g = CreateGadgetA(INTEGER_KIND, g, &n4, t4);
    struct NewGadget n5 = { 132, 72, 48, 20, (STRPTR)"m:", NULL, 5, 0, NULL, NULL };
    struct TagItem t5[] = { { GTIN_Number, cd.min }, { GTIN_MaxChars, 4 }, { TAG_DONE, 0 } };
    st->g_mn = g = CreateGadgetA(INTEGER_KIND, g, &n5, t5);
    struct NewGadget n6 = { 14, 126, 86, 22, (STRPTR)"Save", NULL, 6, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n6, NULL);
    struct NewGadget n7 = { 114, 126, 86, 22, (STRPTR)"Use", NULL, 7, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n7, NULL);
    struct NewGadget n8 = { 214, 126, 86, 22, (STRPTR)"Cancel", NULL, 8, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &n8, NULL);
    st->glist = glist;
    struct TagItem wt[] = {
        { WA_Left, 290 }, { WA_Top, 190 }, { WA_Width, 330 }, { WA_Height, 178 },
        { WA_Title, (IPTR)"Time Preferences" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_ACTIVATE | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL },
        { WA_Gadgets, (IPTR)glist }, { WA_UserData, (IPTR)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = time_draw; w->OnEvent = time_ev; w->OnClose = time_close; }
    else { FreeGadgets(glist); wb_free(st); }
    intuition_redraw_all();
}

/* ==================== Input Prefs ==================== */
typedef struct inp_st {
    char km_names[12][20];
    const char *km_ptrs[13];
    int km_cnt, km_sel;
    int speed, dbl_ms;
    struct Gadget *glist;
} inp_st_t;
static void inp_close(struct Window *w) {
    inp_st_t *st = (inp_st_t *)w->UserData; struct Gadget *gl = st ? st->glist : NULL;
    w->UserData = NULL; CloseWindow(w); if (gl) FreeGadgets(gl); if (st) wb_free(st);
}
static void inp_draw(struct Window *w, struct RastPort *rp) {
    inp_st_t *st = (inp_st_t *)w->UserData;
    gfx_fill_rect_argb(rp, 0, 0, w->Width, w->Height, 0xFFBBBBBCU);
    if (!st) return;
    char b[80]; wb_snprintf(b, sizeof(b), "Mouse Speed: %dx   Double-Click: %d ms", st->speed, st->dbl_ms);
    gfx_draw_text_argb(rp, 14, 106, b, -1, 0xFF002255U, 0, FALSE);
}
static void inp_ev(struct Window *w, struct IntuiMessage *m) {
    inp_st_t *st = (inp_st_t *)w->UserData;
    if (!st) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { inp_close(w); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        if (g->GadgetID == 1) st->km_sel = (int)(gt_get_val(g) % (ULONG)(st->km_cnt ? st->km_cnt : 1));
        else if (g->GadgetID == 2) { st->speed = (int)gt_get_val(g); intuition_redraw_window(w); }
        else if (g->GadgetID == 3) { st->dbl_ms = (int)gt_get_val(g); intuition_redraw_window(w); }
        else if (g->GadgetID == 4 || g->GadgetID == 5) {
            BOOL sv = (g->GadgetID == 4);
            const char *km = st->km_names[st->km_sel];
            g_wb_prefs.mouse_speed = st->speed; g_wb_prefs.dblclick_ms = st->dbl_ms;
            keymap_load_by_name(km);
            wb_desktop_apply_prefs();
            input_disk_t id; wb_memset(&id, 0, sizeof(id));
            id.speed = st->speed; id.dbl_ms = st->dbl_ms; wb_strncpy(id.keymap, km, 31);
            save_pref_iff("ENV:Sys/input.prefs", MAKE_ID('I','N','P','T'), &id, sizeof(id));
            if (sv) save_pref_iff("ENVARC:Sys/input.prefs", MAKE_ID('I','N','P','T'), &id, sizeof(id));
            inp_close(w);
        } else if (g->GadgetID == 6) inp_close(w);
    }
}
void wb_app_prefs_input(void) {
    inp_st_t *st = (inp_st_t *)wb_zalloc(sizeof(inp_st_t));
    if (!st) return;
    st->speed = g_wb_prefs.mouse_speed ? g_wb_prefs.mouse_speed : 1;
    st->dbl_ms = g_wb_prefs.dblclick_ms ? g_wb_prefs.dblclick_ms : 400;
    wb_strcpy(st->km_names[st->km_cnt++], "usa1");
    wb_dirent_t ents[16];
    int n = wb_dir_list("KEYMAPS:", ents, 16);
    for (int i = 0; i < n && st->km_cnt < 12; i++) {
        if (ents[i].is_dir || wb_strstr(ents[i].name, ".info")) continue;
        if (wb_stricmp(ents[i].name, "usa1") == 0) continue;
        wb_strncpy(st->km_names[st->km_cnt++], ents[i].name, 19);
    }
    for (int i = 0; i < st->km_cnt; i++) {
        st->km_ptrs[i] = st->km_names[i];
        if (wb_stricmp(st->km_names[i], keymap_current_name()) == 0) st->km_sel = i;
    }
    st->km_ptrs[st->km_cnt] = NULL;
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget n1 = { 92, 32, 210, 22, (STRPTR)"KeyMap:", NULL, 1, 0, NULL, NULL };
    struct TagItem t1[] = { { GTCY_Labels, (IPTR)st->km_ptrs }, { GTCY_Active, (IPTR)st->km_sel }, { TAG_DONE, 0 } };
    g = CreateGadgetA(CYCLE_KIND, g, &n1, t1);
    struct NewGadget n2 = { 92, 60, 210, 18, (STRPTR)"Speed:", NULL, 2, 0, NULL, NULL };
    struct TagItem t2[] = { { GTSL_Min, 1 }, { GTSL_Max, 4 }, { GTSL_Level, (IPTR)st->speed }, { TAG_DONE, 0 } };
    g = CreateGadgetA(SLIDER_KIND, g, &n2, t2);
    struct NewGadget n3 = { 92, 84, 210, 18, (STRPTR)"DblClk:", NULL, 3, 0, NULL, NULL };
    struct TagItem t3[] = { { GTSL_Min, 150 }, { GTSL_Max, 900 }, { GTSL_Level, (IPTR)st->dbl_ms }, { TAG_DONE, 0 } };
    g = CreateGadgetA(SLIDER_KIND, g, &n3, t3);
    struct NewGadget n4 = { 14, 134, 86, 22, (STRPTR)"Save", NULL, 4, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n4, NULL);
    struct NewGadget n5 = { 116, 134, 86, 22, (STRPTR)"Use", NULL, 5, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n5, NULL);
    struct NewGadget n6 = { 218, 134, 86, 22, (STRPTR)"Cancel", NULL, 6, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &n6, NULL);
    st->glist = glist;
    struct TagItem wt[] = {
        { WA_Left, 280 }, { WA_Top, 185 }, { WA_Width, 336 }, { WA_Height, 186 },
        { WA_Title, (IPTR)"Input Preferences" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_ACTIVATE | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL },
        { WA_Gadgets, (IPTR)glist }, { WA_UserData, (IPTR)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = inp_draw; w->OnEvent = inp_ev; w->OnClose = inp_close; }
    else { FreeGadgets(glist); wb_free(st); }
    intuition_redraw_all();
}

/* ==================== Locale Prefs ==================== */
static const char *const g_locales[7] = { "english_USA", "english_GB", "deutsch", "francais", "espanol", "italiano", NULL };
typedef struct loc_st { int sel; struct Gadget *glist; } loc_st_t;
static void loc_close(struct Window *w) {
    loc_st_t *st = (loc_st_t *)w->UserData; struct Gadget *gl = st ? st->glist : NULL;
    w->UserData = NULL; CloseWindow(w); if (gl) FreeGadgets(gl); if (st) wb_free(st);
}
static void loc_ev(struct Window *w, struct IntuiMessage *m) {
    loc_st_t *st = (loc_st_t *)w->UserData;
    if (!st) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { loc_close(w); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        if (g->GadgetID == 1) st->sel = (int)(gt_get_val(g) % 6U);
        else if (g->GadgetID == 2 || g->GadgetID == 3) {
            BOOL sv = (g->GadgetID == 2);
            wb_strncpy(g_wb_prefs.locale_name, g_locales[st->sel], 31);
            locale_set_default(g_wb_prefs.locale_name);
            char buf[32]; wb_memset(buf, 0, sizeof(buf)); wb_strncpy(buf, g_wb_prefs.locale_name, 31);
            save_pref_iff("ENV:Sys/locale.prefs", MAKE_ID('L','O','C','L'), buf, sizeof(buf));
            if (sv) save_pref_iff("ENVARC:Sys/locale.prefs", MAKE_ID('L','O','C','L'), buf, sizeof(buf));
            loc_close(w);
        } else if (g->GadgetID == 4) loc_close(w);
    }
}
void wb_app_prefs_locale(void) {
    loc_st_t *st = (loc_st_t *)wb_zalloc(sizeof(loc_st_t));
    if (!st) return;
    for (int i = 0; i < 6; i++) if (wb_stricmp(g_locales[i], g_wb_prefs.locale_name) == 0) st->sel = i;
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget n1 = { 84, 34, 198, 22, (STRPTR)"Locale:", NULL, 1, 0, NULL, NULL };
    struct TagItem t1[] = { { GTCY_Labels, (IPTR)g_locales }, { GTCY_Active, (IPTR)st->sel }, { TAG_DONE, 0 } };
    g = CreateGadgetA(CYCLE_KIND, g, &n1, t1);
    struct NewGadget n2 = { 14, 72, 80, 22, (STRPTR)"Save", NULL, 2, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n2, NULL);
    struct NewGadget n3 = { 108, 72, 80, 22, (STRPTR)"Use", NULL, 3, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n3, NULL);
    struct NewGadget n4 = { 202, 72, 80, 22, (STRPTR)"Cancel", NULL, 4, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &n4, NULL);
    st->glist = glist;
    struct TagItem wt[] = {
        { WA_Left, 300 }, { WA_Top, 200 }, { WA_Width, 312 }, { WA_Height, 124 },
        { WA_Title, (IPTR)"Locale Preferences" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_ACTIVATE | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL },
        { WA_Gadgets, (IPTR)glist }, { WA_UserData, (IPTR)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnEvent = loc_ev; w->OnClose = loc_close; }
    else { FreeGadgets(glist); wb_free(st); }
    intuition_redraw_all();
}

/* ==================== IControl / Workbench / ASL / ReAction Prefs ==================== */
typedef struct chk_st {
    BOOL a, b, c;
    BOOL is_wb;
    struct Gadget *glist;
} chk_st_t;
static void chk_close(struct Window *w) {
    chk_st_t *st = (chk_st_t *)w->UserData; struct Gadget *gl = st ? st->glist : NULL;
    w->UserData = NULL; CloseWindow(w); if (gl) FreeGadgets(gl); if (st) wb_free(st);
}
static void chk_ev(struct Window *w, struct IntuiMessage *m) {
    chk_st_t *st = (chk_st_t *)w->UserData;
    if (!st) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { chk_close(w); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        if (g->GadgetID == 1) st->a = (gt_get_val(g) != 0);
        else if (g->GadgetID == 2) st->b = (gt_get_val(g) != 0);
        else if (g->GadgetID == 3) st->c = (gt_get_val(g) != 0);
        else if (g->GadgetID == 4 || g->GadgetID == 5) {
            BOOL sv = (g->GadgetID == 4);
            g_wb_prefs.opaque_drag = st->a;
            g_wb_prefs.show_clock_in_bar = st->b;
            if (st->is_wb) { g_wb_prefs.backdrop = st->c; wb_desktop_set_show_pc_vols(TRUE); }
            else g_wb_prefs.backdrop = st->c;
            ictl_disk_t ic = { (UBYTE)st->a, (UBYTE)st->b, (UBYTE)st->c, 0 };
            ULONG cid = st->is_wb ? MAKE_ID('W','B','P','R') : MAKE_ID('I','C','T','L');
            const char *en = st->is_wb ? "ENV:Sys/workbench.prefs" : "ENV:Sys/icontrol.prefs";
            const char *ea = st->is_wb ? "ENVARC:Sys/workbench.prefs" : "ENVARC:Sys/icontrol.prefs";
            save_pref_iff(en, cid, &ic, sizeof(ic));
            if (sv) save_pref_iff(ea, cid, &ic, sizeof(ic));
            wb_desktop_apply_prefs(); wb_desktop_redraw_all(); chk_close(w);
        } else if (g->GadgetID == 6) chk_close(w);
    }
}
static void open_ic_wb_prefs(BOOL is_wb) {
    chk_st_t *st = (chk_st_t *)wb_zalloc(sizeof(chk_st_t));
    if (!st) return;
    st->a = g_wb_prefs.opaque_drag; st->b = g_wb_prefs.show_clock_in_bar; st->c = g_wb_prefs.backdrop; st->is_wb = is_wb;
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget n1 = { 16, 30, 18, 18, (STRPTR)"Opaque Window Drag", NULL, 1, 0, NULL, NULL };
    struct TagItem t1[] = { { GTCB_Checked, st->a ? 1U : 0U }, { TAG_DONE, 0 } };
    g = CreateGadgetA(CHECKBOX_KIND, g, &n1, t1);
    struct NewGadget n2 = { 16, 54, 18, 18, (STRPTR)"Show Clock in Bar", NULL, 2, 0, NULL, NULL };
    struct TagItem t2[] = { { GTCB_Checked, st->b ? 1U : 0U }, { TAG_DONE, 0 } };
    g = CreateGadgetA(CHECKBOX_KIND, g, &n2, t2);
    struct NewGadget n3 = { 16, 78, 18, 18, (STRPTR)"Backdrop Desktop", NULL, 3, 0, NULL, NULL };
    struct TagItem t3[] = { { GTCB_Checked, st->c ? 1U : 0U }, { TAG_DONE, 0 } };
    g = CreateGadgetA(CHECKBOX_KIND, g, &n3, t3);
    struct NewGadget n4 = { 14, 112, 80, 22, (STRPTR)"Save", NULL, 4, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n4, NULL);
    struct NewGadget n5 = { 106, 112, 80, 22, (STRPTR)"Use", NULL, 5, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n5, NULL);
    struct NewGadget n6 = { 198, 112, 80, 22, (STRPTR)"Cancel", NULL, 6, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &n6, NULL);
    st->glist = glist;
    struct TagItem wt[] = {
        { WA_Left, 300 }, { WA_Top, 195 }, { WA_Width, 308 }, { WA_Height, 164 },
        { WA_Title, (IPTR)(is_wb ? "Workbench Preferences" : "IControl Preferences") },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_ACTIVATE | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL },
        { WA_Gadgets, (IPTR)glist }, { WA_UserData, (IPTR)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnEvent = chk_ev; w->OnClose = chk_close; }
    else { FreeGadgets(glist); wb_free(st); }
    intuition_redraw_all();
}
void wb_app_prefs_icontrol(void)  { open_ic_wb_prefs(FALSE); }
void wb_app_prefs_workbench(void) { open_ic_wb_prefs(TRUE); }
static void pref_msg(const char *t, const char *m) {
    struct EasyStruct es = { sizeof(es), 0, (STRPTR)t, (STRPTR)m, (STRPTR)"OK" };
    EasyRequestArgs(NULL, &es, NULL, NULL);
}
static const char *const g_prn_drivers[11] = {
    "Graphics PDF (Default)",
    "Generic ESC/P2",
    "PostScript PS",
    "Raw Text / USB",
    "Epson ESC/P2 (USB/WiFi)",
    "Epson ESC/P-R (WiFi)",
    "HP PCL 3 / GUI",
    "HP PCL 5c / PJL",
    "Canon BJ/BJC/PIXMA",
    "Canon AirPrint PWG",
    NULL
};
static const char *const g_prn_transports[6] = {
    "File / Spool",
    "USB Printer",
    "WiFi IPP/2.0",
    "WiFi Raw 9100",
    "WiFi Canon BJNP",
    NULL
};
static const char *const g_prn_colors[4]  = { "Colour (Auto RGB/Mono)", "Mono (8-bit Gray)", "Mono (1-bit B&W)", NULL };
static const char *const g_prn_dithers[4] = { "Ordered (Bayer 4x4)", "Threshold (50%)", "Halftone (Cluster)", NULL };
static const char *const g_prn_papers[4]  = { "A4 (210x297mm)", "US Letter", "Fanfold", NULL };
static const char *const g_prn_orients[3] = { "Portrait", "Landscape", NULL };
static const char *const g_prn_quals[3]   = { "Draft (150 DPI)", "Letter / High", NULL };
static const char *const g_prn_margins[5] = { "0.25\" (18pt)", "0.50\" (36pt)", "0.75\" (54pt)", "1.00\" (72pt)", NULL };
static const char *const g_prn_copies[6]  = { "1", "2", "3", "4", "5", NULL };
static const uint8_t g_margin_vals[4] = { 18, 36, 54, 72 };

static k68_prn_prefs_t g_prn_edit;
static char            g_prn_port_str[12] = "631";
static struct Window  *g_prn_win = NULL;
static struct Gadget  *g_prn_g_drv = NULL, *g_prn_g_trn = NULL, *g_prn_g_port = NULL;
static struct Gadget  *g_prn_g_path = NULL, *g_prn_g_uri = NULL, *g_prn_g_prev = NULL;
static struct Gadget  *g_prn_g_col = NULL, *g_prn_g_dit = NULL, *g_prn_g_pap = NULL;
static struct Gadget  *g_prn_g_ori = NULL, *g_prn_g_qua = NULL, *g_prn_g_mar = NULL, *g_prn_g_cpy = NULL;

static int prn_margin_idx(uint8_t pt) {
    if (pt <= 24) return 0;
    if (pt <= 45) return 1;
    if (pt <= 63) return 2;
    return 3;
}

static void prn_sync_strings_from_gadgets(void) {
    if (g_prn_g_path && g_prn_g_path->SpecialInfo) {
        struct StringInfo *si = (struct StringInfo *)g_prn_g_path->SpecialInfo;
        if (si->Buffer) {
            if (g_prn_edit.transport >= PRN_TRANS_WIFI_IPP) {
                wb_strncpy(g_prn_edit.net_host, si->Buffer, sizeof(g_prn_edit.net_host) - 1);
                g_prn_edit.net_host[sizeof(g_prn_edit.net_host) - 1] = '\0';
            } else if (si->Buffer[0]) {
                wb_strncpy(g_prn_edit.output_path, si->Buffer, sizeof(g_prn_edit.output_path) - 1);
                g_prn_edit.output_path[sizeof(g_prn_edit.output_path) - 1] = '\0';
            }
        }
    }
    if (g_prn_g_port && g_prn_g_port->SpecialInfo) {
        struct StringInfo *si = (struct StringInfo *)g_prn_g_port->SpecialInfo;
        if (si->Buffer && si->Buffer[0]) {
            int p = wb_atoi(si->Buffer);
            if (p > 0 && p < 65536) g_prn_edit.net_port = (uint16_t)p;
        }
    }
    if (g_prn_g_uri && g_prn_g_uri->SpecialInfo) {
        struct StringInfo *si = (struct StringInfo *)g_prn_g_uri->SpecialInfo;
        if (si->Buffer && si->Buffer[0]) {
            wb_strncpy(g_prn_edit.ipp_path, si->Buffer, sizeof(g_prn_edit.ipp_path) - 1);
            g_prn_edit.ipp_path[sizeof(g_prn_edit.ipp_path) - 1] = '\0';
        }
    }
}

static void prn_refresh_all_gadgets(struct Window *w) {
    const char *path_or_host = (g_prn_edit.transport >= PRN_TRANS_WIFI_IPP)
                               ? g_prn_edit.net_host : g_prn_edit.output_path;
    wb_snprintf(g_prn_port_str, sizeof(g_prn_port_str), "%u",
                (unsigned)(g_prn_edit.net_port ? g_prn_edit.net_port : PRN_PORT_IPP));
    if (g_prn_g_drv) { struct TagItem t[] = { { GTCY_Active, g_prn_edit.driver_mode <= PRN_DRV_MAX ? g_prn_edit.driver_mode : 0 }, { TAG_DONE, 0 } }; GT_SetGadgetAttrsA(g_prn_g_drv, w, NULL, t); }
    if (g_prn_g_trn) { struct TagItem t[] = { { GTCY_Active, g_prn_edit.transport <= PRN_TRANS_MAX ? g_prn_edit.transport : 0 }, { TAG_DONE, 0 } }; GT_SetGadgetAttrsA(g_prn_g_trn, w, NULL, t); }
    if (g_prn_g_port) { struct TagItem t[] = { { GTST_String, (ULONG)(uintptr_t)g_prn_port_str }, { TAG_DONE, 0 } }; GT_SetGadgetAttrsA(g_prn_g_port, w, NULL, t); }
    if (g_prn_g_path) { struct TagItem t[] = { { GTST_String, (ULONG)(uintptr_t)path_or_host }, { TAG_DONE, 0 } }; GT_SetGadgetAttrsA(g_prn_g_path, w, NULL, t); }
    if (g_prn_g_uri) { struct TagItem t[] = { { GTST_String, (ULONG)(uintptr_t)g_prn_edit.ipp_path }, { TAG_DONE, 0 } }; GT_SetGadgetAttrsA(g_prn_g_uri, w, NULL, t); }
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

    /* Group 1: Driver & Connection */
    gfx_draw_bevel(rp, 8, 10, iw - 16, 126, TRUE, 0xFFFFFFFFU, 0xFF333333U);
    gfx_fill_rect_argb(rp, 16, 4, 168, 13, 0xFFBBBBBCU);
    gfx_draw_text_argb(rp, 20, 14, "Driver & Connection", -1, 0xFF102850U, 0, FALSE);

    /* Group 2: Graphics & Page Setup */
    gfx_draw_bevel(rp, 8, 148, iw - 16, 152, TRUE, 0xFFFFFFFFU, 0xFF333333U);
    gfx_fill_rect_argb(rp, 16, 142, 178, 13, 0xFFBBBBBCU);
    gfx_draw_text_argb(rp, 20, 152, "Graphics & Page Setup", -1, 0xFF102850U, 0, FALSE);

    /* Status bar */
    uint32_t tb = 0, jb = 0; bool redir = false;
    prn_get_stats(&tb, &jb, &redir);
    gfx_fill_rect_argb(rp, 8, ih - 26, iw - 16, 20, 0xFF2B4C7EU);
    char sb[160];
    wb_snprintf(sb, sizeof(sb), "%s | %s | jobs=%u | %u B",
                prn_vendor_driver_name(g_prn_edit.driver_mode),
                prn_vendor_transport_name(g_prn_edit.transport), jb, tb);
    gfx_draw_text_argb(rp, 14, ih - 12, sb, -1, 0xFFFFFFFFU, 0, FALSE);
}

static void prn_pref_ev(struct Window *w, struct IntuiMessage *m) {
    if (m->Class == IDCMP_CLOSEWINDOW) { prn_pref_close(w); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        switch (g->GadgetID) {
            case 1: g_prn_edit.driver_mode = (uint8_t)gt_get_val(g); intuition_redraw_all(); break;
            case 17: {
                prn_sync_strings_from_gadgets();
                g_prn_edit.transport = (uint8_t)gt_get_val(g);
                if (g_prn_edit.transport == PRN_TRANS_WIFI_IPP) g_prn_edit.net_port = PRN_PORT_IPP;
                else if (g_prn_edit.transport == PRN_TRANS_WIFI_RAW9100) g_prn_edit.net_port = PRN_PORT_RAW9100;
                else if (g_prn_edit.transport == PRN_TRANS_WIFI_BJNP) g_prn_edit.net_port = PRN_PORT_BJNP;
                prn_refresh_all_gadgets(w);
                break;
            }
            case 18:
            case 20:
            case 2: prn_sync_strings_from_gadgets(); break;
            case 3: {
                if (g_prn_edit.transport >= PRN_TRANS_WIFI_IPP) {
                    prn_sync_strings_from_gadgets();
                    pref_msg("WiFi Printer Host", "Enter printer IPv4/hostname in Out/Host, then click Probe.");
                    break;
                }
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
            case 19: { /* Probe */
                prn_sync_strings_from_gadgets();
                if (g_prn_edit.transport == PRN_TRANS_USB) {
                    prn_discovered_t udev;
                    char msg[256];
                    if (prn_usb_query_device(&udev) == 0) {
                        wb_snprintf(msg, sizeof(msg), "%s vid=%04X pid=%04X rec=%s\n%s",
                                    prn_vendor_name(udev.vendor), (unsigned)udev.usb_vid, (unsigned)udev.usb_pid,
                                    prn_vendor_driver_name(udev.rec_driver), udev.model[0] ? udev.model : udev.raw_id);
                        g_prn_edit.driver_mode = udev.rec_driver;
                        prn_refresh_all_gadgets(w);
                    } else {
                        wb_strncpy(msg, "No USB printer responded.", sizeof(msg) - 1);
                    }
                    pref_msg("USB Probe", msg);
                } else if (g_prn_edit.net_host[0]) {
                    prn_ipp_status_t ist;
                    char msg[256];
                    if (g_prn_edit.transport == PRN_TRANS_WIFI_BJNP) {
                        prn_discovered_t bdev;
                        if (prn_wifi_bjnp_query(g_prn_edit.net_host, g_prn_edit.net_port, &bdev) == 0) {
                            wb_snprintf(msg, sizeof(msg), "Canon BJNP OK: %s (%s:%u)", bdev.model, bdev.host, (unsigned)bdev.port);
                        } else wb_snprintf(msg, sizeof(msg), "Canon BJNP probe failed: %s:%u", g_prn_edit.net_host, (unsigned)g_prn_edit.net_port);
                    } else if (prn_wifi_ipp_query(g_prn_edit.net_host, g_prn_edit.net_port, g_prn_edit.ipp_path, &ist) == 0) {
                        wb_snprintf(msg, sizeof(msg), "IPP OK: %s (state=%u)\n%s",
                                    ist.make_model[0] ? ist.make_model : ist.printer_name,
                                    (unsigned)ist.printer_state, ist.doc_formats);
                    } else {
                        wb_snprintf(msg, sizeof(msg), "No IPP response from %s:%u%s",
                                    g_prn_edit.net_host, (unsigned)g_prn_edit.net_port, g_prn_edit.ipp_path);
                    }
                    pref_msg("WiFi Probe", msg);
                } else {
                    pref_msg("Printer Probe", "Select USB or enter a WiFi printer IP in Out/Host.");
                }
                break;
            }
            case 21: { /* Discover */
                prn_sync_strings_from_gadgets();
                prn_discovered_t devs[6];
                int n = prn_discover_all(g_prn_edit.net_host, devs, 6);
                char msg[384];
                if (n <= 0) {
                    wb_strncpy(msg, "No USB or WiFi printers discovered.", sizeof(msg) - 1);
                } else {
                    int off = wb_snprintf(msg, sizeof(msg), "Found %d printer(s):\n", n);
                    for (int i = 0; i < n && off < (int)sizeof(msg) - 64; i++) {
                        off += wb_snprintf(msg + off, sizeof(msg) - (size_t)off,
                                           "- %s %s %s (%s)\n",
                                           prn_vendor_transport_name(devs[i].transport),
                                           prn_vendor_name(devs[i].vendor),
                                           devs[i].model[0] ? devs[i].model : devs[i].host,
                                           prn_vendor_driver_name(devs[i].rec_driver));
                    }
                    g_prn_edit.driver_mode = devs[0].rec_driver;
                    g_prn_edit.transport = devs[0].transport;
                    if (devs[0].port) g_prn_edit.net_port = devs[0].port;
                    if (devs[0].transport >= PRN_TRANS_WIFI_IPP && devs[0].host[0]) {
                        wb_strncpy(g_prn_edit.net_host, devs[0].host, sizeof(g_prn_edit.net_host) - 1);
                    }
                    if (devs[0].uri_path[0]) wb_strncpy(g_prn_edit.ipp_path, devs[0].uri_path, sizeof(g_prn_edit.ipp_path) - 1);
                    prn_refresh_all_gadgets(w);
                }
                pref_msg("Discover Printers", msg);
                break;
            }
            case 4: g_prn_edit.preview = gt_get_val(g) ? 1 : 0; break;
            case 5: g_prn_edit.color_mode = (uint8_t)gt_get_val(g); break;
            case 6: g_prn_edit.dither_mode = (uint8_t)gt_get_val(g); break;
            case 7: g_prn_edit.paper_size = (uint8_t)gt_get_val(g); break;
            case 8: g_prn_edit.orientation = (uint8_t)gt_get_val(g); break;
            case 9: g_prn_edit.quality = (uint8_t)gt_get_val(g); break;
            case 10: g_prn_edit.margin_pt = g_margin_vals[gt_get_val(g) & 3]; break;
            case 11: g_prn_edit.copies = (uint8_t)((gt_get_val(g) % 5) + 1); break;
            case 12: { /* Test Page — always open Preview & Output Settings before printing */
                prn_sync_strings_from_gadgets();
                prn_set_prefs(&g_prn_edit);
                wb_app_print_requester(NULL, NULL, 0, 0, "Printer Test Page", &g_prn_edit, TRUE, FALSE);
                break;
            }
            case 13: /* Save */
                prn_sync_strings_from_gadgets();
                prn_set_prefs(&g_prn_edit);
                save_pref_iff("ENVARC:Sys/printer.prefs", MAKE_ID('P','R','N','T'), &g_prn_edit, (ULONG)sizeof(g_prn_edit));
                wb_desktop_set_status("Saved Printer Preferences to ENVARC:Sys/printer.prefs");
                prn_pref_close(w);
                break;
            case 14: /* Use */
                prn_sync_strings_from_gadgets();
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
    wb_snprintf(g_prn_port_str, sizeof(g_prn_port_str), "%u",
                (unsigned)(g_prn_edit.net_port ? g_prn_edit.net_port : PRN_PORT_IPP));
    const char *path_or_host = (g_prn_edit.transport >= PRN_TRANS_WIFI_IPP)
                               ? g_prn_edit.net_host : g_prn_edit.output_path;

    struct Gadget *glist = NULL, *g = CreateContext(&glist);

    /* Group 1: Driver & Connection */
    struct NewGadget n1 = { 108, 42, 380, 20, (STRPTR)"Driver:", NULL, 1, 0, NULL, NULL };
    struct TagItem t1[] = { { GTCY_Labels, (ULONG)(uintptr_t)g_prn_drivers }, { GTCY_Active, g_prn_edit.driver_mode <= PRN_DRV_MAX ? g_prn_edit.driver_mode : 0 }, { TAG_DONE, 0 } };
    g_prn_g_drv = g = CreateGadgetA(CYCLE_KIND, g, &n1, t1);

    struct NewGadget n17 = { 108, 68, 228, 20, (STRPTR)"Transport:", NULL, 17, 0, NULL, NULL };
    struct TagItem t17[] = { { GTCY_Labels, (ULONG)(uintptr_t)g_prn_transports }, { GTCY_Active, g_prn_edit.transport <= PRN_TRANS_MAX ? g_prn_edit.transport : 0 }, { TAG_DONE, 0 } };
    g_prn_g_trn = g = CreateGadgetA(CYCLE_KIND, g, &n17, t17);

    struct NewGadget n18 = { 404, 68, 84, 20, (STRPTR)"Port:", NULL, 18, 0, NULL, NULL };
    struct TagItem t18[] = { { GTST_String, (ULONG)(uintptr_t)g_prn_port_str }, { GTST_MaxChars, 6 }, { TAG_DONE, 0 } };
    g_prn_g_port = g = CreateGadgetA(STRING_KIND, g, &n18, t18);

    struct NewGadget n2 = { 108, 94, 294, 20, (STRPTR)"Out/Host:", NULL, 2, 0, NULL, NULL };
    struct TagItem t2[] = { { GTST_String, (ULONG)(uintptr_t)path_or_host }, { GTST_MaxChars, 127 }, { TAG_DONE, 0 } };
    g_prn_g_path = g = CreateGadgetA(STRING_KIND, g, &n2, t2);

    struct NewGadget n3 = { 406, 94, 30, 20, (STRPTR)"...", NULL, 3, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n3, NULL);

    struct NewGadget n19 = { 440, 94, 48, 20, (STRPTR)"Probe", NULL, 19, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n19, NULL);

    struct NewGadget n20 = { 108, 120, 210, 20, (STRPTR)"IPP URI:", NULL, 20, 0, NULL, NULL };
    struct TagItem t20[] = { { GTST_String, (ULONG)(uintptr_t)g_prn_edit.ipp_path }, { GTST_MaxChars, 63 }, { TAG_DONE, 0 } };
    g_prn_g_uri = g = CreateGadgetA(STRING_KIND, g, &n20, t20);

    struct NewGadget n4 = { 336, 121, 20, 18, (STRPTR)"Show Preview", NULL, 4, 0, NULL, NULL };
    struct TagItem t4[] = { { GTCB_Checked, g_prn_edit.preview ? 1 : 0 }, { TAG_DONE, 0 } };
    g_prn_g_prev = g = CreateGadgetA(CHECKBOX_KIND, g, &n4, t4);

    /* Group 2: Graphics & Page Setup */
    struct NewGadget n5 = { 108, 180, 380, 20, (STRPTR)"Color:", NULL, 5, 0, NULL, NULL };
    struct TagItem t5[] = { { GTCY_Labels, (ULONG)(uintptr_t)g_prn_colors }, { GTCY_Active, g_prn_edit.color_mode <= 2 ? g_prn_edit.color_mode : 0 }, { TAG_DONE, 0 } };
    g_prn_g_col = g = CreateGadgetA(CYCLE_KIND, g, &n5, t5);

    struct NewGadget n6 = { 108, 206, 380, 20, (STRPTR)"Dither:", NULL, 6, 0, NULL, NULL };
    struct TagItem t6[] = { { GTCY_Labels, (ULONG)(uintptr_t)g_prn_dithers }, { GTCY_Active, g_prn_edit.dither_mode <= 2 ? g_prn_edit.dither_mode : 0 }, { TAG_DONE, 0 } };
    g_prn_g_dit = g = CreateGadgetA(CYCLE_KIND, g, &n6, t6);

    struct NewGadget n7 = { 108, 232, 164, 20, (STRPTR)"Paper:", NULL, 7, 0, NULL, NULL };
    struct TagItem t7[] = { { GTCY_Labels, (ULONG)(uintptr_t)g_prn_papers }, { GTCY_Active, g_prn_edit.paper_size <= 2 ? g_prn_edit.paper_size : 0 }, { TAG_DONE, 0 } };
    g_prn_g_pap = g = CreateGadgetA(CYCLE_KIND, g, &n7, t7);

    struct NewGadget n8 = { 344, 232, 144, 20, (STRPTR)"Orient:", NULL, 8, 0, NULL, NULL };
    struct TagItem t8[] = { { GTCY_Labels, (ULONG)(uintptr_t)g_prn_orients }, { GTCY_Active, g_prn_edit.orientation ? 1 : 0 }, { TAG_DONE, 0 } };
    g_prn_g_ori = g = CreateGadgetA(CYCLE_KIND, g, &n8, t8);

    struct NewGadget n9 = { 108, 258, 164, 20, (STRPTR)"Quality:", NULL, 9, 0, NULL, NULL };
    struct TagItem t9[] = { { GTCY_Labels, (ULONG)(uintptr_t)g_prn_quals }, { GTCY_Active, g_prn_edit.quality ? 1 : 0 }, { TAG_DONE, 0 } };
    g_prn_g_qua = g = CreateGadgetA(CYCLE_KIND, g, &n9, t9);

    struct NewGadget n10 = { 344, 258, 144, 20, (STRPTR)"Margin:", NULL, 10, 0, NULL, NULL };
    struct TagItem t10[] = { { GTCY_Labels, (ULONG)(uintptr_t)g_prn_margins }, { GTCY_Active, (ULONG)prn_margin_idx(g_prn_edit.margin_pt) }, { TAG_DONE, 0 } };
    g_prn_g_mar = g = CreateGadgetA(CYCLE_KIND, g, &n10, t10);

    struct NewGadget n11 = { 108, 284, 110, 20, (STRPTR)"Copies:", NULL, 11, 0, NULL, NULL };
    struct TagItem t11[] = { { GTCY_Labels, (ULONG)(uintptr_t)g_prn_copies }, { GTCY_Active, (g_prn_edit.copies >= 1 && g_prn_edit.copies <= 5) ? (ULONG)(g_prn_edit.copies - 1) : 0 }, { TAG_DONE, 0 } };
    g_prn_g_cpy = g = CreateGadgetA(CYCLE_KIND, g, &n11, t11);

    /* Action Buttons */
    struct NewGadget nb0 = { 14, 328, 78, 22, (STRPTR)"Discover", NULL, 21, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &nb0, NULL);
    struct NewGadget nb1 = { 98, 328, 82, 22, (STRPTR)"Test Page", NULL, 12, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &nb1, NULL);
    struct NewGadget nb2 = { 186, 328, 68, 22, (STRPTR)"Save", NULL, 13, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &nb2, NULL);
    struct NewGadget nb3 = { 260, 328, 68, 22, (STRPTR)"Use", NULL, 14, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &nb3, NULL);
    struct NewGadget nb4 = { 334, 328, 72, 22, (STRPTR)"Reset", NULL, 15, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &nb4, NULL);
    struct NewGadget nb5 = { 412, 328, 82, 22, (STRPTR)"Cancel", NULL, 16, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &nb5, NULL);

    struct TagItem wt[] = {
        { WA_Left, 210 }, { WA_Top, 68 }, { WA_Width, 530 }, { WA_Height, 412 },
        { WA_Title, (ULONG)(uintptr_t)"Printer Preferences" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ACTIVATE | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL },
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
typedef struct oscan_st {
    WORD ox, oy, orig_ox, orig_oy;
    ULONG bc, orig_bc;
    struct Gadget *glist, *g_ox, *g_oy, *g_bc;
} oscan_st_t;
static const char *const g_border_names[5] = { "CRT Black", "Amiga Blue", "WB Grey", "Amber", NULL };
static const ULONG g_border_cols[4] = { 0xFF0A0C10U, 0xFF0055AAU, 0xFF777777U, 0xFFCC7700U };
static int oscan_bc_idx(ULONG c) {
    for (int i = 0; i < 4; i++) if (g_border_cols[i] == c) return i;
    return 0;
}
static void save_oscan_prefs(const char *path) {
    oscan_disk_t od = { g_wb_prefs.oscan_x, g_wb_prefs.oscan_y, g_wb_prefs.border_color };
    save_pref_iff(path, MAKE_ID('O','S','C','N'), &od, (ULONG)sizeof(od));
}
static void oscan_close(struct Window *w) {
    oscan_st_t *st = (oscan_st_t *)w->UserData;
    struct Gadget *gl = st ? st->glist : NULL;
    w->UserData = NULL;
    CloseWindow(w);
    if (gl) FreeGadgets(gl);
    if (st) wb_free(st);
}
static void oscan_draw(struct Window *w, struct RastPort *rp) {
    oscan_st_t *st = (oscan_st_t *)w->UserData;
    LONG iw = w->Width - w->BorderLeft - w->BorderRight;
    LONG ih = w->Height - w->BorderTop - w->BorderBottom;
    gfx_fill_rect_argb(rp, 0, 0, iw, ih, 0xFFBBBBBCU);
    if (!st) return;
    char b[96];
    wb_snprintf(b, sizeof(b), "Margin X: %d px   Margin Y: %d px", (int)st->ox, (int)st->oy);
    gfx_draw_text_argb(rp, 16, 128, b, -1, 0xFF102850U, 0, FALSE);
}
static void oscan_ev(struct Window *w, struct IntuiMessage *m) {
    oscan_st_t *st = (oscan_st_t *)w->UserData;
    if (!st) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { oscan_close(w); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        if (g->GadgetID == 1) { st->ox = (WORD)gt_get_val(g); intuition_redraw_window(w); }
        else if (g->GadgetID == 2) { st->oy = (WORD)gt_get_val(g); intuition_redraw_window(w); }
        else if (g->GadgetID == 3) { st->bc = g_border_cols[gt_get_val(g) & 3U]; }
        else if (g->GadgetID == 4 || g->GadgetID == 5) {
            WORD ox = st->ox, oy = st->oy; ULONG bc = st->bc; BOOL sv = (g->GadgetID == 4);
            oscan_close(w);
            g_wb_prefs.oscan_x = ox; g_wb_prefs.oscan_y = oy; g_wb_prefs.border_color = bc;
            ULONG fl = g_wb_prefs.scr_flags;
            if (ox > 0 || oy > 0) fl |= GFX_MF_OVERSCAN; else fl &= ~GFX_MF_OVERSCAN;
            wb_reconfigure_screen(g_wb_prefs.mode_id, g_wb_prefs.scr_w, g_wb_prefs.scr_h, g_wb_prefs.scr_depth, fl, ox, oy);
            save_oscan_prefs("ENV:Sys/overscan.prefs");
            if (sv) save_oscan_prefs("ENVARC:Sys/overscan.prefs");
        } else if (g->GadgetID == 6) {
            oscan_close(w);
        }
    }
}
void wb_app_prefs_overscan(void) {
    oscan_st_t *st = (oscan_st_t *)wb_zalloc(sizeof(oscan_st_t));
    if (!st) return;
    st->ox = st->orig_ox = g_wb_prefs.oscan_x;
    st->oy = st->orig_oy = g_wb_prefs.oscan_y;
    st->bc = st->orig_bc = g_wb_prefs.border_color;
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget n1 = { 104, 34, 210, 20, (STRPTR)"Border X:", NULL, 1, 0, NULL, NULL };
    struct TagItem t1[] = { { GTSL_Min, 0 }, { GTSL_Max, 64 }, { GTSL_Level, (IPTR)st->ox }, { TAG_DONE, 0 } };
    st->g_ox = g = CreateGadgetA(SLIDER_KIND, g, &n1, t1);
    struct NewGadget n2 = { 104, 62, 210, 20, (STRPTR)"Border Y:", NULL, 2, 0, NULL, NULL };
    struct TagItem t2[] = { { GTSL_Min, 0 }, { GTSL_Max, 64 }, { GTSL_Level, (IPTR)st->oy }, { TAG_DONE, 0 } };
    st->g_oy = g = CreateGadgetA(SLIDER_KIND, g, &n2, t2);
    struct NewGadget n3 = { 104, 90, 210, 22, (STRPTR)"Color:", NULL, 3, 0, NULL, NULL };
    struct TagItem t3[] = { { GTCY_Labels, (IPTR)g_border_names }, { GTCY_Active, (IPTR)oscan_bc_idx(st->bc) }, { TAG_DONE, 0 } };
    st->g_bc = g = CreateGadgetA(CYCLE_KIND, g, &n3, t3);
    struct NewGadget n4 = { 16, 158, 90, 22, (STRPTR)"Save", NULL, 4, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n4, NULL);
    struct NewGadget n5 = { 126, 158, 90, 22, (STRPTR)"Use", NULL, 5, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n5, NULL);
    struct NewGadget n6 = { 236, 158, 90, 22, (STRPTR)"Cancel", NULL, 6, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &n6, NULL);
    st->glist = glist;
    struct TagItem wt[] = {
        { WA_Left, 280 }, { WA_Top, 180 }, { WA_Width, 356 }, { WA_Height, 210 },
        { WA_Title, (IPTR)"Overscan Preferences" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ACTIVATE | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL },
        { WA_Gadgets, (IPTR)glist }, { WA_UserData, (IPTR)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = oscan_draw; w->OnEvent = oscan_ev; w->OnClose = oscan_close; }
    else { FreeGadgets(glist); wb_free(st); }
    intuition_redraw_all();
}

/* ==================== Sound Prefs ==================== */
typedef struct snd_st { int freq, dur; struct Gadget *glist; } snd_st_t;
static void snd_close(struct Window *w) {
    snd_st_t *st = (snd_st_t *)w->UserData; struct Gadget *gl = st ? st->glist : NULL;
    w->UserData = NULL; CloseWindow(w); if (gl) FreeGadgets(gl); if (st) wb_free(st);
}
static void snd_draw(struct Window *w, struct RastPort *rp) {
    snd_st_t *st = (snd_st_t *)w->UserData;
    gfx_fill_rect_argb(rp, 0, 0, w->Width, w->Height, 0xFFBBBBBCU);
    if (!st) return;
    char b[64]; wb_snprintf(b, sizeof(b), "Beep: %d Hz  |  %d ms  (Intel HDA)", st->freq, st->dur);
    gfx_draw_text_argb(rp, 14, 78, b, -1, 0xFF002255U, 0, FALSE);
}
static void snd_play_beep(int freq, int dur_ms) {
    const ULONG rate = 11025U;
    ULONG len = (rate * (ULONG)(dur_ms > 20 ? dur_ms : 120)) / 1000U;
    if (len > 8192U) len = 8192U;
    UBYTE *pcm = (UBYTE *)wb_malloc(len);
    if (!pcm) return;
    ULONG phase = 0, step = ((ULONG)(freq > 100 ? freq : 880) * 65536U) / rate;
    for (ULONG i = 0; i < len; i++) {
        phase += step;
        pcm[i] = (phase & 0x8000U) ? 196 : 60;
    }
    dt_object_t dto; wb_memset(&dto, 0, sizeof(dto));
    dto.dt_GroupID = GID_SOUND; dto.pcm_samples = pcm; dto.pcm_len = len; dto.pcm_rate = rate; dto.pcm_bits = 8;
    dt_play_sound(&dto);
    wb_free(pcm);
}
static void snd_ev(struct Window *w, struct IntuiMessage *m) {
    snd_st_t *st = (snd_st_t *)w->UserData;
    if (!st) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { snd_close(w); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        if (g->GadgetID == 1) { st->freq = (int)gt_get_val(g); intuition_redraw_window(w); }
        else if (g->GadgetID == 2) { st->dur = (int)gt_get_val(g); intuition_redraw_window(w); }
        else if (g->GadgetID == 3) { snd_play_beep(st->freq, st->dur); }
        else if (g->GadgetID == 4 || g->GadgetID == 5) {
            BOOL sv = (g->GadgetID == 4);
            g_wb_prefs.beep_freq_hz = st->freq; g_wb_prefs.beep_ms = st->dur;
            sound_disk_t sd = { st->freq, st->dur };
            save_pref_iff("ENV:Sys/sound.prefs", MAKE_ID('S','O','N','D'), &sd, sizeof(sd));
            if (sv) save_pref_iff("ENVARC:Sys/sound.prefs", MAKE_ID('S','O','N','D'), &sd, sizeof(sd));
            snd_close(w);
        } else if (g->GadgetID == 6) snd_close(w);
    }
}
void wb_app_prefs_sound(void) {
    snd_st_t *st = (snd_st_t *)wb_zalloc(sizeof(snd_st_t));
    if (!st) return;
    st->freq = g_wb_prefs.beep_freq_hz ? g_wb_prefs.beep_freq_hz : 880;
    st->dur  = g_wb_prefs.beep_ms ? g_wb_prefs.beep_ms : 120;
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget n1 = { 84, 30, 224, 18, (STRPTR)"Pitch:", NULL, 1, 0, NULL, NULL };
    struct TagItem t1[] = { { GTSL_Min, 220 }, { GTSL_Max, 1760 }, { GTSL_Level, (IPTR)st->freq }, { TAG_DONE, 0 } };
    g = CreateGadgetA(SLIDER_KIND, g, &n1, t1);
    struct NewGadget n2 = { 84, 54, 224, 18, (STRPTR)"Dur:", NULL, 2, 0, NULL, NULL };
    struct TagItem t2[] = { { GTSL_Min, 40 }, { GTSL_Max, 500 }, { GTSL_Level, (IPTR)st->dur }, { TAG_DONE, 0 } };
    g = CreateGadgetA(SLIDER_KIND, g, &n2, t2);
    struct NewGadget n3 = { 14, 108, 76, 22, (STRPTR)"Test Beep", NULL, 3, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n3, NULL);
    struct NewGadget n4 = { 98, 108, 64, 22, (STRPTR)"Save", NULL, 4, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n4, NULL);
    struct NewGadget n5 = { 170, 108, 64, 22, (STRPTR)"Use", NULL, 5, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n5, NULL);
    struct NewGadget n6 = { 242, 108, 66, 22, (STRPTR)"Cancel", NULL, 6, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &n6, NULL);
    st->glist = glist;
    struct TagItem wt[] = {
        { WA_Left, 290 }, { WA_Top, 195 }, { WA_Width, 336 }, { WA_Height, 160 },
        { WA_Title, (IPTR)"Sound Preferences" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_ACTIVATE | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL },
        { WA_Gadgets, (IPTR)glist }, { WA_UserData, (IPTR)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = snd_draw; w->OnEvent = snd_ev; w->OnClose = snd_close; }
    else { FreeGadgets(glist); wb_free(st); }
    intuition_redraw_all();
}

/* ==================== Serial Prefs ==================== */
static const char *const g_baud_lbls[6] = { "9600", "19200", "38400", "57600", "115200", NULL };
static const int g_baud_vals[5] = { 9600, 19200, 38400, 57600, 115200 };
typedef struct ser_st { int sel; struct Gadget *glist; } ser_st_t;
static void ser_close(struct Window *w) {
    ser_st_t *st = (ser_st_t *)w->UserData; struct Gadget *gl = st ? st->glist : NULL;
    w->UserData = NULL; CloseWindow(w); if (gl) FreeGadgets(gl); if (st) wb_free(st);
}
static void ser_ev(struct Window *w, struct IntuiMessage *m) {
    ser_st_t *st = (ser_st_t *)w->UserData;
    if (!st) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { ser_close(w); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        if (g->GadgetID == 1) st->sel = (int)(gt_get_val(g) % 5U);
        else if (g->GadgetID == 2 || g->GadgetID == 3) {
            LONG b = (LONG)g_baud_vals[st->sel]; BOOL sv = (g->GadgetID == 2);
            g_wb_prefs.serial_baud = (int)b;
            save_pref_iff("ENV:Sys/serial.prefs", MAKE_ID('S','E','R','L'), &b, sizeof(b));
            if (sv) save_pref_iff("ENVARC:Sys/serial.prefs", MAKE_ID('S','E','R','L'), &b, sizeof(b));
            ser_close(w);
        } else if (g->GadgetID == 4) ser_close(w);
    }
}
void wb_app_prefs_serial(void) {
    ser_st_t *st = (ser_st_t *)wb_zalloc(sizeof(ser_st_t));
    if (!st) return;
    st->sel = 4;
    for (int i = 0; i < 5; i++) if (g_baud_vals[i] == g_wb_prefs.serial_baud) st->sel = i;
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget n1 = { 92, 34, 180, 22, (STRPTR)"Baud:", NULL, 1, 0, NULL, NULL };
    struct TagItem t1[] = { { GTCY_Labels, (IPTR)g_baud_lbls }, { GTCY_Active, (IPTR)st->sel }, { TAG_DONE, 0 } };
    g = CreateGadgetA(CYCLE_KIND, g, &n1, t1);
    struct NewGadget n2 = { 14, 72, 80, 22, (STRPTR)"Save", NULL, 2, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n2, NULL);
    struct NewGadget n3 = { 104, 72, 80, 22, (STRPTR)"Use", NULL, 3, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n3, NULL);
    struct NewGadget n4 = { 194, 72, 80, 22, (STRPTR)"Cancel", NULL, 4, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &n4, NULL);
    st->glist = glist;
    struct TagItem wt[] = {
        { WA_Left, 300 }, { WA_Top, 200 }, { WA_Width, 304 }, { WA_Height, 124 },
        { WA_Title, (IPTR)"Serial Preferences (COM1 8N1)" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_ACTIVATE | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL },
        { WA_Gadgets, (IPTR)glist }, { WA_UserData, (IPTR)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnEvent = ser_ev; w->OnClose = ser_close; }
    else { FreeGadgets(glist); wb_free(st); }
    intuition_redraw_all();
}

/* ==================== PrinterPS Prefs ==================== */
static const char *const g_ps_dpis[4]   = { "150 DPI", "300 DPI", "600 DPI", NULL };
static const int g_ps_dpi_vals[3] = { 150, 300, 600 };
static const char *const g_ps_papers[4] = { "A4", "US Letter", "Legal", NULL };
typedef struct prnps_st { int dpi_i, paper, scale, margin; struct Gadget *glist; } prnps_st_t;
static void prnps_close(struct Window *w) {
    prnps_st_t *st = (prnps_st_t *)w->UserData; struct Gadget *gl = st ? st->glist : NULL;
    w->UserData = NULL; CloseWindow(w); if (gl) FreeGadgets(gl); if (st) wb_free(st);
}
static void prnps_draw(struct Window *w, struct RastPort *rp) {
    prnps_st_t *st = (prnps_st_t *)w->UserData;
    gfx_fill_rect_argb(rp, 0, 0, w->Width, w->Height, 0xFFBBBBBCU);
    if (!st) return;
    char b[64]; wb_snprintf(b, sizeof(b), "Scale: %d%%   Margin: %d pt", st->scale, st->margin);
    gfx_draw_text_argb(rp, 14, 118, b, -1, 0xFF002255U, 0, FALSE);
}
static void prnps_ev(struct Window *w, struct IntuiMessage *m) {
    prnps_st_t *st = (prnps_st_t *)w->UserData;
    if (!st) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { prnps_close(w); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        if (g->GadgetID == 1) st->dpi_i = (int)(gt_get_val(g) % 3U);
        else if (g->GadgetID == 2) st->paper = (int)(gt_get_val(g) % 3U);
        else if (g->GadgetID == 3) { st->scale = (int)gt_get_val(g); intuition_redraw_window(w); }
        else if (g->GadgetID == 4) { st->margin = (int)gt_get_val(g); intuition_redraw_window(w); }
        else if (g->GadgetID == 5 || g->GadgetID == 6) {
            BOOL sv = (g->GadgetID == 5);
            g_wb_prefs.ps_dpi = g_ps_dpi_vals[st->dpi_i]; g_wb_prefs.ps_paper = st->paper;
            g_wb_prefs.ps_scale = st->scale; g_wb_prefs.ps_margin = st->margin;
            prnps_disk_t pd = { g_wb_prefs.ps_dpi, st->paper, st->scale, st->margin };
            save_pref_iff("ENV:Sys/printerps.prefs", MAKE_ID('P','R','P','S'), &pd, sizeof(pd));
            if (sv) save_pref_iff("ENVARC:Sys/printerps.prefs", MAKE_ID('P','R','P','S'), &pd, sizeof(pd));
            prnps_close(w);
        } else if (g->GadgetID == 7) prnps_close(w);
    }
}
void wb_app_prefs_printer_ps(void) {
    prnps_st_t *st = (prnps_st_t *)wb_zalloc(sizeof(prnps_st_t));
    if (!st) return;
    st->dpi_i = (g_wb_prefs.ps_dpi == 150) ? 0 : ((g_wb_prefs.ps_dpi == 600) ? 2 : 1);
    st->paper = g_wb_prefs.ps_paper % 3;
    st->scale = g_wb_prefs.ps_scale ? g_wb_prefs.ps_scale : 100;
    st->margin = g_wb_prefs.ps_margin ? g_wb_prefs.ps_margin : 36;
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget n1 = { 84, 30, 198, 22, (STRPTR)"DPI:", NULL, 1, 0, NULL, NULL };
    struct TagItem t1[] = { { GTCY_Labels, (IPTR)g_ps_dpis }, { GTCY_Active, (IPTR)st->dpi_i }, { TAG_DONE, 0 } };
    g = CreateGadgetA(CYCLE_KIND, g, &n1, t1);
    struct NewGadget n2 = { 84, 56, 198, 22, (STRPTR)"Paper:", NULL, 2, 0, NULL, NULL };
    struct TagItem t2[] = { { GTCY_Labels, (IPTR)g_ps_papers }, { GTCY_Active, (IPTR)st->paper }, { TAG_DONE, 0 } };
    g = CreateGadgetA(CYCLE_KIND, g, &n2, t2);
    struct NewGadget n3 = { 84, 84, 198, 18, (STRPTR)"Scale:", NULL, 3, 0, NULL, NULL };
    struct TagItem t3[] = { { GTSL_Min, 25 }, { GTSL_Max, 200 }, { GTSL_Level, (IPTR)st->scale }, { TAG_DONE, 0 } };
    g = CreateGadgetA(SLIDER_KIND, g, &n3, t3);
    struct NewGadget n4 = { 84, 108, 198, 18, (STRPTR)"Margin:", NULL, 4, 0, NULL, NULL };
    struct TagItem t4[] = { { GTSL_Min, 0 }, { GTSL_Max, 72 }, { GTSL_Level, (IPTR)st->margin }, { TAG_DONE, 0 } };
    g = CreateGadgetA(SLIDER_KIND, g, &n4, t4);
    struct NewGadget n5 = { 14, 148, 80, 22, (STRPTR)"Save", NULL, 5, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n5, NULL);
    struct NewGadget n6 = { 108, 148, 80, 22, (STRPTR)"Use", NULL, 6, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n6, NULL);
    struct NewGadget n7 = { 202, 148, 80, 22, (STRPTR)"Cancel", NULL, 7, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &n7, NULL);
    st->glist = glist;
    struct TagItem wt[] = {
        { WA_Left, 290 }, { WA_Top, 180 }, { WA_Width, 312 }, { WA_Height, 200 },
        { WA_Title, (IPTR)"PrinterPS Preferences" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_ACTIVATE | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL },
        { WA_Gadgets, (IPTR)glist }, { WA_UserData, (IPTR)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = prnps_draw; w->OnEvent = prnps_ev; w->OnClose = prnps_close; }
    else { FreeGadgets(glist); wb_free(st); }
    intuition_redraw_all();
}

/* ==================== ASL Prefs ==================== */
static const char *const g_asl_sort[4] = { "Name", "Date", "Size", NULL };
typedef struct asl_st { int sort; BOOL dirs, hid; struct Gadget *glist; } asl_st_t;
static void asl_close(struct Window *w) {
    asl_st_t *st = (asl_st_t *)w->UserData; struct Gadget *gl = st ? st->glist : NULL;
    w->UserData = NULL; CloseWindow(w); if (gl) FreeGadgets(gl); if (st) wb_free(st);
}
static void asl_ev(struct Window *w, struct IntuiMessage *m) {
    asl_st_t *st = (asl_st_t *)w->UserData;
    if (!st) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { asl_close(w); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        if (g->GadgetID == 1) st->sort = (int)(gt_get_val(g) % 3U);
        else if (g->GadgetID == 2) st->dirs = (gt_get_val(g) != 0);
        else if (g->GadgetID == 3) st->hid = (gt_get_val(g) != 0);
        else if (g->GadgetID == 4 || g->GadgetID == 5) {
            BOOL sv = (g->GadgetID == 4);
            g_wb_prefs.asl_sort = st->sort; g_wb_prefs.asl_drawers_first = st->dirs; g_wb_prefs.asl_show_hidden = st->hid;
            asl_disk_t ad = { st->sort, (UBYTE)st->dirs, (UBYTE)st->hid, {0,0} };
            save_pref_iff("ENV:Sys/asl.prefs", MAKE_ID('A','S','L','P'), &ad, sizeof(ad));
            if (sv) save_pref_iff("ENVARC:Sys/asl.prefs", MAKE_ID('A','S','L','P'), &ad, sizeof(ad));
            asl_close(w);
        } else if (g->GadgetID == 6) asl_close(w);
    }
}
void wb_app_prefs_asl(void) {
    asl_st_t *st = (asl_st_t *)wb_zalloc(sizeof(asl_st_t));
    if (!st) return;
    st->sort = g_wb_prefs.asl_sort % 3; st->dirs = g_wb_prefs.asl_drawers_first; st->hid = g_wb_prefs.asl_show_hidden;
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget n1 = { 84, 30, 198, 22, (STRPTR)"Sort:", NULL, 1, 0, NULL, NULL };
    struct TagItem t1[] = { { GTCY_Labels, (IPTR)g_asl_sort }, { GTCY_Active, (IPTR)st->sort }, { TAG_DONE, 0 } };
    g = CreateGadgetA(CYCLE_KIND, g, &n1, t1);
    struct NewGadget n2 = { 16, 60, 18, 18, (STRPTR)"Drawers First", NULL, 2, 0, NULL, NULL };
    struct TagItem t2[] = { { GTCB_Checked, st->dirs ? 1U : 0U }, { TAG_DONE, 0 } };
    g = CreateGadgetA(CHECKBOX_KIND, g, &n2, t2);
    struct NewGadget n3 = { 16, 84, 18, 18, (STRPTR)"Show Hidden Files", NULL, 3, 0, NULL, NULL };
    struct TagItem t3[] = { { GTCB_Checked, st->hid ? 1U : 0U }, { TAG_DONE, 0 } };
    g = CreateGadgetA(CHECKBOX_KIND, g, &n3, t3);
    struct NewGadget n4 = { 14, 114, 80, 22, (STRPTR)"Save", NULL, 4, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n4, NULL);
    struct NewGadget n5 = { 108, 114, 80, 22, (STRPTR)"Use", NULL, 5, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n5, NULL);
    struct NewGadget n6 = { 202, 114, 80, 22, (STRPTR)"Cancel", NULL, 6, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &n6, NULL);
    st->glist = glist;
    struct TagItem wt[] = {
        { WA_Left, 300 }, { WA_Top, 195 }, { WA_Width, 312 }, { WA_Height, 166 },
        { WA_Title, (IPTR)"ASL Preferences" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_ACTIVATE | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL },
        { WA_Gadgets, (IPTR)glist }, { WA_UserData, (IPTR)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnEvent = asl_ev; w->OnClose = asl_close; }
    else { FreeGadgets(glist); wb_free(st); }
    intuition_redraw_all();
}

/* ==================== ReAction Prefs ==================== */
static const char *const g_reac_styles[4] = { "Classic 3.1", "Bevel 3.2", "Modern Flat", NULL };
typedef struct reac_st { int style; BOOL grad; struct Gadget *glist; } reac_st_t;
static void reac_close(struct Window *w) {
    reac_st_t *st = (reac_st_t *)w->UserData; struct Gadget *gl = st ? st->glist : NULL;
    w->UserData = NULL; CloseWindow(w); if (gl) FreeGadgets(gl); if (st) wb_free(st);
}
static void reac_ev(struct Window *w, struct IntuiMessage *m) {
    reac_st_t *st = (reac_st_t *)w->UserData;
    if (!st) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { reac_close(w); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        if (g->GadgetID == 1) st->style = (int)(gt_get_val(g) % 3U);
        else if (g->GadgetID == 2) st->grad = (gt_get_val(g) != 0);
        else if (g->GadgetID == 3 || g->GadgetID == 4) {
            BOOL sv = (g->GadgetID == 3);
            g_wb_prefs.reaction_style = st->style; g_wb_prefs.title_gradient = st->grad;
            reac_disk_t rd = { st->style, (UBYTE)st->grad, {0,0,0} };
            save_pref_iff("ENV:Sys/reaction.prefs", MAKE_ID('R','E','A','C'), &rd, sizeof(rd));
            if (sv) save_pref_iff("ENVARC:Sys/reaction.prefs", MAKE_ID('R','E','A','C'), &rd, sizeof(rd));
            reac_close(w);
        } else if (g->GadgetID == 5) reac_close(w);
    }
}
void wb_app_prefs_reaction(void) {
    reac_st_t *st = (reac_st_t *)wb_zalloc(sizeof(reac_st_t));
    if (!st) return;
    st->style = g_wb_prefs.reaction_style % 3; st->grad = g_wb_prefs.title_gradient;
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget n1 = { 84, 30, 198, 22, (STRPTR)"Style:", NULL, 1, 0, NULL, NULL };
    struct TagItem t1[] = { { GTCY_Labels, (IPTR)g_reac_styles }, { GTCY_Active, (IPTR)st->style }, { TAG_DONE, 0 } };
    g = CreateGadgetA(CYCLE_KIND, g, &n1, t1);
    struct NewGadget n2 = { 16, 60, 18, 18, (STRPTR)"Title Gradient", NULL, 2, 0, NULL, NULL };
    struct TagItem t2[] = { { GTCB_Checked, st->grad ? 1U : 0U }, { TAG_DONE, 0 } };
    g = CreateGadgetA(CHECKBOX_KIND, g, &n2, t2);
    struct NewGadget n3 = { 14, 92, 80, 22, (STRPTR)"Save", NULL, 3, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n3, NULL);
    struct NewGadget n4 = { 108, 92, 80, 22, (STRPTR)"Use", NULL, 4, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n4, NULL);
    struct NewGadget n5 = { 202, 92, 80, 22, (STRPTR)"Cancel", NULL, 5, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &n5, NULL);
    st->glist = glist;
    struct TagItem wt[] = {
        { WA_Left, 300 }, { WA_Top, 195 }, { WA_Width, 312 }, { WA_Height, 144 },
        { WA_Title, (IPTR)"ReAction Preferences" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_ACTIVATE | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL },
        { WA_Gadgets, (IPTR)glist }, { WA_UserData, (IPTR)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnEvent = reac_ev; w->OnClose = reac_close; }
    else { FreeGadgets(glist); wb_free(st); }
    intuition_redraw_all();
}

/* ==================== AHI v6.6 Preferences ==================== */
static const char *const g_ahi_units[6] = { "Music Unit", "Unit 0", "Unit 1", "Unit 2", "Unit 3", NULL };
static const char *const g_ahi_freqs[6] = { "8000 Hz", "11025 Hz", "22050 Hz", "44100 Hz", "48000 Hz", NULL };
static const ULONG g_ahi_freq_vals[5] = { 8000UL, 11025UL, 22050UL, 44100UL, 48000UL };

typedef struct ahi_pref_st {
    int unit;
    int mode_idx;
    int mode_cnt;
    ULONG mode_ids[16];
    char mode_names[16][48];
    char mode_drvs[16][24];
    ULONG mode_bits[16];
    ULONG mode_mch[16];
    BOOL mode_st[16];
    BOOL mode_hf[16];
    int freq_idx;
    int channels;
    int vol_pct;
    struct Gadget *glist;
} ahi_pref_st_t;

static int ahi_freq_to_idx(ULONG f) {
    int best = 3;
    ULONG bdiff = 0xFFFFFFFFUL;
    for (int i = 0; i < 5; i++) {
        ULONG d = (f > g_ahi_freq_vals[i]) ? (f - g_ahi_freq_vals[i]) : (g_ahi_freq_vals[i] - f);
        if (d < bdiff) { bdiff = d; best = i; }
    }
    return best;
}
static void ahi_load_unit_into_st(ahi_pref_st_t *st, int u) {
    struct AHIUnitPrefs up;
    ahi_get_unit_prefs(u, &up);
    st->unit = u;
    st->freq_idx = ahi_freq_to_idx(up.ahiup_Frequency ? up.ahiup_Frequency : 44100UL);
    st->channels = (up.ahiup_Channels >= 1 && up.ahiup_Channels <= 32) ? (int)up.ahiup_Channels : 16;
    LONG vp = (LONG)((up.ahiup_OutputVolume * 100L) / 0x10000L);
    if (vp < 0) vp = 0;
    if (vp > 100) vp = 100;
    st->vol_pct = (int)vp;
    st->mode_idx = 0;
    for (int i = 0; i < st->mode_cnt; i++) {
        if (st->mode_ids[i] == up.ahiup_AudioMode) { st->mode_idx = i; break; }
    }
}
static void ahi_sync_gadgets(ahi_pref_st_t *st, struct Window *w) {
    if (!w || !st) return;
    struct TagItem t3[] = { { GTCY_Active, (IPTR)st->freq_idx }, { TAG_DONE, 0 } };
    struct TagItem t4[] = { { GTSL_Level, (IPTR)st->channels }, { TAG_DONE, 0 } };
    struct TagItem t5[] = { { GTSL_Level, (IPTR)st->vol_pct }, { TAG_DONE, 0 } };
    for (struct Gadget *g = w->FirstGadget; g; g = g->NextGadget) {
        if (g->GadgetID == 3) GT_SetGadgetAttrsA(g, w, NULL, t3);
        else if (g->GadgetID == 4) GT_SetGadgetAttrsA(g, w, NULL, t4);
        else if (g->GadgetID == 5) GT_SetGadgetAttrsA(g, w, NULL, t5);
    }
}
static void ahi_pref_close(struct Window *w) {
    ahi_pref_st_t *st = (ahi_pref_st_t *)w->UserData;
    struct Gadget *gl = st ? st->glist : NULL;
    w->UserData = NULL; CloseWindow(w);
    if (gl) FreeGadgets(gl);
    if (st) wb_free(st);
}
static void ahi_pref_draw(struct Window *w, struct RastPort *rp) {
    ahi_pref_st_t *st = (ahi_pref_st_t *)w->UserData;
    LONG iw = w->Width - w->BorderLeft - w->BorderRight;
    LONG ih = w->Height - w->BorderTop - w->BorderBottom;
    gfx_fill_rect_argb(rp, 0, 0, iw, ih, 0xFFBBBBBCU);
    if (!st) return;
    /* Mode list box in inner coords (y=30..128) */
    gfx_fill_rect_argb(rp, 10, 30, iw - 20, 96, 0xFF99999AU);
    gfx_fill_rect_argb(rp, 12, 32, iw - 24, 92, 0xFFFFFFFFU);
    int rows = st->mode_cnt < 6 ? st->mode_cnt : 6;
    for (int i = 0; i < rows; i++) {
        LONG ry = 33 + i * 15;
        BOOL sel = (i == st->mode_idx);
        if (sel) gfx_fill_rect_argb(rp, 13, ry, iw - 26, 14, 0xFF0055AAU);
        char row[96];
        wb_snprintf(row, sizeof(row), "0x%08X  %-26s %2ubit %s%s",
                    (unsigned)st->mode_ids[i], st->mode_names[i], (unsigned)st->mode_bits[i],
                    st->mode_st[i] ? "ST" : "MO", st->mode_hf[i] ? " HiFi" : "");
        gfx_draw_text_argb(rp, 16, ry + 11, row, -1, sel ? 0xFFFFFFFFU : 0xFF000000U, 0, FALSE);
    }
    /* Selected mode details */
    int mi = (st->mode_idx >= 0 && st->mode_idx < st->mode_cnt) ? st->mode_idx : 0;
    char info[96];
    if (st->mode_cnt > 0) {
        wb_snprintf(info, sizeof(info), "Drv: %s.audio | Max %u ch | %u Hz | %u ch | Vol %d%%",
                    st->mode_drvs[mi], (unsigned)st->mode_mch[mi],
                    (unsigned)g_ahi_freq_vals[st->freq_idx], st->channels, st->vol_pct);
    } else {
        wb_strcpy(info, "No AHI audio modes registered");
    }
    gfx_draw_text_argb(rp, 12, 142, info, -1, 0xFF002255U, 0, FALSE);
    gfx_draw_text_argb(rp, 12, 224, "Driver: DEVS:AHI/intelhda.audio  |  ahi.device v6.6", -1, 0xFF333333U, 0, FALSE);
}
static void ahi_pref_ev(struct Window *w, struct IntuiMessage *m) {
    ahi_pref_st_t *st = (ahi_pref_st_t *)w->UserData;
    if (!st) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { ahi_pref_close(w); return; }
    if (m->Class == IDCMP_MOUSEBUTTONS && (m->Code & 0x7FFFU) == SELECTDOWN) {
        LONG ix = m->MouseX - w->BorderLeft, iy = m->MouseY - w->BorderTop;
        if (ix >= 12 && ix < w->Width - w->BorderLeft - w->BorderRight - 12 && iy >= 33 && iy < 33 + 6 * 15) {
            int row = (int)((iy - 33) / 15);
            if (row >= 0 && row < st->mode_cnt) {
                st->mode_idx = row;
                intuition_redraw_window(w);
            }
        }
        return;
    }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        if (g->GadgetID == 1) {
            ahi_load_unit_into_st(st, (int)(gt_get_val(g) % 5U));
            ahi_sync_gadgets(st, w);
            intuition_redraw_window(w);
        } else if (g->GadgetID == 3) {
            st->freq_idx = (int)(gt_get_val(g) % 5U);
            intuition_redraw_window(w);
        } else if (g->GadgetID == 4) {
            st->channels = (int)gt_get_val(g);
            if (st->channels < 1) st->channels = 1;
            if (st->channels > 32) st->channels = 32;
            intuition_redraw_window(w);
        } else if (g->GadgetID == 5) {
            st->vol_pct = (int)gt_get_val(g);
            if (st->vol_pct < 0) st->vol_pct = 0;
            if (st->vol_pct > 100) st->vol_pct = 100;
            intuition_redraw_window(w);
        } else if (g->GadgetID == 6) {
            ULONG mid = st->mode_cnt > 0 ? st->mode_ids[st->mode_idx] : 0x001E0001UL;
            Fixed vol = (Fixed)(((ULONG)st->vol_pct * 0x10000UL) / 100UL);
            ahi_play_test_chord(mid, g_ahi_freq_vals[st->freq_idx], vol);
        } else if (g->GadgetID == 7 || g->GadgetID == 8) {
            BOOL save_arc = (g->GadgetID == 7);
            struct AHIUnitPrefs up;
            ahi_get_unit_prefs(st->unit, &up);
            up.ahiup_Unit = (UBYTE)st->unit;
            up.ahiup_Channels = (UWORD)st->channels;
            up.ahiup_AudioMode = st->mode_cnt > 0 ? st->mode_ids[st->mode_idx] : 0x001E0001UL;
            up.ahiup_Frequency = g_ahi_freq_vals[st->freq_idx];
            up.ahiup_OutputVolume = (Fixed)(((ULONG)st->vol_pct * 0x10000UL) / 100UL);
            ahi_set_unit_prefs(st->unit, &up);
            (void)ahi_save_prefs(save_arc);
            ahi_pref_close(w);
        } else if (g->GadgetID == 9) {
            ahi_pref_close(w);
        }
    }
}
void wb_app_prefs_ahi(void) {
    (void)ahi_load_prefs();
    ahi_pref_st_t *st = (ahi_pref_st_t *)wb_zalloc(sizeof(ahi_pref_st_t));
    if (!st) return;
    int mc = ahi_mode_count();
    if (mc > 16) mc = 16;
    for (int i = 0; i < mc; i++) {
        if (ahi_mode_get_by_index(i, &st->mode_ids[st->mode_cnt], st->mode_names[st->mode_cnt],
                                  st->mode_drvs[st->mode_cnt], &st->mode_bits[st->mode_cnt],
                                  &st->mode_mch[st->mode_cnt], &st->mode_st[st->mode_cnt],
                                  &st->mode_hf[st->mode_cnt])) {
            st->mode_cnt++;
        }
    }
    ahi_load_unit_into_st(st, 0);
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget n1 = { 66, 22, 160, 20, (STRPTR)"Unit:", NULL, 1, 0, NULL, NULL };
    struct TagItem t1[] = { { GTCY_Labels, (IPTR)g_ahi_units }, { GTCY_Active, (IPTR)st->unit }, { TAG_DONE, 0 } };
    g = CreateGadgetA(CYCLE_KIND, g, &n1, t1);
    struct NewGadget n3 = { 66, 168, 130, 20, (STRPTR)"Freq:", NULL, 3, 0, NULL, NULL };
    struct TagItem t3[] = { { GTCY_Labels, (IPTR)g_ahi_freqs }, { GTCY_Active, (IPTR)st->freq_idx }, { TAG_DONE, 0 } };
    g = CreateGadgetA(CYCLE_KIND, g, &n3, t3);
    struct NewGadget n4 = { 268, 169, 174, 18, (STRPTR)"Ch:", NULL, 4, 0, NULL, NULL };
    struct TagItem t4[] = { { GTSL_Min, 1 }, { GTSL_Max, 32 }, { GTSL_Level, (IPTR)st->channels }, { TAG_DONE, 0 } };
    g = CreateGadgetA(SLIDER_KIND, g, &n4, t4);
    struct NewGadget n5 = { 66, 198, 376, 18, (STRPTR)"Vol:", NULL, 5, 0, NULL, NULL };
    struct TagItem t5[] = { { GTSL_Min, 0 }, { GTSL_Max, 100 }, { GTSL_Level, (IPTR)st->vol_pct }, { TAG_DONE, 0 } };
    g = CreateGadgetA(SLIDER_KIND, g, &n5, t5);
    struct NewGadget n6 = { 16, 254, 132, 22, (STRPTR)"Play Test Sound", NULL, 6, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n6, NULL);
    struct NewGadget n7 = { 180, 254, 80, 22, (STRPTR)"Save", NULL, 7, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n7, NULL);
    struct NewGadget n8 = { 270, 254, 80, 22, (STRPTR)"Use", NULL, 8, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n8, NULL);
    struct NewGadget n9 = { 360, 254, 84, 22, (STRPTR)"Cancel", NULL, 9, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &n9, NULL);
    st->glist = glist;
    struct TagItem wt[] = {
        { WA_Left, 240 }, { WA_Top, 110 }, { WA_Width, 478 }, { WA_Height, 306 },
        { WA_Title, (IPTR)"AHI Preferences" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ACTIVATE | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL },
        { WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_GADGETUP | IDCMP_MOUSEBUTTONS },
        { WA_Gadgets, (IPTR)glist }, { WA_UserData, (IPTR)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = ahi_pref_draw; w->OnEvent = ahi_pref_ev; w->OnClose = ahi_pref_close; }
    else { FreeGadgets(glist); wb_free(st); }
    intuition_redraw_all();
}

/* ==================== Picasso96Mode Preferences ==================== */
#define P96M_MAX_MODES 64
#define P96M_PAGE_ROWS 8
typedef struct p96m_st {
    int count;
    int sel;
    int page;
    ULONG ids[P96M_MAX_MODES];
    char names[P96M_MAX_MODES][40];
    UWORD ws[P96M_MAX_MODES], hs[P96M_MAX_MODES];
    UBYTE depths[P96M_MAX_MODES], pfmts[P96M_MAX_MODES];
    ULONG eflags[P96M_MAX_MODES];
    char board_name[32];
    char chip_name[32];
    ULONG vram_total, vram_free;
    struct Gadget *glist;
} p96m_st_t;

static void p96m_close(struct Window *w) {
    p96m_st_t *st = (p96m_st_t *)w->UserData;
    struct Gadget *gl = st ? st->glist : NULL;
    w->UserData = NULL; CloseWindow(w);
    if (gl) FreeGadgets(gl);
    if (st) wb_free(st);
}
static void p96m_draw(struct Window *w, struct RastPort *rp) {
    p96m_st_t *st = (p96m_st_t *)w->UserData;
    LONG iw = w->Width - w->BorderLeft - w->BorderRight;
    LONG ih = w->Height - w->BorderTop - w->BorderBottom;
    gfx_fill_rect_argb(rp, 0, 0, iw, ih, 0xFFBBBBBCU);
    if (!st) return;
    /* Board summary box */
    gfx_fill_rect_argb(rp, 10, 6, iw - 20, 38, 0xFFE6ECF5U);
    char hdr1[96], hdr2[96];
    wb_snprintf(hdr1, sizeof(hdr1), "Board 0: %s (%s)  %u MiB VRAM  Z3 2167/24",
                st->board_name, st->chip_name, (unsigned)(st->vram_total / (1024U * 1024U)));
    wb_snprintf(hdr2, sizeof(hdr2), "Formats: CLUT, R5G6B5PC, R8G8B8, A8R8G8B8, YUV422  (Free: %u MiB)",
                (unsigned)(st->vram_free / (1024U * 1024U)));
    gfx_draw_text_argb(rp, 16, 20, hdr1, -1, 0xFF002266U, 0, FALSE);
    gfx_draw_text_argb(rp, 16, 36, hdr2, -1, 0xFF223344U, 0, FALSE);
    /* Mode list box (inner y=50..186) */
    gfx_fill_rect_argb(rp, 10, 50, iw - 20, 136, 0xFF88888AU);
    gfx_fill_rect_argb(rp, 12, 52, iw - 24, 132, 0xFFFFFFFFU);
    int start = st->page * P96M_PAGE_ROWS;
    for (int r = 0; r < P96M_PAGE_ROWS; r++) {
        int idx = start + r;
        if (idx >= st->count) break;
        LONG ry = 54 + r * 16;
        BOOL sel = (idx == st->sel);
        if (sel) gfx_fill_rect_argb(rp, 13, ry, iw - 26, 15, 0xFF0055AAU);
        char line[96];
        wb_snprintf(line, sizeof(line), "0x%08X  %-24s %4ux%-4u %2ub  %s",
                    (unsigned)st->ids[idx], st->names[idx],
                    (unsigned)st->ws[idx], (unsigned)st->hs[idx], (unsigned)st->depths[idx],
                    rtg_rgbformat_name((RGBFTYPE)st->pfmts[idx]));
        gfx_draw_text_argb(rp, 16, ry + 11, line, -1, sel ? 0xFFFFFFFFU : 0xFF000000U, 0, FALSE);
    }
    int pages = (st->count + P96M_PAGE_ROWS - 1) / P96M_PAGE_ROWS;
    if (pages < 1) pages = 1;
    if (st->count > 0 && st->sel < st->count) {
        ULONG bpp = rtg_rgbfb_bpp((RGBFTYPE)st->pfmts[st->sel]);
        ULONG bpr = (ULONG)st->ws[st->sel] * bpp;
        char det[96];
        wb_snprintf(det, sizeof(det), "%ux%u %ubpp Row=%uB 50MHz %s",
                    (unsigned)st->ws[st->sel], (unsigned)st->hs[st->sel],
                    (unsigned)st->depths[st->sel], (unsigned)bpr,
                    rtg_rgbformat_name((RGBFTYPE)st->pfmts[st->sel]));
        gfx_draw_text_argb(rp, 148, 210, det, -1, 0xFF002255U, 0, FALSE);
    }
    char pgl[88];
    wb_snprintf(pgl, sizeof(pgl), "Page %d/%d (%d RTG modes) | CyberGraphX v41 + Picasso96API v2",
                st->page + 1, pages, st->count);
    gfx_draw_text_argb(rp, 12, 232, pgl, -1, 0xFF333333U, 0, FALSE);
}
static void p96m_ev(struct Window *w, struct IntuiMessage *m) {
    p96m_st_t *st = (p96m_st_t *)w->UserData;
    if (!st) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { p96m_close(w); return; }
    if (m->Class == IDCMP_MOUSEBUTTONS && (m->Code & 0x7FFFU) == SELECTDOWN) {
        LONG ix = m->MouseX - w->BorderLeft, iy = m->MouseY - w->BorderTop;
        if (ix >= 12 && ix < w->Width - w->BorderLeft - w->BorderRight - 12 && iy >= 54 && iy < 54 + P96M_PAGE_ROWS * 16) {
            int idx = st->page * P96M_PAGE_ROWS + (int)((iy - 54) / 16);
            if (idx >= 0 && idx < st->count) { st->sel = idx; intuition_redraw_window(w); }
        }
        return;
    }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        int pages = (st->count + P96M_PAGE_ROWS - 1) / P96M_PAGE_ROWS;
        if (pages < 1) pages = 1;
        if (g->GadgetID == 1) { if (st->page > 0) st->page--; intuition_redraw_window(w); }
        else if (g->GadgetID == 2) { if (st->page + 1 < pages) st->page++; intuition_redraw_window(w); }
        else if (g->GadgetID == 3 || g->GadgetID == 4 || g->GadgetID == 5) {
            if (st->count > 0 && st->sel < st->count) {
                int i = st->sel;
                if (g->GadgetID == 4 || g->GadgetID == 5) {
                    sm_disk_t sd;
                    wb_memset(&sd, 0, sizeof(sd));
                    sd.mode_id = st->ids[i];
                    sd.w = st->ws[i];
                    sd.h = st->hs[i];
                    sd.flags = st->eflags[i];
                    sd.depth = st->depths[i];
                    save_pref_iff("ENV:Sys/screenmode.prefs", MAKE_ID('S','C','R','M'), &sd, sizeof(sd));
                    if (g->GadgetID == 4) save_pref_iff("ENVARC:Sys/screenmode.prefs", MAKE_ID('S','C','R','M'), &sd, sizeof(sd));
                }
                wb_reconfigure_screen(st->ids[i], st->ws[i], st->hs[i], st->depths[i],
                                      st->eflags[i], g_wb_prefs.oscan_x, g_wb_prefs.oscan_y);
            }
            if (g->GadgetID == 4 || g->GadgetID == 5) p96m_close(w);
        } else if (g->GadgetID == 6) {
            p96m_close(w);
        }
    }
}
void wb_app_prefs_picasso96mode(void) {
    rtg_seed_picasso_modes();
    p96m_st_t *st = (p96m_st_t *)wb_zalloc(sizeof(p96m_st_t));
    if (!st) return;
    const char *bn = NULL, *cn = NULL;
    struct TagItem bt[] = {
        { P96BD_BoardName, (IPTR)&bn },
        { P96BD_ChipName, (IPTR)&cn },
        { P96BD_TotalMemory, (IPTR)&st->vram_total },
        { P96BD_FreeMemory, (IPTR)&st->vram_free },
        { TAG_DONE, 0 }
    };
    (void)P96_GetBoardDataTagList(0, bt);
    wb_strncpy(st->board_name, bn ? bn : "PicassoIV", 31);
    wb_strncpy(st->chip_name, cn ? cn : "GD5446/RTG-GOP", 31);
    if (!st->vram_total) st->vram_total = PICASSOIV_VRAM_SIZE;
    int mc = gfx_mode_count();
    for (int i = 0; i < mc && st->count < P96M_MAX_MODES; i++) {
        ULONG id = 0, pf_f = 0, ef = 0;
        UWORD mw = 0, mh = 0;
        UBYTE md = 0, pfmt = 0;
        char nm[DISPLAYNAMELEN], mn[32];
        if (gfx_mode_get_by_index(i, &id, nm, &mw, &mh, &md, &pfmt, &pf_f, &ef, mn) &&
            (id & 0xFFFF0000UL) >= 0x50000000UL) {
            int k = st->count++;
            st->ids[k] = id;
            wb_strncpy(st->names[k], nm, 39);
            st->ws[k] = mw; st->hs[k] = mh; st->depths[k] = md; st->pfmts[k] = pfmt; st->eflags[k] = ef;
            if (id == g_wb_prefs.mode_id) { st->sel = k; st->page = k / P96M_PAGE_ROWS; }
        }
    }
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget n1 = { 16, 212, 60, 20, (STRPTR)"Prev", NULL, 1, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n1, NULL);
    struct NewGadget n2 = { 82, 212, 60, 20, (STRPTR)"Next", NULL, 2, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n2, NULL);
    struct NewGadget n3 = { 16, 274, 108, 22, (STRPTR)"Apply Mode", NULL, 3, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n3, NULL);
    struct NewGadget n4 = { 172, 274, 92, 22, (STRPTR)"Save", NULL, 4, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n4, NULL);
    struct NewGadget n5 = { 274, 274, 92, 22, (STRPTR)"Use", NULL, 5, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n5, NULL);
    struct NewGadget n6 = { 376, 274, 98, 22, (STRPTR)"Cancel", NULL, 6, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &n6, NULL);
    st->glist = glist;
    struct TagItem wt[] = {
        { WA_Left, 180 }, { WA_Top, 92 }, { WA_Width, 506 }, { WA_Height, 328 },
        { WA_Title, (IPTR)"Picasso96Mode Preferences" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ACTIVATE | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL },
        { WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_GADGETUP | IDCMP_MOUSEBUTTONS },
        { WA_Gadgets, (IPTR)glist }, { WA_UserData, (IPTR)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = p96m_draw; w->OnEvent = p96m_ev; w->OnClose = p96m_close; }
    else { FreeGadgets(glist); wb_free(st); }
    intuition_redraw_all();
}

/* ==================== MIDI Preferences (USB-MIDI / CAMD v40.1) ==================== */
#include "devices/midi_api.h"

typedef struct midip_st {
    struct Gadget *glist;
    struct Gadget *g_thru, *g_loop, *g_sxthru, *g_in, *g_out;
    midi_prefs_t ed;
    char status[80];
} midip_st_t;

static void midip_sync_from_gads(midip_st_t *st) {
    if (!st) return;
    st->ed.thru_enable = st->g_thru && (st->g_thru->Flags & GFLG_SELECTED) ? 1U : 0U;
    st->ed.loopback_enable = st->g_loop && (st->g_loop->Flags & GFLG_SELECTED) ? 1U : 0U;
    st->ed.sysex_thru = st->g_sxthru && (st->g_sxthru->Flags & GFLG_SELECTED) ? 1U : 0U;
    if (st->g_in && st->g_in->SpecialInfo) st->ed.in_cable = (uint8_t)(((struct StringInfo *)st->g_in->SpecialInfo)->LongInt & 0x0FU);
    if (st->g_out && st->g_out->SpecialInfo) st->ed.out_cable = (uint8_t)(((struct StringInfo *)st->g_out->SpecialInfo)->LongInt & 0x0FU);
}

static void midip_draw(struct Window *w, struct RastPort *rp) {
    midip_st_t *st = (midip_st_t *)w->UserData;
    LONG iw = w->Width - w->BorderLeft - w->BorderRight;
    LONG ih = w->Height - w->BorderTop - w->BorderBottom;
    gfx_fill_rect_argb(rp, 0, 0, iw, ih, 0xFFAAAAAAU);
    gfx_draw_bevel(rp, 8, 8, iw - 16, 62, TRUE, 0xFFFFFFFFU, 0xFF555555U);
    gfx_draw_text_argb(rp, 16, 24, "USB-MIDI 1.0 / CAMD v40.1 / midi.device", -1, 0xFF003366U, 0, FALSE);
    if (st) {
        midi_stats_t ms;
        midi_get_stats(&ms);
        char l1[96], l2[96];
        const char *dev = ms.dev_info[0] ? ms.dev_info : "Virtual-USB-MIDI";
        const char *nm_p = wb_strstr(dev, "name=");
        if (nm_p) {
            char dnm[32];
            int k = 0;
            nm_p += 5;
            while (nm_p[k] && nm_p[k] != '|' && k < 31) { dnm[k] = nm_p[k]; k++; }
            dnm[k] = '\0';
            wb_snprintf(l1, sizeof(l1), "Backend: %s (%s)", dnm, ms.usb_hw ? "USB xHCI" : "Virtual");
        } else {
            wb_snprintf(l1, sizeof(l1), "Backend: %.38s", dev);
        }
        wb_snprintf(l2, sizeof(l2), "TX: %u pkts | RX: %u pkts | THRU: %u pkts (%s)",
                    (unsigned)ms.tx_packets, (unsigned)ms.rx_packets, (unsigned)ms.thru_packets,
                    ms.thru_on ? "ON" : "OFF");
        gfx_draw_text_argb(rp, 16, 42, l1, -1, 0xFF111111U, 0, FALSE);
        gfx_draw_text_argb(rp, 16, 58, l2, -1, 0xFF004422U, 0, FALSE);
        gfx_fill_rect_argb(rp, 8, ih - 24, iw - 16, 18, 0xFF2B4C7EU);
        gfx_draw_text_argb(rp, 14, ih - 11, st->status[0] ? st->status : "Ready.", -1, 0xFFFFFFFFU, 0, FALSE);
    }
}

static void midip_close(struct Window *w) {
    midip_st_t *st = (midip_st_t *)w->UserData;
    w->UserData = NULL;
    CloseWindow(w);
    if (st) { if (st->glist) FreeGadgets(st->glist); wb_free(st); }
}

static void midip_ev(struct Window *w, struct IntuiMessage *m) {
    midip_st_t *st = (midip_st_t *)w->UserData;
    if (!st) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { midip_close(w); return; }
    if (m->Class == IDCMP_GADGETUP && m->IAddress) {
        UWORD gid = ((struct Gadget *)m->IAddress)->GadgetID;
        midip_sync_from_gads(st);
        if (gid == 1 || gid == 2 || gid == 3) {
            midi_prefs_set(&st->ed);
            wb_strcpy(st->status, "Applied routing toggles live.");
            intuition_redraw_window(w);
        } else if (gid == 10) {
            midi_prefs_set(&st->ed);
            midi_send_test_note(st->ed.out_cable, 0U, 60U, 100U);
            wb_strcpy(st->status, "Sent Middle-C (Note 60) On/Off.");
            intuition_redraw_window(w);
        } else if (gid == 11) {
            midi_prefs_set(&st->ed);
            midi_send_test_sysex(st->ed.out_cable);
            wb_strcpy(st->status, "Sent 6-byte Universal Test SysEx.");
            intuition_redraw_window(w);
        } else if (gid == 20) {
            midi_prefs_set(&st->ed);
            midi_prefs_save(TRUE);
            wb_strcpy(st->status, "Saved ENV:/ENVARC:Sys/midi.prefs.");
            midip_close(w);
        } else if (gid == 21) {
            midi_prefs_set(&st->ed);
            midi_prefs_save(FALSE);
            midip_close(w);
        } else if (gid == 22) {
            midip_close(w);
        }
    }
}

void wb_app_prefs_midi(void) {
    midip_st_t *st = (midip_st_t *)wb_zalloc(sizeof(midip_st_t));
    if (!st) return;
    midi_prefs_get(&st->ed);
    struct Gadget *glist = NULL, *g = CreateContext(&glist);

    struct NewGadget nt = { 18, 92, 20, 16, (STRPTR)"Enable Hardware MIDI THRU (IN -> OUT)", NULL, 1, PLACETEXT_RIGHT, NULL, NULL };
    struct TagItem tt[] = { { GTCB_Checked, st->ed.thru_enable ? 1U : 0U }, { TAG_DONE, 0 } };
    g = st->g_thru = CreateGadgetA(CHECKBOX_KIND, g, &nt, tt);

    struct NewGadget nl = { 18, 118, 20, 16, (STRPTR)"Enable Soft Loopback (OUT -> IN)", NULL, 2, PLACETEXT_RIGHT, NULL, NULL };
    struct TagItem tl[] = { { GTCB_Checked, st->ed.loopback_enable ? 1U : 0U }, { TAG_DONE, 0 } };
    g = st->g_loop = CreateGadgetA(CHECKBOX_KIND, g, &nl, tl);

    struct NewGadget ns = { 18, 144, 20, 16, (STRPTR)"Forward SysEx on THRU", NULL, 3, PLACETEXT_RIGHT, NULL, NULL };
    struct TagItem ts[] = { { GTCB_Checked, st->ed.sysex_thru ? 1U : 0U }, { TAG_DONE, 0 } };
    g = st->g_sxthru = CreateGadgetA(CHECKBOX_KIND, g, &ns, ts);

    struct NewGadget ni = { 106, 174, 64, 20, (STRPTR)"In Cable", NULL, 4, PLACETEXT_LEFT, NULL, NULL };
    struct TagItem ti[] = { { GTIN_Number, st->ed.in_cable }, { GTIN_MaxChars, 2 }, { TAG_DONE, 0 } };
    g = st->g_in = CreateGadgetA(INTEGER_KIND, g, &ni, ti);

    struct NewGadget no = { 286, 174, 64, 20, (STRPTR)"Out Cable", NULL, 5, PLACETEXT_LEFT, NULL, NULL };
    struct TagItem to[] = { { GTIN_Number, st->ed.out_cable }, { GTIN_MaxChars, 2 }, { TAG_DONE, 0 } };
    g = st->g_out = CreateGadgetA(INTEGER_KIND, g, &no, to);

    struct NewGadget bn = { 18, 210, 110, 22, (STRPTR)"Test Note", NULL, 10, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &bn, NULL);
    struct NewGadget bx = { 138, 210, 110, 22, (STRPTR)"Test SysEx", NULL, 11, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &bx, NULL);

    struct NewGadget bs = { 18, 244, 90, 22, (STRPTR)"Save", NULL, 20, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &bs, NULL);
    struct NewGadget bu = { 174, 244, 90, 22, (STRPTR)"Use", NULL, 21, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &bu, NULL);
    struct NewGadget bc = { 330, 244, 90, 22, (STRPTR)"Cancel", NULL, 22, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &bc, NULL);

    st->glist = glist;
    struct TagItem wt[] = {
        { WA_Left, 240 }, { WA_Top, 110 }, { WA_Width, 458 }, { WA_Height, 328 },
        { WA_Title, (IPTR)"MIDI Preferences" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ACTIVATE | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL },
        { WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_GADGETUP | IDCMP_MOUSEBUTTONS },
        { WA_Gadgets, (IPTR)glist }, { WA_UserData, (IPTR)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = midip_draw; w->OnEvent = midip_ev; w->OnClose = midip_close; }
    else { FreeGadgets(glist); wb_free(st); }
    intuition_redraw_all();
}

/* ==================== Scanner Preferences (Canon / HP / Epson USB+WiFi) ==================== */
#include "libraries/printer_vendors.h"
#include "libraries/scanner_vendors.h"

static const char *const g_scan_drv_lbls[] = {
    "Epson ESC/I (USB)", "Epson eSCL AirScan",
    "HP SCL (USB)", "HP eSCL AirScan",
    "Canon PIXMA (USB)", "Canon eSCL AirScan", NULL
};
static const char *const g_scan_tr_lbls[] = {
    "USB", "WiFi-eSCL", "WiFi-BJNP", "Virtual", NULL
};
static const char *const g_scan_mode_lbls[] = {
    "Colour", "Gray8", "B&W 1-bit", NULL
};
static const char *const g_scan_dpi_lbls[] = {
    "75", "150", "300", "600", NULL
};
static const char *const g_scan_fmt_lbls[] = {
    "PNG", "JPEG", "BMP", "ILBM", "GIF", "WebP", "TGA", "PNM", "QOI", "ICO", NULL
};
static const char *const g_scan_prn_lbls[] = {
    "PDF File", "Epson ESC/P2", "Epson ESC/P-R", "Epson PWG",
    "HP PCL3", "HP PCL5", "HP PWG", "Canon BJC", "Canon BJNP", "Canon PWG", NULL
};
static const char *const g_scan_prntr_lbls[] = {
    "File/PDF", "USB", "WiFi-IPP", "WiFi-RAW9100", "WiFi-BJNP", NULL
};
static const uint16_t g_scan_dpi_vals[4] = { 75U, 150U, 300U, 600U };

typedef struct scanp_st {
    struct Gadget *glist;
    struct Gadget *g_drv, *g_tr, *g_host, *g_port, *g_mode, *g_dpi, *g_fmt;
    struct Gadget *g_pdrv, *g_ptr, *g_phost, *g_pport, *g_prev;
    scan_prefs_t ed;
    char status[96];
} scanp_st_t;

static int scanp_dpi_idx(uint16_t dpi) {
    for (int i = 0; i < 4; i++) if (g_scan_dpi_vals[i] == dpi) return i;
    return 1;
}

static void scanp_sync(scanp_st_t *st) {
    if (!st) return;
    if (st->g_drv)  st->ed.driver_id = (uint8_t)(gt_get_val(st->g_drv) % (SCAN_DRV_MAX + 1U));
    if (st->g_tr)   st->ed.transport = (uint8_t)(gt_get_val(st->g_tr) % (SCAN_TRANS_MAX + 1U));
    if (st->g_host && st->g_host->SpecialInfo) {
        wb_strncpy(st->ed.net_host, ((struct StringInfo *)st->g_host->SpecialInfo)->Buffer, sizeof(st->ed.net_host) - 1);
        st->ed.net_host[sizeof(st->ed.net_host) - 1] = '\0';
    }
    if (st->g_port && st->g_port->SpecialInfo) {
        int pt = wb_atoi(((struct StringInfo *)st->g_port->SpecialInfo)->Buffer);
        if (pt > 0 && pt < 65536) st->ed.net_port = (uint16_t)pt;
    }
    if (st->g_mode) st->ed.color_mode = (uint8_t)(gt_get_val(st->g_mode) % 3U);
    if (st->g_dpi)  st->ed.dpi = g_scan_dpi_vals[gt_get_val(st->g_dpi) & 3U];
    if (st->g_fmt)  st->ed.out_format = (uint8_t)(gt_get_val(st->g_fmt) % DT_PIC_FMT_COUNT);
    if (st->g_pdrv) st->ed.copy_printer_drv = (uint8_t)(gt_get_val(st->g_pdrv) % (PRN_DRV_MAX + 1U));
    if (st->g_ptr)  st->ed.copy_printer_trans = (uint8_t)(gt_get_val(st->g_ptr) % (PRN_TRANS_MAX + 1U));
    if (st->g_phost && st->g_phost->SpecialInfo) {
        wb_strncpy(st->ed.copy_printer_host, ((struct StringInfo *)st->g_phost->SpecialInfo)->Buffer, sizeof(st->ed.copy_printer_host) - 1);
        st->ed.copy_printer_host[sizeof(st->ed.copy_printer_host) - 1] = '\0';
    }
    if (st->g_pport && st->g_pport->SpecialInfo) {
        int pt = wb_atoi(((struct StringInfo *)st->g_pport->SpecialInfo)->Buffer);
        if (pt > 0 && pt < 65536) st->ed.copy_printer_port = (uint16_t)pt;
    }
    if (st->g_prev) st->ed.preview_before_copy = gt_get_val(st->g_prev) ? 1U : 0U;
}

static void scanp_draw(struct Window *w, struct RastPort *rp) {
    scanp_st_t *st = (scanp_st_t *)w->UserData;
    LONG iw = w->Width - w->BorderLeft - w->BorderRight;
    LONG ih = w->Height - w->BorderTop - w->BorderBottom;
    gfx_fill_rect_argb(rp, 0, 0, iw, ih, 0xFFBBBBBCU);
    gfx_draw_bevel(rp, 8, 8, iw - 16, 52, TRUE, 0xFFFFFFFFU, 0xFF555555U);
    gfx_draw_text_argb(rp, 14, 22, "Canon / HP / Epson Scanners (scanner.device v40.1)", -1, 0xFF003366U, 0, FALSE);
    if (!st) return;
    char l1[96], l2[96];
    wb_snprintf(l1, sizeof(l1), "Active: %.22s | %s | %.18s:%u",
                scan_driver_name(st->ed.driver_id), scan_transport_name(st->ed.transport),
                st->ed.net_host[0] ? st->ed.net_host : "local", (unsigned)st->ed.net_port);
    wb_snprintf(l2, sizeof(l2), "Mode: %s | %u DPI | Out: %s | Copy: %.16s",
                scan_mode_name(st->ed.color_mode), (unsigned)st->ed.dpi,
                dt_pic_fmt_name(st->ed.out_format), prn_vendor_driver_name(st->ed.copy_printer_drv));
    gfx_draw_text_argb(rp, 14, 38, l1, -1, 0xFF111111U, 0, FALSE);
    gfx_draw_text_argb(rp, 14, 53, l2, -1, 0xFF004422U, 0, FALSE);
    gfx_fill_rect_argb(rp, 8, ih - 24, iw - 16, 18, 0xFF2B4C7EU);
    gfx_draw_text_argb(rp, 14, ih - 11, st->status[0] ? st->status : "Ready.", -1, 0xFFFFFFFFU, 0, FALSE);
}

static void scanp_close(struct Window *w) {
    scanp_st_t *st = (scanp_st_t *)w->UserData;
    w->UserData = NULL;
    CloseWindow(w);
    if (st) { if (st->glist) FreeGadgets(st->glist); wb_free(st); }
}

static void scanp_ev(struct Window *w, struct IntuiMessage *m) {
    scanp_st_t *st = (scanp_st_t *)w->UserData;
    if (!st) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { scanp_close(w); return; }
    if (m->Class == IDCMP_GADGETUP && m->IAddress) {
        UWORD gid = ((struct Gadget *)m->IAddress)->GadgetID;
        scanp_sync(st);
        if (gid >= 1 && gid <= 12) {
            intuition_redraw_window(w);
        } else if (gid == 20) {
            scan_discovered_t devs[4];
            char probe[80];
            wb_snprintf(probe, sizeof(probe), "%s:%u", st->ed.net_host, (unsigned)st->ed.net_port);
            int n = scan_discover_all(st->ed.net_host[0] ? probe : NULL, st->ed.net_port, devs, 4);
            if (n > 0) {
                wb_snprintf(st->status, sizeof(st->status), "Found %d: %s %s (%s)",
                            n, devs[0].mfg, devs[0].model, devs[0].proto);
            } else {
                wb_strcpy(st->status, "No scanners responded.");
            }
            intuition_redraw_window(w);
        } else if (gid == 21) {
            scan_prefs_set(&st->ed);
            wb_app_scanner();
        } else if (gid == 30) {
            scan_prefs_set(&st->ed);
            (void)scan_prefs_save(TRUE);
            scanp_close(w);
        } else if (gid == 31) {
            scan_prefs_set(&st->ed);
            (void)scan_prefs_save(FALSE);
            scanp_close(w);
        } else if (gid == 32) {
            scanp_close(w);
        }
    }
}

void wb_app_prefs_scanner(void) {
    scanp_st_t *st = (scanp_st_t *)wb_zalloc(sizeof(scanp_st_t));
    if (!st) return;
    scan_prefs_get(&st->ed);
    struct Gadget *glist = NULL, *g = CreateContext(&glist);

    struct NewGadget n1 = { 84, 90, 198, 20, (STRPTR)"Driver:", NULL, 1, PLACETEXT_LEFT, NULL, NULL };
    struct TagItem t1[] = { { GTCY_Labels, (IPTR)g_scan_drv_lbls }, { GTCY_Active, (IPTR)st->ed.driver_id }, { TAG_DONE, 0 } };
    g = st->g_drv = CreateGadgetA(CYCLE_KIND, g, &n1, t1);

    struct NewGadget n2 = { 346, 90, 152, 20, (STRPTR)"Trans:", NULL, 2, PLACETEXT_LEFT, NULL, NULL };
    struct TagItem t2[] = { { GTCY_Labels, (IPTR)g_scan_tr_lbls }, { GTCY_Active, (IPTR)st->ed.transport }, { TAG_DONE, 0 } };
    g = st->g_tr = CreateGadgetA(CYCLE_KIND, g, &n2, t2);

    struct NewGadget n3 = { 84, 118, 198, 20, (STRPTR)"Host:", NULL, 3, PLACETEXT_LEFT, NULL, NULL };
    struct TagItem t3[] = { { GTST_String, (IPTR)st->ed.net_host }, { GTST_MaxChars, 63 }, { TAG_DONE, 0 } };
    g = st->g_host = CreateGadgetA(STRING_KIND, g, &n3, t3);

    struct NewGadget n4 = { 346, 118, 86, 20, (STRPTR)"Port:", NULL, 4, PLACETEXT_LEFT, NULL, NULL };
    struct TagItem t4[] = { { GTIN_Number, (IPTR)st->ed.net_port }, { GTIN_MaxChars, 6 }, { TAG_DONE, 0 } };
    g = st->g_port = CreateGadgetA(INTEGER_KIND, g, &n4, t4);

    struct NewGadget n5 = { 84, 146, 116, 20, (STRPTR)"Mode:", NULL, 5, PLACETEXT_LEFT, NULL, NULL };
    struct TagItem t5[] = { { GTCY_Labels, (IPTR)g_scan_mode_lbls }, { GTCY_Active, (IPTR)st->ed.color_mode }, { TAG_DONE, 0 } };
    g = st->g_mode = CreateGadgetA(CYCLE_KIND, g, &n5, t5);

    struct NewGadget n6 = { 250, 146, 78, 20, (STRPTR)"DPI:", NULL, 6, PLACETEXT_LEFT, NULL, NULL };
    struct TagItem t6[] = { { GTCY_Labels, (IPTR)g_scan_dpi_lbls }, { GTCY_Active, (IPTR)scanp_dpi_idx(st->ed.dpi) }, { TAG_DONE, 0 } };
    g = st->g_dpi = CreateGadgetA(CYCLE_KIND, g, &n6, t6);

    struct NewGadget n7 = { 398, 146, 100, 20, (STRPTR)"Format:", NULL, 7, PLACETEXT_LEFT, NULL, NULL };
    struct TagItem t7[] = { { GTCY_Labels, (IPTR)g_scan_fmt_lbls }, { GTCY_Active, (IPTR)st->ed.out_format }, { TAG_DONE, 0 } };
    g = st->g_fmt = CreateGadgetA(CYCLE_KIND, g, &n7, t7);

    struct NewGadget n8 = { 84, 174, 198, 20, (STRPTR)"CopyPrn:", NULL, 8, PLACETEXT_LEFT, NULL, NULL };
    struct TagItem t8[] = { { GTCY_Labels, (IPTR)g_scan_prn_lbls }, { GTCY_Active, (IPTR)st->ed.copy_printer_drv }, { TAG_DONE, 0 } };
    g = st->g_pdrv = CreateGadgetA(CYCLE_KIND, g, &n8, t8);

    struct NewGadget n9 = { 346, 174, 152, 20, (STRPTR)"PrnTr:", NULL, 9, PLACETEXT_LEFT, NULL, NULL };
    struct TagItem t9[] = { { GTCY_Labels, (IPTR)g_scan_prntr_lbls }, { GTCY_Active, (IPTR)st->ed.copy_printer_trans }, { TAG_DONE, 0 } };
    g = st->g_ptr = CreateGadgetA(CYCLE_KIND, g, &n9, t9);

    struct NewGadget n10 = { 84, 202, 198, 20, (STRPTR)"PrnHost:", NULL, 10, PLACETEXT_LEFT, NULL, NULL };
    struct TagItem t10[] = { { GTST_String, (IPTR)st->ed.copy_printer_host }, { GTST_MaxChars, 63 }, { TAG_DONE, 0 } };
    g = st->g_phost = CreateGadgetA(STRING_KIND, g, &n10, t10);

    struct NewGadget n11 = { 346, 202, 86, 20, (STRPTR)"PrnPt:", NULL, 11, PLACETEXT_LEFT, NULL, NULL };
    struct TagItem t11[] = { { GTIN_Number, (IPTR)st->ed.copy_printer_port }, { GTIN_MaxChars, 6 }, { TAG_DONE, 0 } };
    g = st->g_pport = CreateGadgetA(INTEGER_KIND, g, &n11, t11);

    struct NewGadget n12 = { 18, 232, 20, 16, (STRPTR)"Preview Print Requester before Copy", NULL, 12, PLACETEXT_RIGHT, NULL, NULL };
    struct TagItem t12[] = { { GTCB_Checked, st->ed.preview_before_copy ? 1U : 0U }, { TAG_DONE, 0 } };
    g = st->g_prev = CreateGadgetA(CHECKBOX_KIND, g, &n12, t12);

    struct NewGadget bdisc = { 18, 260, 112, 22, (STRPTR)"Discover", NULL, 20, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &bdisc, NULL);
    struct NewGadget bopen = { 140, 260, 128, 22, (STRPTR)"Open Scanner", NULL, 21, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &bopen, NULL);

    struct NewGadget bsave = { 18, 294, 92, 22, (STRPTR)"Save", NULL, 30, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &bsave, NULL);
    struct NewGadget buse  = { 212, 294, 92, 22, (STRPTR)"Use", NULL, 31, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &buse, NULL);
    struct NewGadget bcan  = { 406, 294, 92, 22, (STRPTR)"Cancel", NULL, 32, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &bcan, NULL);

    st->glist = glist;
    wb_strcpy(st->status, "ScannerPrefs ready (USB / WiFi-eSCL / WiFi-BJNP).");
    struct TagItem wt[] = {
        { WA_Left, 180 }, { WA_Top, 72 }, { WA_Width, 530 }, { WA_Height, 392 },
        { WA_Title, (IPTR)"Scanner Preferences" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ACTIVATE | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL },
        { WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_GADGETUP | IDCMP_MOUSEBUTTONS },
        { WA_Gadgets, (IPTR)glist }, { WA_UserData, (IPTR)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = scanp_draw; w->OnEvent = scanp_ev; w->OnClose = scanp_close; }
    else { FreeGadgets(glist); wb_free(st); }
    intuition_redraw_all();
}

/* ==================== Downloads Folder Preferences & Relocation ==================== */
wb_downloads_prefs_t g_downloads_prefs = {
    "SYS:Downloads", TRUE, TRUE, FALSE
};
static BOOL g_dl_prefs_loaded = FALSE;

static void dl_normalize_path(const char *in, char *out, size_t cap) {
    if (!out || cap < 4) return;
    if (!in || !in[0]) { wb_strncpy(out, "SYS:Downloads", cap - 1); out[cap - 1] = 0; return; }
    while (*in == ' ' || *in == '\t') in++;
    size_t n = 0;
    while (in[n] && n + 1 < cap) { out[n] = in[n]; n++; }
    out[n] = 0;
    while (n > 1 && (out[n - 1] == ' ' || out[n - 1] == '\t' || out[n - 1] == '/')) {
        if (out[n - 1] == '/' && n == 1) break;
        out[--n] = 0;
    }
    if (!out[0]) { wb_strncpy(out, "SYS:Downloads", cap - 1); out[cap - 1] = 0; }
}

void wb_downloads_prefs_load(void) {
    g_dl_prefs_loaded = TRUE;
    wb_downloads_prefs_t tmp;
    wb_memset(&tmp, 0, sizeof(tmp));
    BOOL ok = load_pref_iff("downloads.prefs", MAKE_ID('D','N','L','D'),
                            &tmp, (ULONG)sizeof(tmp), (ULONG)sizeof(tmp));
    if (ok && tmp.dir_amiga[0]) {
        dl_normalize_path(tmp.dir_amiga, g_downloads_prefs.dir_amiga, sizeof(g_downloads_prefs.dir_amiga));
        g_downloads_prefs.move_existing    = tmp.move_existing ? TRUE : FALSE;
        g_downloads_prefs.auto_create      = tmp.auto_create ? TRUE : FALSE;
        g_downloads_prefs.open_on_complete = tmp.open_on_complete ? TRUE : FALSE;
    } else {
        wb_strcpy(g_downloads_prefs.dir_amiga, "SYS:Downloads");
        g_downloads_prefs.move_existing = TRUE;
        g_downloads_prefs.auto_create = TRUE;
        g_downloads_prefs.open_on_complete = FALSE;
    }
}

int wb_downloads_prefs_save(BOOL permanent) {
    save_pref_iff("ENV:Sys/downloads.prefs", MAKE_ID('D','N','L','D'),
                  &g_downloads_prefs, (ULONG)sizeof(g_downloads_prefs));
    if (permanent) {
        save_pref_iff("ENVARC:Sys/downloads.prefs", MAKE_ID('D','N','L','D'),
                      &g_downloads_prefs, (ULONG)sizeof(g_downloads_prefs));
    }
    return 0;
}

const char *wb_downloads_get_dir(void) {
    if (!g_dl_prefs_loaded) wb_downloads_prefs_load();
    return g_downloads_prefs.dir_amiga[0] ? g_downloads_prefs.dir_amiga : "SYS:Downloads";
}

void wb_downloads_get_posix_dir(char *out, size_t cap) {
    if (!out || cap == 0) return;
    const char *ap = wb_downloads_get_dir();
#ifdef PFS3_FREESTANDING
    /* Map Amiga assigns (SYS:, RAM:, DH0:) cleanly to POSIX VFS paths */
    if (wb_strnicmp(ap, "SYS:", 4) == 0) {
        wb_snprintf(out, cap, "/sys%s%s", (ap[4] && ap[4] != '/') ? "/" : "", ap + 4);
    } else if (wb_strnicmp(ap, "RAM:", 4) == 0) {
        wb_snprintf(out, cap, "/tmp%s%s", (ap[4] && ap[4] != '/') ? "/" : "", ap + 4);
    } else if (wb_strnicmp(ap, "DH0:", 4) == 0) {
        wb_snprintf(out, cap, "/sys%s%s", (ap[4] && ap[4] != '/') ? "/" : "", ap + 4);
    } else if (wb_strnicmp(ap, "DH1:", 4) == 0) {
        wb_snprintf(out, cap, "/mnt/dh1%s%s", (ap[4] && ap[4] != '/') ? "/" : "", ap + 4);
    } else {
        wb_strncpy(out, ap, cap - 1);
        out[cap - 1] = 0;
    }
#else
    wb_strncpy(out, ap, cap - 1);
    out[cap - 1] = 0;
#endif
}

static int dl_ensure_dir(const char *path) {
#ifdef PFS3_FREESTANDING
    fs_stat_t st;
    if (vfs_stat(path, &st) == 0 && (st.mode & FS_MODE_IFMT) == FS_MODE_IFDIR) return 0;
    return vfs_mkdir(path);
#else
    (void)path;
    return 0;
#endif
}

static int dl_move_files(const char *old_dir, const char *new_dir) {
#ifdef PFS3_FREESTANDING
    if (wb_stricmp(old_dir, new_dir) == 0) return 0;
    fs_dirent_t *ents = (fs_dirent_t *)wb_zalloc(sizeof(fs_dirent_t) * 64U);
    if (!ents) return 0;
    int n = vfs_readdir(old_dir, ents, 64);
    int moved = 0;
    for (int i = 0; i < n; i++) {
        if (ents[i].is_dir) continue;
        if (ents[i].name[0] == '.' || wb_stricmp(ents[i].name, "README.txt") == 0) continue;
        char sf[256], df[256];
        wb_snprintf(sf, sizeof(sf), "%s/%s", old_dir, ents[i].name);
        wb_snprintf(df, sizeof(df), "%s/%s", new_dir, ents[i].name);
        UBYTE *buf = NULL; ULONG blen = 0;
        if (wb_file_read_all(sf, &buf, &blen) == 0 && buf) {
            if (vfs_write_all(df, buf, blen) == 0) {
                (void)vfs_unlink(sf);
                moved++;
            }
            wb_free(buf);
        }
    }
    wb_free(ents);
    return moved;
#else
    (void)old_dir; (void)new_dir;
    return 0;
#endif
}

int wb_downloads_relocate(const char *new_path, BOOL move_existing) {
    wb_downloads_prefs_load();
    char norm[160], oldp[160];
    wb_strncpy(oldp, g_downloads_prefs.dir_amiga, sizeof(oldp) - 1);
    oldp[sizeof(oldp) - 1] = 0;
    dl_normalize_path(new_path, norm, sizeof(norm));
    if (g_downloads_prefs.auto_create) (void)dl_ensure_dir(norm);
    if (move_existing && wb_stricmp(oldp, norm) != 0) {
        (void)dl_move_files(oldp, norm);
    }
    wb_strncpy(g_downloads_prefs.dir_amiga, norm, sizeof(g_downloads_prefs.dir_amiga) - 1);
    g_downloads_prefs.dir_amiga[sizeof(g_downloads_prefs.dir_amiga) - 1] = 0;
    (void)wb_downloads_prefs_save(TRUE);
    if (wb_desktop_is_running()) {
        wb_desktop_refresh_volumes();
        char msg[192];
        wb_snprintf(msg, sizeof(msg), "Downloads folder set to %s", norm);
        wb_desktop_set_status(msg);
    }
    return 0;
}

typedef struct dlp_st {
    char dir_buf[160];
    BOOL move_ex;
    BOOL auto_cr;
    BOOL open_oc;
    char status[128];
    struct Gadget *glist, *g_dir, *g_move, *g_auto, *g_open;
} dlp_st_t;

static void dlp_sync(dlp_st_t *st) {
    if (st->g_dir && st->g_dir->SpecialInfo) {
        struct StringInfo *si = (struct StringInfo *)st->g_dir->SpecialInfo;
        if (si->Buffer) dl_normalize_path((const char *)si->Buffer, st->dir_buf, sizeof(st->dir_buf));
    }
    if (st->g_move) st->move_ex = gt_get_val(st->g_move) ? TRUE : FALSE;
    if (st->g_auto) st->auto_cr = gt_get_val(st->g_auto) ? TRUE : FALSE;
    if (st->g_open) st->open_oc = gt_get_val(st->g_open) ? TRUE : FALSE;
}

static void dlp_draw(struct Window *w, struct RastPort *rp) {
    dlp_st_t *st = (dlp_st_t *)w->UserData;
    LONG iw = w->Width - w->BorderLeft - w->BorderRight;
    LONG ih = w->Height - w->BorderTop - w->BorderBottom;
    gfx_fill_rect_argb(rp, 0, 0, iw, ih, 0xFFBBBBBCU);
    gfx_draw_bevel(rp, 8, 8, iw - 16, 42, TRUE, 0xFFFFFFFFU, 0xFF555555U);
    gfx_draw_text_argb(rp, 14, 22, "Desktop Downloads Folder Preferences", -1, 0xFF003366U, 0, FALSE);
    if (!st) return;
    char l1[160];
    wb_snprintf(l1, sizeof(l1), "Active: %s", wb_downloads_get_dir());
    gfx_draw_text_argb(rp, 14, 39, l1, -1, 0xFF004422U, 0, FALSE);
    gfx_fill_rect_argb(rp, 8, ih - 24, iw - 16, 18, 0xFF2B4C7EU);
    gfx_draw_text_argb(rp, 14, ih - 11, st->status[0] ? st->status : "Ready.", -1, 0xFFFFFFFFU, 0, FALSE);
}

static void dlp_close(struct Window *w) {
    dlp_st_t *st = (dlp_st_t *)w->UserData;
    w->UserData = NULL;
    CloseWindow(w);
    if (st) { if (st->glist) FreeGadgets(st->glist); wb_free(st); }
}

static void dlp_ev(struct Window *w, struct IntuiMessage *m) {
    dlp_st_t *st = (dlp_st_t *)w->UserData;
    if (!st) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { dlp_close(w); return; }
    if (m->Class == IDCMP_GADGETUP && m->IAddress) {
        UWORD gid = ((struct Gadget *)m->IAddress)->GadgetID;
        dlp_sync(st);
        if (gid == 2) {
            struct FileRequester *fr = (struct FileRequester *)AllocAslRequest(ASL_FileRequest, NULL);
            if (fr) {
                struct TagItem ft[] = {
                    { ASLFR_TitleText, (IPTR)"Choose Downloads Folder" },
                    { ASLFR_InitialDrawer, (IPTR)st->dir_buf },
                    { TAG_DONE, 0 }
                };
                if (AslRequest(fr, ft) && fr->fr_Drawer[0]) {
                    dl_normalize_path(fr->fr_Drawer, st->dir_buf, sizeof(st->dir_buf));
                    if (st->g_dir && st->g_dir->SpecialInfo) {
                        struct StringInfo *si = (struct StringInfo *)st->g_dir->SpecialInfo;
                        if (si->Buffer) wb_strncpy((char *)si->Buffer, st->dir_buf, 159);
                    }
                    wb_snprintf(st->status, sizeof(st->status), "Selected: %s", st->dir_buf);
                }
                FreeAslRequest(fr);
                intuition_redraw_window(w);
            }
        } else if (gid == 10) {
            wb_desktop_open_drawer(wb_downloads_get_dir());
        } else if (gid == 11) {
            wb_strcpy(st->dir_buf, "SYS:Downloads");
            if (st->g_dir && st->g_dir->SpecialInfo) {
                struct StringInfo *si = (struct StringInfo *)st->g_dir->SpecialInfo;
                if (si->Buffer) wb_strcpy((char *)si->Buffer, "SYS:Downloads");
            }
            wb_strcpy(st->status, "Reset path to default SYS:Downloads.");
            intuition_redraw_window(w);
        } else if (gid == 20 || gid == 21) {
            g_downloads_prefs.move_existing    = st->move_ex;
            g_downloads_prefs.auto_create      = st->auto_cr;
            g_downloads_prefs.open_on_complete = st->open_oc;
            (void)wb_downloads_relocate(st->dir_buf, st->move_ex);
            if (gid == 21) (void)wb_downloads_prefs_save(FALSE);
            dlp_close(w);
        } else if (gid == 22) {
            dlp_close(w);
        }
    }
}

void wb_app_prefs_downloads(void) {
    wb_downloads_prefs_load();
    dlp_st_t *st = (dlp_st_t *)wb_zalloc(sizeof(dlp_st_t));
    if (!st) return;
    wb_strncpy(st->dir_buf, g_downloads_prefs.dir_amiga, sizeof(st->dir_buf) - 1);
    st->move_ex = g_downloads_prefs.move_existing;
    st->auto_cr = g_downloads_prefs.auto_create;
    st->open_oc = g_downloads_prefs.open_on_complete;
    wb_strcpy(st->status, "Relocate desktop Downloads folder and persist in ENVARC:Sys.");

    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget n1 = { 132, 68, 286, 20, (STRPTR)"Download Dir:", NULL, 1, PLACETEXT_LEFT, NULL, NULL };
    struct TagItem t1[] = { { GTST_String, (IPTR)st->dir_buf }, { GTST_MaxChars, 159 }, { TAG_DONE, 0 } };
    g = st->g_dir = CreateGadgetA(STRING_KIND, g, &n1, t1);

    struct NewGadget n2 = { 424, 68, 72, 20, (STRPTR)"Browse...", NULL, 2, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n2, NULL);

    struct NewGadget n3 = { 20, 98, 20, 16, (STRPTR)"Move existing files on relocate", NULL, 3, PLACETEXT_RIGHT, NULL, NULL };
    struct TagItem t3[] = { { GTCB_Checked, st->move_ex ? 1U : 0U }, { TAG_DONE, 0 } };
    g = st->g_move = CreateGadgetA(CHECKBOX_KIND, g, &n3, t3);

    struct NewGadget n4 = { 20, 120, 20, 16, (STRPTR)"Auto-create folder if missing", NULL, 4, PLACETEXT_RIGHT, NULL, NULL };
    struct TagItem t4[] = { { GTCB_Checked, st->auto_cr ? 1U : 0U }, { TAG_DONE, 0 } };
    g = st->g_auto = CreateGadgetA(CHECKBOX_KIND, g, &n4, t4);

    struct NewGadget n5 = { 20, 142, 20, 16, (STRPTR)"Open Downloads folder on complete", NULL, 5, PLACETEXT_RIGHT, NULL, NULL };
    struct TagItem t5[] = { { GTCB_Checked, st->open_oc ? 1U : 0U }, { TAG_DONE, 0 } };
    g = st->g_open = CreateGadgetA(CHECKBOX_KIND, g, &n5, t5);

    struct NewGadget bo = { 18, 172, 118, 22, (STRPTR)"Open Folder", NULL, 10, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &bo, NULL);
    struct NewGadget br = { 146, 172, 122, 22, (STRPTR)"Reset Default", NULL, 11, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &br, NULL);

    struct NewGadget bs = { 18, 206, 92, 22, (STRPTR)"Save", NULL, 20, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &bs, NULL);
    struct NewGadget bu = { 208, 206, 92, 22, (STRPTR)"Use", NULL, 21, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &bu, NULL);
    struct NewGadget bc = { 404, 206, 92, 22, (STRPTR)"Cancel", NULL, 22, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &bc, NULL);

    st->glist = glist;
    struct TagItem wt[] = {
        { WA_Left, 200 }, { WA_Top, 110 }, { WA_Width, 526 }, { WA_Height, 282 },
        { WA_Title, (IPTR)"Downloads Preferences" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ACTIVATE | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL },
        { WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_GADGETUP | IDCMP_MOUSEBUTTONS },
        { WA_Gadgets, (IPTR)glist }, { WA_UserData, (IPTR)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = dlp_draw; w->OnEvent = dlp_ev; w->OnClose = dlp_close; }
    else { FreeGadgets(glist); wb_free(st); }
    intuition_redraw_all();
}

void wb_app_amigaweb(const char *url) {
#ifdef PFS3_FREESTANDING
    char cmd[320];
    if (url && url[0]) wb_snprintf(cmd, sizeof(cmd), "/usr/bin/amigaweb --url \"%s\"", url);
    else wb_strcpy(cmd, "/usr/bin/amigaweb");
    wb_desktop_run_command(cmd);
#else
    (void)url;
#endif
}

#ifdef PFS3_FREESTANDING
static void dl_tok(const char **pp, char *out, size_t cap) {
    const char *p = *pp;
    while (*p == ' ' || *p == '\t') p++;
    size_t i = 0;
    if (*p == '"') {
        p++;
        while (*p && *p != '"' && i + 1 < cap) out[i++] = *p++;
        if (*p == '"') p++;
    } else {
        while (*p && *p != ' ' && *p != '\t' && i + 1 < cap) out[i++] = *p++;
    }
    out[i] = 0;
    *pp = p;
}

int cmd_downloadsprefs(const char *args) {
    wb_downloads_prefs_load();
    const char *p = args ? args : "";
    char op[32], arg1[160], arg2[32];
    dl_tok(&p, op, sizeof(op));
    if (!op[0]) {
        if (wb_desktop_is_running()) { wb_app_prefs_downloads(); return 0; }
        wb_strcpy(op, "SHOW");
    }
    if (wb_stricmp(op, "SHOW") == 0) {
        char px[192];
        wb_downloads_get_posix_dir(px, sizeof(px));
        kcon_printf("Downloads Folder: %s (POSIX: %s)\n", wb_downloads_get_dir(), px);
        kcon_printf("  MoveExisting=%s AutoCreate=%s OpenOnComplete=%s\n",
                    g_downloads_prefs.move_existing ? "ON" : "OFF",
                    g_downloads_prefs.auto_create ? "ON" : "OFF",
                    g_downloads_prefs.open_on_complete ? "ON" : "OFF");
        return 0;
    }
    if (wb_stricmp(op, "RESET") == 0) {
        (void)wb_downloads_relocate("SYS:Downloads", TRUE);
        kcon_puts("DownloadsPrefs: reset to SYS:Downloads\n");
        return 0;
    }
    if (wb_stricmp(op, "SET") == 0) {
        dl_tok(&p, arg1, sizeof(arg1));
        dl_tok(&p, arg2, sizeof(arg2));
        if (!arg1[0]) { kcon_puts("Usage: DownloadsPrefs SET <dir> [MOVE]\n"); return 10; }
        BOOL mv = (wb_stricmp(arg2, "MOVE") == 0);
        (void)wb_downloads_relocate(arg1, mv);
        kcon_printf("DownloadsPrefs: active folder set to %s (move=%s)\n",
                    wb_downloads_get_dir(), mv ? "ON" : "OFF");
        return 0;
    }
    kcon_puts("Usage: DownloadsPrefs [SHOW | SET <dir> [MOVE] | RESET]\n");
    return 10;
}

int cmd_downloads(const char *args) {
    (void)args;
    const char *d = wb_downloads_get_dir();
    if (wb_desktop_is_running()) {
        wb_desktop_open_drawer(d);
        kcon_printf("Downloads: opened %s\n", d);
    } else {
        kcon_printf("Downloads: %s\n", d);
    }
    return 0;
}

int cmd_amigaweb(const char *args) {
    return exec_any_binary("/usr/bin/amigaweb", (args && args[0]) ? args : "");
}
#endif

/* ==================== Memory Preferences (MemPrefs: High-Mem & RAD:) ==================== */
#ifdef PFS3_FREESTANDING
#include "k68_hmem.h"
#endif

static const uint32_t g_mp_fast_opts[] = { 0, 64, 128, 256, 512 };
static const uint32_t g_mp_rad_opts[]  = { 0, 64, 256, 512, 1024, 2048, 3072 };
static const char *const g_mp_fs_opts[] = { "PFS3", "FFS", "FAT32" };

typedef struct memp_st {
    struct Gadget *glist;
    int  fast_idx;
    int  rad_idx;
    int  fs_idx;
    char label[32];
    char status[128];
} memp_st_t;

static int mp_pick_fast_idx(uint32_t mib) {
    for (int i = 0; i < 5; i++) if (g_mp_fast_opts[i] == mib) return i;
    return 0;
}

static int mp_pick_rad_idx(uint32_t mib) {
    for (int i = 0; i < 7; i++) if (g_mp_rad_opts[i] == mib) return i;
    return 0;
}

static int mp_pick_fs_idx(const char *fs) {
    for (int i = 0; i < 3; i++) if (fs && wb_stricmp(g_mp_fs_opts[i], fs) == 0) return i;
    return 0;
}

static void memp_draw(struct Window *w, struct RastPort *rp) {
    memp_st_t *st = (memp_st_t *)w->UserData;
    if (!st) return;
    LONG iw = w->Width - w->BorderLeft - w->BorderRight;
    LONG ih = w->Height - w->BorderTop - w->BorderBottom;
    ULONG bg = 0xFFAAAAAAU, fg = 0xFF000000U, hi = 0xFF1E3E6EU, sh = 0xFFFFFFFFU, dk = 0xFF444444U;
    gfx_fill_rect_argb(rp, 8, 8, iw - 16, 66, 0xFFB8C0C8U);
    gfx_draw_line_argb(rp, 8, 8, iw - 9, 8, sh);
    gfx_draw_line_argb(rp, 8, 73, iw - 9, 73, dk);
    char l1[96], l2[96], l3[96];
#ifdef PFS3_FREESTANDING
    k68_hmem_info_t inf;
    k68_hmem_get_info(&inf);
    if (inf.present) {
        wb_snprintf(l1, sizeof(l1), "PC Pool: %lu MiB total / %lu MiB free",
                    (unsigned long)(inf.total_bytes >> 20), (unsigned long)(inf.free_bytes >> 20));
        wb_snprintf(l2, sizeof(l2), "Banks: %lu x 2032 MiB @ $%08lX (active=%lu)",
                    (unsigned long)inf.bank_count, (unsigned long)inf.win_base, (unsigned long)inf.bank_sel);
        wb_snprintf(l3, sizeof(l3), "Exec Fast RAM: %lu MiB | RAD drives: %lu | Extents: %lu",
                    (unsigned long)(inf.fast_bytes >> 20), (unsigned long)inf.rad_count, (unsigned long)inf.handles);
    } else {
        wb_strcpy(l1, "PC Pool: PV_HMEM not detected");
        l2[0] = '\0'; l3[0] = '\0';
    }
#else
    wb_strcpy(l1, "PC Pool: host preview mode");
    wb_strcpy(l2, "Banks: 4 x 2032 MiB @ $80000000");
    wb_strcpy(l3, "Exec Fast RAM: 0 MiB | RAD drives: 0");
#endif
    gfx_draw_text_argb(rp, 16, 24, l1, (int)wb_strlen(l1), hi, bg, FALSE);
    gfx_draw_text_argb(rp, 16, 42, l2, (int)wb_strlen(l2), fg, bg, FALSE);
    gfx_draw_text_argb(rp, 16, 60, l3, (int)wb_strlen(l3), fg, bg, FALSE);

    char b1[64], b2[64], b3[64];
    wb_snprintf(b1, sizeof(b1), "Exec Fast RAM: %lu MiB", (unsigned long)g_mp_fast_opts[st->fast_idx]);
    wb_snprintf(b2, sizeof(b2), "Auto-RAD Size: %lu MiB (%s)",
                (unsigned long)g_mp_rad_opts[st->rad_idx], g_mp_fs_opts[st->fs_idx]);
    wb_snprintf(b3, sizeof(b3), "RAD Label: %s", st->label);
    gfx_draw_text_argb(rp, 16, 99, b1, (int)wb_strlen(b1), fg, bg, FALSE);
    gfx_draw_text_argb(rp, 16, 127, b2, (int)wb_strlen(b2), fg, bg, FALSE);
    gfx_draw_text_argb(rp, 16, 155, b3, (int)wb_strlen(b3), fg, bg, FALSE);
    gfx_fill_rect_argb(rp, 8, ih - 24, iw - 16, 20, 0xFF2B4C7EU);
    gfx_draw_text_argb(rp, 14, ih - 10, st->status, (int)wb_strlen(st->status), 0xFFFFFFFFU, 0, FALSE);
}

static void memp_close(struct Window *w) {
    memp_st_t *st = (memp_st_t *)w->UserData;
    CloseWindow(w);
    if (st) { if (st->glist) FreeGadgets(st->glist); wb_free(st); }
}

static void memp_ev(struct Window *w, struct IntuiMessage *m) {
    memp_st_t *st = (memp_st_t *)w->UserData;
    if (!st) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { memp_close(w); return; }
    if (m->Class == IDCMP_GADGETUP && m->IAddress) {
        UWORD gid = ((struct Gadget *)m->IAddress)->GadgetID;
        if (gid == 1) { st->fast_idx = (st->fast_idx + 1) % 5; }
        else if (gid == 2) { st->rad_idx = (st->rad_idx + 1) % 7; }
        else if (gid == 3) { st->fs_idx = (st->fs_idx + 1) % 3; }
#ifdef PFS3_FREESTANDING
        else if (gid == 10) { /* Apply Fast RAM */
            uint32_t target = g_mp_fast_opts[st->fast_idx];
            if (k68_hmem_fastram_mib() && target != k68_hmem_fastram_mib()) (void)k68_hmem_fastram_detach();
            int rc = (target == 0) ? k68_hmem_fastram_detach() : k68_hmem_fastram_attach(target);
            wb_snprintf(st->status, sizeof(st->status), "Fast RAM -> %lu MiB: %s",
                        (unsigned long)target, k68_hmem_strerror(rc));
        } else if (gid == 11) { /* Create RAD now */
            uint32_t mib = g_mp_rad_opts[st->rad_idx];
            if (mib == 0) wb_strcpy(st->status, "Select a non-zero RAD size first.");
            else {
                char dev[16];
                int rc = hmem_rad_create(mib, g_mp_fs_opts[st->fs_idx], st->label, dev, sizeof(dev));
                if (rc == 0) wb_snprintf(st->status, sizeof(st->status), "Mounted %s: (%lu MiB %s)", dev, (unsigned long)mib, g_mp_fs_opts[st->fs_idx]);
                else wb_snprintf(st->status, sizeof(st->status), "RAD failed: %s", k68_hmem_strerror(rc));
            }
        } else if (gid == 12) { /* Remove RAD */
            int rc = hmem_rad_remove("RAD");
            wb_strcpy(st->status, rc == 0 ? "Removed RAD: and freed PC pool memory." : "No RAD: mounted.");
        } else if (gid == 13) { /* Bank SelfTest */
            (void)k68_hmem_bank_selftest(4, st->status, sizeof(st->status));
        } else if (gid == 20) { /* Save */
            k68_hmem_prefs_t p;
            k68_hmem_prefs_defaults(&p);
            p.fastram_mib = g_mp_fast_opts[st->fast_idx];
            p.rad_mib = g_mp_rad_opts[st->rad_idx];
            wb_strncpy(p.rad_fs, g_mp_fs_opts[st->fs_idx], sizeof(p.rad_fs) - 1);
            wb_strncpy(p.rad_label, st->label, sizeof(p.rad_label) - 1);
            (void)k68_hmem_prefs_save(&p, NULL);
            memp_close(w);
            return;
        }
#endif
        else if (gid == 22) { memp_close(w); return; }
        intuition_redraw_window(w);
    }
}

void wb_app_prefs_memory(void) {
    memp_st_t *st = (memp_st_t *)wb_zalloc(sizeof(memp_st_t));
    if (!st) return;
    wb_strcpy(st->label, "BigRAM");
    wb_strcpy(st->status, "Extended PC Memory (>4 GiB) & RAD: manager ready.");
#ifdef PFS3_FREESTANDING
    k68_hmem_prefs_t p;
    (void)k68_hmem_prefs_load(&p, NULL);
    st->fast_idx = mp_pick_fast_idx(p.fastram_mib);
    st->rad_idx  = mp_pick_rad_idx(p.rad_mib);
    st->fs_idx   = mp_pick_fs_idx(p.rad_fs);
    if (p.rad_label[0]) wb_strncpy(st->label, p.rad_label, sizeof(st->label) - 1);
#endif
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget n1  = { 300, 102, 180, 22, (STRPTR)"Cycle FastRAM", NULL, 1, 0, NULL, NULL };
    struct NewGadget n2  = { 300, 130, 180, 22, (STRPTR)"Cycle RAD Size", NULL, 2, 0, NULL, NULL };
    struct NewGadget n3  = { 300, 158, 180, 22, (STRPTR)"Cycle RAD FS", NULL, 3, 0, NULL, NULL };
    struct NewGadget n10 = { 14,  192, 110, 24, (STRPTR)"Apply Fast", NULL, 10, 0, NULL, NULL };
    struct NewGadget n11 = { 130, 192, 110, 24, (STRPTR)"Create RAD", NULL, 11, 0, NULL, NULL };
    struct NewGadget n12 = { 246, 192, 110, 24, (STRPTR)"Remove RAD", NULL, 12, 0, NULL, NULL };
    struct NewGadget n13 = { 362, 192, 118, 24, (STRPTR)"Test Banks", NULL, 13, 0, NULL, NULL };
    struct NewGadget n20 = { 14,  228, 110, 24, (STRPTR)"Save", NULL, 20, 0, NULL, NULL };
    struct NewGadget n22 = { 370, 228, 110, 24, (STRPTR)"Close", NULL, 22, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n1, NULL);
    g = CreateGadgetA(BUTTON_KIND, g, &n2, NULL);
    g = CreateGadgetA(BUTTON_KIND, g, &n3, NULL);
    g = CreateGadgetA(BUTTON_KIND, g, &n10, NULL);
    g = CreateGadgetA(BUTTON_KIND, g, &n11, NULL);
    g = CreateGadgetA(BUTTON_KIND, g, &n12, NULL);
    g = CreateGadgetA(BUTTON_KIND, g, &n13, NULL);
    g = CreateGadgetA(BUTTON_KIND, g, &n20, NULL);
    CreateGadgetA(BUTTON_KIND, g, &n22, NULL);
    st->glist = glist;
    struct TagItem wt[] = {
        { WA_Left, 180 }, { WA_Top, 90 }, { WA_Width, 514 }, { WA_Height, 308 },
        { WA_Title, (IPTR)"Memory Preferences (High-Mem & RAD:)" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ACTIVATE | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL },
        { WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_GADGETUP },
        { WA_Gadgets, (IPTR)glist }, { WA_UserData, (IPTR)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = memp_draw; w->OnEvent = memp_ev; w->OnClose = memp_close; }
    else { FreeGadgets(glist); wb_free(st); }
    intuition_redraw_all();
}

#ifdef PFS3_FREESTANDING
int cmd_memprefs(const char *args) {
    k68_hmem_prefs_t p;
    (void)k68_hmem_prefs_load(&p, NULL);
    const char *s = args ? args : "";
    char op[32], a1[32], a2[32], a3[32];
    dl_tok(&s, op, sizeof(op));
    if (!op[0]) {
        if (wb_desktop_is_running()) { wb_app_prefs_memory(); return 0; }
        wb_strcpy(op, "SHOW");
    }
    if (wb_stricmp(op, "SHOW") == 0) {
        kcon_printf("MemPrefs (ENVARC:Sys/highmem.prefs): FASTRAM=%lu MiB, RAD=%lu MiB (%s '%s')\n",
                    (unsigned long)p.fastram_mib, (unsigned long)p.rad_mib, p.rad_fs, p.rad_label);
        return 0;
    }
    if (wb_stricmp(op, "FASTRAM") == 0) {
        dl_tok(&s, a1, sizeof(a1));
        p.fastram_mib = (uint32_t)wb_atoi(a1);
        (void)k68_hmem_prefs_save(&p, NULL);
        kcon_printf("MemPrefs: FASTRAM_MIB=%lu saved\n", (unsigned long)p.fastram_mib);
        return 0;
    }
    if (wb_stricmp(op, "RAD") == 0) {
        dl_tok(&s, a1, sizeof(a1)); dl_tok(&s, a2, sizeof(a2)); dl_tok(&s, a3, sizeof(a3));
        p.rad_mib = (uint32_t)wb_atoi(a1);
        if (a2[0]) wb_strncpy(p.rad_fs, a2, sizeof(p.rad_fs) - 1);
        if (a3[0]) wb_strncpy(p.rad_label, a3, sizeof(p.rad_label) - 1);
        (void)k68_hmem_prefs_save(&p, NULL);
        kcon_printf("MemPrefs: RAD=%lu MiB %s '%s' saved\n", (unsigned long)p.rad_mib, p.rad_fs, p.rad_label);
        return 0;
    }
    if (wb_stricmp(op, "RESET") == 0) {
        k68_hmem_prefs_defaults(&p);
        (void)k68_hmem_prefs_save(&p, NULL);
        kcon_puts("MemPrefs: reset to defaults\n");
        return 0;
    }
    if (wb_stricmp(op, "SAVE") == 0) {
        (void)k68_hmem_prefs_save(&p, NULL);
        kcon_puts("MemPrefs: saved ENVARC:Sys/highmem.prefs\n");
        return 0;
    }
    kcon_puts("Usage: MemPrefs [SHOW | FASTRAM <MiB> | RAD <MiB> [FS] [LABEL] | SAVE | RESET]\n");
    return 10;
}
#endif

/* ==================== Google Drive Preferences (GDrivePrefs) ==================== */
#define GD_PREFS_INI "ENVARC:GDrive/config.ini"

typedef struct {
    char api_base[192];
    char upload_base[192];
    char token_url[192];
    char client_id[160];
    char client_secret[160];
    char refresh_token[256];
    char label[36];
    char cacert[192];
    BOOL auto_sync;
    int  insecure;
} gd_ini_t;

static void gd_trim(char *s) {
    size_t n = wb_strlen(s);
    while (n > 0 && (s[n - 1] == '\r' || s[n - 1] == '\n' || s[n - 1] == ' ' || s[n - 1] == '\t')) {
        s[--n] = '\0';
    }
    size_t i = 0;
    while (s[i] == ' ' || s[i] == '\t') i++;
    if (i > 0) {
        size_t j = 0;
        while (s[i + j]) { s[j] = s[i + j]; j++; }
        s[j] = '\0';
    }
}

static void gd_ini_load(gd_ini_t *c) {
    wb_memset(c, 0, sizeof(*c));
    wb_strcpy(c->api_base, "https://www.googleapis.com/drive/v3");
    wb_strcpy(c->upload_base, "https://www.googleapis.com/upload/drive/v3");
    wb_strcpy(c->token_url, "https://oauth2.googleapis.com/token");
    wb_strcpy(c->label, "GoogleDrive");
    wb_strcpy(c->cacert, "/etc/ssl/certs/ca-certificates.crt");
    c->auto_sync = TRUE;
    UBYTE *buf = NULL; ULONG len = 0;
    if (wb_file_read_all(GD_PREFS_INI, &buf, &len) != 0 || !buf) return;
    char *s = (char *)buf;
    while (*s) {
        char line[512]; size_t k = 0;
        while (*s && *s != '\n' && k + 1 < sizeof(line)) line[k++] = *s++;
        if (*s == '\n') s++;
        line[k] = '\0';
        gd_trim(line);
        if (!line[0] || line[0] == '#' || line[0] == ';' || line[0] == '[') continue;
        char *eq = (char *)wb_strchr(line, '=');
        if (!eq) continue;
        *eq++ = '\0';
        gd_trim(line); gd_trim(eq);
        if (wb_strcmp(line, "api_base") == 0 && eq[0]) wb_strncpy(c->api_base, eq, sizeof(c->api_base) - 1);
        else if (wb_strcmp(line, "upload_base") == 0 && eq[0]) wb_strncpy(c->upload_base, eq, sizeof(c->upload_base) - 1);
        else if (wb_strcmp(line, "token_url") == 0 && eq[0]) wb_strncpy(c->token_url, eq, sizeof(c->token_url) - 1);
        else if (wb_strcmp(line, "client_id") == 0) wb_strncpy(c->client_id, eq, sizeof(c->client_id) - 1);
        else if (wb_strcmp(line, "client_secret") == 0) wb_strncpy(c->client_secret, eq, sizeof(c->client_secret) - 1);
        else if (wb_strcmp(line, "refresh_token") == 0) wb_strncpy(c->refresh_token, eq, sizeof(c->refresh_token) - 1);
        else if (wb_strcmp(line, "label") == 0 && eq[0]) wb_strncpy(c->label, eq, sizeof(c->label) - 1);
        else if (wb_strcmp(line, "cacert") == 0 && eq[0]) wb_strncpy(c->cacert, eq, sizeof(c->cacert) - 1);
        else if (wb_strcmp(line, "auto_sync") == 0) c->auto_sync = (wb_atoi(eq) != 0);
        else if (wb_strcmp(line, "insecure") == 0) c->insecure = (wb_atoi(eq) != 0);
    }
    wb_free(buf);
}

static void gd_ini_save(const gd_ini_t *c) {
#ifdef PFS3_FREESTANDING
    (void)vfs_mkdir("/sys/Prefs/Env-Archive/GDrive");
#endif
    char out[1280];
    int n = wb_snprintf(out, sizeof(out),
                        "[gdrive]\n"
                        "api_base=%s\n"
                        "upload_base=%s\n"
                        "token_url=%s\n"
                        "client_id=%s\n"
                        "client_secret=%s\n"
                        "refresh_token=%s\n"
                        "label=%s\n"
                        "cacert=%s\n"
                        "auto_sync=%d\n"
                        "insecure=%d\n",
                        c->api_base, c->upload_base, c->token_url,
                        c->client_id, c->client_secret, c->refresh_token,
                        c->label, c->cacert, c->auto_sync ? 1 : 0, c->insecure ? 1 : 0);
    if (n > 0) (void)wb_file_write_all(GD_PREFS_INI, out, (ULONG)n);
}

typedef struct {
    struct Gadget *glist;
    struct Gadget *g_api;
    struct Gadget *g_lbl;
    struct Gadget *g_cid;
    struct Gadget *g_auto;
    gd_ini_t       cfg;
    char           status[128];
} gdp_st_t;

static void gdp_sync_from_ui(gdp_st_t *st) {
    if (st->g_api && st->g_api->SpecialInfo) {
        struct StringInfo *si = (struct StringInfo *)st->g_api->SpecialInfo;
        if (si->Buffer) wb_strncpy(st->cfg.api_base, (const char *)si->Buffer, sizeof(st->cfg.api_base) - 1);
    }
    if (st->g_lbl && st->g_lbl->SpecialInfo) {
        struct StringInfo *si = (struct StringInfo *)st->g_lbl->SpecialInfo;
        if (si->Buffer) wb_strncpy(st->cfg.label, (const char *)si->Buffer, sizeof(st->cfg.label) - 1);
    }
    if (st->g_cid && st->g_cid->SpecialInfo) {
        struct StringInfo *si = (struct StringInfo *)st->g_cid->SpecialInfo;
        if (si->Buffer) wb_strncpy(st->cfg.client_id, (const char *)si->Buffer, sizeof(st->cfg.client_id) - 1);
    }
    if (st->g_auto) st->cfg.auto_sync = gt_get_val(st->g_auto) ? TRUE : FALSE;
}

static void gdp_draw(struct Window *w, struct RastPort *rp) {
    gdp_st_t *st = (gdp_st_t *)w->UserData;
    LONG iw = w->Width - w->BorderLeft - w->BorderRight;
    LONG ih = w->Height - w->BorderTop - w->BorderBottom;
    gfx_fill_rect_argb(rp, 0, 0, iw, ih, 0xFFBBBBBCU);
    if (!st) return;
    gdrive_ipc_status_t gs;
    wb_memset(&gs, 0, sizeof(gs));
#ifdef PFS3_FREESTANDING
    gdrive_vfs_get_status(&gs);
#endif
    /* Header band (inner coords, clear of gadgets starting at inner y~54) */
    gfx_fill_rect_argb(rp, 8, 6, iw - 16, 40, 0xFF1F4E8CU);
    LONG sw = (iw - 16) / 3;
    gfx_fill_rect_argb(rp, 8, 43, sw, 3, 0xFF4285F4U);
    gfx_fill_rect_argb(rp, 8 + sw, 43, sw, 3, 0xFF34A853U);
    gfx_fill_rect_argb(rp, 8 + 2 * sw, 43, (iw - 16) - 2 * sw, 3, 0xFFFBBC05U);
    gfx_draw_text_argb(rp, 16, 22, gs.mounted ? "Google Drive  [Connected]" : "Google Drive  [Disconnected]",
                       -1, 0xFFFFFFFFU, 0, TRUE);
    char acct[128];
    if (gs.mounted) {
        wb_snprintf(acct, sizeof(acct), "%s | %u item(s) | %u pending",
                    gs.email[0] ? gs.email : "OAuth2", (unsigned)gs.node_cnt, (unsigned)gs.pending_ops);
    } else {
        wb_snprintf(acct, sizeof(acct), "Refresh Token: %s",
                    st->cfg.refresh_token[0] ? "configured (hidden)" : "not set");
    }
    gfx_draw_text_argb(rp, 16, 37, acct, -1, 0xFFDCEBFFU, 0, FALSE);

    /* Quota bar */
    uint64_t tot = ((uint64_t)gs.total_hi << 32) | (uint64_t)gs.total_lo;
    uint64_t used = ((uint64_t)gs.used_hi << 32) | (uint64_t)gs.used_lo;
    if (tot == 0) tot = 15ULL * 1024ULL * 1024ULL * 1024ULL;
    LONG bx = 12, by = 152, bw = iw - 24, bh = 16;
    gfx_fill_rect_argb(rp, bx, by, bw, bh, 0xFFCCCCCCU);
    gfx_draw_bevel(rp, bx, by, bw, bh, TRUE, 0xFFFFFFFFU, 0xFF555555U);
    LONG fill = (LONG)((used * (uint64_t)(bw - 4)) / tot);
    if (used > 0 && fill < 6) fill = 6;
    if (fill > bw - 4) fill = bw - 4;
    if (gs.mounted && fill > 0) gfx_fill_rect_argb(rp, bx + 2, by + 2, fill, bh - 4, 0xFF34A853U);
    char qtxt[96];
    wb_snprintf(qtxt, sizeof(qtxt), "Storage: %lu / %lu MiB used  (GDRIVE: / GD0: / /mnt/gdrive)",
                (unsigned long)(used >> 20), (unsigned long)(tot >> 20));
    gfx_draw_text_argb(rp, bx, by - 5, qtxt, -1, 0xFF000000U, 0, FALSE);

    /* Status line */
    gfx_fill_rect_argb(rp, 8, ih - 24, iw - 16, 18, 0xFF2B4C7EU);
    gfx_draw_text_argb(rp, 14, ih - 11, st->status, -1, 0xFFFFFFFFU, 0, FALSE);
}

static void gdp_close(struct Window *w) {
    gdp_st_t *st = (gdp_st_t *)w->UserData;
    w->UserData = NULL;
    CloseWindow(w);
    if (st) { if (st->glist) FreeGadgets(st->glist); wb_free(st); }
}

static void gdp_ev(struct Window *w, struct IntuiMessage *m) {
    gdp_st_t *st = (gdp_st_t *)w->UserData;
    if (!st) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { gdp_close(w); return; }
    if (m->Class == IDCMP_GADGETUP && m->IAddress) {
        UWORD gid = ((struct Gadget *)m->IAddress)->GadgetID;
        gdp_sync_from_ui(st);
        if (gid == 10) { /* Mount */
            gd_ini_save(&st->cfg);
#ifdef PFS3_FREESTANDING
            int rc = cmd_mountgdrive("--mount");
            wb_snprintf(st->status, sizeof(st->status), rc == 0 ? "Mounted GDRIVE: successfully." : "Mount failed (check OAuth2/network).");
#endif
            intuition_redraw_all();
        } else if (gid == 11) { /* Sync Now */
#ifdef PFS3_FREESTANDING
            int rc = cmd_mountgdrive("--sync");
            wb_snprintf(st->status, sizeof(st->status), rc == 0 ? "Synced pending changes." : "Sync failed.");
#endif
            intuition_redraw_window(w);
        } else if (gid == 12) { /* Unmount */
#ifdef PFS3_FREESTANDING
            (void)cmd_mountgdrive("--unmount");
#endif
            wb_strcpy(st->status, "Unmounted GDRIVE:.");
            intuition_redraw_all();
        } else if (gid == 13) { /* Open GDRIVE: */
            wb_desktop_open_drawer("GDRIVE:");
        } else if (gid == 20) { /* Save */
            gd_ini_save(&st->cfg);
#ifdef PFS3_FREESTANDING
            gdrive_vfs_set_auto_sync(st->cfg.auto_sync ? true : false);
#endif
            wb_strcpy(st->status, "Saved ENVARC:GDrive/config.ini.");
            gdp_close(w);
        } else if (gid == 21) { /* Cancel */
            gdp_close(w);
        }
    }
}

void wb_app_prefs_gdrive(void) {
    gdp_st_t *st = (gdp_st_t *)wb_zalloc(sizeof(gdp_st_t));
    if (!st) return;
    gd_ini_load(&st->cfg);
    wb_strcpy(st->status, "Google Drive API v3 & OAuth2 (strict TLS via mbedTLS).");

    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget n1 = { 128, 76, 368, 20, (STRPTR)"API Base:", NULL, 1, PLACETEXT_LEFT, NULL, NULL };
    struct TagItem t1[] = { { GTST_String, (IPTR)st->cfg.api_base }, { GTST_MaxChars, 190 }, { TAG_DONE, 0 } };
    g = st->g_api = CreateGadgetA(STRING_KIND, g, &n1, t1);

    struct NewGadget n2 = { 128, 102, 180, 20, (STRPTR)"Volume Label:", NULL, 2, PLACETEXT_LEFT, NULL, NULL };
    struct TagItem t2[] = { { GTST_String, (IPTR)st->cfg.label }, { GTST_MaxChars, 32 }, { TAG_DONE, 0 } };
    g = st->g_lbl = CreateGadgetA(STRING_KIND, g, &n2, t2);

    struct NewGadget n3 = { 326, 104, 20, 16, (STRPTR)"Auto-Sync on write", NULL, 3, PLACETEXT_RIGHT, NULL, NULL };
    struct TagItem t3[] = { { GTCB_Checked, st->cfg.auto_sync ? 1U : 0U }, { TAG_DONE, 0 } };
    g = st->g_auto = CreateGadgetA(CHECKBOX_KIND, g, &n3, t3);

    struct NewGadget n4 = { 128, 128, 368, 20, (STRPTR)"Client ID:", NULL, 4, PLACETEXT_LEFT, NULL, NULL };
    struct TagItem t4[] = { { GTST_String, (IPTR)st->cfg.client_id }, { GTST_MaxChars, 158 }, { TAG_DONE, 0 } };
    g = st->g_cid = CreateGadgetA(STRING_KIND, g, &n4, t4);

    struct NewGadget bm = { 18, 206, 108, 22, (STRPTR)"Mount", NULL, 10, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &bm, NULL);
    struct NewGadget bs = { 134, 206, 114, 22, (STRPTR)"Sync Now", NULL, 11, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &bs, NULL);
    struct NewGadget bu = { 256, 206, 108, 22, (STRPTR)"Unmount", NULL, 12, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &bu, NULL);
    struct NewGadget bo = { 372, 206, 124, 22, (STRPTR)"Open GDRIVE:", NULL, 13, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &bo, NULL);

    struct NewGadget bsv = { 18, 238, 110, 22, (STRPTR)"Save", NULL, 20, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &bsv, NULL);
    struct NewGadget bcn = { 386, 238, 110, 22, (STRPTR)"Cancel", NULL, 21, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &bcn, NULL);

    st->glist = glist;
    struct TagItem wt[] = {
        { WA_Left, 330 }, { WA_Top, 280 }, { WA_Width, 528 }, { WA_Height, 316 },
        { WA_Title, (IPTR)"Google Drive Preferences" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ACTIVATE | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL },
        { WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_GADGETUP | IDCMP_MOUSEBUTTONS },
        { WA_Gadgets, (IPTR)glist }, { WA_UserData, (IPTR)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = gdp_draw; w->OnEvent = gdp_ev; w->OnClose = gdp_close; }
    else { FreeGadgets(glist); wb_free(st); }
    intuition_redraw_all();
}

#ifdef PFS3_FREESTANDING
int cmd_mountgdrive(const char *args) {
    const char *p = args ? args : "";
    while (*p == ' ' || *p == '\t') p++;
    if (!p[0] || wb_stricmp(p, "MOUNT") == 0) return exec_any_binary("/usr/sbin/gdrived", "--mount");
    if (wb_stricmp(p, "SYNC") == 0) return exec_any_binary("/usr/sbin/gdrived", "--sync");
    if (wb_stricmp(p, "UNMOUNT") == 0) return exec_any_binary("/usr/sbin/gdrived", "--unmount");
    if (wb_stricmp(p, "STATUS") == 0) return exec_any_binary("/usr/sbin/gdrived", "--status");
    if (wb_stricmp(p, "DEVICEAUTH") == 0) return exec_any_binary("/usr/sbin/gdrived", "--device-auth");
    /* If caller passed raw --flags without an explicit action flag, add --mount */
    if (p[0] == '-' && !wb_strstr(p, "--mount") && !wb_strstr(p, "--sync") &&
        !wb_strstr(p, "--unmount") && !wb_strstr(p, "--status") &&
        !wb_strstr(p, "--device-auth") && !wb_strstr(p, "--fetch")) {
        char buf[512];
        wb_snprintf(buf, sizeof(buf), "--mount %s", p);
        return exec_any_binary("/usr/sbin/gdrived", buf);
    }
    return exec_any_binary("/usr/sbin/gdrived", p);
}

int cmd_gdriveprefs(const char *args) {
    const char *p = args ? args : "";
    char op[32];
    dl_tok(&p, op, sizeof(op));
    if (!op[0]) {
        if (wb_desktop_is_running()) { wb_app_prefs_gdrive(); return 0; }
        wb_strcpy(op, "SHOW");
    }
    if (wb_stricmp(op, "OPEN") == 0) {
        if (wb_desktop_is_running()) {
            wb_desktop_open_drawer("GDRIVE:");
            return 0;
        }
        return 0;
    }
    if (wb_stricmp(op, "SHOW") == 0 || wb_stricmp(op, "STATUS") == 0) {
        gdrive_ipc_status_t gs;
        gdrive_vfs_get_status(&gs);
        kcon_printf("GDRIVE: %s (label='%s', nodes=%u, pending=%u, auto_sync=%s)\n",
                    gs.mounted ? "MOUNTED" : "DISCONNECTED",
                    gs.label[0] ? gs.label : "GoogleDrive",
                    (unsigned)gs.node_cnt, (unsigned)gs.pending_ops,
                    gs.auto_sync ? "ON" : "OFF");
        return 0;
    }
    if (wb_stricmp(op, "MOUNT") == 0) return cmd_mountgdrive("--mount");
    if (wb_stricmp(op, "SYNC") == 0) return cmd_mountgdrive("--sync");
    if (wb_stricmp(op, "UNMOUNT") == 0) return cmd_mountgdrive("--unmount");
    kcon_puts("Usage: GDrivePrefs [SHOW | STATUS | MOUNT | SYNC | UNMOUNT | OPEN]\n");
    return 10;
}

void wb_app_bp7ide(const char *file) {
    char cmd[320];
    if (file && file[0]) wb_snprintf(cmd, sizeof(cmd), "/usr/bin/bp \"%s\"", file);
    else wb_strcpy(cmd, "/usr/bin/bp");
    wb_desktop_run_command(cmd);
}

int cmd_bp7ide(const char *args) {
    return exec_any_binary("/usr/bin/bp", (args && args[0]) ? args : "");
}

int cmd_bpc(const char *args) {
    return exec_any_binary("/usr/bin/bpc", (args && args[0]) ? args : "");
}

int cmd_tpc(const char *args) {
    return exec_any_binary("/usr/bin/tpc", (args && args[0]) ? args : "");
}

int cmd_fpc(const char *args) {
    return exec_any_binary("/usr/bin/fpc", (args && args[0]) ? args : "");
}

static void wb_launch_aw_app(const char *bin, const char *arg) {
    char cmd[320];
    if (arg && arg[0]) wb_snprintf(cmd, sizeof(cmd), "%s \"%s\"", bin, arg);
    else wb_strcpy(cmd, bin);
    wb_desktop_run_command(cmd);
}

void wb_app_amigawebirc(const char *arg)   { wb_launch_aw_app("/usr/bin/amigawebirc", arg); }
void wb_app_amitelnet(const char *arg)     { wb_launch_aw_app("/usr/bin/amitelnet", arg); }
void wb_app_amigaftp60(const char *arg)    { wb_launch_aw_app("/usr/bin/amigaftp60", arg); }
void wb_app_amijs(const char *arg)         { wb_launch_aw_app("/usr/bin/amijs", arg); }
void wb_app_amiwork(const char *arg)       { wb_launch_aw_app("/usr/bin/amiwork", arg); }
void wb_app_amigamarkdown(const char *f)   { wb_launch_aw_app("/usr/bin/amigamarkdown", f); }
void wb_app_amigajson(const char *f)       { wb_launch_aw_app("/usr/bin/amigajson", f); }
void wb_app_amigapdf(const char *f)        { wb_launch_aw_app("/usr/bin/amigapdf", f); }

int cmd_amigawebirc(const char *args)   { return exec_any_binary("/usr/bin/amigawebirc", (args && args[0]) ? args : ""); }
int cmd_amitelnet(const char *args)     { return exec_any_binary("/usr/bin/amitelnet", (args && args[0]) ? args : ""); }
int cmd_amigaftp60(const char *args)    { return exec_any_binary("/usr/bin/amigaftp60", (args && args[0]) ? args : ""); }
int cmd_amijs(const char *args)         { return exec_any_binary("/usr/bin/amijs", (args && args[0]) ? args : ""); }
int cmd_amiwork(const char *args)       { return exec_any_binary("/usr/bin/amiwork", (args && args[0]) ? args : ""); }
int cmd_amigamarkdown(const char *args) { return exec_any_binary("/usr/bin/amigamarkdown", (args && args[0]) ? args : ""); }
int cmd_amigajson(const char *args)     { return exec_any_binary("/usr/bin/amigajson", (args && args[0]) ? args : ""); }
int cmd_amigapdf(const char *args)      { return exec_any_binary("/usr/bin/amigapdf", (args && args[0]) ? args : ""); }
#else
void wb_app_amigawebirc(const char *arg)   { (void)arg; }
void wb_app_amitelnet(const char *arg)     { (void)arg; }
void wb_app_amigaftp60(const char *arg)    { (void)arg; }
void wb_app_amijs(const char *arg)         { (void)arg; }
void wb_app_amiwork(const char *arg)       { (void)arg; }
void wb_app_amigamarkdown(const char *f)   { (void)f; }
void wb_app_amigajson(const char *f)       { (void)f; }
void wb_app_amigapdf(const char *f)        { (void)f; }
#endif
