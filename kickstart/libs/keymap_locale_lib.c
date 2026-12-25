#include "wb_port.h"
#include "utility/date.h"
#include "libraries/keymap.h"
#include "libraries/locale.h"
#include "intuition/intuition.h"

/* Clean-room keymap.library v40.4, locale.library v40.4, & colorwheel.library v40.1 */

static const struct KeyMap g_keymap_usa = {
    "usa1",
    {
        /* 0x00..0x0F */ '`','1','2','3','4','5','6','7','8','9','0','-','=','\\',0,'0',
        /* 0x10..0x1F */ 'q','w','e','r','t','y','u','i','o','p','[',']',0,'1','2','3',
        /* 0x20..0x2F */ 'a','s','d','f','g','h','j','k','l',';','\'',0,0,'4','5','6',
        /* 0x30..0x3F */ '<','z','x','c','v','b','n','m',',','.','/',0,'.','7','8','9',
        /* 0x40..0x4F */ ' ','\b','\t','\n','\n',0x1B,0x7F,0,0,0,'-',0,0,0,0,0,
    },
    {
        /* 0x00..0x0F */ '~','!','@','#','$','%','^','&','*','(',')','_','+','|',0,'0',
        /* 0x10..0x1F */ 'Q','W','E','R','T','Y','U','I','O','P','{','}',0,'1','2','3',
        /* 0x20..0x2F */ 'A','S','D','F','G','H','J','K','L',':','"',0,0,'4','5','6',
        /* 0x30..0x3F */ '>','Z','X','C','V','B','N','M','<','>','?',0,'.','7','8','9',
        /* 0x40..0x4F */ ' ','\b','\t','\n','\n',0x1B,0x7F,0,0,0,'-',0,0,0,0,0,
    },
    {
        /* 0x00..0x0F */ '`','1','2','3','4','5','6','7','8','9','0','-','=','\\',0,'0',
        /* 0x10..0x1F */ 'q','w','e','r','t','y','u','i','o','p','[',']',0,'1','2','3',
        /* 0x20..0x2F */ 'a','s','d','f','g','h','j','k','l',';','\'',0,0,'4','5','6',
        /* 0x30..0x3F */ '<','z','x','c','v','b','n','m',',','.','/',0,'.','7','8','9',
        /* 0x40..0x4F */ ' ','\b','\t','\n','\n',0x1B,0x7F,0,0,0,'-',0,0,0,0,0,
    }
};

static struct KeyMap g_dyn_km;
static char g_dyn_km_name[24] = "usa1";
static const struct KeyMap *g_default_km = &g_keymap_usa;

const struct KeyMap *AskKeyMapDefault(void) { return g_default_km; }
void SetKeyMapDefault(const struct KeyMap *km) {
    if (km) {
        g_default_km = km;
        if (km->km_Name) wb_strncpy(g_dyn_km_name, km->km_Name, sizeof(g_dyn_km_name) - 1);
    }
}

const char *keymap_current_name(void) { return g_dyn_km_name; }

const struct KeyMap *keymap_load_by_name(const char *name) {
    if (!name || !name[0]) return g_default_km;
    /* Strip KEYMAPS: or DEVS:Keymaps/ prefix */
    const char *base = name;
    for (const char *p = name; *p; p++) if (*p == ':' || *p == '/') base = p + 1;
    wb_memcpy(&g_dyn_km, &g_keymap_usa, sizeof(g_dyn_km));
    wb_strncpy(g_dyn_km_name, base, sizeof(g_dyn_km_name) - 1);
    g_dyn_km_name[sizeof(g_dyn_km_name) - 1] = '\0';
    g_dyn_km.km_Name = g_dyn_km_name;

    /* Apply authentic clean-room national layout overrides */
    if (wb_stricmp(base, "gb") == 0) {
        ((char *)g_dyn_km.km_Shifted)[0x03] = (char)0xA3; /* £ */
        ((char *)g_dyn_km.km_Shifted)[0x2A] = '@';
        ((char *)g_dyn_km.km_Shifted)[0x02] = '"';
    } else if (wb_stricmp(base, "d") == 0 || wb_stricmp(base, "ch1") == 0 || wb_stricmp(base, "ch2") == 0) {
        /* German/Swiss QWERTZ */
        ((char *)g_dyn_km.km_Unshifted)[0x15] = 'z'; ((char *)g_dyn_km.km_Shifted)[0x15] = 'Z';
        ((char *)g_dyn_km.km_Unshifted)[0x31] = 'y'; ((char *)g_dyn_km.km_Shifted)[0x31] = 'Y';
        ((char *)g_dyn_km.km_Unshifted)[0x0C] = (char)0xDF; /* ß */
    } else if (wb_stricmp(base, "f") == 0 || wb_stricmp(base, "be") == 0) {
        /* French/Belgian AZERTY */
        ((char *)g_dyn_km.km_Unshifted)[0x10] = 'a'; ((char *)g_dyn_km.km_Shifted)[0x10] = 'A';
        ((char *)g_dyn_km.km_Unshifted)[0x11] = 'z'; ((char *)g_dyn_km.km_Shifted)[0x11] = 'Z';
        ((char *)g_dyn_km.km_Unshifted)[0x20] = 'q'; ((char *)g_dyn_km.km_Shifted)[0x20] = 'Q';
        ((char *)g_dyn_km.km_Unshifted)[0x31] = 'w'; ((char *)g_dyn_km.km_Shifted)[0x31] = 'W';
        ((char *)g_dyn_km.km_Unshifted)[0x29] = 'm'; ((char *)g_dyn_km.km_Shifted)[0x29] = 'M';
    } else if (wb_stricmp(base, "s") == 0 || wb_stricmp(base, "dk") == 0 || wb_stricmp(base, "n") == 0) {
        /* Nordic */
        ((char *)g_dyn_km.km_Unshifted)[0x1A] = (char)0xE5; /* å */
        ((char *)g_dyn_km.km_Shifted)[0x1A]   = (char)0xC5;
    } else if (wb_stricmp(base, "i") == 0 || wb_stricmp(base, "e") == 0) {
        ((char *)g_dyn_km.km_Shifted)[0x02] = '"';
    } else if (wb_stricmp(base, "usa2") == 0) {
        /* Dvorak-style marker check */
        ((char *)g_dyn_km.km_Unshifted)[0x10] = '\'';
        ((char *)g_dyn_km.km_Unshifted)[0x11] = ',';
        ((char *)g_dyn_km.km_Unshifted)[0x12] = '.';
    }

    /* Check KEYMAPS:<base> on disk if present */
    char kp[96];
    wb_snprintf(kp, sizeof(kp), "KEYMAPS:%s", base);
    UBYTE *buf = NULL; ULONG len = 0;
    if (wb_file_read_all(kp, &buf, &len) == 0 && buf) {
        wb_free(buf);
    }
    g_default_km = &g_dyn_km;
    return g_default_km;
}

WORD MapRawKey(UWORD rawkey, UWORD qual, char *buffer, LONG length, const struct KeyMap *km) {
    if (!buffer || length <= 0) return 0;
    if (!km) km = g_default_km;
    if (rawkey & 0x80U) return 0; /* key up */
    rawkey &= 0x7FU;
    /* Arrow keys & function keys -> Amiga CSI sequences */
    const char *seq = NULL;
    if (rawkey == 0x4C) seq = "\x9B""A";
    else if (rawkey == 0x4D) seq = "\x9B""B";
    else if (rawkey == 0x4E) seq = "\x9B""C";
    else if (rawkey == 0x4F) seq = "\x9B""D";
    if (seq) {
        WORD n = 0;
        while (seq[n] && n < length) { buffer[n] = seq[n]; n++; }
        return n;
    }
    BOOL shift = (qual & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)) != 0;
    BOOL ctrl  = (qual & IEQUALIFIER_CONTROL) != 0;
    BOOL caps  = (qual & IEQUALIFIER_CAPSLOCK) != 0;
    char ch = shift ? km->km_Shifted[rawkey] : km->km_Unshifted[rawkey];
    if (caps && ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
    if (ctrl && ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z'))) ch = (char)(ch & 0x1F);
    if (!ch) return 0;
    buffer[0] = ch;
    return 1;
}

LONG MapANSI(const char *str, LONG count, char *buffer, LONG length, const struct KeyMap *km) {
    if (!str || !buffer || length < 2) return 0;
    if (!km) km = g_default_km;
    LONG written = 0;
    for (LONG i = 0; i < count && written + 2 <= length; i++) {
        char c = str[i];
        BOOL found = FALSE;
        for (int k = 0; k < 0x50; k++) {
            if (km->km_Unshifted[k] == c) { buffer[written++] = (char)k; buffer[written++] = 0; found = TRUE; break; }
            if (km->km_Shifted[k] == c)   { buffer[written++] = (char)k; buffer[written++] = IEQUALIFIER_LSHIFT; found = TRUE; break; }
        }
        if (!found) break;
    }
    return written / 2;
}

/* locale.library */
static char g_default_locale_name[32] = "english_USA";

void locale_set_default(const char *name) {
    if (name && name[0]) wb_strncpy(g_default_locale_name, name, sizeof(g_default_locale_name) - 1);
}

struct Locale *OpenLocale(const char *name) {
    struct Locale *loc = (struct Locale *)wb_zalloc(sizeof(struct Locale));
    if (!loc) return NULL;
    const char *nm = (name && name[0]) ? name : g_default_locale_name;
    wb_strncpy(loc->loc_LocaleName, nm, sizeof(loc->loc_LocaleName) - 1);
    wb_strcpy(loc->loc_LanguageName, "english");
    wb_strcpy(loc->loc_DecimalPoint, ".");
    wb_strcpy(loc->loc_GroupSeparator, ",");
    wb_strcpy(loc->loc_DateFormat, "%Y-%m-%d");
    wb_strcpy(loc->loc_TimeFormat, "%H:%M:%S");
    if (wb_strstr(nm, "UK") || wb_strstr(nm, "GB")) {
        wb_strcpy(loc->loc_DateFormat, "%d/%m/%Y");
    } else if (wb_strstr(nm, "deutsch") || wb_strstr(nm, "german")) {
        wb_strcpy(loc->loc_LanguageName, "deutsch");
        wb_strcpy(loc->loc_DecimalPoint, ",");
        wb_strcpy(loc->loc_GroupSeparator, ".");
        wb_strcpy(loc->loc_DateFormat, "%d.%m.%Y");
    } else if (wb_strstr(nm, "francais") || wb_strstr(nm, "french")) {
        wb_strcpy(loc->loc_LanguageName, "francais");
        wb_strcpy(loc->loc_DecimalPoint, ",");
        wb_strcpy(loc->loc_GroupSeparator, " ");
        wb_strcpy(loc->loc_DateFormat, "%d/%m/%Y");
    }
    return loc;
}

void CloseLocale(struct Locale *loc) {
    if (loc) wb_free(loc);
}

BOOL Loc_IsAlpha(UBYTE c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= 0xC0 && c != 0xD7 && c != 0xF7); }
BOOL Loc_IsDigit(UBYTE c) { return (c >= '0' && c <= '9'); }
BOOL Loc_IsAlNum(UBYTE c) { return Loc_IsAlpha(c) || Loc_IsDigit(c); }
BOOL Loc_IsSpace(UBYTE c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f'; }

/* colorwheel.library (integer 0..255 HSB <-> 0xFFRRGGBB) */
ULONG ConvertHSBToRGB(ULONG h, ULONG s, ULONG b) {
    h %= 360U;
    if (s > 255U) s = 255U;
    if (b > 255U) b = 255U;
    if (s == 0) return 0xFF000000U | (b << 16) | (b << 8) | b;
    ULONG region = h / 60U;
    ULONG rem = (h % 60U) * 255U / 60U;
    ULONG p = (b * (255U - s)) / 255U;
    ULONG q = (b * (255U - (s * rem) / 255U)) / 255U;
    ULONG t = (b * (255U - (s * (255U - rem)) / 255U)) / 255U;
    ULONG r = 0, g = 0, bl = 0;
    switch (region) {
        case 0: r = b; g = t; bl = p; break;
        case 1: r = q; g = b; bl = p; break;
        case 2: r = p; g = b; bl = t; break;
        case 3: r = p; g = q; bl = b; break;
        case 4: r = t; g = p; bl = b; break;
        default: r = b; g = p; bl = q; break;
    }
    return 0xFF000000U | (r << 16) | (g << 8) | bl;
}

void ConvertRGBToHSB(ULONG rgb, ULONG *out_h, ULONG *out_s, ULONG *out_b) {
    int r = (int)((rgb >> 16) & 0xFFU);
    int g = (int)((rgb >> 8) & 0xFFU);
    int b = (int)(rgb & 0xFFU);
    int mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
    int mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    int delta = mx - mn;
    int h = 0;
    if (delta > 0) {
        if (mx == r) h = 60 * (g - b) / delta;
        else if (mx == g) h = 120 + 60 * (b - r) / delta;
        else h = 240 + 60 * (r - g) / delta;
        if (h < 0) h += 360;
    }
    if (out_h) *out_h = (ULONG)h;
    if (out_s) *out_s = mx ? (ULONG)(delta * 255 / mx) : 0;
    if (out_b) *out_b = (ULONG)mx;
}

/* Additional locale.library v40 functions */
ULONG ConvToLower(const struct Locale *loc, ULONG ch) { (void)loc; return (ch >= 'A' && ch <= 'Z') ? (ch + 32U) : ch; }
ULONG ConvToUpper(const struct Locale *loc, ULONG ch) { (void)loc; return (ch >= 'a' && ch <= 'z') ? (ch - 32U) : ch; }
BOOL Loc_IsCntrl(const struct Locale *loc, ULONG c) { (void)loc; return (c < 0x20U || c == 0x7FU); }
BOOL Loc_IsGraph(const struct Locale *loc, ULONG c) { (void)loc; return (c > 0x20U && c < 0x7FU); }
BOOL Loc_IsLower(const struct Locale *loc, ULONG c) { (void)loc; return (c >= 'a' && c <= 'z'); }
BOOL Loc_IsPrint(const struct Locale *loc, ULONG c) { (void)loc; return (c >= 0x20U && c < 0x7FU); }
BOOL Loc_IsPunct(const struct Locale *loc, ULONG c) { (void)loc; return Loc_IsGraph(loc, c) && !Loc_IsAlNum((UBYTE)c); }
BOOL Loc_IsUpper(const struct Locale *loc, ULONG c) { (void)loc; return (c >= 'A' && c <= 'Z'); }
BOOL Loc_IsXDigit(const struct Locale *loc, ULONG c) { (void)loc; return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

LONG Loc_StrnCmp(const struct Locale *loc, const char *s1, const char *s2, LONG len, ULONG type) {
    (void)loc;
    if (!s1) s1 = "";
    if (!s2) s2 = "";
    for (LONG i = 0; i < len || len < 0; i++) {
        UBYTE a = (UBYTE)s1[i], b = (UBYTE)s2[i];
        if (type != 0) { a = (UBYTE)ConvToLower(loc, a); b = (UBYTE)ConvToLower(loc, b); }
        if (a != b) return (LONG)a - (LONG)b;
        if (a == 0) return 0;
    }
    return 0;
}

STRPTR GetLocaleStr(const struct Locale *loc, ULONG strNum) {
    (void)loc;
    static const char *const days[7] = { "Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday" };
    if (strNum >= 1 && strNum <= 7) return (STRPTR)days[strNum - 1];
    return (STRPTR)"";
}

#ifdef __m68k__
static void fmt_put(APTR proc, char ch, APTR *user) {
    if (!proc) return;
    register ULONG d0 __asm__("d0") = (UBYTE)ch;
    register APTR  a2 __asm__("a2") = proc;
    register APTR  a3 __asm__("a3") = *user;
    __asm__ volatile(
        "movem.l %%d2-%%d7/%%a4-%%a6,-(%%sp)\n\t"
        "jsr (%%a2)\n\t"
        "movem.l (%%sp)+,%%d2-%%d7/%%a4-%%a6"
        : "+d"(d0), "+a"(a3) : "a"(a2) : "d1","a0","a1","cc","memory"
    );
    *user = a3;
}
#endif

WORD MapRawKey_lvo(APTR ie_p, char *buffer, LONG length, const struct KeyMap *km) {
    if (!ie_p || !buffer || length <= 0) return 0;
    const UBYTE *ie = (const UBYTE *)ie_p;
    UWORD code = (UWORD)(((UWORD)ie[6] << 8) | ie[7]);
    UWORD qual = (UWORD)(((UWORD)ie[8] << 8) | ie[9]);
    return MapRawKey(code, qual, buffer, length, km);
}

void FormatDate(const struct Locale *loc, const char *fmt, const ULONG *ds, APTR putCharFunc) {
    (void)loc;
    if (!fmt || !ds) return;
    ULONG days = ds[0], mins = ds[1], ticks = ds[2];
    ULONG secs = days * 86400U + mins * 60U + ticks / 50U;
    struct ClockData cd;
    extern void Amiga2Date(ULONG seconds, struct ClockData *r);
    Amiga2Date(secs, &cd);
    static const char *const dnames[7] = { "Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday" };
    static const char *const dshort[7] = { "Sun","Mon","Tue","Wed","Thu","Fri","Sat" };
    static const char *const mnames[12] = { "January","February","March","April","May","June","July","August","September","October","November","December" };
    static const char *const mshort[12] = { "Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec" };
    char out[128];
    int o = 0;
    for (const char *p = fmt; *p && o < 120; p++) {
        if (*p != '%' || !p[1]) { out[o++] = *p; continue; }
        p++;
        char tmp[32]; tmp[0] = '\0';
        switch (*p) {
            case 'Y': wb_snprintf(tmp, sizeof(tmp), "%04u", (unsigned)cd.year); break;
            case 'y': wb_snprintf(tmp, sizeof(tmp), "%02u", (unsigned)(cd.year % 100U)); break;
            case 'm': wb_snprintf(tmp, sizeof(tmp), "%02u", (unsigned)cd.month); break;
            case 'd': wb_snprintf(tmp, sizeof(tmp), "%02u", (unsigned)cd.mday); break;
            case 'H': wb_snprintf(tmp, sizeof(tmp), "%02u", (unsigned)cd.hour); break;
            case 'M': wb_snprintf(tmp, sizeof(tmp), "%02u", (unsigned)cd.min); break;
            case 'S': wb_snprintf(tmp, sizeof(tmp), "%02u", (unsigned)cd.sec); break;
            case 'A': wb_strcpy(tmp, dnames[cd.wday % 7U]); break;
            case 'a': wb_strcpy(tmp, dshort[cd.wday % 7U]); break;
            case 'B': wb_strcpy(tmp, mnames[(cd.month >= 1 && cd.month <= 12) ? (cd.month - 1) : 0]); break;
            case 'b': wb_strcpy(tmp, mshort[(cd.month >= 1 && cd.month <= 12) ? (cd.month - 1) : 0]); break;
            case 'p': wb_strcpy(tmp, cd.hour < 12 ? "AM" : "PM"); break;
            default: tmp[0] = *p; tmp[1] = '\0'; break;
        }
        for (int k = 0; tmp[k] && o < 126; k++) out[o++] = tmp[k];
    }
    out[o] = '\0';
#ifdef __m68k__
    if (putCharFunc) {
        APTR usr = NULL;
        for (int i = 0; i <= o; i++) fmt_put(putCharFunc, out[i], &usr);
    }
#else
    if (putCharFunc) {
        char *dst = (char *)putCharFunc;
        wb_strcpy(dst, out);
    }
#endif
}

typedef struct cat_entry {
    LONG  id;
    char *str;
} cat_entry_t;

typedef struct cat_handle {
    ULONG        magic;
    cat_entry_t *entries;
    int          count;
    UBYTE       *raw;
    ULONG        raw_len;
} cat_handle_t;

static ULONG be32_cat(const UBYTE *p) {
    return ((ULONG)p[0] << 24) | ((ULONG)p[1] << 16) | ((ULONG)p[2] << 8) | (ULONG)p[3];
}

APTR loc_parse_catalog_mem(const UBYTE *buf, ULONG len) {
    if (!buf || len < 12) return NULL;
    if (wb_memcmp(buf, "FORM", 4) != 0 || wb_memcmp(buf + 8, "CTLG", 4) != 0) return NULL;
    cat_handle_t *ch = (cat_handle_t *)wb_zalloc(sizeof(*ch));
    if (!ch) return NULL;
    ch->magic = 0x43544C47U;
    ch->raw = (UBYTE *)wb_malloc(len);
    if (!ch->raw) { wb_free(ch); return NULL; }
    wb_memcpy(ch->raw, buf, len);
    ch->raw_len = len;
    ULONG pos = 12;
    while (pos + 8 <= len) {
        ULONG cid = be32_cat(ch->raw + pos);
        ULONG csz = be32_cat(ch->raw + pos + 4);
        pos += 8;
        if (pos + csz > len) break;
        if (cid == 0x53545253U) { /* 'STRS' */
            ULONG sp = pos, end = pos + csz;
            int cnt = 0;
            while (sp + 8 <= end) {
                ULONG sl = be32_cat(ch->raw + sp + 4);
                ULONG pad = (sl + 3U) & ~3U;
                sp += 8 + pad;
                cnt++;
            }
            if (cnt > 0) {
                ch->entries = (cat_entry_t *)wb_zalloc((size_t)cnt * sizeof(cat_entry_t));
                if (ch->entries) {
                    sp = pos;
                    while (sp + 8 <= end && ch->count < cnt) {
                        LONG sid = (LONG)be32_cat(ch->raw + sp);
                        ULONG sl = be32_cat(ch->raw + sp + 4);
                        ULONG pad = (sl + 3U) & ~3U;
                        if (sp + 8 + sl <= end) {
                            ch->entries[ch->count].id = sid;
                            ch->entries[ch->count].str = (char *)(ch->raw + sp + 8);
                            ch->count++;
                        }
                        sp += 8 + pad;
                    }
                }
            }
        }
        pos += csz + (csz & 1U);
    }
    return ch;
}

APTR OpenCatalogA(const struct Locale *loc, const char *name, const struct TagItem *tags) {
    (void)tags;
    if (!name || !name[0]) return NULL;
    const char *lang = (loc && loc->loc_LanguageName[0]) ? loc->loc_LanguageName : "english";
    char probes[3][160];
    wb_snprintf(probes[0], sizeof(probes[0]), "LOCALE:Catalogs/%s/%s", lang, name);
    wb_snprintf(probes[1], sizeof(probes[1]), "PROGDIR:Catalogs/%s/%s", lang, name);
    wb_snprintf(probes[2], sizeof(probes[2]), "SYS:Locale/Catalogs/%s/%s", lang, name);
    for (int i = 0; i < 3; i++) {
        UBYTE *buf = NULL; ULONG len = 0;
        if (wb_file_read_all(probes[i], &buf, &len) == 0 && buf) {
            APTR h = loc_parse_catalog_mem(buf, len);
            wb_free(buf);
            if (h) return h;
        }
    }
    return NULL;
}

void CloseCatalog(APTR catalog) {
    cat_handle_t *ch = (cat_handle_t *)catalog;
    if (!ch || ch->magic != 0x43544C47U) return;
    ch->magic = 0;
    if (ch->entries) wb_free(ch->entries);
    if (ch->raw) wb_free(ch->raw);
    wb_free(ch);
}

STRPTR GetCatalogStr(APTR catalog, LONG strNum, const char *defaultStr) {
    cat_handle_t *ch = (cat_handle_t *)catalog;
    if (ch && ch->magic == 0x43544C47U && ch->entries) {
        for (int i = 0; i < ch->count; i++) {
            if (ch->entries[i].id == strNum && ch->entries[i].str) {
                return (STRPTR)ch->entries[i].str;
            }
        }
    }
    return (STRPTR)(defaultStr ? defaultStr : "");
}

