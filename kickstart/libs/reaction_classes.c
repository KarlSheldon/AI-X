/* Clean-room AmigaOS 3.2 ReAction / ClassAct BOOPSI Class Engine
 * Implements 26 authentic ReAction classes + layout engine + Intuition rendering +
 * event queue (WM_OPEN / WM_CLOSE / WM_RETHINK / WM_HANDLEINPUT / RM_OPENREQ) +
 * node/column allocator libraries.
 * Host-clean C11: zero VLAs, zero compiler extensions, 64-bit safe IPTR usage.
 */
#include "wb_port.h"
#include "intuition/intuition.h"
#include "intuition/classusr.h"
#include "utility/tagitem.h"

/* Authentic NDK 3.2 ReAction Tag Constants */
#define RX_REACTION_DUMMY      (TAG_USER + 0x05000000U)
#define RX_GA_DUMMY            (TAG_USER + 0x00030000U)
#define RX_GA_TEXT             (RX_GA_DUMMY + 9U)
#define RX_GA_DISABLED         (RX_GA_DUMMY + 14U)
#define RX_GA_ID               (RX_GA_DUMMY + 16U)
#define RX_GA_SELECTED         (RX_GA_DUMMY + 19U)
#define RX_GA_RELVERIFY        (RX_GA_DUMMY + 22U)
#define RX_GA_READONLY         (RX_GA_DUMMY + 41U)

#define RX_STRINGA_DUMMY       (TAG_USER + 0x00032000U)
#define RX_STRINGA_MAXCHARS    (RX_STRINGA_DUMMY + 1U)
#define RX_STRINGA_TEXTVAL     (RX_STRINGA_DUMMY + 0x12U)

#define RX_BUTTON_DUMMY        (TAG_USER + 0x04000000U)
#define RX_BUTTON_PUSHBUTTON   (RX_BUTTON_DUMMY + 1U)

#define RX_WINDOW_DUMMY        (RX_REACTION_DUMMY + 0x25000U)
#define RX_WINDOW_WINDOW       (RX_WINDOW_DUMMY + 1U)
#define RX_WINDOW_SIGMASK      (RX_WINDOW_DUMMY + 2U)
#define RX_WINDOW_MENUSTRIP    (RX_WINDOW_DUMMY + 4U)
#define RX_WINDOW_LAYOUT       (RX_WINDOW_DUMMY + 5U)
#define RX_WINDOW_POSITION     (RX_WINDOW_DUMMY + 14U)
#define RX_WINDOW_TITLE        (WA_Title)

#define RX_NDK_WA_DUMMY        (TAG_USER + 99U)
#define RX_NDK_WA_WIDTH        (RX_NDK_WA_DUMMY + 0x03U)
#define RX_NDK_WA_HEIGHT       (RX_NDK_WA_DUMMY + 0x04U)
#define RX_NDK_WA_TITLE        (RX_NDK_WA_DUMMY + 0x0BU)

#define RX_WM_HANDLEINPUT      0x00570001U
#define RX_WM_OPEN             0x00570002U
#define RX_WM_CLOSE            0x00570003U
#define RX_WM_NEWPREFS         0x00570004U
#define RX_WM_ICONIFY          0x00570005U
#define RX_WM_RETHINK          0x00570006U

#define RX_WMHI_LASTMSG        0U
#define RX_WMHI_CLOSEWINDOW    (1U << 16)
#define RX_WMHI_GADGETUP       (2U << 16)
#define RX_WMHI_ACTIVE         (4U << 16)
#define RX_WMHI_RAWKEY         (11U << 16)
#define RX_WMHI_VANILLAKEY     (12U << 16)
#define RX_WMHI_CLASSMASK      0xFFFF0000U
#define RX_WMHI_GADGETMASK     0x0000FFFFU

#define RX_REQ_DUMMY           (RX_REACTION_DUMMY + 0x45000U)
#define RX_REQ_TYPE            (RX_REQ_DUMMY + 1U)
#define RX_REQ_TITLETEXT       (RX_REQ_DUMMY + 2U)
#define RX_REQ_BODYTEXT        (RX_REQ_DUMMY + 3U)
#define RX_REQ_GADGETTEXT      (RX_REQ_DUMMY + 4U)
#define RX_RM_OPENREQ          0x00650001U

#define RX_LAYOUT_DUMMY        (RX_REACTION_DUMMY + 0x07000U)
#define RX_LAYOUT_ORIENTATION  (RX_LAYOUT_DUMMY + 1U)
#define RX_LAYOUT_EVENSIZE     (RX_LAYOUT_DUMMY + 7U)
#define RX_LAYOUT_BEVELSTYLE   (RX_LAYOUT_DUMMY + 15U)
#define RX_LAYOUT_LABEL        (RX_LAYOUT_DUMMY + 16U)
#define RX_LAYOUT_ADDCHILD     (RX_LAYOUT_DUMMY + 20U)
#define RX_LAYOUT_ADDIMAGE     (RX_LAYOUT_DUMMY + 21U)
#define RX_LAYOUT_SPACEINNER   (RX_LAYOUT_DUMMY + 37U)
#define RX_LAYOUT_SPACEOUTER   (RX_LAYOUT_DUMMY + 38U)
#define RX_CHILD_DUMMY         (RX_LAYOUT_DUMMY + 0x100U)
#define RX_CHILD_LABEL         (RX_CHILD_DUMMY + 12U)

#define RX_CHOOSER_DUMMY       (RX_REACTION_DUMMY + 0x01000U)
#define RX_CHOOSER_LABELS      (RX_CHOOSER_DUMMY + 4U)
#define RX_CHOOSER_ACTIVE      (RX_CHOOSER_DUMMY + 5U)
#define RX_CHOOSER_LABELARRAY  (RX_CHOOSER_DUMMY + 12U)

#define RX_INTEGER_DUMMY       (RX_REACTION_DUMMY + 0x02000U)
#define RX_INTEGER_NUMBER      (RX_INTEGER_DUMMY + 1U)
#define RX_INTEGER_MIN         (RX_INTEGER_DUMMY + 3U)
#define RX_INTEGER_MAX         (RX_INTEGER_DUMMY + 4U)

#define RX_LISTBROWSER_DUMMY   (RX_REACTION_DUMMY + 0x03000U)
#define RX_LISTBROWSER_TOP     (RX_LISTBROWSER_DUMMY + 1U)
#define RX_LISTBROWSER_LABELS  (RX_LISTBROWSER_DUMMY + 3U)
#define RX_LISTBROWSER_SEL     (RX_LISTBROWSER_DUMMY + 4U)
#define RX_LISTBROWSER_SELNODE (RX_LISTBROWSER_DUMMY + 5U)
#define RX_LISTBROWSER_COLINFO (RX_LISTBROWSER_DUMMY + 8U)

#define RX_LABEL_DUMMY         (RX_REACTION_DUMMY + 0x06000U)
#define RX_LABEL_TEXT          (RX_LABEL_DUMMY + 1U)

#define RX_FUELGAUGE_DUMMY     (RX_REACTION_DUMMY + 0x12000U)
#define RX_FUELGAUGE_MIN       (RX_FUELGAUGE_DUMMY + 1U)
#define RX_FUELGAUGE_MAX       (RX_FUELGAUGE_DUMMY + 2U)
#define RX_FUELGAUGE_LEVEL     (RX_FUELGAUGE_DUMMY + 3U)
#define RX_FUELGAUGE_PERCENT   (RX_FUELGAUGE_DUMMY + 5U)

#define RX_BEVEL_DUMMY         (RX_REACTION_DUMMY + 0x16000U)
#define RX_BEVEL_STYLE         (RX_BEVEL_DUMMY + 1U)
#define RX_BEVEL_LABEL         (RX_BEVEL_DUMMY + 3U)

#define RX_CLICKTAB_DUMMY      (RX_REACTION_DUMMY + 0x27000U)
#define RX_CLICKTAB_LABELS     (RX_CLICKTAB_DUMMY + 1U)
#define RX_CLICKTAB_CURRENT    (RX_CLICKTAB_DUMMY + 2U)

#define RX_SLIDER_DUMMY        (RX_REACTION_DUMMY + 0x28000U)
#define RX_SLIDER_MIN          (RX_SLIDER_DUMMY + 1U)
#define RX_SLIDER_MAX          (RX_SLIDER_DUMMY + 2U)
#define RX_SLIDER_LEVEL        (RX_SLIDER_DUMMY + 3U)

#define RX_MAX_WIDGETS         192
#define RX_MAX_CHILDREN        24
#define RX_MAX_EVQ             16

enum {
    RXK_WINDOW = 0, RXK_REQUESTER, RXK_LAYOUT, RXK_BUTTON, RXK_STRING, RXK_CHECKBOX,
    RXK_CHOOSER, RXK_LISTBROWSER, RXK_INTEGER, RXK_CLICKTAB, RXK_SCROLLER, RXK_SLIDER,
    RXK_BEVEL, RXK_LABEL, RXK_BITMAP, RXK_PENMAP, RXK_FUELGAUGE, RXK_RADIOBUTTON,
    RXK_SPACE, RXK_SPEEDBAR, RXK_GETFILE, RXK_GETFONT, RXK_GETSCREENMODE, RXK_TEXTEDITOR,
    RXK_GLYPH, RXK_AREXX, RXK_PAGE,
    RXK_DATEBROWSER, RXK_VIRTUAL, RXK_DRAWLIST, RXK_GETCOLOR, RXK_PALETTE, RXK_SKETCHBOARD,
    RXK_COLORWHEEL, RXK_GRADIENTSLIDER, RXK_TAPEDECK, RXK_TABS, RXK_LISTVIEW, RXK_LED,
    RXK_COUNT
};

static const char *const g_rx_class_names[RXK_COUNT] = {
    "window.class", "requester.class", "gadgets/layout.gadget", "gadgets/button.gadget",
    "gadgets/string.gadget", "gadgets/checkbox.gadget", "gadgets/chooser.gadget", "gadgets/listbrowser.gadget",
    "gadgets/integer.gadget", "gadgets/clicktab.gadget", "gadgets/scroller.gadget", "gadgets/slider.gadget",
    "images/bevel.image", "images/label.image", "images/bitmap.image", "images/penmap.image",
    "gadgets/fuelgauge.gadget", "gadgets/radiobutton.gadget", "gadgets/space.gadget", "gadgets/speedbar.gadget",
    "gadgets/getfile.gadget", "gadgets/getfont.gadget", "gadgets/getscreenmode.gadget", "gadgets/texteditor.gadget",
    "images/glyph.image", "arexx.class", "gadgets/page.gadget",
    "gadgets/datebrowser.gadget", "gadgets/virtual.gadget", "images/drawlist.image",
    "gadgets/getcolor.gadget", "gadgets/palette.gadget", "gadgets/sketchboard.gadget",
    "gadgets/colorwheel.gadget", "gadgets/gradientslider.gadget", "gadgets/tapedeck.gadget",
    "gadgets/tabs.gadget", "gadgets/listview.gadget", "images/led.image"
};

typedef struct rx_node {
    APTR            obj;
    int             kind;
    WORD            x, y, w, h;
    UWORD           ga_id;
    BOOL            selected;
    BOOL            disabled;
    BOOL            readonly;
    BOOL            horiz;       /* layout: 0=horiz, 1=vert in NDK */
    BOOL            space_outer;
    BOOL            space_inner;
    BOOL            show_percent;
    LONG            min_val, max_val, level;
    LONG            active_idx;
    char            text[128];
    char            title[96];
    char            body[192];
    char            gadgets[64];
    APTR            child_label;
    APTR            children[RX_MAX_CHILDREN];
    int             child_cnt;
    APTR            root_layout;
    struct Window  *win;
    WORD            req_w, req_h;
    ULONG           evq[RX_MAX_EVQ];
    int             ev_head, ev_tail;
    APTR            list_ptr;
    const char    **label_arr;
    APTR            active_str;
    BOOL            in_use;
} rx_node_t;

static rx_node_t g_rx_nodes[RX_MAX_WIDGETS];
static struct IClass *g_rx_classes[RXK_COUNT];
static int g_rx_open_wins = 0;
#ifdef PFS3_FREESTANDING
static APTR g_rx_draw_active = NULL;
#endif

static rx_theme_t g_rx_theme = {
    1,    /* style: Bevel 3.2 */
    2,    /* bevel: Standard */
    0,    /* glyph: Standard */
    2,    /* spacing: 2 px */
    TRUE, /* title_gradient */
    TRUE, /* prop_3d */
    TRUE, /* label_3d */
    TRUE, /* look_3d */
    TRUE, /* simple_refresh */
    TRUE, /* wb_borderless */
    0,    /* win_pattern */
    0xFFB4B6BAU,
    0xFFA2A4A8U,
    { 0xFFB4B6BAU, 0xFF10141AU, 0xFFFFFFFFU, 0xFF2E69B5U,
      0xFFD9413BU, 0xFF3AA65DU, 0xFFF0B429U, 0xFF6E737BU }
};

void rx_set_theme(const rx_theme_t *theme) {
    if (!theme) return;
    rx_theme_t t = *theme;
    if (t.style < 0) t.style = 0;
    if (t.style > 2) t.style = 2;
    if (t.bevel > 2) t.bevel = 2;
    if (t.glyph > 1) t.glyph = 1;
    if (t.spacing > 8) t.spacing = 8;
    if (t.win_pattern < 0) t.win_pattern = 0;
    if (t.win_pattern > 4) t.win_pattern = 4;
    if (t.pat_c0 == 0) t.pat_c0 = t.palette[0] ? t.palette[0] : 0xFFB4B6BAU;
    if (t.pat_c1 == 0) t.pat_c1 = gfx_argb_shade(t.pat_c0, -18);
    g_rx_theme = t;
}

void rx_get_theme(rx_theme_t *out) {
    if (!out) return;
    *out = g_rx_theme;
}

void intuition_theme_bevel_colors(ULONG base_argb, ULONG *out_shine, ULONG *out_shadow) {
    if (out_shine)  *out_shine  = gfx_argb_shade(base_argb, 50);
    if (out_shadow) *out_shadow = gfx_argb_shade(base_argb, -62);
}

static rx_node_t *rx_find(APTR obj) {
    if (!obj) return NULL;
    for (int i = 0; i < RX_MAX_WIDGETS; i++) {
        if (g_rx_nodes[i].in_use && g_rx_nodes[i].obj == obj) return &g_rx_nodes[i];
    }
    return NULL;
}

#ifdef PFS3_FREESTANDING
static rx_node_t *rx_find_by_win(struct Window *win) {
    if (!win) return NULL;
    for (int i = 0; i < RX_MAX_WIDGETS; i++) {
        if (g_rx_nodes[i].in_use && g_rx_nodes[i].kind == RXK_WINDOW && g_rx_nodes[i].win == win) {
            return &g_rx_nodes[i];
        }
    }
    return NULL;
}
#endif

static rx_node_t *rx_alloc_node(APTR obj, int kind) {
    for (int i = 0; i < RX_MAX_WIDGETS; i++) {
        if (!g_rx_nodes[i].in_use) {
            rx_node_t *n = &g_rx_nodes[i];
            wb_memset(n, 0, sizeof(*n));
            n->in_use = TRUE;
            n->obj = obj;
            n->kind = kind;
            n->max_val = 100;
            n->show_percent = TRUE;
            n->space_inner = TRUE;
            n->req_w = 420;
            n->req_h = 220;
            return n;
        }
    }
    return NULL;
}

#ifdef PFS3_FREESTANDING
static void rx_push_ev(rx_node_t *wn, ULONG ev) {
    if (!wn) return;
    int next = (wn->ev_tail + 1) % RX_MAX_EVQ;
    if (next == wn->ev_head) return;
    wn->evq[wn->ev_tail] = ev;
    wn->ev_tail = next;
    if (wn->win && wn->win->UserPort && wn->win->UserPort->mp_SigTask && wn->win->UserPort->mp_SigBit < 32) {
        exec_signal_task((struct Task *)wn->win->UserPort->mp_SigTask, 1UL << wn->win->UserPort->mp_SigBit);
    }
}
#endif

static ULONG rx_pop_ev(rx_node_t *wn) {
    if (!wn || wn->ev_head == wn->ev_tail) return RX_WMHI_LASTMSG;
    ULONG ev = wn->evq[wn->ev_head];
    wn->ev_head = (wn->ev_head + 1) % RX_MAX_EVQ;
    return ev;
}

BOOL reaction_has_active_windows(void) {
    return g_rx_open_wins > 0 ? TRUE : FALSE;
}

static int rx_class_kind(struct IClass *cl) {
    if (!cl) return -1;
    for (int i = 0; i < RXK_COUNT; i++) {
        if (g_rx_classes[i] == cl) return i;
    }
    return -1;
}

static void rx_apply_tags(rx_node_t *n, const struct TagItem *tags) {
    if (!n || !tags) return;
    APTR pending_child = NULL;
    struct TagItem *p = (struct TagItem *)tags, *ti;
    while ((ti = NextTagItem(&p)) != NULL) {
        Tag t = ti->ti_Tag;
        IPTR d = ti->ti_Data;
        if (t == RX_GA_ID) n->ga_id = (UWORD)d;
        else if (t == RX_GA_SELECTED) n->selected = d ? TRUE : FALSE;
        else if (t == RX_GA_DISABLED) n->disabled = d ? TRUE : FALSE;
        else if (t == RX_GA_READONLY) n->readonly = d ? TRUE : FALSE;
        else if (t == RX_GA_TEXT && d) { wb_strncpy(n->text, (const char *)(uintptr_t)d, sizeof(n->text) - 1); n->text[sizeof(n->text) - 1] = '\0'; }
        else if (t == RX_STRINGA_TEXTVAL && d) { wb_strncpy(n->text, (const char *)(uintptr_t)d, sizeof(n->text) - 1); n->text[sizeof(n->text) - 1] = '\0'; }
        else if (t == RX_LABEL_TEXT && d) { wb_strncpy(n->text, (const char *)(uintptr_t)d, sizeof(n->text) - 1); n->text[sizeof(n->text) - 1] = '\0'; }
        else if (t == RX_BEVEL_LABEL && d) { wb_strncpy(n->text, (const char *)(uintptr_t)d, sizeof(n->text) - 1); n->text[sizeof(n->text) - 1] = '\0'; }
        else if (t == RX_LAYOUT_LABEL && d) { wb_strncpy(n->text, (const char *)(uintptr_t)d, sizeof(n->text) - 1); n->text[sizeof(n->text) - 1] = '\0'; }
        else if (t == RX_LAYOUT_ORIENTATION) n->horiz = (d == 0) ? TRUE : FALSE; /* LAYOUT_HORIZONTAL=0, VERT=1 */
        else if (t == RX_LAYOUT_SPACEOUTER) n->space_outer = d ? TRUE : FALSE;
        else if (t == RX_LAYOUT_SPACEINNER) n->space_inner = d ? TRUE : FALSE;
        else if (t == RX_LAYOUT_ADDCHILD || t == RX_LAYOUT_ADDIMAGE) {
            if (d && n->child_cnt < RX_MAX_CHILDREN) {
                n->children[n->child_cnt++] = (APTR)(uintptr_t)d;
                pending_child = (APTR)(uintptr_t)d;
            }
        } else if (t == RX_CHILD_LABEL && d && pending_child) {
            rx_node_t *cn = rx_find(pending_child);
            if (cn) cn->child_label = (APTR)(uintptr_t)d;
        } else if (t == RX_WINDOW_LAYOUT) {
            n->root_layout = (APTR)(uintptr_t)d;
        } else if ((t == RX_WINDOW_TITLE || t == RX_NDK_WA_TITLE) && d) {
            wb_strncpy(n->title, (const char *)(uintptr_t)d, sizeof(n->title) - 1);
            n->title[sizeof(n->title) - 1] = '\0';
        } else if ((t == WA_Width || t == RX_NDK_WA_WIDTH) && d > 0) n->req_w = (WORD)d;
        else if ((t == WA_Height || t == RX_NDK_WA_HEIGHT) && d > 0) n->req_h = (WORD)d;
        else if (t == RX_REQ_TITLETEXT && d) { wb_strncpy(n->title, (const char *)(uintptr_t)d, sizeof(n->title) - 1); }
        else if (t == RX_REQ_BODYTEXT && d) { wb_strncpy(n->body, (const char *)(uintptr_t)d, sizeof(n->body) - 1); }
        else if (t == RX_REQ_GADGETTEXT && d) { wb_strncpy(n->gadgets, (const char *)(uintptr_t)d, sizeof(n->gadgets) - 1); }
        else if (t == RX_FUELGAUGE_MIN || t == RX_SLIDER_MIN || t == RX_INTEGER_MIN) n->min_val = (LONG)d;
        else if (t == RX_FUELGAUGE_MAX || t == RX_SLIDER_MAX || t == RX_INTEGER_MAX) n->max_val = (LONG)d;
        else if (t == RX_FUELGAUGE_LEVEL || t == RX_SLIDER_LEVEL || t == RX_INTEGER_NUMBER) n->level = (LONG)d;
        else if (t == RX_FUELGAUGE_PERCENT) n->show_percent = d ? TRUE : FALSE;
        else if (t == RX_CHOOSER_ACTIVE || t == RX_CLICKTAB_CURRENT || t == RX_LISTBROWSER_SEL) n->active_idx = (LONG)d;
        else if (t == RX_CHOOSER_LABELS || t == RX_CLICKTAB_LABELS || t == RX_LISTBROWSER_LABELS) n->list_ptr = (APTR)(uintptr_t)d;
        else if (t == RX_CHOOSER_LABELARRAY) n->label_arr = (const char **)(uintptr_t)d;
    }
}

static void rx_layout_tree(rx_node_t *n, WORD x, WORD y, WORD w, WORD h) {
    if (!n) return;
    n->x = x; n->y = y; n->w = w; n->h = h;
    if (n->kind != RXK_LAYOUT && n->kind != RXK_PAGE) return;
    if (n->child_cnt <= 0) return;
    int sp = (int)g_rx_theme.spacing;
    WORD pad = (WORD)((n->space_outer ? 6 : 2) + sp);
    WORD gap = (WORD)((n->space_inner ? 4 : 2) + sp);
    WORD top_extra = n->text[0] ? 14 : 0;
    WORD ix = (WORD)(x + pad);
    WORD iy = (WORD)(y + pad + top_extra);
    WORD iw = (WORD)(w - pad * 2);
    WORD ih = (WORD)(h - pad * 2 - top_extra);
    if (iw < 16) iw = 16;
    if (ih < 16) ih = 16;

    if (n->horiz) {
        WORD cw = (WORD)((iw - gap * (n->child_cnt - 1)) / n->child_cnt);
        if (cw < 12) cw = 12;
        for (int i = 0; i < n->child_cnt; i++) {
            rx_node_t *c = rx_find(n->children[i]);
            if (c) rx_layout_tree(c, (WORD)(ix + i * (cw + gap)), iy, cw, ih);
        }
    } else {
        WORD fixed_sum = 0;
        int flex_cnt = 0;
        for (int i = 0; i < n->child_cnt; i++) {
            rx_node_t *c = rx_find(n->children[i]);
            if (!c) continue;
            if (c->kind == RXK_LAYOUT || c->kind == RXK_LISTBROWSER || c->kind == RXK_TEXTEDITOR) flex_cnt++;
            else if (c->kind == RXK_LABEL) fixed_sum += 18;
            else fixed_sum += 26;
        }
        WORD avail = (WORD)(ih - gap * (n->child_cnt - 1));
        WORD flex_h = (flex_cnt > 0 && avail > fixed_sum) ? (WORD)((avail - fixed_sum) / flex_cnt) : 28;
        if (flex_h < 28) flex_h = 28;
        WORD cy = iy;
        for (int i = 0; i < n->child_cnt; i++) {
            rx_node_t *c = rx_find(n->children[i]);
            if (!c) continue;
            WORD ch = 24;
            if (c->kind == RXK_LAYOUT || c->kind == RXK_LISTBROWSER || c->kind == RXK_TEXTEDITOR) ch = flex_h;
            else if (c->kind == RXK_LABEL) ch = 18;
            else ch = 24;
            if (cy + ch > y + h - 2) ch = (WORD)((y + h - 2) - cy);
            if (ch < 12) ch = 12;
            rx_layout_tree(c, ix, cy, iw, ch);
            cy = (WORD)(cy + ch + gap);
        }
    }
}

#ifdef PFS3_FREESTANDING
static void rx_draw_themed_bevel(struct RastPort *rp, LONG x, LONG y, LONG w, LONG h,
                                 BOOL recessed, ULONG shine, ULONG shadow) {
    if (!rp || w < 2 || h < 2) return;
    if (g_rx_theme.style == 2 || !g_rx_theme.look_3d) {
        ULONG edge = recessed ? gfx_argb_shade(shadow, -10) : shadow;
        gfx_fill_rect_argb(rp, x, y, w, 1, edge);
        gfx_fill_rect_argb(rp, x, y + h - 1, w, 1, edge);
        gfx_fill_rect_argb(rp, x, y, 1, h, edge);
        gfx_fill_rect_argb(rp, x + w - 1, y, 1, h, edge);
        return;
    }
    gfx_draw_bevel(rp, x, y, w, h, recessed, shine, shadow);
    if (g_rx_theme.bevel == 1 && w >= 6 && h >= 6) {
        gfx_draw_bevel(rp, x + 1, y + 1, w - 2, h - 2, recessed,
                       gfx_argb_shade(shine, -16), gfx_argb_shade(shadow, 18));
    }
}

static ULONG rx_contrast_text(ULONG bg, ULONG preferred) {
    int bl = gfx_argb_luma(bg);
    int pl = gfx_argb_luma(preferred);
    int diff = bl > pl ? (bl - pl) : (pl - bl);
    if (diff >= 72) return preferred;
    return bl < 128 ? 0xFFFFFFFFU : 0xFF000000U;
}

static void rx_draw_label_text(struct RastPort *rp, LONG x, LONG y, const char *s, LONG len, ULONG col_tx, ULONG col_bg, ULONG col_hi) {
    if (!s || len <= 0) return;
    if (g_rx_theme.label_3d && gfx_argb_luma(col_bg) >= 96 && gfx_argb_luma(col_tx) < 128) {
        gfx_draw_text_argb(rp, x + 1, y + 1, s, len, col_hi, 0, FALSE);
    }
    gfx_draw_text_argb(rp, x, y, s, len, col_tx, 0, FALSE);
}

static void rx_draw_node(struct RastPort *rp, rx_node_t *n) {
    if (!rp || !n) return;
    ULONG col_bg = gfx_pen_to_argb(rp, 0);
    ULONG col_hi = 0, col_sh = 0;
    intuition_theme_bevel_colors(col_bg, &col_hi, &col_sh);
    ULONG col_tx = rx_contrast_text(col_bg, gfx_pen_to_argb(rp, 1));
    ULONG col_acc = gfx_pen_to_argb(rp, 3);
    ULONG col_hdr = rx_contrast_text(col_bg, col_acc);
    ULONG col_acc_tx = (gfx_argb_luma(col_acc) >= 140) ? 0xFF000000U : 0xFFFFFFFFU;
    BOOL  dark_theme = (gfx_argb_luma(col_bg) < 110) ? TRUE : FALSE;
    ULONG field_bg = dark_theme ? gfx_argb_shade(col_bg, -24) : 0xFFFFFFFFU;
    ULONG field_tx = dark_theme ? 0xFFFFFFFFU : 0xFF000000U;

    if (n->kind == RXK_LAYOUT || n->kind == RXK_PAGE) {
        if (n->text[0] || n->space_outer) {
            rx_draw_themed_bevel(rp, n->x, n->y + (n->text[0] ? 6 : 0), n->w, n->h - (n->text[0] ? 6 : 0), FALSE, col_hi, col_sh);
            if (n->text[0]) {
                WORD tw = (WORD)TextLength(rp, n->text, (ULONG)wb_strlen(n->text));
                if (g_rx_theme.win_pattern > 0) {
                    gfx_draw_pattern_rect(rp, n->x + 10, n->y, tw + 8, 12, g_rx_theme.win_pattern, g_rx_theme.pat_c0, g_rx_theme.pat_c1);
                } else {
                    gfx_fill_rect_argb(rp, n->x + 10, n->y, tw + 8, 12, col_bg);
                }
                rx_draw_label_text(rp, n->x + 14, n->y + 10, n->text, (LONG)wb_strlen(n->text), col_hdr, col_bg, col_hi);
            }
        }
        for (int i = 0; i < n->child_cnt; i++) {
            rx_node_t *c = rx_find(n->children[i]);
            if (c) rx_draw_node(rp, c);
        }
        return;
    }

    if (n->kind == RXK_LABEL) {
        rx_draw_label_text(rp, n->x + 2, n->y + n->h / 2 + 4, n->text, (LONG)wb_strlen(n->text), col_tx, col_bg, col_hi);
        return;
    }
    if (n->kind == RXK_BUTTON || n->kind == RXK_SPEEDBAR) {
        ULONG base = n->selected ? col_acc : gfx_argb_shade(col_bg, dark_theme ? 18 : 16);
        if (g_rx_theme.style == 1 && g_rx_theme.title_gradient) {
            ULONG top = n->selected ? gfx_argb_shade(base, -14) : gfx_argb_shade(base, 18);
            ULONG bot = n->selected ? gfx_argb_shade(base, 18) : gfx_argb_shade(base, -14);
            gfx_fill_gradient_v_argb(rp, n->x, n->y, n->w, n->h, top, bot);
        } else {
            gfx_fill_rect_argb(rp, n->x, n->y, n->w, n->h, base);
        }
        rx_draw_themed_bevel(rp, n->x, n->y, n->w, n->h, n->selected, col_hi,
                             (g_rx_theme.style == 2 && n->selected) ? col_acc : col_sh);
        LONG tl = (LONG)wb_strlen(n->text);
        WORD tw = (WORD)TextLength(rp, n->text, (ULONG)tl);
        WORD tx = (WORD)(n->x + (n->w - tw) / 2);
        if (tx < n->x + 4) tx = (WORD)(n->x + 4);
        ULONG btx = n->selected ? col_acc_tx : rx_contrast_text(base, col_tx);
        gfx_draw_text_argb(rp, tx, n->y + n->h / 2 + 4, n->text, tl, btx, 0, FALSE);
        return;
    }
    if (n->kind == RXK_CHECKBOX) {
        WORD bx = n->x + 2, by = (WORD)(n->y + (n->h - 16) / 2);
        gfx_fill_rect_argb(rp, bx, by, 18, 16, field_bg);
        rx_draw_themed_bevel(rp, bx, by, 18, 16, TRUE, col_hi, col_sh);
        if (n->selected) {
            gfx_fill_rect_argb(rp, bx + 4, by + 4, 10, 8, col_acc);
            if (g_rx_theme.glyph == 0) {
                gfx_draw_text_argb(rp, bx + 5, by + 12, "X", 1, col_acc_tx, 0, FALSE);
            }
        }
        if (n->text[0]) {
            rx_draw_label_text(rp, bx + 26, n->y + n->h / 2 + 4, n->text, (LONG)wb_strlen(n->text), col_tx, col_bg, col_hi);
        }
        return;
    }
    if (n->kind == RXK_STRING || n->kind == RXK_INTEGER || n->kind == RXK_GETFILE || n->kind == RXK_GETFONT || n->kind == RXK_GETSCREENMODE) {
        BOOL focused = (g_rx_draw_active && g_rx_draw_active == n->obj);
        gfx_fill_rect_argb(rp, n->x, n->y, n->w, n->h, field_bg);
        rx_draw_themed_bevel(rp, n->x, n->y, n->w, n->h, TRUE, col_hi, focused ? col_acc : col_sh);
        if (focused && n->w > 4 && n->h > 4) {
            gfx_draw_bevel(rp, n->x + 1, n->y + 1, n->w - 2, n->h - 2, TRUE, gfx_argb_shade(col_acc, 36), col_acc);
        }
        char buf[128];
        if (n->kind == RXK_INTEGER) wb_snprintf(buf, sizeof(buf), "%ld", (long)n->level);
        else { wb_strncpy(buf, n->text, sizeof(buf) - 1); buf[sizeof(buf) - 1] = '\0'; }
        gfx_draw_text_argb(rp, n->x + 6, n->y + n->h / 2 + 4, buf, (LONG)wb_strlen(buf), field_tx, 0, FALSE);
        if (focused) {
            WORD cw = (WORD)TextLength(rp, buf, (ULONG)wb_strlen(buf));
            LONG cx = n->x + 7 + cw;
            if (cx < n->x + n->w - 4) gfx_fill_rect_argb(rp, cx, n->y + 4, 2, n->h - 8, col_acc);
        }
        return;
    }
    if (n->kind == RXK_FUELGAUGE) {
        ULONG track = gfx_argb_shade(col_bg, dark_theme ? -40 : -72);
        gfx_fill_rect_argb(rp, n->x, n->y, n->w, n->h, track);
        rx_draw_themed_bevel(rp, n->x, n->y, n->w, n->h, TRUE, col_hi, col_sh);
        LONG span = n->max_val - n->min_val;
        LONG rel = n->level - n->min_val;
        if (span <= 0) span = 100;
        if (rel < 0) rel = 0;
        if (rel > span) rel = span;
        WORD fw = (WORD)(((LONG)(n->w - 4) * rel) / span);
        if (fw > 0) {
            if (g_rx_theme.style == 1 && g_rx_theme.title_gradient) {
                gfx_fill_gradient_v_argb(rp, n->x + 2, n->y + 2, fw, n->h - 4,
                                         gfx_argb_shade(col_acc, 28), gfx_argb_shade(col_acc, -18));
            } else {
                gfx_fill_rect_argb(rp, n->x + 2, n->y + 2, fw, n->h - 4, col_acc);
            }
        }
        if (n->show_percent) {
            char pct[32];
            wb_snprintf(pct, sizeof(pct), "%ld%%", (long)((rel * 100L) / span));
            WORD tw = (WORD)TextLength(rp, pct, (ULONG)wb_strlen(pct));
            ULONG ptx = (fw > n->w / 2) ? col_acc_tx : rx_contrast_text(track, 0xFFFFFFFFU);
            gfx_draw_text_argb(rp, n->x + (n->w - tw) / 2, n->y + n->h / 2 + 4, pct, (LONG)wb_strlen(pct), ptx, 0, FALSE);
        }
        return;
    }
    if (n->kind == RXK_SLIDER || n->kind == RXK_SCROLLER) {
        ULONG track = gfx_argb_shade(col_bg, -28);
        gfx_fill_rect_argb(rp, n->x, n->y + 4, n->w, n->h - 8, track);
        rx_draw_themed_bevel(rp, n->x, n->y + 4, n->w, n->h - 8, TRUE, col_hi, col_sh);
        LONG span = n->max_val - n->min_val;
        if (span <= 0) span = 100;
        LONG rel = n->level - n->min_val;
        if (rel < 0) rel = 0;
        if (rel > span) rel = span;
        WORD kx = (WORD)(n->x + 2 + (((LONG)(n->w - 20) * rel) / span));
        ULONG kcol = g_rx_theme.prop_3d ? gfx_argb_shade(col_bg, 20) : col_acc;
        if (g_rx_theme.style == 1 && g_rx_theme.title_gradient && g_rx_theme.prop_3d) {
            gfx_fill_gradient_v_argb(rp, kx, n->y + 2, 16, n->h - 4,
                                     gfx_argb_shade(kcol, 16), gfx_argb_shade(kcol, -16));
        } else {
            gfx_fill_rect_argb(rp, kx, n->y + 2, 16, n->h - 4, kcol);
        }
        rx_draw_themed_bevel(rp, kx, n->y + 2, 16, n->h - 4, FALSE, col_hi, col_sh);
        if (g_rx_theme.prop_3d && n->h >= 12) {
            gfx_fill_rect_argb(rp, kx + 6, n->y + 5, 1, n->h - 10, col_sh);
            gfx_fill_rect_argb(rp, kx + 9, n->y + 5, 1, n->h - 10, col_sh);
        }
        return;
    }
    if (n->kind == RXK_LISTBROWSER || n->kind == RXK_TEXTEDITOR) {
        gfx_fill_rect_argb(rp, n->x, n->y, n->w, n->h, field_bg);
        rx_draw_themed_bevel(rp, n->x, n->y, n->w, n->h, TRUE, col_hi, col_sh);
        if (n->text[0]) gfx_draw_text_argb(rp, n->x + 6, n->y + 16, n->text, (LONG)wb_strlen(n->text), field_tx, 0, FALSE);
        return;
    }
    if (n->kind == RXK_CHOOSER || n->kind == RXK_CLICKTAB || n->kind == RXK_RADIOBUTTON) {
        ULONG base = gfx_argb_shade(col_bg, 22);
        if (g_rx_theme.style == 1 && g_rx_theme.title_gradient) {
            gfx_fill_gradient_v_argb(rp, n->x, n->y, n->w, n->h,
                                     gfx_argb_shade(base, 14), gfx_argb_shade(base, -14));
        } else {
            gfx_fill_rect_argb(rp, n->x, n->y, n->w, n->h, base);
        }
        rx_draw_themed_bevel(rp, n->x, n->y, n->w, n->h, FALSE, col_hi, col_sh);
        const char *lbl = n->text[0] ? n->text : "Option";
        gfx_draw_text_argb(rp, n->x + 8, n->y + n->h / 2 + 4, lbl, (LONG)wb_strlen(lbl), rx_contrast_text(base, col_tx), 0, FALSE);
        return;
    }
    if (n->kind == RXK_BEVEL) {
        rx_draw_themed_bevel(rp, n->x, n->y, n->w, n->h, FALSE, col_hi, col_sh);
    }
}

static rx_node_t *rx_hit_test(rx_node_t *n, WORD mx, WORD my) {
    if (!n || mx < n->x || my < n->y || mx >= n->x + n->w || my >= n->y + n->h) return NULL;
    if (n->kind == RXK_LAYOUT || n->kind == RXK_PAGE) {
        for (int i = n->child_cnt - 1; i >= 0; i--) {
            rx_node_t *c = rx_find(n->children[i]);
            rx_node_t *hit = rx_hit_test(c, mx, my);
            if (hit) return hit;
        }
        return NULL;
    }
    if (n->kind == RXK_BUTTON || n->kind == RXK_CHECKBOX || n->kind == RXK_SLIDER ||
        n->kind == RXK_CHOOSER || n->kind == RXK_CLICKTAB || n->kind == RXK_SPEEDBAR ||
        n->kind == RXK_RADIOBUTTON || n->kind == RXK_STRING || n->kind == RXK_INTEGER) {
        return n;
    }
    return NULL;
}

static void rx_win_redraw(struct Window *win, struct RastPort *rp) {
    rx_node_t *wn = rx_find_by_win(win);
    if (!wn || !rp) return;
    WORD ix = 0;
    WORD iy = 0;
    WORD iw = (WORD)(win->Width - win->BorderLeft - win->BorderRight);
    WORD ih = (WORD)(win->Height - win->BorderTop - win->BorderBottom);
    if (g_rx_theme.win_pattern > 0) {
        gfx_draw_pattern_rect(rp, ix, iy, iw, ih, g_rx_theme.win_pattern, g_rx_theme.pat_c0, g_rx_theme.pat_c1);
    } else {
        gfx_fill_rect_argb(rp, ix, iy, iw, ih, gfx_pen_to_argb(rp, 0));
    }
    if (wn->root_layout) {
        rx_node_t *rl = rx_find(wn->root_layout);
        if (rl) {
            WORD pad = (WORD)(4 + (g_rx_theme.spacing <= 8 ? g_rx_theme.spacing : 2));
            rx_layout_tree(rl, (WORD)(ix + pad), (WORD)(iy + pad),
                           (WORD)(iw - pad * 2), (WORD)(ih - pad * 2));
            g_rx_draw_active = wn->active_str;
            rx_draw_node(rp, rl);
            g_rx_draw_active = NULL;
        }
    }
}

static void rx_win_event(struct Window *win, struct IntuiMessage *m) {
    rx_node_t *wn = rx_find_by_win(win);
    if (!wn || !m) return;
    if (m->Class == IDCMP_CLOSEWINDOW) {
        rx_push_ev(wn, RX_WMHI_CLOSEWINDOW);
    } else if (m->Class == IDCMP_NEWSIZE) {
        intuition_redraw_window(win);
    } else if (m->Class == IDCMP_MOUSEBUTTONS && m->Code == SELECTDOWN) {
        if (wn->root_layout) {
            rx_node_t *rl = rx_find(wn->root_layout);
            rx_node_t *hit = rx_hit_test(rl, (WORD)(m->MouseX - win->BorderLeft), (WORD)(m->MouseY - win->BorderTop));
            if (hit) {
                if (hit->kind == RXK_STRING || hit->kind == RXK_INTEGER) {
                    wn->active_str = hit->obj;
                    intuition_redraw_window(win);
                    return;
                }
                wn->active_str = NULL;
                if (hit->kind == RXK_CHECKBOX) hit->selected = !hit->selected;
                else if (hit->kind == RXK_SLIDER && hit->w > 8) {
                    LONG span = hit->max_val - hit->min_val;
                    if (span <= 0) span = 100;
                    hit->level = hit->min_val + (((LONG)(m->MouseX - hit->x) * span) / (LONG)hit->w);
                }
                win->NeedsRedraw = TRUE;
                intuition_redraw_window(win);
                rx_push_ev(wn, RX_WMHI_GADGETUP | (ULONG)hit->ga_id);
            } else {
                if (wn->active_str) {
                    wn->active_str = NULL;
                    intuition_redraw_window(win);
                }
            }
        }
    } else if (m->Class == IDCMP_VANILLAKEY) {
        ULONG code = (ULONG)(m->Code & 0xFFU);
        if (wn->active_str && code != 27U) {
            rx_node_t *sn = rx_find(wn->active_str);
            if (sn && !sn->readonly && (sn->kind == RXK_STRING || sn->kind == RXK_INTEGER)) {
                size_t sl = wb_strlen(sn->text);
                if (code == '\r' || code == '\n') {
                    if (sn->kind == RXK_INTEGER) sn->level = wb_atoi(sn->text);
                    rx_push_ev(wn, RX_WMHI_GADGETUP | (ULONG)sn->ga_id);
                } else if (code == '\b' || code == 127U) {
                    if (sl > 0) sn->text[sl - 1] = '\0';
                    if (sn->kind == RXK_INTEGER) sn->level = wb_atoi(sn->text);
                } else if (code >= 32U && code < 127U && sl + 1 < sizeof(sn->text)) {
                    if (sn->kind != RXK_INTEGER || (code >= '0' && code <= '9') || (code == '-' && sl == 0)) {
                        sn->text[sl] = (char)code;
                        sn->text[sl + 1] = '\0';
                        if (sn->kind == RXK_INTEGER) sn->level = wb_atoi(sn->text);
                    }
                }
                intuition_redraw_window(win);
                return;
            }
        }
        rx_push_ev(wn, RX_WMHI_VANILLAKEY | code);
    }
}

static void rx_win_close_cb(struct Window *win) {
    rx_node_t *wn = rx_find_by_win(win);
    if (wn) rx_push_ev(wn, RX_WMHI_CLOSEWINDOW);
}
#endif

static IPTR rx_dispatch(struct IClass *cl, APTR obj, Msg msg) {
    if (!msg) return 0;
    ULONG mid = msg[0];
    int kind = rx_class_kind(cl);

    if (mid == OM_NEW) {
        IPTR new_obj = boopsi_do_super(cl, obj, msg);
        if (!new_obj) return 0;
        rx_node_t *n = rx_alloc_node((APTR)new_obj, kind >= 0 ? kind : RXK_BUTTON);
        if (n) {
            struct opSet *os = (struct opSet *)msg;
            rx_apply_tags(n, os->ops_AttrList);
        }
        return new_obj;
    }
    rx_node_t *n = rx_find(obj);
    if (mid == OM_DISPOSE) {
        if (n) {
#ifdef PFS3_FREESTANDING
            if (n->kind == RXK_WINDOW && n->win) {
                CloseWindow(n->win);
                n->win = NULL;
                if (g_rx_open_wins > 0) g_rx_open_wins--;
            }
#endif
            n->in_use = FALSE;
            n->obj = NULL;
        }
        return boopsi_do_super(cl, obj, msg);
    }
    if (mid == OM_SET || mid == OM_UPDATE) {
        if (n) {
            struct opSet *os = (struct opSet *)msg;
            rx_apply_tags(n, os->ops_AttrList);
            if (n->win) n->win->NeedsRedraw = TRUE;
        }
        return boopsi_do_super(cl, obj, msg);
    }
    if (mid == OM_GET) {
        struct opGet *og = (struct opGet *)msg;
        if (n && og->opg_Storage) {
            Tag t = og->opg_AttrID;
            if (t == RX_WINDOW_WINDOW) { *og->opg_Storage = (IPTR)n->win; return 1; }
            if (t == RX_WINDOW_SIGMASK) {
                *og->opg_Storage = (n->win && n->win->UserPort) ? (IPTR)(1UL << n->win->UserPort->mp_SigBit) : 0U;
                return 1;
            }
            if (t == RX_GA_ID) { *og->opg_Storage = (IPTR)n->ga_id; return 1; }
            if (t == RX_GA_SELECTED) { *og->opg_Storage = (IPTR)(n->selected ? 1U : 0U); return 1; }
            if (t == RX_STRINGA_TEXTVAL || t == RX_GA_TEXT || t == RX_LABEL_TEXT) { *og->opg_Storage = (IPTR)n->text; return 1; }
            if (t == RX_FUELGAUGE_LEVEL || t == RX_SLIDER_LEVEL || t == RX_INTEGER_NUMBER) { *og->opg_Storage = (IPTR)n->level; return 1; }
            if (t == RX_CHOOSER_ACTIVE || t == RX_CLICKTAB_CURRENT || t == RX_LISTBROWSER_SEL) { *og->opg_Storage = (IPTR)n->active_idx; return 1; }
        }
        return boopsi_do_super(cl, obj, msg);
    }
    if (mid == RX_WM_OPEN && n && n->kind == RXK_WINDOW) {
#ifdef PFS3_FREESTANDING
        if (n->win) return (IPTR)n->win;
        struct Screen *scr = intuition_get_wb_screen();
        WORD sw = scr ? scr->Width : 800;
        WORD sh = scr ? scr->Height : 600;
        WORD wx = (WORD)((sw - n->req_w) / 2);
        WORD wy = (WORD)((sh - n->req_h) / 2);
        if (wx < 12) wx = 12;
        if (wy < 24) wy = 24;
        struct TagItem wt[] = {
            { WA_Left, (IPTR)wx }, { WA_Top, (IPTR)wy },
            { WA_Width, (IPTR)n->req_w }, { WA_Height, (IPTR)n->req_h },
            { WA_MinWidth, 240 }, { WA_MinHeight, 140 },
            { WA_Title, (IPTR)(n->title[0] ? n->title : "ReAction Window") },
            { WA_IDCMP, (IPTR)(IDCMP_CLOSEWINDOW | IDCMP_MOUSEBUTTONS | IDCMP_VANILLAKEY | IDCMP_RAWKEY | IDCMP_NEWSIZE) },
            { WA_Flags, (IPTR)(WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_HASZOOM | WFLG_SIZEGADGET | WFLG_ACTIVATE) },
            { TAG_DONE, 0 }
        };
        n->win = OpenWindowTagList(NULL, wt);
        if (n->win) {
            n->win->OnRedraw = rx_win_redraw;
            n->win->OnEvent = rx_win_event;
            n->win->OnClose = rx_win_close_cb;
            n->win->NeedsRedraw = TRUE;
            g_rx_open_wins++;
            intuition_redraw_all();
        }
        return (IPTR)n->win;
#else
        if (n->root_layout) {
            rx_node_t *rl = rx_find(n->root_layout);
            if (rl) rx_layout_tree(rl, 8, 20, (WORD)(n->req_w - 16), (WORD)(n->req_h - 28));
        }
        return (IPTR)1;
#endif
    }
    if (mid == RX_WM_CLOSE && n && n->kind == RXK_WINDOW) {
#ifdef PFS3_FREESTANDING
        if (n->win) {
            CloseWindow(n->win);
            n->win = NULL;
            if (g_rx_open_wins > 0) g_rx_open_wins--;
            intuition_redraw_all();
        }
#endif
        return 1;
    }
    if (mid == RX_WM_RETHINK && n && n->kind == RXK_WINDOW) {
#ifdef PFS3_FREESTANDING
        if (n->win) { n->win->NeedsRedraw = TRUE; intuition_redraw_window(n->win); }
#endif
        return 1;
    }
    if (mid == RX_WM_HANDLEINPUT && n && n->kind == RXK_WINDOW) {
        ULONG *codep = (ULONG *)(uintptr_t)msg[1];
#ifdef PFS3_FREESTANDING
        intuition_poll_input();
#endif
        ULONG ev = rx_pop_ev(n);
        if (codep) *codep = (ev & RX_WMHI_GADGETMASK);
        return ev;
    }
    if (mid == RX_RM_OPENREQ && n && n->kind == RXK_REQUESTER) {
#ifdef PFS3_FREESTANDING
        struct EasyStruct es;
        es.es_StructSize = sizeof(es);
        es.es_Flags = 0;
        es.es_Title = (STRPTR)(n->title[0] ? n->title : "Request");
        es.es_TextFormat = (STRPTR)(n->body[0] ? n->body : "");
        es.es_GadgetFormat = (STRPTR)(n->gadgets[0] ? n->gadgets : "OK");
        return (IPTR)EasyRequestArgs(NULL, &es, NULL, NULL);
#else
        return 1;
#endif
    }
    return boopsi_do_super(cl, obj, msg);
}

struct IClass *reaction_get_class(int idx) {
    if (idx < 0 || idx >= RXK_COUNT) return NULL;
    if (!g_rx_classes[idx]) {
        const char *name = g_rx_class_names[idx];
        const char *super = (idx == RXK_WINDOW || idx == RXK_REQUESTER || idx == RXK_AREXX) ? "rootclass" :
                            (idx == RXK_BEVEL || idx == RXK_LABEL || idx == RXK_BITMAP || idx == RXK_PENMAP ||
                             idx == RXK_GLYPH || idx == RXK_DRAWLIST || idx == RXK_LED) ? "imageclass" : "gadgetclass";
        g_rx_classes[idx] = MakeClass((ClassID)name, (ClassID)super, NULL, 16, 0);
        if (g_rx_classes[idx]) {
            boopsi_set_dispatcher(g_rx_classes[idx], rx_dispatch);
            AddClass(g_rx_classes[idx]);
        }
    }
    return g_rx_classes[idx];
}

struct IClass *rx_get_window(void)        { return reaction_get_class(RXK_WINDOW); }
struct IClass *rx_get_requester(void)     { return reaction_get_class(RXK_REQUESTER); }
struct IClass *rx_get_layout(void)        { return reaction_get_class(RXK_LAYOUT); }
struct IClass *rx_get_button(void)        { return reaction_get_class(RXK_BUTTON); }
struct IClass *rx_get_string(void)        { return reaction_get_class(RXK_STRING); }
struct IClass *rx_get_checkbox(void)      { return reaction_get_class(RXK_CHECKBOX); }
struct IClass *rx_get_chooser(void)       { return reaction_get_class(RXK_CHOOSER); }
struct IClass *rx_get_listbrowser(void)   { return reaction_get_class(RXK_LISTBROWSER); }
struct IClass *rx_get_integer(void)       { return reaction_get_class(RXK_INTEGER); }
struct IClass *rx_get_clicktab(void)      { return reaction_get_class(RXK_CLICKTAB); }
struct IClass *rx_get_scroller(void)      { return reaction_get_class(RXK_SCROLLER); }
struct IClass *rx_get_slider(void)        { return reaction_get_class(RXK_SLIDER); }
struct IClass *rx_get_bevel(void)         { return reaction_get_class(RXK_BEVEL); }
struct IClass *rx_get_label(void)         { return reaction_get_class(RXK_LABEL); }
struct IClass *rx_get_bitmap(void)        { return reaction_get_class(RXK_BITMAP); }
struct IClass *rx_get_penmap(void)        { return reaction_get_class(RXK_PENMAP); }
struct IClass *rx_get_fuelgauge(void)     { return reaction_get_class(RXK_FUELGAUGE); }
struct IClass *rx_get_radiobutton(void)   { return reaction_get_class(RXK_RADIOBUTTON); }
struct IClass *rx_get_space(void)         { return reaction_get_class(RXK_SPACE); }
struct IClass *rx_get_speedbar(void)      { return reaction_get_class(RXK_SPEEDBAR); }
struct IClass *rx_get_getfile(void)       { return reaction_get_class(RXK_GETFILE); }
struct IClass *rx_get_getfont(void)       { return reaction_get_class(RXK_GETFONT); }
struct IClass *rx_get_getscreenmode(void) { return reaction_get_class(RXK_GETSCREENMODE); }
struct IClass *rx_get_texteditor(void)    { return reaction_get_class(RXK_TEXTEDITOR); }
struct IClass *rx_get_glyph(void)         { return reaction_get_class(RXK_GLYPH); }
struct IClass *rx_get_arexx(void)         { return reaction_get_class(RXK_AREXX); }
struct IClass *PAGE_GetClass(void)        { return reaction_get_class(RXK_PAGE); }

/* ==================== Auxiliary ReAction Library LVOs ==================== */
typedef struct rx_generic_node {
    struct Node node;
    ULONG       magic;
    ULONG       cols;
    Tag         tags[12];
    IPTR        vals[12];
    int         cnt;
    char        text[96];
} rx_generic_node_t;

static struct Node *rx_alloc_gen_node(ULONG magic, ULONG cols, const struct TagItem *tags) {
    rx_generic_node_t *gn = (rx_generic_node_t *)wb_zalloc(sizeof(*gn));
    if (!gn) return NULL;
    gn->magic = magic;
    gn->cols = cols;
    struct TagItem *p = (struct TagItem *)tags, *ti;
    while ((ti = NextTagItem(&p)) != NULL) {
        if (gn->cnt < 12) { gn->tags[gn->cnt] = ti->ti_Tag; gn->vals[gn->cnt] = ti->ti_Data; gn->cnt++; }
    }
    return &gn->node;
}
static void rx_free_gen_node(struct Node *n, ULONG magic) {
    rx_generic_node_t *gn = (rx_generic_node_t *)n;
    if (gn && gn->magic == magic) { gn->magic = 0; wb_free(gn); }
}
static void rx_set_gen_node(struct Node *n, const struct TagItem *tags) {
    rx_generic_node_t *gn = (rx_generic_node_t *)n;
    if (!gn || !tags) return;
    struct TagItem *p = (struct TagItem *)tags, *ti;
    while ((ti = NextTagItem(&p)) != NULL) {
        int found = 0;
        for (int i = 0; i < gn->cnt; i++) if (gn->tags[i] == ti->ti_Tag) { gn->vals[i] = ti->ti_Data; found = 1; break; }
        if (!found && gn->cnt < 12) { gn->tags[gn->cnt] = ti->ti_Tag; gn->vals[gn->cnt] = ti->ti_Data; gn->cnt++; }
    }
}
static void rx_get_gen_node(struct Node *n, const struct TagItem *tags) {
    rx_generic_node_t *gn = (rx_generic_node_t *)n;
    if (!gn || !tags) return;
    struct TagItem *p = (struct TagItem *)tags, *ti;
    while ((ti = NextTagItem(&p)) != NULL) {
        if (!ti->ti_Data) continue;
        for (int i = 0; i < gn->cnt; i++) {
            if (gn->tags[i] == ti->ti_Tag) { *(IPTR *)(uintptr_t)ti->ti_Data = gn->vals[i]; break; }
        }
    }
}

BOOL ActivateLayoutGadget(APTR g, struct Window *w, APTR r, ULONG o) { (void)g; (void)w; (void)r; (void)o; return TRUE; }
void FlushLayoutDomainCache(APTR g) { (void)g; }
BOOL RethinkLayout(APTR g, struct Window *w, APTR r, BOOL refresh) {
    (void)g; (void)r;
    if (w && refresh) {
        w->NeedsRedraw = TRUE;
#ifdef PFS3_FREESTANDING
        intuition_redraw_window(w);
#endif
    }
    return TRUE;
}
void LayoutLimits(APTR g, APTR limits, APTR font, struct Screen *scr) {
    (void)g; (void)font; (void)scr;
    if (limits) { UWORD *l = (UWORD *)limits; l[0] = 64; l[1] = 24; l[2] = 640; l[3] = 480; }
}
ULONG SetPageGadgetAttrsA(APTR g, APTR o, struct Window *w, APTR r, const struct TagItem *t) { (void)g; (void)w; (void)r; return o ? SetAttrsA(o, t) : 0U; }
void RefreshPageGadget(APTR g, APTR o, struct Window *w, APTR r) { (void)g; (void)o; (void)r; if (w) w->NeedsRedraw = TRUE; }

struct Node *AllocChooserNodeA(const struct TagItem *t) { return rx_alloc_gen_node(0x43484F4EU, 1, t); }
void FreeChooserNode(struct Node *n) { rx_free_gen_node(n, 0x43484F4EU); }
void SetChooserNodeAttrsA(struct Node *n, const struct TagItem *t) { rx_set_gen_node(n, t); }
void GetChooserNodeAttrsA(struct Node *n, const struct TagItem *t) { rx_get_gen_node(n, t); }
APTR ShowChooser(APTR o, struct Window *w, ULONG x, ULONG y) { (void)o; (void)w; (void)x; (void)y; return NULL; }
void HideChooser(APTR o, struct Window *w) { (void)o; (void)w; }

struct Node *AllocClickTabNodeA(const struct TagItem *t) { return rx_alloc_gen_node(0x43544142U, 1, t); }
void FreeClickTabNode(struct Node *n) { rx_free_gen_node(n, 0x43544142U); }
void SetClickTabNodeAttrsA(struct Node *n, const struct TagItem *t) { rx_set_gen_node(n, t); }
void GetClickTabNodeAttrsA(struct Node *n, const struct TagItem *t) { rx_get_gen_node(n, t); }

struct Node *AllocListBrowserNodeA(ULONG cols, const struct TagItem *t) { return rx_alloc_gen_node(0x4C424E44U, cols, t); }
void FreeListBrowserNode(struct Node *n) { rx_free_gen_node(n, 0x4C424E44U); }
void SetListBrowserNodeAttrsA(struct Node *n, const struct TagItem *t) { rx_set_gen_node(n, t); }
void GetListBrowserNodeAttrsA(struct Node *n, const struct TagItem *t) { rx_get_gen_node(n, t); }
void ListBrowserSelectAll(struct List *l) { (void)l; }
void ShowListBrowserNodeChildren(struct Node *n, LONG d) { (void)n; (void)d; }
void HideListBrowserNodeChildren(struct Node *n) { (void)n; }
void ShowAllListBrowserChildren(struct List *l) { (void)l; }
void HideAllListBrowserChildren(struct List *l) { (void)l; }
void FreeListBrowserList(struct List *l) {
    if (!l || !l->lh_Head) return;
    struct Node *n = l->lh_Head;
    while (n && n->ln_Succ) {
        struct Node *nx = n->ln_Succ;
        FreeListBrowserNode(n);
        n = nx;
    }
}
APTR AllocLBColumnInfoA(ULONG cols, const struct TagItem *t) { (void)t; return wb_zalloc((size_t)(cols ? cols : 1U) * 32U); }
LONG SetLBColumnInfoAttrsA(APTR ci, const struct TagItem *t) { (void)ci; (void)t; return 0; }
LONG GetLBColumnInfoAttrsA(APTR ci, const struct TagItem *t) { (void)ci; (void)t; return 0; }
void FreeLBColumnInfo(APTR ci) { if (ci) wb_free(ci); }
void ListBrowserClearAll(struct List *l) { (void)l; }

struct Node *AllocRadioButtonNodeA(ULONG cols, const struct TagItem *t) { return rx_alloc_gen_node(0x52424E44U, cols, t); }
void FreeRadioButtonNode(struct Node *n) { rx_free_gen_node(n, 0x52424E44U); }
void SetRadioButtonNodeAttrsA(struct Node *n, const struct TagItem *t) { rx_set_gen_node(n, t); }
void GetRadioButtonNodeAttrsA(struct Node *n, const struct TagItem *t) { rx_get_gen_node(n, t); }

struct Node *AllocSpeedButtonNodeA(ULONG num, const struct TagItem *t) { return rx_alloc_gen_node(0x53424E44U, num, t); }
void FreeSpeedButtonNode(struct Node *n) { rx_free_gen_node(n, 0x53424E44U); }
void SetSpeedButtonNodeAttrsA(struct Node *n, const struct TagItem *t) { rx_set_gen_node(n, t); }
void GetSpeedButtonNodeAttrsA(struct Node *n, const struct TagItem *t) { rx_get_gen_node(n, t); }

void HighlightSetFormat(APTR obj, ULONG pos, ULONG end, ULONG style) { (void)obj; (void)pos; (void)end; (void)style; }

/* ==================== Additional OS 3.2 / NDK 3.2R4 ReAction & BOOPSI Classes ==================== */
struct IClass *rx_get_datebrowser(void)    { return reaction_get_class(RXK_DATEBROWSER); }
struct IClass *rx_get_virtual(void)        { return reaction_get_class(RXK_VIRTUAL); }
struct IClass *rx_get_drawlist(void)       { return reaction_get_class(RXK_DRAWLIST); }
struct IClass *rx_get_getcolor(void)       { return reaction_get_class(RXK_GETCOLOR); }
struct IClass *rx_get_palette(void)        { return reaction_get_class(RXK_PALETTE); }
struct IClass *rx_get_sketchboard(void)    { return reaction_get_class(RXK_SKETCHBOARD); }
struct IClass *rx_get_colorwheel(void)     { return reaction_get_class(RXK_COLORWHEEL); }
struct IClass *rx_get_gradientslider(void) { return reaction_get_class(RXK_GRADIENTSLIDER); }
struct IClass *rx_get_tapedeck(void)       { return reaction_get_class(RXK_TAPEDECK); }
struct IClass *rx_get_tabs(void)           { return reaction_get_class(RXK_TABS); }
struct IClass *rx_get_listview(void)       { return reaction_get_class(RXK_LISTVIEW); }
struct IClass *rx_get_led(void)            { return reaction_get_class(RXK_LED); }

/* datebrowser.gadget Julian helpers (NDK 3.2R4: -36, -42, -48) */
LONG JulianLeapYear(LONG year) {
    if ((year % 400L) == 0L) return 1L;
    if ((year % 100L) == 0L) return 0L;
    if ((year % 4L) == 0L)   return 1L;
    return 0L;
}

UWORD JulianMonthDays(UWORD month, LONG year) {
    static const UWORD mdays[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (month < 1U || month > 12U) return 0U;
    if (month == 2U && JulianLeapYear(year)) return 29U;
    return mdays[month - 1U];
}

/* Returns 0=Sunday, 1=Monday, ..., 6=Saturday (Sakamoto's algorithm) */
UWORD JulianWeekDay(UWORD day, UWORD month, LONG year) {
    static const WORD t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    if (month < 1U || month > 12U || day < 1U || day > 31U) return 0U;
    LONG y = (month < 3U) ? (year - 1L) : year;
    LONG wd = (y + y / 4L - y / 100L + y / 400L + (LONG)t[month - 1U] + (LONG)day) % 7L;
    if (wd < 0L) wd += 7L;
    return (UWORD)wd;
}

/* virtual.gadget helpers (NDK 3.2R4: -36, -42) */
void RefreshVirtualGadget(APTR gadget, APTR obj, struct Window *win, APTR req) {
    (void)gadget; (void)obj; (void)req;
    if (win) {
        win->NeedsRedraw = TRUE;
#ifdef PFS3_FREESTANDING
        intuition_redraw_window(win);
#endif
    }
}

BOOL RethinkVirtualSize(APTR virt_obj, APTR rootlayout, APTR font, struct Screen *scr, ULONG layoutlimits) {
    (void)virt_obj; (void)rootlayout; (void)font; (void)scr; (void)layoutlimits;
    return TRUE;
}

