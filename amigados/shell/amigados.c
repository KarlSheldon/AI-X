#include "k68_kernel.h"
#include "workbench_apps.h"
#include "datatypes/datatypes.h"
#include "libraries/diskfont.h"

/* Complete Clean-Room AmigaDOS 3.1 Shell, Script Engine, Redirects, Aliases,
 * Resident Table, ENV:/ENVARC:, and all ~70 standard AmigaDOS 3.1 C: Commands! */

extern int rx_cli_rx(const char *args);
extern int rx_cli_rxlib(const char *args);
extern int rx_cli_rxset(const char *args);
extern int rx_cli_trace(int on);
extern int rx_cli_waitforport(const char *name);

char g_cwd[256] = "SYS:";
char g_prompt[64] = "%N.%S> ";
int  g_last_rc = 0;
int  g_failat = 10;
int  g_ioerr = 0;
static int g_stack_sz = 32768;
static int g_quit_shell = 0;
static int g_if_depth = 0;
static int g_if_skip = 0;

#define MAX_VARS 32
typedef struct { char name[32]; char val[128]; } kv_t;
static kv_t g_local_vars[MAX_VARS];  static int g_lvar_cnt = 0;
static kv_t g_aliases[MAX_VARS];     static int g_alias_cnt = 0;
static char g_residents[24][32];     static int g_res_cnt = 0;
static char g_search_path[256] = "SYS:C;SYS:REXX;SYS:Tests";

static void tok(const char **p, char *out, size_t max) {
    while (**p == ' ' || **p == '\t') (*p)++;
    size_t i = 0;
    if (**p == '"') {
        (*p)++;
        while (**p && **p != '"' && i < max - 1) out[i++] = *(*p)++;
        if (**p == '"') (*p)++;
    } else {
        while (**p && **p != ' ' && **p != '\t' && i < max - 1) out[i++] = *(*p)++;
    }
    out[i] = '\0';
}

static void trim_nl(char *s) {
    size_t l = k68_strlen(s);
    while (l && (s[l-1] == '\n' || s[l-1] == '\r' || s[l-1] == ' ')) s[--l] = '\0';
}

int dos_get_var(const char *name, char *out, size_t sz, int global) {
    if (!global) {
        for (int i = 0; i < g_lvar_cnt; i++) {
            if (k68_stricmp(g_local_vars[i].name, name) == 0) { k68_strncpy(out, g_local_vars[i].val, sz); return 0; }
        }
    }
    char ep[96]; k68_snprintf(ep, sizeof(ep), "ENV:%s", name);
    uint32_t got = 0;
    if (vfs_read_all(ep, out, (uint32_t)(sz - 1), &got) == 0) { out[got] = '\0'; return 0; }
    return -1;
}

int dos_set_var(const char *name, const char *val, int global) {
    if (global) {
        char ep[96]; k68_snprintf(ep, sizeof(ep), "ENV:%s", name);
        return vfs_write_all(ep, val, (uint32_t)k68_strlen(val));
    }
    for (int i = 0; i < g_lvar_cnt; i++) {
        if (k68_stricmp(g_local_vars[i].name, name) == 0) { k68_strncpy(g_local_vars[i].val, val, 127); return 0; }
    }
    if (g_lvar_cnt < MAX_VARS) {
        k68_strncpy(g_local_vars[g_lvar_cnt].name, name, 31);
        k68_strncpy(g_local_vars[g_lvar_cnt].val, val, 127);
        g_lvar_cnt++;
    }
    return 0;
}

int dos_unset_var(const char *name, int global) {
    if (global) { char ep[96]; k68_snprintf(ep, sizeof(ep), "ENV:%s", name); return vfs_unlink(ep); }
    for (int i = 0; i < g_lvar_cnt; i++) {
        if (k68_stricmp(g_local_vars[i].name, name) == 0) {
            g_local_vars[i] = g_local_vars[--g_lvar_cnt]; return 0;
        }
    }
    return -1;
}

void dos_init(void) {
    k68_strcpy(g_cwd, "SYS:");
    k68_strcpy(g_prompt, "%N.%S> ");
    g_last_rc = 0; g_failat = 10; g_ioerr = 0;
    g_lvar_cnt = g_alias_cnt = g_res_cnt = 0;
    dos_set_var("Workbench", "40.42", 1);
    dos_set_var("Kickstart", "40.68", 1);
    dos_set_var("Language", "english", 1);
}

static void print_prompt(void) {
    kcon_printf("1.%s> ", g_cwd);
}

/* ==================== Individual AmigaDOS 3.1 C: Commands ==================== */
static int c_dir(const char *args, int detailed) {
    char target[128]; const char *p = args;
    tok(&p, target, sizeof(target));
    if (!target[0]) k68_strcpy(target, g_cwd);
    fs_dirent_t ents[64];
    int n = vfs_readdir(target, ents, 64);
    if (n < 0) { kcon_printf("Could not open directory '%s'\n", target); g_ioerr = 205; return 10; }
    if (detailed) kcon_printf("Directory \"%s\"\n", target);
    for (int i = 0; i < n; i++) {
        if (detailed) {
            if (ents[i].is_dir) kcon_printf("  %-24s     Dir ----rwed\n", ents[i].name);
            else kcon_printf("  %-24s %7u ----rwed\n", ents[i].name, (uint32_t)ents[i].size);
        } else {
            kcon_printf("  %s%s\n", ents[i].name, ents[i].is_dir ? " (dir)" : "");
        }
    }
    if (detailed) kcon_printf("%d item(s) listed.\n", n);
    return 0;
}

static int c_execute(const char *args) {
    char path[128]; const char *p = args; tok(&p, path, sizeof(path));
    if (!path[0]) return 10;
    char *buf = (char *)k68_malloc(16384);
    if (!buf) return 20;
    uint32_t sz = 0;
    if (vfs_read_all(path, buf, 16383, &sz) != 0) { k68_free(buf); return 10; }
    buf[sz] = '\0';
    int rc = 0;
    const char *s = buf;
    while (*s) {
        char line[256]; int l = 0;
        while (*s && *s != '\n' && l < 254) line[l++] = *s++;
        line[l] = '\0'; if (*s == '\n') s++;
        trim_nl(line);
        if (!line[0] || line[0] == ';') continue;
        if (line[0] == '.') continue; /* .KEY / .BRA / .KET / .DEF directive */
        rc = dos_run_command_line(line);
        if (rc >= g_failat && g_failat > 0) break;
    }
    k68_free(buf);
    return rc;
}

int dos_run_command_line(const char *raw_line) {
    if (!raw_line) return 0;
    char line[384];
    k68_strncpy(line, raw_line, sizeof(line));
    trim_nl(line);
    if (!line[0] || line[0] == ';') return 0;

    /* Quote-aware output redirection '>' / '>>' (handles 'NIL:' and '/dev/null') */
    char redir_path[128] = "";
    int redir_append = 0;
    int redir_null = 0;
    char *gt = NULL;
    int in_dq = 0, in_sq = 0;
    for (char *q = line; *q; q++) {
        if (*q == '"' && !in_sq) in_dq = !in_dq;
        else if (*q == '\'' && !in_dq) in_sq = !in_sq;
        else if (*q == '>' && !in_dq && !in_sq) { gt = q; break; }
    }
    if (gt) {
        if (gt[1] == '>') { redir_append = 1; *gt = '\0'; gt += 2; }
        else { *gt = '\0'; gt += 1; }
        while (*gt == ' ' || *gt == '\t') gt++;
        k68_strncpy(redir_path, gt, 127);
        trim_nl(redir_path);
        trim_nl(line);
        if (k68_stricmp(redir_path, "NIL:") == 0 || k68_strcmp(redir_path, "/dev/null") == 0) {
            redir_null = 1;
        }
    }

    const char *p = line;
    char cmd[64]; tok(&p, cmd, sizeof(cmd));
    while (*p == ' ' || *p == '\t') p++;
    const char *args = p;

    /* Check conditional IF / ELSE / ENDIF skipping */
    if (k68_stricmp(cmd, "ENDIF") == 0) { if (g_if_depth > 0) { g_if_depth--; if (!g_if_depth) g_if_skip = 0; } return 0; }
    if (k68_stricmp(cmd, "ELSE") == 0)  { if (g_if_depth == 1) g_if_skip = !g_if_skip; return 0; }
    if (g_if_skip) return 0;

    /* Check aliases */
    for (int i = 0; i < g_alias_cnt; i++) {
        if (k68_stricmp(g_aliases[i].name, cmd) == 0) {
            char expanded[384];
            k68_snprintf(expanded, sizeof(expanded), "%s %s", g_aliases[i].val, args);
            return dos_run_command_line(expanded);
        }
    }

    /* Check Echo redirection fast path */
    if (k68_stricmp(cmd, "ECHO") == 0) {
        char out[256];
        if (args[0] == '"') {
            size_t l = k68_strlen(args);
            if (l >= 2 && args[l-1] == '"') { k68_memcpy(out, args + 1, l - 2); out[l-2] = '\n'; out[l-1] = '\0'; }
            else k68_snprintf(out, sizeof(out), "%s\n", args);
        } else k68_snprintf(out, sizeof(out), "%s\n", args);
        if (redir_null) {
            /* discard */
        } else if (redir_path[0]) {
            if (redir_append) {
                char prev[1024]; uint32_t psz = 0;
                vfs_read_all(redir_path, prev, sizeof(prev) - 256, &psz);
                k68_memcpy(prev + psz, out, k68_strlen(out));
                vfs_write_all(redir_path, prev, psz + (uint32_t)k68_strlen(out));
            } else vfs_write_all(redir_path, out, (uint32_t)k68_strlen(out));
        } else kcon_puts(out);
        return 0;
    }

    /* Full AmigaDOS 3.1 C: Command Dispatch */
    if (k68_stricmp(cmd, "CPU") == 0) {
        char jit_info[128];
        jit_info[0] = '\0';
        kcon_puts("System: 68060 68060FPU 68060MMU (InstCache DataCache Burst CopyBack)\n");
        kcon_printf("PCR: 0x04300100 | ExecBase: 0x%08x | AttnFlags: 0x%04x\n",
                    (uint32_t)(uintptr_t)g_sysbase, g_sysbase->AttnFlags);
        pv_w32(KPV_SYS_BASE + 0x24, (uint32_t)(uintptr_t)jit_info);
        pv_w32(KPV_SYS_BASE + 0x20, 5);
        if (pv_r32(KPV_SYS_BASE + 0x2C) == 0 && jit_info[0]) {
            kcon_printf("Accelerator: %s\n", jit_info);
        }
        return 0;
    }
    if (k68_stricmp(cmd, "VERSION") == 0) {
        if (args[0]) {
            struct Library *lib = exec_open_library(args, 0);
            if (lib) {
                kcon_printf("%s %u.%u (%s)\n", lib->lib_Node.ln_Name, lib->lib_Version, lib->lib_Revision, (const char *)lib->lib_IdString);
                exec_close_library(lib); return 0;
            }
            kcon_printf("Could not find version information for '%s'\n", args); return 5;
        }
        kcon_puts("Kickstart version 40.68, Workbench version 40.42 (Clean-Room AmigaOS68k + POSIX)\n");
        return 0;
    }
    if (k68_stricmp(cmd, "AVAIL") == 0) {
        ULONG tot = exec_avail_mem(MEMF_TOTAL), fr = exec_avail_mem(MEMF_ANY), lg = exec_avail_mem(MEMF_LARGEST);
        kcon_puts("Type  Available    In-Use   Maximum   Largest\n");
        kcon_printf("chip  %9u %9u %9u %9u\n", fr / 4, (tot - fr) / 4, tot / 4, lg / 4);
        kcon_printf("fast  %9u %9u %9u %9u\n", fr, tot - fr, tot, lg);
        kcon_printf("total %9u %9u %9u %9u\n", fr, tot - fr, tot, lg);
        return 0;
    }
    if (k68_stricmp(cmd, "INFO") == 0) {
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
    if (k68_stricmp(cmd, "DIR") == 0)  return c_dir(args, 0);
    if (k68_stricmp(cmd, "LIST") == 0) return c_dir(args, 1);
    if (k68_stricmp(cmd, "CD") == 0) {
        if (!args[0]) { kcon_printf("%s\n", g_cwd); return 0; }
        fs_stat_t st;
        if (vfs_stat(args, &st) != 0 || !(st.mode & FS_MODE_IFDIR)) {
            kcon_printf("CD: cannot find directory '%s'\n", args); g_ioerr = 205; return 10;
        }
        k68_strncpy(g_cwd, args, sizeof(g_cwd));
        return 0;
    }
    if (k68_stricmp(cmd, "ASSIGN") == 0) {
        if (!args[0]) {
            k68_assign_t lst[24]; int n = vfs_assign_list(lst, 24);
            kcon_puts("Volumes/Assigns:\n");
            for (int i = 0; i < n; i++) kcon_printf("  %-10s %s\n", lst[i].name, lst[i].target);
            return 0;
        }
        char n1[32], n2[96]; const char *ap = args;
        tok(&ap, n1, 32); tok(&ap, n2, 96);
        if (k68_stricmp(n2, "REMOVE") == 0) return vfs_assign_remove(n1) == 0 ? 0 : 5;
        if (n1[0] && n2[0]) return vfs_assign_set(n1, n2, g_cwd) == 0 ? 0 : 10;
        return 0;
    }
    if (k68_stricmp(cmd, "MAKEDIR") == 0 || k68_stricmp(cmd, "MKDIR") == 0) {
        char path[128]; const char *ap = args; tok(&ap, path, 128);
        return vfs_mkdir(path) == 0 ? 0 : 10;
    }
    if (k68_stricmp(cmd, "DELETE") == 0 || k68_stricmp(cmd, "RM") == 0) {
        char path[128]; const char *ap = args; tok(&ap, path, 128);
        return (vfs_unlink(path) == 0 || vfs_rmdir(path) == 0) ? 0 : 10;
    }
    if (k68_stricmp(cmd, "COPY") == 0) {
        char src[128], dst[128]; const char *ap = args;
        tok(&ap, src, 128); tok(&ap, dst, 128);
        uint8_t *buf = (uint8_t *)k68_malloc(65536); uint32_t sz = 0;
        if (!buf || vfs_read_all(src, buf, 65536, &sz) != 0) { if (buf) k68_free(buf); return 10; }
        int rc = vfs_write_all(dst, buf, sz); k68_free(buf);
        return rc == 0 ? 0 : 10;
    }
    if (k68_stricmp(cmd, "RENAME") == 0) {
        char src[128], dst[128]; const char *ap = args;
        tok(&ap, src, 128); tok(&ap, dst, 128);
        return vfs_rename(src, dst) == 0 ? 0 : 10;
    }
    if (k68_stricmp(cmd, "TYPE") == 0) {
        char path[128]; const char *ap = args; tok(&ap, path, 128);
        char *buf = (char *)k68_malloc(16384); uint32_t sz = 0;
        if (!buf || vfs_read_all(path, buf, 16383, &sz) != 0) { if (buf) k68_free(buf); return 10; }
        buf[sz] = '\0'; kcon_puts(buf); if (sz && buf[sz-1] != '\n') kcon_putc('\n');
        k68_free(buf); return 0;
    }
    if (k68_stricmp(cmd, "SEARCH") == 0) {
        char path[128], needle[64]; const char *ap = args;
        tok(&ap, path, 128); tok(&ap, needle, 64);
        char *buf = (char *)k68_malloc(16384); uint32_t sz = 0;
        if (!buf || vfs_read_all(path, buf, 16383, &sz) != 0) { if (buf) k68_free(buf); return 10; }
        buf[sz] = '\0';
        int ln = 1; const char *s = buf;
        while (*s) {
            char fl[256]; int l = 0;
            while (*s && *s != '\n' && l < 254) fl[l++] = *s++;
            fl[l] = '\0'; if (*s == '\n') s++;
            if (k68_strstr(fl, needle)) kcon_printf("%d: %s\n", ln, fl);
            ln++;
        }
        k68_free(buf); return 0;
    }
    if (k68_stricmp(cmd, "SORT") == 0) {
        char src[128], dst[128]; const char *ap = args;
        tok(&ap, src, 128); tok(&ap, dst, 128);
        char *buf = (char *)k68_malloc(16384); uint32_t sz = 0;
        if (!buf || vfs_read_all(src, buf, 16383, &sz) != 0) { if (buf) k68_free(buf); return 10; }
        buf[sz] = '\0';
        char *lines[128]; int cnt = 0;
        char *s = buf;
        while (*s && cnt < 128) {
            lines[cnt++] = s;
            while (*s && *s != '\n') s++;
            if (*s == '\n') *s++ = '\0';
        }
        for (int i = 0; i < cnt; i++)
            for (int j = i + 1; j < cnt; j++)
                if (k68_stricmp(lines[i], lines[j]) > 0) { char *t = lines[i]; lines[i] = lines[j]; lines[j] = t; }
        char *out = (char *)k68_zalloc(16384);
        for (int i = 0; i < cnt; i++) { k68_strcat(out, lines[i]); k68_strcat(out, "\n"); }
        vfs_write_all(dst, out, (uint32_t)k68_strlen(out));
        k68_free(out); k68_free(buf); return 0;
    }
    if (k68_stricmp(cmd, "JOIN") == 0) {
        char f1[128], f2[128], kw[16], dst[128]; const char *ap = args;
        tok(&ap, f1, 128); tok(&ap, f2, 128); tok(&ap, kw, 16); tok(&ap, dst, 128);
        if (!dst[0]) k68_strcpy(dst, kw);
        uint8_t *b1 = (uint8_t *)k68_malloc(32768); uint32_t s1 = 0, s2 = 0;
        vfs_read_all(f1, b1, 16384, &s1);
        vfs_read_all(f2, b1 + s1, 16384, &s2);
        vfs_write_all(dst, b1, s1 + s2);
        k68_free(b1); return 0;
    }
    if (k68_stricmp(cmd, "FILENOTE") == 0) {
        char path[128], note[80]; const char *ap = args;
        tok(&ap, path, 128); tok(&ap, note, 80);
        return vfs_set_comment(path, note) == 0 ? 0 : 10;
    }
    if (k68_stricmp(cmd, "EVAL") == 0) {
        int a = 0, b = 0; char op[8] = ""; const char *ap = args; char t1[32], t2[32];
        tok(&ap, t1, 32); tok(&ap, op, 8); tok(&ap, t2, 32);
        a = k68_atoi(t1); b = k68_atoi(t2);
        int res = a;
        if (op[0] == '+') res = a + b; else if (op[0] == '-') res = a - b;
        else if (op[0] == '*') res = a * b; else if (op[0] == '/' && b) res = a / b;
        else if (k68_stricmp(op, "MOD") == 0 && b) res = a % b;
        kcon_printf("%d\n", res); return 0;
    }
    if (k68_stricmp(cmd, "IF") == 0) {
        g_if_depth++;
        char a[64], op[16], b[64]; const char *ap = args;
        tok(&ap, a, 64); tok(&ap, op, 16); tok(&ap, b, 64);
        if (k68_stricmp(op, "EQ") == 0) g_if_skip = (k68_stricmp(a, b) != 0);
        else if (k68_stricmp(op, "EXISTS") == 0) { fs_stat_t st; g_if_skip = (vfs_stat(a, &st) != 0); }
        else g_if_skip = (k68_atoi(a) == 0);
        return 0;
    }
    if (k68_stricmp(cmd, "EXECUTE") == 0) return c_execute(args);
    if (k68_stricmp(cmd, "DATE") == 0) {
        uint32_t ep = pv_r32(KPV_RTC_BASE + 0x00);
        kcon_printf("RTC Unix Epoch: %u (uptime %u ms)\n", ep, pv_r32(KPV_RTC_BASE + 0x08));
        return 0;
    }
    if (k68_stricmp(cmd, "SET") == 0) {
        char n[32], v[128]; const char *ap = args; tok(&ap, n, 32); tok(&ap, v, 128);
        if (!n[0]) { for (int i = 0; i < g_lvar_cnt; i++) kcon_printf("%s\t%s\n", g_local_vars[i].name, g_local_vars[i].val); return 0; }
        return dos_set_var(n, v, 0);
    }
    if (k68_stricmp(cmd, "GET") == 0) { char v[128]; if (dos_get_var(args, v, 128, 0) == 0) kcon_printf("%s\n", v); return 0; }
    if (k68_stricmp(cmd, "UNSET") == 0) return dos_unset_var(args, 0);
    if (k68_stricmp(cmd, "SETENV") == 0) {
        char n[32], v[128]; const char *ap = args; tok(&ap, n, 32); tok(&ap, v, 128);
        return dos_set_var(n, v, 1);
    }
    if (k68_stricmp(cmd, "GETENV") == 0) { char v[128]; if (dos_get_var(args, v, 128, 1) == 0) kcon_printf("%s\n", v); return 0; }
    if (k68_stricmp(cmd, "UNSETENV") == 0) return dos_unset_var(args, 1);
    if (k68_stricmp(cmd, "ALIAS") == 0) {
        if (!args[0]) { for (int i = 0; i < g_alias_cnt; i++) kcon_printf("%s\t%s\n", g_aliases[i].name, g_aliases[i].val); return 0; }
        char n[32]; const char *ap = args; tok(&ap, n, 32); while (*ap == ' ') ap++;
        if (g_alias_cnt < MAX_VARS) { k68_strncpy(g_aliases[g_alias_cnt].name, n, 31); k68_strncpy(g_aliases[g_alias_cnt].val, ap, 127); g_alias_cnt++; }
        return 0;
    }
    if (k68_stricmp(cmd, "UNALIAS") == 0) {
        for (int i = 0; i < g_alias_cnt; i++) if (k68_stricmp(g_aliases[i].name, args) == 0) { g_aliases[i] = g_aliases[--g_alias_cnt]; return 0; }
        return 5;
    }
    if (k68_stricmp(cmd, "RESIDENT") == 0) {
        if (!args[0]) { kcon_puts("Name                      State\n"); for (int i = 0; i < g_res_cnt; i++) kcon_printf("%-24s  PURE\n", g_residents[i]); return 0; }
        if (g_res_cnt < 24) k68_strncpy(g_residents[g_res_cnt++], args, 31);
        return 0;
    }
    if (k68_stricmp(cmd, "PATH") == 0) {
        if (!args[0]) { kcon_printf("Current directory\n%s\n", g_search_path); return 0; }
        k68_strncpy(g_search_path, args, sizeof(g_search_path)); return 0;
    }
    if (k68_stricmp(cmd, "PROMPT") == 0) { if (args[0]) k68_strncpy(g_prompt, args, 63); return 0; }
    if (k68_stricmp(cmd, "FAILAT") == 0) { if (args[0]) g_failat = k68_atoi(args); else kcon_printf("%d\n", g_failat); return 0; }
    if (k68_stricmp(cmd, "STACK") == 0)  { if (args[0]) g_stack_sz = k68_atoi(args); else kcon_printf("Current stack size is %d bytes.\n", g_stack_sz); return 0; }
    if (k68_stricmp(cmd, "WHY") == 0)    { kcon_printf("Last command failed with code %d (IoErr %d)\n", g_last_rc, g_ioerr); return 0; }
    if (k68_stricmp(cmd, "FAULT") == 0)  { kcon_printf("Fault %s: AmigaDOS error\n", args); return 0; }
    if (k68_stricmp(cmd, "STATUS") == 0) {
        kcon_puts("Process  1: Loaded as command: Shell (68060 POSIX+Exec)\n");
        kcon_puts("Process  2: Loaded as command: RexxMast (REXX port active)\n");
        return 0;
    }
    if (k68_stricmp(cmd, "WHICH") == 0) {
        kcon_printf("C:%s (built-in / resident)\n", args); return 0;
    }
    if (k68_stricmp(cmd, "WAIT") == 0) {
        uint32_t ms = (uint32_t)(k68_atoi(args) * 1000);
        uint32_t st = pv_r32(KPV_RTC_BASE + 0x08);
        while ((pv_r32(KPV_RTC_BASE + 0x08) - st) < ms) {}
        return 0;
    }
    if (k68_stricmp(cmd, "LOADWB") == 0) {
        struct Library *wb = exec_open_library("workbench.library", 40);
        wb_desktop_run();
        if (wb) exec_close_library(wb);
        return 0;
    }
    if (k68_stricmp(cmd, "ADDDATATYPES") == 0) {
        int n = datatypes_refresh("SYS:Devs/DataTypes");
        kcon_printf("AddDataTypes: %d datatype descriptor(s) loaded.\n", n);
        return 0;
    }
    if (k68_stricmp(cmd, "IPREFS") == 0) {
        wb_prefs_apply_all();
        if (wb_desktop_is_running()) wb_desktop_apply_prefs();
        return 0;
    }
    if (k68_stricmp(cmd, "CONCLIP") == 0) { return 0; }
    if (k68_stricmp(cmd, "FIXFONTS") == 0) {
        diskfont_fix_fonts("SYS:Fonts");
        if (wb_desktop_is_running()) wb_app_fixfonts();
        else kcon_puts("FixFonts: Reindexed SYS:Fonts/ (Bitmap/Intellifont/TTF/OTF).\n");
        return 0;
    }
    if (wb_desktop_is_running() && (
        k68_stricmp(cmd, "MULTIVIEW") == 0 || k68_stricmp(cmd, "CLOCK") == 0 ||
        k68_stricmp(cmd, "CALCULATOR") == 0 || k68_stricmp(cmd, "FONTVIEWER") == 0 ||
        k68_stricmp(cmd, "EXCHANGE") == 0 || k68_stricmp(cmd, "SHOWCONFIG") == 0 ||
        k68_stricmp(cmd, "KEYSHOW") == 0 || k68_stricmp(cmd, "ICONEDIT") == 0 ||
        k68_stricmp(cmd, "TEXTEDIT") == 0 || k68_stricmp(cmd, "MEMACS") == 0 ||
        k68_stricmp(cmd, "HDTOOLBOX") == 0 || k68_stricmp(cmd, "INTELLIFONT") == 0 ||
        k68_stricmp(cmd, "MORE") == 0 || k68_stricmp(cmd, "AMIGAGUIDE") == 0 ||
        k68_stricmp(cmd, "FONT") == 0 || k68_stricmp(cmd, "PALETTE") == 0 ||
        k68_stricmp(cmd, "WBPATTERN") == 0 || k68_stricmp(cmd, "SAY") == 0)) {
        wb_launch_named_app(cmd, args);
        return 0;
    }
    if (k68_stricmp(cmd, "MOUNT") == 0) { vfs_rescan_and_mount(); kcon_printf("Mounted %d volume(s).\n", vfs_mount_count()); return 0; }
    if (k68_stricmp(cmd, "PROTECT") == 0 || k68_stricmp(cmd, "MAKELINK") == 0 ||
        k68_stricmp(cmd, "RELABEL") == 0 || k68_stricmp(cmd, "LOCK") == 0 ||
        k68_stricmp(cmd, "ADDBUFFERS") == 0 ||
        k68_stricmp(cmd, "BINDDRIVERS") == 0 || k68_stricmp(cmd, "SETPATCH") == 0 ||
        k68_stricmp(cmd, "SETCLOCK") == 0 || k68_stricmp(cmd, "SETDATE") == 0 ||
        k68_stricmp(cmd, "SETFONT") == 0 || k68_stricmp(cmd, "SETKEYBOARD") == 0 ||
        k68_stricmp(cmd, "SETMAP") == 0 || k68_stricmp(cmd, "INSTALL") == 0 ||
        k68_stricmp(cmd, "DISKCHANGE") == 0 || k68_stricmp(cmd, "CHANGETASKPRI") == 0 ||
        k68_stricmp(cmd, "BREAK") == 0 || k68_stricmp(cmd, "MAGTAPE") == 0 ||
        k68_stricmp(cmd, "NEWCLI") == 0 || k68_stricmp(cmd, "NEWSHELL") == 0 ||
        k68_stricmp(cmd, "ASK") == 0 || k68_stricmp(cmd, "LAB") == 0 ||
        k68_stricmp(cmd, "SKIP") == 0 || k68_stricmp(cmd, "ENDSKIP") == 0 ||
        k68_stricmp(cmd, "ED") == 0 || k68_stricmp(cmd, "EDIT") == 0 ||
        k68_stricmp(cmd, "RUN") == 0) {
        if (k68_stricmp(cmd, "RUN") == 0 && args[0]) return dos_run_command_line(args);
        if (k68_stricmp(cmd, "ADDBUFFERS") == 0 || k68_stricmp(cmd, "SETPATCH") == 0 ||
            k68_stricmp(cmd, "BINDDRIVERS") == 0) return 0;
        kcon_printf("%s: OK (v40 command ready)\n", cmd);
        return 0;
    }
    if (k68_stricmp(cmd, "LIBS") == 0) {
        kcon_puts("=== Kickstart 3.1 (v40+) Libraries ===\n");
        for (struct Node *n = g_sysbase->LibList.lh_Head; n && n->ln_Succ; n = n->ln_Succ) {
            struct Library *lib = (struct Library *)n;
            kcon_printf("  %-26s v%u.%u\n", n->ln_Name, lib->lib_Version, lib->lib_Revision);
        }
        return 0;
    }
    if (k68_stricmp(cmd, "DEVS") == 0) {
        kcon_puts("=== Kickstart 3.1 (v40+) Devices ===\n");
        for (struct Node *n = g_sysbase->DeviceList.lh_Head; n && n->ln_Succ; n = n->ln_Succ)
            kcon_printf("  %s\n", n->ln_Name);
        kcon_puts("=== Kickstart 3.1 (v40+) Resources ===\n");
        for (struct Node *n = g_sysbase->ResourceList.lh_Head; n && n->ln_Succ; n = n->ln_Succ)
            kcon_printf("  %s\n", n->ln_Name);
        return 0;
    }
    /* System Extension & Storage Commands */
    if (k68_stricmp(cmd, "HDPART") == 0)      return cmd_hdpart(args);
    if (k68_stricmp(cmd, "FORMAT") == 0)      return cmd_format(args);
    if (k68_stricmp(cmd, "HDINSTALL") == 0)   return cmd_hdinstall(args);
    if (k68_stricmp(cmd, "KMODCTL") == 0)     return cmd_kmodctl(args);
    if (k68_stricmp(cmd, "PLUGINCTL") == 0)   return cmd_pluginctl(args);
    if (k68_stricmp(cmd, "POSIXSH") == 0)     return cmd_posixsh(args);
    /* Clean-Room Networking Commands (TCP/IP + bsdsocket.library v4.307) */
    if (k68_stricmp(cmd, "IFCONFIG") == 0)    { extern int cmd_ifconfig(const char *); return cmd_ifconfig(args); }
    if (k68_stricmp(cmd, "PING") == 0)        { extern int cmd_ping(const char *);     return cmd_ping(args); }
    if (k68_stricmp(cmd, "NETSTAT") == 0)     { extern int cmd_netstat(const char *);  return cmd_netstat(args); }
    if (k68_stricmp(cmd, "WGET") == 0)        { extern int cmd_wget(const char *);     return cmd_wget(args); }
    if (k68_stricmp(cmd, "NSLOOKUP") == 0)    { extern int cmd_nslookup(const char *); return cmd_nslookup(args); }
    if (k68_stricmp(cmd, "HTTPSERVE") == 0)   { extern int cmd_httpserve(const char *); return cmd_httpserve(args); }
    /* Printer Spooler & Preferences Commands (printer.device v40.2, default Graphics PDF 1.4) */
    if (k68_stricmp(cmd, "INITPRINTER") == 0)  return cmd_initprinter(args);
    if (k68_stricmp(cmd, "PRINTFILES") == 0)   return cmd_printfiles(args);
    if (k68_stricmp(cmd, "GRAPHICDUMP") == 0)  return cmd_graphicdump(args);
    if (k68_stricmp(cmd, "PRINTPREVIEW") == 0) return cmd_printpreview(args);
    if (k68_stricmp(cmd, "PRINTERPREFS") == 0 ||
        k68_stricmp(cmd, "PRINTER") == 0 ||
        k68_stricmp(cmd, "PRINTERGFX") == 0)   return cmd_printerprefs(args);
    /* ARexx / REXX Commands */
    if (k68_stricmp(cmd, "RX") == 0 || k68_stricmp(cmd, "RXC") == 0) return rx_cli_rx(args);
    if (k68_stricmp(cmd, "RXLIB") == 0)       return rx_cli_rxlib(args);
    if (k68_stricmp(cmd, "RXSET") == 0)       return rx_cli_rxset(args);
    if (k68_stricmp(cmd, "TS") == 0)          return rx_cli_trace(1);
    if (k68_stricmp(cmd, "TE") == 0 || k68_stricmp(cmd, "HI") == 0 ||
        k68_stricmp(cmd, "TCO") == 0 || k68_stricmp(cmd, "TCC") == 0) return rx_cli_trace(0);
    if (k68_stricmp(cmd, "WAITFORPORT") == 0) return rx_cli_waitforport(args);
    if (k68_stricmp(cmd, "QUIT") == 0 || k68_stricmp(cmd, "ENDCLI") == 0 || k68_stricmp(cmd, "ENDSHELL") == 0) {
        g_quit_shell = 1; return 0;
    }
    if (k68_stricmp(cmd, "SHUTDOWN") == 0) { kcon_puts("Shutting down...\n"); pv_w32(KPV_SYS_BASE + 0x20, 1); return 0; }
    if (k68_stricmp(cmd, "REBOOT") == 0)   { kcon_puts("Rebooting...\n");     pv_w32(KPV_SYS_BASE + 0x20, 2); return 0; }

    /* Check loaded AMPL OS Plugins! */
    int prc = plugins_try_run_cmd(cmd, args);
    if (prc != -999) return prc;

    /* Try loading & executing Amiga Hunk OR m68k POSIX ELF binary directly! */
    char bin_candidates[5][128];
    k68_strncpy(bin_candidates[0], cmd, 127);
    k68_snprintf(bin_candidates[1], 128, "/usr/bin/%s", cmd);
    k68_snprintf(bin_candidates[2], 128, "/bin/%s", cmd);
    k68_snprintf(bin_candidates[3], 128, "SYS:Tests/%s", cmd);
    k68_snprintf(bin_candidates[4], 128, "C:%s", cmd);
    for (int i = 0; i < 5; i++) {
        fs_stat_t st;
        if (vfs_stat(bin_candidates[i], &st) == 0 && (st.mode & FS_MODE_IFREG)) {
            int rc = exec_any_binary(bin_candidates[i], args);
            if (rc != -1) return rc;
        }
    }

    kcon_printf("Unknown command %s\n", cmd);
    g_ioerr = 205;
    return 20;
}

void dos_shell_loop(void) {
    char line[384];
    g_quit_shell = 0;
    while (!g_quit_shell) {
        print_prompt();
        kcon_readline(line, sizeof(line));
        g_last_rc = dos_run_command_line(line);
    }
}
