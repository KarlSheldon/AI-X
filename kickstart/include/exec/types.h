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
typedef uintptr_t       IPTR;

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
    IPTR  ti_Data;
};
#define TAG_DONE 0U
#define TAG_END  0U
#define TAG_IGNORE 1U
#define TAG_MORE 2U

struct MinList {
    struct MinNode *mlh_Head;
    struct MinNode *mlh_Tail;
    struct MinNode *mlh_TailPred;
};

struct SemaphoreRequest {
    struct MinNode sr_Link;
    struct Task   *sr_Waiter;
};

struct SignalSemaphore {
    struct Node             ss_Link;
    WORD                    ss_NestCount;
    struct MinList          ss_WaitQueue;
    struct SemaphoreRequest ss_MultipleLink;
    struct Task            *ss_Owner;
    WORD                    ss_QueueCount;
};

struct MemChunk {
    struct MemChunk *mc_Next;
    ULONG            mc_Bytes;
};

struct MemHeader {
    struct Node      mh_Node;
    UWORD            mh_Attributes;
    struct MemChunk *mh_First;
    APTR             mh_Lower;
    APTR             mh_Upper;
    ULONG            mh_Free;
};

struct IOStdReq {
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

struct IOClipReq {
    struct Message io_Message;
    struct Device *io_Device;
    struct Unit   *io_Unit;
    UWORD          io_Command;
    UBYTE          io_Flags;
    BYTE           io_Error;
    ULONG          io_Actual;
    ULONG          io_Length;
    STRPTR         io_Data;
    ULONG          io_Offset;
    LONG           io_ClipID;
};

struct k68_timeval {
    ULONG tv_secs;
    ULONG tv_micro;
};

struct timerequest {
    struct IORequest   tr_node;
    struct k68_timeval tr_time;
};

struct EClockVal {
    ULONG ev_hi;
    ULONG ev_lo;
};

struct FileSysResource {
    struct Node fsr_Node;
    char       *fsr_Creator;
    struct List fsr_FileSysEntries;
};

struct FileSysEntry {
    struct Node fse_Node;
    ULONG       fse_DosType;
    ULONG       fse_Version;
    ULONG       fse_PatchFlags;
    ULONG       fse_Type;
    ULONG       fse_Task;
    BPTR        fse_Lock;
    ULONG       fse_Handler;
    ULONG       fse_StackSize;
    LONG        fse_Priority;
    ULONG       fse_Startup;
    BPTR        fse_SegList;
    ULONG       fse_GlobalVec;
};

struct ColorWheelHSB {
    ULONG cw_Hue;
    ULONG cw_Saturation;
    ULONG cw_Brightness;
};

struct ColorWheelRGB {
    ULONG cw_Red;
    ULONG cw_Green;
    ULONG cw_Blue;
};

/* Standard Exec device commands */
#define CMD_INVALID   0U
#define CMD_RESET     1U
#define CMD_READ      2U
#define CMD_WRITE     3U
#define CMD_UPDATE    4U
#define CMD_CLEAR     5U
#define CMD_STOP      6U
#define CMD_START     7U
#define CMD_FLUSH     8U
#define CMD_NONSTD    9U
#define TR_ADDREQUEST 9U
#define TR_GETSYSTIME 10U
#define TR_SETSYSTIME 11U
#define CBD_POST      9U
#define CBD_CURRENTREADID  10U
#define CBD_CURRENTWRITEID 11U
#define TD_GETNUMTRACKS    19U
#define TD_GETGEOMETRY     22U
#define TD_READ64          24U
#define TD_WRITE64         25U
#define NSCMD_DEVICEQUERY  0x4000U
#define PRD_RAWWRITE       9U
#define PRD_PRTCOMMAND     10U
#define PRD_DUMPRPORT      11U
#define IOF_QUICK          0x01U

/* Shared Exec SysBase fixed address */
#define ABS_EXEC_BASE_ADDR 0x00000004U

#endif /* EXEC_TYPES_H */
