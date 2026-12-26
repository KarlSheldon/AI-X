#ifndef AMIGAOS68K_AMIGA_LVO_H
#define AMIGAOS68K_AMIGA_LVO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Generic MC68060 AmigaOS library LVO invocation trampoline.
 * regs14 layout: [0..7] = D0..D7, [8..13] = A0..A5; A6 = base. */
unsigned long __amiga_lvo_call(void *base, long neg_lvo, const unsigned long *regs14);

typedef struct amiga_dt_info {
    uint32_t group_id;
    uint32_t w;
    uint32_t h;
    uint32_t frames;
    uint32_t pcm_rate;
    uint32_t pcm_len;
    uint32_t arc_count;
    char     base_name[36];
} amiga_dt_info_t;

#define AMIGA_WB_EV_NONE       0U
#define AMIGA_WB_EV_CLOSE      1U
#define AMIGA_WB_EV_MOUSE_DOWN 2U
#define AMIGA_WB_EV_MOUSE_UP   3U
#define AMIGA_WB_EV_MOUSE_MOVE 4U
#define AMIGA_WB_EV_KEY        5U
#define AMIGA_WB_EV_RAWKEY     6U
#define AMIGA_WB_EV_RESIZE     7U

typedef struct amiga_wb_event {
    uint32_t type;
    int32_t  x;
    int32_t  y;
    uint32_t code;
    uint32_t qual;
    uint32_t w;
    uint32_t h;
} amiga_wb_event_t;

#ifdef __AMIGAOS68K_POSIX__
void *amiga_sysbase(void);
void *amiga_open_library(const char *name, unsigned long version);
void  amiga_close_library(void *lib_base);
int   amiga_mount_container(const char *image_path, const char *dev_hint, char out_dev[32]);
int   amiga_unmount_container(const char *dev_or_path);
int   amiga_dt_probe(const char *path, amiga_dt_info_t *out_info);
#define AMIGA_WB_WIN_BORDERLESS 0x0001UL
#define AMIGA_WB_WIN_POS        0x0002UL

typedef struct amiga_cpu_info {
    uint32_t profile;
    uint32_t fpu_mode;
    uint32_t mmu_flags;
    uint32_t compat_flags;
    uint32_t cacr;
    uint32_t cycles_lo;
    uint32_t cycles_hi;
    uint32_t insns_lo;
    uint32_t insns_hi;
} amiga_cpu_info_t;

int   amiga_wb_win_open(const char *title, unsigned long w, unsigned long h, unsigned long flags);
int   amiga_wb_win_open_at(const char *title, long x, long y, unsigned long w, unsigned long h, unsigned long flags);
int   amiga_wb_win_blit(int handle, const uint32_t *argb, unsigned long w, unsigned long h);
int   amiga_wb_win_poll_event(int handle, amiga_wb_event_t *out_ev, unsigned long wait_ms);
int   amiga_wb_win_set_title(int handle, const char *title);
int   amiga_wb_win_close(int handle);
int   amiga_wb_open_file(const char *path);
int   amiga_wb_open_drawer(const char *path);
int   amiga_downloads_get_dir(char *out_buf, unsigned long cap, int posix_mode);
int   amiga_downloads_set_dir(const char *new_path, int move_existing);
typedef struct amiga_mem_info {
    uint32_t exec_free_bytes;
    uint32_t exec_fast_bytes;
    uint32_t hmem_total_mib;
    uint32_t hmem_free_mib;
    uint32_t hmem_bank_count;
    uint32_t rad_count;
    char     rad_path[32];
} amiga_mem_info_t;

int   amiga_dt_decode_argb(const char *path, amiga_dt_info_t *out_info, uint32_t *out_argb, unsigned long max_bytes);
int   amiga_mem_query(amiga_mem_info_t *out);
int   amiga_cpu_query(amiga_cpu_info_t *out);
int   amiga_audio_ctl(int subop, void *buf, unsigned long len, unsigned long rate);
int   amiga_net_ctl(int subop, void *arg1, void *arg2);
int   amiga_printer_ctl(int subop, void *out_buf);
int   amiga_scanner_ctl(int subop, void *out_buf);
int   amiga_usb_enum(void *out_buf, unsigned long max_devs);
int   amiga_dt_decode_text(const char *path, amiga_dt_info_t *out_info, char *out_text, unsigned long max_bytes);
int   amiga_wb_print_window(int handle, const char *job_title, unsigned long y_off, unsigned long crop_h);
int   amiga_wb_print_file(const char *path);

/* Hybrid POSIX <-> ARexx bridge (SYS_AMIGA_LVO ops 27..30) */
int   amiga_rexx_send(const char *port_name, const char *cmd, char *res_out, unsigned long res_cap);
int   amiga_rexx_exec(const char *script_or_path, int is_file, const char *argstr, char *res_out, unsigned long res_cap);
int   amiga_rexx_port_open(const char *base_name, char *out_port_name, unsigned long cap);
int   amiga_rexx_port_close(int handle);
int   amiga_rexx_port_poll(int handle, char *cmd_out, unsigned long cmd_cap);
int   amiga_rexx_port_reply(int handle, int msg_id, int rc, const char *result_str);
#endif

#ifdef __cplusplus
}
#endif

#endif /* AMIGAOS68K_AMIGA_LVO_H */
