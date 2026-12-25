#include "wb_port.h"
#include "utility/tagitem.h"
#include "utility/hooks.h"
#include "utility/date.h"

/* Clean-room AmigaOS utility.library v40.1 */

struct TagItem *NextTagItem(struct TagItem **tagListPtr) {
    if (!tagListPtr || !*tagListPtr) return NULL;
    struct TagItem *t = *tagListPtr;
    for (int guard = 0; guard < 1024; guard++) {
        if (t->ti_Tag == TAG_DONE) {
            *tagListPtr = NULL;
            return NULL;
        }
        if (t->ti_Tag == TAG_IGNORE) {
            t++;
            continue;
        }
        if (t->ti_Tag == TAG_SKIP) {
            t += 1 + (int)t->ti_Data;
            continue;
        }
        if (t->ti_Tag == TAG_MORE) {
            t = (struct TagItem *)(uintptr_t)t->ti_Data;
            if (!t) { *tagListPtr = NULL; return NULL; }
            continue;
        }
        *tagListPtr = t + 1;
        return t;
    }
    *tagListPtr = NULL;
    return NULL;
}

struct TagItem *FindTagItem(Tag tagVal, const struct TagItem *tagList) {
    struct TagItem *ptr = (struct TagItem *)tagList;
    struct TagItem *ti;
    while ((ti = NextTagItem(&ptr)) != NULL) {
        if (ti->ti_Tag == tagVal) return ti;
    }
    return NULL;
}

IPTR GetTagData(Tag tagVal, IPTR defaultVal, const struct TagItem *tagList) {
    struct TagItem *ti = FindTagItem(tagVal, tagList);
    return ti ? ti->ti_Data : defaultVal;
}

BOOL TagInArray(Tag tagVal, const Tag *tagArray) {
    if (!tagArray) return FALSE;
    while (*tagArray != TAG_DONE) {
        if (*tagArray == tagVal) return TRUE;
        tagArray++;
    }
    return FALSE;
}

ULONG FilterTagItems(struct TagItem *tagList, const Tag *filterArray, ULONG logic) {
    ULONG valid = 0;
    struct TagItem *ptr = tagList;
    struct TagItem *ti;
    while ((ti = NextTagItem(&ptr)) != NULL) {
        BOOL in_arr = TagInArray(ti->ti_Tag, filterArray);
        BOOL keep = (logic == TAGFILTER_AND) ? in_arr : !in_arr;
        if (keep) valid++;
        else ti->ti_Tag = TAG_IGNORE;
    }
    return valid;
}

UBYTE Util_ToUpper(UBYTE c) {
    return (c >= 'a' && c <= 'z') ? (UBYTE)(c - 32) : c;
}

UBYTE Util_ToLower(UBYTE c) {
    return (c >= 'A' && c <= 'Z') ? (UBYTE)(c + 32) : c;
}

LONG Util_Stricmp(const char *s1, const char *s2) {
    if (!s1) s1 = "";
    if (!s2) s2 = "";
    while (*s1 && *s2) {
        int d = (int)Util_ToLower((UBYTE)*s1) - (int)Util_ToLower((UBYTE)*s2);
        if (d) return d;
        s1++; s2++;
    }
    return (int)Util_ToLower((UBYTE)*s1) - (int)Util_ToLower((UBYTE)*s2);
}

LONG Util_Strnicmp(const char *s1, const char *s2, LONG len) {
    if (!s1) s1 = "";
    if (!s2) s2 = "";
    for (LONG i = 0; i < len; i++) {
        UBYTE a = Util_ToLower((UBYTE)s1[i]);
        UBYTE b = Util_ToLower((UBYTE)s2[i]);
        if (a != b) return (LONG)a - (LONG)b;
        if (!a) return 0;
    }
    return 0;
}

LONG Util_SMult32(LONG a, LONG b) { return a * b; }
ULONG Util_UMult32(ULONG a, ULONG b) { return a * b; }
LONG Util_SDivMod32(LONG dividend, LONG divisor, LONG *rem) {
    if (divisor == 0) { if (rem) *rem = 0; return 0; }
    if (rem) *rem = dividend % divisor;
    return dividend / divisor;
}
ULONG Util_UDivMod32(ULONG dividend, ULONG divisor, ULONG *rem) {
    if (divisor == 0) { if (rem) *rem = 0; return 0; }
    if (rem) *rem = dividend % divisor;
    return dividend / divisor;
}

#ifdef __m68k__
extern ULONG k68_call_hook_abi(struct Hook *hook, APTR object, APTR paramPacket);
#endif

ULONG CallHookPkt(struct Hook *hook, APTR object, APTR paramPacket) {
    if (!hook || !hook->h_Entry) return 0;
#ifdef __m68k__
    return k68_call_hook_abi(hook, object, paramPacket);
#else
    return hook->h_Entry(hook, object, paramPacket);
#endif
}

/* Amiga epoch: January 1, 1978 00:00:00 */
static int is_leap(int y) {
    return (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0));
}
static int days_in_month(int y, int m) {
    static const int dm[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    if (m < 1 || m > 12) return 30;
    return (m == 2 && is_leap(y)) ? 29 : dm[m - 1];
}

void Amiga2Date(ULONG seconds, struct ClockData *r) {
    if (!r) return;
    ULONG days = seconds / 86400U;
    ULONG rem  = seconds % 86400U;
    r->hour = (UWORD)(rem / 3600U); rem %= 3600U;
    r->min  = (UWORD)(rem / 60U);
    r->sec  = (UWORD)(rem % 60U);
    r->wday = (UWORD)(days % 7U); /* Jan 1 1978 was Sunday (0) */
    int y = 1978;
    for (;;) {
        ULONG yd = is_leap(y) ? 366U : 365U;
        if (days < yd) break;
        days -= yd;
        y++;
    }
    int m = 1;
    while (m <= 12) {
        ULONG md = (ULONG)days_in_month(y, m);
        if (days < md) break;
        days -= md;
        m++;
    }
    r->year  = (UWORD)y;
    r->month = (UWORD)m;
    r->mday  = (UWORD)(days + 1U);
}

ULONG CheckDate(const struct ClockData *d) {
    if (!d) return 0;
    if (d->year < 1978 || d->month < 1 || d->month > 12) return 0;
    if (d->mday < 1 || d->mday > (UWORD)days_in_month(d->year, d->month)) return 0;
    if (d->hour > 23 || d->min > 59 || d->sec > 59) return 0;
    return Date2Amiga(d);
}

ULONG Date2Amiga(const struct ClockData *d) {
    if (!d || d->year < 1978) return 0;
    ULONG days = 0;
    for (int y = 1978; y < (int)d->year; y++) days += is_leap(y) ? 366U : 365U;
    for (int m = 1; m < (int)d->month; m++) days += (ULONG)days_in_month(d->year, m);
    if (d->mday > 0) days += (ULONG)(d->mday - 1U);
    return days * 86400U + (ULONG)d->hour * 3600U + (ULONG)d->min * 60U + (ULONG)d->sec;
}

ULONG PackBoolTags(ULONG initialFlags, const struct TagItem *tagList, const struct TagItem *boolMap) {
    ULONG flags = initialFlags;
    struct TagItem *p = (struct TagItem *)tagList, *ti;
    while ((ti = NextTagItem(&p)) != NULL) {
        struct TagItem *m = FindTagItem(ti->ti_Tag, boolMap);
        if (m) {
            if (ti->ti_Data) flags |= m->ti_Data;
            else flags &= ~m->ti_Data;
        }
    }
    return flags;
}

void FilterTagChanges(struct TagItem *changeList, struct TagItem *originalList, ULONG apply) {
    struct TagItem *p = changeList, *ti;
    while ((ti = NextTagItem(&p)) != NULL) {
        struct TagItem *orig = FindTagItem(ti->ti_Tag, originalList);
        if (!orig) continue;
        if (orig->ti_Data == ti->ti_Data) ti->ti_Tag = TAG_IGNORE;
        else if (apply) orig->ti_Data = ti->ti_Data;
    }
}

void MapTags(struct TagItem *tagList, const struct TagItem *mapList, ULONG mapType) {
    struct TagItem *p = tagList, *ti;
    while ((ti = NextTagItem(&p)) != NULL) {
        struct TagItem *m = FindTagItem(ti->ti_Tag, mapList);
        if (m) ti->ti_Tag = m->ti_Data;
        else if (mapType == 0) ti->ti_Tag = TAG_IGNORE; /* MAP_REMOVE_NOT_FOUND */
    }
}

void RefreshTagItemClones(struct TagItem *clone, const struct TagItem *original) {
    if (!clone || !original) return;
    struct TagItem *p = (struct TagItem *)original, *ti;
    int i = 0;
    while ((ti = NextTagItem(&p)) != NULL) clone[i++] = *ti;
    clone[i].ti_Tag = TAG_DONE;
    clone[i].ti_Data = 0;
}

void ApplyTagChanges(struct TagItem *list, const struct TagItem *changeList) {
    struct TagItem *p = (struct TagItem *)changeList, *ti;
    while ((ti = NextTagItem(&p)) != NULL) {
        struct TagItem *dst = FindTagItem(ti->ti_Tag, list);
        if (dst) dst->ti_Data = ti->ti_Data;
    }
}

uint64_t Util_SMult64(LONG a, LONG b)   { return (uint64_t)((int64_t)a * (int64_t)b); }
uint64_t Util_UMult64(ULONG a, ULONG b) { return (uint64_t)a * (uint64_t)b; }

static ULONG g_unique_id = 1;
ULONG Util_GetUniqueID(void) { return g_unique_id++; }

struct NamedObject {
    struct Node no_Node;
    APTR        no_Object;
    ULONG       no_SpaceSize;
    struct NamedObject *no_Next;
};
static struct NamedObject *g_named_objs = NULL;

struct NamedObject *AllocNamedObjectA(const char *name, const struct TagItem *tags) {
    (void)tags;
    if (!name) return NULL;
    struct NamedObject *no = (struct NamedObject *)wb_zalloc(sizeof(*no));
    if (!no) return NULL;
    size_t nl = wb_strlen(name);
    char *nc = (char *)wb_malloc(nl + 1);
    if (!nc) { wb_free(no); return NULL; }
    wb_strcpy(nc, name);
    no->no_Node.ln_Name = nc;
    return no;
}
void FreeNamedObject(struct NamedObject *no) {
    if (!no) return;
    if (no->no_Node.ln_Name) wb_free(no->no_Node.ln_Name);
    wb_free(no);
}
BOOL AddNamedObject(struct NamedObject *ns, struct NamedObject *obj) {
    (void)ns;
    if (!obj) return FALSE;
    obj->no_Next = g_named_objs;
    g_named_objs = obj;
    return TRUE;
}
struct NamedObject *FindNamedObject(struct NamedObject *ns, const char *name, struct NamedObject *last) {
    (void)ns;
    struct NamedObject *cur = last ? last->no_Next : g_named_objs;
    while (cur) {
        if (!name || (cur->no_Node.ln_Name && Util_Stricmp(cur->no_Node.ln_Name, name) == 0)) return cur;
        cur = cur->no_Next;
    }
    return NULL;
}
void ReleaseNamedObject(struct NamedObject *obj) { (void)obj; }
void RemNamedObject(struct NamedObject *obj, struct Message *msg) {
    (void)msg;
    struct NamedObject **pp = &g_named_objs;
    while (*pp) {
        if (*pp == obj) { *pp = obj->no_Next; obj->no_Next = NULL; return; }
        pp = &(*pp)->no_Next;
    }
}
STRPTR NamedObjectName(struct NamedObject *obj) { return obj ? obj->no_Node.ln_Name : NULL; }

struct TagItem *AllocateTagItems(ULONG numTags) {
    ULONG n = numTags ? numTags : 1U;
    struct TagItem *t = (struct TagItem *)wb_zalloc((size_t)n * sizeof(struct TagItem));
    return t;
}

void FreeTagItems(struct TagItem *tagList) {
    if (tagList) wb_free(tagList);
}

struct TagItem *CloneTagItems(const struct TagItem *original) {
    if (!original) return AllocateTagItems(1U);
    ULONG cnt = 0;
    struct TagItem *p = (struct TagItem *)original;
    while (NextTagItem(&p) != NULL) cnt++;
    struct TagItem *out = AllocateTagItems(cnt + 1U);
    if (!out) return NULL;
    RefreshTagItemClones(out, original);
    return out;
}

LONG AttemptRemNamedObject(struct NamedObject *obj) {
    if (!obj) return 0;
    RemNamedObject(obj, NULL);
    return 0;
}

/* Clean-room Amiga PackStructureTags / UnpackStructureTags interpreter */
ULONG PackStructureTags(APTR pack, const ULONG *packTable, const struct TagItem *tagList) {
    if (!pack || !packTable || !tagList) return 0;
    UBYTE *dst = (UBYTE *)pack;
    Tag base = 0;
    ULONG count = 0;
    for (int i = 0; i < 256 && packTable[i] != 0; i++) {
        ULONG ent = packTable[i];
        if ((ent & 0xF0000000U) == 0x80000000U) { base = ent; continue; } /* PACK_STARTTABLE */
        if ((ent & 0xFFFF0000U) == 0xFFFF0000U) continue; /* PACK_NEWOFFSET */
        if (base == 0) continue;
        ULONG tag_off = (ent >> 16) & 0x0FFFU;
        ULONG struct_off = ent & 0x1FFFU;
        ULONG mode = (ent >> 28) & 0x0FU;
        struct TagItem *ti = FindTagItem(base + tag_off, tagList);
        if (!ti) continue;
        if (mode == 0x04U || mode == 0x00U) { /* LONG */
            ULONG *lp = (ULONG *)(dst + struct_off);
            *lp = (ULONG)ti->ti_Data;
            count++;
        } else if (mode == 0x02U) { /* WORD */
            UWORD *wp = (UWORD *)(dst + struct_off);
            *wp = (UWORD)ti->ti_Data;
            count++;
        } else if (mode == 0x01U) { /* BYTE */
            dst[struct_off] = (UBYTE)ti->ti_Data;
            count++;
        }
    }
    return count;
}

ULONG UnpackStructureTags(CONST_APTR pack, const ULONG *packTable, struct TagItem *tagList) {
    if (!pack || !packTable || !tagList) return 0;
    const UBYTE *src = (const UBYTE *)pack;
    Tag base = 0;
    ULONG count = 0;
    for (int i = 0; i < 256 && packTable[i] != 0; i++) {
        ULONG ent = packTable[i];
        if ((ent & 0xF0000000U) == 0x80000000U) { base = ent; continue; }
        if ((ent & 0xFFFF0000U) == 0xFFFF0000U) continue;
        if (base == 0) continue;
        ULONG tag_off = (ent >> 16) & 0x0FFFU;
        ULONG struct_off = ent & 0x1FFFU;
        ULONG mode = (ent >> 28) & 0x0FU;
        struct TagItem *ti = FindTagItem(base + tag_off, tagList);
        if (!ti || !ti->ti_Data) continue;
        IPTR *out = (IPTR *)(uintptr_t)ti->ti_Data;
        if (mode == 0x04U || mode == 0x00U) {
            *out = (IPTR)(*(const ULONG *)(src + struct_off));
            count++;
        } else if (mode == 0x02U) {
            *out = (IPTR)(*(const UWORD *)(src + struct_off));
            count++;
        } else if (mode == 0x01U) {
            *out = (IPTR)src[struct_off];
            count++;
        }
    }
    return count;
}

