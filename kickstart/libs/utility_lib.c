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

ULONG GetTagData(Tag tagVal, ULONG defaultVal, const struct TagItem *tagList) {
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

ULONG CallHookPkt(struct Hook *hook, APTR object, APTR paramPacket) {
    if (!hook || !hook->h_Entry) return 0;
    return hook->h_Entry(hook, object, paramPacket);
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
