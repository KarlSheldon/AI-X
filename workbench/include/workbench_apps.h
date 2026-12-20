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
void wb_desktop_apply_prefs(void);
void wb_desktop_set_status(const char *msg);
void wb_shell_open(void);
void wb_shell_putc(char c);
void wb_shell_clear(void);
void wb_desktop_set_show_pc_vols(BOOL show);
BOOL wb_desktop_get_show_pc_vols(void);
void wb_desktop_run_command(const char *cmd);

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
void wb_app_prepcard(void);
void wb_app_lacer(void);

/* Commodities (SYS:Tools/Commodities/) */
void wb_commodities_register_defaults(void);
void wb_app_exchange(void);
void wb_app_blanker_prefs(void);
void wb_app_fkey_prefs(void);
void wb_app_crossdos_prefs(void);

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
void wb_app_prefs_overscan(void);
void wb_app_prefs_sound(void);
void wb_app_prefs_serial(void);

/* Global active Workbench font/theme config */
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
} wb_prefs_state_t;

extern wb_prefs_state_t g_wb_prefs;
void wb_launch_named_app(const char *app_name, const char *arg);

#endif
