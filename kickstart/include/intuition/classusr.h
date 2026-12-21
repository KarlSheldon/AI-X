#ifndef INTUITION_CLASSUSR_H
#define INTUITION_CLASSUSR_H
#include "exec/types.h"
#include "utility/hooks.h"

typedef ULONG Object;
typedef ULONG *Msg;
typedef const char *ClassID;

struct opSet {
    ULONG MethodID;
    struct TagItem *ops_AttrList;
    APTR  ops_GInfo;
};

struct opGet {
    ULONG MethodID;
    ULONG opg_AttrID;
    ULONG *opg_Storage;
};

struct opUpdate {
    ULONG MethodID;
    struct TagItem *opu_AttrList;
    APTR  opu_GInfo;
    ULONG opu_Flags;
};

struct IClass {
    struct Hook cl_Dispatcher;
    ULONG cl_Reserved;
    struct IClass *cl_Super;
    ClassID cl_ID;
    UWORD cl_InstOffset;
    UWORD cl_InstSize;
    ULONG cl_UserData;
    ULONG cl_SubclassCount;
    ULONG cl_ObjectCount;
    ULONG cl_Flags;
};

#define OM_NEW     0x101U
#define OM_DISPOSE 0x102U
#define OM_SET     0x103U
#define OM_GET     0x104U
#define OM_UPDATE  0x108U
#define OM_NOTIFY  0x109U

#define ROOTCLASS   "rootclass"
#define GADGETCLASS "gadgetclass"
#define IMAGECLASS  "imageclass"
#define SYSICLASS   "sysiclass"
#define FRAMEICLASS "frameiclass"
#define BUTTONGCLASS "buttongclass"
#define STRGCLASS   "strgclass"
#define PROPGCLASS  "propgclass"
#define WINDOWCLASS "window.class"
#define LAYOUTGADGET "layout.gadget"

struct IClass *MakeClass(ClassID classID, ClassID superClassID, struct IClass *superClassPtr, ULONG instanceSize, ULONG flags);
BOOL FreeClass(struct IClass *cl);
void AddClass(struct IClass *cl);
void RemoveClass(struct IClass *cl);
APTR NewObjectA(struct IClass *cl, ClassID classID, const struct TagItem *tags);
void DisposeObject(APTR obj);
ULONG SetAttrsA(APTR obj, const struct TagItem *tags);
ULONG GetAttr(ULONG attrID, APTR obj, ULONG *storagePtr);
ULONG DoMethodA(APTR obj, Msg message);
ULONG DoSuperMethodA(struct IClass *cl, APTR obj, Msg message);
ULONG IDoMethodA(APTR obj, Msg message);
ULONG IDoSuperMethodA(struct IClass *cl, APTR obj, Msg message);
struct IClass *OpenClass(ClassID name, ULONG version, struct IClass **classPtr);
void CloseClass(struct IClass *cl);
APTR NextObject(APTR objectPtrPtr);
void intuition_register_base_classes(void);

#endif
