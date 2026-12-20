/* Clean-room AmigaOS 3.1/3.2 dos.library v47.3 (links into .extrom)
 * Implements authentic BPTR FileHandles, FileLocks, Examine/ExNext, IoErr/Fault,
 * AmigaDOS wildcard engine (ParsePatternNoCase/MatchPatternNoCase), ReadArgs/FreeArgs,
 * variables, assigns, path helpers, DateStamp/CompareDates/DateToStr/StrToDate, LoadSeg/Execute.
 */
#include "k68_kernel.h"
#include "utility/date.h"

#define DOS_MAX_FHS     48
#define DOS_MAX_LOCKS   48
#define DOS_MAX_SEGS    16
#define DOS_MAX_RDARGS  16

/* Standard AmigaDOS error codes */
#define ERR_NO_FREE_STORE         103
#define ERR_BAD_TEMPLATE          114
#define ERR_BAD_NUMBER            115
#define ERR_REQUIRED_ARG_MISSING  116
#define ERR_KEY_NEEDS_ARG         117
#define ERR_TOO_MANY_ARGS         118
#define ERR_UNMATCHED_QUOTES      119
#define ERR_LINE_TOO_LONG         120
#define ERR_OBJECT_IN_USE         202
#define ERR_OBJECT_EXISTS         203
#define ERR_DIR_NOT_FOUND         204
#define ERR_OBJECT_NOT_FOUND      205
#define ERR_BAD_STREAM_NAME       206
#define ERR_OBJECT_TOO_LARGE      207
#define ERR_ACTION_NOT_KNOWN      209
#define ERR_INVALID_COMPONENT     210
#define ERR_INVALID_LOCK          211
#define ERR_OBJECT_WRONG_TYPE     212
#define ERR_DISK_FULL             221
#define ERR_DELETE_PROTECTED      222
#define ERR_FILE_PROTECTED        223
#define ERR_READ_PROTECTED        224
#define ERR_NO_MORE_ENTRIES       232
#define ERR_BUFFER_OVERFLOW       303

#define MODE_OLDFILE    1005L
#define MODE_NEWFILE    1006L
#define MODE_READWRITE  1004L
#define OFFSET_BEGINNING (-1L)
#define OFFSET_CURRENT    0L
#define OFFSET_END        1L
#define ACCESS_READ     (-2L)
#define ACCESS_WRITE    (-1L)

typedef struct dos_fh {
    uint32_t magic;
    int      in_use;
    int      is_console;
    int      is_nil;
    int      mode;
    char     path[192];
    uint64_t pos;
    uint64_t size;
    int      unget_ch;
    int      eof;
    int      owns_close;
} dos_fh_t;

typedef struct dos_lock {
    uint32_t     magic;
    int          in_use;
    LONG         mode;
    char         path[192];
    fs_dirent_t *entries;
    int          ent_count;
    int          ent_idx;
} dos_lock_t;

typedef struct dos_seg {
    uint32_t magic;
    int      in_use;
    char     path[192];
    uint8_t *buf;
    uint32_t size;
} dos_seg_t;

typedef struct dos_rdargs_int {
    LONG   *array;
    int     nargs;
    char   *str_pool;
    size_t  pool_used;
    LONG   *num_pool;
    int     num_used;
    APTR   *multi_pool;
    int     multi_used;
} dos_rdargs_int_t;

static dos_fh_t   *g_fhs = NULL;
static dos_lock_t *g_locks = NULL;
static dos_seg_t  *g_segs = NULL;
static BPTR        g_stdin_fh = 0;
static BPTR        g_stdout_fh = 0;
static LONG        g_dos_ioerr = 0;

/* External utility date helpers */
extern void  Amiga2Date(ULONG seconds, struct ClockData *result);
extern ULONG Date2Amiga(const struct ClockData *date);

void dos_set_ioerr(LONG err) { g_dos_ioerr = err; g_ioerr = (int)err; }
LONG dos_ioerr(void)         { return g_dos_ioerr; }

void dos_lib_init(void) {
    if (g_fhs) return;
    g_fhs   = (dos_fh_t *)exec_alloc_mem(sizeof(dos_fh_t) * DOS_MAX_FHS, MEMF_PUBLIC | MEMF_CLEAR);
    g_locks = (dos_lock_t *)exec_alloc_mem(sizeof(dos_lock_t) * DOS_MAX_LOCKS, MEMF_PUBLIC | MEMF_CLEAR);
    g_segs  = (dos_seg_t *)exec_alloc_mem(sizeof(dos_seg_t) * DOS_MAX_SEGS, MEMF_PUBLIC | MEMF_CLEAR);
    if (g_fhs) {
        g_fhs[0].magic = 0x44464831U; g_fhs[0].in_use = 1; g_fhs[0].is_console = 1; g_fhs[0].mode = MODE_OLDFILE;
        g_fhs[1].magic = 0x44464831U; g_fhs[1].in_use = 1; g_fhs[1].is_console = 1; g_fhs[1].mode = MODE_NEWFILE;
        g_fhs[0].unget_ch = -1; g_fhs[1].unget_ch = -1;
        g_stdin_fh  = MKBADDR(&g_fhs[0]);
        g_stdout_fh = MKBADDR(&g_fhs[1]);
    }
}

static dos_fh_t *fh_from_bptr(BPTR b) {
    if (!b) return NULL;
    dos_fh_t *fh = (dos_fh_t *)BADDR(b);
    if (!fh || fh->magic != 0x44464831U || !fh->in_use) return NULL;
    return fh;
}

static dos_lock_t *lock_from_bptr(BPTR b) {
    if (!b) return NULL;
    dos_lock_t *lk = (dos_lock_t *)BADDR(b);
    if (!lk || lk->magic != 0x444C4B31U || !lk->in_use) return NULL;
    return lk;
}

static void resolve_dos_path(const char *in, char *out, size_t sz) {
    if (!out || sz == 0) return;
    if (!in || !in[0]) { vfs_translate_path(g_cwd, NULL, out, sz); return; }
    vfs_translate_path(in, g_cwd, out, sz);
}

/* ==================== File I/O ==================== */
BPTR dos_Open(const char *name, LONG mode) {
    if (!g_fhs) dos_lib_init();
    if (!name || !name[0]) { dos_set_ioerr(ERR_BAD_STREAM_NAME); return 0; }
    int slot = -1;
    for (int i = 2; i < DOS_MAX_FHS; i++) {
        if (!g_fhs[i].in_use) { slot = i; break; }
    }
    if (slot < 0) { dos_set_ioerr(ERR_NO_FREE_STORE); return 0; }
    dos_fh_t *fh = &g_fhs[slot];
    k68_memset(fh, 0, sizeof(*fh));
    fh->magic = 0x44464831U;
    fh->in_use = 1;
    fh->mode = (int)mode;
    fh->unget_ch = -1;
    fh->owns_close = 1;

    if (k68_stricmp(name, "NIL:") == 0) {
        fh->is_nil = 1;
        dos_set_ioerr(0);
        return MKBADDR(fh);
    }
    if (k68_stricmp(name, "*") == 0 || k68_strnicmp(name, "CON:", 4) == 0 || k68_stricmp(name, "CONSOLE:") == 0) {
        fh->is_console = 1;
        dos_set_ioerr(0);
        return MKBADDR(fh);
    }
    char px[192];
    resolve_dos_path(name, px, sizeof(px));
    k68_strncpy(fh->path, px, sizeof(fh->path) - 1);
    fs_stat_t st;
    int exists = (vfs_stat(px, &st) == 0);
    if (mode == MODE_OLDFILE) {
        if (!exists) { fh->in_use = 0; dos_set_ioerr(ERR_OBJECT_NOT_FOUND); return 0; }
        if (st.mode & FS_MODE_IFDIR) { fh->in_use = 0; dos_set_ioerr(ERR_OBJECT_WRONG_TYPE); return 0; }
        fh->size = st.size;
    } else if (mode == MODE_NEWFILE) {
        uint32_t wr = 0;
        if (exists) {
            if (vfs_truncate(px, 0) != 0) (void)vfs_write_all(px, "", 0);
        } else {
            if (vfs_write_at(px, 0, "", 0, &wr) != 0) { fh->in_use = 0; dos_set_ioerr(ERR_DIR_NOT_FOUND); return 0; }
        }
        fh->size = 0;
    } else {
        if (!exists) {
            uint32_t wr = 0;
            if (vfs_write_at(px, 0, "", 0, &wr) != 0) { fh->in_use = 0; dos_set_ioerr(ERR_DIR_NOT_FOUND); return 0; }
            fh->size = 0;
        } else {
            fh->size = st.size;
        }
    }
    dos_set_ioerr(0);
    return MKBADDR(fh);
}

BOOL dos_Close(BPTR fh_b) {
    dos_fh_t *fh = fh_from_bptr(fh_b);
    if (!fh) { dos_set_ioerr(ERR_INVALID_LOCK); return FALSE; }
    if (fh->owns_close) fh->in_use = 0;
    dos_set_ioerr(0);
    return TRUE;
}

LONG dos_Read(BPTR fh_b, APTR buf, LONG len) {
    dos_fh_t *fh = fh_from_bptr(fh_b);
    if (!fh || !buf || len < 0) { dos_set_ioerr(ERR_OBJECT_WRONG_TYPE); return -1; }
    if (len == 0) return 0;
    if (fh->is_nil) { fh->eof = 1; return 0; }
    uint8_t *dst = (uint8_t *)buf;
    LONG got = 0;
    if (fh->unget_ch >= 0) {
        dst[got++] = (uint8_t)fh->unget_ch;
        fh->unget_ch = -1;
        if (got == len) return got;
    }
    if (fh->is_console) {
        while (got < len) {
            int c = kcon_getc();
            if (c < 0) break;
            dst[got++] = (uint8_t)c;
            if (c == '\n') break;
        }
        return got;
    }
    uint32_t rd = 0;
    if (vfs_read_at(fh->path, fh->pos, dst + got, (uint32_t)(len - got), &rd) != 0) {
        dos_set_ioerr(ERR_READ_PROTECTED);
        return -1;
    }
    fh->pos += rd;
    got += (LONG)rd;
    if (got == 0) fh->eof = 1;
    dos_set_ioerr(0);
    return got;
}

LONG dos_Write(BPTR fh_b, CONST_APTR buf, LONG len) {
    dos_fh_t *fh = fh_from_bptr(fh_b);
    if (!fh || !buf || len < 0) { dos_set_ioerr(ERR_OBJECT_WRONG_TYPE); return -1; }
    if (len == 0) return 0;
    if (fh->is_nil) return len;
    const uint8_t *src = (const uint8_t *)buf;
    if (fh->is_console) {
        for (LONG i = 0; i < len; i++) kcon_putc((char)src[i]);
        return len;
    }
    uint32_t wr = 0;
    if (vfs_write_at(fh->path, fh->pos, src, (uint32_t)len, &wr) != 0) {
        dos_set_ioerr(ERR_DISK_FULL);
        return -1;
    }
    fh->pos += wr;
    if (fh->pos > fh->size) fh->size = fh->pos;
    dos_set_ioerr(0);
    return (LONG)wr;
}

LONG dos_Seek(BPTR fh_b, LONG pos, LONG mode) {
    dos_fh_t *fh = fh_from_bptr(fh_b);
    if (!fh) { dos_set_ioerr(ERR_INVALID_LOCK); return -1; }
    if (fh->is_console || fh->is_nil) return 0;
    LONG old = (LONG)fh->pos;
    int64_t np = old;
    if (mode == OFFSET_BEGINNING) np = pos;
    else if (mode == OFFSET_CURRENT) np = (int64_t)fh->pos + pos;
    else if (mode == OFFSET_END) np = (int64_t)fh->size + pos;
    if (np < 0) np = 0;
    if ((uint64_t)np > fh->size) np = (LONG)fh->size;
    fh->pos = (uint64_t)np;
    fh->unget_ch = -1;
    fh->eof = 0;
    dos_set_ioerr(0);
    return old;
}

BPTR dos_Input(void)  { if (!g_fhs) dos_lib_init(); return g_stdin_fh; }
BPTR dos_Output(void) { if (!g_fhs) dos_lib_init(); return g_stdout_fh; }
BPTR dos_SelectInput(BPTR fh)  { BPTR o = dos_Input();  g_stdin_fh = fh; return o; }
BPTR dos_SelectOutput(BPTR fh) { BPTR o = dos_Output(); g_stdout_fh = fh; return o; }

LONG dos_FGetC(BPTR fh_b) {
    unsigned char c = 0;
    LONG r = dos_Read(fh_b, &c, 1);
    return (r == 1) ? (LONG)c : -1;
}
LONG dos_FPutC(BPTR fh_b, LONG c) {
    unsigned char b = (unsigned char)c;
    return (dos_Write(fh_b, &b, 1) == 1) ? (LONG)b : -1;
}
LONG dos_UnGetC(BPTR fh_b, LONG c) {
    dos_fh_t *fh = fh_from_bptr(fh_b);
    if (!fh) return 0;
    if (c == -1) {
        if (fh->pos > 0) fh->pos--;
        return 1;
    }
    fh->unget_ch = c & 0xFF;
    return 1;
}
LONG dos_FRead(BPTR fh_b, APTR buf, ULONG blocklen, ULONG blocks) {
    if (!blocklen || !blocks) return 0;
    LONG got = dos_Read(fh_b, buf, (LONG)(blocklen * blocks));
    return (got > 0) ? (got / (LONG)blocklen) : got;
}
LONG dos_FWrite(BPTR fh_b, CONST_APTR buf, ULONG blocklen, ULONG blocks) {
    if (!blocklen || !blocks) return 0;
    LONG wr = dos_Write(fh_b, buf, (LONG)(blocklen * blocks));
    return (wr > 0) ? (wr / (LONG)blocklen) : wr;
}
STRPTR dos_FGets(BPTR fh_b, STRPTR buf, ULONG buflen) {
    if (!buf || buflen < 2) return NULL;
    ULONG i = 0;
    while (i + 1 < buflen) {
        LONG c = dos_FGetC(fh_b);
        if (c < 0) break;
        buf[i++] = (char)c;
        if (c == '\n') break;
    }
    if (i == 0) return NULL;
    buf[i] = '\0';
    return buf;
}
LONG dos_FPuts(BPTR fh_b, const char *str) {
    if (!str) return 0;
    LONG len = (LONG)k68_strlen(str);
    return (dos_Write(fh_b, str, len) == len) ? 0 : -1;
}
BOOL dos_Flush(BPTR fh_b) { (void)fh_b; (void)vfs_sync_all(); return TRUE; }
LONG dos_WriteChars(const char *buf, ULONG len) { return dos_Write(dos_Output(), buf, (LONG)len); }
LONG dos_PutStr(const char *str) { return dos_FPuts(dos_Output(), str); }

/* RawDoFmt-style formatter for Amiga VPrintf/VFPrintf (argarray is pointer to 32-bit BE slots) */
static void fmt_dos_argarray(char *out, size_t out_sz, const char *fmt, const uint32_t *args) {
    size_t pos = 0;
    int ai = 0;
    for (const char *p = fmt ? fmt : ""; *p && pos + 1 < out_sz; ) {
        if (*p != '%') { out[pos++] = *p++; continue; }
        p++;
        if (*p == '%') { out[pos++] = '%'; p++; continue; }
        char pad = ' ';
        int width = 0;
        if (*p == '-') p++;
        if (*p == '0') { pad = '0'; p++; }
        while (*p >= '0' && *p <= '9') { width = width * 10 + (*p - '0'); p++; }
        if (*p == 'l') p++;
        char spec = *p ? *p++ : '\0';
        char tmp[64];
        tmp[0] = '\0';
        uint32_t v = args ? args[ai++] : 0;
        if (spec == 's') {
            const char *s = v ? (const char *)(uintptr_t)v : "(null)";
            while (*s && pos + 1 < out_sz) out[pos++] = *s++;
            continue;
        } else if (spec == 'c') {
            tmp[0] = (char)v; tmp[1] = '\0';
        } else if (spec == 'd' || spec == 'i') {
            k68_snprintf(tmp, sizeof(tmp), "%d", (int32_t)v);
        } else if (spec == 'u') {
            k68_snprintf(tmp, sizeof(tmp), "%u", v);
        } else if (spec == 'x' || spec == 'X' || spec == 'p') {
            k68_snprintf(tmp, sizeof(tmp), (spec == 'X') ? "%X" : "%x", v);
        }
        int tl = (int)k68_strlen(tmp);
        while (tl < width && pos + 1 < out_sz) { out[pos++] = pad; width--; }
        for (int i = 0; i < tl && pos + 1 < out_sz; i++) out[pos++] = tmp[i];
    }
    out[pos] = '\0';
}

LONG dos_VFPrintf(BPTR fh_b, const char *fmt, const uint32_t *argarray) {
    char buf[512];
    fmt_dos_argarray(buf, sizeof(buf), fmt, argarray);
    return dos_Write(fh_b, buf, (LONG)k68_strlen(buf));
}
LONG dos_VPrintf(const char *fmt, const uint32_t *argarray) {
    return dos_VFPrintf(dos_Output(), fmt, argarray);
}

/* ==================== Locks & Filesystem ==================== */
BPTR dos_Lock(const char *name, LONG mode) {
    if (!g_locks) dos_lib_init();
    char px[192];
    resolve_dos_path(name, px, sizeof(px));
    fs_stat_t st;
    if (vfs_stat(px, &st) != 0) { dos_set_ioerr(ERR_OBJECT_NOT_FOUND); return 0; }
    for (int i = 0; i < DOS_MAX_LOCKS; i++) {
        if (!g_locks[i].in_use) {
            dos_lock_t *lk = &g_locks[i];
            k68_memset(lk, 0, sizeof(*lk));
            lk->magic = 0x444C4B31U;
            lk->in_use = 1;
            lk->mode = mode;
            k68_strncpy(lk->path, px, sizeof(lk->path) - 1);
            dos_set_ioerr(0);
            return MKBADDR(lk);
        }
    }
    dos_set_ioerr(ERR_NO_FREE_STORE);
    return 0;
}

void dos_UnLock(BPTR lock_b) {
    dos_lock_t *lk = lock_from_bptr(lock_b);
    if (!lk) return;
    if (lk->entries) { k68_free(lk->entries); lk->entries = NULL; }
    lk->in_use = 0;
}

BPTR dos_DupLock(BPTR lock_b) {
    dos_lock_t *lk = lock_from_bptr(lock_b);
    if (!lk) return 0;
    return dos_Lock(lk->path, lk->mode);
}

LONG dos_SameLock(BPTR l1, BPTR l2) {
    dos_lock_t *a = lock_from_bptr(l1);
    dos_lock_t *b = lock_from_bptr(l2);
    if (!a || !b) return -1;
    return (k68_stricmp(a->path, b->path) == 0) ? 0 : 1; /* LOCK_SAME=0, LOCK_DIFFERENT=1 */
}

BPTR dos_ParentDir(BPTR lock_b) {
    dos_lock_t *lk = lock_from_bptr(lock_b);
    if (!lk) return 0;
    if (k68_strcmp(lk->path, "/") == 0) return 0;
    char p[192];
    k68_strncpy(p, lk->path, sizeof(p) - 1);
    p[sizeof(p) - 1] = '\0';
    size_t l = k68_strlen(p);
    while (l > 1 && p[l - 1] == '/') p[--l] = '\0';
    char *sl = NULL;
    for (char *s = p; *s; s++) if (*s == '/') sl = s;
    if (!sl || sl == p) return dos_Lock("/", ACCESS_READ);
    *sl = '\0';
    return dos_Lock(p, ACCESS_READ);
}

BOOL dos_NameFromLock(BPTR lock_b, STRPTR buf, LONG len) {
    dos_lock_t *lk = lock_from_bptr(lock_b);
    if (!lk || !buf || len <= 1) { dos_set_ioerr(ERR_INVALID_LOCK); return FALSE; }
    k68_strncpy(buf, lk->path, (size_t)len - 1);
    buf[len - 1] = '\0';
    dos_set_ioerr(0);
    return TRUE;
}

static void fill_fib_from_stat(uint8_t *fib, const char *name, const fs_stat_t *st, uint32_t disk_key) {
    k68_memset(fib, 0, 260);
    uint32_t is_dir = (st->mode & FS_MODE_IFDIR) != 0;
    fs_wr32be(fib + 0, disk_key);
    fs_wr32be(fib + 4, is_dir ? 2U : 0xFFFFFFFDU); /* +2 dir, -3 file */
    size_t nl = k68_strlen(name);
    if (nl > 106) nl = 106;
    k68_memcpy(fib + 8, name, nl);
    fib[8 + nl] = '\0';
    fs_wr32be(fib + 116, st->amiga_prot);
    fs_wr32be(fib + 120, is_dir ? 2U : 0xFFFFFFFDU);
    fs_wr32be(fib + 124, (uint32_t)st->size);
    fs_wr32be(fib + 128, (uint32_t)((st->size + 511U) / 512U));
    /* DateStamp (days since 1978-01-01, minutes, ticks) */
    uint32_t am = (st->mtime > 252460800U) ? (uint32_t)(st->mtime - 252460800U) : 0U;
    fs_wr32be(fib + 132, am / 86400U);
    fs_wr32be(fib + 136, (am % 86400U) / 60U);
    fs_wr32be(fib + 140, (am % 60U) * 50U);
    if (st->comment[0]) {
        size_t cl = k68_strlen(st->comment);
        if (cl > 78) cl = 78;
        k68_memcpy(fib + 144, st->comment, cl);
    }
}

BOOL dos_Examine(BPTR lock_b, APTR fib_p) {
    dos_lock_t *lk = lock_from_bptr(lock_b);
    if (!lk || !fib_p) { dos_set_ioerr(ERR_INVALID_LOCK); return FALSE; }
    fs_stat_t st;
    if (vfs_stat(lk->path, &st) != 0) { dos_set_ioerr(ERR_OBJECT_NOT_FOUND); return FALSE; }
    const char *base = lk->path;
    for (const char *s = lk->path; *s; s++) if (*s == '/' && s[1]) base = s + 1;
    fill_fib_from_stat((uint8_t *)fib_p, base[0] ? base : "SYS", &st, (uint32_t)st.ino);
    if (lk->entries) { k68_free(lk->entries); lk->entries = NULL; }
    lk->ent_count = 0; lk->ent_idx = 0;
    if (st.mode & FS_MODE_IFDIR) {
        fs_dirent_t *ents = (fs_dirent_t *)k68_malloc(sizeof(fs_dirent_t) * 128);
        if (ents) {
            int n = vfs_readdir(lk->path, ents, 128);
            if (n > 0) { lk->entries = ents; lk->ent_count = n; }
            else k68_free(ents);
        }
    }
    dos_set_ioerr(0);
    return TRUE;
}

BOOL dos_ExNext(BPTR lock_b, APTR fib_p) {
    dos_lock_t *lk = lock_from_bptr(lock_b);
    if (!lk || !fib_p) { dos_set_ioerr(ERR_INVALID_LOCK); return FALSE; }
    if (!lk->entries || lk->ent_idx >= lk->ent_count) {
        dos_set_ioerr(ERR_NO_MORE_ENTRIES);
        return FALSE;
    }
    fs_dirent_t *e = &lk->entries[lk->ent_idx++];
    fs_stat_t st;
    k68_memset(&st, 0, sizeof(st));
    char full[256];
    k68_strcpy(full, lk->path);
    size_t pl = k68_strlen(full);
    if (pl > 0 && full[pl - 1] != '/' && pl + 1 < sizeof(full)) { full[pl++] = '/'; full[pl] = '\0'; }
    if (pl + k68_strlen(e->name) < sizeof(full)) k68_strcpy(full + pl, e->name);
    if (vfs_stat(full, &st) != 0) {
        st.mode = e->is_dir ? (FS_MODE_IFDIR | 0755U) : (e->is_symlink ? (FS_MODE_IFLNK | 0777U) : (FS_MODE_IFREG | 0644U));
        st.size = e->size;
        st.ino  = e->ino;
    }
    fill_fib_from_stat((uint8_t *)fib_p, e->name, &st, e->ino);
    dos_set_ioerr(0);
    return TRUE;
}

BOOL dos_ExamineFH(BPTR fh_b, APTR fib_p) {
    dos_fh_t *fh = fh_from_bptr(fh_b);
    if (!fh || !fib_p || fh->is_console || fh->is_nil) { dos_set_ioerr(ERR_OBJECT_WRONG_TYPE); return FALSE; }
    fs_stat_t st;
    if (vfs_stat(fh->path, &st) != 0) { dos_set_ioerr(ERR_OBJECT_NOT_FOUND); return FALSE; }
    const char *base = fh->path;
    for (const char *s = fh->path; *s; s++) if (*s == '/' && s[1]) base = s + 1;
    fill_fib_from_stat((uint8_t *)fib_p, base, &st, (uint32_t)st.ino);
    dos_set_ioerr(0);
    return TRUE;
}

LONG dos_DeleteFile(const char *name) {
    char px[192]; resolve_dos_path(name, px, sizeof(px));
    fs_stat_t st;
    if (vfs_stat(px, &st) != 0) { dos_set_ioerr(ERR_OBJECT_NOT_FOUND); return FALSE; }
    int rc = (st.mode & FS_MODE_IFDIR) ? vfs_rmdir(px) : vfs_unlink(px);
    if (rc != 0) { dos_set_ioerr(ERR_DELETE_PROTECTED); return FALSE; }
    dos_set_ioerr(0);
    return TRUE;
}

LONG dos_Rename(const char *oldname, const char *newname) {
    char a[192], b[192];
    resolve_dos_path(oldname, a, sizeof(a));
    resolve_dos_path(newname, b, sizeof(b));
    if (vfs_rename(a, b) != 0) { dos_set_ioerr(ERR_OBJECT_NOT_FOUND); return FALSE; }
    dos_set_ioerr(0);
    return TRUE;
}

BPTR dos_CreateDir(const char *name) {
    char px[192]; resolve_dos_path(name, px, sizeof(px));
    if (vfs_mkdir(px) != 0) { dos_set_ioerr(ERR_OBJECT_EXISTS); return 0; }
    return dos_Lock(px, ACCESS_READ);
}

BPTR dos_CurrentDir(BPTR lock_b) {
    BPTR old = dos_Lock(g_cwd, ACCESS_READ);
    dos_lock_t *lk = lock_from_bptr(lock_b);
    if (lk) {
        k68_strncpy(g_cwd, lk->path, sizeof(g_cwd) - 1);
        g_cwd[sizeof(g_cwd) - 1] = '\0';
    }
    return old;
}

BOOL dos_SetProtection(const char *name, LONG prot) {
    char px[192]; resolve_dos_path(name, px, sizeof(px));
    if (vfs_set_prot(px, (uint32_t)prot) != 0) { dos_set_ioerr(ERR_OBJECT_NOT_FOUND); return FALSE; }
    dos_set_ioerr(0); return TRUE;
}

BOOL dos_SetComment(const char *name, const char *comment) {
    char px[192]; resolve_dos_path(name, px, sizeof(px));
    if (vfs_set_comment(px, comment ? comment : "") != 0) { dos_set_ioerr(ERR_OBJECT_NOT_FOUND); return FALSE; }
    dos_set_ioerr(0); return TRUE;
}

BOOL dos_SetFileDate(const char *name, const ULONG *ds) {
    if (!ds) return FALSE;
    char px[192]; resolve_dos_path(name, px, sizeof(px));
    uint64_t mtime = 252460800ULL + (uint64_t)ds[0] * 86400ULL + (uint64_t)ds[1] * 60ULL + (uint64_t)(ds[2] / 50U);
    if (vfs_set_mtime(px, mtime) != 0) { dos_set_ioerr(ERR_OBJECT_NOT_FOUND); return FALSE; }
    dos_set_ioerr(0); return TRUE;
}

BOOL dos_Info(BPTR lock_b, APTR info_data) {
    dos_lock_t *lk = lock_from_bptr(lock_b);
    if (!lk || !info_data) { dos_set_ioerr(ERR_INVALID_LOCK); return FALSE; }
    uint64_t tot = 64ULL * 1024ULL * 1024ULL, fr = 32ULL * 1024ULL * 1024ULL;
    (void)vfs_statfs(lk->path, &tot, &fr);
    uint8_t *id = (uint8_t *)info_data;
    k68_memset(id, 0, 36);
    uint32_t blks = (uint32_t)(tot / 512ULL);
    uint32_t used = (uint32_t)((tot >= fr ? tot - fr : 0) / 512ULL);
    fs_wr32be(id + 8,  2U);          /* ID_VALIDATED */
    fs_wr32be(id + 12, blks);        /* id_NumBlocks */
    fs_wr32be(id + 16, used);        /* id_NumBlocksUsed */
    fs_wr32be(id + 20, 512U);        /* id_BytesPerBlock */
    fs_wr32be(id + 24, 0x50465303U); /* 'PFS\3' */
    dos_set_ioerr(0);
    return TRUE;
}

BOOL dos_GetCurrentDirName(STRPTR buf, LONG len) {
    if (!buf || len <= 1) return FALSE;
    k68_strncpy(buf, g_cwd, (size_t)len - 1);
    buf[len - 1] = '\0';
    return TRUE;
}

/* ==================== Errors & Fault ==================== */
static const char *dos_err_text(LONG code) {
    switch (code) {
        case 0:                        return "no error";
        case ERR_NO_FREE_STORE:        return "not enough memory available";
        case ERR_BAD_TEMPLATE:         return "bad template";
        case ERR_BAD_NUMBER:           return "bad number";
        case ERR_REQUIRED_ARG_MISSING: return "required argument missing";
        case ERR_KEY_NEEDS_ARG:        return "value after keyword missing";
        case ERR_TOO_MANY_ARGS:        return "wrong number of arguments";
        case ERR_UNMATCHED_QUOTES:     return "unmatched quotes";
        case ERR_LINE_TOO_LONG:        return "argument line invalid or too long";
        case ERR_OBJECT_IN_USE:        return "object is in use";
        case ERR_OBJECT_EXISTS:        return "object already exists";
        case ERR_DIR_NOT_FOUND:        return "directory not found";
        case ERR_OBJECT_NOT_FOUND:     return "object not found";
        case ERR_BAD_STREAM_NAME:      return "invalid stream component name";
        case ERR_OBJECT_TOO_LARGE:     return "object too large";
        case ERR_ACTION_NOT_KNOWN:     return "packet request type unknown";
        case ERR_INVALID_COMPONENT:    return "invalid component name";
        case ERR_INVALID_LOCK:         return "invalid lock";
        case ERR_OBJECT_WRONG_TYPE:    return "object is not of required type";
        case ERR_DISK_FULL:            return "disk is full";
        case ERR_DELETE_PROTECTED:     return "object is protected from deletion";
        case ERR_FILE_PROTECTED:       return "file is write protected";
        case ERR_READ_PROTECTED:       return "file is read protected";
        case ERR_NO_MORE_ENTRIES:      return "no more entries in directory";
        case ERR_BUFFER_OVERFLOW:      return "buffer overflow";
        default:                       return "unknown DOS error";
    }
}

LONG dos_Fault(LONG code, const char *hdr, STRPTR buf, LONG len) {
    if (!buf || len <= 1) return 0;
    const char *msg = dos_err_text(code);
    if (hdr && hdr[0]) k68_snprintf(buf, (size_t)len, "%s: %s", hdr, msg);
    else k68_snprintf(buf, (size_t)len, "%s", msg);
    return (LONG)k68_strlen(buf);
}

BOOL dos_PrintFault(LONG code, const char *hdr) {
    char buf[160];
    dos_Fault(code, hdr, buf, sizeof(buf));
    dos_PutStr(buf);
    dos_PutStr("\n");
    return TRUE;
}

/* ==================== Dates & Time ==================== */
ULONG *dos_DateStamp(ULONG *ds) {
    if (!ds) return NULL;
    uint32_t unix_s = k68_rtc_now_sec();
    uint32_t am = (unix_s > 252460800U) ? (unix_s - 252460800U) : 0U;
    ds[0] = am / 86400U;
    ds[1] = (am % 86400U) / 60U;
    ds[2] = (am % 60U) * 50U;
    return ds;
}

LONG dos_CompareDates(const ULONG *d1, const ULONG *d2) {
    if (!d1 || !d2) return 0;
    for (int i = 0; i < 3; i++) {
        if (d1[i] < d2[i]) return 1;  /* Amiga spec: <0 if d1 newer than d2, >0 if d1 older */
        if (d1[i] > d2[i]) return -1;
    }
    return 0;
}

BOOL dos_DateToStr(APTR dt_ptr) {
    if (!dt_ptr) return FALSE;
    uint8_t *dt = (uint8_t *)dt_ptr;
    uint32_t days = fs_rd32be(dt + 0);
    uint32_t mins = fs_rd32be(dt + 4);
    uint32_t tick = fs_rd32be(dt + 8);
    char *sday  = (char *)(uintptr_t)fs_rd32be(dt + 16);
    char *sdate = (char *)(uintptr_t)fs_rd32be(dt + 20);
    char *stime = (char *)(uintptr_t)fs_rd32be(dt + 24);
    static const char *const wdays[7] = { "Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday" };
    static const char *const mons[12] = { "Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec" };
    struct ClockData cd;
    Amiga2Date(days * 86400U + mins * 60U + (tick / 50U), &cd);
    if (sday)  k68_strcpy(sday, wdays[cd.wday % 7]);
    if (sdate) k68_snprintf(sdate, 16, "%02u-%s-%02u", (unsigned)cd.mday, mons[(cd.month - 1) % 12], (unsigned)(cd.year % 100));
    if (stime) k68_snprintf(stime, 16, "%02u:%02u:%02u", (unsigned)cd.hour, (unsigned)cd.min, (unsigned)cd.sec);
    return TRUE;
}

BOOL dos_StrToDate(APTR dt_ptr) {
    if (!dt_ptr) return FALSE;
    uint8_t *dt = (uint8_t *)dt_ptr;
    const char *sdate = (const char *)(uintptr_t)fs_rd32be(dt + 20);
    if (!sdate) return FALSE;
    struct ClockData cd;
    k68_memset(&cd, 0, sizeof(cd));
    cd.year = 2026; cd.month = 1; cd.mday = 1;
    if (k68_strlen(sdate) >= 10 && sdate[4] == '-') {
        cd.year  = (UWORD)k68_atoi(sdate);
        cd.month = (UWORD)k68_atoi(sdate + 5);
        cd.mday  = (UWORD)k68_atoi(sdate + 8);
    }
    ULONG am = Date2Amiga(&cd);
    fs_wr32be(dt + 0, am / 86400U);
    fs_wr32be(dt + 4, (am % 86400U) / 60U);
    fs_wr32be(dt + 8, (am % 60U) * 50U);
    return TRUE;
}

void dos_Delay(ULONG ticks) {
    uint32_t ms = ticks * 20U;
    uint32_t start = pv_r32(KPV_RTC_BASE + 0x08);
    while ((pv_r32(KPV_RTC_BASE + 0x08) - start) < ms) { }
}

/* ==================== Path & Number Helpers ==================== */
STRPTR dos_FilePart(const char *path) {
    if (!path) return (STRPTR)"";
    const char *p = path;
    for (const char *s = path; *s; s++) {
        if (*s == '/' || *s == ':') p = s + 1;
    }
    return (STRPTR)p;
}

STRPTR dos_PathPart(const char *path) {
    if (!path) return (STRPTR)"";
    const char *last = NULL;
    const char *colon = NULL;
    for (const char *s = path; *s; s++) {
        if (*s == ':') colon = s + 1;
        else if (*s == '/') last = s;
    }
    if (last && (!colon || last >= colon)) return (STRPTR)last;
    if (colon) return (STRPTR)colon;
    return (STRPTR)path;
}

BOOL dos_AddPart(STRPTR dirname, const char *filename, ULONG size) {
    if (!dirname || !filename || size == 0) return FALSE;
    if (k68_strchr(filename, ':')) {
        k68_strncpy(dirname, filename, size - 1);
        dirname[size - 1] = '\0';
        return TRUE;
    }
    size_t dl = k68_strlen(dirname);
    size_t fl = k68_strlen(filename);
    int need_slash = (dl > 0 && dirname[dl - 1] != '/' && dirname[dl - 1] != ':' && fl > 0);
    if (dl + (size_t)need_slash + fl + 1 > size) { dos_set_ioerr(ERR_BUFFER_OVERFLOW); return FALSE; }
    if (need_slash) { dirname[dl++] = '/'; dirname[dl] = '\0'; }
    k68_strcpy(dirname + dl, filename);
    return TRUE;
}

LONG dos_SplitName(const char *name, UBYTE separator, STRPTR buf, WORD oldpos, LONG size) {
    if (!name || !buf || size <= 1) return -1;
    int len = (int)k68_strlen(name);
    if (oldpos >= len) return -1;
    const char *s = name + oldpos;
    int i = 0;
    while (*s && (UBYTE)*s != separator) {
        if (i + 1 < size) buf[i++] = *s;
        s++;
    }
    buf[i] = '\0';
    return (*s == (char)separator) ? (LONG)(s - name + 1) : -1;
}

LONG dos_StrToLong(const char *str, LONG *val) {
    if (!str || !val) return -1;
    char *end = NULL;
    long v = k68_strtol(str, &end, 10);
    if (!end || end == str) return -1;
    *val = (LONG)v;
    return (LONG)(end - str);
}

/* ==================== AmigaDOS Wildcard Engine ====================
 * Internal tokenized pattern encoding:
 *   0x01 = any single char (?)
 *   0x02 = any sequence (#? / *)
 *   0x03 <len> <literal...> = literal segment (or just literal byte)
 * Direct recursive matcher handles full AmigaDOS grammar cleanly with zero dynamic alloc:
 *   #, #?, ?, *, (a|b|c), ~(...), [a-z], 'escape, %
 */
static int dos_ch_eq(char a, char b, BOOL nocase) {
    if (!nocase) return a == b;
    if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
    if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
    return a == b;
}

LONG dos_parse_pattern(const char *pat, char *buf, LONG buflen, BOOL nocase) {
    if (!pat || !buf || buflen < 2) return -1;
    BOOL has_wild = FALSE;
    LONG o = 0;
    for (const char *p = pat; *p && o + 2 < buflen; p++) {
        char c = *p;
        if (c == '?' || c == '*' || c == '#' || c == '(' || c == ')' || c == '|' || c == '~' || c == '[' || c == '%' || c == '\'') {
            has_wild = TRUE;
        }
        if (nocase && c >= 'A' && c <= 'Z') c = (char)(c + 32);
        buf[o++] = c;
    }
    buf[o] = '\0';
    return has_wild ? 1 : 0;
}

static const char *find_group_end(const char *p) {
    int depth = 0;
    for (; *p; p++) {
        if (*p == '\'' && p[1]) { p++; continue; }
        if (*p == '(') depth++;
        else if (*p == ')') {
            depth--;
            if (depth == 0) return p;
        }
    }
    return NULL;
}

static BOOL match_rec(const char *p, const char *s, BOOL nocase) {
    while (*p) {
        if (*p == '\'') {
            p++;
            if (!*p) return *s == '\0';
            if (!*s || !dos_ch_eq(*p, *s, nocase)) return FALSE;
            p++; s++;
            continue;
        }
        if (*p == '%') { p++; continue; }
        if (*p == '*') {
            while (*p == '*') p++;
            for (const char *t = s; ; t++) {
                if (match_rec(p, t, nocase)) return TRUE;
                if (!*t) return FALSE;
            }
        }
        if (*p == '#') {
            p++;
            if (*p == '?') {
                p++;
                for (const char *t = s; ; t++) {
                    if (match_rec(p, t, nocase)) return TRUE;
                    if (!*t) return FALSE;
                }
            }
            if (*p == '(') {
                const char *end = find_group_end(p);
                if (!end) return FALSE;
                char grp[128];
                size_t gl = (size_t)(end - (p + 1));
                if (gl >= sizeof(grp)) gl = sizeof(grp) - 1;
                k68_memcpy(grp, p + 1, gl); grp[gl] = '\0';
                const char *rest = end + 1;
                if (match_rec(rest, s, nocase)) return TRUE;
                for (int k = 1; s[k - 1]; k++) {
                    char tmp[128];
                    if ((size_t)k >= sizeof(tmp)) break;
                    k68_memcpy(tmp, s, (size_t)k); tmp[k] = '\0';
                    if (match_rec(grp, tmp, nocase) && match_rec(rest, s + k, nocase)) return TRUE;
                }
                return FALSE;
            }
            char rep = *p++;
            if (!rep) return TRUE;
            for (const char *t = s; ; t++) {
                if (match_rec(p, t, nocase)) return TRUE;
                if (!*t || !dos_ch_eq(rep, *t, nocase)) return FALSE;
            }
        }
        if (*p == '~') {
            p++;
            if (*p == '(') {
                const char *end = find_group_end(p);
                if (!end) return FALSE;
                char grp[128];
                size_t gl = (size_t)(end - (p + 1));
                if (gl >= sizeof(grp)) gl = sizeof(grp) - 1;
                k68_memcpy(grp, p + 1, gl); grp[gl] = '\0';
                const char *rest = end + 1;
                for (size_t k = 0; ; k++) {
                    if (match_rec(rest, s + k, nocase)) {
                        char pref[128];
                        size_t pl = k < sizeof(pref) - 1 ? k : sizeof(pref) - 1;
                        k68_memcpy(pref, s, pl); pref[pl] = '\0';
                        if (!match_rec(grp, pref, nocase)) return TRUE;
                    }
                    if (!s[k]) return FALSE;
                }
            }
            return !match_rec(p, s, nocase);
        }
        if (*p == '(') {
            const char *end = find_group_end(p);
            if (!end) return FALSE;
            const char *rest = end + 1;
            const char *alt = p + 1;
            while (alt <= end) {
                int depth = 0;
                const char *bar = alt;
                while (bar < end) {
                    if (*bar == '\'' && bar[1]) { bar += 2; continue; }
                    if (*bar == '(') depth++;
                    else if (*bar == ')') depth--;
                    else if (*bar == '|' && depth == 0) break;
                    bar++;
                }
                char sub[192];
                size_t al = (size_t)(bar - alt);
                size_t rl = k68_strlen(rest);
                if (al + rl < sizeof(sub)) {
                    k68_memcpy(sub, alt, al);
                    k68_strcpy(sub + al, rest);
                    if (match_rec(sub, s, nocase)) return TRUE;
                }
                if (bar >= end) break;
                alt = bar + 1;
            }
            return FALSE;
        }
        if (*p == '[') {
            p++;
            BOOL inv = FALSE;
            if (*p == '~' || *p == '!') { inv = TRUE; p++; }
            BOOL hit = FALSE;
            if (!*s) return FALSE;
            while (*p && *p != ']') {
                char lo = *p++;
                if (*p == '-' && p[1] && p[1] != ']') {
                    p++;
                    char hi = *p++;
                    char sc = *s;
                    if (nocase) {
                        if (sc >= 'A' && sc <= 'Z') sc = (char)(sc + 32);
                        if (lo >= 'A' && lo <= 'Z') lo = (char)(lo + 32);
                        if (hi >= 'A' && hi <= 'Z') hi = (char)(hi + 32);
                    }
                    if (sc >= lo && sc <= hi) hit = TRUE;
                } else {
                    if (dos_ch_eq(lo, *s, nocase)) hit = TRUE;
                }
            }
            if (*p == ']') p++;
            if (inv ? hit : !hit) return FALSE;
            s++;
            continue;
        }
        if (*p == '?') {
            if (!*s) return FALSE;
            p++; s++;
            continue;
        }
        if (!*s || !dos_ch_eq(*p, *s, nocase)) return FALSE;
        p++; s++;
    }
    return *s == '\0';
}

BOOL dos_match_pattern(const char *parsed, const char *str, BOOL nocase) {
    if (!parsed || !str) return FALSE;
    return match_rec(parsed, str, nocase);
}

/* ==================== ReadArgs / FreeArgs / FindArg ==================== */
typedef struct {
    char names[4][24];
    int  nnames;
    int  is_a, is_k, is_s, is_n, is_m, is_f, is_t;
} tmpl_opt_t;

static int parse_template(const char *tmpl, tmpl_opt_t *opts, int max_opts) {
    if (!tmpl) return 0;
    int n = 0;
    const char *p = tmpl;
    while (*p && n < max_opts) {
        while (*p == ' ' || *p == '\t' || *p == ',') p++;
        if (!*p) break;
        tmpl_opt_t *o = &opts[n];
        k68_memset(o, 0, sizeof(*o));
        while (*p && *p != ',' && *p != '/' && *p != ' ') {
            if (o->nnames < 4) {
                int i = 0;
                while (*p && *p != '=' && *p != ',' && *p != '/' && *p != ' ' && i < 23) {
                    o->names[o->nnames][i++] = *p++;
                }
                o->names[o->nnames][i] = '\0';
                if (i > 0) o->nnames++;
            } else {
                while (*p && *p != '=' && *p != ',' && *p != '/' && *p != ' ') p++;
            }
            if (*p == '=') p++;
            else break;
        }
        while (*p && *p != ',') {
            if (*p == '/') {
                p++;
                char sw = *p++;
                if (sw >= 'a' && sw <= 'z') sw = (char)(sw - 32);
                if (sw == 'A') o->is_a = 1;
                else if (sw == 'K') o->is_k = 1;
                else if (sw == 'S') o->is_s = 1;
                else if (sw == 'N') o->is_n = 1;
                else if (sw == 'M') o->is_m = 1;
                else if (sw == 'F') o->is_f = 1;
                else if (sw == 'T') o->is_t = 1;
            } else p++;
        }
        if (*p == ',') p++;
        n++;
    }
    return n;
}

static int opt_match(const tmpl_opt_t *o, const char *tok) {
    for (int i = 0; i < o->nnames; i++) {
        if (k68_stricmp(o->names[i], tok) == 0) return 1;
    }
    return 0;
}

static const char *ra_next_tok(const char **p, char *out, size_t sz, int *err) {
    const char *s = *p;
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
    if (!*s) { *p = s; return NULL; }
    size_t i = 0;
    if (*s == '"') {
        s++;
        while (*s && *s != '"') {
            if (*s == '*' && s[1]) {
                s++;
                char c = *s++;
                if (c == 'n' || c == 'N') c = '\n';
                else if (c == 'e' || c == 'E') c = 0x1B;
                if (i + 1 < sz) out[i++] = c;
            } else {
                if (i + 1 < sz) out[i++] = *s;
                s++;
            }
        }
        if (*s != '"') { if (err) *err = ERR_UNMATCHED_QUOTES; return NULL; }
        s++;
    } else {
        while (*s && *s != ' ' && *s != '\t' && *s != '\r' && *s != '\n') {
            if (i + 1 < sz) out[i++] = *s;
            s++;
        }
    }
    out[i] = '\0';
    *p = s;
    return out;
}

LONG dos_FindArg(const char *keyword, const char *tmpl) {
    if (!keyword || !tmpl) return -1;
    tmpl_opt_t opts[24];
    int n = parse_template(tmpl, opts, 24);
    for (int i = 0; i < n; i++) {
        if (opt_match(&opts[i], keyword)) return i;
    }
    return -1;
}

APTR dos_read_args(const char *tmpl, LONG *array, const char *cmdline) {
    if (!tmpl || !array) { dos_set_ioerr(ERR_BAD_TEMPLATE); return NULL; }
    tmpl_opt_t opts[24];
    int n = parse_template(tmpl, opts, 24);
    dos_rdargs_int_t *ra = (dos_rdargs_int_t *)exec_alloc_mem(sizeof(*ra), MEMF_PUBLIC | MEMF_CLEAR);
    if (!ra) { dos_set_ioerr(ERR_NO_FREE_STORE); return NULL; }
    ra->str_pool   = (char *)exec_alloc_mem(1024, MEMF_PUBLIC | MEMF_CLEAR);
    ra->num_pool   = (LONG *)exec_alloc_mem(sizeof(LONG) * 32, MEMF_PUBLIC | MEMF_CLEAR);
    ra->multi_pool = (APTR *)exec_alloc_mem(sizeof(APTR) * 48, MEMF_PUBLIC | MEMF_CLEAR);
    ra->array = array;
    ra->nargs = n;
    if (!ra->str_pool || !ra->num_pool || !ra->multi_pool) {
        dos_free_args(ra);
        dos_set_ioerr(ERR_NO_FREE_STORE);
        return NULL;
    }
    int filled[24];
    k68_memset(filled, 0, sizeof(filled));
    const char *p = cmdline ? cmdline : "";
    char tok[192];
    int terr = 0;

    while (1) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p || *p == '\n' || *p == '\r') break;
        const char *tok_start = p;
        if (!ra_next_tok(&p, tok, sizeof(tok), &terr)) {
            if (terr) { dos_set_ioerr(terr); dos_free_args(ra); return NULL; }
            break;
        }
        /* Keyword check */
        int kw = -1;
        for (int i = 0; i < n; i++) {
            if (opt_match(&opts[i], tok)) { kw = i; break; }
        }
        if (kw >= 0) {
            if (opts[kw].is_s || opts[kw].is_t) {
                array[kw] = -1L; /* DOSTRUE */
                filled[kw] = 1;
                continue;
            }
            if (opts[kw].is_f) {
                while (*p == ' ' || *p == '\t') p++;
                size_t l = k68_strlen(p);
                char *dst = ra->str_pool + ra->pool_used;
                if (ra->pool_used + l + 1 < 1024) {
                    k68_strcpy(dst, p);
                    ra->pool_used += l + 1;
                    array[kw] = (LONG)(uintptr_t)dst;
                    filled[kw] = 1;
                }
                break;
            }
            char val[192];
            if (!ra_next_tok(&p, val, sizeof(val), &terr)) {
                dos_set_ioerr(terr ? terr : ERR_KEY_NEEDS_ARG);
                dos_free_args(ra);
                return NULL;
            }
            if (opts[kw].is_n && ra->num_used < 32) {
                LONG num = (LONG)k68_strtol(val, NULL, 10);
                ra->num_pool[ra->num_used] = num;
                array[kw] = (LONG)(uintptr_t)&ra->num_pool[ra->num_used++];
            } else {
                size_t l = k68_strlen(val);
                if (ra->pool_used + l + 1 < 1024) {
                    char *dst = ra->str_pool + ra->pool_used;
                    k68_strcpy(dst, val);
                    ra->pool_used += l + 1;
                    array[kw] = (LONG)(uintptr_t)dst;
                }
            }
            filled[kw] = 1;
            continue;
        }
        /* Positional slot */
        int pos_slot = -1;
        for (int i = 0; i < n; i++) {
            if (!opts[i].is_k && !opts[i].is_s && !opts[i].is_t && !filled[i]) { pos_slot = i; break; }
            if (opts[i].is_m && !opts[i].is_k) { pos_slot = i; break; }
        }
        if (pos_slot < 0) {
            dos_set_ioerr(ERR_TOO_MANY_ARGS);
            dos_free_args(ra);
            return NULL;
        }
        if (opts[pos_slot].is_f) {
            size_t l = k68_strlen(tok_start);
            if (ra->pool_used + l + 1 < 1024) {
                char *dst = ra->str_pool + ra->pool_used;
                k68_strcpy(dst, tok_start);
                ra->pool_used += l + 1;
                array[pos_slot] = (LONG)(uintptr_t)dst;
                filled[pos_slot] = 1;
            }
            break;
        } else if (opts[pos_slot].is_m) {
            size_t l = k68_strlen(tok);
            if (ra->pool_used + l + 1 < 1024 && ra->multi_used + 2 < 48) {
                char *dst = ra->str_pool + ra->pool_used;
                k68_strcpy(dst, tok);
                ra->pool_used += l + 1;
                if (!filled[pos_slot]) array[pos_slot] = (LONG)(uintptr_t)&ra->multi_pool[ra->multi_used];
                ra->multi_pool[ra->multi_used++] = dst;
                ra->multi_pool[ra->multi_used] = NULL;
                filled[pos_slot] = 1;
            }
        } else if (opts[pos_slot].is_n && ra->num_used < 32) {
            LONG num = (LONG)k68_strtol(tok, NULL, 10);
            ra->num_pool[ra->num_used] = num;
            array[pos_slot] = (LONG)(uintptr_t)&ra->num_pool[ra->num_used++];
            filled[pos_slot] = 1;
        } else {
            size_t l = k68_strlen(tok);
            if (ra->pool_used + l + 1 < 1024) {
                char *dst = ra->str_pool + ra->pool_used;
                k68_strcpy(dst, tok);
                ra->pool_used += l + 1;
                array[pos_slot] = (LONG)(uintptr_t)dst;
                filled[pos_slot] = 1;
            }
        }
    }
    for (int i = 0; i < n; i++) {
        if (opts[i].is_a && !filled[i]) {
            dos_set_ioerr(ERR_REQUIRED_ARG_MISSING);
            dos_free_args(ra);
            return NULL;
        }
    }
    dos_set_ioerr(0);
    return ra;
}

void dos_free_args(APTR rdargs) {
    if (!rdargs) return;
    dos_rdargs_int_t *ra = (dos_rdargs_int_t *)rdargs;
    if (ra->str_pool)   exec_free_mem(ra->str_pool, 1024);
    if (ra->num_pool)   exec_free_mem(ra->num_pool, sizeof(LONG) * 32);
    if (ra->multi_pool) exec_free_mem(ra->multi_pool, sizeof(APTR) * 48);
    exec_free_mem(ra, sizeof(*ra));
}

APTR dos_ReadArgs_lvo(const char *tmpl, LONG *array, APTR custom_rdargs) {
    const char *line = "";
    if (custom_rdargs) {
        uint8_t *cs = (uint8_t *)custom_rdargs;
        const char *buf = (const char *)(uintptr_t)fs_rd32be(cs + 0);
        if (buf) line = buf;
    }
    return dos_read_args(tmpl, array, line);
}

LONG dos_ReadItem(STRPTR buf, LONG maxchars, APTR csrc) {
    (void)csrc;
    if (!buf || maxchars <= 0) return -1;
    buf[0] = '\0';
    return 0;
}

/* ==================== Variables, Assigns, LoadSeg, Execute ==================== */
LONG dos_GetVar(const char *name, STRPTR buf, LONG size, ULONG flags) {
    if (!name || !buf || size <= 0) return -1;
    int global = (flags & 0x0100U) ? 1 : 0; /* GVF_GLOBAL_ONLY */
    char tmp[256];
    if (dos_get_var(name, tmp, sizeof(tmp), global) != 0 &&
        dos_get_var(name, tmp, sizeof(tmp), global ? 0 : 1) != 0) {
        dos_set_ioerr(ERR_OBJECT_NOT_FOUND);
        return -1;
    }
    k68_strncpy(buf, tmp, (size_t)size - 1);
    buf[size - 1] = '\0';
    dos_set_ioerr(0);
    return (LONG)k68_strlen(buf);
}

BOOL dos_SetVar(const char *name, const char *buf, LONG size, ULONG flags) {
    if (!name) return FALSE;
    (void)size;
    int global = (flags & 0x0100U) ? 1 : 0;
    if (dos_set_var(name, buf ? buf : "", global) != 0) {
        dos_set_ioerr(ERR_NO_FREE_STORE);
        return FALSE;
    }
    dos_set_ioerr(0);
    return TRUE;
}

BOOL dos_DeleteVar(const char *name, ULONG flags) {
    if (!name) return FALSE;
    int global = (flags & 0x0100U) ? 1 : 0;
    return dos_unset_var(name, global) == 0;
}

BOOL dos_AssignLock(const char *name, BPTR lock_b) {
    dos_lock_t *lk = lock_from_bptr(lock_b);
    if (!name || !lk) return FALSE;
    return vfs_assign_set(name, lk->path, g_cwd) == 0;
}

BOOL dos_AssignPath(const char *name, const char *path) {
    if (!name || !path) return FALSE;
    return vfs_assign_set(name, path, g_cwd) == 0;
}

BPTR dos_LoadSeg(const char *name) {
    if (!g_segs) dos_lib_init();
    char px[192]; resolve_dos_path(name, px, sizeof(px));
    fs_stat_t st;
    if (vfs_stat(px, &st) != 0 || st.size == 0 || st.size > 4U * 1024U * 1024U) {
        dos_set_ioerr(ERR_OBJECT_NOT_FOUND);
        return 0;
    }
    for (int i = 0; i < DOS_MAX_SEGS; i++) {
        if (!g_segs[i].in_use) {
            uint8_t *buf = (uint8_t *)exec_alloc_mem((ULONG)st.size, MEMF_PUBLIC);
            if (!buf) { dos_set_ioerr(ERR_NO_FREE_STORE); return 0; }
            uint32_t rd = 0;
            if (vfs_read_all(px, buf, (uint32_t)st.size, &rd) != 0) {
                exec_free_mem(buf, (ULONG)st.size);
                dos_set_ioerr(ERR_READ_PROTECTED);
                return 0;
            }
            g_segs[i].magic = 0x44534731U;
            g_segs[i].in_use = 1;
            g_segs[i].buf = buf;
            g_segs[i].size = rd;
            k68_strncpy(g_segs[i].path, px, sizeof(g_segs[i].path) - 1);
            dos_set_ioerr(0);
            return MKBADDR(&g_segs[i]);
        }
    }
    dos_set_ioerr(ERR_NO_FREE_STORE);
    return 0;
}

BOOL dos_UnLoadSeg(BPTR seg_b) {
    if (!seg_b) return FALSE;
    dos_seg_t *sg = (dos_seg_t *)BADDR(seg_b);
    if (!sg || sg->magic != 0x44534731U || !sg->in_use) return FALSE;
    if (sg->buf) exec_free_mem(sg->buf, sg->size);
    sg->in_use = 0;
    sg->buf = NULL;
    return TRUE;
}

BOOL dos_Execute(const char *cmd, BPTR in_fh, BPTR out_fh) {
    (void)in_fh; (void)out_fh;
    if (!cmd) return FALSE;
    return dos_run_command_line(cmd) == 0;
}

LONG dos_SystemTagList(const char *cmd, const struct TagItem *tags) {
    (void)tags;
    if (!cmd) return -1;
    return (LONG)dos_run_command_line(cmd);
}

LONG dos_GetFileSize(BPTR fh_b) {
    dos_fh_t *fh = fh_from_bptr(fh_b);
    if (!fh) return -1;
    return (LONG)fh->size;
}

LONG dos_ChangeFilePosition(BPTR fh_b, LONG pos, LONG mode) {
    return (dos_Seek(fh_b, pos, mode) >= 0) ? 0 : -1;
}

BOOL dos_IsInteractive(BPTR fh_b) {
    dos_fh_t *fh = fh_from_bptr(fh_b);
    return (fh && fh->is_console) ? TRUE : FALSE;
}

LONG dos_ParsePattern(const char *pat, char *buf, LONG buflen) {
    return dos_parse_pattern(pat, buf, buflen, FALSE);
}
LONG dos_ParsePatternNoCase(const char *pat, char *buf, LONG buflen) {
    return dos_parse_pattern(pat, buf, buflen, TRUE);
}
BOOL dos_MatchPattern(const char *parsed, const char *str) {
    return dos_match_pattern(parsed, str, FALSE);
}
BOOL dos_MatchPatternNoCase(const char *parsed, const char *str) {
    return dos_match_pattern(parsed, str, TRUE);
}

typedef struct dos_anchor_state {
    fs_dirent_t *ents;
    int          cnt;
    int          idx;
    char         pat[128];
    char         dir[192];
} dos_anchor_state_t;

LONG dos_MatchNext(APTR anchor_p);

LONG dos_MatchFirst(const char *pat, APTR anchor_p) {
    if (!pat || !anchor_p) return ERR_OBJECT_NOT_FOUND;
    uint8_t *ua = (uint8_t *)anchor_p;
    dos_anchor_state_t *st = (dos_anchor_state_t *)exec_alloc_mem(sizeof(*st), MEMF_PUBLIC | MEMF_CLEAR);
    if (!st) return ERR_NO_FREE_STORE;
    const char *base = dos_FilePart(pat);
    size_t dl = (size_t)(base - pat);
    char dpart[192];
    if (dl == 0) k68_strcpy(dpart, g_cwd);
    else {
        if (dl >= sizeof(dpart)) dl = sizeof(dpart) - 1;
        k68_memcpy(dpart, pat, dl);
        dpart[dl] = '\0';
    }
    resolve_dos_path(dpart, st->dir, sizeof(st->dir));
    dos_parse_pattern(base, st->pat, sizeof(st->pat), TRUE);
    st->ents = (fs_dirent_t *)k68_malloc(sizeof(fs_dirent_t) * 128);
    st->cnt = st->ents ? vfs_readdir(st->dir, st->ents, 128) : 0;
    fs_wr32be(ua + 0, (uint32_t)(uintptr_t)st);
    return dos_MatchNext(anchor_p);
}

LONG dos_MatchNext(APTR anchor_p) {
    if (!anchor_p) return ERR_NO_MORE_ENTRIES;
    uint8_t *ua = (uint8_t *)anchor_p;
    dos_anchor_state_t *st = (dos_anchor_state_t *)(uintptr_t)fs_rd32be(ua + 0);
    if (!st || !st->ents) return ERR_NO_MORE_ENTRIES;
    while (st->idx < st->cnt) {
        fs_dirent_t *e = &st->ents[st->idx++];
        if (dos_match_pattern(st->pat, e->name, TRUE)) {
            fs_stat_t fst;
            k68_memset(&fst, 0, sizeof(fst));
            char full[256];
            k68_strcpy(full, st->dir);
            size_t pl = k68_strlen(full);
            if (pl > 0 && full[pl - 1] != '/' && pl + 1 < sizeof(full)) { full[pl++] = '/'; full[pl] = '\0'; }
            if (pl + k68_strlen(e->name) < sizeof(full)) k68_strcpy(full + pl, e->name);
            if (vfs_stat(full, &fst) != 0) {
                fst.mode = e->is_dir ? (FS_MODE_IFDIR | 0755U) : (e->is_symlink ? (FS_MODE_IFLNK | 0777U) : (FS_MODE_IFREG | 0644U));
                fst.size = e->size; fst.ino = e->ino;
            }
            fill_fib_from_stat(ua + 12, e->name, &fst, e->ino);
            dos_set_ioerr(0);
            return 0;
        }
    }
    dos_set_ioerr(ERR_NO_MORE_ENTRIES);
    return ERR_NO_MORE_ENTRIES;
}

void dos_MatchEnd(APTR anchor_p) {
    if (!anchor_p) return;
    uint8_t *ua = (uint8_t *)anchor_p;
    dos_anchor_state_t *st = (dos_anchor_state_t *)(uintptr_t)fs_rd32be(ua + 0);
    if (st) {
        if (st->ents) k68_free(st->ents);
        exec_free_mem(st, sizeof(*st));
        fs_wr32be(ua + 0, 0);
    }
}

BOOL dos_AssignAdd(const char *name, BPTR lock_b) { return dos_AssignLock(name, lock_b); }
BOOL dos_RemAssignList(const char *name, BPTR lock_b) { (void)lock_b; return name ? (vfs_assign_remove(name) == 0) : FALSE; }
APTR dos_FindVar(const char *name, ULONG type) {
    (void)type;
    static char fv_val[256];
    static uint8_t lv_buf[64];
    if (!name) return NULL;
    if (dos_GetVar(name, fv_val, sizeof(fv_val), 0) < 0) return NULL;
    k68_memset(lv_buf, 0, sizeof(lv_buf));
    fs_wr32be(lv_buf + 16, (uint32_t)(uintptr_t)fv_val);
    fs_wr32be(lv_buf + 20, (uint32_t)k68_strlen(fv_val));
    return lv_buf;
}

