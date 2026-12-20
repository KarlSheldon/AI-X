#ifndef LIBRARIES_IFFPARSE_H
#define LIBRARIES_IFFPARSE_H
#include "exec/types.h"

#define MAKE_ID(a,b,c,d) (((ULONG)(a)<<24)|((ULONG)(b)<<16)|((ULONG)(c)<<8)|((ULONG)(d)))
#define ID_FORM MAKE_ID('F','O','R','M')
#define ID_LIST MAKE_ID('L','I','S','T')
#define ID_CAT  MAKE_ID('C','A','T',' ')
#define ID_PROP MAKE_ID('P','R','O','P')
#define ID_NULL MAKE_ID(' ',' ',' ',' ')

#define IFFCMD_INIT    0
#define IFFCMD_CLEANUP 1
#define IFFCMD_READ    2
#define IFFCMD_WRITE   3
#define IFFCMD_SEEK    4

#define IFFF_READ      0
#define IFFF_WRITE     1
#define IFFF_RWBITS    1

#define IFFPARSE_SCAN   0
#define IFFPARSE_STEP   1
#define IFFPARSE_RAWSTEP 2

#define IFFERR_EOF       (-1)
#define IFFERR_EOC       (-2)
#define IFFERR_NOSCOPE   (-3)
#define IFFERR_NOMEM     (-4)
#define IFFERR_READ      (-5)
#define IFFERR_WRITE     (-6)
#define IFFERR_SEEK      (-7)
#define IFFERR_MANGLED   (-8)
#define IFFERR_SYNTAX    (-9)
#define IFFERR_NOTIFF    (-10)
#define IFFSIZE_UNKNOWN  (-1)

struct ContextNode {
    struct MinNode cn_Node;
    LONG  cn_ID;
    LONG  cn_Type;
    LONG  cn_Size;
    LONG  cn_Scan;
    LONG  cn_DataOff; /* internal byte offset inside buffer/stream */
};

struct StoredProperty {
    LONG sp_Size;
    APTR sp_Data;
    LONG sp_Type;
    LONG sp_ID;
    struct StoredProperty *sp_Next;
};

struct CollectionItem {
    struct CollectionItem *ci_Next;
    LONG ci_Size;
    APTR ci_Data;
    LONG ci_Type;
    LONG ci_ID;
};

#define IFF_MAX_DEPTH 16
#define IFF_MAX_RULES 32

struct IFFRule {
    LONG type;
    LONG id;
};

struct IFFHandle {
    ULONG iff_Stream;
    ULONG iff_Flags;
    LONG  iff_Depth;
    /* Internal memory buffer backing (for InitIFFasBuf & file loading) */
    UBYTE *iff_Buf;
    ULONG  iff_BufSize;
    ULONG  iff_BufCap;
    ULONG  iff_Pos;
    BOOL   iff_OwnsBuf;
    BOOL   iff_IsFile;
    char   iff_Path[160];
    /* Context stack */
    struct ContextNode iff_Stack[IFF_MAX_DEPTH];
    LONG   iff_StackTop; /* -1 = empty */
    LONG   iff_WriteSizePos[IFF_MAX_DEPTH];
    /* Chunk rules */
    struct IFFRule iff_PropRules[IFF_MAX_RULES];
    int iff_PropRuleCnt;
    struct IFFRule iff_StopRules[IFF_MAX_RULES];
    int iff_StopRuleCnt;
    struct IFFRule iff_CollRules[IFF_MAX_RULES];
    int iff_CollRuleCnt;
    /* Stored props & collections */
    struct StoredProperty *iff_Props;
    struct CollectionItem *iff_Colls;
    /* Pending child header */
    BOOL iff_AtChunkEnd;
};

struct IFFHandle *AllocIFF(void);
void FreeIFF(struct IFFHandle *iff);
void InitIFFasBuf(struct IFFHandle *iff, UBYTE *buf, ULONG size, BOOL write_mode);
BOOL InitIFFasFile(struct IFFHandle *iff, const char *path, BOOL write_mode);
LONG OpenIFF(struct IFFHandle *iff, LONG rwMode);
void CloseIFF(struct IFFHandle *iff);
LONG ParseIFF(struct IFFHandle *iff, LONG control);
LONG PushChunk(struct IFFHandle *iff, LONG type, LONG id, LONG size);
LONG PopChunk(struct IFFHandle *iff);
LONG ReadChunkBytes(struct IFFHandle *iff, APTR buf, LONG numBytes);
LONG WriteChunkBytes(struct IFFHandle *iff, CONST_APTR buf, LONG numBytes);
LONG ReadChunkRecords(struct IFFHandle *iff, APTR buf, LONG bytesPerRec, LONG numRecs);
LONG PropChunk(struct IFFHandle *iff, LONG type, LONG id);
struct StoredProperty *FindProp(struct IFFHandle *iff, LONG type, LONG id);
LONG StopChunk(struct IFFHandle *iff, LONG type, LONG id);
LONG CollectionChunk(struct IFFHandle *iff, LONG type, LONG id);
struct CollectionItem *FindCollection(struct IFFHandle *iff, LONG type, LONG id);
struct ContextNode *CurrentChunk(struct IFFHandle *iff);
struct ContextNode *ParentChunk(struct ContextNode *cn);
STRPTR IDtoStr(LONG id, STRPTR buf);

#endif
