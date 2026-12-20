#ifndef LIBRARIES_DISKFONT_H
#define LIBRARIES_DISKFONT_H
#include "exec/types.h"
#include "graphics/text.h"

#define FCH_ID  0x0F00U
#define TFCH_ID 0x0F02U
#define OTAG_ID 0x80001001U

#define OT_Indirect     0x00010000U
#define OT_Level        (TAG_USER + 0x01U)
#define OT_DeviceDPI    (TAG_USER + 0x01U)
#define OT_DotSize      (TAG_USER + 0x02U)
#define OT_PointHeight  (TAG_USER + 0x08U)
#define OT_SetFactor    (TAG_USER + 0x09U)
#define OT_ShearSin     (TAG_USER + 0x0AU)
#define OT_ShearCos     (TAG_USER + 0x0BU)
#define OT_RotateSin    (TAG_USER + 0x0CU)
#define OT_RotateCos    (TAG_USER + 0x0DU)
#define OT_EmboldenX    (TAG_USER + 0x0EU)
#define OT_EmboldenY    (TAG_USER + 0x0FU)
#define OT_GlyphCode    (TAG_USER + 0x11U)
#define OT_GlyphWidth   (TAG_USER + 0x14U)
#define OT_GlyphMap     (TAG_USER + 0x20U)
#define OT_Engine       (TAG_USER + 0x0101U)
#define OT_Family       (TAG_USER + 0x0102U)
#define OT_FileIdent    (TAG_USER + 0x0100U)
#define OT_YSizeFactor  (TAG_USER + 0x0111U)
#define OT_SpaceWidth   (TAG_USER + 0x0112U)
#define OT_AvailSizes   (TAG_USER + 0x0120U)

#define AFF_MEMORY   0x01U
#define AFF_DISK     0x02U
#define AFF_SCALED   0x04U
#define AFF_BITMAP   0x08U
#define AFF_OTAG     0x10U
#define AFF_TAGGED   0x20U

struct FontContents {
    char  fc_FileName[256];
    UWORD fc_YSize;
    UBYTE fc_Style;
    UBYTE fc_Flags;
};

struct FontContentsHeader {
    UWORD fch_FileID;
    UWORD fch_NumEntries;
};

struct AvailFonts {
    UWORD af_Type;
    struct TextAttr af_Attr;
    char  af_Name[64];
    UBYTE af_FontKind; /* FONTKIND_* */
};

struct AvailFontsHeader {
    UWORD afh_NumEntries;
    struct AvailFonts afh_Entries[1];
};

struct GlyphMap {
    UWORD  glm_BMModulo;
    UWORD  glm_BMRows;
    UWORD  glm_BlackLeft;
    UWORD  glm_BlackTop;
    UWORD  glm_BlackWidth;
    UWORD  glm_BlackHeight;
    LONG   glm_XOrigin;
    LONG   glm_YOrigin;
    WORD   glm_X0, glm_Y0;
    WORD   glm_X1, glm_Y1;
    LONG   glm_Width;
    UBYTE *glm_BitMap; /* 8-bit anti-aliased alpha coverage */
};

struct GlyphEngine {
    struct Library *gle_Library;
    char  gle_Name[32];
    APTR  gle_Internal;
};

/* diskfont.library API */
void diskfont_set_search_dir(const char *dir);
struct TextFont *OpenDiskFont(const struct TextAttr *ta);
struct TextFont *OpenDiskFontPath(const char *fullpath, UWORD ysize, UBYTE style);
LONG AvailFonts(APTR buffer, LONG bufBytes, ULONG flags);
struct TextFont *NewScaledDiskFont(struct TextFont *sourceFont, struct TextAttr *destTextAttr);
void diskfont_fix_fonts(const char *fonts_dir);

/* bullet.library (Compugraphic Intellifont engine) API */
struct GlyphEngine *OpenEngine(void);
void CloseEngine(struct GlyphEngine *ge);
ULONG SetInfoA(struct GlyphEngine *ge, const struct TagItem *tagList);
ULONG ObtainInfoA(struct GlyphEngine *ge, struct TagItem *tagList);
void ReleaseInfoA(struct GlyphEngine *ge, const struct TagItem *tagList);

/* Internal font engine entry points (used by OpenDiskFont & unit tests) */
struct TextFont *font_builtin_topaz(UWORD ysize);
struct TextFont *font_load_amiga_bitmap(const char *path, const char *name, UWORD req_ysize, UBYTE style);
struct TextFont *font_open_intellifont(const char *otag_path, const char *type_path, UWORD px_size, UBYTE style);
struct TextFont *font_open_truetype(const char *ttf_path, UWORD px_size, UBYTE style);
struct TextFont *font_open_opentype(const char *otf_path, UWORD px_size, UBYTE style);
void font_clear_cache_all(void);

#endif
