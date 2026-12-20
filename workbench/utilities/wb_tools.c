#include "wb_port.h"
#include "k68_kernel.h"
#include "workbench_apps.h"
#include "workbench/workbench.h"
#include "libraries/diskfont.h"
#include "libraries/gadtools.h"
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

/* ==================== FontViewer (Live 4-Engine Showcase!) ==================== */
static const struct { const char *label; const char *font; UWORD sz; ULONG col; } g_fv_samples[4] = {
    { "1. Amiga Bitmap (topaz.font 9px):",              "topaz.font",      9,  0xFF0055AAU },
    { "2. Intellifont (CGTimes.otag / bullet.lib):",   "CGTimes.otag",   20,  0xFF883300U },
    { "3. TrueType (DejaVuSans.ttf / SFNT glyf):",     "DejaVuSans.ttf", 20,  0xFF003366U },
    { "4. OpenType CFF (Loma.otf / Type 2 CharStr):",   "Loma.otf",       20,  0xFF226622U },
};

typedef struct fv_state {
    struct TextFont *hdr_tf;
    struct TextFont *samples[4];
    struct TextFont *bold_tf;
} fv_state_t;

static void fontviewer_draw(struct Window *w, struct RastPort *rp) {
    fv_state_t *fs = (fv_state_t *)w->UserData;
    LONG iw = w->Width - w->BorderLeft - w->BorderRight;
    LONG ih = w->Height - w->BorderTop - w->BorderBottom;
    gfx_fill_rect_argb(rp, 0, 0, iw, ih, 0xFFFFFFFFU);

    gfx_fill_rect_argb(rp, 0, 0, iw, 24, 0xFF2B4C7EU);
    if (fs && fs->hdr_tf) SetFont(rp, fs->hdr_tf);
    gfx_draw_text_argb(rp, 10, 16, "AmigaOS 3.2 Universal Font Engine Showcase (4 Clean-Room Engines)", -1, 0xFFFFFFFFU, 0, FALSE);

    LONG y = 40;
    for (int i = 0; i < 4; i++) {
        gfx_fill_rect_argb(rp, 8, y - 12, iw - 16, 48, (i & 1) ? 0xFFF4F6F9U : 0xFFFAFAF5U);
        gfx_draw_bevel(rp, 8, y - 12, iw - 16, 48, TRUE, 0xFFFFFFFFU, 0xFFCCCCCCU);
        if (fs && fs->hdr_tf) SetFont(rp, fs->hdr_tf);
        gfx_draw_text_argb(rp, 16, y + 1, g_fv_samples[i].label, -1, 0xFF444444U, 0, FALSE);

        struct TextFont *tf = fs ? fs->samples[i] : NULL;
        if (tf) {
            SetFont(rp, tf);
            gfx_draw_text_argb(rp, 16, y + 26, "Amiga 68060 Workbench 3.2 - AaBbCc 0123!", -1, g_fv_samples[i].col, 0, FALSE);
        }
        y += 54;
    }
    /* Bottom comparison line with Bold & Serif TTF */
    if (fs && fs->bold_tf) {
        SetFont(rp, fs->bold_tf);
        gfx_draw_text_argb(rp, 16, y + 12, "DejaVuSerif.ttf Bold: Kickstart 40.68 / PFS3 / glibc 2.39", -1, 0xFF111111U, 0, FALSE);
    }
}
static void fontviewer_close(struct Window *w) {
    fv_state_t *fs = (fv_state_t *)w->UserData;
    CloseWindow(w);
    if (fs) {
        if (fs->hdr_tf) CloseFont(fs->hdr_tf);
        for (int i = 0; i < 4; i++) if (fs->samples[i]) CloseFont(fs->samples[i]);
        if (fs->bold_tf) CloseFont(fs->bold_tf);
        wb_free(fs);
    }
}
void wb_app_fontviewer(void) {
    fv_state_t *fs = (fv_state_t *)wb_zalloc(sizeof(fv_state_t));
    fs->hdr_tf = font_builtin_topaz(8);
    for (int i = 0; i < 4; i++) {
        struct TextAttr ta = { (STRPTR)g_fv_samples[i].font, g_fv_samples[i].sz, 0, 0 };
        fs->samples[i] = OpenDiskFont(&ta);
    }
    struct TextAttr bta = { (STRPTR)"DejaVuSerif.ttf", 16, FSF_BOLD, 0 };
    fs->bold_tf = OpenDiskFont(&bta);
    struct TagItem wt[] = {
        { WA_Left, 90 }, { WA_Top, 160 }, { WA_Width, 560 }, { WA_Height, 332 },
        { WA_Title, (ULONG)(uintptr_t)"FontViewer - Bitmap / Intellifont / TrueType / OpenType" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_HASZOOM | WFLG_ICONIFY | WFLG_SIZEGADGET | WFLG_ACTIVATE },
        { WA_UserData, (ULONG)(uintptr_t)fs },
        { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = fontviewer_draw; w->OnClose = fontviewer_close; }
    else {
        if (fs->hdr_tf) CloseFont(fs->hdr_tf);
        for (int i = 0; i < 4; i++) if (fs->samples[i]) CloseFont(fs->samples[i]);
        if (fs->bold_tf) CloseFont(fs->bold_tf);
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
void wb_app_printfiles(const char *p) {
    const char *path = (p && p[0]) ? p : "SYS:Samples/readme.txt";
    char msg[192];
    prn_write_job(path, NULL, 0, msg, sizeof(msg));
    info_tool_req("PrintFiles", msg);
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
    char msg[192];
    prn_graphic_dump((const uint32_t *)px, (uint32_t)w, (uint32_t)h, msg, sizeof(msg));
    info_tool_req("GraphicDump", msg);
}
void wb_app_initprinter(void) {
    char msg[160];
    prn_reset(msg, sizeof(msg));
    info_tool_req("InitPrinter", msg);
}
void wb_app_prepcard(void)    { info_tool_req("PrepCard", "No removable PCMCIA cards present."); }
void wb_app_lacer(void)       { info_tool_req("Lacer", "RTG progressive output enabled (1024x768 32-bit)."); }
