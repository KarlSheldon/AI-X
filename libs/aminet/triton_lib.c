/* Clean-room triton.library v6.115 (on-disk Amiga Hunk shared library).
 * Exact public triton_lib.fd ABI (35 LVOs: -30..-234).
 * Backed by intuition.library + graphics.library using exact NDK_WA_DUMMY (TAG_USER + 99U).
 * 0 B ROM cost — staged into SYS:Libs/triton.library.
 */
#include "aminet_lib_common.h"

#define NDK_WA_DUMMY     (TAG_USER + 99U)
#define NDK_WA_Left      (NDK_WA_DUMMY + 1U)
#define NDK_WA_Top       (NDK_WA_DUMMY + 2U)
#define NDK_WA_Width     (NDK_WA_DUMMY + 3U)
#define NDK_WA_Height    (NDK_WA_DUMMY + 4U)
#define NDK_WA_IDCMP     (NDK_WA_DUMMY + 7U)
#define NDK_WA_Flags     (NDK_WA_DUMMY + 8U)
#define NDK_WA_Title        (NDK_WA_DUMMY + 0x0BU)
#define NDK_WA_DragBar      (NDK_WA_DUMMY + 0x1FU)
#define NDK_WA_DepthGadget  (NDK_WA_DUMMY + 0x20U)
#define NDK_WA_CloseGadget  (NDK_WA_DUMMY + 0x21U)
#define NDK_WA_Activate     (NDK_WA_DUMMY + 0x26U)
#define NDK_WA_SmartRefresh (NDK_WA_DUMMY + 0x28U)

#define TRTG_PAT         TAG_USER
#define TRTG_OAT2        (TAG_USER + 0x80U)
#define TRWI_Title       (TRTG_PAT + 0x01U)
#define TRWI_Flags       (TRTG_PAT + 0x02U)
#define TRWI_ID          (TRTG_PAT + 0x0BU)
#define TRWI_Dimensions  (TRTG_PAT + 0x0CU)
#define TRAT_ID          (TRTG_OAT2 + 0x16U)
#define TRAT_Value       (TRTG_OAT2 + 0x18U)
#define TRAT_Text        (TRTG_OAT2 + 0x19U)
#define TRAT_Disabled    (TRTG_OAT2 + 0x1AU)
#define TRCA_Name        (TAG_USER + 1U)
#define TRCA_LongName    (TAG_USER + 2U)

#define TRMS_CLOSEWINDOW 1UL
#define TRMS_NEWVALUE    2UL
#define TRMS_ACTION      3UL
#define TRMS_KEYPRESSED  4UL

#define TR_MAX_ATTRS 32

struct TR_Dimensions {
    UWORD trd_Left;
    UWORD trd_Top;
    UWORD trd_Width;
    UWORD trd_Height;
    UWORD trd_Left2;
    UWORD trd_Top2;
    UWORD trd_Width2;
    UWORD trd_Height2;
    BOOL  trd_Zoomed;
};

struct TR_App {
    char  name[48];
    char  longname[64];
    ULONG last_error;
    struct MsgPort *port;
};

struct TR_AttrSlot {
    ULONG id;
    ULONG attr;
    ULONG val;
};

struct TR_Project {
    struct TR_App *trp_App;
    APTR  win;
    ULONG id;
    char  title[64];
    struct TR_AttrSlot attrs[TR_MAX_ATTRS];
};

struct TR_Message {
    struct TR_Project *trm_Project;
    ULONG trm_ID;
    ULONG trm_Class;
    ULONG trm_Data;
    ULONG trm_Code;
    ULONG trm_Qualifier;
    ULONG trm_Seconds;
    ULONG trm_Micros;
    struct TR_App *trm_App;
};

struct tr_EasyStruct {
    ULONG  es_StructSize;
    ULONG  es_Flags;
    STRPTR es_Title;
    STRPTR es_TextFormat;
    STRPTR es_GadgetFormat;
};

static struct Library *g_int = NULL;
static struct Library *g_gfx = NULL;

struct Library *tr_init(struct Library *lib, APTR seg, struct Library *sysbase) {
    (void)seg;
    g_sysbase = sysbase;
    lib->lib_Version = 6;
    lib->lib_Revision = 115;
    g_int = am_OpenLibrary("intuition.library", 36);
    g_gfx = am_OpenLibrary("graphics.library", 36);
    return lib;
}

struct TR_App *c_TR_CreateApp(const struct TagItem *tags) {
    struct TR_App *app = (struct TR_App *)am_AllocMem(sizeof(*app), MEMF_PUBLIC | MEMF_CLEAR);
    if (!app) return NULL;
    CONST_STRPTR nm = (CONST_STRPTR)(uintptr_t)am_tag_get(tags, TRCA_Name, (ULONG)(uintptr_t)"TritonApp");
    CONST_STRPTR lnm = (CONST_STRPTR)(uintptr_t)am_tag_get(tags, TRCA_LongName, (ULONG)(uintptr_t)nm);
    am_strncpy(app->name, nm, sizeof(app->name));
    am_strncpy(app->longname, lnm, sizeof(app->longname));
    am_regs_t r; memset(&r, 0, sizeof(r));
    app->port = (struct MsgPort *)(uintptr_t)__amiga_lvo_call(g_sysbase, -666 /* CreateMsgPort */, &r);
    return app;
}

void c_TR_DeleteApp(struct TR_App *app) {
    if (!app) return;
    if (app->port) {
        am_regs_t r; memset(&r, 0, sizeof(r));
        r.a[0] = (ULONG)(uintptr_t)app->port;
        (void)__amiga_lvo_call(g_sysbase, -672 /* DeleteMsgPort */, &r);
    }
    am_FreeMem(app, sizeof(*app));
}

struct TR_Project *c_TR_OpenProject(struct TR_App *app, const struct TagItem *tags) {
    if (!g_int) g_int = am_OpenLibrary("intuition.library", 36);
    if (!g_int) return NULL;
    struct TR_Project *p = (struct TR_Project *)am_AllocMem(sizeof(*p), MEMF_PUBLIC | MEMF_CLEAR);
    if (!p) return NULL;
    p->trp_App = app;
    p->id = am_tag_get(tags, TRWI_ID, 0);
    CONST_STRPTR title = (CONST_STRPTR)(uintptr_t)am_tag_get(tags, TRWI_Title, (ULONG)(uintptr_t)(app ? app->name : "Triton"));
    am_strncpy(p->title, title, sizeof(p->title));
    ULONG l = 40, t = 40, w = 280, h = 120;
    struct TR_Dimensions *dm = (struct TR_Dimensions *)(uintptr_t)am_tag_get(tags, TRWI_Dimensions, 0);
    if (dm) {
        if (dm->trd_Width >= 64) w = dm->trd_Width;
        if (dm->trd_Height >= 40) h = dm->trd_Height;
        l = dm->trd_Left; t = dm->trd_Top;
    }
    struct TagItem wtags[] = {
        { NDK_WA_Left, l }, { NDK_WA_Top, t }, { NDK_WA_Width, w }, { NDK_WA_Height, h },
        { NDK_WA_Title, (ULONG)(uintptr_t)p->title },
        { NDK_WA_IDCMP, 0x00000200UL | 0x00000040UL | 0x00200000UL }, /* CLOSEWINDOW|GADGETUP|VANILLAKEY */
        { NDK_WA_CloseGadget, TRUE },
        { NDK_WA_DragBar, TRUE },
        { NDK_WA_DepthGadget, TRUE },
        { NDK_WA_Activate, FALSE },
        { TAG_DONE, 0 }
    };
    am_regs_t r; memset(&r, 0, sizeof(r));
    r.a[0] = 0; r.a[1] = (ULONG)(uintptr_t)wtags;
    p->win = (APTR)(uintptr_t)__amiga_lvo_call(g_int, -606 /* OpenWindowTagList */, &r);
    if (!p->win) {
        if (app) app->last_error = 2;
        am_FreeMem(p, sizeof(*p));
        return NULL;
    }
    return p;
}

void c_TR_CloseProject(struct TR_Project *p) {
    if (!p) return;
    if (p->win && g_int) {
        am_regs_t r; memset(&r, 0, sizeof(r));
        r.a[0] = (ULONG)(uintptr_t)p->win;
        (void)__amiga_lvo_call(g_int, -72 /* CloseWindow */, &r);
    }
    am_FreeMem(p, sizeof(*p));
}

LONG c_TR_FirstOccurance(ULONG ch, CONST_STRPTR str) {
    if (!str) return -1;
    char target = (char)(ch & 0xFFU);
    for (LONG i = 0; str[i]; i++) if (str[i] == target) return i;
    return -1;
}

LONG c_TR_NumOccurances(ULONG ch, CONST_STRPTR str) {
    if (!str) return 0;
    char target = (char)(ch & 0xFFU);
    LONG cnt = 0;
    for (LONG i = 0; str[i]; i++) if (str[i] == target) cnt++;
    return cnt;
}

CONST_STRPTR c_TR_GetErrorString(ULONG num) {
    switch (num) {
        case 0: return "No error";
        case 1: return "Out of memory";
        case 2: return "Could not open window";
        case 3: return "Could not lock screen";
        default: return "Triton error";
    }
}

void c_TR_SetAttribute(struct TR_Project *p, ULONG id, ULONG attr, ULONG val) {
    if (!p) return;
    int free_i = -1;
    for (int i = 0; i < TR_MAX_ATTRS; i++) {
        if (p->attrs[i].id == id && p->attrs[i].attr == attr) { p->attrs[i].val = val; return; }
        if (p->attrs[i].attr == 0 && free_i < 0) free_i = i;
    }
    if (free_i >= 0) { p->attrs[free_i].id = id; p->attrs[free_i].attr = attr; p->attrs[free_i].val = val; }
}

ULONG c_TR_GetAttribute(struct TR_Project *p, ULONG id, ULONG attr) {
    if (!p) return 0;
    for (int i = 0; i < TR_MAX_ATTRS; i++) {
        if (p->attrs[i].id == id && p->attrs[i].attr == attr) return p->attrs[i].val;
    }
    return 0;
}

ULONG c_TR_EasyRequest(struct TR_App *app, CONST_STRPTR body, CONST_STRPTR gads, const struct TagItem *tags) {
    (void)tags;
    if (!g_int) g_int = am_OpenLibrary("intuition.library", 36);
    if (!g_int) return 0;
    struct tr_EasyStruct es;
    es.es_StructSize = sizeof(es);
    es.es_Flags = 0;
    es.es_Title = app ? app->longname : "Triton";
    es.es_TextFormat = (STRPTR)body;
    es.es_GadgetFormat = (STRPTR)gads;
    am_regs_t r; memset(&r, 0, sizeof(r));
    r.a[1] = (ULONG)(uintptr_t)&es;
    return __amiga_lvo_call(g_int, -588 /* EasyRequestArgs */, &r);
}

struct TR_Message *c_TR_CreateMsg(struct TR_App *app) {
    struct TR_Message *m = (struct TR_Message *)am_AllocMem(sizeof(*m), MEMF_PUBLIC | MEMF_CLEAR);
    if (m) m->trm_App = app;
    return m;
}
struct TR_Message *c_TR_GetMsg(struct TR_App *app) { (void)app; return NULL; }
void c_TR_ReplyMsg(struct TR_Message *m) { if (m) am_FreeMem(m, sizeof(*m)); }
ULONG c_TR_Wait(struct TR_App *app, ULONG bits) {
    (void)app;
    if (!bits) return 0;
    am_regs_t r; memset(&r, 0, sizeof(r));
    r.d[0] = bits;
    return __amiga_lvo_call(g_sysbase, -318 /* Wait */, &r);
}
void c_TR_CloseWindowSafely(APTR win) {
    if (!win || !g_int) return;
    am_regs_t r; memset(&r, 0, sizeof(r));
    r.a[0] = (ULONG)(uintptr_t)win;
    (void)__amiga_lvo_call(g_int, -72 /* CloseWindow */, &r);
}
ULONG c_TR_GetLastError(struct TR_App *app) { return app ? app->last_error : 0; }
APTR c_TR_ObtainWindow(struct TR_Project *p) { return p ? p->win : NULL; }
void c_TR_ReleaseWindow(APTR win) { (void)win; }
ULONG c_TR_FrameBorderWidth(struct TR_Project *p, ULONG type) { (void)p; (void)type; return 2; }
ULONG c_TR_FrameBorderHeight(struct TR_Project *p, ULONG type) { (void)p; (void)type; return 2; }
ULONG c_TR_TextWidth(struct TR_Project *p, CONST_STRPTR txt, ULONG flags) {
    (void)p; (void)flags; return txt ? (am_strlen(txt) * 8U) : 0;
}
ULONG c_TR_TextHeight(struct TR_Project *p, CONST_STRPTR txt, ULONG flags) {
    (void)p; (void)txt; (void)flags; return 8;
}
void c_TR_PrintText(struct TR_Project *p, APTR rp, CONST_STRPTR txt, ULONG x, ULONG y, ULONG w, ULONG flags) {
    (void)p; (void)w; (void)flags;
    if (!g_gfx || !rp || !txt) return;
    am_regs_t r; memset(&r, 0, sizeof(r));
    r.a[1] = (ULONG)(uintptr_t)rp; r.d[0] = x; r.d[1] = y;
    (void)__amiga_lvo_call(g_gfx, -240 /* Move */, &r);
    memset(&r, 0, sizeof(r));
    r.a[1] = (ULONG)(uintptr_t)rp; r.a[0] = (ULONG)(uintptr_t)txt; r.d[0] = am_strlen(txt);
    (void)__amiga_lvo_call(g_gfx, -60 /* Text */, &r);
}
ULONG c_TR_GetPen(struct TR_Project *p, ULONG ptype, ULONG pdata) { (void)p; (void)ptype; (void)pdata; return 1; }
ULONG c_tr_zero(void) { return 0; }
void  c_tr_noop(void) {}

AMINET_LIB_BASE_STUBS(tr, "tr_init")
LVO_FN2(lvo_tr_openp,   c_TR_OpenProject,       "%a1", "%a0")
LVO_FN1(lvo_tr_closep,  c_TR_CloseProject,      "%a0")
LVO_FN2(lvo_tr_first,   c_TR_FirstOccurance,    "%d0", "%a0")
LVO_FN2(lvo_tr_num,     c_TR_NumOccurances,     "%d0", "%a0")
LVO_FN1(lvo_tr_errstr,  c_TR_GetErrorString,    "%d0")
LVO_FN4(lvo_tr_seta,    c_TR_SetAttribute,      "%a0", "%d0", "%d1", "%d2")
LVO_FN3(lvo_tr_geta,    c_TR_GetAttribute,      "%a0", "%d0", "%d1")
LVO_FN0(lvo_tr_noop,    c_tr_noop)
LVO_FN0(lvo_tr_zero,    c_tr_zero)
LVO_FN4(lvo_tr_easy,    c_TR_EasyRequest,       "%a1", "%a2", "%a3", "%a0")
LVO_FN1(lvo_tr_capp,    c_TR_CreateApp,         "%a1")
LVO_FN1(lvo_tr_dapp,    c_TR_DeleteApp,         "%a1")
LVO_FN1(lvo_tr_gmsg,    c_TR_GetMsg,            "%a1")
LVO_FN1(lvo_tr_rmsg,    c_TR_ReplyMsg,          "%a1")
LVO_FN2(lvo_tr_wait,    c_TR_Wait,              "%a1", "%d0")
LVO_FN1(lvo_tr_cwsafe,  c_TR_CloseWindowSafely, "%a0")
LVO_FN1(lvo_tr_lasterr, c_TR_GetLastError,      "%a1")
LVO_FN1(lvo_tr_obtwin,  c_TR_ObtainWindow,      "%a0")
LVO_FN1(lvo_tr_relwin,  c_TR_ReleaseWindow,     "%a0")
LVO_FN2(lvo_tr_fbw,     c_TR_FrameBorderWidth,  "%a0", "%d0")
LVO_FN2(lvo_tr_fbh,     c_TR_FrameBorderHeight, "%a0", "%d0")
LVO_FN3(lvo_tr_tw,      c_TR_TextWidth,         "%a0", "%a2", "%d0")
LVO_FN3(lvo_tr_th,      c_TR_TextHeight,        "%a0", "%a2", "%d0")
LVO_FN7(lvo_tr_ptxt,    c_TR_PrintText,         "%a0", "%a1", "%a2", "%d1", "%d2", "%d3", "%d0")
LVO_FN3(lvo_tr_gpen,    c_TR_GetPen,            "%a0", "%d0", "%d1")
LVO_FN1(lvo_tr_cmsg,    c_TR_CreateMsg,         "%a1")

static const APTR g_tr_functable[] = {
    (APTR)_tr_open_entry,
    (APTR)_tr_close_entry,
    (APTR)_tr_expunge_entry,
    (APTR)_tr_extfunc_entry,
    (APTR)lvo_tr_openp,   /* -30 */
    (APTR)lvo_tr_closep,  /* -36 */
    (APTR)lvo_tr_first,   /* -42 */
    (APTR)lvo_tr_num,     /* -48 */
    (APTR)lvo_tr_errstr,  /* -54 */
    (APTR)lvo_tr_seta,    /* -60 */
    (APTR)lvo_tr_geta,    /* -66 */
    (APTR)lvo_tr_noop,    /* -72 TR_LockProject */
    (APTR)lvo_tr_noop,    /* -78 TR_UnlockProject */
    (APTR)lvo_tr_zero,    /* -84 TR_AutoRequest */
    (APTR)lvo_tr_easy,    /* -90 TR_EasyRequest */
    (APTR)lvo_tr_capp,    /* -96 */
    (APTR)lvo_tr_dapp,    /* -102 */
    (APTR)lvo_tr_gmsg,    /* -108 */
    (APTR)lvo_tr_rmsg,    /* -114 */
    (APTR)lvo_tr_wait,    /* -120 */
    (APTR)lvo_tr_cwsafe,  /* -126 */
    (APTR)lvo_tr_lasterr, /* -132 */
    (APTR)lvo_tr_zero,    /* -138 TR_LockScreen */
    (APTR)lvo_tr_noop,    /* -144 TR_UnlockScreen */
    (APTR)lvo_tr_obtwin,  /* -150 */
    (APTR)lvo_tr_relwin,  /* -156 */
    (APTR)lvo_tr_zero,    /* -162 TR_SendMessage */
    (APTR)lvo_tr_zero,    /* -168 TR_AddClass */
    (APTR)lvo_tr_noop,    /* -174 TR_DrawFrame */
    (APTR)lvo_tr_fbw,     /* -180 */
    (APTR)lvo_tr_fbh,     /* -186 */
    (APTR)lvo_tr_tw,      /* -192 */
    (APTR)lvo_tr_th,      /* -198 */
    (APTR)lvo_tr_ptxt,    /* -204 */
    (APTR)lvo_tr_gpen,    /* -210 */
    (APTR)lvo_tr_zero,    /* -216 TR_DoMethod */
    (APTR)lvo_tr_zero,    /* -222 TR_DoMethodClass */
    (APTR)lvo_tr_noop,    /* -228 TR_AreaFill */
    (APTR)lvo_tr_cmsg,    /* -234 */
    (APTR)-1
};

AMINET_LIB_ROMTAG(tr, "triton.library", "triton 6.115 (Clean-Room)", 6)
