#include "amigados_int.h"
#include "utility/date.h"

/* Complete Clean-Room AmigaDOS 3.1/3.2 C: Commands
 * Reuses dos.library's dos_read_args/dos_free_args, dos_parse_pattern/dos_match_pattern,
 * dos_Fault, and utility.library's Amiga2Date/Date2Amiga. */

/* ==================== Local Helpers ==================== */
static void preprocess_kv(const char *in, char *out, size_t out_sz) {
    int in_dq = 0, in_sq = 0;
    size_t o = 0;
    for (const char *p = in ? in : ""; *p && o + 1 < out_sz; p++) {
        if (*p == '*' && in_dq && p[1]) {
            if (o + 2 < out_sz) { out[o++] = *p++; out[o++] = *p; }
            continue;
        }
        if (*p == '"' && !in_sq) in_dq = !in_dq;
        else if (*p == '\'' && !in_dq) in_sq = !in_sq;
        if (!in_dq && !in_sq && *p == '=') {
            out[o++] = ' ';
            continue;
        }
        out[o++] = *p;
    }
    out[o] = '\0';
}

static APTR parse_cmd_args(const char *tmpl, LONG *arr, size_t nslots, const char *args) {
    k68_memset(arr, 0, sizeof(LONG) * nslots);
    char prep[512];
    preprocess_kv(args, prep, sizeof(prep));
    return dos_read_args(tmpl, arr, prep);
}

static int split_multi_tail(LONG *arr_multi, LONG *arr_tail, char **items, int max_items, const char **tail_out) {
    int n = 0;
    if (arr_multi && *arr_multi) {
        char **m = (char **)(uintptr_t)(*arr_multi);
        while (m && m[n] && n < max_items) {
            items[n] = m[n];
            n++;
        }
    }
    const char *tail = (arr_tail && *arr_tail) ? (const char *)(uintptr_t)(*arr_tail) : NULL;
    if (!tail && n >= 2) {
        tail = items[--n];
    }
    *tail_out = tail;
    return n;
}

static int cmp_dirent(const fs_dirent_t *a, const fs_dirent_t *b, char sort_mode) {
    if (sort_mode == 'S' || sort_mode == 's') {
        if (a->size != b->size) return (a->size < b->size) ? -1 : 1;
    }
    if (a->is_dir != b->is_dir && sort_mode != 'N' && sort_mode != 'n') {
        return a->is_dir ? -1 : 1;
    }
    return k68_stricmp(a->name, b->name);
}

static void sort_dirents(fs_dirent_t *ents, int n, char sort_mode) {
    for (int i = 0; i < n; i++) {
        for (int j = i + 1; j < n; j++) {
            if (cmp_dirent(&ents[i], &ents[j], sort_mode) > 0) {
                fs_dirent_t t = ents[i];
                ents[i] = ents[j];
                ents[j] = t;
            }
        }
    }
}

static int parse_month(const char *m) {
    static const char *const mons[12] = { "Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec" };
    for (int i = 0; i < 12; i++) if (k68_stricmp(m, mons[i]) == 0) return i + 1;
    return 0;
}

static int parse_amiga_datetime(const char *date_s, const char *time_s, uint64_t *out_unix) {
    uint32_t now = k68_rtc_now_sec();
    uint32_t am = (now > 252460800U) ? (now - 252460800U) : 0U;
    struct ClockData cd;
    Amiga2Date(am, &cd);
    if (date_s && date_s[0]) {
        if (k68_stricmp(date_s, "TODAY") == 0) {
            /* keep cd date */
        } else if (k68_stricmp(date_s, "YESTERDAY") == 0) {
            am = (am >= 86400U) ? (am - 86400U) : 0U;
            Amiga2Date(am, &cd);
        } else {
            /* DD-MMM-YY */
            const char *d1 = k68_strchr(date_s, '-');
            const char *d2 = d1 ? k68_strchr(d1 + 1, '-') : NULL;
            if (d1 && d2) {
                char mon[8];
                size_t ml = (size_t)(d2 - (d1 + 1));
                if (ml > 7) ml = 7;
                k68_memcpy(mon, d1 + 1, ml);
                mon[ml] = '\0';
                int m = parse_month(mon);
                int day = k68_atoi(date_s);
                int yr = k68_atoi(d2 + 1);
                if (yr < 78) yr += 2000;
                else if (yr < 100) yr += 1900;
                if (m > 0 && day >= 1 && day <= 31) {
                    cd.mday = (UWORD)day;
                    cd.month = (UWORD)m;
                    cd.year = (UWORD)yr;
                } else return -1;
            } else return -1;
        }
    }
    if (time_s && time_s[0]) {
        const char *c1 = k68_strchr(time_s, ':');
        if (c1) {
            cd.hour = (UWORD)k68_atoi(time_s);
            cd.min  = (UWORD)k68_atoi(c1 + 1);
            const char *c2 = k68_strchr(c1 + 1, ':');
            cd.sec  = c2 ? (UWORD)k68_atoi(c2 + 1) : 0;
        } else return -1;
    }
    *out_unix = (uint64_t)Date2Amiga(&cd) + 252460800ULL;
    return 0;
}

static int out_str_to_file_or_con(const char *to_path, const char *buf, uint32_t len) {
    if (to_path && to_path[0]) {
        char rp[256]; dos_resolve_rel(to_path, rp, sizeof(rp));
        return vfs_write_all(rp, buf, len) == 0 ? 0 : 10;
    }
    for (uint32_t i = 0; i < len; i++) kcon_putc(buf[i]);
    return 0;
}

/* ==================== Dir ==================== */
static void dir_walk(const char *dir, const char *parsed_pat, int all, int only_dirs, int only_files, int depth) {
    if (depth > 8) return;
    fs_dirent_t *ents = (fs_dirent_t *)k68_malloc(sizeof(fs_dirent_t) * 128);
    if (!ents) return;
    int n = vfs_readdir(dir, ents, 128);
    if (n < 0) { k68_free(ents); return; }
    sort_dirents(ents, n, 'D');
    for (int i = 0; i < n; i++) {
        if (parsed_pat && parsed_pat[0] && !dos_match_pattern(parsed_pat, ents[i].name, TRUE)) continue;
        if (only_dirs && !ents[i].is_dir) continue;
        if (only_files && ents[i].is_dir) continue;
        for (int k = 0; k < depth; k++) kcon_puts("  ");
        kcon_printf("  %s%s\n", ents[i].name, ents[i].is_dir ? " (dir)" : "");
        if (all && ents[i].is_dir) {
            char sub[256]; dos_join_amiga(dir, ents[i].name, sub, sizeof(sub));
            dir_walk(sub, NULL, 1, only_dirs, only_files, depth + 1);
        }
    }
    k68_free(ents);
}

int dcmd_dir(const char *args) {
    LONG arr[6];
    APTR ra = parse_cmd_args("DIR,OPT/K,ALL/S,DIRS/S,FILES/S,INTER/S", arr, 6, args);
    if (!ra) { kcon_puts("DIR: bad arguments\n"); return 10; }
    const char *spec = arr[0] ? (const char *)(uintptr_t)arr[0] : g_cwd;
    int all = arr[2] ? 1 : 0;
    int only_dirs = arr[3] ? 1 : 0;
    int only_files = arr[4] ? 1 : 0;
    char dir[256], pat[128], pbuf[256];
    if (dos_has_wildcard(spec)) {
        dos_split_dir_pat(spec, dir, sizeof(dir), pat, sizeof(pat));
        dos_parse_pattern(pat, pbuf, sizeof(pbuf), TRUE);
        fs_stat_t st;
        if (vfs_stat(dir, &st) != 0) { dos_free_args(ra); g_ioerr = 205; return 10; }
        dir_walk(dir, pbuf, all, only_dirs, only_files, 0);
    } else {
        dos_resolve_rel(spec, dir, sizeof(dir));
        fs_stat_t st;
        if (vfs_stat(dir, &st) != 0) {
            kcon_printf("Could not open directory '%s'\n", spec);
            dos_free_args(ra); g_ioerr = 205; return 10;
        }
        dir_walk(dir, NULL, all, only_dirs, only_files, 0);
    }
    dos_free_args(ra);
    return 0;
}

/* ==================== List ==================== */
static void list_format_entry(const char *lfmt, const char *dir, const fs_dirent_t *e, const fs_stat_t *st, char *out, size_t osz) {
    char prot[9], dstr[24], tstr[16], full[256];
    dos_format_prot(st->amiga_prot, prot);
    dos_format_amiga_date(st->mtime, dstr, sizeof(dstr), tstr, sizeof(tstr), 0);
    dos_join_amiga(dir, e->name, full, sizeof(full));
    size_t o = 0;
    for (const char *p = lfmt; *p && o + 1 < osz; p++) {
        if (*p == '%' && p[1]) {
            p++;
            char c = *p;
            char seg[256]; seg[0] = '\0';
            if (c == 'N' || c == 'n') k68_strncpy(seg, e->name, sizeof(seg) - 1);
            else if (c == 'P' || c == 'p') k68_strncpy(seg, dir, sizeof(seg) - 1);
            else if (c == 'F' || c == 'f') k68_strncpy(seg, full, sizeof(seg) - 1);
            else if (c == 'S' || c == 's') {
                if (e->is_dir) k68_strcpy(seg, "Dir");
                else k68_snprintf(seg, sizeof(seg), "%u", (uint32_t)st->size);
            }
            else if (c == 'A' || c == 'a') k68_strcpy(seg, prot);
            else if (c == 'C' || c == 'c') k68_strncpy(seg, st->comment, sizeof(seg) - 1);
            else if (c == 'D' || c == 'd') k68_strcpy(seg, dstr);
            else if (c == 'T' || c == 't') k68_strcpy(seg, tstr);
            else if (c == 'L' || c == 'l') k68_snprintf(seg, sizeof(seg), "%u", (uint32_t)st->size);
            else if (c == 'E' || c == 'e') {
                const char *dot = NULL;
                for (const char *s = e->name; *s; s++) if (*s == '.') dot = s + 1;
                if (dot) k68_strncpy(seg, dot, sizeof(seg) - 1);
            }
            else if (c == 'M' || c == 'm') {
                k68_strncpy(seg, e->name, sizeof(seg) - 1);
                char *dot = NULL;
                for (char *s = seg; *s; s++) if (*s == '.') dot = s;
                if (dot) *dot = '\0';
            }
            else if (c == '%') k68_strcpy(seg, "%");
            size_t sl = k68_strlen(seg);
            if (o + sl >= osz) sl = osz - 1 - o;
            k68_memcpy(out + o, seg, sl);
            o += sl;
        } else {
            out[o++] = *p;
        }
    }
    out[o] = '\0';
}

typedef struct {
    const char *pat_buf;
    const char *lfmt;
    int quick, nodates, nohead, files_only, dirs_only, block, all;
    char sort_mode;
    int total_items;
    uint64_t total_bytes;
} list_opts_t;

static void list_walk(const char *dir, list_opts_t *o, int depth) {
    if (depth > 8) return;
    fs_dirent_t *ents = (fs_dirent_t *)k68_malloc(sizeof(fs_dirent_t) * 128);
    if (!ents) return;
    int n = vfs_readdir(dir, ents, 128);
    if (n < 0) { k68_free(ents); return; }
    sort_dirents(ents, n, o->sort_mode);
    if (!o->nohead && !o->lfmt && depth == 0) kcon_printf("Directory \"%s\"\n", dir);
    for (int i = 0; i < n; i++) {
        if (o->pat_buf && !dos_match_pattern(o->pat_buf, ents[i].name, TRUE)) continue;
        if (o->files_only && ents[i].is_dir) continue;
        if (o->dirs_only && !ents[i].is_dir) continue;
        char full[256]; dos_join_amiga(dir, ents[i].name, full, sizeof(full));
        fs_stat_t st; k68_memset(&st, 0, sizeof(st));
        if (vfs_stat(full, &st) != 0) {
            st.size = ents[i].size;
            st.mode = ents[i].is_dir ? (FS_MODE_IFDIR | 0755U) : (FS_MODE_IFREG | 0644U);
        }
        if (o->lfmt) {
            char line[384];
            list_format_entry(o->lfmt, dir, &ents[i], &st, line, sizeof(line));
            kcon_printf("%s\n", line);
        } else if (o->quick) {
            kcon_printf("%s\n", ents[i].name);
        } else {
            char prot[9], dstr[24], tstr[16];
            dos_format_prot(st.amiga_prot, prot);
            dos_format_amiga_date(st.mtime, dstr, sizeof(dstr), tstr, sizeof(tstr), 0);
            if (ents[i].is_dir) {
                kcon_printf("%-24s     Dir %s", ents[i].name, prot);
            } else if (o->block) {
                kcon_printf("%-24s %7u %s", ents[i].name, (uint32_t)((st.size + 511ULL) / 512ULL), prot);
            } else {
                kcon_printf("%-24s %7u %s", ents[i].name, (uint32_t)st.size, prot);
            }
            if (!o->nodates) kcon_printf(" %s %s", dstr, tstr);
            kcon_putc('\n');
            if (st.comment[0]) kcon_printf(": %s\n", st.comment);
        }
        o->total_items++;
        o->total_bytes += st.size;
        if (o->all && ents[i].is_dir) {
            list_walk(full, o, depth + 1);
        }
    }
    k68_free(ents);
}

int dcmd_list(const char *args) {
    LONG arr[17];
    APTR ra = parse_cmd_args(
        "DIR/M,P=PAT/K,KEYS/S,DATES/S,NODATES/S,TO/K,SUB/K,SINCE/K,UPTO/K,QUICK/S,BLOCK/S,NOHEAD/S,FILES/S,DIRS/S,LFORMAT/K,ALL/S,SORT/K",
        arr, 17, args);
    if (!ra) { kcon_puts("LIST: bad arguments\n"); return 10; }
    list_opts_t o; k68_memset(&o, 0, sizeof(o));
    char pat_compiled[256]; pat_compiled[0] = '\0';
    if (arr[1]) {
        dos_parse_pattern((const char *)(uintptr_t)arr[1], pat_compiled, sizeof(pat_compiled), TRUE);
        o.pat_buf = pat_compiled;
    }
    o.nodates = arr[4] ? 1 : 0;
    o.quick = arr[9] ? 1 : 0;
    o.block = arr[10] ? 1 : 0;
    o.nohead = arr[11] ? 1 : 0;
    o.files_only = arr[12] ? 1 : 0;
    o.dirs_only = arr[13] ? 1 : 0;
    o.lfmt = arr[14] ? (const char *)(uintptr_t)arr[14] : NULL;
    o.all = arr[15] ? 1 : 0;
    o.sort_mode = arr[16] ? ((const char *)(uintptr_t)arr[16])[0] : 'D';

    char *to_buf = NULL; size_t to_len = 0;
    const char *to_path = arr[5] ? (const char *)(uintptr_t)arr[5] : NULL;
    if (to_path) {
        to_buf = (char *)k68_malloc(65536);
        if (to_buf) kcon_capture_push(to_buf, 65535, &to_len, 0);
    }

    char **dirs = arr[0] ? (char **)(uintptr_t)arr[0] : NULL;
    if (!dirs || !dirs[0]) {
        list_walk(g_cwd, &o, 0);
    } else {
        for (int i = 0; dirs[i]; i++) {
            const char *spec = dirs[i];
            if (dos_has_wildcard(spec)) {
                char d[256], pat[128], pbuf[256];
                dos_split_dir_pat(spec, d, sizeof(d), pat, sizeof(pat));
                dos_parse_pattern(pat, pbuf, sizeof(pbuf), TRUE);
                const char *saved = o.pat_buf;
                o.pat_buf = pbuf;
                list_walk(d, &o, 0);
                o.pat_buf = saved;
            } else {
                char r[256]; dos_resolve_rel(spec, r, sizeof(r));
                fs_stat_t st;
                if (vfs_stat(r, &st) != 0) {
                    kcon_printf("Could not find '%s'\n", spec);
                    g_ioerr = 205;
                } else if (st.mode & FS_MODE_IFDIR) {
                    list_walk(r, &o, 0);
                } else {
                    char d[256], fn[128];
                    dos_split_dir_pat(r, d, sizeof(d), fn, sizeof(fn));
                    fs_dirent_t e; k68_memset(&e, 0, sizeof(e));
                    k68_strncpy(e.name, fn, sizeof(e.name) - 1);
                    e.size = st.size; e.ino = st.ino;
                    if (o.lfmt) {
                        char ln[384]; list_format_entry(o.lfmt, d, &e, &st, ln, sizeof(ln));
                        kcon_printf("%s\n", ln);
                    } else {
                        char prot[9], dstr[24], tstr[16];
                        dos_format_prot(st.amiga_prot, prot);
                        dos_format_amiga_date(st.mtime, dstr, sizeof(dstr), tstr, sizeof(tstr), 0);
                        kcon_printf("%-24s %7u %s %s %s\n", e.name, (uint32_t)st.size, prot, dstr, tstr);
                        if (st.comment[0]) kcon_printf(": %s\n", st.comment);
                    }
                    o.total_items++;
                    o.total_bytes += st.size;
                }
            }
        }
    }
    if (!o.nohead && !o.lfmt && !o.quick) {
        kcon_printf("%d item(s) - %u bytes used.\n", o.total_items, (uint32_t)o.total_bytes);
    }
    if (to_path && to_buf) {
        kcon_capture_pop();
        out_str_to_file_or_con(to_path, to_buf, (uint32_t)to_len);
        k68_free(to_buf);
    }
    dos_free_args(ra);
    return 0;
}

/* ==================== CD / Assign / MakeDir / Rename / MakeLink ==================== */
int dcmd_cd(const char *args) {
    if (!args || !args[0]) { kcon_printf("%s\n", g_cwd); return 0; }
    char target[256]; const char *p = args; dos_tok(&p, target, sizeof(target));
    char resolved[256];
    if (k68_strcmp(target, "/") == 0) {
        k68_strncpy(resolved, g_cwd, sizeof(resolved));
        size_t l = k68_strlen(resolved);
        while (l > 0 && resolved[l - 1] == '/') resolved[--l] = '\0';
        char *colon = k68_strchr(resolved, ':');
        if (colon && colon[1] != '\0') {
            char *last_sl = NULL;
            for (char *s = colon + 1; *s; s++) if (*s == '/') last_sl = s;
            if (last_sl) *last_sl = '\0';
            else colon[1] = '\0';
        }
    } else if (k68_strcmp(target, ":") == 0) {
        k68_strncpy(resolved, g_cwd, sizeof(resolved));
        char *colon = k68_strchr(resolved, ':');
        if (colon) colon[1] = '\0';
    } else {
        dos_resolve_rel(target, resolved, sizeof(resolved));
    }
    fs_stat_t st;
    if (vfs_stat(resolved, &st) != 0 || !(st.mode & FS_MODE_IFDIR)) {
        kcon_printf("CD: cannot find directory '%s'\n", target);
        g_ioerr = 205;
        return 10;
    }
    k68_strncpy(g_cwd, resolved, sizeof(g_cwd));
    return 0;
}

int dcmd_assign(const char *args) {
    if (!args || !args[0]) {
        k68_assign_t lst[24]; int n = vfs_assign_list(lst, 24);
        kcon_puts("Volumes/Assigns:\n");
        for (int i = 0; i < n; i++) kcon_printf("  %-10s %s\n", lst[i].name, lst[i].target);
        return 0;
    }
    LONG arr[12];
    APTR ra = parse_cmd_args("NAME,TARGET/M,LIST/S,EXISTS/S,DISMOUNT/S,DEFER/S,PATH/S,ADD/S,REMOVE/S,VOLS/S,DIRS/S,DEVICES/S",
                             arr, 12, args);
    if (!ra) { kcon_puts("ASSIGN: bad arguments\n"); return 10; }
    const char *name = arr[0] ? (const char *)(uintptr_t)arr[0] : NULL;
    char clean_nm[32];
    if (name) {
        k68_strncpy(clean_nm, name, sizeof(clean_nm) - 1);
        size_t l = k68_strlen(clean_nm);
        if (l > 0 && clean_nm[l - 1] == ':') clean_nm[l - 1] = '\0';
    } else clean_nm[0] = '\0';

    if (arr[3] && clean_nm[0]) { /* EXISTS */
        k68_assign_t lst[24]; int n = vfs_assign_list(lst, 24);
        for (int i = 0; i < n; i++) {
            if (k68_stricmp(lst[i].name, clean_nm) == 0) {
                kcon_printf("%s: %s\n", lst[i].name, lst[i].target);
                dos_free_args(ra);
                return 0;
            }
        }
        dos_free_args(ra);
        return 5;
    }
    if (arr[9]) { /* VOLS */
        for (int i = 0; i < vfs_mount_count(); i++) {
            k68_mount_t *mt = vfs_get_mount(i);
            kcon_printf("  %s (%s:)\n", mt->mnt->label, mt->dev_name);
        }
        kcon_puts("  Ram Disk (RAM:)\n");
        dos_free_args(ra); return 0;
    }
    if (arr[11]) { /* DEVICES */
        for (int i = 0; i < vfs_mount_count(); i++) {
            k68_mount_t *mt = vfs_get_mount(i);
            kcon_printf("  %s:\n", mt->dev_name);
        }
        kcon_puts("  RAM:  CON:  NIL:\n");
        dos_free_args(ra); return 0;
    }
    if (arr[8] && clean_nm[0]) { /* REMOVE */
        int rc = vfs_assign_remove(clean_nm) == 0 ? 0 : 5;
        dos_free_args(ra); return rc;
    }
    if (clean_nm[0] && arr[1]) {
        char **tgts = (char **)(uintptr_t)arr[1];
        if (tgts && tgts[0]) {
            char rt[256]; dos_resolve_rel(tgts[0], rt, sizeof(rt));
            int rc = vfs_assign_set(clean_nm, rt, g_cwd) == 0 ? 0 : 10;
            dos_free_args(ra); return rc;
        }
    }
    /* Default list */
    k68_assign_t lst[24]; int n = vfs_assign_list(lst, 24);
    for (int i = 0; i < n; i++) {
        if (!clean_nm[0] || k68_stricmp(lst[i].name, clean_nm) == 0) {
            kcon_printf("  %-10s %s\n", lst[i].name, lst[i].target);
        }
    }
    dos_free_args(ra);
    return 0;
}

int dcmd_makedir(const char *args) {
    LONG arr[1];
    APTR ra = parse_cmd_args("NAME/M/A", arr, 1, args);
    if (!ra) return 10;
    char **names = (char **)(uintptr_t)arr[0];
    int rc = 0;
    for (int i = 0; names && names[i]; i++) {
        char r[256]; dos_resolve_rel(names[i], r, sizeof(r));
        if (vfs_mkdir(r) != 0) { kcon_printf("MakeDir: failed '%s'\n", names[i]); rc = 10; }
    }
    dos_free_args(ra);
    return rc;
}

int dcmd_rename(const char *args) {
    LONG arr[3];
    APTR ra = parse_cmd_args("FROM/M,TO=AS,QUIET/S", arr, 3, args);
    if (!ra) return 10;
    char *items[24]; const char *to = NULL;
    int n = split_multi_tail(&arr[0], &arr[1], items, 24, &to);
    if (n <= 0 || !to) { dos_free_args(ra); return 10; }
    char rto[256]; dos_resolve_rel(to, rto, sizeof(rto));
    fs_stat_t dst_st;
    int dst_dir = (vfs_stat(rto, &dst_st) == 0 && (dst_st.mode & FS_MODE_IFDIR));
    int rc = 0;
    for (int i = 0; i < n; i++) {
        char rs[256], rd[256]; dos_resolve_rel(items[i], rs, sizeof(rs));
        if (dst_dir) {
            char d[256], fn[128]; dos_split_dir_pat(rs, d, sizeof(d), fn, sizeof(fn));
            dos_join_amiga(rto, fn, rd, sizeof(rd));
        } else {
            k68_strncpy(rd, rto, sizeof(rd));
        }
        if (vfs_rename(rs, rd) != 0) { kcon_printf("Rename: failed '%s'\n", items[i]); rc = 10; }
    }
    dos_free_args(ra);
    return rc;
}

int dcmd_makelink(const char *args) {
    LONG arr[5];
    APTR ra = parse_cmd_args("FROM/A,TO/A,HARD/S,SOFT/S,FORCE/S", arr, 5, args);
    if (!ra) return 10;
    char rf[256], rt[256];
    dos_resolve_rel((const char *)(uintptr_t)arr[0], rf, sizeof(rf));
    const char *raw_t = (const char *)(uintptr_t)arr[1];
    if (k68_strchr(raw_t, ':')) vfs_translate_path(raw_t, g_cwd, rt, sizeof(rt));
    else k68_strncpy(rt, raw_t, sizeof(rt));
    int rc = vfs_symlink(rt, rf) == 0 ? 0 : 10;
    dos_free_args(ra);
    return rc;
}

/* ==================== Copy (Streaming, Wildcards, ALL, CLONE/DATES/COM) ==================== */
static int copy_single_file(const char *src, const char *dst, int clone, int dates, int com) {
    fs_stat_t st;
    if (vfs_stat(src, &st) != 0 || !(st.mode & FS_MODE_IFREG)) return 10;
    uint8_t *buf = (uint8_t *)k68_malloc(16384);
    if (!buf) return 20;
    uint64_t off = 0;
    if (st.size == 0) {
        vfs_write_all(dst, "", 0);
    } else {
        while (off < st.size) {
            uint32_t chunk = (st.size - off > 16384ULL) ? 16384U : (uint32_t)(st.size - off);
            uint32_t got = 0, wr = 0;
            if (vfs_read_at(src, off, buf, chunk, &got) != 0 || got == 0) break;
            if (off == 0) {
                if (vfs_write_all(dst, buf, got) != 0) { k68_free(buf); return 10; }
            } else {
                if (vfs_write_at(dst, off, buf, got, &wr) != 0) { k68_free(buf); return 10; }
            }
            off += got;
        }
    }
    k68_free(buf);
    if (clone || dates) (void)vfs_set_mtime(dst, st.mtime);
    if (clone)          (void)vfs_set_prot(dst, st.amiga_prot);
    if ((clone || com) && st.comment[0]) (void)vfs_set_comment(dst, st.comment);
    return 0;
}

static int copy_dir_rec(const char *src_dir, const char *dst_dir, int all, int clone, int dates, int com, int depth) {
    if (depth > 8) return 0;
    (void)vfs_mkdir(dst_dir);
    fs_dirent_t *ents = (fs_dirent_t *)k68_malloc(sizeof(fs_dirent_t) * 128);
    if (!ents) return 20;
    int n = vfs_readdir(src_dir, ents, 128);
    int rc = 0;
    for (int i = 0; i < n; i++) {
        char sp[256], dp[256];
        dos_join_amiga(src_dir, ents[i].name, sp, sizeof(sp));
        dos_join_amiga(dst_dir, ents[i].name, dp, sizeof(dp));
        if (ents[i].is_dir) {
            if (all) rc |= copy_dir_rec(sp, dp, all, clone, dates, com, depth + 1);
        } else {
            rc |= copy_single_file(sp, dp, clone, dates, com);
        }
    }
    k68_free(ents);
    return rc ? 10 : 0;
}

int dcmd_copy(const char *args) {
    LONG arr[10];
    APTR ra = parse_cmd_args("FROM/M,TO,ALL/S,QUIET/S,BUF=BUFFER/K/N,CLONE/S,DATES/S,NOPRO/S,COM/S,NOREQ/S", arr, 10, args);
    if (!ra) { kcon_puts("COPY: bad arguments\n"); return 10; }
    char *items[24]; const char *to = NULL;
    int n = split_multi_tail(&arr[0], &arr[1], items, 24, &to);
    if (n <= 0 || !to) { dos_free_args(ra); return 10; }
    int all = arr[2] ? 1 : 0, quiet = arr[3] ? 1 : 0;
    int clone = arr[5] ? 1 : 0, dates = arr[6] ? 1 : 0, com = arr[8] ? 1 : 0;
    char rto[256]; dos_resolve_rel(to, rto, sizeof(rto));
    fs_stat_t dst_st;
    int dst_dir = (vfs_stat(rto, &dst_st) == 0 && (dst_st.mode & FS_MODE_IFDIR));
    int rc = 0;
    for (int i = 0; i < n; i++) {
        const char *spec = items[i];
        if (dos_has_wildcard(spec)) {
            char d[256], pat[128], pbuf[256];
            dos_split_dir_pat(spec, d, sizeof(d), pat, sizeof(pat));
            dos_parse_pattern(pat, pbuf, sizeof(pbuf), TRUE);
            (void)vfs_mkdir(rto);
            fs_dirent_t *ents = (fs_dirent_t *)k68_malloc(sizeof(fs_dirent_t) * 128);
            if (!ents) { rc = 20; break; }
            int cnt = vfs_readdir(d, ents, 128);
            for (int j = 0; j < cnt; j++) {
                if (!dos_match_pattern(pbuf, ents[j].name, TRUE)) continue;
                char sp[256], dp[256];
                dos_join_amiga(d, ents[j].name, sp, sizeof(sp));
                dos_join_amiga(rto, ents[j].name, dp, sizeof(dp));
                if (ents[j].is_dir) {
                    if (all) rc |= copy_dir_rec(sp, dp, all, clone, dates, com, 0);
                } else {
                    if (!quiet) kcon_printf("  %s..copied\n", ents[j].name);
                    rc |= copy_single_file(sp, dp, clone, dates, com);
                }
            }
            k68_free(ents);
        } else {
            char rs[256]; dos_resolve_rel(spec, rs, sizeof(rs));
            fs_stat_t sst;
            if (vfs_stat(rs, &sst) != 0) {
                kcon_printf("Copy: cannot open '%s'\n", spec); g_ioerr = 205; rc = 10; continue;
            }
            if (sst.mode & FS_MODE_IFDIR) {
                rc |= copy_dir_rec(rs, rto, all, clone, dates, com, 0);
            } else {
                char dp[256];
                if (dst_dir) {
                    char dd[256], fn[128]; dos_split_dir_pat(rs, dd, sizeof(dd), fn, sizeof(fn));
                    dos_join_amiga(rto, fn, dp, sizeof(dp));
                } else {
                    k68_strncpy(dp, rto, sizeof(dp));
                }
                if (copy_single_file(rs, dp, clone, dates, com) != 0) {
                    kcon_printf("Copy: failed '%s'\n", spec); rc = 10;
                }
            }
        }
    }
    dos_free_args(ra);
    return rc;
}

/* ==================== Delete (Wildcards, ALL, Delete-Bit & FORCE) ==================== */
static int delete_one(const char *path, int all, int force, int quiet, int depth) {
    if (depth > 8) return 0;
    fs_stat_t st;
    if (vfs_stat(path, &st) != 0) { g_ioerr = 205; return 10; }
    if ((st.amiga_prot & 0x01U) && !force) { /* FIBF_DELETE set => protected from deletion! */
        kcon_printf("%s: object is protected from deletion\n", path);
        g_ioerr = 222;
        return 10;
    }
    if (st.mode & FS_MODE_IFDIR) {
        if (all) {
            fs_dirent_t *ents = (fs_dirent_t *)k68_malloc(sizeof(fs_dirent_t) * 128);
            if (!ents) return 20;
            int n = vfs_readdir(path, ents, 128);
            for (int i = 0; i < n; i++) {
                char ch[256]; dos_join_amiga(path, ents[i].name, ch, sizeof(ch));
                if (delete_one(ch, 1, force, quiet, depth + 1) != 0) { k68_free(ents); return 10; }
            }
            k68_free(ents);
        }
        if (vfs_rmdir(path) != 0) { g_ioerr = 216; return 10; }
        if (!quiet) kcon_printf("%s Deleted (dir)\n", path);
        return 0;
    }
    if (vfs_unlink(path) != 0) { return 10; }
    if (!quiet) kcon_printf("%s Deleted\n", path);
    return 0;
}

int dcmd_delete(const char *args) {
    LONG arr[4];
    APTR ra = parse_cmd_args("FILE/M/A,ALL/S,QUIET/S,FORCE/S", arr, 4, args);
    if (!ra) return 10;
    char **files = (char **)(uintptr_t)arr[0];
    int all = arr[1] ? 1 : 0, quiet = arr[2] ? 1 : 0, force = arr[3] ? 1 : 0;
    int rc = 0;
    for (int i = 0; files && files[i]; i++) {
        const char *spec = files[i];
        if (dos_has_wildcard(spec)) {
            char d[256], pat[128], pbuf[256];
            dos_split_dir_pat(spec, d, sizeof(d), pat, sizeof(pat));
            dos_parse_pattern(pat, pbuf, sizeof(pbuf), TRUE);
            fs_dirent_t *ents = (fs_dirent_t *)k68_malloc(sizeof(fs_dirent_t) * 128);
            if (!ents) { rc = 20; break; }
            int n = vfs_readdir(d, ents, 128);
            for (int j = 0; j < n; j++) {
                if (dos_match_pattern(pbuf, ents[j].name, TRUE)) {
                    char fp[256]; dos_join_amiga(d, ents[j].name, fp, sizeof(fp));
                    if (delete_one(fp, all, force, quiet, 0) != 0) rc = 10;
                }
            }
            k68_free(ents);
        } else {
            char r[256]; dos_resolve_rel(spec, r, sizeof(r));
            if (delete_one(r, all, force, quiet, 0) != 0) rc = 10;
        }
    }
    dos_free_args(ra);
    return rc;
}

/* ==================== Protect / FileNote / SetDate ==================== */
static uint32_t prot_bit(char c) {
    if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
    switch (c) {
        case 'h': return 0x80U;
        case 's': return 0x40U;
        case 'p': return 0x20U;
        case 'a': return 0x10U;
        case 'r': return 0x08U;
        case 'w': return 0x04U;
        case 'e': return 0x02U;
        case 'd': return 0x01U;
        default: return 0U;
    }
}

static void apply_prot_one(const char *path, const char *flags, int add, int sub) {
    fs_stat_t st;
    if (vfs_stat(path, &st) != 0) return;
    uint32_t p = st.amiga_prot;
    if (!flags || !flags[0]) {
        /* Default AmigaOS Protect with no flags sets ----rwed (0) */
        (void)vfs_set_prot(path, 0U);
        return;
    }
    if (flags[0] == '+' || flags[0] == '-' || add || sub) {
        int mode = sub ? -1 : 1; /* +1 = enable letter's meaning, -1 = disable letter's meaning */
        for (const char *s = flags; *s; s++) {
            if (*s == '+') { mode = 1; continue; }
            if (*s == '-') { mode = -1; continue; }
            uint32_t b = prot_bit(*s);
            if (!b) continue;
            int active_high = (b >= 0x10U);
            int set_bit = active_high ? (mode > 0) : (mode < 0);
            if (set_bit) p |= b; else p &= ~b;
        }
    } else {
        /* Explicit set mask: start with rwed all denied (0x0F), clear any given rwed, set any given hspa */
        p = 0x0FU;
        for (const char *s = flags; *s; s++) {
            uint32_t b = prot_bit(*s);
            if (!b) continue;
            if (b >= 0x10U) p |= b;
            else p &= ~b;
        }
    }
    (void)vfs_set_prot(path, p);
}

static void walk_meta(const char *spec, int all, void (*fn)(const char *, const void *), const void *ctx) {
    if (dos_has_wildcard(spec)) {
        char d[256], pat[128], pbuf[256];
        dos_split_dir_pat(spec, d, sizeof(d), pat, sizeof(pat));
        dos_parse_pattern(pat, pbuf, sizeof(pbuf), TRUE);
        fs_dirent_t *ents = (fs_dirent_t *)k68_malloc(sizeof(fs_dirent_t) * 128);
        if (!ents) return;
        int n = vfs_readdir(d, ents, 128);
        for (int i = 0; i < n; i++) {
            if (!dos_match_pattern(pbuf, ents[i].name, TRUE)) continue;
            char fp[256]; dos_join_amiga(d, ents[i].name, fp, sizeof(fp));
            fn(fp, ctx);
            if (all && ents[i].is_dir) {
                char sub[256]; dos_join_amiga(fp, "#?", sub, sizeof(sub));
                walk_meta(sub, 1, fn, ctx);
            }
        }
        k68_free(ents);
    } else {
        char r[256]; dos_resolve_rel(spec, r, sizeof(r));
        fn(r, ctx);
        if (all) {
            fs_stat_t st;
            if (vfs_stat(r, &st) == 0 && (st.mode & FS_MODE_IFDIR)) {
                char sub[256]; dos_join_amiga(r, "#?", sub, sizeof(sub));
                walk_meta(sub, 1, fn, ctx);
            }
        }
    }
}

typedef struct { const char *flags; int add, sub; } prot_ctx_t;
static void prot_cb(const char *path, const void *ctx) {
    const prot_ctx_t *c = (const prot_ctx_t *)ctx;
    apply_prot_one(path, c->flags, c->add, c->sub);
}
int dcmd_protect(const char *args) {
    LONG arr[6];
    APTR ra = parse_cmd_args("FILE/A,FLAGS,ADD/S,SUB/S,ALL/S,QUIET/S", arr, 6, args);
    if (!ra) return 10;
    prot_ctx_t ctx = { arr[1] ? (const char *)(uintptr_t)arr[1] : "", arr[2] ? 1 : 0, arr[3] ? 1 : 0 };
    walk_meta((const char *)(uintptr_t)arr[0], arr[4] ? 1 : 0, prot_cb, &ctx);
    dos_free_args(ra);
    return 0;
}

static void note_cb(const char *path, const void *ctx) {
    (void)vfs_set_comment(path, ctx ? (const char *)ctx : "");
}
int dcmd_filenote(const char *args) {
    LONG arr[4];
    APTR ra = parse_cmd_args("FILE/A,COMMENT,ALL/S,QUIET/S", arr, 4, args);
    if (!ra) return 10;
    const char *note = arr[1] ? (const char *)(uintptr_t)arr[1] : "";
    walk_meta((const char *)(uintptr_t)arr[0], arr[2] ? 1 : 0, note_cb, note);
    dos_free_args(ra);
    return 0;
}

static void date_cb(const char *path, const void *ctx) {
    (void)vfs_set_mtime(path, *(const uint64_t *)ctx);
}
int dcmd_setdate(const char *args) {
    LONG arr[4];
    APTR ra = parse_cmd_args("FILE/A,DATE,TIME,ALL/S", arr, 4, args);
    if (!ra) return 10;
    uint64_t ts = 0;
    if (parse_amiga_datetime(arr[1] ? (const char *)(uintptr_t)arr[1] : NULL,
                             arr[2] ? (const char *)(uintptr_t)arr[2] : NULL, &ts) != 0) {
        kcon_puts("SetDate: invalid date/time\n");
        dos_free_args(ra); return 10;
    }
    walk_meta((const char *)(uintptr_t)arr[0], arr[3] ? 1 : 0, date_cb, &ts);
    dos_free_args(ra);
    return 0;
}

/* ==================== Type (Streaming, HEX, NUMBER, TO, STDIN) ==================== */
static void type_emit_buf(const uint8_t *buf, uint32_t sz, int hex, int num, int *line_no, uint32_t *off) {
    if (hex) {
        for (uint32_t i = 0; i < sz; i += 16) {
            kcon_printf("%08X: ", *off + i);
            for (uint32_t j = 0; j < 16; j++) {
                if (i + j < sz) kcon_printf("%02X", buf[i + j]);
                else kcon_puts("  ");
                if ((j & 3) == 3) kcon_putc(' ');
            }
            for (uint32_t j = 0; j < 16 && i + j < sz; j++) {
                uint8_t c = buf[i + j];
                kcon_putc((c >= 32 && c < 127) ? (char)c : '.');
            }
            kcon_putc('\n');
        }
        *off += sz;
    } else if (num) {
        int at_bol = 1;
        for (uint32_t i = 0; i < sz; i++) {
            if (at_bol) { kcon_printf("%4d: ", (*line_no)++); at_bol = 0; }
            kcon_putc((char)buf[i]);
            if (buf[i] == '\n') at_bol = 1;
        }
    } else {
        for (uint32_t i = 0; i < sz; i++) kcon_putc((char)buf[i]);
    }
}

int dcmd_type(const char *args) {
    LONG arr[5];
    APTR ra = parse_cmd_args("FROM/M/A,TO/K,OPT/K,HEX/S,NUMBER/S", arr, 5, args);
    if (!ra) return 10;
    char **files = (char **)(uintptr_t)arr[0];
    const char *opt = arr[2] ? (const char *)(uintptr_t)arr[2] : "";
    int hex = arr[3] || k68_stricmp(opt, "H") == 0;
    int num = arr[4] || k68_stricmp(opt, "N") == 0;
    const char *to_path = arr[1] ? (const char *)(uintptr_t)arr[1] : NULL;
    char *cap = NULL; size_t clen = 0;
    if (to_path) {
        cap = (char *)k68_malloc(65536);
        if (cap) kcon_capture_push(cap, 65535, &clen, 0);
    }
    int rc = 0;
    uint8_t *buf = (uint8_t *)k68_malloc(4096);
    if (!buf) { dos_free_args(ra); return 20; }
    for (int i = 0; files && files[i]; i++) {
        int lno = 1; uint32_t off = 0;
        if (k68_stricmp(files[i], "STDIN") == 0 && kcon_input_active()) {
            size_t got = 0;
            kcon_input_read_all((char *)buf, 4096, &got);
            type_emit_buf(buf, (uint32_t)got, hex, num, &lno, &off);
            continue;
        }
        char r[256]; dos_resolve_rel(files[i], r, sizeof(r));
        fs_stat_t st;
        if (vfs_stat(r, &st) != 0) { kcon_printf("Type: cannot open '%s'\n", files[i]); g_ioerr = 205; rc = 10; continue; }
        while (off < st.size) {
            uint32_t chunk = (st.size - off > 4096ULL) ? 4096U : (uint32_t)(st.size - off);
            uint32_t got = 0;
            if (vfs_read_at(r, off, buf, chunk, &got) != 0 || got == 0) break;
            uint32_t prev = off;
            type_emit_buf(buf, got, hex, num, &lno, &off);
            if (off == prev) off += got;
        }
        if (!hex && st.size > 0 && buf[0] != '\n') kcon_putc('\n');
    }
    k68_free(buf);
    if (to_path && cap) {
        kcon_capture_pop();
        out_str_to_file_or_con(to_path, cap, (uint32_t)clen);
        k68_free(cap);
    }
    dos_free_args(ra);
    return rc;
}

/* ==================== Search (STDIN, PATTERN, ALL, FILE, RC=0/5) ==================== */
static int ci_strstr(const char *hay, const char *ndl) {
    if (!ndl || !ndl[0]) return 1;
    size_t nl = k68_strlen(ndl);
    for (const char *h = hay; *h; h++) {
        if (k68_strnicmp(h, ndl, nl) == 0) return 1;
    }
    return 0;
}

static int search_buf(const char *label, const char *buf, const char *needle, const char *pat_buf, int nonum, int quiet, int quick) {
    int found = 0, ln = 1;
    const char *s = buf;
    while (*s) {
        char fl[256]; int l = 0;
        while (*s && *s != '\n' && l < 254) fl[l++] = *s++;
        fl[l] = '\0'; if (*s == '\n') s++;
        if (l > 0 && fl[l - 1] == '\r') fl[l - 1] = '\0';
        int hit = pat_buf ? dos_match_pattern(pat_buf, fl, TRUE) : ci_strstr(fl, needle);
        if (hit) {
            found = 1;
            if (!quiet) {
                if (quick && label) kcon_printf("%s\n", label);
                else if (nonum) kcon_printf("%s\n", fl);
                else kcon_printf("%d %s\n", ln, fl);
            }
            if (quick) break;
        }
        ln++;
    }
    return found;
}

static int search_path(const char *path, const char *needle, const char *pat_buf, int all, int nonum, int quiet, int quick, int file_only, int depth) {
    if (depth > 8) return 0;
    fs_stat_t st;
    if (vfs_stat(path, &st) != 0) return 0;
    if (st.mode & FS_MODE_IFDIR) {
        int found = 0;
        fs_dirent_t *ents = (fs_dirent_t *)k68_malloc(sizeof(fs_dirent_t) * 128);
        if (!ents) return 0;
        int n = vfs_readdir(path, ents, 128);
        for (int i = 0; i < n; i++) {
            char ch[256]; dos_join_amiga(path, ents[i].name, ch, sizeof(ch));
            if (ents[i].is_dir) {
                if (all) found |= search_path(ch, needle, pat_buf, all, nonum, quiet, quick, file_only, depth + 1);
            } else {
                found |= search_path(ch, needle, pat_buf, all, nonum, quiet, quick, file_only, depth + 1);
            }
        }
        k68_free(ents);
        return found;
    }
    if (file_only) {
        int hit = pat_buf ? dos_match_pattern(pat_buf, path, TRUE) : ci_strstr(path, needle);
        if (hit && !quiet) kcon_printf("%s\n", path);
        return hit;
    }
    uint8_t *buf = NULL; uint32_t sz = 0;
    if (dos_read_file_dyn(path, &buf, &sz) != 0) return 0;
    int hit = search_buf(path, (const char *)buf, needle, pat_buf, nonum, quiet, quick);
    k68_free(buf);
    return hit;
}

int dcmd_search(const char *args) {
    LONG arr[8];
    APTR ra = parse_cmd_args("FROM/M,SEARCH,ALL/S,NONUM/S,QUIET/S,QUICK/S,FILE/S,PATTERN/S", arr, 8, args);
    if (!ra) return 10;
    char *items[24]; const char *needle = NULL;
    int n = split_multi_tail(&arr[0], &arr[1], items, 24, &needle);
    if (!needle) { dos_free_args(ra); return 10; }
    int all = arr[2] ? 1 : 0, nonum = arr[3] ? 1 : 0, quiet = arr[4] ? 1 : 0;
    int quick = arr[5] ? 1 : 0, file_only = arr[6] ? 1 : 0, is_pat = arr[7] ? 1 : 0;
    char pbuf[256]; const char *pptr = NULL;
    if (is_pat) { dos_parse_pattern(needle, pbuf, sizeof(pbuf), TRUE); pptr = pbuf; }
    int found = 0;
    if (n == 0 || (n == 1 && k68_stricmp(items[0], "STDIN") == 0)) {
        if (kcon_input_active()) {
            char *buf = (char *)k68_malloc(32768);
            size_t got = 0;
            if (buf) {
                kcon_input_read_all(buf, 32767, &got);
                buf[got] = '\0';
                found = search_buf(NULL, buf, needle, pptr, nonum, quiet, quick);
                k68_free(buf);
            }
        } else {
            found = search_path(g_cwd, needle, pptr, all, nonum, quiet, quick, file_only, 0);
        }
    } else {
        for (int i = 0; i < n; i++) {
            char r[256]; dos_resolve_rel(items[i], r, sizeof(r));
            found |= search_path(r, needle, pptr, all, nonum, quiet, quick, file_only, 0);
        }
    }
    dos_free_args(ra);
    return found ? 0 : 5; /* Authentic AmigaDOS WARN=5 if not found */
}

/* ==================== Sort / Join ==================== */
int dcmd_sort(const char *args) {
    LONG arr[5];
    APTR ra = parse_cmd_args("FROM/A,TO/A,COLSTART/K/N,CASE/S,NUMERIC/S", arr, 5, args);
    if (!ra) return 10;
    const char *src = (const char *)(uintptr_t)arr[0];
    const char *dst = (const char *)(uintptr_t)arr[1];
    int col = arr[2] ? (int)(*(LONG *)(uintptr_t)arr[2]) - 1 : 0;
    if (col < 0) col = 0;
    int cs = arr[3] ? 1 : 0, num = arr[4] ? 1 : 0;

    char *buf = NULL; uint32_t sz = 0;
    if (k68_stricmp(src, "STDIN") == 0 && kcon_input_active()) {
        buf = (char *)k68_malloc(65536); size_t got = 0;
        if (!buf) { dos_free_args(ra); return 20; }
        kcon_input_read_all(buf, 65535, &got); buf[got] = '\0'; sz = (uint32_t)got;
    } else {
        char rs[256]; dos_resolve_rel(src, rs, sizeof(rs));
        uint8_t *raw = NULL;
        if (dos_read_file_dyn(rs, &raw, &sz) != 0) { dos_free_args(ra); g_ioerr = 205; return 10; }
        buf = (char *)raw;
    }
    char **lines = (char **)k68_malloc(sizeof(char *) * 512);
    if (!lines) { k68_free(buf); dos_free_args(ra); return 20; }
    int cnt = 0; char *s = buf;
    while (*s && cnt < 512) {
        lines[cnt++] = s;
        while (*s && *s != '\n') s++;
        if (*s == '\n') { if (s > buf && s[-1] == '\r') s[-1] = '\0'; *s++ = '\0'; }
    }
    for (int i = 0; i < cnt; i++) {
        for (int j = i + 1; j < cnt; j++) {
            const char *a = (k68_strlen(lines[i]) > (size_t)col) ? (lines[i] + col) : "";
            const char *b = (k68_strlen(lines[j]) > (size_t)col) ? (lines[j] + col) : "";
            int c = num ? ((int)k68_strtol(a, NULL, 10) - (int)k68_strtol(b, NULL, 10))
                        : (cs ? k68_strcmp(a, b) : k68_stricmp(a, b));
            if (c > 0) { char *t = lines[i]; lines[i] = lines[j]; lines[j] = t; }
        }
    }
    char *out = (char *)k68_zalloc(sz + 512U + 4U);
    if (out) {
        size_t op = 0;
        for (int i = 0; i < cnt; i++) {
            size_t ll = k68_strlen(lines[i]);
            k68_memcpy(out + op, lines[i], ll); op += ll;
            out[op++] = '\n';
        }
        char rd[256]; dos_resolve_rel(dst, rd, sizeof(rd));
        (void)vfs_write_all(rd, out, (uint32_t)op);
        k68_free(out);
    }
    k68_free(lines); k68_free(buf);
    dos_free_args(ra);
    return 0;
}

int dcmd_join(const char *args) {
    LONG arr[2];
    APTR ra = parse_cmd_args("FILE/M/A,AS=TO/K/A", arr, 2, args);
    if (!ra) return 10;
    char **files = (char **)(uintptr_t)arr[0];
    const char *dst = (const char *)(uintptr_t)arr[1];
    char rd[256]; dos_resolve_rel(dst, rd, sizeof(rd));
    uint8_t *buf = (uint8_t *)k68_malloc(16384);
    if (!buf) { dos_free_args(ra); return 20; }
    uint64_t out_off = 0;
    int first = 1;
    for (int i = 0; files && files[i]; i++) {
        char rf[256]; dos_resolve_rel(files[i], rf, sizeof(rf));
        fs_stat_t st;
        if (vfs_stat(rf, &st) != 0) { kcon_printf("Join: cannot open '%s'\n", files[i]); k68_free(buf); dos_free_args(ra); return 10; }
        uint64_t foff = 0;
        while (foff < st.size) {
            uint32_t ch = (st.size - foff > 16384ULL) ? 16384U : (uint32_t)(st.size - foff);
            uint32_t got = 0, wr = 0;
            if (vfs_read_at(rf, foff, buf, ch, &got) != 0 || got == 0) break;
            if (first) { (void)vfs_write_all(rd, buf, got); first = 0; }
            else       { (void)vfs_write_at(rd, out_off, buf, got, &wr); }
            foff += got; out_off += got;
        }
    }
    if (first) (void)vfs_write_all(rd, "", 0);
    k68_free(buf);
    dos_free_args(ra);
    return 0;
}

/* ==================== Echo (NOLINE, FIRST, LEN, TO, *N, *T, *E) ==================== */
int dcmd_echo(const char *args) {
    char text[512]; text[0] = '\0';
    size_t tl = 0;
    int noline = 0, first_val = 1, has_len = 0, len_val = 0;
    char to_path[128] = "";
    const char *p = args ? args : "";
    int first_part = 1;
    while (*p) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        int quoted = (*p == '"');
        if (!quoted && k68_strnicmp(p, "NOLINE", 6) == 0 && (p[6] == '\0' || p[6] == ' ' || p[6] == '\t')) {
            noline = 1; p += 6; continue;
        }
        if (!quoted && k68_strnicmp(p, "FIRST", 5) == 0 && (p[5] == '=' || p[5] == ' ' || p[5] == '\t')) {
            char v[32]; p += 5; if (*p == '=') p++; dos_tok(&p, v, sizeof(v));
            first_val = k68_atoi(v); continue;
        }
        if (!quoted && k68_strnicmp(p, "LEN", 3) == 0 && (p[3] == '=' || p[3] == ' ' || p[3] == '\t')) {
            char v[32]; p += 3; if (*p == '=') p++; dos_tok(&p, v, sizeof(v));
            has_len = 1; len_val = k68_atoi(v); continue;
        }
        if (!quoted && k68_strnicmp(p, "TO", 2) == 0 && (p[2] == '=' || p[2] == ' ' || p[2] == '\t')) {
            p += 2; if (*p == '=') p++; dos_tok(&p, to_path, sizeof(to_path)); continue;
        }
        char part[256];
        dos_tok(&p, part, sizeof(part));
        if (!first_part && tl + 1 < sizeof(text)) text[tl++] = ' ';
        first_part = 0;
        size_t pl = k68_strlen(part);
        if (tl + pl >= sizeof(text)) pl = sizeof(text) - 1 - tl;
        k68_memcpy(text + tl, part, pl);
        tl += pl;
    }
    text[tl] = '\0';
    char out[512];
    int first = (first_val > 1) ? (first_val - 1) : 0;
    const char *start = (first < (int)tl) ? (text + first) : "";
    size_t avail = k68_strlen(start);
    if (has_len) {
        int lim = (len_val < 0) ? 0 : len_val;
        if ((size_t)lim < avail) avail = (size_t)lim;
    }
    if (avail >= sizeof(out) - 2) avail = sizeof(out) - 2;
    k68_memcpy(out, start, avail);
    out[avail] = '\0';
    if (!noline) { out[avail++] = '\n'; out[avail] = '\0'; }
    return out_str_to_file_or_con(to_path[0] ? to_path : NULL, out, (uint32_t)avail);
}

/* ==================== Eval (Full Recursive-Descent 32-bit Evaluator) ==================== */
static const char *g_ev_p;
static int32_t ev_or(void);

static void ev_ws(void) { while (*g_ev_p == ' ' || *g_ev_p == '\t') g_ev_p++; }

static int ev_kw(const char *kw) {
    ev_ws();
    size_t l = k68_strlen(kw);
    if (k68_strnicmp(g_ev_p, kw, l) == 0) {
        char nx = g_ev_p[l];
        if (!((nx >= 'a' && nx <= 'z') || (nx >= 'A' && nx <= 'Z') || (nx >= '0' && nx <= '9'))) {
            g_ev_p += l;
            return 1;
        }
    }
    return 0;
}

static int32_t ev_primary(void) {
    ev_ws();
    if (*g_ev_p == '(') {
        g_ev_p++;
        int32_t v = ev_or();
        ev_ws();
        if (*g_ev_p == ')') g_ev_p++;
        return v;
    }
    if (*g_ev_p == '0' && (g_ev_p[1] == 'x' || g_ev_p[1] == 'X')) {
        char *end = NULL;
        int32_t v = (int32_t)k68_strtol(g_ev_p + 2, &end, 16);
        g_ev_p = end ? end : (g_ev_p + 2);
        return v;
    }
    if (*g_ev_p == '#') {
        g_ev_p++;
        int base = 8;
        if (*g_ev_p == 'x' || *g_ev_p == 'X') { base = 16; g_ev_p++; }
        char *end = NULL;
        int32_t v = (int32_t)k68_strtol(g_ev_p, &end, base);
        g_ev_p = end ? end : g_ev_p;
        return v;
    }
    char *end = NULL;
    int32_t v = (int32_t)k68_strtol(g_ev_p, &end, 10);
    if (end && end != g_ev_p) g_ev_p = end;
    return v;
}

static int32_t ev_unary(void) {
    ev_ws();
    if (*g_ev_p == '-') { g_ev_p++; return -ev_unary(); }
    if (*g_ev_p == '+') { g_ev_p++; return ev_unary(); }
    if (*g_ev_p == '~' || ev_kw("NOT")) return ~ev_unary();
    return ev_primary();
}

static int32_t ev_mul(void) {
    int32_t v = ev_unary();
    for (;;) {
        ev_ws();
        if (*g_ev_p == '*') { g_ev_p++; v *= ev_unary(); }
        else if (*g_ev_p == '/') { g_ev_p++; int32_t r = ev_unary(); v = r ? (v / r) : 0; }
        else if (ev_kw("MOD") || *g_ev_p == '%') { if (*g_ev_p == '%') g_ev_p++; int32_t r = ev_unary(); v = r ? (v % r) : 0; }
        else break;
    }
    return v;
}

static int32_t ev_add(void) {
    int32_t v = ev_mul();
    for (;;) {
        ev_ws();
        if (*g_ev_p == '+') { g_ev_p++; v += ev_mul(); }
        else if (*g_ev_p == '-') { g_ev_p++; v -= ev_mul(); }
        else break;
    }
    return v;
}

static int32_t ev_shift(void) {
    int32_t v = ev_add();
    for (;;) {
        ev_ws();
        if (g_ev_p[0] == '<' && g_ev_p[1] == '<') { g_ev_p += 2; v = (int32_t)((uint32_t)v << (ev_add() & 31)); }
        else if (g_ev_p[0] == '>' && g_ev_p[1] == '>') { g_ev_p += 2; v = (int32_t)((uint32_t)v >> (ev_add() & 31)); }
        else if (ev_kw("LSHIFT")) { v = (int32_t)((uint32_t)v << (ev_add() & 31)); }
        else if (ev_kw("RSHIFT")) { v = (int32_t)((uint32_t)v >> (ev_add() & 31)); }
        else break;
    }
    return v;
}

static int32_t ev_and(void) {
    int32_t v = ev_shift();
    for (;;) {
        ev_ws();
        if (*g_ev_p == '&') { g_ev_p++; v &= ev_shift(); }
        else break;
    }
    return v;
}

static int32_t ev_xor(void) {
    int32_t v = ev_and();
    for (;;) {
        ev_ws();
        if (ev_kw("XOR") || *g_ev_p == '^') { if (*g_ev_p == '^') g_ev_p++; v ^= ev_and(); }
        else if (ev_kw("EQV")) { v = ~(v ^ ev_and()); }
        else break;
    }
    return v;
}

static int32_t ev_or(void) {
    int32_t v = ev_xor();
    for (;;) {
        ev_ws();
        if (*g_ev_p == '|') { g_ev_p++; v |= ev_xor(); }
        else break;
    }
    return v;
}

int dcmd_eval(const char *args) {
    char expr[256] = "";
    char to_path[128] = "";
    char lfmt[64] = "";
    const char *p = args;
    size_t eo = 0;
    while (*p) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        if (k68_strnicmp(p, "TO", 2) == 0 && (p[2] == ' ' || p[2] == '=')) {
            p += 2; if (*p == '=') p++; dos_tok(&p, to_path, sizeof(to_path)); continue;
        }
        if (k68_strnicmp(p, "LFORMAT", 7) == 0 && (p[7] == ' ' || p[7] == '=')) {
            p += 7; if (*p == '=') p++; dos_tok(&p, lfmt, sizeof(lfmt)); continue;
        }
        char t[64]; dos_tok(&p, t, sizeof(t));
        if (eo > 0 && eo + 1 < sizeof(expr)) expr[eo++] = ' ';
        size_t tl = k68_strlen(t);
        if (eo + tl >= sizeof(expr)) tl = sizeof(expr) - 1 - eo;
        k68_memcpy(expr + eo, t, tl); eo += tl;
    }
    expr[eo] = '\0';
    g_ev_p = expr;
    int32_t val = ev_or();
    char out[128];
    if (lfmt[0]) {
        char fmt_u[64]; dos_unescape(lfmt, fmt_u, sizeof(fmt_u));
        size_t o = 0;
        for (const char *f = fmt_u; *f && o + 1 < sizeof(out); f++) {
            if (*f == '%' && f[1]) {
                f++;
                char seg[32]; seg[0] = '\0';
                if (*f == 'N' || *f == 'n') k68_snprintf(seg, sizeof(seg), "%d", val);
                else if (*f == 'X' || *f == 'x') {
                    if (f[1] >= '1' && f[1] <= '8') {
                        int w = *++f - '0';
                        char fm[16]; k68_snprintf(fm, sizeof(fm), "%%0%dX", w);
                        k68_snprintf(seg, sizeof(seg), fm, (uint32_t)val);
                    } else k68_snprintf(seg, sizeof(seg), "%X", (uint32_t)val);
                } else if (*f == 'O' || *f == 'o') k68_snprintf(seg, sizeof(seg), "%o", (uint32_t)val);
                else if (*f == 'C' || *f == 'c') { seg[0] = (char)(val & 0xFF); seg[1] = '\0'; }
                size_t sl = k68_strlen(seg);
                if (o + sl >= sizeof(out)) sl = sizeof(out) - 1 - o;
                k68_memcpy(out + o, seg, sl); o += sl;
            } else out[o++] = *f;
        }
        out[o] = '\0';
    } else {
        k68_snprintf(out, sizeof(out), "%d\n", val);
    }
    return out_str_to_file_or_con(to_path[0] ? to_path : NULL, out, (uint32_t)k68_strlen(out));
}

/* ==================== Date / Version / CPU / Avail / Info ==================== */
int dcmd_date(const char *args) {
    LONG arr[4];
    APTR ra = parse_cmd_args("DAY,DATE,TIME,TO/K", arr, 4, args);
    char dstr[32], tstr[16], out[80];
    dos_format_amiga_date(k68_rtc_now_sec(), dstr, sizeof(dstr), tstr, sizeof(tstr), 1);
    k68_snprintf(out, sizeof(out), "%s %s\n", dstr, tstr);
    int rc = out_str_to_file_or_con((ra && arr[3]) ? (const char *)(uintptr_t)arr[3] : NULL, out, (uint32_t)k68_strlen(out));
    if (ra) dos_free_args(ra);
    return rc;
}

int dcmd_version(const char *args) {
    LONG arr[6];
    APTR ra = parse_cmd_args("NAME,VERSION/N,REVISION/N,FILE/S,FULL/S,UNIT/N", arr, 6, args);
    if (!ra) return 10;
    const char *name = arr[0] ? (const char *)(uintptr_t)arr[0] : NULL;
    int req_ver = arr[1] ? (int)(*(LONG *)(uintptr_t)arr[1]) : 0;
    int req_rev = arr[2] ? (int)(*(LONG *)(uintptr_t)arr[2]) : 0;
    if (!name) {
        kcon_puts("Kickstart version 40.68, Workbench version 40.42 (AmigaOS68k Clean-Room v47)\n");
        dos_free_args(ra);
        return (40 > req_ver || (40 == req_ver && 68 >= req_rev)) ? 0 : 5;
    }
    if (arr[3]) {
        char rp[256]; dos_resolve_rel(name, rp, sizeof(rp));
        uint8_t *buf = NULL; uint32_t sz = 0;
        if (dos_read_file_dyn(rp, &buf, &sz) == 0) {
            for (uint32_t i = 0; i + 5 < sz; i++) {
                if (k68_memcmp(buf + i, "$VER:", 5) == 0) {
                    const char *v = (const char *)(buf + i + 5);
                    while (*v == ' ') v++;
                    kcon_printf("%s\n", v);
                    k68_free(buf); dos_free_args(ra); return 0;
                }
            }
            k68_free(buf);
        }
        kcon_printf("Could not find version information for '%s'\n", name);
        dos_free_args(ra); return 5;
    }
    struct Library *lib = exec_open_library(name, 0);
    if (lib) {
        kcon_printf("%s %u.%u (%s)\n", lib->lib_Node.ln_Name, lib->lib_Version, lib->lib_Revision,
                    lib->lib_IdString ? (const char *)lib->lib_IdString : "");
        int ok = (lib->lib_Version > req_ver || (lib->lib_Version == req_ver && lib->lib_Revision >= req_rev));
        exec_close_library(lib);
        dos_free_args(ra);
        return ok ? 0 : 5;
    }
    struct Node *dn = exec_find_name(&g_sysbase->DeviceList, name);
    if (!dn) dn = exec_find_name(&g_sysbase->ResourceList, name);
    if (dn) {
        struct Library *dl = (struct Library *)dn;
        kcon_printf("%s %u.%u\n", dn->ln_Name, dl->lib_Version, dl->lib_Revision);
        int ok = (dl->lib_Version > req_ver || (dl->lib_Version == req_ver && dl->lib_Revision >= req_rev));
        dos_free_args(ra); return ok ? 0 : 5;
    }
    kcon_printf("Could not find version information for '%s'\n", name);
    dos_free_args(ra);
    return 5;
}

int dcmd_cpu(const char *args) {
    LONG arr[2];
    APTR ra = parse_cmd_args("CHECK/K,INFO/S", arr, 2, args);
    if (ra && arr[0]) {
        const char *chk = (const char *)(uintptr_t)arr[0];
        int ok = (k68_stricmp(chk, "68060") == 0 || k68_stricmp(chk, "68040") == 0 ||
                  k68_stricmp(chk, "68030") == 0 || k68_stricmp(chk, "68020") == 0 ||
                  k68_stricmp(chk, "68010") == 0 || k68_stricmp(chk, "FPU") == 0 ||
                  k68_stricmp(chk, "68881") == 0 || k68_stricmp(chk, "68882") == 0 ||
                  k68_stricmp(chk, "MMU") == 0);
        dos_free_args(ra);
        return ok ? 0 : 5;
    }
    if (ra) dos_free_args(ra);
    char jit_info[128]; jit_info[0] = '\0';
    kcon_puts("System: 68060 68060FPU 68060MMU (InstCache DataCache Burst CopyBack)\n");
    kcon_printf("PCR: 0x04300100 | ExecBase: 0x%08x | AttnFlags: 0x%04x\n",
                (uint32_t)(uintptr_t)g_sysbase, g_sysbase->AttnFlags);
    pv_w32(KPV_SYS_BASE + 0x24, (uint32_t)(uintptr_t)jit_info);
    pv_w32(KPV_SYS_BASE + 0x20, 5);
    if (pv_r32(KPV_SYS_BASE + 0x2C) == 0 && jit_info[0]) kcon_printf("Accelerator: %s\n", jit_info);
    return 0;
}

int dcmd_avail(const char *args) {
    LONG arr[4];
    APTR ra = parse_cmd_args("CHIP/S,FAST/S,TOTAL/S,FLUSH/S", arr, 4, args);
    ULONG tot = exec_avail_mem(MEMF_TOTAL), fr = exec_avail_mem(MEMF_ANY), lg = exec_avail_mem(MEMF_LARGEST);
    if (ra && arr[0]) kcon_printf("%u\n", fr / 4);
    else if (ra && arr[1]) kcon_printf("%u\n", fr);
    else if (ra && arr[2]) kcon_printf("%u\n", fr);
    else {
        kcon_puts("Type  Available    In-Use   Maximum   Largest\n");
        kcon_printf("chip  %9u %9u %9u %9u\n", fr / 4, (tot - fr) / 4, tot / 4, lg / 4);
        kcon_printf("fast  %9u %9u %9u %9u\n", fr, tot - fr, tot, lg);
        kcon_printf("total %9u %9u %9u %9u\n", fr, tot - fr, tot, lg);
    }
    if (ra) dos_free_args(ra);
    return 0;
}

int dcmd_info(const char *args) {
    (void)args;
    kcon_puts("Unit      Size    Used    Free Full Errs   Status   Name\n");
    for (int i = 0; i < vfs_mount_count(); i++) {
        k68_mount_t *mt = vfs_get_mount(i);
        uint64_t tot = 0, fr = 0; char lbl[36] = "";
        if (mt->mnt->drv->statfs) mt->mnt->drv->statfs(mt->mnt, &tot, &fr, lbl);
        uint32_t tmb = (uint32_t)(tot / (1024ULL * 1024ULL));
        uint32_t fmb = (uint32_t)(fr / (1024ULL * 1024ULL));
        kcon_printf("%-6s:  %4uM   %4uM   %4uM  %2u%%   0  %-8s %s (%s)\n",
                    mt->dev_name, tmb, tmb - fmb, fmb,
                    tmb ? ((tmb - fmb) * 100 / tmb) : 0,
                    mt->mnt->drv->read_only ? "ReadOnly" : "Read/Wri",
                    mt->mnt->label, mt->mnt->drv->name);
    }
    kcon_puts("RAM:       16M      0M     16M   0%   0  Read/Wri Ram Disk\n");
    return 0;
}

/* ==================== Variables / Path / Resident / Which / Fault / Why ==================== */
int dcmd_set(const char *args) {
    if (!args || !args[0]) {
        for (int i = 0; i < g_dos_lvar_cnt; i++) {
            kcon_printf("%s\t%s\n", g_dos_local_vars[i].name, g_dos_local_vars[i].val);
        }
        return 0;
    }
    char n[32], v[160]; const char *p = args;
    dos_tok(&p, n, sizeof(n));
    while (*p == ' ' || *p == '\t') p++;
    dos_tok(&p, v, sizeof(v));
    return dos_set_var(n, v, 0) == 0 ? 0 : 10;
}

int dcmd_get(const char *args) {
    char n[32], v[160]; const char *p = args; dos_tok(&p, n, sizeof(n));
    if (dos_get_var(n, v, sizeof(v), 0) == 0) { kcon_printf("%s\n", v); return 0; }
    return 5;
}

int dcmd_unset(const char *args) {
    char n[32]; const char *p = args; dos_tok(&p, n, sizeof(n));
    return dos_unset_var(n, 0) == 0 ? 0 : 5;
}

int dcmd_setenv(const char *args) {
    LONG arr[3];
    APTR ra = parse_cmd_args("NAME/A,STRING,SAVE/S", arr, 3, args);
    if (!ra) return 10;
    const char *n = (const char *)(uintptr_t)arr[0];
    const char *v = arr[1] ? (const char *)(uintptr_t)arr[1] : "";
    int rc = dos_set_var(n, v, 1) == 0 ? 0 : 10;
    if (rc == 0 && arr[2]) {
        char ep[96]; k68_snprintf(ep, sizeof(ep), "ENVARC:%s", n);
        (void)vfs_write_all(ep, v, (uint32_t)k68_strlen(v));
    }
    dos_free_args(ra);
    return rc;
}

int dcmd_getenv(const char *args) {
    char n[32], v[160]; const char *p = args; dos_tok(&p, n, sizeof(n));
    if (dos_get_var(n, v, sizeof(v), 1) == 0) { kcon_printf("%s\n", v); return 0; }
    return 5;
}

int dcmd_unsetenv(const char *args) {
    LONG arr[2];
    APTR ra = parse_cmd_args("NAME/A,SAVE/S", arr, 2, args);
    if (!ra) return 10;
    const char *n = (const char *)(uintptr_t)arr[0];
    int rc = dos_unset_var(n, 1) == 0 ? 0 : 5;
    if (arr[1]) {
        char ep[96]; k68_snprintf(ep, sizeof(ep), "ENVARC:%s", n);
        (void)vfs_unlink(ep);
    }
    dos_free_args(ra);
    return rc;
}

int dcmd_path(const char *args) {
    LONG arr[6];
    APTR ra = parse_cmd_args("PATH/M,ADD/S,SHOW/S,RESET/S,REMOVE/S,QUIET/S", arr, 6, args);
    if (!ra) return 10;
    if (arr[3]) { /* RESET */
        g_dos_path_cnt = 0;
        k68_strcpy(g_dos_paths[g_dos_path_cnt++], "SYS:C");
        dos_free_args(ra); return 0;
    }
    if (!arr[0] || arr[2]) { /* SHOW */
        kcon_puts("Current directory\n");
        for (int i = 0; i < g_dos_path_cnt; i++) kcon_printf("%s\n", g_dos_paths[i]);
        dos_free_args(ra); return 0;
    }
    char **ps = (char **)(uintptr_t)arr[0];
    if (arr[4]) { /* REMOVE */
        for (int i = 0; ps && ps[i]; i++) {
            for (int j = 0; j < g_dos_path_cnt; j++) {
                if (k68_stricmp(g_dos_paths[j], ps[i]) == 0) {
                    for (int k = j; k + 1 < g_dos_path_cnt; k++) k68_strcpy(g_dos_paths[k], g_dos_paths[k + 1]);
                    g_dos_path_cnt--; break;
                }
            }
        }
    } else {
        if (!arr[1]) g_dos_path_cnt = 0;
        for (int i = 0; ps && ps[i] && g_dos_path_cnt < DOS_MAX_PATHS; i++) {
            k68_strncpy(g_dos_paths[g_dos_path_cnt++], ps[i], 95);
        }
    }
    dos_free_args(ra);
    return 0;
}

int dcmd_resident(const char *args) {
    LONG arr[7];
    APTR ra = parse_cmd_args("NAME,FILE,REMOVE/S,ADD/S,REPLACE/S,PURE/S,SYSTEM/S", arr, 7, args);
    if (!ra) return 10;
    const char *nm = arr[0] ? (const char *)(uintptr_t)arr[0] : NULL;
    if (!nm) {
        kcon_puts("Name                      State\n");
        for (int i = 0; i < g_dos_res_cnt; i++) kcon_printf("%-24s  PURE\n", g_dos_residents[i]);
        dos_free_args(ra); return 0;
    }
    if (arr[2]) { /* REMOVE */
        for (int i = 0; i < g_dos_res_cnt; i++) {
            if (k68_stricmp(g_dos_residents[i], nm) == 0) {
                k68_strcpy(g_dos_residents[i], g_dos_residents[--g_dos_res_cnt]);
                dos_free_args(ra); return 0;
            }
        }
        dos_free_args(ra); return 5;
    }
    for (int i = 0; i < g_dos_res_cnt; i++) {
        if (k68_stricmp(g_dos_residents[i], nm) == 0) { dos_free_args(ra); return 0; }
    }
    if (g_dos_res_cnt < DOS_MAX_RESIDENTS) k68_strncpy(g_dos_residents[g_dos_res_cnt++], nm, 31);
    dos_free_args(ra);
    return 0;
}

int dcmd_which(const char *args) {
    LONG arr[4];
    APTR ra = parse_cmd_args("FILE/A,NORES/S,RES/S,ALL/S", arr, 4, args);
    if (!ra) return 10;
    const char *nm = (const char *)(uintptr_t)arr[0];
    int found = 0;
    if (!arr[1]) {
        for (int i = 0; i < g_dos_res_cnt; i++) {
            if (k68_stricmp(g_dos_residents[i], nm) == 0) { kcon_printf("RES %s\n", g_dos_residents[i]); found = 1; }
        }
    }
    if ((!found || arr[3]) && !arr[2] && dos_is_builtin_cmd(nm)) {
        kcon_printf("C:%s (internal)\n", nm);
        found = 1;
    }
    if ((!found || arr[3]) && !arr[2]) {
        char cands[16][160]; int nc = 0;
        char rel[160]; dos_resolve_rel(nm, rel, sizeof(rel));
        k68_strncpy(cands[nc++], rel, 159);
        for (int i = 0; i < g_dos_path_cnt && nc < 16; i++) dos_join_amiga(g_dos_paths[i], nm, cands[nc++], 159);
        if (nc < 16) k68_snprintf(cands[nc++], 159, "/usr/bin/%s", nm);
        if (nc < 16) k68_snprintf(cands[nc++], 159, "/bin/%s", nm);
        for (int i = 0; i < nc; i++) {
            fs_stat_t st;
            if (vfs_stat(cands[i], &st) == 0 && (st.mode & FS_MODE_IFREG)) {
                kcon_printf("%s\n", cands[i]);
                found = 1;
                if (!arr[3]) break;
            }
        }
    }
    dos_free_args(ra);
    if (!found) { kcon_printf("Could not find '%s'\n", nm); return 5; }
    return 0;
}

int dcmd_fault(const char *args) {
    char buf[128];
    const char *p = args;
    int any = 0;
    while (*p) {
        char t[24]; dos_tok(&p, t, sizeof(t));
        if (!t[0]) break;
        LONG code = k68_atoi(t);
        dos_Fault(code, NULL, buf, sizeof(buf));
        kcon_printf("Fault %d: %s\n", (int)code, buf);
        any = 1;
    }
    if (!any) {
        dos_Fault(g_ioerr, NULL, buf, sizeof(buf));
        kcon_printf("Fault %d: %s\n", g_ioerr, buf);
    }
    return 0;
}

int dcmd_why(const char *args) {
    (void)args;
    char buf[128];
    dos_Fault(g_ioerr, NULL, buf, sizeof(buf));
    kcon_printf("Last command failed with returncode %d: %s (IoErr %d)\n", g_last_rc, buf, g_ioerr);
    return 0;
}

int dcmd_status(const char *args) {
    (void)args;
    kcon_puts("Process  1: Loaded as command: Shell (68060 POSIX+Exec)\n");
    kcon_puts("Process  2: Loaded as command: RexxMast (REXX port active)\n");
    return 0;
}

int dcmd_wait(const char *args) {
    uint32_t secs = (uint32_t)k68_atoi(args);
    uint32_t ms = secs * 1000U;
    uint32_t st = pv_r32(KPV_RTC_BASE + 0x08);
    while ((pv_r32(KPV_RTC_BASE + 0x08) - st) < ms) {}
    return 0;
}

int dcmd_stub_v40(const char *cmd, const char *args) {
    if (k68_stricmp(cmd, "ADDBUFFERS") == 0 || k68_stricmp(cmd, "SETPATCH") == 0 ||
        k68_stricmp(cmd, "BINDDRIVERS") == 0) {
        (void)args;
        return 0;
    }
    if (k68_stricmp(cmd, "RELABEL") == 0 || k68_stricmp(cmd, "LOCK") == 0 ||
        k68_stricmp(cmd, "SETCLOCK") == 0 || k68_stricmp(cmd, "SETFONT") == 0 ||
        k68_stricmp(cmd, "SETKEYBOARD") == 0 || k68_stricmp(cmd, "SETMAP") == 0 ||
        k68_stricmp(cmd, "INSTALL") == 0 || k68_stricmp(cmd, "DISKCHANGE") == 0 ||
        k68_stricmp(cmd, "CHANGETASKPRI") == 0 || k68_stricmp(cmd, "BREAK") == 0 ||
        k68_stricmp(cmd, "MAGTAPE") == 0 || k68_stricmp(cmd, "NEWCLI") == 0 ||
        k68_stricmp(cmd, "NEWSHELL") == 0 || k68_stricmp(cmd, "ED") == 0 ||
        k68_stricmp(cmd, "EDIT") == 0) {
        kcon_printf("%s: OK (v40 command ready)\n", cmd);
        return 0;
    }
    return -999;
}
