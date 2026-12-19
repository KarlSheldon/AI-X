#ifndef EXEC_TYPES_H
#define EXEC_TYPES_H

#include <stdint.h>
#include <stddef.h>

typedef void           *APTR;
typedef const void     *CONST_APTR;
typedef char           *STRPTR;
typedef const char     *CONST_STRPTR;
typedef uint8_t         UBYTE;
typedef int8_t          BYTE;
typedef uint16_t        UWORD;
typedef int16_t         WORD;
typedef uint32_t        ULONG;
typedef int32_t         LONG;
typedef int32_t         BOOL;
typedef uint32_t        BPTR;   /* AmigaDOS longword-aligned pointer >> 2 */
typedef uint32_t        BSTR;   /* BPTR to length-prefixed string */
typedef uint32_t        Tag;

#ifndef TRUE
#define TRUE  1
#define FALSE 0
#endif

#define BADDR(bptr)   ((APTR)((ULONG)(bptr) << 2))
#define MKBADDR(ptr)  ((BPTR)((ULONG)(uintptr_t)(ptr) >> 2))

/* Memory attribute flags */
#define MEMF_ANY      0x00000000U
#define MEMF_PUBLIC   0x00000001U
#define MEMF_CHIP     0x00000002U
#define MEMF_FAST     0x00000004U
#define MEMF_LOCAL    0x00000100U
#define MEMF_CLEAR    0x00010000U
#define MEMF_LARGEST  0x00020000U
#define MEMF_TOTAL    0x00080000U

/* Resident tag (0x4AFC) */
#define RTC_MATCHWORD 0x4AFCU
#define RTF_AUTOINIT  0x80U
#define RTF_COLDSTART 0x01U

struct Node {
    struct Node *ln_Succ;
    struct Node *ln_Pred;
    UBYTE        ln_Type;
    BYTE         ln_Pri;
    char        *ln_Name;
};

#define NT_TASK     1
#define NT_DEVICE   3
#define NT_MSGPORT  4
#define NT_MESSAGE  5
#define NT_LIBRARY  9
#define NT_RESOURCE 8
#define NT_PROCESS  13
#define NT_SIGNALSEM 15

struct MinNode {
    struct MinNode *mln_Succ;
    struct MinNode *mln_Pred;
};

struct List {
    struct Node *lh_Head;
    struct Node *lh_Tail;
    struct Node *lh_TailPred;
    UBYTE        lh_Type;
    UBYTE        l_pad;
};

struct MsgPort {
    struct Node mp_Node;
    UBYTE       mp_Flags;
    UBYTE       mp_SigBit;
    void       *mp_SigTask;
    struct List mp_MsgList;
};

struct Message {
    struct Node     mn_Node;
    struct MsgPort *mn_ReplyPort;
    UWORD           mn_Length;
};

struct IORequest {
    struct Message io_Message;
    struct Device *io_Device;
    struct Unit   *io_Unit;
    UWORD          io_Command;
    UBYTE          io_Flags;
    BYTE           io_Error;
    ULONG          io_Actual;
    ULONG          io_Length;
    APTR           io_Data;
    ULONG          io_Offset;
};

struct Library {
    struct Node lib_Node;
    UBYTE       lib_Flags;
    UBYTE       lib_pad;
    UWORD       lib_NegSize;
    UWORD       lib_PosSize;
    UWORD       lib_Version;
    UWORD       lib_Revision;
    APTR        lib_IdString;
    ULONG       lib_Sum;
    UWORD       lib_OpenCnt;
};

struct Device {
    struct Library dd_Library;
};

struct Task {
    struct Node tc_Node;
    UBYTE       tc_Flags;
    UBYTE       tc_State;
    BYTE        tc_IDNestCnt;
    BYTE        tc_TDNestCnt;
    ULONG       tc_SigAlloc;
    ULONG       tc_SigWait;
    ULONG       tc_SigRecvd;
    ULONG       tc_SigExcept;
    APTR        tc_SPReg;
    APTR        tc_SPLower;
    APTR        tc_SPUpper;
    APTR        tc_UserData;
};

struct ExecBase {
    struct Library LibNode;
    UWORD          SoftVer;
    WORD           LowMemChkSum;
    ULONG          ChkBase;
    APTR           ColdCapture;
    APTR           CoolCapture;
    APTR           WarmCapture;
    APTR           SysStkUpper;
    APTR           SysStkLower;
    ULONG          MaxLocMem;
    UWORD          AttnFlags;   /* AFF_68010..AFF_68060 | AFF_68881/68882/FPU40 */
    struct List    MemList;
    struct List    ResourceList;
    struct List    DeviceList;
    struct List    IntrList;
    struct List    LibList;
    struct List    PortList;
    struct List    TaskReady;
    struct List    TaskWait;
    struct Task   *ThisTask;
    UBYTE          TDNestCnt;
    UBYTE          IDNestCnt;
    UWORD          Quantum;
    ULONG          Elapsed;
};

#define AFF_68010  (1U << 0)
#define AFF_68020  (1U << 1)
#define AFF_68030  (1U << 2)
#define AFF_68040  (1U << 3)
#define AFF_68881  (1U << 4)
#define AFF_68882  (1U << 5)
#define AFF_FPU40  (1U << 6)
#define AFF_68060  (1U << 7)

struct Resident {
    UWORD rt_MatchWord;
    struct Resident *rt_MatchTag;
    APTR  rt_EndSkip;
    UBYTE rt_Flags;
    UBYTE rt_Version;
    UBYTE rt_Type;
    BYTE  rt_Pri;
    char *rt_Name;
    char *rt_IdString;
    APTR  rt_Init;
};

struct TagItem {
    Tag   ti_Tag;
    ULONG ti_Data;
};
#define TAG_DONE 0U
#define TAG_END  0U
#define TAG_IGNORE 1U
#define TAG_MORE 2U

/* Shared Exec SysBase fixed address */
#define ABS_EXEC_BASE_ADDR 0x00000004U

#endif /* EXEC_TYPES_H */
