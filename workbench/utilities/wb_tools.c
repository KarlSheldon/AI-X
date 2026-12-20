#include "wb_port.h"
#include "k68_kernel.h"
#include "workbench_apps.h"
#include "workbench/workbench.h"
#include "libraries/diskfont.h"
#include "libraries/gadtools.h"
#include "libraries/asl.h"
#include "libraries/printer_pdf.h"
#include "datatypes/datatypes.h"
#include "intuition/intuition.h"

/* Clean-room Workbench 3.1/3.2 Tools:
 *   Calculator, IconEdit, TextEdit/MEmacs, ShowConfig, KeyShow,
 *   FontViewer (live 4-engine showcase: Bitmap/Intellifont/TTF/OTF!),
 *   PrintFiles, CMD, GraphicDump, InitPrinter, PrepCard, Lacer */

/* ==================== Calculator ==================== */
typedef struct calc_st {
    double acc, cur;
    char op;
    BOOL new_num;
    char disp[32];
} calc_st_t;

static void calc_draw(struct Window *w, struct RastPort *rp) {
    calc_st_t *cs = (calc_st_t *)w->UserData;
    gfx_fill_rect_argb(rp, 10, 8, 180, 26, 0xFF0E2A1CU);
    gfx_draw_bevel(rp, 10, 8, 180, 26, TRUE, 0xFFFFFFFFU, 0xFF000000U);
    if (cs) {
        WORD tw = TextLength(rp, cs->disp, (ULONG)wb_strlen(cs->disp));
        gfx_draw_text_argb(rp, 182 - tw, 25, cs->disp, -1, 0xFF77FF99U, 0, FALSE);
    }
}
static void calc_key(calc_st_t *cs, char k) {
    if (k >= '0' && k <= '9') {
        if (cs->new_num || wb_strcmp(cs->disp, "0") == 0) { cs->disp[0] = k; cs->disp[1] = 0; cs->new_num = FALSE; }
        else { size_t l = wb_strlen(cs->disp); if (l < 16) { cs->disp[l] = k; cs->disp[l + 1] = 0; } }
    } else if (k == 'C') {
        cs->acc = 0; cs->cur = 0; cs->op = 0; cs->new_num = TRUE; wb_strcpy(cs->disp, "0");
    } else if (k == '+' || k == '-' || k == '*' || k == '/' || k == '=') {
        long v = k68_strtol(cs->disp, NULL, 10);
        if (cs->op == 0) cs->acc = (double)v;
        else if (cs->op == '+') cs->acc += (double)v;
        else if (cs->op == '-') cs->acc -= (double)v;
        else if (cs->op == '*') cs->acc *= (double)v;
        else if (cs->op == '/' && v != 0) cs->acc /= (double)v;
        wb_snprintf(cs->disp, sizeof(cs->disp), "%ld", (long)cs->acc);
        cs->op = (k == '=') ? 0 : k;
        cs->new_num = TRUE;
    }
}
static const char *const g_calc_lbls[16] = {
    "7","8","9","/", "4","5","6","*", "1","2","3","-", "C","0","=","+"
};
static void calc_ev(struct Window *w, struct IntuiMessage *m) {
    calc_st_t *cs = (calc_st_t *)w->UserData;
    if (!cs) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { CloseWindow(w); wb_free(cs); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (g && g->GadgetID >= 1 && g->GadgetID <= 16) {
            calc_key(cs, g_calc_lbls[g->GadgetID - 1][0]);
            intuition_redraw_window(w);
        }
    } else if (m->Class == IDCMP_VANILLAKEY) {
        calc_key(cs, (char)m->Code);
        intuition_redraw_window(w);
    }
}
static void calc_close(struct Window *w) { calc_st_t *cs = (calc_st_t *)w->UserData; CloseWindow(w); wb_free(cs); }

void wb_app_calculator(void) {
    calc_st_t *cs = (calc_st_t *)wb_zalloc(sizeof(calc_st_t));
    wb_strcpy(cs->disp, "0"); cs->new_num = TRUE;
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    for (int i = 0; i < 16; i++) {
        int r = i / 4, c = i % 4;
        struct NewGadget ng = { (WORD)(14 + c * 46), (WORD)(62 + r * 30), 42, 26, (STRPTR)g_calc_lbls[i], NULL, (UWORD)(i + 1), 0, NULL, NULL };
        g = CreateGadgetA(BUTTON_KIND, g, &ng, NULL);
    }
    struct TagItem wt[] = {
        { WA_Left, 760 }, { WA_Top, 232 }, { WA_Width, 214 }, { WA_Height, 198 },
        { WA_Title, (ULONG)(uintptr_t)"Calculator" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ICONIFY | WFLG_ACTIVATE },
        { WA_Gadgets, (ULONG)(uintptr_t)glist }, { WA_UserData, (ULONG)(uintptr_t)cs }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = calc_draw; w->OnEvent = calc_ev; w->OnClose = calc_close; }
    intuition_redraw_all();
}

/* ==================== FontViewer (Interactive Browser & 4-Engine Showcase) ==================== */
static const struct { const char *label; const char *font; UWORD sz; ULONG col; } g_fv_samples[4] = {
    { "1. Amiga Bitmap (diamond.font Hunk / topaz.font):", "diamond.font",    18,  0xFF0055AAU },
    { "2. Intellifont (CGTimes.otag / CGI2 Bezier):",     "CGTimes.otag",    20,  0xFF883300U },
    { "3. TrueType (DejaVuSans.ttf / SFNT glyf):",       "DejaVuSans.ttf",  20,  0xFF003366U },
    { "4. OpenType CFF (Loma.otf / Type 2 CharStr):",     "Loma.otf",        20,  0xFF226622U },
};

typedef struct fv_state {
    struct TextFont *hdr_tf;
    struct TextFont *samples[4];
    struct TextFont *bold_tf;
    struct AvailFontsHeader *afh;
    int map[96];
    const char *names[96];
    int n_names;
    int sel;
    UWORD sz;
    BOOL bold, italic, under;
    BOOL showcase_mode;
    struct TextFont *cur_tf;
    struct Gadget *glist;
    struct Gadget *g_list;
    struct Gadget *g_list_prev;
} fv_state_t;

static UBYTE fv_style(const fv_state_t *fs) {
    return (UBYTE)((fs->bold ? FSF_BOLD : 0) | (fs->italic ? FSF_ITALIC : 0) | (fs->under ? FSF_UNDERLINED : 0));
}

static void fv_reload_cur(fv_state_t *fs) {
    if (fs->cur_tf) { CloseFont(fs->cur_tf); fs->cur_tf = NULL; }
    if (!fs->afh || fs->sel < 0 || fs->sel >= fs->n_names) return;
    struct TextAttr ta = { fs->afh->afh_Entries[fs->map[fs->sel]].af_Name, fs->sz, fv_style(fs), 0 };
    fs->cur_tf = OpenDiskFont(&ta);
}

static const char *fv_kind_name(UBYTE k) {
    if (k == FONTKIND_INTELLIFONT) return "Intellifont CGI2";
    if (k == FONTKIND_TRUETYPE)    return "TrueType SFNT";
    if (k == FONTKIND_OPENTYPE)    return "OpenType CFF/WOFF";
    if (k == FONTKIND_BDF_PSF)     return "BDF/PSF Bitmap";
    return "Amiga Bitmap";
}

static void fontviewer_draw(struct Window *w, struct RastPort *rp) {
    fv_state_t *fs = (fv_state_t *)w->UserData;
    LONG iw = w->Width - w->BorderLeft - w->BorderRight;
    LONG ih = w->Height - w->BorderTop - w->BorderBottom;
    gfx_fill_rect_argb(rp, 0, 0, iw, ih, 0xFFEEEEEEU);
    gfx_fill_rect_argb(rp, 0, 0, iw, 24, 0xFF2B4C7EU);
    if (fs && fs->hdr_tf) SetFont(rp, fs->hdr_tf);
    gfx_draw_text_argb(rp, 10, 16,
        (fs && fs->showcase_mode) ? "FontViewer - All-Engine Showcase" : "FontViewer - Universal Font Inspector",
        -1, 0xFFFFFFFFU, 0, FALSE);
    if (!fs) return;

    if (fs->showcase_mode) {
        LONG y = 70;
        for (int i = 0; i < 4; i++) {
            gfx_fill_rect_argb(rp, 10, y - 12, iw - 20, 48, (i & 1) ? 0xFFF4F6F9U : 0xFFFAFAF5U);
            gfx_draw_bevel(rp, 10, y - 12, iw - 20, 48, TRUE, 0xFFFFFFFFU, 0xFFCCCCCCU);
            if (fs->hdr_tf) SetFont(rp, fs->hdr_tf);
            gfx_draw_text_argb(rp, 18, y + 1, g_fv_samples[i].label, -1, 0xFF444444U, 0, FALSE);
            if (fs->samples[i]) {
                SetFont(rp, fs->samples[i]);
                gfx_draw_text_argb(rp, 18, y + 27, "Amiga 68060 OS 3.2 - AaBbCc 0123 \xC2\xA3\xC2\xA9 \xC3\xA9\xC3\xBC\xC3\xB1",
                                   -1, g_fv_samples[i].col, 0, FALSE);
            }
            y += 54;
        }
        if (fs->bold_tf) {
            SetFont(rp, fs->bold_tf);
            gfx_draw_text_argb(rp, 18, y + 12, "DejaVuSerif Bold: Kickstart 40.68 / PFS3 / glibc 2.39", -1, 0xFF111111U, 0, FALSE);
        }
        return;
    }

    /* Inspector pane to the right of ListView */
    LONG px = 202, pw = iw - 212;
    if (pw < 120) pw = 120;
    gfx_fill_rect_argb(rp, px, 56, pw, ih - 64, 0xFFFFFFFFU);
    gfx_draw_bevel(rp, px, 56, pw, ih - 64, TRUE, 0xFFFFFFFFU, 0xFF666666U);
    if (fs->cur_tf) {
        BOOL old_clip = rp->HasClip;
        struct Rectangle old_bounds = rp->ClipBounds;
        LONG cx0 = rp->OriginX + px + 2;
        LONG cy0 = rp->OriginY + 58;
        LONG cx1 = rp->OriginX + px + pw - 3;
        LONG cy1 = rp->OriginY + ih - 10;
        if (old_clip) {
            if (old_bounds.MinX > cx0) cx0 = old_bounds.MinX;
            if (old_bounds.MinY > cy0) cy0 = old_bounds.MinY;
            if (old_bounds.MaxX < cx1) cx1 = old_bounds.MaxX;
            if (old_bounds.MaxY < cy1) cy1 = old_bounds.MaxY;
        }
        if (cx1 >= cx0 && cy1 >= cy0) {
            rp->HasClip = TRUE;
            rp->ClipBounds.MinX = (WORD)cx0;
            rp->ClipBounds.MinY = (WORD)cy0;
            rp->ClipBounds.MaxX = (WORD)cx1;
            rp->ClipBounds.MaxY = (WORD)cy1;

            struct TextFont *tf = fs->cur_tf;
            if (fs->hdr_tf) SetFont(rp, fs->hdr_tf);
            char meta[160];
            wb_snprintf(meta, sizeof(meta), "Family: %s  (%s)",
                        tf->tf_FamilyName[0] ? tf->tf_FamilyName : tf->tf_FontName, fv_kind_name(tf->tf_FontKind));
            gfx_draw_text_argb(rp, px + 8, 72, meta, -1, 0xFF003388U, 0, FALSE);
            wb_snprintf(meta, sizeof(meta), "%upx X:%u BL:%u Glyphs:%u UPEM:%u %s",
                        (unsigned)tf->tf_YSize, (unsigned)tf->tf_XSize, (unsigned)tf->tf_Baseline,
                        (unsigned)tf->tf_NumGlyphs, (unsigned)tf->tf_Upem,
                        (tf->tf_Flags & FPF_PROPORTIONAL) ? "Prop" : "Mono");
            gfx_draw_text_argb(rp, px + 8, 86, meta, -1, 0xFF333333U, 0, FALSE);

            SetFont(rp, tf);
            SetSoftStyle(rp, fv_style(fs), FSF_BOLD | FSF_ITALIC | FSF_UNDERLINED);
            LONG sy = 98 + (LONG)tf->tf_Baseline;
            gfx_draw_text_argb(rp, px + 8, sy, "The quick brown fox jumps", -1, 0xFF000000U, 0, FALSE);
            sy += (LONG)tf->tf_YSize + 4;
            gfx_draw_text_argb(rp, px + 8, sy, "AV To 0123456789 \xC2\xA3\xC2\xA9\xC2\xAE \xC3\xA9\xC3\xBC\xC3\xB1", -1, 0xFF113366U, 0, FALSE);
            SetSoftStyle(rp, 0, FSF_BOLD | FSF_ITALIC | FSF_UNDERLINED);

            /* Compact ISO-8859-1 character map grid */
            if (fs->hdr_tf) SetFont(rp, fs->hdr_tf);
            LONG cy = sy + 18;
            if (cy + 80 < ih - 12) {
                gfx_draw_text_argb(rp, px + 8, cy, "ISO-8859-1 Map (0x20..0x7E, 0xA0..0xFF):", -1, 0xFF666666U, 0, FALSE);
                cy += 14;
                SetFont(rp, fs->hdr_tf);
                char row[72];
                for (int r = 0; r < 6 && cy + r * 12 < ih - 16; r++) {
                    int base = (r < 3) ? (0x20 + r * 32) : (0xA0 + (r - 3) * 32);
                    int k = 0;
                    for (int c = 0; c < 32; c++) {
                        int cp = base + c;
                        if (cp == 0x7F) row[k++] = ' ';
                        else if (cp < 0x80) row[k++] = (char)cp;
                        else {
                            row[k++] = (char)(0xC0 | ((cp >> 6) & 0x03));
                            row[k++] = (char)(0x80 | (cp & 0x3F));
                        }
                    }
                    row[k] = 0;
                    gfx_draw_text_argb(rp, px + 8, cy + r * 12, row, k, 0xFF222222U, 0, FALSE);
                }
            }
        }
        rp->HasClip = old_clip;
        rp->ClipBounds = old_bounds;
    }
}

static void fontviewer_event(struct Window *w, struct IntuiMessage *m) {
    fv_state_t *fs = (fv_state_t *)w->UserData;
    if (!fs) return;
    if (m->Class == IDCMP_CLOSEWINDOW) {
        if (w->OnClose) w->OnClose(w);
        return;
    }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        if (g->GadgetID == 1) { fs->sel = (int)g->gt_Value; fv_reload_cur(fs); intuition_redraw_window(w); }
        else if (g->GadgetID == 2) { fs->sz = (UWORD)g->gt_Value; fv_reload_cur(fs); intuition_redraw_window(w); }
        else if (g->GadgetID == 3) { fs->bold = (BOOL)g->gt_Value; fv_reload_cur(fs); intuition_redraw_window(w); }
        else if (g->GadgetID == 4) { fs->italic = (BOOL)g->gt_Value; fv_reload_cur(fs); intuition_redraw_window(w); }
        else if (g->GadgetID == 5) { fs->under = (BOOL)g->gt_Value; fv_reload_cur(fs); intuition_redraw_window(w); }
        else if (g->GadgetID == 6) {
            fs->showcase_mode = !fs->showcase_mode;
            if (fs->g_list_prev) fs->g_list_prev->NextGadget = fs->showcase_mode ? NULL : fs->g_list;
            intuition_redraw_window(w);
        }
    }
}

static void fontviewer_close(struct Window *w) {
    fv_state_t *fs = (fv_state_t *)w->UserData;
    struct Gadget *gl = fs ? fs->glist : NULL;
    if (fs && fs->g_list_prev) fs->g_list_prev->NextGadget = fs->g_list;
    w->UserData = NULL;
    CloseWindow(w);
    if (gl) FreeGadgets(gl);
    if (fs) {
        if (fs->hdr_tf) CloseFont(fs->hdr_tf);
        if (fs->cur_tf) CloseFont(fs->cur_tf);
        for (int i = 0; i < 4; i++) if (fs->samples[i]) CloseFont(fs->samples[i]);
        if (fs->bold_tf) CloseFont(fs->bold_tf);
        if (fs->afh) wb_free(fs->afh);
        wb_free(fs);
    }
}

void wb_app_fontviewer(void) {
    fv_state_t *fs = (fv_state_t *)wb_zalloc(sizeof(fv_state_t));
    if (!fs) return;
    fs->hdr_tf = font_builtin_topaz(8);
    fs->sz = 18;
    for (int i = 0; i < 4; i++) {
        struct TextAttr ta = { (STRPTR)g_fv_samples[i].font, g_fv_samples[i].sz, 0, 0 };
        fs->samples[i] = OpenDiskFont(&ta);
    }
    struct TextAttr bta = { (STRPTR)"DejaVuSerif.ttf", 16, FSF_BOLD, 0 };
    fs->bold_tf = OpenDiskFont(&bta);

    LONG cap = (LONG)(sizeof(struct AvailFontsHeader) + 96 * sizeof(struct AvailFonts));
    fs->afh = (struct AvailFontsHeader *)wb_zalloc((size_t)cap);
    if (fs->afh) {
        LONG def = AvailFonts(fs->afh, cap, AFF_DISK | AFF_MEMORY);
        if (def > 0) {
            LONG ncap = cap + def + (LONG)sizeof(struct AvailFonts);
            struct AvailFontsHeader *big = (struct AvailFontsHeader *)wb_zalloc((size_t)ncap);
            if (big) { wb_free(fs->afh); fs->afh = big; (void)AvailFonts(fs->afh, ncap, AFF_DISK | AFF_MEMORY); }
        }
        int nf = (int)fs->afh->afh_NumEntries;
        fs->n_names = 0;
        for (int i = 0; i < nf && fs->n_names < 95; i++) {
            const char *nm = fs->afh->afh_Entries[i].af_Name;
            BOOL dup = FALSE;
            for (int j = 0; j < fs->n_names; j++) {
                if (wb_stricmp(fs->names[j], nm) == 0) { dup = TRUE; break; }
            }
            if (dup) continue;
            int ins = fs->n_names;
            while (ins > 0 && wb_stricmp(fs->names[ins - 1], nm) > 0) {
                fs->names[ins] = fs->names[ins - 1];
                fs->map[ins] = fs->map[ins - 1];
                ins--;
            }
            fs->names[ins] = nm;
            fs->map[ins] = i;
            fs->n_names++;
        }
        fs->names[fs->n_names] = NULL;
    }
    fv_reload_cur(fs);

    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget ngm = { 10, 48, 128, 22, (STRPTR)"Showcase/Inspect", NULL, 6, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &ngm, NULL);
    struct NewGadget ngs = { 210, 50, 120, 18, (STRPTR)"Size", NULL, 2, 0, NULL, NULL };
    struct TagItem st[] = { { GTSL_Min, 8 }, { GTSL_Max, 48 }, { GTSL_Level, fs->sz }, { TAG_DONE, 0 } };
    g = CreateGadgetA(SLIDER_KIND, g, &ngs, st);
    struct NewGadget ngb = { 344, 50, 18, 18, (STRPTR)"Bold", NULL, 3, 0, NULL, NULL };
    g = CreateGadgetA(CHECKBOX_KIND, g, &ngb, NULL);
    struct NewGadget ngi = { 408, 50, 18, 18, (STRPTR)"Ital", NULL, 4, 0, NULL, NULL };
    g = CreateGadgetA(CHECKBOX_KIND, g, &ngi, NULL);
    struct NewGadget ngu = { 470, 50, 18, 18, (STRPTR)"Under", NULL, 5, 0, NULL, NULL };
    g = fs->g_list_prev = CreateGadgetA(CHECKBOX_KIND, g, &ngu, NULL);
    struct NewGadget ngl = { 10, 76, 188, 240, NULL, NULL, 1, 0, NULL, NULL };
    struct TagItem lt[] = { { GTLV_Labels, (ULONG)(uintptr_t)fs->names }, { GTLV_Selected, 0 }, { TAG_DONE, 0 } };
    fs->g_list = CreateGadgetA(LISTVIEW_KIND, g, &ngl, lt);
    fs->glist = glist;

    struct TagItem wt[] = {
        { WA_Left, 76 }, { WA_Top, 130 }, { WA_Width, 592 }, { WA_Height, 360 },
        { WA_Title, (ULONG)(uintptr_t)"FontViewer - Bitmap / Hunk / Intellifont / TTF / OTF / WOFF" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_HASZOOM | WFLG_ICONIFY | WFLG_SIZEGADGET | WFLG_ACTIVATE },
        { WA_Gadgets, (ULONG)(uintptr_t)glist }, { WA_UserData, (ULONG)(uintptr_t)fs },
        { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) {
        w->OnRedraw = fontviewer_draw;
        w->OnEvent = fontviewer_event;
        w->OnClose = fontviewer_close;
    } else {
        FreeGadgets(glist);
        if (fs->hdr_tf) CloseFont(fs->hdr_tf);
        if (fs->cur_tf) CloseFont(fs->cur_tf);
        for (int i = 0; i < 4; i++) if (fs->samples[i]) CloseFont(fs->samples[i]);
        if (fs->bold_tf) CloseFont(fs->bold_tf);
        if (fs->afh) wb_free(fs->afh);
        wb_free(fs);
    }
    intuition_redraw_all();
}

/* ==================== ShowConfig ==================== */
static void showcfg_draw(struct Window *w, struct RastPort *rp) {
    LONG iw = w->Width - w->BorderLeft - w->BorderRight;
    LONG ih = w->Height - w->BorderTop - w->BorderBottom;
    gfx_fill_rect_argb(rp, 0, 0, iw, ih, 0xFFEEEEEEU);
    char lines[10][96];
    wb_snprintf(lines[0], 96, "PROCESSOR:  MC68060 + 68060FPU + 68060MMU (PCR=68060)");
    wb_snprintf(lines[1], 96, "CUSTOM:     RTG GOP 1024x768 ARGB32 Compositor");
    wb_snprintf(lines[2], 96, "KICKSTART:  v40.68 Clean-Room (Dual ROM 512K + 512K Ext)");
    wb_snprintf(lines[3], 96, "WORKBENCH:  v47.10 (OS 3.1/3.2 Intuition/BOOPSI/GlowIcons)");
    wb_snprintf(lines[4], 96, "EXEC POOL:  %u KiB free / %u KiB total", (unsigned)(exec_avail_mem(MEMF_ANY)/1024), (unsigned)(exec_avail_mem(MEMF_TOTAL)/1024));
    wb_snprintf(lines[5], 96, "POSIX RAM:  %u MiB free / %u MiB total", (unsigned)((mmu68_free_frames()*4096U)/(1024*1024)), (unsigned)((mmu68_total_frames()*4096U)/(1024*1024)));
    wb_snprintf(lines[6], 96, "DISKS:      %d block dev(s), %d mounted volume(s)", k68_blk_count(), vfs_mount_count());
    wb_snprintf(lines[7], 96, "FONTS:      Amiga Bitmap, Intellifont, TrueType, OpenType");
    wb_snprintf(lines[8], 96, "TOOLCHAIN:  glibc 2.39 + GCC 13.3.0 + Bash 5.2 + Make 4.4");
    wb_snprintf(lines[9], 96, "PLUGINS:    %d AMPL plugin(s) | ARexx REXX port online", plugins_count());
    LONG y = 22;
    for (int i = 0; i < 10; i++) {
        gfx_draw_text_argb(rp, 12, y, lines[i], -1, i < 4 ? 0xFF003388U : 0xFF000000U, 0, FALSE);
        y += 17;
    }
}
void wb_app_showconfig(void) {
    struct TagItem wt[] = {
        { WA_Left, 180 }, { WA_Top, 140 }, { WA_Width, 480 }, { WA_Height, 224 },
        { WA_Title, (ULONG)(uintptr_t)"ShowConfig" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ICONIFY | WFLG_SIZEGADGET | WFLG_ACTIVATE },
        { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) w->OnRedraw = showcfg_draw;
    intuition_redraw_all();
}

/* ==================== TextEdit / MEmacs ==================== */
typedef struct ed_st {
    char text[2048];
    int  len;
    char path[160];
} ed_st_t;
static void ed_draw(struct Window *w, struct RastPort *rp) {
    ed_st_t *es = (ed_st_t *)w->UserData;
    LONG iw = w->Width - w->BorderLeft - w->BorderRight;
    LONG ih = w->Height - w->BorderTop - w->BorderBottom;
    gfx_fill_rect_argb(rp, 0, 0, iw, ih, 0xFFFFFFFAU);
    if (!es) return;
    LONG py = 14;
    const char *p = es->text;
    while (*p && py < ih) {
        const char *nl = wb_strchr(p, '\n');
        int l = nl ? (int)(nl - p) : (int)wb_strlen(p);
        gfx_draw_text_argb(rp, 6, py, p, l, 0xFF101010U, 0, FALSE);
        py += 14;
        if (!nl) break;
        p = nl + 1;
    }
}
static void ed_ev(struct Window *w, struct IntuiMessage *m) {
    ed_st_t *es = (ed_st_t *)w->UserData;
    if (!es) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { CloseWindow(w); wb_free(es); return; }
    if (m->Class == IDCMP_VANILLAKEY) {
        char c = (char)m->Code;
        if (c == '\b' || c == 127) { if (es->len > 0) es->text[--es->len] = 0; }
        else if ((c == '\n' || c == '\r' || (c >= 32 && c < 127)) && es->len < 2046) {
            es->text[es->len++] = (c == '\r') ? '\n' : c; es->text[es->len] = 0;
        }
        intuition_redraw_window(w);
    }
}
static void ed_close(struct Window *w) { ed_st_t *es = (ed_st_t *)w->UserData; CloseWindow(w); wb_free(es); }

void wb_app_textedit(const char *path) {
    ed_st_t *es = (ed_st_t *)wb_zalloc(sizeof(ed_st_t));
    wb_strncpy(es->path, path && path[0] ? path : "SYS:Samples/readme.txt", 159);
    UBYTE *buf = NULL; ULONG bl = 0;
    if (wb_file_read_all(es->path, &buf, &bl) == 0) {
        if (bl > 2000) bl = 2000;
        wb_memcpy(es->text, buf, bl); es->text[bl] = 0; es->len = (int)bl;
        wb_free(buf);
    }
    char ttl[180]; wb_snprintf(ttl, sizeof(ttl), "TextEdit - %s", es->path);
    struct TagItem wt[] = {
        { WA_Left, 160 }, { WA_Top, 100 }, { WA_Width, 460 }, { WA_Height, 260 },
        { WA_Title, (ULONG)(uintptr_t)ttl },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_HASZOOM | WFLG_ICONIFY | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_ACTIVATE },
        { WA_UserData, (ULONG)(uintptr_t)es }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = ed_draw; w->OnEvent = ed_ev; w->OnClose = ed_close; }
    intuition_redraw_all();
}

/* ==================== IconEdit ==================== */
typedef struct ie_st { ULONG grid[16 * 16]; ULONG color; } ie_st_t;
static void ie_draw(struct Window *w, struct RastPort *rp) {
    ie_st_t *ie = (ie_st_t *)w->UserData;
    gfx_fill_rect_argb(rp, 0, 0, w->Width, w->Height, 0xFFAAAAAAU);
    if (!ie) return;
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            gfx_fill_rect_argb(rp, 12 + x * 12, 12 + y * 12, 11, 11, ie->grid[y * 16 + x]);
        }
    }
    gfx_draw_bevel(rp, 10, 10, 196, 196, TRUE, 0xFFFFFFFFU, 0xFF000000U);
    gfx_draw_text_argb(rp, 220, 26, "Click grid to paint!", -1, 0xFF000000U, 0, FALSE);
}
static void ie_ev(struct Window *w, struct IntuiMessage *m) {
    ie_st_t *ie = (ie_st_t *)w->UserData;
    if (!ie) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { CloseWindow(w); wb_free(ie); return; }
    if (m->Class == IDCMP_MOUSEBUTTONS && (m->Code & 0x7FFFU) == SELECTDOWN) {
        int gx = (m->MouseX - w->BorderLeft - 12) / 12;
        int gy = (m->MouseY - w->BorderTop - 12) / 12;
        if (gx >= 0 && gx < 16 && gy >= 0 && gy < 16) {
            ie->grid[gy * 16 + gx] = ie->color;
            intuition_redraw_window(w);
        }
    }
}
static void ie_close(struct Window *w) { ie_st_t *ie = (ie_st_t *)w->UserData; CloseWindow(w); wb_free(ie); }
void wb_app_iconedit(const char *path) {
    (void)path;
    ie_st_t *ie = (ie_st_t *)wb_zalloc(sizeof(ie_st_t));
    for (int i = 0; i < 256; i++) ie->grid[i] = 0xFFCCCCCCU;
    ie->color = 0xFF2E69B5U;
    struct TagItem wt[] = {
        { WA_Left, 240 }, { WA_Top, 130 }, { WA_Width, 380 }, { WA_Height, 244 },
        { WA_Title, (ULONG)(uintptr_t)"IconEdit" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ICONIFY | WFLG_ACTIVATE },
        { WA_UserData, (ULONG)(uintptr_t)ie }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = ie_draw; w->OnEvent = ie_ev; w->OnClose = ie_close; }
    intuition_redraw_all();
}

/* ==================== KeyShow ==================== */
static void keyshow_draw(struct Window *w, struct RastPort *rp) {
    gfx_fill_rect_argb(rp, 0, 0, w->Width, w->Height, 0xFFAAAAAAU);
    static const char *rows[3] = { "1234567890-=", "QWERTYUIOP[]", "ASDFGHJKL;'" };
    for (int r = 0; r < 3; r++) {
        for (int c = 0; rows[r][c]; c++) {
            LONG kx = 14 + r * 12 + c * 30, ky = 16 + r * 28;
            gfx_fill_rect_argb(rp, kx, ky, 26, 24, 0xFFDDDDDDU);
            gfx_draw_bevel(rp, kx, ky, 26, 24, FALSE, 0xFFFFFFFFU, 0xFF000000U);
            gfx_draw_text_argb(rp, kx + 9, ky + 16, &rows[r][c], 1, 0xFF000000U, 0, FALSE);
        }
    }
    gfx_draw_text_argb(rp, 14, 118, "Active KeyMap: usa1 (USB HID -> Amiga Rawkey)", -1, 0xFF003388U, 0, FALSE);
}
void wb_app_keyshow(void) {
    struct TagItem wt[] = {
        { WA_Left, 220 }, { WA_Top, 200 }, { WA_Width, 430 }, { WA_Height, 160 },
        { WA_Title, (ULONG)(uintptr_t)"KeyShow" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ICONIFY | WFLG_ACTIVATE },
        { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) w->OnRedraw = keyshow_draw;
    intuition_redraw_all();
}

static void info_tool_req(const char *ttl, const char *msg) {
    struct EasyStruct es = { sizeof(es), 0, (STRPTR)ttl, (STRPTR)msg, (STRPTR)"OK" };
    EasyRequestArgs(NULL, &es, NULL, NULL);
}
static const char *prn_basename(const char *path) {
    if (!path) return "";
    const char *b = path;
    for (const char *p = path; *p; p++) {
        if (*p == '/' || *p == ':' || *p == '\\') b = p + 1;
    }
    return b[0] ? b : path;
}

static void prn_ensure_dir(const char *path) {
#ifdef PFS3_FREESTANDING
    char dir[160];
    int last = -1;
    for (int i = 0; path[i] && i < 158; i++) {
        dir[i] = path[i];
        if (path[i] == '/') last = i;
    }
    if (last > 0) {
        dir[last] = '\0';
        vfs_mkdir(dir);
    }
#else
    (void)path;
#endif
}

static const char *const g_prev_colors[4] = { "Colour (Auto)", "Mono Gray", "Mono 1-bit", NULL };
static const char *const g_prev_orients[3] = { "Portrait", "Landscape", NULL };

typedef struct prnprev_st {
    char             pdf_path[160];
    char             src_path[160];
    char             title_buf[192];
    char             err_msg[96];
    ULONG           *src_argb;
    uint32_t         src_w, src_h;
    ULONG           *prev_argb;
    uint32_t         prev_w, prev_h;
    char            *prev_text;
    uint32_t         prev_text_len;
    prn_pdf_result_t info;
    k68_prn_prefs_t  prefs;
    BOOL             has_pdf;
    struct Gadget   *g_col;
    struct Gadget   *g_ori;
} prnprev_st_t;

static struct Window *g_prnprev_win = NULL;

static void prnprev_free_media(prnprev_st_t *ps) {
    if (!ps) return;
    if (ps->prev_argb) { wb_free(ps->prev_argb); ps->prev_argb = NULL; }
    if (ps->prev_text) { wb_free(ps->prev_text); ps->prev_text = NULL; }
    ps->prev_w = ps->prev_h = 0;
    ps->prev_text_len = 0;
}

static void prnprev_free_all(prnprev_st_t *ps) {
    if (!ps) return;
    prnprev_free_media(ps);
    if (ps->src_argb) { wb_free(ps->src_argb); ps->src_argb = NULL; }
    wb_free(ps);
}

static void prnprev_load_pdf(prnprev_st_t *ps) {
    prnprev_free_media(ps);
    wb_memset(&ps->info, 0, sizeof(ps->info));
    ps->has_pdf = FALSE;
    ps->err_msg[0] = '\0';

    if (!ps->pdf_path[0]) {
        wb_strcpy(ps->err_msg, "No PDF print job available yet. Print a file or run Test Page.");
        return;
    }
    UBYTE *buf = NULL;
    ULONG blen = 0;
    if (wb_file_read_all(ps->pdf_path, &buf, &blen) != 0 || !buf || blen == 0) {
        if (buf) wb_free(buf);
        wb_snprintf(ps->err_msg, sizeof(ps->err_msg), "Could not read PDF: %s", prn_basename(ps->pdf_path));
        return;
    }
    int rc = prn_pdf_decode_preview(buf, blen, &ps->info,
                                    &ps->prev_argb, &ps->prev_w, &ps->prev_h,
                                    &ps->prev_text, &ps->prev_text_len);
    wb_free(buf);
    if (rc != 0) {
        wb_snprintf(ps->err_msg, sizeof(ps->err_msg), "Invalid or unsupported PDF file: %s", prn_basename(ps->pdf_path));
        return;
    }
    ps->has_pdf = TRUE;
}

static void prnprev_rerender(prnprev_st_t *ps, struct Window *w) {
    char used[160] = "", msg[256] = "";
    int rc = -1;
    if (ps->src_path[0]) {
        rc = prn_write_job_ex(ps->src_path, NULL, 0, ps->pdf_path, &ps->prefs,
                              used, sizeof(used), NULL, msg, sizeof(msg));
    } else if (ps->src_argb && ps->src_w && ps->src_h) {
        rc = prn_graphic_dump_ex((const uint32_t *)ps->src_argb, ps->src_w, ps->src_h,
                                 ps->pdf_path, &ps->prefs,
                                 used, sizeof(used), NULL, msg, sizeof(msg));
    } else if (ps->prev_argb && ps->prev_w && ps->prev_h) {
        size_t bytes = (size_t)ps->prev_w * (size_t)ps->prev_h * sizeof(ULONG);
        ULONG *copy = (ULONG *)wb_malloc(bytes);
        if (copy) {
            wb_memcpy(copy, ps->prev_argb, bytes);
            ps->src_argb = copy;
            ps->src_w = ps->prev_w;
            ps->src_h = ps->prev_h;
            rc = prn_graphic_dump_ex((const uint32_t *)ps->src_argb, ps->src_w, ps->src_h,
                                     ps->pdf_path, &ps->prefs,
                                     used, sizeof(used), NULL, msg, sizeof(msg));
        }
    } else if (ps->prev_text && ps->prev_text_len) {
        prn_pdf_opts_t po;
        wb_memset(&po, 0, sizeof(po));
        po.paper_size = ps->prefs.paper_size;
        po.orientation = ps->prefs.orientation;
        po.quality = ps->prefs.quality;
        po.color_mode = ps->prefs.color_mode;
        po.dither_mode = ps->prefs.dither_mode;
        po.margin_pt = ps->prefs.margin_pt;
        po.copies = ps->prefs.copies;
        po.title = ps->info.title[0] ? ps->info.title : prn_basename(ps->pdf_path);
        uint8_t *pdf = NULL; uint32_t plen = 0;
        if (prn_pdf_build_text(ps->prev_text, ps->prev_text_len, &po, &pdf, &plen, NULL) == 0 && pdf) {
            prn_ensure_dir(ps->pdf_path);
            rc = wb_file_write_all(ps->pdf_path, pdf, plen);
            wb_free(pdf);
            wb_strncpy(used, ps->pdf_path, sizeof(used) - 1);
            wb_snprintf(msg, sizeof(msg), "Re-rendered text PDF: %s", ps->pdf_path);
        }
    }
    if (rc == 0) {
        if (used[0]) wb_strncpy(ps->pdf_path, used, sizeof(ps->pdf_path) - 1);
        prnprev_load_pdf(ps);
        if (msg[0]) wb_desktop_set_status(msg);
    } else if (msg[0]) {
        wb_strncpy(ps->err_msg, msg, sizeof(ps->err_msg) - 1);
    }
    intuition_redraw_window(w);
}

static void prnprev_draw(struct Window *w, struct RastPort *rp) {
    prnprev_st_t *ps = (prnprev_st_t *)w->UserData;
    LONG iw = w->Width - w->BorderLeft - w->BorderRight;
    LONG ih = w->Height - w->BorderTop - w->BorderBottom;
    if (iw < 100 || ih < 80) return;

    /* Toolbar backing band */
    gfx_fill_rect_argb(rp, 0, 0, iw, 34, 0xFFBBBBBCU);
    gfx_draw_line_argb(rp, 0, 33, iw - 1, 33, 0xFF666666U);

    /* Dark desk canvas */
    LONG cy = 34;
    LONG ch = ih - 34 - 22;
    if (ch < 20) ch = 20;
    gfx_fill_rect_argb(rp, 0, cy, iw, ch, 0xFF5A626AU);

    /* Aspect-accurate paper sheet centered on desk */
    LONG pw = (ps && ps->info.page_w_pt) ? (LONG)ps->info.page_w_pt : (ps && ps->prefs.orientation ? 842 : 595);
    LONG ph = (ps && ps->info.page_h_pt) ? (LONG)ps->info.page_h_pt : (ps && ps->prefs.orientation ? 595 : 842);
    LONG avail_w = iw - 32;
    LONG avail_h = ch - 24;
    if (avail_w < 40) avail_w = 40;
    if (avail_h < 40) avail_h = 40;
    LONG sw = avail_w;
    LONG sh = (sw * ph) / pw;
    if (sh > avail_h) {
        sh = avail_h;
        sw = (sh * pw) / ph;
    }
    if (sw < 20) sw = 20;
    if (sh < 20) sh = 20;
    LONG sx = (iw - sw) / 2;
    LONG sy = cy + (ch - sh) / 2;

    /* Drop shadow + paper */
    gfx_fill_rect_argb(rp, sx + 4, sy + 4, sw, sh, 0xFF343A40U);
    gfx_fill_rect_argb(rp, sx, sy, sw, sh, 0xFFFFFFFFU);
    gfx_draw_bevel(rp, sx, sy, sw, sh, FALSE, 0xFF222222U, 0xFF222222U);

    if (ps && ps->has_pdf) {
        LONG mpt = ps->prefs.margin_pt ? (LONG)ps->prefs.margin_pt : 36;
        LONG mp = (mpt * sw) / pw;
        if (mp < 4) mp = 4;
        LONG bx = sx + mp, by = sy + mp;
        LONG bw = sw - mp * 2, bh = sh - mp * 2;
        if (bw < 10) bw = 10;
        if (bh < 10) bh = 10;

        if (ps->prev_argb && ps->prev_w && ps->prev_h) {
            LONG dw = bw;
            LONG dh = (dw * (LONG)ps->prev_h) / (LONG)ps->prev_w;
            if (dh > bh) {
                dh = bh;
                dw = (dh * (LONG)ps->prev_w) / (LONG)ps->prev_h;
            }
            if (dw < 4) dw = 4;
            if (dh < 4) dh = 4;
            LONG dx = bx + (bw - dw) / 2;
            LONG dy = by + (bh - dh) / 2;
            gfx_blit_argb_scaled(rp, dx, dy, dw, dh, ps->prev_argb, (LONG)ps->prev_w, (LONG)ps->prev_h);
        } else if (ps->prev_text) {
            ULONG banner_col = ps->info.is_mono ? 0xFF333333U : 0xFF2B4C7EU;
            gfx_fill_rect_argb(rp, bx, by, bw, 16, banner_col);
            const char *hdr = ps->info.title[0] ? ps->info.title : "AmigaOS68k Text Document";
            gfx_draw_text_argb(rp, bx + 4, by + 12, hdr, -1, 0xFFFFFFFFU, 0, FALSE);
            LONG ty = by + 28;
            const char *p = ps->prev_text;
            int max_chars = (int)((bw - 4) / 8);
            if (max_chars < 10) max_chars = 10;
            while (*p && ty < by + bh - 12) {
                const char *nl = wb_strchr(p, '\n');
                int l = nl ? (int)(nl - p) : (int)wb_strlen(p);
                int show = l > max_chars ? max_chars : l;
                if (show > 0) gfx_draw_text_argb(rp, bx + 2, ty, p, show, 0xFF181818U, 0, FALSE);
                ty += 11;
                if (!nl) break;
                p = nl + 1;
            }
            gfx_draw_line_argb(rp, bx, by + bh - 10, bx + bw - 1, by + bh - 10, 0xFFAAAAAAU);
            gfx_draw_text_argb(rp, bx + 2, by + bh - 1, "Page 1", -1, 0xFF666666U, 0, FALSE);
        }
    } else if (ps) {
        const char *em = ps->err_msg[0] ? ps->err_msg : "No PDF print job loaded.";
        gfx_draw_text_argb(rp, sx + 12, sy + sh / 2, em, (int)((sw - 20) / 8), 0xFFAA2222U, 0, FALSE);
    }

    /* Bottom status bar */
    gfx_fill_rect_argb(rp, 0, ih - 22, iw, 22, 0xFF2B4C7EU);
    char sb[192];
    if (ps && ps->has_pdf) {
        wb_snprintf(sb, sizeof(sb), "PDF 1.4 | %s | %s | %ux%upt | %u B | %u pg",
                    prn_basename(ps->pdf_path),
                    prn_pdf_color_label(ps->info.is_mono, ps->info.bpc),
                    (unsigned)ps->info.page_w_pt, (unsigned)ps->info.page_h_pt,
                    (unsigned)ps->info.pdf_bytes, (unsigned)(ps->info.pages ? ps->info.pages : 1));
    } else {
        wb_snprintf(sb, sizeof(sb), "PDF Print Preview | No active job");
    }
    gfx_draw_text_argb(rp, 8, ih - 7, sb, -1, 0xFFFFFFFFU, 0, FALSE);
}

static void prnprev_close(struct Window *w) {
    prnprev_st_t *ps = (prnprev_st_t *)w->UserData;
    if (w == g_prnprev_win) g_prnprev_win = NULL;
    CloseWindow(w);
    prnprev_free_all(ps);
}

static void prnprev_ev(struct Window *w, struct IntuiMessage *m) {
    prnprev_st_t *ps = (prnprev_st_t *)w->UserData;
    if (!ps) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { prnprev_close(w); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        switch (g->GadgetID) {
            case 1: /* Color cycle */
                ps->prefs.color_mode = (uint8_t)(g->gt_Value % 3U);
                prnprev_rerender(ps, w);
                break;
            case 2: /* Orient cycle */
                ps->prefs.orientation = (uint8_t)(g->gt_Value & 1U);
                prnprev_rerender(ps, w);
                break;
            case 3: /* Prefs... */
                wb_app_prefs_printer();
                break;
            case 4: { /* Save As... */
                if (!ps->has_pdf) {
                    info_tool_req("Print Preview", "No PDF file loaded to save.");
                    break;
                }
                struct TagItem tags[] = {
                    { ASLFR_TitleText, (ULONG)(uintptr_t)"Save PDF As" },
                    { ASLFR_InitialDrawer, (ULONG)(uintptr_t)"/tmp/PrintSpool" },
                    { ASLFR_InitialFile, (ULONG)(uintptr_t)prn_basename(ps->pdf_path) },
                    { ASLFR_DoSaveMode, 1 },
                    { TAG_DONE, 0 }
                };
                struct FileRequester *fr = (struct FileRequester *)AllocAslRequest(ASL_FileRequest, tags);
                if (fr) {
                    if (AslRequest(fr, NULL) && fr->fr_File[0]) {
                        char dst[160];
                        if (fr->fr_Drawer[0]) wb_snprintf(dst, sizeof(dst), "%s/%s", fr->fr_Drawer, fr->fr_File);
                        else wb_strncpy(dst, fr->fr_File, sizeof(dst) - 1);
                        dst[sizeof(dst) - 1] = '\0';
                        UBYTE *buf = NULL; ULONG blen = 0;
                        if (wb_file_read_all(ps->pdf_path, &buf, &blen) == 0 && buf) {
                            prn_ensure_dir(dst);
                            if (wb_file_write_all(dst, buf, blen) == 0) {
                                wb_strncpy(ps->pdf_path, dst, sizeof(ps->pdf_path) - 1);
                                wb_snprintf(ps->title_buf, sizeof(ps->title_buf), "PDF Print Preview - %s", prn_basename(ps->pdf_path));
                                w->Title = ps->title_buf;
                                prnprev_load_pdf(ps);
                                char sm[200];
                                wb_snprintf(sm, sizeof(sm), "Saved PDF copy to %s (%u bytes)", dst, (unsigned)blen);
                                wb_desktop_set_status(sm);
                                intuition_redraw_all();
                            } else {
                                info_tool_req("Save PDF As", "Failed to write target PDF file.");
                            }
                            wb_free(buf);
                        }
                    }
                    FreeAslRequest(fr);
                }
                break;
            }
            case 5: /* Close */
                prnprev_close(w);
                return;
            default: break;
        }
    }
}

void wb_app_print_preview(const char *pdf_path, const char *src_path,
                          const ULONG *src_argb, ULONG src_w, ULONG src_h) {
    if (g_prnprev_win) {
        prnprev_close(g_prnprev_win);
    }
    prnprev_st_t *ps = (prnprev_st_t *)wb_zalloc(sizeof(prnprev_st_t));
    if (!ps) return;
    prn_get_prefs(&ps->prefs);

    if (pdf_path && pdf_path[0]) {
        wb_strncpy(ps->pdf_path, pdf_path, sizeof(ps->pdf_path) - 1);
    } else {
        prn_get_last_job(ps->pdf_path, sizeof(ps->pdf_path), NULL);
    }
    if (src_path && src_path[0]) {
        wb_strncpy(ps->src_path, src_path, sizeof(ps->src_path) - 1);
    }
    if (src_argb && src_w > 0 && src_h > 0 && src_w <= 4096 && src_h <= 4096) {
        size_t bytes = (size_t)src_w * (size_t)src_h * sizeof(ULONG);
        ps->src_argb = (ULONG *)wb_malloc(bytes);
        if (ps->src_argb) {
            wb_memcpy(ps->src_argb, src_argb, bytes);
            ps->src_w = (uint32_t)src_w;
            ps->src_h = (uint32_t)src_h;
        }
    }
    prnprev_load_pdf(ps);
    if (ps->has_pdf) {
        if (ps->info.is_mono) ps->prefs.color_mode = (ps->info.bpc == 1) ? PRN_COLOR_MONO1 : PRN_COLOR_GRAY8;
        else ps->prefs.color_mode = PRN_COLOR_AUTO_RGB;
        ps->prefs.orientation = (ps->info.page_w_pt > ps->info.page_h_pt) ? 1 : 0;
    }

    wb_snprintf(ps->title_buf, sizeof(ps->title_buf), "PDF Print Preview - %s",
                ps->pdf_path[0] ? prn_basename(ps->pdf_path) : "No Job");

    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget n1 = { 56, 26, 122, 22, (STRPTR)"Color:", NULL, 1, 0, NULL, NULL };
    struct TagItem t1[] = { { GTCY_Labels, (ULONG)(uintptr_t)g_prev_colors }, { GTCY_Active, ps->prefs.color_mode <= 2 ? ps->prefs.color_mode : 0 }, { TAG_DONE, 0 } };
    ps->g_col = g = CreateGadgetA(CYCLE_KIND, g, &n1, t1);

    struct NewGadget n2 = { 236, 26, 96, 22, (STRPTR)"Orient:", NULL, 2, 0, NULL, NULL };
    struct TagItem t2[] = { { GTCY_Labels, (ULONG)(uintptr_t)g_prev_orients }, { GTCY_Active, ps->prefs.orientation ? 1 : 0 }, { TAG_DONE, 0 } };
    ps->g_ori = g = CreateGadgetA(CYCLE_KIND, g, &n2, t2);

    struct NewGadget n3 = { 340, 26, 64, 22, (STRPTR)"Prefs...", NULL, 3, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n3, NULL);

    struct NewGadget n4 = { 410, 26, 74, 22, (STRPTR)"Save As...", NULL, 4, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n4, NULL);

    struct NewGadget n5 = { 490, 26, 48, 22, (STRPTR)"Close", NULL, 5, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &n5, NULL);

    struct TagItem wt[] = {
        { WA_Left, 170 }, { WA_Top, 76 }, { WA_Width, 560 }, { WA_Height, 460 },
        { WA_Title, (ULONG)(uintptr_t)ps->title_buf },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_HASZOOM | WFLG_SIZEGADGET | WFLG_ACTIVATE },
        { WA_Gadgets, (ULONG)(uintptr_t)glist }, { WA_UserData, (ULONG)(uintptr_t)ps },
        { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) {
        g_prnprev_win = w;
        w->OnRedraw = prnprev_draw;
        w->OnEvent = prnprev_ev;
        w->OnClose = prnprev_close;
    } else {
        prnprev_free_all(ps);
    }
    intuition_redraw_all();
}

void wb_app_printfiles(const char *p) {
    char chosen[160] = "";
    if (p && p[0]) {
        wb_strncpy(chosen, p, sizeof(chosen) - 1);
    } else {
        struct TagItem tags[] = {
            { ASLFR_TitleText, (ULONG)(uintptr_t)"Select File to Print" },
            { ASLFR_InitialDrawer, (ULONG)(uintptr_t)"SYS:Samples" },
            { ASLFR_InitialFile, (ULONG)(uintptr_t)"boing.ilbm" },
            { TAG_DONE, 0 }
        };
        struct FileRequester *fr = (struct FileRequester *)AllocAslRequest(ASL_FileRequest, tags);
        if (!fr) return;
        BOOL ok = AslRequest(fr, NULL);
        if (ok && fr->fr_File[0]) {
            if (fr->fr_Drawer[0]) wb_snprintf(chosen, sizeof(chosen), "%s/%s", fr->fr_Drawer, fr->fr_File);
            else wb_strncpy(chosen, fr->fr_File, sizeof(chosen) - 1);
        }
        FreeAslRequest(fr);
        if (!chosen[0]) return;
    }
    k68_prn_prefs_t pf;
    prn_get_prefs(&pf);
    char used[160] = "", msg[256] = "";
    int rc = prn_write_job_ex(chosen, NULL, 0, NULL, &pf, used, sizeof(used), NULL, msg, sizeof(msg));
    wb_desktop_set_status(msg);
    if (rc == 0 && pf.driver_mode == PRN_DRV_PDF && pf.preview) {
        wb_app_print_preview(used, chosen, NULL, 0, 0);
    } else {
        info_tool_req("PrintFiles", msg);
    }
}
void wb_app_cmd(void) {
    bool redir = prn_toggle_cmd_redirect();
    uint32_t tb = 0, jb = 0;
    prn_get_stats(&tb, &jb, NULL);
    char msg[160];
    wb_snprintf(msg, sizeof(msg), "Redirection: %s (jobs=%u, kmod bytes=%u)",
                redir ? "Capture-to-file ONLY" : "Spooler + PV_PRN", jb, tb);
    info_tool_req("CMD", msg);
}
void wb_app_graphicdump(void) {
    ULONG w = 0, h = 0;
    const ULONG *px = gfx_get_screen_pixels(&w, &h);
    k68_prn_prefs_t pf;
    prn_get_prefs(&pf);
    char used[160] = "", msg[256] = "";
    int rc = prn_graphic_dump_ex((const uint32_t *)px, (uint32_t)w, (uint32_t)h,
                                 NULL, &pf, used, sizeof(used), NULL, msg, sizeof(msg));
    wb_desktop_set_status(msg);
    if (rc == 0 && pf.driver_mode == PRN_DRV_PDF && pf.preview) {
        wb_app_print_preview(used, NULL, px, w, h);
    } else {
        info_tool_req("GraphicDump", msg);
    }
}
void wb_app_initprinter(void) {
    char msg[160];
    prn_reset(msg, sizeof(msg));
    info_tool_req("InitPrinter", msg);
}
void wb_app_prepcard(void)    { info_tool_req("PrepCard", "No removable PCMCIA cards present."); }
void wb_app_lacer(void)       { info_tool_req("Lacer", "RTG progressive output enabled (1024x768 32-bit)."); }
