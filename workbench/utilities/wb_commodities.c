#include "wb_port.h"
#include "workbench_apps.h"
#include "libraries/commodities.h"
#include "libraries/gadtools.h"
#include "intuition/intuition.h"
#include "graphics/layers.h"
#include "graphics/displayinfo.h"

/* Clean-room Workbench 3.1/3.2 Commodities:
 *   Exchange, AutoPoint, ClickToFront, Blanker, MouseBlanker, NoCapsLock, FKey, CrossDOS, DefIcons */

static BOOL g_crossdos_on = TRUE;
static BOOL g_crossdos_crlf = FALSE;
static BOOL g_blanker_enabled = FALSE;
static int  g_blanker_timeout_s = 300; /* Safe default >= 300s so automated screenshots never blank */
static int  g_boing_x = 120, g_boing_y = 100, g_boing_dx = 4, g_boing_dy = 3;

static BOOL cx_is_named_active(const char *name) {
    int n = cx_broker_count();
    for (int i = 0; i < n; i++) {
        struct CxObj *b = cx_broker_get(i);
        if (b && b->cx_Node.ln_Name && wb_stricmp(b->cx_Node.ln_Name, name) == 0) {
            return b->cx_Active;
        }
    }
    return FALSE;
}

static void nocapslock_fn(struct CxObj *co, struct InputEvent *ie, BOOL *consumed) {
    (void)co;
    if (!cx_is_named_active("NoCapsLock")) return;
    if (ie->ie_Class == IECLASS_RAWKEY) {
        ie->ie_Qualifier &= (UWORD)~0x0004U; /* strip IEQUALIFIER_CAPSLOCK */
        if ((ie->ie_Code & 0x7FU) == 0x62U) *consumed = TRUE;
    }
}

static void mouseblanker_fn(struct CxObj *co, struct InputEvent *ie, BOOL *consumed) {
    (void)co; (void)consumed;
    if (!cx_is_named_active("MouseBlanker")) return;
    if (ie->ie_Class == IECLASS_RAWKEY && !(ie->ie_Code & 0x80U)) {
        UBYTE rk = (UBYTE)(ie->ie_Code & 0x7FU);
        /* Ignore pure modifier keys */
        if (rk < 0x60U || rk > 0x67U) intuition_set_pointer_hidden(TRUE);
    }
}

static void autopoint_fn(struct CxObj *co, struct InputEvent *ie, BOOL *consumed) {
    (void)co; (void)consumed;
    if (!cx_is_named_active("AutoPoint") || intuition_menu_is_open()) return;
    if (ie->ie_Class == IECLASS_RAWMOUSE && (ie->ie_X || ie->ie_Y)) {
        struct Screen *scr = intuition_get_wb_screen();
        if (!scr || !scr->sc_LayerInfoPtr) return;
        LONG mx = 0, my = 0;
        intuition_get_mouse_pos(&mx, &my);
        struct Layer *ly = WhichLayer(scr->sc_LayerInfoPtr, mx, my);
        if (ly && ly->Window) {
            struct Window *hw = (struct Window *)ly->Window;
            if (!hw->IsIconified && !(hw->Flags & WFLG_BACKDROP) && hw != intuition_active_window()) {
                ActivateWindow(hw);
            }
        }
    }
}

static void fkey_fn(struct CxObj *co, struct InputEvent *ie, BOOL *consumed) {
    (void)co;
    if (!cx_is_named_active("FKey")) return;
    if (ie->ie_Class == IECLASS_RAWKEY && !(ie->ie_Code & 0x80U) && (ie->ie_Qualifier & 0x03U)) {
        UBYTE rk = (UBYTE)(ie->ie_Code & 0x7FU);
        if (rk == 0x50U)      { wb_shell_open(); *consumed = TRUE; }           /* Shift+F1 */
        else if (rk == 0x51U) { wb_app_clock(); *consumed = TRUE; }            /* Shift+F2 */
        else if (rk == 0x52U) { wb_app_calculator(); *consumed = TRUE; }       /* Shift+F3 */
        else if (rk == 0x53U) { wb_app_prefs_screenmode(); *consumed = TRUE; } /* Shift+F4 */
    }
}

static void wb_blanker_render(struct Screen *scr, struct RastPort *rp, BOOL active) {
    if (!scr || !rp || !active) return;
    gfx_fill_rect_argb(rp, 0, 0, scr->Width, scr->Height, 0xFF060912U);
    /* Starfield */
    for (int i = 0; i < 42; i++) {
        LONG sx = ((i * 197 + g_boing_x * ((i & 3) + 1)) % (scr->Width ? scr->Width : 640));
        LONG sy = ((i * 113 + (i & 7) * 19) % (scr->Height ? scr->Height : 480));
        ULONG c = (i & 1) ? 0xFFCCDDEEU : 0xFF7788AAU;
        gfx_fill_rect_argb(rp, sx, sy, 2, 2, c);
    }
    /* Bouncing mini Boing ball */
    g_boing_x += g_boing_dx; g_boing_y += g_boing_dy;
    if (g_boing_x < 24 || g_boing_x > scr->Width - 24) g_boing_dx = -g_boing_dx;
    if (g_boing_y < 24 || g_boing_y > scr->Height - 24) g_boing_dy = -g_boing_dy;
    for (int dy = -20; dy <= 20; dy++) {
        for (int dx = -20; dx <= 20; dx++) {
            if (dx * dx + dy * dy <= 400) {
                int chk = (((dx + 20) / 8) + ((dy + 20) / 8)) & 1;
                gfx_fill_rect_argb(rp, g_boing_x + dx, g_boing_y + dy, 1, 1, chk ? 0xFFEE2222U : 0xFFFFFFFFU);
            }
        }
    }
}

static void blanker_cmd(LONG cmd)  { if (cmd == CXCMD_APPEAR) wb_app_blanker_prefs(); }
static void fkey_cmd(LONG cmd)     { if (cmd == CXCMD_APPEAR) wb_app_fkey_prefs(); }
static void crossdos_cmd(LONG cmd) { if (cmd == CXCMD_APPEAR) wb_app_crossdos_prefs(); }
static void deficons_cmd(LONG cmd) { if (cmd == CXCMD_APPEAR) wb_app_deficons_prefs(); }
static void ihelp_cmd(LONG cmd)    { if (cmd == CXCMD_APPEAR) wb_app_ihelp(); }

void wb_commodities_register_defaults(void) {
    if (cx_broker_count() > 0) return;
    intuition_set_blanker_hook(wb_blanker_render);
    static const struct {
        const char *name, *title, *descr;
        WORD flags;
        BOOL def_on;
        void (*cmd)(LONG);
    } defs[] = {
        { "AutoPoint",    "AutoPoint v40",    "Auto-activate window under pointer",     0,             FALSE, NULL },
        { "ClickToFront", "ClickToFront v40", "Double-click brings window to front",    0,             TRUE,  NULL },
        { "Blanker",      "Blanker v40",      "Starfield/Boing screen blanker",         COF_SHOW_HIDE, FALSE, blanker_cmd },
        { "MouseBlanker", "MouseBlanker v40", "Hide pointer while typing",              0,             FALSE, NULL },
        { "NoCapsLock",   "NoCapsLock v40",   "Disable Caps Lock key",                  0,             FALSE, NULL },
        { "FKey",         "FKey v40",         "Shift+F1..F4 hotkeys",                   COF_SHOW_HIDE, TRUE,  fkey_cmd },
        { "CrossDOS",     "CrossDOS v40",     "PC/FAT volume & CR/LF toggle",           COF_SHOW_HIDE, TRUE,  crossdos_cmd },
        { "DefIcons",     "DefIcons v40",     "Default file-type icon associations",    COF_SHOW_HIDE, TRUE,  deficons_cmd },
        { "IHelp",        "IHelp v47",        "Workbench & Intuition hotkey help",      COF_SHOW_HIDE, TRUE,  ihelp_cmd },
    };
    LONG err = 0;
    for (int i = 0; i < 9; i++) {
        struct NewBroker nb = { 5, 0, defs[i].name, defs[i].title, defs[i].descr, 0, defs[i].flags, 0, 0, NULL, 0 };
        struct CxObj *b = CxBroker(&nb, &err);
        if (!b) continue;
        b->cx_Active = defs[i].def_on;
        b->cx_OnCommand = defs[i].cmd;
        if (i == 0) AttachCxObj(b, CreateCxObj(CX_CUSTOM, (LONG)(uintptr_t)autopoint_fn, 0));
        else if (i == 3) AttachCxObj(b, CreateCxObj(CX_CUSTOM, (LONG)(uintptr_t)mouseblanker_fn, 0));
        else if (i == 4) AttachCxObj(b, CreateCxObj(CX_CUSTOM, (LONG)(uintptr_t)nocapslock_fn, 0));
        else if (i == 5) AttachCxObj(b, CreateCxObj(CX_CUSTOM, (LONG)(uintptr_t)fkey_fn, 0));
    }
}

BOOL wb_cx_is_active(const char *name) { return cx_is_named_active(name); }
BOOL wb_blanker_should_blank(ULONG idle_ms) {
    return (g_blanker_enabled && cx_is_named_active("Blanker") && g_blanker_timeout_s > 0 &&
            idle_ms >= (ULONG)g_blanker_timeout_s * 1000U);
}

/* ==================== Exchange (Commodities Manager) ==================== */
typedef struct ex_st {
    const char *names[25];
    int sel;
    struct Gadget *glist, *g_list, *g_status;
} ex_st_t;

static void ex_refresh_list(ex_st_t *es) {
    int n = cx_broker_count();
    for (int i = 0; i < n && i < 24; i++) {
        struct CxObj *b = cx_broker_get(i);
        es->names[i] = b ? b->cx_Title : "";
    }
    es->names[n < 24 ? n : 24] = NULL;
    gt_gadget_ext_t *lex = gt_ensure_ext(es->g_list);
    if (es->sel >= n) es->sel = 0;
    if (lex) {
        lex->gt_ListData = es->names;
        lex->gt_ListCount = n;
        lex->gt_Value = es->sel;
    }
    struct CxObj *cur = cx_broker_get(es->sel);
    if (es->g_status && cur) {
        gt_gadget_ext_t *sex = gt_ensure_ext(es->g_status);
        if (sex) sex->gt_Value = cur->cx_Active ? 0 : 1;
    }
}
static void ex_draw(struct Window *w, struct RastPort *rp) {
    ex_st_t *es = (ex_st_t *)w->UserData;
    struct CxObj *cur = es ? cx_broker_get(es->sel) : NULL;
    gfx_fill_rect_argb(rp, 204, 16, 238, 68, 0xFFBBBBBCU);
    gfx_draw_bevel(rp, 204, 16, 238, 68, TRUE, 0xFFFFFFFFU, 0xFF000000U);
    if (cur) {
        gfx_draw_text_argb(rp, 210, 32, cur->cx_Title, -1, 0xFF003388U, 0, FALSE);
        gfx_draw_text_argb(rp, 210, 50, cur->cx_Descr, -1, 0xFF000000U, 0, FALSE);
        gfx_draw_text_argb(rp, 210, 68, cur->cx_Active ? "State: Active" : "State: Inactive", -1,
                           cur->cx_Active ? 0xFF006622U : 0xFF882222U, 0, FALSE);
    }
}
static void ex_close(struct Window *w) {
    ex_st_t *es = (ex_st_t *)w->UserData;
    struct Gadget *gl = es ? es->glist : NULL;
    w->UserData = NULL;
    CloseWindow(w);
    if (gl) FreeGadgets(gl);
    if (es) wb_free(es);
}
static const char *const g_ex_stat[3] = { "Active", "Inactive", NULL };
static void ex_ev(struct Window *w, struct IntuiMessage *m) {
    ex_st_t *es = (ex_st_t *)w->UserData;
    if (!es) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { ex_close(w); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        struct CxObj *cur = cx_broker_get(es->sel);
        if (!g) return;
        if (g->GadgetID == 1) { es->sel = (int)gt_get_val(g); ex_refresh_list(es); }
        else if (g->GadgetID == 2 && cur) { cur->cx_Active = (gt_get_val(g) == 0); }
        else if (g->GadgetID == 3 && cur && cur->cx_OnCommand) { cur->cx_OnCommand(CXCMD_APPEAR); }
        else if (g->GadgetID == 4 && cur) { cx_broker_command(cur->cx_Node.ln_Name, CXCMD_KILL); ex_refresh_list(es); }
        else if (g->GadgetID == 5 && cur && cur->cx_OnCommand) { cur->cx_OnCommand(CXCMD_DISAPPEAR); }
        else if (g->GadgetID == 6 && cur) { cur->cx_Active = TRUE; ex_refresh_list(es); }
        else if (g->GadgetID == 7 && cur) { cur->cx_Active = FALSE; ex_refresh_list(es); }
        intuition_redraw_window(w);
    }
}

void wb_app_exchange(void) {
    ex_st_t *es = (ex_st_t *)wb_zalloc(sizeof(ex_st_t));
    if (!es) return;
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget ngl = { 14, 34, 184, 152, NULL, NULL, 1, 0, NULL, NULL };
    g = es->g_list = CreateGadgetA(LISTVIEW_KIND, g, &ngl, NULL);
    struct NewGadget ngc = { 208, 108, 238, 22, NULL, NULL, 2, 0, NULL, NULL };
    struct TagItem ct[] = { { GTCY_Labels, (IPTR)g_ex_stat }, { GTCY_Active, 0 }, { TAG_DONE, 0 } };
    g = es->g_status = CreateGadgetA(CYCLE_KIND, g, &ngc, ct);
    struct NewGadget ngs = { 208, 134, 116, 22, (STRPTR)"Show UI", NULL, 3, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &ngs, NULL);
    struct NewGadget ngh = { 330, 134, 116, 22, (STRPTR)"Hide UI", NULL, 5, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &ngh, NULL);
    struct NewGadget nge = { 208, 160, 76, 22, (STRPTR)"Enable", NULL, 6, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &nge, NULL);
    struct NewGadget ngd = { 289, 160, 76, 22, (STRPTR)"Disable", NULL, 7, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &ngd, NULL);
    struct NewGadget ngr = { 370, 160, 76, 22, (STRPTR)"Remove", NULL, 4, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &ngr, NULL);
    es->glist = glist;
    ex_refresh_list(es);

    struct TagItem wt[] = {
        { WA_Left, 456 }, { WA_Top, 420 }, { WA_Width, 482 }, { WA_Height, 218 },
        { WA_Title, (IPTR)"Commodities Exchange" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ICONIFY | WFLG_ACTIVATE | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL },
        { WA_Gadgets, (IPTR)glist }, { WA_UserData, (IPTR)es }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = ex_draw; w->OnEvent = ex_ev; w->OnClose = ex_close; }
    else { FreeGadgets(glist); wb_free(es); }
    intuition_redraw_all();
}

/* ==================== Blanker / FKey / CrossDOS / DefIcons UIs ==================== */
typedef struct blk_st { struct Gadget *glist; int sec; BOOL on; } blk_st_t;
static void blk_close(struct Window *w) {
    blk_st_t *st = (blk_st_t *)w->UserData; struct Gadget *gl = st ? st->glist : NULL;
    w->UserData = NULL; CloseWindow(w); if (gl) FreeGadgets(gl); if (st) wb_free(st);
}
static void blk_draw(struct Window *w, struct RastPort *rp) {
    blk_st_t *st = (blk_st_t *)w->UserData;
    gfx_fill_rect_argb(rp, 0, 0, w->Width, w->Height, 0xFFBBBBBCU);
    if (!st) return;
    char b[64]; wb_snprintf(b, sizeof(b), "Idle timeout: %d seconds", st->sec);
    gfx_draw_text_argb(rp, 16, 86, b, -1, 0xFF002255U, 0, FALSE);
}
static void blk_ev(struct Window *w, struct IntuiMessage *m) {
    blk_st_t *st = (blk_st_t *)w->UserData;
    if (!st) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { blk_close(w); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        if (g->GadgetID == 1) { st->on = (gt_get_val(g) != 0); }
        else if (g->GadgetID == 2) { st->sec = (int)gt_get_val(g); intuition_redraw_window(w); }
        else if (g->GadgetID == 3) { g_blanker_enabled = st->on; g_blanker_timeout_s = st->sec; blk_close(w); }
        else if (g->GadgetID == 4) { intuition_set_screen_blanked(TRUE); intuition_redraw_all(); }
    }
}
void wb_app_blanker_prefs(void) {
    blk_st_t *st = (blk_st_t *)wb_zalloc(sizeof(blk_st_t));
    if (!st) return;
    st->on = g_blanker_enabled; st->sec = g_blanker_timeout_s;
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget n1 = { 16, 32, 18, 18, (STRPTR)"Enable", NULL, 1, 0, NULL, NULL };
    struct TagItem t1[] = { { GTCB_Checked, st->on ? 1U : 0U }, { TAG_DONE, 0 } };
    g = CreateGadgetA(CHECKBOX_KIND, g, &n1, t1);
    struct NewGadget n2 = { 108, 60, 170, 18, (STRPTR)"Seconds", NULL, 2, 0, NULL, NULL };
    struct TagItem t2[] = { { GTSL_Min, 15 }, { GTSL_Max, 600 }, { GTSL_Level, (IPTR)st->sec }, { TAG_DONE, 0 } };
    g = CreateGadgetA(SLIDER_KIND, g, &n2, t2);
    struct NewGadget n3 = { 16, 120, 88, 22, (STRPTR)"Use", NULL, 3, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n3, NULL);
    struct NewGadget n4 = { 190, 120, 88, 22, (STRPTR)"Test", NULL, 4, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &n4, NULL);
    st->glist = glist;
    struct TagItem wt[] = {
        { WA_Left, 300 }, { WA_Top, 200 }, { WA_Width, 314 }, { WA_Height, 174 },
        { WA_Title, (IPTR)"Blanker Prefs" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_ACTIVATE | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL },
        { WA_Gadgets, (IPTR)glist }, { WA_UserData, (IPTR)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = blk_draw; w->OnEvent = blk_ev; w->OnClose = blk_close; }
    else { FreeGadgets(glist); wb_free(st); }
    intuition_redraw_all();
}

static void fkey_draw(struct Window *w, struct RastPort *rp) {
    gfx_fill_rect_argb(rp, 0, 0, w->Width, w->Height, 0xFFBBBBBCU);
    gfx_draw_text_argb(rp, 14, 22, "Shift + F1  ->  Open AmigaShell", -1, 0xFF002255U, 0, FALSE);
    gfx_draw_text_argb(rp, 14, 42, "Shift + F2  ->  Open Clock", -1, 0xFF002255U, 0, FALSE);
    gfx_draw_text_argb(rp, 14, 62, "Shift + F3  ->  Open Calculator", -1, 0xFF002255U, 0, FALSE);
    gfx_draw_text_argb(rp, 14, 82, "Shift + F4  ->  Open ScreenMode Prefs", -1, 0xFF002255U, 0, FALSE);
}
static void fkey_ev(struct Window *w, struct IntuiMessage *m) {
    if (m->Class == IDCMP_CLOSEWINDOW) { CloseWindow(w); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        if (g->GadgetID == 1) wb_shell_open();
        else if (g->GadgetID == 2) wb_app_clock();
        else if (g->GadgetID == 3) wb_app_calculator();
        else if (g->GadgetID == 4) wb_app_prefs_screenmode();
    }
}
void wb_app_fkey_prefs(void) {
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget n1 = { 14, 114, 68, 22, (STRPTR)"Test F1", NULL, 1, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n1, NULL);
    struct NewGadget n2 = { 88, 114, 68, 22, (STRPTR)"Test F2", NULL, 2, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n2, NULL);
    struct NewGadget n3 = { 162, 114, 68, 22, (STRPTR)"Test F3", NULL, 3, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n3, NULL);
    struct NewGadget n4 = { 236, 114, 68, 22, (STRPTR)"Test F4", NULL, 4, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &n4, NULL);
    struct TagItem wt[] = {
        { WA_Left, 280 }, { WA_Top, 190 }, { WA_Width, 340 }, { WA_Height, 170 },
        { WA_Title, (IPTR)"FKey Hotkeys" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_ACTIVATE | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL },
        { WA_Gadgets, (IPTR)glist }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = fkey_draw; w->OnEvent = fkey_ev; }
    else FreeGadgets(glist);
    intuition_redraw_all();
}

static void cdos_ev(struct Window *w, struct IntuiMessage *m) {
    if (m->Class == IDCMP_CLOSEWINDOW) { CloseWindow(w); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        if (g->GadgetID == 1) { g_crossdos_on = (gt_get_val(g) != 0); wb_desktop_set_show_pc_vols(g_crossdos_on); }
        else if (g->GadgetID == 2) { g_crossdos_crlf = (gt_get_val(g) != 0); }
        else if (g->GadgetID == 3) { CloseWindow(w); }
    }
}
void wb_app_crossdos_prefs(void) {
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget n1 = { 16, 32, 18, 18, (STRPTR)"Show PC/FAT volumes on WB", NULL, 1, 0, NULL, NULL };
    struct TagItem t1[] = { { GTCB_Checked, g_crossdos_on ? 1U : 0U }, { TAG_DONE, 0 } };
    g = CreateGadgetA(CHECKBOX_KIND, g, &n1, t1);
    struct NewGadget n2 = { 16, 58, 18, 18, (STRPTR)"Translate CR/LF text files", NULL, 2, 0, NULL, NULL };
    struct TagItem t2[] = { { GTCB_Checked, g_crossdos_crlf ? 1U : 0U }, { TAG_DONE, 0 } };
    g = CreateGadgetA(CHECKBOX_KIND, g, &n2, t2);
    struct NewGadget n3 = { 100, 92, 90, 22, (STRPTR)"Close", NULL, 3, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &n3, NULL);
    struct TagItem wt[] = {
        { WA_Left, 300 }, { WA_Top, 210 }, { WA_Width, 314 }, { WA_Height, 146 },
        { WA_Title, (IPTR)"CrossDOS Preferences" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_ACTIVATE | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL },
        { WA_Gadgets, (IPTR)glist }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) w->OnEvent = cdos_ev; else FreeGadgets(glist);
    intuition_redraw_all();
}

static void deficons_draw(struct Window *w, struct RastPort *rp) {
    gfx_fill_rect_argb(rp, 0, 0, w->Width, w->Height, 0xFFBBBBBCU);
    gfx_draw_text_argb(rp, 12, 18, "Default Icon Associations (ENVARC:Sys/):", -1, 0xFF002255U, 0, FALSE);
    wb_dirent_t *ents = (wb_dirent_t *)wb_zalloc(sizeof(wb_dirent_t) * 96U);
    if (!ents) return;
    int n = wb_dir_list("ENVARC:Sys", ents, 96);
    int count = 0;
    for (int i = 0; i < n; i++) {
        if (wb_strnicmp(ents[i].name, "def_", 4) == 0) count++;
    }
    LONG total_h = (LONG)(count * 15 + 48);
    LONG ih = w->Height - w->BorderTop - w->BorderBottom;
    if (total_h < ih) total_h = ih;
    intuition_set_scroll(w, 320, total_h, w->ScrollX, w->ScrollY);
    LONG y = 38 - w->ScrollY;
    for (int i = 0; i < n; i++) {
        if (wb_strnicmp(ents[i].name, "def_", 4) == 0) {
            if (y >= 28 && y < w->Height - 18) {
                gfx_draw_text_argb(rp, 18 - w->ScrollX, y, ents[i].name, -1, 0xFF000000U, 0, FALSE);
            }
            y += 15;
        }
    }
    wb_free(ents);
}
void wb_app_deficons_prefs(void) {
    struct TagItem wt[] = {
        { WA_Left, 280 }, { WA_Top, 160 }, { WA_Width, 354 }, { WA_Height, 252 },
        { WA_Title, (IPTR)"DefIcons" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ACTIVATE | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL },
        { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) {
        w->CustomScroll = TRUE;
        w->OnRedraw = deficons_draw;
        intuition_set_scroll(w, 320, 900, 0, 0);
    }
    intuition_redraw_all();
}

/* ==================== IHelp (SYS:Tools/Commodities/IHelp) ==================== */
static const char *const g_ihelp_lines[] = {
    "AmigaOS 3.2 / Workbench Hotkey Reference (IHelp v47)",
    "----------------------------------------------------",
    "Workbench & Menus:",
    "  Right-Mouse Button       Open / select screen menu bar",
    "  Amiga + N                Open Workbench Shell / CLI",
    "  Amiga + O                Open selected icon / drawer",
    "  Amiga + I                Show icon Information window",
    "  Amiga + A                Select all icons in active drawer",
    "  Amiga + E                Execute Command requester",
    "  Amiga + R                Redraw / refresh active drawer",
    "  Amiga + W                Close active drawer window",
    "  Double-Click Icon        Launch app or open project",
    "",
    "Intuition Windows & Gadgets:",
    "  Titlebar Drag            Move window",
    "  Close Gadget (Top-Left)  Close window",
    "  Depth Gadget (Top-Right) Cycle window front / back",
    "  Zoom Gadget              Toggle alternate window size",
    "  Size Gadget (Bot-Right)  Resize window dynamically",
    "  V/H Scrollbars           Arrow step, page track, drag knob",
    "",
    "AmigaShell & CLI:",
    "  Ctrl + C                 Break running command / app",
    "  Up / Down Arrow          Command history recall",
    "  Help <command>           Show OS 3.2 command documentation",
    "  WBRun <app>              Launch Workbench app from CLI",
    "",
    "Commodities (SYS:Tools/Commodities/):",
    "  Ctrl + Alt + H           Open IHelp window",
    "  Shift + F1..F4           FKey user hotkeys",
    "  Double-Click Window      ClickToFront depth raise",
    "  Exchange                 Enable/disable active brokers",
    NULL
};

static void ihelp_draw(struct Window *w, struct RastPort *rp) {
    gfx_fill_rect_argb(rp, 0, 0, w->Width, w->Height, 0xFFFFFFFFU);
    int cnt = 0;
    while (g_ihelp_lines[cnt]) cnt++;
    LONG total_h = (LONG)(cnt * 15 + 32);
    LONG ih = w->Height - w->BorderTop - w->BorderBottom;
    if (total_h < ih) total_h = ih;
    intuition_set_scroll(w, 420, total_h, w->ScrollX, w->ScrollY);
    LONG y = 18 - w->ScrollY;
    for (int i = 0; i < cnt; i++) {
        if (y >= 6 && y < w->Height - 16) {
            ULONG col = (i == 0) ? 0xFF003388U :
                        (g_ihelp_lines[i][0] != ' ' && g_ihelp_lines[i][0] != '\0' && i > 1) ? 0xFF114488U : 0xFF000000U;
            gfx_draw_text_argb(rp, 12 - w->ScrollX, y, g_ihelp_lines[i], -1, col, 0, FALSE);
        }
        y += 15;
    }
}

void wb_app_ihelp(void) {
    struct TagItem wt[] = {
        { WA_Left, 260 }, { WA_Top, 130 }, { WA_Width, 440 }, { WA_Height, 280 },
        { WA_Title, (IPTR)"IHelp - Workbench Hotkeys" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_HSCROLL | WFLG_ACTIVATE },
        { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) {
        w->CustomScroll = TRUE;
        w->OnRedraw = ihelp_draw;
        intuition_set_scroll(w, 420, 520, 0, 0);
    }
    intuition_redraw_all();
}
