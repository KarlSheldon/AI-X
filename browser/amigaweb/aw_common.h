#ifndef AMIGAWEB_COMMON_H
#define AMIGAWEB_COMMON_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#define AW_MAX_TABS        8
#define AW_MAX_HISTORY    16
#define AW_MAX_URL       512
#define AW_MAX_TITLE     128
#define AW_MAX_CONSOLE    64
#define AW_MAX_NETLOG     48
#define AW_MAX_DOWNLOADS  16
#define AW_MAX_BOOKMARKS   8
#define AW_MAX_BOXES     512
#define AW_MAX_LINKS     128
#define AW_MAX_IMAGES     32
#define AW_MAX_SCRIPTS    24
#define AW_MAX_STYLES     16
#define AW_MAX_RULES     256
#define AW_MAX_DOM_NODES 512

#define AW_DEFAULT_W     900
#define AW_DEFAULT_H     600
#define AW_TABBAR_H       30
#define AW_NAVBAR_H       38
#define AW_CHROME_TOP     (AW_TABBAR_H + AW_NAVBAR_H)
#define AW_SHELF_H        34
#define AW_DEVTOOLS_H    170

typedef struct aw_color {
    uint8_t r, g, b, a;
} aw_color_t;

static inline uint32_t aw_argb(uint8_t a, uint8_t r, uint8_t g, uint8_t b) {
    return ((uint32_t)a << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

typedef struct aw_net_resp {
    long     status;
    char     http_ver[16];
    char     content_type[96];
    char     content_enc[32];
    char     final_url[AW_MAX_URL];
    char     err[160];
    uint8_t *body;
    size_t   body_len;
    uint32_t elapsed_ms;
    bool     is_tls;
} aw_net_resp_t;

typedef struct aw_console_entry {
    char level; /* 'I'=log, 'W'=warn, 'E'=error, 'L'=lua, 'M'=wasm */
    char text[224];
} aw_console_entry_t;

typedef struct aw_netlog_entry {
    char method[8];
    char url[160];
    long status;
    char proto[12];
    char enc[16];
    size_t bytes;
    uint32_t ms;
} aw_netlog_entry_t;

typedef struct aw_download_entry {
    char filename[96];
    char full_path[256];
    size_t bytes;
    bool ok;
    char status[48];
} aw_download_entry_t;

typedef struct aw_css_style {
    bool has_bg;      uint32_t bg;
    bool has_fg;      uint32_t fg;
    bool has_border;  uint32_t border_color; int border_w;
    int  font_size;   /* px, 0 = inherit */
    bool bold;
    bool italic;
    int  margin_top, margin_bottom, margin_left, margin_right;
    int  pad_top, pad_bottom, pad_left, pad_right;
    bool display_none;
    bool is_block;
} aw_css_style_t;

typedef struct aw_css_rule {
    char selector[80];
    aw_css_style_t st;
} aw_css_rule_t;

typedef struct aw_dom_node {
    int  id_num;
    int  parent;
    int  first_child;
    int  next_sibling;
    bool is_text;
    char tag[24];
    char id_attr[48];
    char class_attr[96];
    char href[256];
    char src[256];
    char style_attr[256];
    char script_type[48];
    char *text;
    size_t text_len;
    aw_css_style_t comp;
} aw_dom_node_t;

typedef struct aw_layout_box {
    int x, y, w, h;
    int node_idx;
    bool has_bg;      uint32_t bg;
    bool has_border;  uint32_t border_color; int border_w;
    uint32_t fg;
    int font_size;
    bool bold;
    bool is_link;
    bool is_image;
    int img_idx;
    char text[512];
    char href[256];
} aw_layout_box_t;

typedef struct aw_img_cache {
    char url[256];
    uint32_t *argb;
    int w, h;
} aw_img_cache_t;

typedef struct aw_tab {
    bool used;
    char url[AW_MAX_URL];
    char title[AW_MAX_TITLE];
    char history[AW_MAX_HISTORY][AW_MAX_URL];
    int  hist_len;
    int  hist_pos;
    int  scroll_y;
    int  content_h;
    bool is_tls;
    long last_status;
    char http_ver[16];
    char status_msg[128];

    char *raw_html;
    size_t raw_len;

    aw_dom_node_t  nodes[AW_MAX_DOM_NODES];
    int            node_count;
    aw_css_rule_t  rules[AW_MAX_RULES];
    int            rule_count;
    aw_layout_box_t boxes[AW_MAX_BOXES];
    int            box_count;
    aw_img_cache_t images[AW_MAX_IMAGES];
    int            image_count;
} aw_tab_t;

typedef struct aw_app {
    int win_w, win_h;
    int wb_win;
    uint32_t *fb;

    aw_tab_t tabs[AW_MAX_TABS];
    int tab_count;
    int active_tab;

    bool url_focused;
    char url_edit[AW_MAX_URL];
    bool show_devtools;
    int  devtools_tab; /* 0 = Console, 1 = Network */
    bool show_bookmarks;
    bool insecure_tls;
    bool headless;
    bool running;
    bool dirty;
    char ready_marker[96];
    int  hold_ms;

    aw_console_entry_t console[AW_MAX_CONSOLE];
    int console_count;
    aw_netlog_entry_t  netlog[AW_MAX_NETLOG];
    int netlog_count;
    aw_download_entry_t downloads[AW_MAX_DOWNLOADS];
    int download_count;

    char bookmarks[AW_MAX_BOOKMARKS][2][160];
    int  bookmark_count;
    char downloads_dir_amiga[160];
    char downloads_dir_posix[192];
} aw_app_t;

/* Logging helpers (aw_main.c) */
void aw_log_console(aw_app_t *app, char level, const char *msg);
void aw_log_net(aw_app_t *app, const char *method, const char *url,
                long status, const char *proto, const char *enc, size_t bytes, uint32_t ms);
void aw_refresh_downloads_dir(aw_app_t *app);
void aw_resolve_url(const char *base, const char *rel, char *out, size_t cap);

/* Network (aw_net.c) */
int  aw_net_init(void);
void aw_net_shutdown(void);
int  aw_net_fetch(aw_app_t *app, const char *url, const char *method,
                  const char *body_in, size_t body_in_len, aw_net_resp_t *out);
void aw_net_resp_free(aw_net_resp_t *r);
int  aw_net_download(aw_app_t *app, const char *url, char *saved_path, size_t cap, size_t *out_bytes);
int  aw_net_ws_roundtrip(aw_app_t *app, const char *ws_url, const char *msg, char *reply, size_t cap);

/* DOM / CSS / Layout (aw_dom_css.c) */
void aw_tab_clear_doc(aw_tab_t *tab);
int  aw_dom_parse_html(aw_app_t *app, aw_tab_t *tab, const char *html, size_t len);
int  aw_dom_find_by_id(aw_tab_t *tab, const char *id);
int  aw_dom_find_selector(aw_tab_t *tab, const char *sel);
void aw_dom_set_text(aw_tab_t *tab, int node_idx, const char *text);
void aw_dom_get_text(aw_tab_t *tab, int node_idx, char *out, size_t cap);
void aw_dom_dump(aw_tab_t *tab);
void aw_css_parse_sheet(aw_tab_t *tab, const char *css, size_t len);
void aw_layout_tab(aw_app_t *app, aw_tab_t *tab, int view_w);

/* Scripting: QuickJS-NG + Wasm3 + Lua 5.4 (aw_script.c) */
void aw_run_page_scripts(aw_app_t *app, aw_tab_t *tab);

/* Rendering: FreeType 2 + libpng + libjpeg + libwebp + NanoSVG + DataType fallback (aw_render.c) */
int  aw_render_init(void);
void aw_render_shutdown(void);
int  aw_decode_image_bytes(const uint8_t *data, size_t len, const char *hint,
                           uint32_t **out_argb, int *out_w, int *out_h);
int  aw_decode_svg_bytes(const char *svg_text, uint32_t **out_argb, int *out_w, int *out_h);
void aw_render_frame(aw_app_t *app);
const char *aw_hit_test_link(aw_tab_t *tab, int vx, int vy);

/* Tab management (aw_main.c) */
int  aw_tab_new(aw_app_t *app, const char *url);
void aw_tab_close(aw_app_t *app, int idx);
int  aw_navigate(aw_app_t *app, aw_tab_t *tab, const char *url, bool push_hist);

#endif /* AMIGAWEB_COMMON_H */
