#ifndef DATATYPES_DATATYPES_H
#define DATATYPES_DATATYPES_H
#include "exec/types.h"
#include "utility/tagitem.h"
#include "libraries/iffparse.h"

#define GID_SYSTEM    MAKE_ID('s','y','s','t')
#define GID_TEXT      MAKE_ID('t','e','x','t')
#define GID_DOCUMENT  MAKE_ID('d','o','c','u')
#define GID_SOUND     MAKE_ID('s','o','u','n')
#define GID_PICTURE   MAKE_ID('p','i','c','t')
#define GID_ANIMATION MAKE_ID('a','n','i','m')

#define DT_Dummy       (TAG_USER + 0x1000U)
#define DTA_SourceType (DT_Dummy + 1U)
#define DTA_GroupID    (DT_Dummy + 3U)
#define DTA_Name       (DT_Dummy + 4U)
#define DTST_FILE      2U
#define DTST_MEMORY    5U

#define PDTA_BitMapHeader (DT_Dummy + 201U)
#define PDTA_BitMap       (DT_Dummy + 202U)
#define TDTA_Buffer       (DT_Dummy + 301U)
#define TDTA_BufferLen    (DT_Dummy + 302U)
#define SDTA_Sample       (DT_Dummy + 401U)
#define SDTA_SampleLength (DT_Dummy + 402U)
#define SDTA_SamplesPerSec (DT_Dummy + 403U)

struct DataTypeHeader {
    char  dth_Name[32];
    char  dth_BaseName[24];
    char  dth_Pattern[32];
    ULONG dth_GroupID;
    ULONG dth_ID;
};

struct DataType {
    struct Node dtn_Node;
    struct DataTypeHeader dtn_Header;
};

typedef struct dt_frame {
    ULONG  w, h;
    ULONG *argb;
} dt_frame_t;

typedef struct dt_object {
    struct DataType dt_Type;
    char   dt_Name[160];
    ULONG  dt_GroupID; /* GID_PICTURE / GID_TEXT / GID_SOUND / GID_ANIMATION */
    /* Picture (ILBM / PNG / BMP / JPEG) */
    ULONG  pic_w, pic_h;
    ULONG *pic_argb;
    /* Animation (ANIM) */
    int    anim_count;
    int    anim_cur;
    dt_frame_t anim_frames[16];
    /* Text / AmigaGuide */
    char  *text_buf;
    ULONG  text_len;
    BOOL   is_amigaguide;
    /* Sound (8SVX / WAV) */
    UBYTE *pcm_samples; /* 8-bit unsigned mono normalized for waveform/audio */
    ULONG  pcm_len;
    ULONG  pcm_rate;
    UBYTE  pcm_bits;
    UBYTE  pcm_ch;
} dt_object_t;

void datatypes_init(void);
int  datatypes_refresh(const char *dir);
int  datatypes_count(void);
const struct DataType *datatypes_get(int idx);
struct DataType *ObtainDataTypeA(ULONG type, APTR handle, const struct TagItem *attrs);
void ReleaseDataType(struct DataType *dt);
dt_object_t *NewDTObjectA(const char *name, const struct TagItem *attrs);
dt_object_t *dt_open_memory(const char *name, const UBYTE *buf, ULONG len);
void DisposeDTObject(dt_object_t *dto);
ULONG GetDTAttrsA(dt_object_t *dto, struct TagItem *attrs);
void dt_play_sound(const dt_object_t *dto);
void dt_stop_sound(void);

/* Individual clean-room decoders (also directly testable) */
int dt_decode_ilbm(const UBYTE *data, ULONG len, dt_object_t *out);
int dt_decode_bmp (const UBYTE *data, ULONG len, dt_object_t *out);
int dt_decode_png (const UBYTE *data, ULONG len, dt_object_t *out);
int dt_decode_jpeg(const UBYTE *data, ULONG len, dt_object_t *out);
int dt_decode_8svx(const UBYTE *data, ULONG len, dt_object_t *out);
int dt_decode_wav (const UBYTE *data, ULONG len, dt_object_t *out);
int dt_decode_anim(const UBYTE *data, ULONG len, dt_object_t *out);
int dt_decode_pdf (const UBYTE *data, ULONG len, dt_object_t *out);

#endif
