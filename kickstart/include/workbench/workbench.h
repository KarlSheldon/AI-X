#ifndef WORKBENCH_WORKBENCH_H
#define WORKBENCH_WORKBENCH_H
#include "exec/types.h"
#include "utility/tagitem.h"
#include "intuition/intuition.h"

#define WB_DISKMAGIC  0xE310U
#define WB_DISKVERSION 1U

#define WBDISK    1
#define WBDRAWER  2
#define WBTOOL    3
#define WBPROJECT 4
#define WBGARBAGE 5
#define WBDEVICE  6
#define WBKICK    7
#define WBAPPICON 8

#define NO_ICON_POSITION ((LONG)0x80000000U)

#define DDFLAGS_SHOWDEFAULT 0x00U
#define DDFLAGS_SHOWICONS   0x01U
#define DDFLAGS_SHOWALL     0x02U
#define DDVM_BYDEFAULT      0x00U
#define DDVM_BYICON         0x01U
#define DDVM_BYNAME         0x02U
#define DDVM_BYDATE         0x03U
#define DDVM_BYSIZE         0x04U

struct DrawerData {
    struct NewWindow dd_NewWindow;
    LONG  dd_CurrentX;
    LONG  dd_CurrentY;
    ULONG dd_Flags;
    UWORD dd_ViewModes;
};

struct DiskObject {
    UWORD do_Magic;
    UWORD do_Version;
    struct Gadget do_Gadget;
    UBYTE do_Type;
    UBYTE do_Pad;
    STRPTR do_DefaultTool;
    STRPTR *do_ToolTypes;
    LONG  do_CurrentX;
    LONG  do_CurrentY;
    struct DrawerData *do_DrawerData;
    STRPTR do_ToolWindow;
    LONG  do_StackSize;
    /* Clean-room OS 3.2 / GlowIcons / planar decoded ARGB32 images */
    UWORD do_ImgW, do_ImgH;
    ULONG *do_ARGBNormal;
    ULONG *do_ARGBSelected;
    BOOL   do_HasGlow;
    int    do_ToolTypeCount;
};

/* AppIcon / AppWindow / AppMenuItem */
struct AppIcon {
    struct Node ai_Node;
    ULONG ai_ID;
    ULONG ai_UserData;
    struct MsgPort *ai_MsgPort;
    struct DiskObject *ai_DiskObj;
    WORD  ai_X, ai_Y;
    void (*ai_OnOpen)(ULONG id, ULONG userdata);
    BOOL  ai_IsIconifiedWin;
};

struct AppWindow {
    struct Node aw_Node;
    ULONG aw_ID;
    ULONG aw_UserData;
    struct Window *aw_Window;
    struct MsgPort *aw_MsgPort;
};

struct AppMenuItem {
    struct Node am_Node;
    ULONG am_ID;
    ULONG am_UserData;
    char  am_Text[48];
    struct MsgPort *am_MsgPort;
    void (*am_OnSelect)(ULONG id, ULONG userdata);
};

/* icon.library API */
struct DiskObject *GetDiskObject(const char *name);
struct DiskObject *GetDiskObjectNew(const char *name);
BOOL PutDiskObject(const char *name, const struct DiskObject *diskobj);
void FreeDiskObject(struct DiskObject *diskobj);
BOOL DeleteDiskObject(const char *name);
struct DiskObject *GetDefDiskObject(LONG type);
BOOL PutDefDiskObject(const struct DiskObject *diskobj);
STRPTR FindToolType(STRPTR *toolTypeArray, const char *typeName);
BOOL MatchToolValue(const char *typeString, const char *value);
STRPTR BumpRevision(STRPTR newname, const char *oldname);
BOOL IconControlA(struct DiskObject *icon, const struct TagItem *tags);
struct DiskObject *icon_make_deficon_for_path(const char *path, BOOL is_dir, int wb_type);
BOOL icon_write_info_buf(const struct DiskObject *dob, UBYTE **out_buf, ULONG *out_len);
struct DiskObject *icon_read_info_buf(const UBYTE *buf, ULONG len);

/* workbench.library API */
void workbench_lib_init(void);
struct AppIcon *AddAppIconA(ULONG id, ULONG userdata, const char *text, struct MsgPort *msgport, APTR lock, struct DiskObject *diskobj, const struct TagItem *tags);
BOOL RemoveAppIcon(struct AppIcon *appIcon);
struct AppWindow *AddAppWindowA(ULONG id, ULONG userdata, struct Window *window, struct MsgPort *msgport, const struct TagItem *tags);
BOOL RemoveAppWindow(struct AppWindow *appWindow);
struct AppMenuItem *AddAppMenuItemA(ULONG id, ULONG userdata, const char *text, struct MsgPort *msgport, const struct TagItem *tags);
BOOL RemoveAppMenuItem(struct AppMenuItem *appMenuItem);
BOOL OpenWorkbenchObjectA(const char *name, const struct TagItem *tags);
BOOL CloseWorkbenchObjectA(const char *name, const struct TagItem *tags);
void UpdateWorkbench(const char *name, APTR lock, LONG action);
LONG wb_appicon_count(void);
struct AppIcon *wb_appicon_get(int idx);
LONG wb_appmenu_count(void);
struct AppMenuItem *wb_appmenu_get(int idx);

#endif
