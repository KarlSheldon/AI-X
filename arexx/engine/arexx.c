#include "k68_kernel.h"

/* Clean-room Built-In ARexx / REXX 1.15 Interpreter & RexxMast Exec Port Server */
#define RX_MAX_VARS 64
#define RX_MAX_LIBS 16
typedef struct {
    char name[32];
    char val[160];
} rx_var_t;

static rx_var_t g_rx_vars[RX_MAX_VARS];
static int g_rx_var_count = 0;
static struct MsgPort *g_rexx_port = NULL;
static char g_rx_libs[RX_MAX_LIBS][32];
static int g_rx_lib_count = 0;
static char g_rx_addr[24] = "COMMAND";
static char g_rx_clip[RX_MAX_VARS][64];
static char g_rx_clip_names[RX_MAX_VARS][32];
static int g_rx_clip_count = 0;
static int g_rx_trace = 0;

void arexx_init(void) {
    g_rx_var_count = 0;
    g_rx_lib_count = 0;
    g_rx_clip_count = 0;
    k68_strcpy(g_rx_addr, "COMMAND");
    k68_strcpy(g_rx_libs[g_rx_lib_count++], "rexxsupport.library");
    k68_strcpy(g_rx_libs[g_rx_lib_count++], "rexxmathlib.library");
    /* Register resident RexxMast 'REXX' and AmigaDOS 'COMMAND' Exec MsgPorts in Shared Exec Pool! */
    g_rexx_port = exec_create_port("REXX", 0);
    exec_create_port("COMMAND", 0);
}

static const char *rx_get_var(const char *name) {
    for (int i = 0; i < g_rx_var_count; i++) {
        if (k68_stricmp(g_rx_vars[i].name, name) == 0) return g_rx_vars[i].val;
    }
    return name; /* Uninitialized REXX vars evaluate to their uppercased name */
}
static void rx_set_var(const char *name, const char *val) {
    for (int i = 0; i < g_rx_var_count; i++) {
        if (k68_stricmp(g_rx_vars[i].name, name) == 0) {
            k68_strncpy(g_rx_vars[i].val, val, 159); return;
        }
    }
    if (g_rx_var_count < RX_MAX_VARS) {
        k68_strncpy(g_rx_vars[g_rx_var_count].name, name, 31);
        k68_strncpy(g_rx_vars[g_rx_var_count].val, val, 159);
        g_rx_var_count++;
    }
}

static void trim_ws(char *s) {
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') {
        size_t l = k68_strlen(s);
        for (size_t i = 0; i < l; i++) s[i] = s[i + 1];
    }
    size_t l = k68_strlen(s);
    while (l > 0 && (s[l-1] == ' ' || s[l-1] == '\t' || s[l-1] == '\r' || s[l-1] == '\n')) s[--l] = '\0';
}

static void str_upper(char *s) {
    for (; *s; s++) if (*s >= 'a' && *s <= 'z') *s = (char)(*s - 32);
}

static void rx_eval_expr(const char *expr, const char *argstr, char *out, size_t out_sz) {
    char buf[256];
    k68_strncpy(buf, expr, sizeof(buf));
    trim_ws(buf);
    if (!buf[0]) { out[0] = '\0'; return; }

    /* Quoted string literal */
    size_t len = k68_strlen(buf);
    if ((buf[0] == '\'' && buf[len-1] == '\'') || (buf[0] == '"' && buf[len-1] == '"')) {
        /* Handle simple concatenation outside quotes? Check if there is only one string */
        int inner_q = 0;
        for (size_t i = 1; i < len - 1; i++) if (buf[i] == buf[0]) { inner_q = 1; break; }
        if (!inner_q) {
            size_t cl = len - 2; if (cl >= out_sz) cl = out_sz - 1;
            k68_memcpy(out, buf + 1, cl); out[cl] = '\0';
            return;
        }
    }

    /* Simple concatenation operator '||' outside quotes (must precede BIF check for e.g. 'txt' || SHOW('P')) */
    char qch = 0;
    for (size_t i = 0; i + 1 < len; i++) {
        if (buf[i] == '\'' || buf[i] == '"') {
            if (!qch) qch = buf[i];
            else if (qch == buf[i]) qch = 0;
        } else if (!qch && buf[i] == '|' && buf[i + 1] == '|') {
            buf[i] = '\0';
            char l[160], r[160];
            rx_eval_expr(buf, argstr, l, sizeof(l));
            rx_eval_expr(buf + i + 2, argstr, r, sizeof(r));
            k68_snprintf(out, out_sz, "%s%s", l, r);
            return;
        }
    }

    /* Built-in Functions: NAME(arg1, ...) */
    char *lp = k68_strchr(buf, '(');
    if (lp && buf[len - 1] == ')') {
        char fn[32]; size_t fl = (size_t)(lp - buf);
        if (fl > 0 && fl < 31) {
            k68_memcpy(fn, buf, fl); fn[fl] = '\0'; str_upper(fn);
            char inner[192]; size_t il = len - fl - 2; if (il > 191) il = 191;
            k68_memcpy(inner, lp + 1, il); inner[il] = '\0';
            char a1[128], a2[64]; a1[0] = a2[0] = '\0';
            char *comma = k68_strchr(inner, ',');
            if (comma) {
                *comma = '\0';
                rx_eval_expr(inner, argstr, a1, sizeof(a1));
                rx_eval_expr(comma + 1, argstr, a2, sizeof(a2));
            } else {
                rx_eval_expr(inner, argstr, a1, sizeof(a1));
            }
            if (k68_strcmp(fn, "LENGTH") == 0) { k68_snprintf(out, out_sz, "%u", (uint32_t)k68_strlen(a1)); return; }
            if (k68_strcmp(fn, "UPPER") == 0)  { k68_strncpy(out, a1, out_sz); str_upper(out); return; }
            if (k68_strcmp(fn, "STRIP") == 0)  { k68_strncpy(out, a1, out_sz); trim_ws(out); return; }
            if (k68_strcmp(fn, "REVERSE") == 0){
                size_t l1 = k68_strlen(a1); if (l1 >= out_sz) l1 = out_sz - 1;
                for (size_t i = 0; i < l1; i++) out[i] = a1[l1 - 1 - i];
                out[l1] = '\0'; return;
            }
            if (k68_strcmp(fn, "LEFT") == 0) {
                int n = k68_atoi(a2); if (n < 0) n = 0; if ((size_t)n >= out_sz) n = (int)out_sz - 1;
                k68_strncpy(out, a1, (size_t)n + 1); return;
            }
            if (k68_strcmp(fn, "RIGHT") == 0) {
                int n = k68_atoi(a2); size_t l1 = k68_strlen(a1);
                k68_strncpy(out, ((size_t)n < l1) ? (a1 + l1 - (size_t)n) : a1, out_sz); return;
            }
            if (k68_strcmp(fn, "ABS") == 0) { int v = k68_atoi(a1); k68_snprintf(out, out_sz, "%d", v < 0 ? -v : v); return; }
            if (k68_strcmp(fn, "D2X") == 0) { k68_snprintf(out, out_sz, "%X", (uint32_t)k68_atoi(a1)); return; }
            if (k68_strcmp(fn, "X2D") == 0) { k68_snprintf(out, out_sz, "%d", (int)k68_strtol(a1, NULL, 16)); return; }
            if (k68_strcmp(fn, "COPIES") == 0) {
                int n = k68_atoi(a2); out[0] = '\0';
                for (int i = 0; i < n && k68_strlen(out) + k68_strlen(a1) < out_sz - 1; i++) k68_strcat(out, a1);
                return;
            }
            if (k68_strcmp(fn, "POS") == 0) {
                char *f = k68_strstr(a2, a1);
                k68_snprintf(out, out_sz, "%d", f ? (int)(f - a2) + 1 : 0); return;
            }
            if (k68_strcmp(fn, "WORDS") == 0) {
                int wc = 0, in_w = 0;
                for (const char *p = a1; *p; p++) {
                    if (*p != ' ' && *p != '\t') { if (!in_w) { wc++; in_w = 1; } } else in_w = 0;
                }
                k68_snprintf(out, out_sz, "%d", wc); return;
            }
            if (k68_strcmp(fn, "ARG") == 0) { k68_strncpy(out, argstr ? argstr : "", out_sz); return; }
            if (k68_strcmp(fn, "SHOW") == 0) {
                out[0] = '\0';
                if (k68_stricmp(a1, "PORTS") == 0 || k68_stricmp(a1, "P") == 0) {
                    for (struct Node *n = g_sysbase->PortList.lh_Head; n && n->ln_Succ; n = n->ln_Succ) {
                        if (out[0]) k68_strcat(out, " ");
                        k68_strcat(out, n->ln_Name ? n->ln_Name : "");
                    }
                } else if (k68_stricmp(a1, "LIBS") == 0 || k68_stricmp(a1, "L") == 0) {
                    for (int i = 0; i < g_rx_lib_count; i++) {
                        if (out[0]) k68_strcat(out, " ");
                        k68_strcat(out, g_rx_libs[i]);
                    }
                }
                return;
            }
            if (k68_strcmp(fn, "ADDRESS") == 0) { k68_strncpy(out, g_rx_addr, out_sz); return; }
            if (k68_strcmp(fn, "GETCLIP") == 0) {
                out[0] = '\0';
                for (int i = 0; i < g_rx_clip_count; i++)
                    if (k68_stricmp(g_rx_clip_names[i], a1) == 0) { k68_strncpy(out, g_rx_clip[i], out_sz); break; }
                return;
            }
        }
    }

    /* Simple binary integer arithmetic (+ - * /) */
    for (int pass = 0; pass < 2; pass++) {
        for (int i = (int)len - 1; i > 0; i--) {
            char ch = buf[i];
            int match = (pass == 0) ? (ch == '+' || ch == '-') : (ch == '*' || ch == '/');
            if (match) {
                buf[i] = '\0';
                char l[128], r[128];
                rx_eval_expr(buf, argstr, l, sizeof(l));
                rx_eval_expr(buf + i + 1, argstr, r, sizeof(r));
                int lv = k68_atoi(l), rv = k68_atoi(r), res = 0;
                if (ch == '+') res = lv + rv;
                else if (ch == '-') res = lv - rv;
                else if (ch == '*') res = lv * rv;
                else if (ch == '/' && rv != 0) res = lv / rv;
                k68_snprintf(out, out_sz, "%d", res);
                return;
            }
        }
    }

    /* Numeric literal */
    if ((buf[0] >= '0' && buf[0] <= '9') || (buf[0] == '-' && buf[1] >= '0' && buf[1] <= '9')) {
        k68_strncpy(out, buf, out_sz); return;
    }

    /* Variable lookup */
    k68_strncpy(out, rx_get_var(buf), out_sz);
}

int arexx_send_to_port(const char *port_name, const char *cmd, char *reply_out, size_t rsz) {
    struct MsgPort *target = (struct MsgPort *)exec_find_name(&g_sysbase->PortList, port_name);
    if (!target) return -1;
    /* Genuine Exec Message allocation & PutMsg/GetMsg/ReplyMsg round-trip in Shared Exec Pool! */
    struct MsgPort *reply_mp = exec_create_port(NULL, 0);
    struct { struct Message msg; char cmd[128]; int rc; } *rm;
    rm = exec_alloc_mem(sizeof(*rm), MEMF_PUBLIC | MEMF_CLEAR);
    rm->msg.mn_ReplyPort = reply_mp;
    rm->msg.mn_Length = sizeof(*rm);
    k68_strncpy(rm->cmd, cmd, 127);
    exec_put_msg(target, &rm->msg);
    /* Dispatch locally if targeting COMMAND or REXX */
    struct Message *got = exec_get_msg(target);
    if (got) {
        if (k68_stricmp(port_name, "COMMAND") == 0) {
            rm->rc = dos_run_command_line(rm->cmd);
        } else if (k68_stricmp(port_name, "REXX") == 0) {
            rm->rc = arexx_exec_string(rm->cmd, "", reply_out, rsz);
        }
        exec_reply_msg(got);
    }
    exec_get_msg(reply_mp);
    int rc = rm->rc;
    exec_free_mem(rm, sizeof(*rm));
    exec_delete_port(reply_mp);
    return rc;
}

static int rx_exec_stmt(const char *raw_stmt, const char *argstr, char *result_out, size_t res_sz) {
    char stmt[256];
    k68_strncpy(stmt, raw_stmt, sizeof(stmt));
    trim_ws(stmt);
    if (!stmt[0] || (stmt[0] == '/' && stmt[1] == '*')) return 0;
    if (g_rx_trace) kcon_printf("  >>> %s\n", stmt);

    char val[200];
    if (k68_strnicmp(stmt, "SAY ", 4) == 0) {
        rx_eval_expr(stmt + 4, argstr, val, sizeof(val));
        kcon_printf("%s\n", val);
        return 0;
    }
    if (k68_strnicmp(stmt, "RETURN", 6) == 0 && (stmt[6] == '\0' || stmt[6] == ' ')) {
        if (stmt[6] == ' ') rx_eval_expr(stmt + 7, argstr, result_out, res_sz);
        return 999; /* stop script */
    }
    if (k68_strnicmp(stmt, "EXIT", 4) == 0 && (stmt[4] == '\0' || stmt[4] == ' ')) {
        if (stmt[4] == ' ') rx_eval_expr(stmt + 5, argstr, result_out, res_sz);
        return 999;
    }
    if (k68_strnicmp(stmt, "PARSE ARG ", 10) == 0) {
        rx_set_var(stmt + 10, argstr ? argstr : "");
        return 0;
    }
    if (k68_strnicmp(stmt, "ADDRESS ", 8) == 0) {
        char *sp = k68_strchr(stmt + 8, ' ');
        if (sp) {
            *sp = '\0';
            rx_eval_expr(sp + 1, argstr, val, sizeof(val));
            return arexx_send_to_port(stmt + 8, val, result_out, res_sz);
        }
        k68_strncpy(g_rx_addr, stmt + 8, 23);
        str_upper(g_rx_addr);
        return 0;
    }
    if (k68_strnicmp(stmt, "IF ", 3) == 0) {
        char *th = k68_strstr(stmt + 3, "THEN");
        if (!th) th = k68_strstr(stmt + 3, "then");
        if (th) {
            *th = '\0';
            char cond[128]; k68_strncpy(cond, stmt + 3, sizeof(cond));
            char *eq = k68_strchr(cond, '=');
            int truth = 0;
            if (eq) {
                *eq = '\0';
                char lv[64], rv[64];
                rx_eval_expr(cond, argstr, lv, sizeof(lv));
                rx_eval_expr(eq + 1, argstr, rv, sizeof(rv));
                truth = (k68_stricmp(lv, rv) == 0);
            } else {
                rx_eval_expr(cond, argstr, val, sizeof(val));
                truth = (k68_atoi(val) != 0);
            }
            if (truth) return rx_exec_stmt(th + 4, argstr, result_out, res_sz);
            return 0;
        }
    }
    /* Assignment: VAR = EXPR */
    char *eq = k68_strchr(stmt, '=');
    if (eq && eq[1] != '=' && stmt[0] != '\'' && stmt[0] != '"') {
        *eq = '\0';
        char vname[32]; k68_strncpy(vname, stmt, 31); trim_ws(vname);
        rx_eval_expr(eq + 1, argstr, val, sizeof(val));
        rx_set_var(vname, val);
        return 0;
    }
    /* Otherwise treat expression as host command sent to current ADDRESS port! */
    rx_eval_expr(stmt, argstr, val, sizeof(val));
    if (k68_stricmp(g_rx_addr, "COMMAND") == 0) return dos_run_command_line(val);
    return arexx_send_to_port(g_rx_addr, val, result_out, res_sz);
}

int arexx_exec_string(const char *script, const char *argstr, char *result_out, size_t res_sz) {
    if (result_out && res_sz) result_out[0] = '\0';
    if (!script) return -1;
    char line[256];
    const char *p = script;
    while (*p) {
        int len = 0;
        while (*p && *p != '\n' && *p != ';' && len < 254) line[len++] = *p++;
        line[len] = '\0';
        if (*p == '\n' || *p == ';') p++;
        int rc = rx_exec_stmt(line, argstr, result_out, res_sz);
        if (rc == 999) return 0;
        if (rc != 0) return rc;
    }
    return 0;
}

int arexx_exec_file(const char *path, const char *argstr, char *result_out, size_t res_sz) {
    char *buf = (char *)k68_malloc(16384);
    if (!buf) return -1;
    uint32_t sz = 0;
    if (vfs_read_all(path, buf, 16383, &sz) != 0) {
        char alt[256];
        k68_snprintf(alt, sizeof(alt), "REXX:%s.rexx", path);
        if (vfs_read_all(alt, buf, 16383, &sz) != 0) { k68_free(buf); return -1; }
    }
    buf[sz] = '\0';
    int rc = arexx_exec_string(buf, argstr, result_out, res_sz);
    k68_free(buf);
    return rc;
}

/* ARexx CLI tools (called from AmigaDOS C: dispatch) */
int rx_cli_rx(const char *args) {
    while (*args == ' ') args++;
    if (!*args) { kcon_puts("Usage: RX <script.rexx | \"statements\"> [args]\n"); return 5; }
    char res[128]; res[0] = '\0';
    /* Try inline if quoted or contains SAY */
    if (args[0] == '"' || args[0] == '\'' || k68_strnicmp(args, "SAY ", 4) == 0) {
        char clean[256]; k68_strncpy(clean, args, 255);
        size_t l = k68_strlen(clean);
        if (l >= 2 && (clean[0] == '"' || clean[0] == '\'') && clean[l-1] == clean[0]) {
            clean[l-1] = '\0';
            return arexx_exec_string(clean + 1, "", res, sizeof(res));
        }
        return arexx_exec_string(clean, "", res, sizeof(res));
    }
    char path[128], rest[128]; rest[0] = '\0';
    const char *sp = k68_strchr(args, ' ');
    if (sp) {
        size_t pl = (size_t)(sp - args); if (pl > 127) pl = 127;
        k68_memcpy(path, args, pl); path[pl] = '\0';
        k68_strncpy(rest, sp + 1, 127);
    } else k68_strncpy(path, args, 127);
    return arexx_exec_file(path, rest, res, sizeof(res));
}
int rx_cli_rxlib(const char *args) {
    (void)args;
    kcon_puts("Resident ARexx Function Libraries:\n");
    for (int i = 0; i < g_rx_lib_count; i++) kcon_printf("  %s\n", g_rx_libs[i]);
    return 0;
}
int rx_cli_rxset(const char *args) {
    char name[32]; const char *sp = k68_strchr(args, ' ');
    if (!sp) {
        for (int i = 0; i < g_rx_clip_count; i++) kcon_printf("%s=%s\n", g_rx_clip_names[i], g_rx_clip[i]);
        return 0;
    }
    size_t nl = (size_t)(sp - args); if (nl > 31) nl = 31;
    k68_memcpy(name, args, nl); name[nl] = '\0';
    if (g_rx_clip_count < RX_MAX_VARS) {
        k68_strncpy(g_rx_clip_names[g_rx_clip_count], name, 31);
        k68_strncpy(g_rx_clip[g_rx_clip_count], sp + 1, 63);
        g_rx_clip_count++;
    }
    return 0;
}
int rx_cli_trace(int on) { g_rx_trace = on; kcon_printf("ARexx global trace %s\n", on ? "ON" : "OFF"); return 0; }
int rx_cli_waitforport(const char *name) {
    return exec_find_name(&g_sysbase->PortList, name) ? 0 : 5;
}
