#include "wb_port.h"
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

void FormatDate(const struct Locale *loc, const char *fmt, const ULONG *ds, APTR putCharFunc) {
    (void)loc; (void)fmt; (void)ds; (void)putCharFunc;
}

APTR OpenCatalogA(const struct Locale *loc, const char *name, const struct TagItem *tags) {
    (void)loc; (void)name; (void)tags;
    return NULL;
}
void CloseCatalog(APTR catalog) { (void)catalog; }
STRPTR GetCatalogStr(APTR catalog, LONG strNum, const char *defaultStr) {
    (void)catalog; (void)strNum;
    return (STRPTR)(defaultStr ? defaultStr : "");
}

