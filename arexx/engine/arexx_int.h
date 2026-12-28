#ifndef AMIGAOS68K_AREXX_INT_H
#define AMIGAOS68K_AREXX_INT_H

#include "k68_kernel.h"
#include "rexx/storage.h"

#define RX_MAX_CLAUSES  512
#define RX_MAX_LABELS   64
#define RX_MAX_FRAMES   16
#define RX_MAX_VARS     128
#define RX_MAX_DO_STK   16
#define RX_MAX_SEL_STK  12
#define RX_MAX_QUEUE    32
#define RX_MAX_FILES    16
#define RX_MAX_CLIPS    32
#define RX_MAX_LIBS     16
#define RX_MAX_USER_PORTS 8
#define RX_VAL_SZ       256

typedef struct {
    char name[48];
    char val[RX_VAL_SZ];
    int  is_stem_def;
} rx_var_t;

typedef struct {
    rx_var_t vars[RX_MAX_VARS];
    int      nvars;
    int      ret_pc;
    int      is_func;
    int      is_proc;
    int      saved_do_sp;
    int      saved_sel_sp;
    int      saved_sig_pc;
    char     expose_list[192];
    int      parent_frame;
    char     arg_strs[8][128];
    int      nargs;
} rx_frame_t;

typedef struct {
    int    start_pc;
    int    end_pc;
    int    kind;     /* 0=simple, 1=forever, 2=count, 3=controlled, 4=while/until */
    char   ctrl_var[32];
    double end_val;
    int    has_end;
    double by_val;
    int    has_for;
    long   for_left;
    long   count_left;
    char   cond_kind; /* 0=none, 'W'=while, 'U'=until */
    char   cond_expr[128];
} rx_do_t;

typedef struct {
    int start_pc;
    int matched;
    int depth;
} rx_sel_t;

typedef struct {
    char text[256];
    int  lineno;
} rx_clause_t;

typedef struct {
    char name[32];
    int  pc;
} rx_label_t;

typedef struct rx_ctx {
    rx_clause_t  clauses[RX_MAX_CLAUSES];
    int          nclauses;
    rx_label_t   labels[RX_MAX_LABELS];
    int          nlabels;
    char        *src_lines[256];
    int          nsrc_lines;
    char        *src_copy;

    rx_frame_t  *frames[RX_MAX_FRAMES];
    int          fp;
    rx_do_t      do_stk[RX_MAX_DO_STK];
    int          do_sp;
    rx_sel_t     sel_stk[RX_MAX_SEL_STK];
    int          sel_sp;

    int          pc;
    int          stopped;
    int          stop_rc;
    int          has_ret_val;
    char         ret_val[RX_VAL_SZ];

    int          digits;
    int          opt_results;
    int          opt_failat;
    int          trace_on;
    char         address[24];
    char         prev_address[24];
    int          sig_err_pc;
    int          sig_novalue_pc;
    int          sig_halt_pc;
    int          sig_syn_pc;
    char         file_path[128];
    int          step_budget;
    uint32_t     elapsed_t0_ms;
} rx_ctx_t;

/* Shared ClipList / LibList / Queue / Files / Trace state (in rexxsyslib.c) */
extern int  g_rx_global_trace;
extern int  g_rx_halt;
extern int  g_rx_trace_con;
extern char g_rx_libs[RX_MAX_LIBS][32];
extern int  g_rx_lib_count;

void rx_str_upper(char *s);
void rx_trim(char *s);
int  rx_is_num(const char *s, double *out);
void rx_fmt_num(double v, int digits, char *out, size_t osz);
int  rx_truth(const char *s);

/* Variables & Stems (arexx.c) */
int         rx_var_exists(rx_ctx_t *ctx, const char *raw_name);
const char *rx_get_var(rx_ctx_t *ctx, const char *raw_name, char *tmp, size_t tsz);
void        rx_set_var(rx_ctx_t *ctx, const char *raw_name, const char *val);
void        rx_drop_var(rx_ctx_t *ctx, const char *raw_name);
void        rx_eval_expr(rx_ctx_t *ctx, const char *expr, char *out, size_t osz);
int         rx_exec_string_in_ctx(rx_ctx_t *ctx, const char *code, char *out, size_t osz);
int         rx_call_user_func(rx_ctx_t *ctx, const char *name, int argc, char **argv, char *out, size_t osz);
int         rx_call_external_rexx(rx_ctx_t *ctx, const char *name, int argc, char **argv, char *out, size_t osz);
int         rx_eval_math_standalone(const char *expr, char *out, size_t osz);

/* BIFs & external ARexx libraries (arexx_bifs.c) */
int  rx_call_bif(rx_ctx_t *ctx, const char *fn, int argc, char **argv, char *out, size_t osz);
void rx_queue_push(const char *s);
void rx_queue_append(const char *s);
int  rx_queue_pull(char *out, size_t osz);
int  rx_queue_count(void);
void rx_files_reset(void);

/* ClipList / LibList / Host-Port IPC (rexxsyslib.c + arexx_ports.c) */
int         rx_clip_get(const char *name, char *out, size_t osz);
int         rx_clip_set(const char *name, const char *val);
int         rx_clip_del(const char *name);
void        rx_clip_list(char *out, size_t osz);
int         rx_lib_add(const char *name);
int         rx_lib_rem(const char *name);
int         rx_lib_exists(const char *name);
int         rx_lib_call_external(const char *fn, int argc, char **argv, char *out, size_t osz);
void        rx_lib_list(char *out, size_t osz);
int         arexx_send_to_port_ex(const char *port_name, const char *cmd, int want_res, char *res_out, size_t rsz);
void        arexx_register_system_ports(void);
void        rxs_split_cmd_pub(const char *line, char *verb, size_t vsz, const char **rest);

struct MsgPort *exec_find_port(const char *name);
struct MsgPort *exec_create_msgport(void);
struct MsgPort *exec_create_sys_port(const char *name, BYTE pri);
void            exec_delete_msgport(struct MsgPort *mp);

#endif /* AMIGAOS68K_AREXX_INT_H */
