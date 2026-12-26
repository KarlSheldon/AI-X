#ifndef LIBRARIES_LOCALE_H
#define LIBRARIES_LOCALE_H
#include "exec/types.h"

struct Locale {
    char loc_LocaleName[32];
    char loc_LanguageName[32];
    char loc_DecimalPoint[4];
    char loc_GroupSeparator[4];
    char loc_DateFormat[24];
    char loc_TimeFormat[24];
};

struct Locale *OpenLocale(const char *name);
void CloseLocale(struct Locale *loc);
void locale_set_default(const char *name);
const char *locale_current_name(void);
BOOL loc_parse_country_mem(const UBYTE *buf, ULONG len, struct Locale *loc);
STRPTR GetLocaleStr(const struct Locale *loc, ULONG strNum);
BOOL Loc_IsAlNum(UBYTE c);
BOOL Loc_IsAlpha(UBYTE c);
BOOL Loc_IsDigit(UBYTE c);
BOOL Loc_IsSpace(UBYTE c);
ULONG ConvertHSBToRGB(ULONG h, ULONG s, ULONG b);
void ConvertRGBToHSB(ULONG rgb, ULONG *out_h, ULONG *out_s, ULONG *out_b);

#endif
