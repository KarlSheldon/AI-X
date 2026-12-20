#include "wb_port.h"
#include "workbench_apps.h"
#include "libraries/commodities.h"
#include "libraries/gadtools.h"
#include "intuition/intuition.h"

/* Clean-room Workbench 3.1/3.2 Commodities:
 *   Exchange, AutoPoint, ClickToFront, Blanker, MouseBlanker, NoCapsLock, FKey, CrossDOS */

static BOOL g_autopoint_on = FALSE;
static BOOL g_clicktofront_on = TRUE;
static BOOL g_nocapslock_on = FALSE;
static BOOL g_crossdos_on = TRUE;
static int  g_blanker_timeout_s = 120;

static void nocapslock_fn(struct CxObj *co, struct InputEvent *ie, BOOL *consumed) {
    (void)co;
    if (g_nocapslock_on && ie->ie_Class == IECLASS_RAWKEY && (ie->ie_Code & 0x7FU) == 0x62U) {
        *consumed = TRUE;
    }
}
static void fkey_fn(struct CxObj *co, struct InputEvent *ie, BOOL *consumed) {
    (void)co;
    if (ie->ie_Class == IECLASS_RAWKEY && !(ie->ie_Code & 0x80U) && (ie->ie_Qualifier & 0x22U)) {
        if ((ie->ie_Code & 0x7FU) == 0x50U) { wb_shell_open(); *consumed = TRUE; }      /* Shift+F1 */
        else if ((ie->ie_Code & 0x7FU) == 0x51U) { wb_app_calculator(); *consumed = TRUE; } /* Shift+F2 */
    }
}
static void autopoint_cmd(LONG cmd) { (void)cmd; g_autopoint_on = !g_autopoint_on; }
static void blanker_cmd(LONG cmd) { if (cmd == CXCMD_APPEAR) wb_app_blanker_prefs(); }
static void fkey_cmd(LONG cmd)    { if (cmd == CXCMD_APPEAR) wb_app_fkey_prefs(); }
static void crossdos_cmd(LONG cmd){ if (cmd == CXCMD_APPEAR) wb_app_crossdos_prefs(); }

void wb_commodities_register_defaults(void) {
    if (cx_broker_count() > 0) return;
    static const struct { const char *name, *title, *descr; WORD flags; void (*cmd)(LONG); } defs[] = {
        { "AutoPoint",    "AutoPoint v40",    "Auto-activate window under pointer",   0, autopoint_cmd },
        { "ClickToFront", "ClickToFront v40", "Double-click brings window to front",  0, NULL },
        { "Blanker",      "Blanker v40",      "Screen blanker (120s idle)",           COF_SHOW_HIDE, blanker_cmd },
        { "MouseBlanker", "MouseBlanker v40", "Hide pointer while typing",            0, NULL },
        { "NoCapsLock",   "NoCapsLock v40",   "Disable Caps Lock key",                0, NULL },
        { "FKey",         "FKey v40",         "Shift+F1=Shell, Shift+F2=Calculator",  COF_SHOW_HIDE, fkey_cmd },
        { "CrossDOS",     "CrossDOS v40",     "PC/FAT volume visibility toggle",      COF_SHOW_HIDE, crossdos_cmd },
    };
    LONG err = 0;
    for (int i = 0; i < 7; i++) {
        struct NewBroker nb = { 5, 0, defs[i].name, defs[i].title, defs[i].descr, 0, defs[i].flags, 0, 0, NULL, 0 };
        struct CxObj *b = CxBroker(&nb, &err);
        if (!b) continue;
        b->cx_OnCommand = defs[i].cmd;
        if (i == 4) {
            struct CxObj *c = CreateCxObj(CX_CUSTOM, (LONG)(uintptr_t)nocapslock_fn, 0);
            AttachCxObj(b, c);
        } else if (i == 5) {
            struct CxObj *c = CreateCxObj(CX_CUSTOM, (LONG)(uintptr_t)fkey_fn, 0);
            AttachCxObj(b, c);
        }
    }
    (void)g_clicktofront_on;
}

/* ==================== Exchange (Commodities Manager) ==================== */
typedef struct ex_st {
    const char *names[25];
    int sel;
    struct Gadget *g_list, *g_status;
} ex_st_t;

static void ex_refresh_list(ex_st_t *es) {
    int n = cx_broker_count();
    for (int i = 0; i < n && i < 24; i++) {
        struct CxObj *b = cx_broker_get(i);
        es->names[i] = b ? b->cx_Title : "";
    }
    es->names[n < 24 ? n : 24] = NULL;
    es->g_list->gt_ListData = es->names;
    es->g_list->gt_ListCount = n;
    if (es->sel >= n) es->sel = 0;
    es->g_list->gt_Value = es->sel;
    struct CxObj *cur = cx_broker_get(es->sel);
    if (es->g_status && cur) es->g_status->gt_Value = cur->cx_Active ? 0 : 1;
}
static void ex_draw(struct Window *w, struct RastPort *rp) {
    ex_st_t *es = (ex_st_t *)w->UserData;
    struct CxObj *cur = es ? cx_broker_get(es->sel) : NULL;
    gfx_fill_rect_argb(rp, 204, 16, 172, 68, 0xFFBBBBBCU);
    gfx_draw_bevel(rp, 204, 16, 172, 68, TRUE, 0xFFFFFFFFU, 0xFF000000U);
    if (cur) {
        gfx_draw_text_argb(rp, 210, 32, cur->cx_Title, -1, 0xFF003388U, 0, FALSE);
        gfx_draw_text_argb(rp, 210, 50, cur->cx_Descr, -1, 0xFF000000U, 0, FALSE);
    }
}
static const char *const g_ex_stat[3] = { "Active", "Inactive", NULL };
static void ex_ev(struct Window *w, struct IntuiMessage *m) {
    ex_st_t *es = (ex_st_t *)w->UserData;
    if (!es) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { CloseWindow(w); wb_free(es); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        struct CxObj *cur = cx_broker_get(es->sel);
        if (!g) return;
        if (g->GadgetID == 1) { es->sel = (int)g->gt_Value; ex_refresh_list(es); }
        else if (g->GadgetID == 2 && cur) { cur->cx_Active = (g->gt_Value == 0); }
        else if (g->GadgetID == 3 && cur && cur->cx_OnCommand) { cur->cx_OnCommand(CXCMD_APPEAR); }
        else if (g->GadgetID == 4 && cur) { cx_broker_command(cur->cx_Node.ln_Name, CXCMD_KILL); ex_refresh_list(es); }
        intuition_redraw_window(w);
    }
}
static void ex_close(struct Window *w) { ex_st_t *es = (ex_st_t *)w->UserData; CloseWindow(w); wb_free(es); }

void wb_app_exchange(void) {
    ex_st_t *es = (ex_st_t *)wb_zalloc(sizeof(ex_st_t));
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget ngl = { 14, 34, 184, 148, NULL, NULL, 1, 0, NULL, NULL };
    g = es->g_list = CreateGadgetA(LISTVIEW_KIND, g, &ngl, NULL);
    struct NewGadget ngc = { 208, 114, 172, 22, NULL, NULL, 2, 0, NULL, NULL };
    struct TagItem ct[] = { { GTCY_Labels, (ULONG)(uintptr_t)g_ex_stat }, { GTCY_Active, 0 }, { TAG_DONE, 0 } };
    g = es->g_status = CreateGadgetA(CYCLE_KIND, g, &ngc, ct);
    struct NewGadget ngs = { 208, 140, 84, 22, (STRPTR)"Show", NULL, 3, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &ngs, NULL);
    struct NewGadget ngr = { 296, 140, 84, 22, (STRPTR)"Remove", NULL, 4, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &ngr, NULL);
    ex_refresh_list(es);

    struct TagItem wt[] = {
        { WA_Left, 464 }, { WA_Top, 500 }, { WA_Width, 420 }, { WA_Height, 204 },
        { WA_Title, (ULONG)(uintptr_t)"Commodities Exchange" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ICONIFY | WFLG_ACTIVATE },
        { WA_Gadgets, (ULONG)(uintptr_t)glist }, { WA_UserData, (ULONG)(uintptr_t)es }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = ex_draw; w->OnEvent = ex_ev; w->OnClose = ex_close; }
    intuition_redraw_all();
}

void wb_app_blanker_prefs(void) {
    char msg[64]; wb_snprintf(msg, sizeof(msg), "Screen blanker timeout: %d seconds.", g_blanker_timeout_s);
    struct EasyStruct es = { sizeof(es), 0, "Blanker", msg, "OK" };
    EasyRequestArgs(NULL, &es, NULL, NULL);
}
void wb_app_fkey_prefs(void) {
    struct EasyStruct es = { sizeof(es), 0, "FKey", "Active hotkeys:\nShift+F1 -> AmigaShell\nShift+F2 -> Calculator", "OK" };
    EasyRequestArgs(NULL, &es, NULL, NULL);
}
void wb_app_crossdos_prefs(void) {
    g_crossdos_on = !g_crossdos_on;
    wb_desktop_set_show_pc_vols(g_crossdos_on);
    struct EasyStruct es = { sizeof(es), 0, "CrossDOS",
        g_crossdos_on ? "PC/FAT volume icons ENABLED." : "PC/FAT volume icons HIDDEN.", "OK" };
    EasyRequestArgs(NULL, &es, NULL, NULL);
}
