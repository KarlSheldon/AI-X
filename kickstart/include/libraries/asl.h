#ifndef LIBRARIES_ASL_H
#define LIBRARIES_ASL_H
#include "exec/types.h"
#include "utility/tagitem.h"
#include "graphics/text.h"
#include "intuition/intuition.h"

#define ASL_FileRequest       0U
#define ASL_FontRequest       1U
#define ASL_ScreenModeRequest 2U

#define ASL_TB          (TAG_USER + 0x80000U)
#define ASLFR_TitleText (ASL_TB + 1U)
#define ASLFR_InitialFile (ASL_TB + 8U)
#define ASLFR_InitialDrawer (ASL_TB + 9U)
#define ASLFR_DoPatterns    (ASL_TB + 45U)
#define ASLFR_InitialPattern (ASL_TB + 46U)
#define ASLFR_DoSaveMode (ASL_TB + 44U)
#define ASLFO_TitleText (ASL_TB + 1U)
#define ASLFO_InitialName (ASL_TB + 10U)
#define ASLFO_InitialSize (ASL_TB + 11U)
#define ASLFO_InitialStyle (ASL_TB + 12U)
#define ASLSM_TitleText (ASL_TB + 1U)
#define ASLSM_InitialDisplayID (ASL_TB + 100U)
#define ASLSM_InitialDisplayDepth (ASL_TB + 101U)

struct FileRequester {
    char fr_File[108];
    char fr_Drawer[192];
    char fr_Title[64];
    char fr_Pattern[64];
    BOOL fr_SaveMode;
};

struct FontRequester {
    struct TextAttr fo_Attr;
    char fo_Name[64];
    char fo_Title[64];
    UBYTE fo_FrontPen, fo_BackPen;
    UBYTE fo_FontKind;
};

struct ScreenModeRequester {
    ULONG sm_DisplayID;
    ULONG sm_DisplayWidth;
    ULONG sm_DisplayHeight;
    UWORD sm_DisplayDepth;
    char  sm_Title[64];
};

APTR AllocFileRequest(void);
void FreeFileRequest(struct FileRequester *fileReq);
BOOL RequestFile(struct FileRequester *fileReq);
APTR AllocAslRequest(ULONG reqType, const struct TagItem *tagList);
void FreeAslRequest(APTR requester);
BOOL AslRequest(APTR requester, const struct TagItem *tagList);
void AbortAslRequest(APTR requester);
void ActivateAslRequest(APTR requester);

#endif
