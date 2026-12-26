#ifndef WORKBENCH_APPS_H
#define WORKBENCH_APPS_H
#include "exec/types.h"

/* Workbench Desktop */
int  wb_desktop_run(void);
void wb_desktop_request_quit(void);
BOOL wb_desktop_is_running(void);
void wb_desktop_open_drawer(const char *path);
void wb_desktop_open_file(const char *path);
void wb_desktop_redraw_all(void);
void wb_desktop_refresh_volumes(void);
void wb_desktop_apply_prefs(void);
void wb_desktop_set_status(const char *msg);
void wb_shell_open(void);
void wb_shell_putc(char c);
void wb_shell_clear(void);
void wb_desktop_set_show_pc_vols(BOOL show);
BOOL wb_desktop_get_show_pc_vols(void);
void wb_desktop_run_command(const char *cmd);
void wb_reconfigure_screen(ULONG mode_id, ULONG w, ULONG h, UBYTE depth, ULONG flags, WORD ox, WORD oy);

/* Utilities & System apps (SYS:Utilities/, SYS:System/) */
void wb_app_multiview(const char *path);
void wb_app_clock(void);
void wb_app_more(const char *path);
void wb_app_say(const char *text);
void wb_app_amigaguide(const char *path);
void wb_app_format(void);
void wb_app_hdtoolbox(void);
void wb_app_fixfonts(void);
void wb_app_intellifont(void);
void wb_app_diskcopy(void);
void wb_app_find(void);
void wb_app_help(const char *topic);
void wb_app_nofastmem(void);
void wb_app_unarc(const char *path);
void wb_app_installer(const char *script);
void wb_app_diskdoctor(const char *vol);
void wb_app_fastmemfirst(void);

/* Tools (SYS:Tools/) */
void wb_app_calculator(void);
void wb_app_iconedit(const char *path);
void wb_app_textedit(const char *path);
void wb_app_showconfig(void);
void wb_app_keyshow(void);
void wb_app_fontviewer(void);
void wb_app_printfiles(const char *path);
void wb_app_cmd(void);
void wb_app_graphicdump(void);
void wb_app_initprinter(void);
void wb_app_print_preview(const char *pdf_path, const char *src_path, const ULONG *src_argb, ULONG src_w, ULONG src_h);
void wb_app_print_requester(const char *src_path, const ULONG *src_argb, ULONG src_w, ULONG src_h,
                            const char *job_title, const void *prefs_override,
                            BOOL is_testpage, BOOL already_printed);
void wb_app_scanner(void);
void wb_app_scanner_ex(int mode_override, int cx, int cy, int cw, int ch, int sw, int sh, BOOL open_copy_req);
void wb_app_prepcard(void);
void wb_app_lacer(void);
void wb_app_colors(void);
void wb_app_hdbackup(void);
void wb_app_diskimage(void);

/* Commodities (SYS:Tools/Commodities/) */
void wb_commodities_register_defaults(void);
void wb_commodities_ext_register(void);
BOOL wb_cx_is_active(const char *name);
BOOL wb_blanker_should_blank(ULONG idle_ms);
void wb_cx_set_broker_opts(const char *name, LONG pri, const char *popkey);
void wb_app_exchange(void);
void wb_app_blanker_prefs(void);
void wb_app_fkey_prefs(void);
void wb_app_crossdos_prefs(void);
void wb_app_deficons_prefs(void);
void wb_app_ihelp(void);
void wb_app_clicktofront_prefs(void);
void wb_app_autopoint_prefs(void);
void wb_titleclock_format(char *buf, int cap);
void wb_app_edgesnap_prefs(void);
void wb_app_winswitcher(void);
void wb_app_cliphistory(void);
void wb_app_toolsmenu(void);
void wb_app_titleclock_prefs(void);
void wb_app_mouseaccel_prefs(void);

/* Prefs (SYS:Prefs/) */
void wb_prefs_apply_all(void);
void wb_app_prefs_font(void);
void wb_app_prefs_palette(void);
void wb_app_prefs_screenmode(void);
void wb_app_prefs_wbpattern(void);
void wb_app_prefs_pointer(void);
void wb_app_prefs_time(void);
void wb_app_prefs_input(void);
void wb_app_prefs_locale(void);
void wb_app_prefs_icontrol(void);
void wb_app_prefs_printer(void);
void wb_app_prefs_printer_gfx(void);
void wb_app_prefs_printer_ps(void);
void wb_app_prefs_overscan(void);
void wb_app_prefs_sound(void);
void wb_app_prefs_serial(void);
void wb_app_prefs_asl(void);
void wb_app_prefs_workbench(void);
void wb_app_prefs_reaction(void);
void wb_app_prefs_ahi(void);
void wb_app_prefs_midi(void);
void wb_app_prefs_scanner(void);
void wb_app_prefs_downloads(void);
void wb_app_prefs_gdrive(void);
void wb_app_prefs_picasso96mode(void);
void wb_app_prefs_mui(void);
void wb_app_mui_psi(void);
void wb_app_prefs_memory(void);
void wb_app_amigaweb(const char *url);
void wb_app_bp7ide(const char *file);
void wb_app_amigawebirc(const char *arg);
void wb_app_amitelnet(const char *arg);
void wb_app_amigaftp60(const char *arg);
void wb_app_amijs(const char *arg);
void wb_app_amiwork(const char *arg);
void wb_app_amigamarkdown(const char *file);
void wb_app_amigajson(const char *file);
void wb_app_amigapdf(const char *file);

typedef struct wb_downloads_prefs {
    char dir_amiga[160];
    BOOL move_existing;
    BOOL auto_create;
    BOOL open_on_complete;
} wb_downloads_prefs_t;

extern wb_downloads_prefs_t g_downloads_prefs;
void wb_downloads_prefs_load(void);
int  wb_downloads_prefs_save(BOOL permanent);
const char *wb_downloads_get_dir(void);
void wb_downloads_get_posix_dir(char *out, size_t cap);
int  wb_downloads_relocate(const char *new_path, BOOL move_existing);

/* Global active Workbench font/theme/display config */
typedef struct wb_prefs_state {
    char  icon_font_name[64];
    UWORD icon_font_size;
    UBYTE icon_font_style;
    char  sys_font_name[64];
    UWORD sys_font_size;
    char  scr_font_name[64];
    UWORD scr_font_size;
    int   palette_preset; /* 0=OS3.1, 1=MagicWB, 2=OS3.2, 3=OS1.3 */
    ULONG palette[8];
    int   wb_pattern;     /* 0=solid, 1=grid, 2=dither, 3=linen, 4=stripes */
    ULONG wb_pat_c0, wb_pat_c1;
    int   win_pattern;
    int   pointer_preset; /* 0=OS3.1, 1=OS3.2, 2=Classic1.3 */
    int   mouse_speed;
    int   dblclick_ms;
    BOOL  opaque_drag;
    BOOL  show_clock_in_bar;
    char  locale_name[32];
    ULONG mode_id;
    ULONG scr_w, scr_h;
    UBYTE scr_depth;
    ULONG scr_flags;
    WORD  oscan_x, oscan_y;
    ULONG border_color;
    BOOL  backdrop;
    int   beep_freq_hz;
    int   beep_ms;
    int   serial_baud;
    int   reaction_style;
    BOOL  title_gradient;
    int   asl_sort;
    BOOL  asl_drawers_first;
    BOOL  asl_show_hidden;
    int   ps_dpi;
    int   ps_paper;
    int   ps_scale;
    int   ps_margin;
} wb_prefs_state_t;

extern wb_prefs_state_t g_wb_prefs;
void wb_launch_named_app(const char *app_name, const char *arg);

#endif
