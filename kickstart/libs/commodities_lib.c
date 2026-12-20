#include "wb_port.h"
#include "libraries/commodities.h"
#include "intuition/intuition.h"

/* Clean-room AmigaOS commodities.library v40.1 */

#define MAX_BROKERS 24
static struct CxObj *g_brokers[MAX_BROKERS];
static int g_broker_cnt = 0;

void commodities_init(void) {
    wb_memset(g_brokers, 0, sizeof(g_brokers));
    g_broker_cnt = 0;
}

struct CxObj *CxBroker(const struct NewBroker *nb, LONG *error) {
    if (!nb || !nb->nb_Name || g_broker_cnt >= MAX_BROKERS) {
        if (error) *error = 1;
        return NULL;
    }
    struct CxObj *co = (struct CxObj *)wb_zalloc(sizeof(struct CxObj));
    if (!co) { if (error) *error = 2; return NULL; }
    co->cx_Type = CX_BROKER;
    co->cx_Active = TRUE;
    co->cx_HasInterface = (nb->nb_Flags & COF_SHOW_HIDE) != 0;
    char *nc = (char *)wb_malloc(wb_strlen(nb->nb_Name) + 1);
    wb_strcpy(nc, nb->nb_Name);
    co->cx_Node.ln_Name = nc;
    co->cx_Node.ln_Pri = nb->nb_Pri;
    if (nb->nb_Title) wb_strncpy(co->cx_Title, nb->nb_Title, sizeof(co->cx_Title) - 1);
    if (nb->nb_Descr) wb_strncpy(co->cx_Descr, nb->nb_Descr, sizeof(co->cx_Descr) - 1);
    co->cx_Port = nb->nb_Port;
    g_brokers[g_broker_cnt++] = co;
    if (error) *error = 0;
    return co;
}

struct CxObj *CreateCxObj(LONG type, LONG arg1, LONG arg2) {
    struct CxObj *co = (struct CxObj *)wb_zalloc(sizeof(struct CxObj));
    if (!co) return NULL;
    co->cx_Type = (UBYTE)type;
    co->cx_Active = TRUE;
    if (type == CX_FILTER && arg1) SetFilter(co, (const char *)(uintptr_t)arg1);
    else if (type == CX_SEND) { co->cx_Port = (struct MsgPort *)(uintptr_t)arg1; co->cx_ID = arg2; }
    else if (type == CX_TRANSLATE) { co->cx_Translate = (struct InputEvent *)(uintptr_t)arg1; }
    else if (type == CX_CUSTOM) { co->cx_CustomFn = (void (*)(struct CxObj *, struct InputEvent *, BOOL *))(uintptr_t)arg1; co->cx_ID = arg2; }
    return co;
}

void AttachCxObj(struct CxObj *head, struct CxObj *co) {
    if (!head || !co) return;
    if (!head->cx_Children) head->cx_Children = co;
    else {
        struct CxObj *p = head->cx_Children;
        while (p->cx_Next) p = p->cx_Next;
        p->cx_Next = co;
    }
}

void RemoveCxObj(struct CxObj *co) {
    if (!co) return;
    for (int i = 0; i < g_broker_cnt; i++) {
        if (g_brokers[i] == co) {
            for (int j = i; j + 1 < g_broker_cnt; j++) g_brokers[j] = g_brokers[j + 1];
            g_brokers[--g_broker_cnt] = NULL;
            break;
        }
    }
}

void DeleteCxObj(struct CxObj *co) {
    if (!co) return;
    RemoveCxObj(co);
    if (co->cx_Node.ln_Name) wb_free(co->cx_Node.ln_Name);
    wb_free(co);
}

void DeleteCxObjAll(struct CxObj *co) {
    if (!co) return;
    struct CxObj *ch = co->cx_Children;
    while (ch) { struct CxObj *nx = ch->cx_Next; DeleteCxObjAll(ch); ch = nx; }
    DeleteCxObj(co);
}

LONG ActivateCxObj(struct CxObj *co, LONG flag) {
    if (!co) return 0;
    BOOL old = co->cx_Active;
    co->cx_Active = (flag != 0);
    return old ? 1 : 0;
}

static int next_tok(const char **p, char *out, int max) {
    while (**p == ' ' || **p == '\t') (*p)++;
    if (!**p) return 0;
    int i = 0;
    while (**p && **p != ' ' && **p != '\t' && i < max - 1) out[i++] = *(*p)++;
    out[i] = 0;
    return i;
}

LONG ParseIX(const char *desc, struct IX *ix) {
    if (!desc || !ix) return -1;
    wb_memset(ix, 0, sizeof(*ix));
    ix->ix_Version = 2;
    const char *p = desc;
    char tok[32];
    while (next_tok(&p, tok, sizeof(tok))) {
        if (wb_stricmp(tok, "rawkey") == 0) ix->ix_Class = IECLASS_RAWKEY;
        else if (wb_stricmp(tok, "rawmouse") == 0) ix->ix_Class = IECLASS_RAWMOUSE;
        else if (wb_stricmp(tok, "lshift") == 0) { ix->ix_Qualifier |= 0x02; ix->ix_QualMask |= 0x02; }
        else if (wb_stricmp(tok, "rshift") == 0) { ix->ix_Qualifier |= 0x20; ix->ix_QualMask |= 0x20; }
        else if (wb_stricmp(tok, "control") == 0 || wb_stricmp(tok, "ctrl") == 0) { ix->ix_Qualifier |= 0x01; ix->ix_QualMask |= 0x01; }
        else if (wb_stricmp(tok, "lalt") == 0) { ix->ix_Qualifier |= 0x04; ix->ix_QualMask |= 0x04; }
        else if (wb_stricmp(tok, "lcommand") == 0) { ix->ix_Qualifier |= 0x08; ix->ix_QualMask |= 0x08; }
        else if (wb_stricmp(tok, "rcommand") == 0) { ix->ix_Qualifier |= 0x80; ix->ix_QualMask |= 0x80; }
        else if (wb_stricmp(tok, "capslock") == 0) { ix->ix_Class = IECLASS_RAWKEY; ix->ix_Code = 0x62; ix->ix_CodeMask = 0x7F; }
        else if (wb_stricmp(tok, "f1") == 0) { ix->ix_Code = 0x50; ix->ix_CodeMask = 0x7F; }
        else if (wb_stricmp(tok, "f2") == 0) { ix->ix_Code = 0x51; ix->ix_CodeMask = 0x7F; }
        else if (wb_stricmp(tok, "f3") == 0) { ix->ix_Code = 0x52; ix->ix_CodeMask = 0x7F; }
        else if (wb_stricmp(tok, "f4") == 0) { ix->ix_Code = 0x53; ix->ix_CodeMask = 0x7F; }
        else if (wb_stricmp(tok, "esc") == 0) { ix->ix_Code = 0x45; ix->ix_CodeMask = 0x7F; }
        else if (wb_stricmp(tok, "lbutton") == 0) { ix->ix_Class = IECLASS_RAWMOUSE; ix->ix_Code = SELECTDOWN; ix->ix_CodeMask = 0xFF; }
        else if (wb_stricmp(tok, "rbutton") == 0) { ix->ix_Class = IECLASS_RAWMOUSE; ix->ix_Code = MENUDOWN; ix->ix_CodeMask = 0xFF; }
        else if (tok[0] && !tok[1]) {
            char c = tok[0];
            if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
            static const char *row1 = "qwertyuiop", *row2 = "asdfghjkl", *row3 = "zxcvbnm";
            for (int i = 0; row1[i]; i++) if (c == row1[i]) { ix->ix_Code = (UWORD)(0x10 + i); ix->ix_CodeMask = 0x7F; }
            for (int i = 0; row2[i]; i++) if (c == row2[i]) { ix->ix_Code = (UWORD)(0x20 + i); ix->ix_CodeMask = 0x7F; }
            for (int i = 0; row3[i]; i++) if (c == row3[i]) { ix->ix_Code = (UWORD)(0x31 + i); ix->ix_CodeMask = 0x7F; }
        }
    }
    return 0;
}

void SetFilter(struct CxObj *filter, const char *text) {
    if (filter && text) ParseIX(text, &filter->cx_IX);
}
void SetFilterIX(struct CxObj *filter, const struct IX *ix) {
    if (filter && ix) filter->cx_IX = *ix;
}

BOOL cx_match_ix(const struct IX *ix, const struct InputEvent *ie) {
    if (!ix || !ie) return FALSE;
    if (ix->ix_Class && ie->ie_Class != ix->ix_Class) return FALSE;
    if (ix->ix_CodeMask && ((ie->ie_Code & ix->ix_CodeMask) != (ix->ix_Code & ix->ix_CodeMask))) return FALSE;
    if (ix->ix_QualMask && ((ie->ie_Qualifier & ix->ix_QualMask) != (ix->ix_Qualifier & ix->ix_QualMask))) return FALSE;
    return TRUE;
}

static void run_cx_chain(struct CxObj *co, struct InputEvent *ie, BOOL *consumed) {
    for (; co && !*consumed; co = co->cx_Next) {
        if (!co->cx_Active) continue;
        if (co->cx_Type == CX_FILTER) {
            if (cx_match_ix(&co->cx_IX, ie)) run_cx_chain(co->cx_Children, ie, consumed);
        } else if (co->cx_Type == CX_CUSTOM && co->cx_CustomFn) {
            co->cx_CustomFn(co, ie, consumed);
        } else if (co->cx_Type == CX_BROKER) {
            run_cx_chain(co->cx_Children, ie, consumed);
        }
    }
}

BOOL cx_process_input(struct InputEvent *ie) {
    BOOL consumed = FALSE;
    for (int i = 0; i < g_broker_cnt && !consumed; i++) {
        if (g_brokers[i] && g_brokers[i]->cx_Active) {
            run_cx_chain(g_brokers[i]->cx_Children, ie, &consumed);
        }
    }
    return consumed;
}

int cx_broker_count(void) { return g_broker_cnt; }
struct CxObj *cx_broker_get(int idx) { return (idx >= 0 && idx < g_broker_cnt) ? g_brokers[idx] : NULL; }

int cx_broker_command(const char *name, LONG cmd) {
    if (!name) return -1;
    for (int i = 0; i < g_broker_cnt; i++) {
        struct CxObj *b = g_brokers[i];
        if (b && b->cx_Node.ln_Name && wb_stricmp(b->cx_Node.ln_Name, name) == 0) {
            if (cmd == CXCMD_ENABLE) b->cx_Active = TRUE;
            else if (cmd == CXCMD_DISABLE) b->cx_Active = FALSE;
            else if (cmd == CXCMD_KILL) { DeleteCxObjAll(b); return 0; }
            else if ((cmd == CXCMD_APPEAR || cmd == CXCMD_DISAPPEAR) && b->cx_OnCommand) b->cx_OnCommand(cmd);
            return 0;
        }
    }
    return -1;
}

ULONG CxObjType(const struct CxObj *co) { return co ? (ULONG)co->cx_Type : 0U; }
LONG  CxObjError(const struct CxObj *co) { (void)co; return 0; }
void  ClearCxObjError(struct CxObj *co) { (void)co; }
LONG  SetCxObjPri(struct CxObj *co, LONG pri) {
    if (!co) return 0;
    LONG old = co->cx_Node.ln_Pri;
    co->cx_Node.ln_Pri = (BYTE)pri;
    return old;
}
void EnqueueCxObj(struct CxObj *headObj, struct CxObj *co) { AttachCxObj(headObj, co); }
void InsertCxObj(struct CxObj *headObj, struct CxObj *co, struct CxObj *pred) {
    if (!headObj || !co) return;
    if (!pred) { co->cx_Next = headObj->cx_Children; headObj->cx_Children = co; return; }
    co->cx_Next = pred->cx_Next;
    pred->cx_Next = co;
}
BOOL MatchIX(const struct InputEvent *ie, const struct IX *ix) { return cx_match_ix(ix, ie); }

