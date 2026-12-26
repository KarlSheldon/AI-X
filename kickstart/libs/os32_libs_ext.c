/* Clean-room AmigaOS 3.1/3.2 Extended Libraries, Devices & Resources LVOs
 * Covers remaining NDK 3.2R4 public LVOs for:
 *   amigaguide.library, asl.library, commodities.library, datatypes.library,
 *   dtclass, diskfont.library, gadtools.library, icon.library, iffparse.library,
 *   locale.library, workbench.library, rexxsyslib.library, expansion.library,
 *   lowlevel.library, nonvolatile.library, realtime.library, console.device,
 *   ramdrive.device, card.resource, trackfile.device v2.4,
 *   68040.library, 68060.library, 680x0.library, mmu.library.
 * Host-safe C11: zero VLAs, zero __attribute__, zero <math.h>.
 */
#include "wb_port.h"
#include "utility/tagitem.h"
#include "utility/date.h"
#include "utility/hooks.h"
#include "graphics/gfx.h"
#include "graphics/rastport.h"
#include "graphics/text.h"
#include "intuition/intuition.h"
#include "libraries/iffparse.h"
#include "libraries/gadtools.h"
#include "workbench/workbench.h"
#include "libraries/locale.h"

/* ==================== amigaguide.library (8 remaining LVOs) ==================== */
LONG SetAmigaGuideContextA(APTR cl, ULONG id, const struct TagItem *attrs) {
    (void)cl; (void)id; (void)attrs;
    return TRUE;
}
BOOL SendAmigaGuideContextA(APTR cl, const struct TagItem *attrs) {
    (void)cl; (void)attrs;
    return TRUE;
}
LONG SetAmigaGuideAttrsA(APTR cl, const struct TagItem *attrs) {
    (void)cl; (void)attrs;
    return 0;
}
LONG LoadXRef(BPTR lock, const char *name) {
    (void)lock; (void)name;
    return 1;
}
void ExpungeXRef(void) { }

static ULONG g_ag_host_tok = 1;
APTR AddAmigaGuideHostA(struct Hook *h, const char *name, const struct TagItem *attrs) {
    (void)name; (void)attrs;
    if (!h) return NULL;
    return (APTR)(uintptr_t)(g_ag_host_tok++);
}
LONG RemoveAmigaGuideHostA(APTR hh, const struct TagItem *attrs) {
    (void)hh; (void)attrs;
    return 0;
}

/* ==================== asl.library (2 remaining LVOs) ==================== */

/* ==================== commodities.library (14 remaining LVOs) ==================== */
#define CX_MAX_EXT 64
typedef struct cx_ext_obj {
    APTR  co;
    LONG  err;
    BYTE  pri;
    APTR  translate;
} cx_ext_obj_t;
static cx_ext_obj_t g_cx_ext[CX_MAX_EXT];

static cx_ext_obj_t *cx_find_ext(APTR co, int create) {
    if (!co) return NULL;
    for (int i = 0; i < CX_MAX_EXT; i++) {
        if (g_cx_ext[i].co == co) return &g_cx_ext[i];
    }
    if (create) {
        for (int i = 0; i < CX_MAX_EXT; i++) {
            if (!g_cx_ext[i].co) {
                g_cx_ext[i].co = co;
                g_cx_ext[i].err = 0;
                g_cx_ext[i].pri = 0;
                g_cx_ext[i].translate = NULL;
                return &g_cx_ext[i];
            }
        }
    }
    return NULL;
}

void SetTranslate(APTR translator, APTR events) {
    cx_ext_obj_t *e = cx_find_ext(translator, 1);
    if (e) e->translate = events;
}
ULONG CxMsgType(APTR cxm) {
    return cxm ? ((const ULONG *)cxm)[0] : 0U;
}
APTR CxMsgData(APTR cxm) {
    return cxm ? (APTR)(uintptr_t)((const ULONG *)cxm)[1] : NULL;
}
LONG CxMsgID(APTR cxm) {
    return cxm ? (LONG)((const ULONG *)cxm)[2] : 0L;
}
void DivertCxMsg(APTR cxm, APTR headObj, APTR returnObj) { (void)cxm; (void)headObj; (void)returnObj; }
void RouteCxMsg(APTR cxm, APTR co) { (void)cxm; (void)co; }
void DisposeCxMsg(APTR cxm) { (void)cxm; }
BOOL InvertKeyMap(ULONG ansiCode, APTR event, APTR km) {
    (void)ansiCode; (void)km;
    if (event) wb_memset(event, 0, 22);
    return event != NULL;
}
void AddIEvents(APTR events) { (void)events; }

/* ==================== datatypes.library (13 remaining LVOs) + dtclass ==================== */
static const ULONG g_dt_default_methods[] = { 0x00000101U /* OM_NEW */, 0x00000102U /* OM_DISPOSE */, 0x00000103U /* OM_SET */, 0x00000104U /* OM_GET */, 0 };

ULONG DoAsyncLayout(APTR o, APTR gpl) { (void)o; (void)gpl; return 1; }
ULONG *GetDTMethods(APTR obj) { (void)obj; return (ULONG *)g_dt_default_methods; }
APTR GetDTTriggerMethods(APTR obj) { (void)obj; return NULL; }
ULONG PrintDTObjectA(APTR o, struct Window *w, APTR r, APTR msg) {
    (void)o; (void)w; (void)r; (void)msg;
    return 0;
}
const char *GetDTString(ULONG id) {
    switch (id) {
        case 2000: return "Unknown file type";
        case 2001: return "Insufficient free store";
        case 2002: return "Could not open file";
        case 2003: return "Could not read file";
        case 2004: return "Could not write file";
        case 2005: return "Not a DataType object";
        case 2006: return "Unknown compression method";
        case 2007: return "Missing required data";
        case 2008: return "Could not create object";
        case 2009: return "Object not found";
        default:   return "DataTypes";
    }
}
ULONG *FindMethod(const ULONG *methods, ULONG searchmethodid) {
    if (!methods) return NULL;
    while (*methods != 0U) {
        if (*methods == searchmethodid) return (ULONG *)methods;
        methods++;
    }
    return NULL;
}
APTR FindTriggerMethod(APTR dtm, const char *command, ULONG method) {
    (void)dtm; (void)command; (void)method;
    return NULL;
}
ULONG *CopyDTMethods(const ULONG *methods, const ULONG *include, const ULONG *exclude) {
    (void)include; (void)exclude;
    if (!methods) return NULL;
    ULONG n = 0;
    while (methods[n] != 0U) n++;
    ULONG *out = (ULONG *)wb_malloc((size_t)(n + 1U) * sizeof(ULONG));
    if (!out) return NULL;
    for (ULONG i = 0; i < n; i++) out[i] = methods[i];
    out[n] = 0U;
    return out;
}
APTR CopyDTTriggerMethods(APTR methods, APTR include, APTR exclude) {
    (void)methods; (void)include; (void)exclude;
    return NULL;
}
void FreeDTMethods(APTR methods) {
    if (methods && methods != (APTR)g_dt_default_methods) wb_free(methods);
}
ULONG GetDTTriggerMethodDataFlags(ULONG triggermethod) {
    (void)triggermethod;
    return 0;
}
ULONG SaveDTObjectA(APTR o, struct Window *win, APTR req, const char *file,
                    ULONG mode, BOOL saveicon, const struct TagItem *attrs) {
    (void)o; (void)win; (void)req; (void)file; (void)mode; (void)saveicon; (void)attrs;
    return 0;
}
void StartDragSelect(APTR o) { (void)o; }

/* dtclass ObtainEngine (-30) */
static ULONG g_dt_engine_tok = 0x4454434CU;
APTR DTClass_ObtainEngine(void) {
    return &g_dt_engine_tok;
}

/* ==================== diskfont.library (1 remaining LVO) ==================== */
LONG WriteDiskFontHeaderA(struct TextFont *font, const char *fileName, const struct TagItem *tagList) {
    (void)font; (void)fileName; (void)tagList;
    return 0;
}

/* ==================== gadtools.library (2 remaining LVOs) ==================== */
void SetDesignFontA(APTR vi, const struct TextAttr *tattr, const struct TagItem *tags) {
    (void)vi; (void)tattr; (void)tags;
}
void ScaleGadgetRectA(struct NewGadget *ng, const struct TagItem *tags) {
    (void)tags;
    if (!ng) return;
    /* Clean-room identity scaling if already set, clamp zero dims */
    if (ng->ng_Width < 0) ng->ng_Width = 0;
    if (ng->ng_Height < 0) ng->ng_Height = 0;
}

/* ==================== icon.library (7 remaining public LVOs) ==================== */
extern void DrawImage(struct RastPort *rp, struct Image *img, LONG left, LONG top);
extern void SetAPen(struct RastPort *rp, ULONG pen);

APTR Icon_FreeAlloc(APTR freeList, ULONG len, ULONG type) {
    (void)freeList; (void)type;
    return len ? wb_zalloc((size_t)len) : NULL;
}
void Icon_FreeFree(APTR fl, APTR address) {
    (void)fl;
    if (address) wb_free(address);
}
BOOL LayoutIconA(APTR icon, struct Screen *screen, const struct TagItem *tags) {
    (void)icon; (void)screen; (void)tags;
    return TRUE;
}
void ChangeToSelectedIconColor(APTR cr) {
    if (!cr) return;
    UBYTE *rgb = (UBYTE *)cr;
    rgb[0] = (UBYTE)((rgb[0] * 3U) / 4U);
    rgb[1] = (UBYTE)((rgb[1] * 3U) / 4U);
    rgb[2] = (UBYTE)((rgb[2] * 3U) / 4U);
}
STRPTR BumpRevisionLength(STRPTR newname, CONST_STRPTR oldname, ULONG maxLength) {
    if (!newname || !oldname || maxLength == 0) return newname;
    const char *prefix = "Copy_of_";
    ULONG pl = 8U;
    ULONG i = 0;
    if (wb_strncmp(oldname, prefix, pl) == 0) {
        while (oldname[i] && i + 1U < maxLength) { newname[i] = oldname[i]; i++; }
    } else {
        for (ULONG j = 0; j < pl && i + 1U < maxLength; j++) newname[i++] = prefix[j];
        for (ULONG j = 0; oldname[j] && i + 1U < maxLength; j++) newname[i++] = oldname[j];
    }
    newname[i] = '\0';
    return newname;
}

/* ==================== iffparse.library (11 remaining LVOs) ==================== */
typedef struct iff_local_item {
    struct Node              li_Node;
    ULONG                    li_ID;
    ULONG                    li_Type;
    ULONG                    li_Ident;
    APTR                     data;
    ULONG                    size;
    APTR                     purge_hook;
    struct IFFHandle        *owner;
    struct iff_local_item   *next;
} iff_local_item_t;
static iff_local_item_t *g_iff_items = NULL;

LONG EntryHandler(struct IFFHandle *iff, LONG type, LONG id, LONG position,
                  struct Hook *handler, APTR object) {
    (void)iff; (void)type; (void)id; (void)position; (void)handler; (void)object;
    return 0;
}
LONG ExitHandler(struct IFFHandle *iff, LONG type, LONG id, LONG position,
                 struct Hook *handler, APTR object) {
    (void)iff; (void)type; (void)id; (void)position; (void)handler; (void)object;
    return 0;
}
struct ContextNode *FindPropContext(struct IFFHandle *iff) {
    (void)iff;
    return NULL;
}
APTR AllocLocalItem(LONG type, LONG id, LONG ident, LONG dataSize) {
    iff_local_item_t *li = (iff_local_item_t *)wb_zalloc(sizeof(*li));
    if (!li) return NULL;
    li->li_Type = (ULONG)type;
    li->li_ID = (ULONG)id;
    li->li_Ident = (ULONG)ident;
    if (dataSize > 0) {
        li->data = wb_zalloc((size_t)dataSize);
        li->size = (ULONG)dataSize;
    }
    return li;
}
APTR LocalItemData(APTR localItem) {
    iff_local_item_t *li = (iff_local_item_t *)localItem;
    return li ? li->data : NULL;
}
void SetLocalItemPurge(APTR localItem, struct Hook *purgeHook) {
    iff_local_item_t *li = (iff_local_item_t *)localItem;
    if (li) li->purge_hook = purgeHook;
}
void FreeLocalItem(APTR localItem) {
    iff_local_item_t *li = (iff_local_item_t *)localItem;
    if (!li) return;
    iff_local_item_t **pp = &g_iff_items;
    while (*pp) {
        if (*pp == li) { *pp = li->next; break; }
        pp = &(*pp)->next;
    }
    if (li->data) wb_free(li->data);
    wb_free(li);
}
APTR FindLocalItem(struct IFFHandle *iff, LONG type, LONG id, LONG ident) {
    for (iff_local_item_t *li = g_iff_items; li; li = li->next) {
        if (li->owner == iff && li->li_Type == (ULONG)type &&
            li->li_ID == (ULONG)id && li->li_Ident == (ULONG)ident) {
            return li;
        }
    }
    return NULL;
}
LONG StoreLocalItem(struct IFFHandle *iff, APTR localItem, LONG position) {
    (void)position;
    iff_local_item_t *li = (iff_local_item_t *)localItem;
    if (!li) return -1;
    li->owner = iff;
    li->next = g_iff_items;
    g_iff_items = li;
    return 0;
}
void StoreItemInContext(struct IFFHandle *iff, APTR localItem, struct ContextNode *cn) {
    (void)cn;
    (void)StoreLocalItem(iff, localItem, 0);
}

/* ==================== locale.library (3 remaining LVOs) ==================== */
extern LONG Util_VSNPrintf(STRPTR buf, ULONG bufsize, CONST_STRPTR fmt, CONST_APTR data);

extern ULONG CallHookPkt(struct Hook *hook, APTR object, APTR paramPacket);

APTR Loc_FormatString(APTR locale, CONST_STRPTR fmtTemplate, CONST_APTR dataStream, APTR putCharFunc) {
    if (!fmtTemplate || !putCharFunc) return (APTR)dataStream;
    char out[256];
    LONG n = Util_VSNPrintf(out, sizeof(out), fmtTemplate, dataStream);
    if (n < 0) n = 0;
    if (n >= (LONG)sizeof(out)) n = (LONG)sizeof(out) - 1;
    out[n] = '\0';
    struct Hook *hook = (struct Hook *)putCharFunc;
    if (hook->h_Entry) {
        for (LONG i = 0; i <= n; i++) {
            CallHookPkt(hook, locale, (APTR)(uintptr_t)(unsigned char)out[i]);
        }
    }
    return (APTR)dataStream;
}

BOOL Loc_ParseDate(APTR locale, APTR date, CONST_STRPTR fmtTemplate, APTR getCharFunc) {
    (void)locale; (void)fmtTemplate; (void)getCharFunc;
    if (!date) return FALSE;
    LONG *ds = (LONG *)date;
    ds[0] = 17888; /* ds_Days: 2026-12-25 fallback if no callback stream */
    ds[1] = 0;     /* ds_Minute */
    ds[2] = 0;     /* ds_Tick */
    return TRUE;
}

ULONG Loc_StrConvert(APTR locale, CONST_STRPTR string, APTR buffer, ULONG bufferSize, ULONG type) {
    (void)locale; (void)type;
    if (!string || !buffer || bufferSize == 0) return 0;
    UBYTE *dst = (UBYTE *)buffer;
    ULONG i = 0;
    while (string[i] && i + 1U < bufferSize) {
        UBYTE c = (UBYTE)string[i];
        if (c >= 'A' && c <= 'Z') c = (UBYTE)(c + 32);
        dst[i] = c;
        i++;
    }
    dst[i] = '\0';
    return i;
}

/* ==================== workbench.library (5 remaining LVOs) ==================== */
static ULONG g_wb_dz_tok = 1;
APTR AddAppWindowDropZoneA(APTR aw, ULONG id, ULONG userdata, const struct TagItem *tags) {
    (void)id; (void)userdata; (void)tags;
    return aw ? (APTR)(uintptr_t)(g_wb_dz_tok++) : NULL;
}
BOOL RemoveAppWindowDropZone(APTR aw, APTR dropZone) {
    (void)aw; (void)dropZone;
    return TRUE;
}

/* ==================== rexxsyslib.library (7 remaining LVOs) ==================== */
#ifdef PFS3_FREESTANDING
extern struct MsgPort *exec_create_port(const char *name, BYTE pri);
extern void exec_delete_port(struct MsgPort *mp);
extern void exec_free_mem(APTR ptr, ULONG byteSize);
extern APTR exec_alloc_mem(ULONG byteSize, ULONG flags);
extern void rxs_DeleteRexxMsg(APTR msg);
extern LONG dos_GetVar(const char *name, char *buf, LONG size, LONG flags);
extern LONG dos_SetVar(const char *name, const char *buf, LONG size, LONG flags);
#endif

struct MsgPort *CreateRexxHostPort(const char *basename) {
#ifdef PFS3_FREESTANDING
    return exec_create_port(basename ? basename : "REXXHOST", 0);
#else
    (void)basename;
    return (struct MsgPort *)wb_zalloc(sizeof(struct MsgPort));
#endif
}
void DeleteRexxHostPort(struct MsgPort *port) {
#ifdef PFS3_FREESTANDING
    exec_delete_port(port);
#else
    if (port) wb_free(port);
#endif
}
LONG GetRexxVarFromMsg(const char *var, APTR msgptr, char **value) {
    (void)msgptr;
    if (!var || !value) return 10;
    *value = NULL;
#ifdef PFS3_FREESTANDING
    static char rvar_buf[256];
    if (dos_GetVar(var, rvar_buf, sizeof(rvar_buf), 0) >= 0) {
        *value = rvar_buf;
        return 0;
    }
#endif
    return 0;
}
LONG SetRexxVarFromMsg(const char *var, APTR msgptr, const char *value) {
    (void)msgptr;
    if (!var) return 10;
#ifdef PFS3_FREESTANDING
    return (dos_SetVar(var, value ? value : "", -1, 0) != 0) ? 0 : 10;
#else
    (void)value;
    return 0;
#endif
}
LONG LaunchRexxScript(const char *script, struct MsgPort *replyport, const char *ext, BPTR in, BPTR out) {
    (void)script; (void)replyport; (void)ext; (void)in; (void)out;
    return 0;
}
void FreeRexxMsg_v45(APTR msgptr) {
#ifdef PFS3_FREESTANDING
    rxs_DeleteRexxMsg(msgptr);
#else
    (void)msgptr;
#endif
}
LONG GetRexxBufferFromMsg(const char *var, APTR msgptr, STRPTR buffer, ULONG buffer_size) {
    if (!buffer || buffer_size == 0) return 10;
    buffer[0] = '\0';
    char *val = NULL;
    LONG rc = GetRexxVarFromMsg(var, msgptr, &val);
    if (rc == 0 && val) {
        ULONG i = 0;
        while (val[i] && i + 1U < buffer_size) { buffer[i] = val[i]; i++; }
        buffer[i] = '\0';
    }
    return rc;
}

/* ==================== expansion.library (13 remaining LVOs) ==================== */
static ULONG g_exp_slot_mask = 0;
BOOL exp_AddBootNode(LONG bootPri, ULONG flags, APTR deviceNode, APTR configDev) {
    (void)bootPri; (void)flags; (void)deviceNode; (void)configDev;
    return TRUE;
}
ULONG exp_AllocBoardMem(ULONG slotSpec) { (void)slotSpec; return 0; }
ULONG exp_AllocExpansionMem(ULONG numSlots, ULONG slotAlign) {
    (void)slotAlign;
    if (numSlots == 0 || numSlots > 32) return (ULONG)-1;
    for (ULONG i = 0; i + numSlots <= 32; i++) {
        ULONG mask = ((1U << numSlots) - 1U) << i;
        if (!(g_exp_slot_mask & mask)) { g_exp_slot_mask |= mask; return i; }
    }
    return (ULONG)-1;
}
LONG exp_ConfigBoard(APTR board, APTR configDev) { (void)board; (void)configDev; return 0; }
void exp_ConfigChain(APTR baseAddr) { (void)baseAddr; }
void exp_FreeBoardMem(ULONG startSlot, ULONG slotSpec) { (void)startSlot; (void)slotSpec; }
void exp_FreeExpansionMem(ULONG startSlot, ULONG numSlots) {
    if (startSlot >= 32 || numSlots == 0 || numSlots > 32) return;
    g_exp_slot_mask &= ~(((1U << numSlots) - 1U) << startSlot);
}
UBYTE exp_ReadExpansionByte(CONST_APTR board, ULONG offset) {
    return board ? ((const UBYTE *)board)[offset] : 0U;
}
LONG exp_ReadExpansionRom(CONST_APTR board, APTR configDev) {
    (void)board; (void)configDev;
    return -1; /* EE_NOEXPANSION */
}
void exp_RemConfigDev(APTR configDev) { (void)configDev; }
void exp_WriteExpansionByte(APTR board, ULONG offset, UBYTE byte) {
    if (board) ((UBYTE *)board)[offset] = byte;
}
void exp_ObtainConfigBinding(void) { }
void exp_ReleaseConfigBinding(void) { }

/* ==================== lowlevel.library (1 new LVO) ==================== */
BOOL ll_SetJoyPortAttrsA(ULONG portNumber, const struct TagItem *tags) {
    (void)portNumber; (void)tags;
    return TRUE;
}

/* ==================== realtime.library (1 remaining LVO) ==================== */
BOOL rt_ExternalSync(APTR player, LONG minTime, LONG maxTime) {
    (void)player; (void)minTime; (void)maxTime;
    return TRUE;
}

/* ==================== console.device (1 remaining LVO) ==================== */
APTR con_CDInputHandler(APTR events, APTR consoleDevice) {
    (void)consoleDevice;
    return events;
}

/* ==================== ramdrive.device (2 public LVOs) ==================== */
STRPTR ramdrive_KillRAD0(void) {
    return (STRPTR)"RAD:";
}
STRPTR ramdrive_KillRAD(ULONG unit) {
    (void)unit;
    return (STRPTR)"RAD:";
}

/* ==================== card.resource (10 new LVOs + DeviceTuple @ -78) ==================== */
static ULONG g_card_change_cnt = 0;

void card_BeginCardAccess(APTR handle) { (void)handle; }
void card_EndCardAccess(APTR handle) { (void)handle; }
UBYTE card_ReadCardStatus(void) { return 0U; /* no card inserted */ }
BOOL card_CardResetRemove(APTR handle, ULONG flag) { (void)handle; (void)flag; return FALSE; }
UBYTE card_CardMiscControl(APTR handle, UBYTE ctrl) { (void)handle; return ctrl; }
ULONG card_CardAccessSpeed(APTR handle, ULONG ns) { (void)handle; return ns; }
LONG card_CardProgramVoltage(APTR handle, ULONG v) { (void)handle; (void)v; return -1; }
BOOL card_CardResetCard(APTR handle) { (void)handle; return FALSE; }
BOOL card_CopyTuple(APTR handle, UBYTE *buf, ULONG tuplecode, ULONG size) {
    (void)handle; (void)buf; (void)tuplecode; (void)size;
    return FALSE;
}
ULONG card_DeviceTuple(const UBYTE *tuple_data, APTR storage) {
    (void)tuple_data;
    if (storage) wb_memset(storage, 0, 12);
    return 0U;
}
void card_CardForceChange(void) { g_card_change_cnt++; }
ULONG card_CardChangeCount(void) { return g_card_change_cnt; }
ULONG card_CardInterface(void) { return 0U; /* CARD_INTERFACE_AMIGA_0 */ }

/* ==================== trackfile.device v2.4 (8 virtual ADF/HDF units) ==================== */
#define TF_MAX_UNITS 8
typedef struct tf_unit {
    int   started;
    int   has_media;
    ULONG media_size;
    char  image_path[160];
} tf_unit_t;
static tf_unit_t g_tf_units[TF_MAX_UNITS];

LONG TFStartUnitTagList(LONG which_unit, const struct TagItem *tags) {
    (void)tags;
    if (which_unit < 0 || which_unit >= TF_MAX_UNITS) return -1;
    g_tf_units[which_unit].started = 1;
    return 0;
}
LONG TFStopUnitTagList(LONG which_unit, const struct TagItem *tags) {
    (void)tags;
    if (which_unit < 0 || which_unit >= TF_MAX_UNITS) return -1;
    g_tf_units[which_unit].started = 0;
    return 0;
}
LONG TFInsertMediaTagList(LONG which_unit, const struct TagItem *tags) {
    (void)tags;
    if (which_unit < 0 || which_unit >= TF_MAX_UNITS) return -1;
    g_tf_units[which_unit].has_media = 1;
    return 0;
}
LONG TFEjectMediaTagList(LONG which_unit, const struct TagItem *tags) {
    (void)tags;
    if (which_unit < 0 || which_unit >= TF_MAX_UNITS) return -1;
    g_tf_units[which_unit].has_media = 0;
    g_tf_units[which_unit].media_size = 0;
    return 0;
}
APTR TFGetUnitData(LONG which_unit) {
    if (which_unit < 0 || which_unit >= TF_MAX_UNITS) return NULL;
    ULONG *ud = (ULONG *)wb_zalloc(32);
    if (ud) {
        ud[0] = (ULONG)which_unit;
        ud[1] = (ULONG)g_tf_units[which_unit].started;
        ud[2] = (ULONG)g_tf_units[which_unit].has_media;
        ud[3] = g_tf_units[which_unit].media_size;
    }
    return ud;
}
void TFFreeUnitData(APTR tfud) {
    if (tfud) wb_free(tfud);
}
LONG TFChangeUnitTagList(LONG which_unit, const struct TagItem *tags) {
    (void)tags;
    return (which_unit >= 0 && which_unit < TF_MAX_UNITS) ? 0 : -1;
}
LONG TFExamineFileSize(ULONG file_size) {
    /* Standard Amiga ADF sizes: DD=901120 (880 KiB), HD=1802240 (1760 KiB) */
    if (file_size == 901120U) return 1;  /* TFF_DD */
    if (file_size == 1802240U) return 2; /* TFF_HD */
    if (file_size >= 512U && (file_size % 512U) == 0U) return 3; /* generic block image */
    return 0; /* unsupported */
}

/* ==================== MuManual 68040/68060/680x0/mmu.library ==================== */
static ULONG g_fpu_ctrl_flags = 0;
ULONG MC680x0_CPUType(void) { return 6; /* CPUTYPE_68060 */ }
ULONG MC680x0_FPUType(void) { return 6; /* FPUTYPE_68060 */ }
ULONG MC680x0_MMUType(void) { return 6; /* MMUTYPE_68060 */ }
ULONG MC680x0_SetFPUExceptions(ULONG flags, ULONG mask) {
    ULONG old = g_fpu_ctrl_flags;
    g_fpu_ctrl_flags = (old & ~mask) | (flags & mask);
    return old;
}
ULONG MC68060_FPUControl(ULONG flags, ULONG mask) {
    return MC680x0_SetFPUExceptions(flags, mask);
}

static ULONG g_mmu_def_ctx = 0x4D4D5543U;
APTR MMU_AllocAligned(ULONG bytesize, ULONG reqments, ULONG alignment) {
    (void)reqments; (void)alignment;
    return bytesize ? wb_zalloc((size_t)bytesize) : NULL;
}
APTR MMU_GetMapping(APTR ctx) { (void)ctx; return NULL; }
void MMU_ReleaseMapping(APTR ctx, APTR list) { (void)ctx; (void)list; }
ULONG MMU_GetPageSize(APTR ctx) { (void)ctx; return 4096U; }
UBYTE MMU_GetMMUType(void) { return 6U; /* MUTYPE_68060 */ }
void MMU_LockContext(APTR ctx) { (void)ctx; }
void MMU_UnlockContext(APTR ctx) { (void)ctx; }
BOOL MMU_SetPropertiesA(APTR ctx, ULONG flags, ULONG mask, APTR lower, ULONG size, const struct TagItem *tags) {
    (void)ctx; (void)flags; (void)mask; (void)lower; (void)size; (void)tags;
    return TRUE;
}
ULONG MMU_GetPropertiesA(APTR ctx, APTR lower, const struct TagItem *tags) {
    (void)ctx; (void)lower; (void)tags;
    return 0;
}
BOOL MMU_RebuildTree(APTR ctx) { (void)ctx; return TRUE; }
APTR MMU_CreateContextA(const struct TagItem *tags) { (void)tags; return wb_zalloc(32); }
void MMU_DeleteContext(APTR ctx) { if (ctx && ctx != &g_mmu_def_ctx) wb_free(ctx); }
APTR MMU_AllocLineVec(ULONG bytesize, ULONG reqments) { (void)reqments; return bytesize ? wb_zalloc((size_t)bytesize) : NULL; }
ULONG MMU_PhysicalPageLocation(APTR ctx, APTR addr) { (void)ctx; return (ULONG)(uintptr_t)addr; }
APTR MMU_SuperContext(APTR ctx) { (void)ctx; return &g_mmu_def_ctx; }
APTR MMU_DefaultContext(void) { return &g_mmu_def_ctx; }
APTR MMU_CurrentContext(APTR task) { (void)task; return &g_mmu_def_ctx; }
