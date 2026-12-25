#ifndef AMIGAWEB_COMMON_H
#define AMIGAWEB_COMMON_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#define AW_MAX_TABS          8
#define AW_MAX_HISTORY      16
#define AW_MAX_URL         512
#define AW_MAX_TITLE       128
#define AW_MAX_CONSOLE      64
#define AW_MAX_NETLOG       48
#define AW_MAX_DOWNLOADS    16
#define AW_MAX_BOOKMARKS    16
#define AW_MAX_BOXES_HIGH 8192
#define AW_MAX_BOXES_DEF  4096
#define AW_MAX_BOXES_LOW  1024
#define AW_MAX_LINKS       512
#define AW_MAX_RULES_HIGH 2048
#define AW_MAX_RULES_DEF  1024
#define AW_MAX_RULES_LOW   512
#define AW_MAX_NODES_HIGH 8192
#define AW_MAX_NODES_DEF  4096
#define AW_MAX_NODES_LOW  1024
#define AW_MAX_FORM_FIELDS  32
#define AW_IMG_CACHE_SLOTS  48
#define AW_IMG_CACHE_HIGH  (16U * 1024U * 1024U)
#define AW_IMG_CACHE_DEF   (6U * 1024U * 1024U)
#define AW_IMG_CACHE_LOW   (1U * 1024U * 1024U)
#define AW_IMG_MAX_W       860
#define AW_IMG_MAX_H       600

#define AW_HTTP_CACHE_SLOTS     32
#define AW_HTTP_CACHE_HIGH     (8U * 1024U * 1024U)
#define AW_HTTP_CACHE_DEF      (3U * 1024U * 1024U)
#define AW_HTTP_CACHE_LOW      (512U * 1024U)
#define AW_HTTP_CACHE_MAX_ITEM (1024U * 1024U)
#define AW_HTTP_CACHE_ITEM_DEF (512U * 1024U)
#define AW_HTTP_CACHE_ITEM_LOW (128U * 1024U)
#define AW_HTTP_CACHE_TTL_SEC   300U

#define AW_JS_ENGINE_QJS    0
#define AW_JS_ENGINE_MUJS   1
#define AW_JS_ENGINE_OFF    2

#define AW_DEFAULT_W       900
#define AW_DEFAULT_H       600
#define AW_MENUBAR_H        24
#define AW_TABBAR_H         30
#define AW_NAVBAR_H         40
#define AW_CHROME_TOP       (AW_MENUBAR_H + AW_TABBAR_H + AW_NAVBAR_H) /* 94 */
#define AW_STATUS_H         22
#define AW_SHELF_H          34
#define AW_DEVTOOLS_H      170

#define AW_SEARCH_GOOGLE     0
#define AW_SEARCH_DUCKDUCKGO 1
#define AW_SEARCH_AMINET     2
#define AW_SEARCH_WIKIPEDIA  3
#define AW_SEARCH_COUNT      4

#define AW_MENU_COUNT        6
#define AW_MENU_W_DROP     232
#define AW_MENU_ROW_H       24
static const int AW_MENU_X[AW_MENU_COUNT] = { 8, 56, 104, 158, 250, 306 };
static const int AW_MENU_W[AW_MENU_COUNT] = { 44, 44, 50, 88, 52, 48 };

#define AW_TB_BTN_Y         (AW_MENUBAR_H + AW_TABBAR_H + 6)
#define AW_TB_BTN_S         28
#define AW_NAV_BTN_X(i)     (8 + (i) * 32)
#define AW_OMNI_X           140
#define AW_OMNI_W(win_w)    (((win_w) - 140 - 178) < 160 ? 160 : ((win_w) - 140 - 178))
#define AW_OMNI_PROTO_W     48
#define AW_OMNI_ENG_OFF     56
#define AW_OMNI_ENG_W       34
#define AW_OMNI_STAR_W      24
#define AW_ACT_BTN_X(w, i)  ((w) - 170 + (i) * 33)

#define AW_FAV_PANEL_W      330
#define AW_FAV_PANEL_MAX_H  360
#define AW_FAV_ROW_H        26
#define AW_DL_PANEL_W       390
#define AW_DL_PANEL_MAX_H   360
#define AW_DL_ROW_H         28

#define AW_STR(p) ((p) ? (p) : "")

/* Slab arena for compact O(slabs) document/layout string ownership */
typedef struct aw_arena_slab {
    struct aw_arena_slab *next;
    size_t used;
    size_t cap;
    uint8_t data[];
} aw_arena_slab_t;

typedef struct aw_arena {
    aw_arena_slab_t *head;
    size_t total_bytes;
} aw_arena_t;

void *aw_arena_alloc(aw_arena_t *a, size_t n);
char *aw_arena_strdup_n(aw_arena_t *a, const char *s, size_t len);
char *aw_arena_strdup(aw_arena_t *a, const char *s);
void  aw_arena_free(aw_arena_t *a);

static inline uint32_t aw_argb(uint8_t a, uint8_t r, uint8_t g, uint8_t b) {
    return ((uint32_t)a << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

typedef struct aw_net_resp {
    long     status;
    char     http_ver[16];
    char     content_type[96];
    char     content_enc[32];
    char     final_url[AW_MAX_URL];
    char     err[256];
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

/* Compact CSS style */
#define AW_CSS_HAS_BG       (1U << 0)
#define AW_CSS_HAS_FG       (1U << 1)
#define AW_CSS_HAS_BORDER   (1U << 2)
#define AW_CSS_BOLD         (1U << 3)
#define AW_CSS_ITALIC       (1U << 4)
#define AW_CSS_DISPLAY_NONE (1U << 5)
#define AW_CSS_IS_BLOCK     (1U << 6)
#define AW_CSS_MONO         (1U << 7)
#define AW_CSS_ALIGN_CENTER (1U << 8)
#define AW_CSS_ALIGN_RIGHT  (1U << 9)

typedef struct aw_css_style {
    uint32_t bg;
    uint32_t fg;
    uint32_t border_color;
    uint16_t flags;
    int16_t  border_w;
    int16_t  font_size;
    int16_t  margin_top, margin_bottom, margin_left, margin_right;
    int16_t  pad_top, pad_bottom, pad_left, pad_right;
} aw_css_style_t;

/* Selector kind tags for fast hash-based matching */
#define AW_SEL_TAG   0
#define AW_SEL_ID    1
#define AW_SEL_CLASS 2

/* Compact CSS rule with precomputed selector hash */
typedef struct aw_css_rule {
    const char    *selector; /* doc_arena */
    uint32_t       sel_hash;
    uint8_t        sel_kind;
    uint8_t        pad[3];
    aw_css_style_t st;
} aw_css_rule_t;

/* Compact DOM node with precomputed tag/id hashes and HTML form/table attrs */
typedef struct aw_dom_node {
    int16_t  id_num;
    int16_t  parent;
    int16_t  first_child;
    int16_t  next_sibling;
    uint8_t  is_text;
    uint8_t  colspan;
    uint16_t pad;
    uint32_t text_len;
    uint32_t tag_hash;
    uint32_t id_hash;
    const char *tag;         /* doc_arena */
    const char *id_attr;     /* doc_arena, nullable */
    const char *class_attr;  /* doc_arena, nullable */
    const char *href;        /* doc_arena, nullable */
    const char *src;         /* doc_arena, nullable */
    const char *alt;         /* doc_arena, nullable */
    const char *style_attr;  /* doc_arena, nullable */
    const char *script_type; /* doc_arena, nullable */
    const char *bgcolor;     /* doc_arena, nullable */
    const char *align_attr;  /* doc_arena, nullable */
    const char *name_attr;   /* doc_arena, nullable */
    const char *value_attr;  /* doc_arena, nullable */
    const char *action_attr; /* doc_arena, nullable */
    const char *text;        /* doc_arena, nullable */
    aw_css_style_t comp;
} aw_dom_node_t;

/* Interactive HTML form field bound to a tab */
typedef struct aw_form_field {
    int16_t form_node;
    int16_t field_node;
    char    action[AW_MAX_URL];
    char    name[48];
    char    value[192];
    char    input_type[24];
    char    method[8];
    bool    is_submit;
    bool    is_password;
} aw_form_field_t;

/* Compact layout box */
#define AW_BOX_HAS_BG     (1U << 0)
#define AW_BOX_HAS_BORDER (1U << 1)
#define AW_BOX_BOLD       (1U << 2)
#define AW_BOX_IS_LINK    (1U << 3)
#define AW_BOX_IS_IMAGE   (1U << 4)
#define AW_BOX_MONO       (1U << 5)
#define AW_BOX_IS_INPUT   (1U << 6)
#define AW_BOX_IS_BUTTON  (1U << 7)
#define AW_BOX_CENTER     (1U << 8)
#define AW_BOX_RIGHT      (1U << 9)

typedef struct aw_layout_box {
    int32_t  x, y, w, h;
    int16_t  node_idx;
    int16_t  img_idx; /* index into app->img_cache[] OR form field idx */
    uint16_t flags;
    uint8_t  border_w;
    uint8_t  font_size;
    uint32_t bg;
    uint32_t border_color;
    uint32_t fg;
    const char *text; /* layout_arena, nullable */
    const char *href; /* layout_arena, nullable */
} aw_layout_box_t;

/* Shared LRU image cache entry on aw_app_t */
typedef struct aw_img_entry {
    char     *key;
    uint32_t *argb;
    int       w, h;
    size_t    bytes;
    uint32_t  last_tick;
} aw_img_entry_t;

/* Shared bounded LRU HTTP response cache entry on aw_app_t */
typedef struct aw_http_cache_entry {
    char     *url;
    char     *ctype;
    char     *cenc;
    uint8_t  *body;
    size_t    body_len;
    long      status;
    uint32_t  last_tick;
    uint32_t  created_sec;
    bool      is_tls;
} aw_http_cache_entry_t;

/* Dynamic tab */
typedef struct aw_tab {
    bool     used;
    bool     is_tls;
    bool     layout_valid;
    char     url[AW_MAX_URL];
    char     title[AW_MAX_TITLE];
    char   **history;
    int      hist_len;
    int      hist_pos;
    int      hist_cap;
    int      scroll_y;
    int      content_h;
    long     last_status;
    char     http_ver[16];
    char     status_msg[128];
    uint32_t page_bg;
    uint32_t page_fg;
    uint32_t page_link;
    int      focused_field;
    int      form_count;
    aw_form_field_t *forms;

    aw_arena_t doc_arena;
    aw_arena_t layout_arena;

    aw_dom_node_t   *nodes;
    int              node_count;
    int              node_cap;
    aw_css_rule_t   *rules;
    int              rule_count;
    int              rule_cap;
    aw_layout_box_t *boxes;
    int              box_count;
    int              box_cap;
} aw_tab_t;

typedef struct aw_mem_stats {
    size_t   app_struct_bytes;
    size_t   arena_doc_bytes;
    size_t   arena_layout_bytes;
    size_t   array_bytes;
    size_t   img_cache_bytes;
    size_t   http_cache_bytes;
    size_t   glyph_cache_bytes;
    size_t   heap_used;
    size_t   heap_free;
    size_t   mmap_bytes;
    int      total_nodes;
    int      total_rules;
    int      total_boxes;
    int      img_slots_used;
    int      http_slots_used;
    uint32_t img_hits;
    uint32_t img_evictions;
    uint32_t http_hits;
    uint32_t http_misses;
    uint32_t http_evictions;
    uint32_t glyph_hits;
    uint32_t glyph_misses;
    uint32_t last_render_ms;
    uint32_t last_blit_ms;
    uint32_t exec_free_bytes;
    uint32_t hmem_total_mib;
    uint32_t hmem_free_mib;
    uint32_t rad_count;
    uint32_t rad_hits;
    int      inactive_shed;
} aw_mem_stats_t;

typedef struct aw_app {
    int       win_w, win_h;
    int       wb_win;
    uint32_t *fb;

    aw_tab_t  tabs[AW_MAX_TABS];
    int       tab_count;
    int       active_tab;

    aw_img_entry_t img_cache[AW_IMG_CACHE_SLOTS];
    size_t         img_cache_bytes;
    size_t         img_cache_budget;
    uint32_t       img_cache_tick;
    uint32_t       img_cache_hits;
    uint32_t       img_cache_evictions;

    aw_http_cache_entry_t http_cache[AW_HTTP_CACHE_SLOTS];
    size_t                http_cache_bytes;
    size_t                http_cache_budget;
    size_t                http_item_cap;
    uint32_t              http_cache_tick;
    uint32_t              http_cache_hits;
    uint32_t              http_cache_misses;
    uint32_t              http_cache_evictions;

    /* Dynamically scaled caps from system memory */
    int      max_nodes;
    int      max_boxes;
    int      max_rules;
    int      max_page_imgs;
    size_t   js_mem_limit;
    bool     high_mem;

    uint32_t  last_render_ms;
    uint32_t  last_blit_ms;
    uint32_t  exec_free_bytes;
    uint32_t  hmem_total_mib;
    uint32_t  hmem_free_mib;
    uint32_t  rad_count;
    uint32_t  rad_cache_hits;
    char      rad_cache_dir[48];

    bool url_focused;
    char url_edit[AW_MAX_URL];
    bool show_devtools;
    int  devtools_tab; /* 0 = Console, 1 = Network, 2 = Memory */
    bool show_bookmarks;
    int  open_menu;      /* -1 none, 0=File 1=Edit 2=View 3=Favourites 4=Tools 5=Help */
    bool show_downloads; /* Floating Downloads List panel */
    bool show_about;     /* About AmigaWeb 1.5 modal card */
    int  search_engine;  /* AW_SEARCH_* (default 0 = Google) */
    int  zoom_pct;       /* 80..150, default 100 */
    char     toast_msg[128];
    uint32_t toast_until_ms;
    bool insecure_tls;
    bool use_full_ca;
    bool use_http2;
    bool low_mem;
    bool mem_stats;
    bool perf_stats;
    bool no_cache;
    int  js_engine; /* AW_JS_ENGINE_* */
    bool no_spawn;
    bool headless;
    bool running;
    bool dirty;
    char ready_marker[96];
    int  hold_ms;

    aw_console_entry_t  console[AW_MAX_CONSOLE];
    int                 console_count;
    aw_netlog_entry_t   netlog[AW_MAX_NETLOG];
    int                 netlog_count;
    aw_download_entry_t downloads[AW_MAX_DOWNLOADS];
    int                 download_count;

    char bookmarks[AW_MAX_BOOKMARKS][2][160];
    int  bookmark_count;
    char downloads_dir_amiga[160];
    char downloads_dir_posix[192];
} aw_app_t;

/* Logging, memory & helpers (aw_main.c) */
void aw_log_console(aw_app_t *app, char level, const char *msg);
void aw_log_net(aw_app_t *app, const char *method, const char *url,
                long status, const char *proto, const char *enc, size_t bytes, uint32_t ms);
void aw_refresh_downloads_dir(aw_app_t *app);
void aw_resolve_url(const char *base, const char *rel, char *out, size_t cap);
void aw_collect_mem_stats(aw_app_t *app, aw_mem_stats_t *st);
void aw_trim_memory(aw_app_t *app, bool clear_images);
void aw_print_mem_stats(aw_app_t *app);
const char *aw_search_engine_name(int idx);
const char *aw_search_engine_tag(int idx);
bool        aw_is_favourite(const aw_app_t *app, const char *url);
int         aw_menu_item_count(const aw_app_t *app, int m);
const char *aw_menu_item_label(const aw_app_t *app, int m, int item, char *buf, size_t cap);
int         aw_save_current_page(aw_app_t *app, char *out_path, size_t cap, size_t *out_bytes);
int         aw_print_current_page(aw_app_t *app);

/* Network & Bounded HTTP Cache (aw_net.c) */
int  aw_net_init(void);
void aw_net_shutdown(void);
void aw_http_cache_clear(aw_app_t *app);
int  aw_net_fetch(aw_app_t *app, const char *url, const char *method,
                  const char *body_in, size_t body_in_len, aw_net_resp_t *out);
void aw_net_resp_free(aw_net_resp_t *r);
int  aw_net_download(aw_app_t *app, const char *url, char *saved_path, size_t cap, size_t *out_bytes);
int  aw_net_ws_roundtrip(aw_app_t *app, const char *ws_url, const char *msg, char *reply, size_t cap);
void aw_map_local_path(const char *url, char *out, size_t cap);

/* DOM / CSS / Layout (aw_dom_css.c) */
void aw_tab_clear_doc(aw_tab_t *tab);
void aw_tab_shed_layout(aw_tab_t *tab);
void aw_tab_free_all(aw_tab_t *tab);
int  aw_dom_parse_html(aw_app_t *app, aw_tab_t *tab, const char *html, size_t len);
int  aw_dom_parse_html_cs(aw_app_t *app, aw_tab_t *tab, const char *html, size_t len, const char *content_type);
int  aw_dom_find_by_id(aw_tab_t *tab, const char *id);
int  aw_dom_find_selector(aw_tab_t *tab, const char *sel);
void aw_dom_set_text(aw_tab_t *tab, int node_idx, const char *text);
void aw_dom_get_text(aw_tab_t *tab, int node_idx, char *out, size_t cap);
void aw_dom_dump(aw_tab_t *tab);
void aw_css_parse_sheet(aw_app_t *app, aw_tab_t *tab, const char *css, size_t len);
void aw_layout_tab(aw_app_t *app, aw_tab_t *tab, int view_w);

/* Document & Protocol Formatters (aw_doc_formats.c) */
char *aw_markdown_to_html(const char *md, size_t len, const char *title);
char *aw_json_to_html(const char *json, size_t len, const char *title);
char *aw_csv_to_html(const char *csv, size_t len, char delim, const char *title);
char *aw_pdf_to_html(aw_app_t *app, const uint8_t *pdf, size_t len, const char *url);
char *aw_ftp_listing_to_html(const char *base_url, const char *listing, size_t len);
char *aw_dir_to_html(const char *display_url, const char *posix_dir);
char *aw_dt_to_html(const char *display_url, const char *dt_name, const char *text);
char *aw_about_page_html(aw_app_t *app, const char *page);

/* Scripting: QuickJS-NG + AmiJS/MuJS + Wasm3 + Lua 5.4 (aw_script.c) */
void aw_run_page_scripts(aw_app_t *app, aw_tab_t *tab);

/* Rendering, Glyph Cache & Shared LRU Image Cache (aw_render.c) */
int  aw_render_init(void);
void aw_render_shutdown(void);
void aw_glyph_cache_clear(void);
void aw_glyph_cache_stats(uint32_t *hits, uint32_t *misses, size_t *bytes);
int  aw_img_cache_get(aw_app_t *app, const char *key);
int  aw_img_cache_put(aw_app_t *app, const char *key, uint32_t *argb, int w, int h);
void aw_img_cache_clear(aw_app_t *app);
int  aw_decode_image_bytes(const uint8_t *data, size_t len, const char *hint,
                           uint32_t **out_argb, int *out_w, int *out_h);
int  aw_decode_svg_bytes(const char *svg_text, uint32_t **out_argb, int *out_w, int *out_h);
void aw_render_frame(aw_app_t *app);
const char *aw_hit_test_link(aw_tab_t *tab, int vx, int vy);
int  aw_hit_test_box(aw_tab_t *tab, int vx, int vy);

/* Tab management (aw_main.c) */
int  aw_tab_new(aw_app_t *app, const char *url);
void aw_tab_close(aw_app_t *app, int idx);
void aw_tab_switch(aw_app_t *app, int idx);
int  aw_navigate(aw_app_t *app, aw_tab_t *tab, const char *url, bool push_hist);

#endif /* AMIGAWEB_COMMON_H */
