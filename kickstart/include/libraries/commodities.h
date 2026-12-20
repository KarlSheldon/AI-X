#ifndef LIBRARIES_COMMODITIES_H
#define LIBRARIES_COMMODITIES_H
#include "exec/types.h"

#define CX_INVALID    0
#define CX_FILTER     1
#define CX_TYPEFILTER 2
#define CX_SEND       3
#define CX_SIGNAL     4
#define CX_TRANSLATE  5
#define CX_BROKER     6
#define CX_DEBUG      7
#define CX_CUSTOM     8

#define COF_SHOW_HIDE 0x04

#define CXCMD_DISABLE   15
#define CXCMD_ENABLE    17
#define CXCMD_APPEAR    19
#define CXCMD_DISAPPEAR 21
#define CXCMD_KILL      23
#define CXCMD_UNIQUE    25

#define IECLASS_RAWKEY     0x01
#define IECLASS_RAWMOUSE   0x02
#define IECLASS_TIMER      0x06

struct InputEvent {
    struct InputEvent *ie_NextEvent;
    UBYTE ie_Class;
    UBYTE ie_SubClass;
    UWORD ie_Code;
    UWORD ie_Qualifier;
    WORD  ie_X, ie_Y;
    ULONG ie_TimeMs;
};

struct IX {
    UBYTE ix_Version;
    UBYTE ix_Class;
    UWORD ix_Code;
    UWORD ix_CodeMask;
    UWORD ix_Qualifier;
    UWORD ix_QualMask;
    UWORD ix_QualSame;
};

struct NewBroker {
    BYTE  nb_Version;
    BYTE  nb_Reserve1;
    const char *nb_Name;
    const char *nb_Title;
    const char *nb_Descr;
    WORD  nb_Unique;
    WORD  nb_Flags;
    BYTE  nb_Pri;
    BYTE  nb_Reserve2;
    struct MsgPort *nb_Port;
    WORD  nb_ReservedChannel;
};

struct CxObj {
    struct Node cx_Node;
    UBYTE  cx_Type;
    BOOL   cx_Active;
    BOOL   cx_ShowHide;
    BOOL   cx_HasInterface;
    char   cx_Title[48];
    char   cx_Descr[64];
    struct IX cx_IX;
    struct MsgPort *cx_Port;
    LONG   cx_ID;
    struct CxObj *cx_Next;
    struct CxObj *cx_Children;
    struct InputEvent *cx_Translate;
    void (*cx_CustomFn)(struct CxObj *co, struct InputEvent *ie, BOOL *consumed);
    void (*cx_OnCommand)(LONG cmd);
    APTR   cx_UserData;
};

struct CxMsg {
    struct Message cxm_Msg;
    ULONG cxm_Type;
    ULONG cxm_ID;
    APTR  cxm_Data;
};
#define CXM_IEVENT  0x20
#define CXM_COMMAND 0x40

void commodities_init(void);
struct CxObj *CxBroker(const struct NewBroker *nb, LONG *error);
struct CxObj *CreateCxObj(LONG type, LONG arg1, LONG arg2);
void AttachCxObj(struct CxObj *headObj, struct CxObj *co);
void RemoveCxObj(struct CxObj *co);
void DeleteCxObj(struct CxObj *co);
void DeleteCxObjAll(struct CxObj *co);
LONG ActivateCxObj(struct CxObj *co, LONG flag);
void SetFilter(struct CxObj *filter, const char *text);
void SetFilterIX(struct CxObj *filter, const struct IX *ix);
LONG ParseIX(const char *desc, struct IX *ix);
BOOL cx_match_ix(const struct IX *ix, const struct InputEvent *ie);
BOOL cx_process_input(struct InputEvent *ie);
int  cx_broker_count(void);
struct CxObj *cx_broker_get(int idx);
int  cx_broker_command(const char *name, LONG cmd);

#endif
