/* Clean-room AmigaOS 3.1/3.2 intuition.library extended LVOs (45 functions)
 * Links into .extrom on m68k. Pure C11, zero VLAs, zero __attribute__.
 */
#include "wb_port.h"
#include "intuition/intuition.h"
#include "graphics/gfx.h"
#include "graphics/rastport.h"
#include "utility/tagitem.h"

extern struct Screen *intuition_get_wb_screen(void);
extern void intuition_redraw_all(void);
extern void intuition_redraw_window(struct Window *win);
extern void WindowToFront(struct Window *w);
extern void WindowToBack(struct Window *w);
extern void ScreenToFront(struct Screen *s);
extern void DisplayBeep(struct Screen *s);
extern LONG EasyRequestArgs(struct Window *w, const struct EasyStruct *es, ULONG *idcmp, const APTR args);
extern void DrawImage(struct RastPort *rp, struct Image *img, LONG left, LONG top);
extern void RectFill(struct RastPort *rp, LONG x0, LONG y0, LONG x1, LONG y1);
extern void SetAPen(struct RastPort *rp, ULONG pen);
extern void ScrollRaster(struct RastPort *rp, LONG dx, LONG dy, LONG xMin, LONG yMin, LONG xMax, LONG yMax);
extern void SetWindowPointerA(struct Window *w, const struct TagItem *tags);

static UBYTE g_int_prefs[232];
static UWORD g_pubscr_modes = 0;
static APTR  g_edit_hook = NULL;
static APTR  g_wb_port = NULL;
static char  g_def_pubscr_name[64] = "Workbench";

static void int_ensure_def_prefs(void) {
    if (g_int_prefs[0] == 0) {
        g_int_prefs[0] = 8;   /* FontHeight */
        g_int_prefs[1] = 0;   /* PrinterPort */
    }
}

void OpenIntuition(void) {
    int_ensure_def_prefs();
}

void Intuition_Feed(APTR iEvent) {
    (void)iEvent;
}

BOOL ClearDMRequest(struct Window *w) {
    (void)w;
    return TRUE;
}

BOOL SetDMRequest(struct Window *w, APTR req) {
    (void)w; (void)req;
    return TRUE;
}

void InitRequester(APTR req) {
    if (req) wb_memset(req, 0, 112);
}

BOOL DisplayAlert(ULONG alertNumber, const char *string, UWORD height) {
    (void)alertNumber; (void)height;
    DisplayBeep(NULL);
#ifdef PFS3_FREESTANDING
    kcon_printf("[ALERT 0x%08X] %s\n", (unsigned)alertNumber, string ? string : "");
#else
    (void)string;
#endif
    return TRUE;
}

BOOL TimedDisplayAlert(ULONG alertNumber, const char *string, UWORD height, ULONG time) {
    (void)time;
    return DisplayAlert(alertNumber, string, height);
}

APTR GetDefPrefs(APTR prefs, LONG size) {
    int_ensure_def_prefs();
    if (prefs && size > 0) {
        LONG n = (size < (LONG)sizeof(g_int_prefs)) ? size : (LONG)sizeof(g_int_prefs);
        wb_memcpy(prefs, g_int_prefs, (size_t)n);
    }
    return prefs;
}

APTR GetPrefs(APTR prefs, LONG size) {
    return GetDefPrefs(prefs, size);
}

APTR SetPrefs(const APTR prefs, LONG size, BOOL inform) {
    (void)inform;
    if (prefs && size > 0) {
        LONG n = (size < (LONG)sizeof(g_int_prefs)) ? size : (LONG)sizeof(g_int_prefs);
        wb_memcpy(g_int_prefs, prefs, (size_t)n);
    }
    return (APTR)prefs;
}

void MoveScreen(struct Screen *scr, LONG dx, LONG dy) {
    if (!scr) return;
    scr->LeftEdge = (WORD)(scr->LeftEdge + dx);
    scr->TopEdge  = (WORD)(scr->TopEdge + dy);
    intuition_redraw_all();
}

struct Window *BuildSysRequest(struct Window *win, APTR body, APTR posText, APTR negText,
                               ULONG flags, LONG width, LONG height) {
    (void)body; (void)posText; (void)negText; (void)flags; (void)width; (void)height;
    return win;
}

void FreeSysRequest(struct Window *win) {
    (void)win;
}

LONG MakeScreen(struct Screen *scr) {
    (void)scr;
    return 0;
}

LONG RemakeDisplay(void) {
    intuition_redraw_all();
    return 0;
}

LONG RethinkDisplay(void) {
    intuition_redraw_all();
    return 0;
}

ULONG AlohaWorkbench(APTR wbport) {
    g_wb_port = wbport;
    return (ULONG)(uintptr_t)g_wb_port;
}

BOOL QueryOverscan(ULONG displayID, struct Rectangle *rect, WORD oScanType) {
    (void)displayID; (void)oScanType;
    if (!rect) return FALSE;
    struct Screen *wb = intuition_get_wb_screen();
    rect->MinX = 0;
    rect->MinY = 0;
    rect->MaxX = wb ? (WORD)(wb->Width - 1) : 1023;
    rect->MaxY = wb ? (WORD)(wb->Height - 1) : 767;
    return TRUE;
}

APTR SetEditHook(APTR hook) {
    APTR old = g_edit_hook;
    g_edit_hook = hook;
    return old;
}

LONG SetMouseQueue(struct Window *win, ULONG queueLength) {
    (void)win;
    return (LONG)queueLength;
}

static struct List g_pubscr_list;
typedef struct {
    struct Node psn_Node;
    struct Screen *psn_Screen;
    UWORD psn_Flags;
    WORD psn_VisitorCount;
    struct Task *psn_SigTask;
    UBYTE psn_SigBit;
    UBYTE psn_Pad;
} wb_pubscr_node_t;
static wb_pubscr_node_t g_wb_psn;
struct List *LockPubScreenList(void) {
    struct Screen *wb = intuition_get_wb_screen();
    wb_memset(&g_pubscr_list, 0, sizeof(g_pubscr_list));
    g_pubscr_list.lh_Head = (struct Node *)&g_pubscr_list.lh_Tail;
    g_pubscr_list.lh_TailPred = (struct Node *)&g_pubscr_list.lh_Head;
    if (wb) {
        wb_memset(&g_wb_psn, 0, sizeof(g_wb_psn));
        g_wb_psn.psn_Node.ln_Succ = (struct Node *)&g_pubscr_list.lh_Tail;
        g_wb_psn.psn_Node.ln_Pred = (struct Node *)&g_pubscr_list.lh_Head;
        g_wb_psn.psn_Node.ln_Type = 0;
        g_wb_psn.psn_Node.ln_Name = g_def_pubscr_name;
        g_wb_psn.psn_Screen = wb;
        g_pubscr_list.lh_Head = &g_wb_psn.psn_Node;
        g_pubscr_list.lh_TailPred = &g_wb_psn.psn_Node;
    }
    return &g_pubscr_list;
}

void UnlockPubScreenList(void) { }

struct Screen *NextPubScreen(struct Screen *scr, STRPTR namebuf) {
    struct Screen *wb = intuition_get_wb_screen();
    if (!scr && wb) {
        if (namebuf) wb_strcpy(namebuf, g_def_pubscr_name);
        return wb;
    }
    return NULL;
}

void SetDefaultPubScreen(const char *name) {
    if (name && name[0]) {
        size_t l = wb_strlen(name);
        if (l > 63) l = 63;
        wb_memcpy(g_def_pubscr_name, name, l);
        g_def_pubscr_name[l] = '\0';
    }
}

UWORD SetPubScreenModes(UWORD modes) {
    UWORD old = g_pubscr_modes;
    g_pubscr_modes = modes;
    return old;
}

UWORD PubScreenStatus(struct Screen *scr, UWORD statusFlags) {
    (void)scr; (void)statusFlags;
    return 1; /* success */
}

struct RastPort *ObtainGIRPort(APTR gInfo) {
    if (!gInfo) return NULL;
    struct Screen *wb = intuition_get_wb_screen();
    return wb ? &wb->RastPort : NULL;
}

void ReleaseGIRPort(struct RastPort *rp) {
    (void)rp;
}

void GadgetMouse(struct Gadget *gad, APTR gInfo, WORD *mousePoint) {
    (void)gInfo;
    if (!mousePoint) return;
    mousePoint[0] = gad ? gad->LeftEdge : 0;
    mousePoint[1] = gad ? gad->TopEdge : 0;
}

BOOL PointInImage(ULONG point, const struct Image *image) {
    if (!image) return FALSE;
    WORD px = (WORD)((point >> 16) & 0xFFFFU);
    WORD py = (WORD)(point & 0xFFFFU);
    return (px >= image->LeftEdge && py >= image->TopEdge &&
            px < image->LeftEdge + image->Width &&
            py < image->TopEdge + image->Height);
}

void EraseImage(struct RastPort *rp, const struct Image *image, LONG leftOffset, LONG topOffset) {
    if (!rp || !image) return;
    UBYTE old_fg = rp->FgPen;
    SetAPen(rp, rp->BgPen);
    RectFill(rp,
             leftOffset + image->LeftEdge,
             topOffset + image->TopEdge,
             leftOffset + image->LeftEdge + image->Width - 1,
             topOffset + image->TopEdge + image->Height - 1);
    SetAPen(rp, old_fg);
}

APTR AllocScreenBuffer(struct Screen *sc, struct BitMap *bm, ULONG flags) {
    (void)flags;
    if (!sc) return NULL;
    APTR *sb = (APTR *)wb_zalloc(sizeof(APTR) * 4);
    if (!sb) return NULL;
    sb[0] = bm ? (APTR)bm : (APTR)sc->sc_BitMapPtr;
    return sb;
}

void FreeScreenBuffer(struct Screen *sc, APTR sb) {
    (void)sc;
    if (sb) wb_free(sb);
}

ULONG ChangeScreenBuffer(struct Screen *sc, APTR sb) {
    (void)sc; (void)sb;
    intuition_redraw_all();
    return 1;
}

void ScreenDepth(struct Screen *scr, ULONG flags, APTR reserved) {
    (void)reserved;
    if (!scr) return;
    if (flags & 1U) ScreenToFront(scr);
    else intuition_redraw_all();
}

void ScreenPosition(struct Screen *scr, ULONG flags, LONG x1, LONG y1, LONG x2, LONG y2) {
    (void)flags; (void)x2; (void)y2;
    if (!scr) return;
    scr->LeftEdge = (WORD)x1;
    scr->TopEdge = (WORD)y1;
    intuition_redraw_all();
}

void ScrollWindowRaster(struct Window *win, LONG dx, LONG dy,
                        LONG xMin, LONG yMin, LONG xMax, LONG yMax) {
    if (!win || !win->RPort) return;
    ScrollRaster(win->RPort, dx, dy, xMin, yMin, xMax, yMax);
    intuition_redraw_window(win);
}

void LendMenus(struct Window *fromwindow, struct Window *towindow) {
    (void)fromwindow; (void)towindow;
}

void HelpControl(struct Window *win, ULONG flags) {
    (void)win; (void)flags;
}

void ShowWindow_v46(struct Window *win, struct Window *other) {
    (void)other;
    if (!win) return;
    extern void ShowWindow(struct Window *w);
    ShowWindow(win);
    WindowToFront(win);
    intuition_redraw_window(win);
}

ULONG IntuitionControlA(APTR object, const struct TagItem *tags) {
    extern ULONG win_tb_ictrl_dispatch(APTR obj, const struct TagItem *tg);
    return win_tb_ictrl_dispatch(object, tags);
}
