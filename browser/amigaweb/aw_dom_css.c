#define _GNU_SOURCE
#include "aw_common.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <lexbor/html/parser.h>
#include <lexbor/html/interfaces/document.h>
#include <lexbor/dom/interfaces/node.h>
#include <lexbor/dom/interfaces/element.h>
#include <lexbor/dom/interfaces/text.h>

/* ==================== Slab Arena ==================== */
void *aw_arena_alloc(aw_arena_t *a, size_t n) {
    if (!a || n == 0) return NULL;
    size_t aligned = (n + 3U) & ~3U;
    aw_arena_slab_t *s = a->head;
    if (!s || s->cap - s->used < aligned) {
        size_t cap = aligned > 4096U ? aligned : 4096U;
        s = (aw_arena_slab_t *)malloc(sizeof(aw_arena_slab_t) + cap);
        if (!s) return NULL;
        s->next = a->head;
        s->used = 0;
        s->cap = cap;
        a->head = s;
        a->total_bytes += sizeof(aw_arena_slab_t) + cap;
    }
    void *ptr = s->data + s->used;
    s->used += aligned;
    return ptr;
}

char *aw_arena_strdup_n(aw_arena_t *a, const char *s, size_t len) {
    if (!a || !s || len == 0) return NULL;
    char *p = (char *)aw_arena_alloc(a, len + 1U);
    if (!p) return NULL;
    memcpy(p, s, len);
    p[len] = 0;
    return p;
}

char *aw_arena_strdup(aw_arena_t *a, const char *s) {
    if (!s || !s[0]) return NULL;
    return aw_arena_strdup_n(a, s, strlen(s));
}

void aw_arena_free(aw_arena_t *a) {
    if (!a) return;
    aw_arena_slab_t *s = a->head;
    while (s) {
        aw_arena_slab_t *nx = s->next;
        free(s);
        s = nx;
    }
    a->head = NULL;
    a->total_bytes = 0;
}

/* ==================== Dynamic Tab Arrays ==================== */
static int aw_cap_nodes(aw_app_t *app) { return (app && app->max_nodes > 0) ? app->max_nodes : AW_MAX_NODES_DEF; }
static int aw_cap_rules(aw_app_t *app) { return (app && app->max_rules > 0) ? app->max_rules : AW_MAX_RULES_DEF; }
static int aw_cap_boxes(aw_app_t *app) { return (app && app->max_boxes > 0) ? app->max_boxes : AW_MAX_BOXES_DEF; }

static bool aw_ensure_nodes(aw_app_t *app, aw_tab_t *tab) {
    int limit = aw_cap_nodes(app);
    if (tab->node_count >= limit) return false;
    if (tab->node_count < tab->node_cap) return true;
    int nc = tab->node_cap ? tab->node_cap * 2 : 64;
    if (nc > limit) nc = limit;
    aw_dom_node_t *np = (aw_dom_node_t *)realloc(tab->nodes, (size_t)nc * sizeof(aw_dom_node_t));
    if (!np) return false;
    tab->nodes = np;
    tab->node_cap = nc;
    return true;
}

static bool aw_ensure_rules(aw_app_t *app, aw_tab_t *tab) {
    int limit = aw_cap_rules(app);
    if (tab->rule_count >= limit) return false;
    if (tab->rule_count < tab->rule_cap) return true;
    int nc = tab->rule_cap ? tab->rule_cap * 2 : 32;
    if (nc > limit) nc = limit;
    aw_css_rule_t *rp = (aw_css_rule_t *)realloc(tab->rules, (size_t)nc * sizeof(aw_css_rule_t));
    if (!rp) return false;
    tab->rules = rp;
    tab->rule_cap = nc;
    return true;
}

static bool aw_ensure_boxes(aw_app_t *app, aw_tab_t *tab) {
    int limit = aw_cap_boxes(app);
    if (tab->box_count >= limit) return false;
    if (tab->box_count < tab->box_cap) return true;
    int nc = tab->box_cap ? tab->box_cap * 2 : 64;
    if (nc > limit) nc = limit;
    aw_layout_box_t *bp = (aw_layout_box_t *)realloc(tab->boxes, (size_t)nc * sizeof(aw_layout_box_t));
    if (!bp) return false;
    tab->boxes = bp;
    tab->box_cap = nc;
    return true;
}

void aw_tab_shed_layout(aw_tab_t *tab) {
    if (!tab) return;
    free(tab->boxes);
    tab->boxes = NULL;
    tab->box_count = 0;
    tab->box_cap = 0;
    aw_arena_free(&tab->layout_arena);
    tab->layout_valid = false;
}

void aw_tab_clear_doc(aw_tab_t *tab) {
    if (!tab) return;
    aw_tab_shed_layout(tab);
    free(tab->nodes);
    tab->nodes = NULL;
    tab->node_count = 0;
    tab->node_cap = 0;
    free(tab->rules);
    tab->rules = NULL;
    tab->rule_count = 0;
    tab->rule_cap = 0;
    free(tab->forms);
    tab->forms = NULL;
    tab->form_count = 0;
    tab->focused_field = -1;
    aw_arena_free(&tab->doc_arena);
    tab->content_h = 0;
    tab->scroll_y = 0;
    tab->page_bg = 0xFF101C2EU;
    tab->page_fg = 0xFFE8EEF6U;
    tab->page_link = 0xFF63B3EDU;
}

void aw_tab_free_all(aw_tab_t *tab) {
    if (!tab) return;
    aw_tab_clear_doc(tab);
    if (tab->history) {
        for (int i = 0; i < tab->hist_len; i++) free(tab->history[i]);
        free(tab->history);
        tab->history = NULL;
    }
    tab->hist_len = 0;
    tab->hist_pos = 0;
    tab->hist_cap = 0;
}

/* ==================== String, Color & Charset Helpers ==================== */
static void aw_trim_inplace(char *s) {
    size_t n = strlen(s);
    while (n > 0 && isspace((unsigned char)s[n - 1])) s[--n] = 0;
    size_t i = 0;
    while (s[i] && isspace((unsigned char)s[i])) i++;
    if (i > 0) memmove(s, s + i, n - i + 1);
}

static char *aw_dup_tmp(const char *s, size_t n) {
    char *p = (char *)malloc(n + 1U);
    if (!p) return NULL;
    if (n && s) memcpy(p, s, n);
    p[n] = 0;
    return p;
}

static bool aw_color_is_light(uint32_t c) {
    uint32_t r = (c >> 16) & 255U;
    uint32_t g = (c >> 8) & 255U;
    uint32_t b = c & 255U;
    return (r * 299U + g * 587U + b * 114U) > 150000U;
}

static uint32_t aw_parse_color(const char *val, bool *ok) {
    if (ok) *ok = false;
    if (!val) return 0xFF000000U;
    char buf[64];
    snprintf(buf, sizeof(buf), "%s", val);
    aw_trim_inplace(buf);
    if (buf[0] == '#') {
        size_t hl = strlen(buf + 1);
        if (hl == 6) {
            unsigned long v = strtoul(buf + 1, NULL, 16);
            if (ok) *ok = true;
            return 0xFF000000U | (uint32_t)(v & 0xFFFFFFUL);
        } else if (hl == 3) {
            unsigned long r = strtoul((char[]){ buf[1], buf[1], 0 }, NULL, 16);
            unsigned long g = strtoul((char[]){ buf[2], buf[2], 0 }, NULL, 16);
            unsigned long b = strtoul((char[]){ buf[3], buf[3], 0 }, NULL, 16);
            if (ok) *ok = true;
            return aw_argb(255, (uint8_t)r, (uint8_t)g, (uint8_t)b);
        }
    }
    if (strncasecmp(buf, "rgb(", 4) == 0) {
        int r = 0, g = 0, b = 0;
        if (sscanf(buf + 4, "%d , %d , %d", &r, &g, &b) == 3) {
            if (r < 0) r = 0;
            if (r > 255) r = 255;
            if (g < 0) g = 0;
            if (g > 255) g = 255;
            if (b < 0) b = 0;
            if (b > 255) b = 255;
            if (ok) *ok = true;
            return aw_argb(255, (uint8_t)r, (uint8_t)g, (uint8_t)b);
        }
    }
    static const struct { const char *n; uint32_t c; } named[] = {
        { "black", 0xFF000000U }, { "white", 0xFFFFFFFFU }, { "red", 0xFFE53E3EU },
        { "green", 0xFF38A169U }, { "lime", 0xFF48BB78U },  { "blue", 0xFF3182CEU },
        { "yellow", 0xFFF6E05EU },{ "cyan", 0xFF63B3EDU },  { "gray", 0xFFA0AEC0U },
        { "grey", 0xFFA0AEC0U },  { "silver", 0xFFCBD5E0U },{ "orange", 0xFFED8936U },
        { "navy", 0xFF102A43U },  { "transparent", 0x00000000U }
    };
    for (size_t i = 0; i < sizeof(named) / sizeof(named[0]); i++) {
        if (strcasecmp(buf, named[i].n) == 0) {
            if (ok) *ok = true;
            return named[i].c;
        }
    }
    return 0xFF000000U;
}

static int16_t aw_parse_px(const char *val) {
    if (!val) return 0;
    int v = atoi(val);
    if (v < -1024) v = -1024;
    if (v > 1024) v = 1024;
    return (int16_t)v;
}

static void aw_apply_decl(aw_css_style_t *st, const char *prop, const char *val) {
    bool ok = false;
    if (strcasecmp(prop, "color") == 0) {
        uint32_t c = aw_parse_color(val, &ok);
        if (ok) { st->flags |= AW_CSS_HAS_FG; st->fg = c; }
    } else if (strcasecmp(prop, "background") == 0 || strcasecmp(prop, "background-color") == 0) {
        char tok[64];
        snprintf(tok, sizeof(tok), "%s", val);
        char *sp = strchr(tok, ' ');
        if (sp) *sp = 0;
        uint32_t c = aw_parse_color(tok, &ok);
        if (ok && (c >> 24) != 0) { st->flags |= AW_CSS_HAS_BG; st->bg = c; }
    } else if (strcasecmp(prop, "font-size") == 0) {
        int16_t px = aw_parse_px(val);
        if (px >= 8 && px <= 48) st->font_size = px;
    } else if (strcasecmp(prop, "font-weight") == 0) {
        if (strcasecmp(val, "bold") == 0 || atoi(val) >= 600) st->flags |= AW_CSS_BOLD;
        else st->flags &= (uint16_t)~AW_CSS_BOLD;
    } else if (strcasecmp(prop, "font-style") == 0) {
        if (strcasecmp(val, "italic") == 0) st->flags |= AW_CSS_ITALIC;
    } else if (strcasecmp(prop, "font-family") == 0) {
        if (strcasestr(val, "mono") || strcasestr(val, "courier")) st->flags |= AW_CSS_MONO;
    } else if (strcasecmp(prop, "text-align") == 0) {
        if (strcasecmp(val, "center") == 0) { st->flags |= AW_CSS_ALIGN_CENTER; st->flags &= (uint16_t)~AW_CSS_ALIGN_RIGHT; }
        else if (strcasecmp(val, "right") == 0) { st->flags |= AW_CSS_ALIGN_RIGHT; st->flags &= (uint16_t)~AW_CSS_ALIGN_CENTER; }
        else if (strcasecmp(val, "left") == 0) { st->flags &= (uint16_t)~(AW_CSS_ALIGN_CENTER | AW_CSS_ALIGN_RIGHT); }
    } else if (strcasecmp(prop, "margin") == 0) {
        int16_t m = aw_parse_px(val);
        st->margin_top = st->margin_bottom = m;
        st->margin_left = st->margin_right = m;
    } else if (strcasecmp(prop, "margin-top") == 0) {
        st->margin_top = aw_parse_px(val);
    } else if (strcasecmp(prop, "margin-bottom") == 0) {
        st->margin_bottom = aw_parse_px(val);
    } else if (strcasecmp(prop, "padding") == 0) {
        int16_t p = aw_parse_px(val);
        st->pad_top = st->pad_bottom = p;
        st->pad_left = st->pad_right = p;
    } else if (strcasecmp(prop, "padding-bottom") == 0) {
        st->pad_bottom = aw_parse_px(val);
    } else if (strcasecmp(prop, "border") == 0 || strcasecmp(prop, "border-bottom") == 0) {
        int16_t bw = aw_parse_px(val);
        if (bw <= 0) bw = 1;
        const char *hp = strchr(val, '#');
        uint32_t c = hp ? aw_parse_color(hp, &ok) : 0xFF3C6EA8U;
        if (!ok && hp) c = 0xFF3C6EA8U;
        st->flags |= AW_CSS_HAS_BORDER;
        st->border_w = bw;
        st->border_color = c;
    } else if (strcasecmp(prop, "display") == 0) {
        if (strcasecmp(val, "none") == 0) st->flags |= AW_CSS_DISPLAY_NONE;
        else if (strcasecmp(val, "block") == 0) st->flags |= AW_CSS_IS_BLOCK;
        else if (strcasecmp(val, "inline") == 0) st->flags &= (uint16_t)~AW_CSS_IS_BLOCK;
    }
}

/* Transcode ISO-8859-1 / Windows-1252 subset to UTF-8 if needed */
static char *aw_latin1_to_utf8(const char *src, size_t len, size_t *out_len) {
    size_t extra = 0;
    for (size_t i = 0; i < len; i++) {
        if ((unsigned char)src[i] >= 0x80U) extra++;
    }
    if (extra == 0) return NULL;
    char *dst = (char *)malloc(len + extra + 1U);
    if (!dst) return NULL;
    size_t o = 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)src[i];
        if (c < 0x80U) dst[o++] = (char)c;
        else {
            dst[o++] = (char)(0xC0U | (c >> 6));
            dst[o++] = (char)(0x80U | (c & 0x3FU));
        }
    }
    dst[o] = 0;
    if (out_len) *out_len = o;
    return dst;
}

/* ==================== Fast FNV-1a Hash Helpers ==================== */
static uint32_t aw_hash_cs(const char *s) {
    uint32_t h = 2166136261U;
    if (!s) return 0;
    while (*s) {
        h ^= (uint32_t)(unsigned char)*s++;
        h *= 16777619U;
    }
    return h;
}

static uint32_t aw_hash_ci(const char *s) {
    uint32_t h = 2166136261U;
    if (!s) return 0;
    while (*s) {
        unsigned char c = (unsigned char)*s++;
        if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + 32);
        h ^= (uint32_t)c;
        h *= 16777619U;
    }
    return h;
}

static void aw_parse_decls(aw_css_style_t *st, const char *decls, size_t len) {
    char stack_buf[512];
    char *copy = (len < sizeof(stack_buf)) ? stack_buf : aw_dup_tmp(decls, len);
    if (!copy) return;
    if (copy == stack_buf) {
        if (len && decls) memcpy(copy, decls, len);
        copy[len] = 0;
    }
    char *save = NULL;
    char *tok = strtok_r(copy, ";", &save);
    while (tok) {
        char *col = strchr(tok, ':');
        if (col) {
            *col = 0;
            char *k = tok;
            char *v = col + 1;
            aw_trim_inplace(k);
            aw_trim_inplace(v);
            if (k[0] && v[0]) aw_apply_decl(st, k, v);
        }
        tok = strtok_r(NULL, ";", &save);
    }
    if (copy != stack_buf) free(copy);
}

void aw_css_parse_sheet(aw_app_t *app, aw_tab_t *tab, const char *css, size_t len) {
    if (!tab || !css || len == 0) return;
    int limit = aw_cap_rules(app);
    size_t i = 0;
    while (i < len && tab->rule_count < limit) {
        if (i + 1 < len && css[i] == '/' && css[i + 1] == '*') {
            i += 2;
            while (i + 1 < len && !(css[i] == '*' && css[i + 1] == '/')) i++;
            i += 2;
            continue;
        }
        const char *ob = (const char *)memchr(css + i, '{', len - i);
        if (!ob) break;
        size_t sel_len = (size_t)(ob - (css + i));
        const char *cb = (const char *)memchr(ob + 1, '}', len - (size_t)(ob + 1 - css));
        if (!cb) break;
        size_t body_len = (size_t)(cb - (ob + 1));

        char *sels = aw_dup_tmp(css + i, sel_len);
        if (sels) {
            char *save = NULL;
            char *sel = strtok_r(sels, ",", &save);
            while (sel && tab->rule_count < limit) {
                aw_trim_inplace(sel);
                if (sel[0] && aw_ensure_rules(app, tab)) {
                    aw_css_rule_t *r = &tab->rules[tab->rule_count++];
                    memset(r, 0, sizeof(*r));
                    r->selector = aw_arena_strdup(&tab->doc_arena, sel);
                    if (sel[0] == '#') {
                        r->sel_kind = AW_SEL_ID;
                        r->sel_hash = aw_hash_cs(sel + 1);
                    } else if (sel[0] == '.') {
                        r->sel_kind = AW_SEL_CLASS;
                        r->sel_hash = aw_hash_cs(sel + 1);
                    } else {
                        r->sel_kind = AW_SEL_TAG;
                        r->sel_hash = aw_hash_ci(sel);
                    }
                    aw_parse_decls(&r->st, ob + 1, body_len);
                }
                sel = strtok_r(NULL, ",", &save);
            }
            free(sels);
        }
        i = (size_t)(cb + 1 - css);
    }
}

static bool aw_is_block_tag(const char *tag) {
    static const char *const blks[] = {
        "html", "body", "div", "p", "h1", "h2", "h3", "h4", "h5", "h6",
        "section", "article", "header", "footer", "main", "nav", "ul", "ol",
        "li", "pre", "blockquote", "form", "table", "tr", "hr", "br", "svg", "img",
        "center"
    };
    if (!tag) return false;
    for (size_t i = 0; i < sizeof(blks) / sizeof(blks[0]); i++) {
        if (strcasecmp(tag, blks[i]) == 0) return true;
    }
    return false;
}

static const char *aw_node_get_attr_arena(aw_tab_t *tab, lxb_dom_element_t *el, const char *name) {
    size_t vlen = 0;
    const lxb_char_t *v = lxb_dom_element_get_attribute(el, (const lxb_char_t *)name, strlen(name), &vlen);
    if (!v || vlen == 0) return NULL;
    if (vlen > 1024U) vlen = 1024U;
    return aw_arena_strdup_n(&tab->doc_arena, (const char *)v, vlen);
}

static int aw_add_dom_node(aw_app_t *app, aw_tab_t *tab, int parent, bool is_text, const char *tag) {
    if (!aw_ensure_nodes(app, tab)) return -1;
    int idx = tab->node_count++;
    aw_dom_node_t *n = &tab->nodes[idx];
    memset(n, 0, sizeof(*n));
    n->id_num = (int16_t)idx;
    n->parent = (int16_t)parent;
    n->first_child = -1;
    n->next_sibling = -1;
    n->is_text = is_text ? 1U : 0U;
    n->tag = aw_arena_strdup(&tab->doc_arena, tag ? tag : "");
    n->tag_hash = (!is_text && n->tag) ? aw_hash_ci(n->tag) : 0U;
    if (!is_text && tag && aw_is_block_tag(tag)) n->comp.flags |= AW_CSS_IS_BLOCK;
    if (parent >= 0) {
        aw_dom_node_t *p = &tab->nodes[parent];
        if (p->first_child < 0) {
            p->first_child = (int16_t)idx;
        } else {
            int s = p->first_child;
            while (tab->nodes[s].next_sibling >= 0) s = tab->nodes[s].next_sibling;
            tab->nodes[s].next_sibling = (int16_t)idx;
        }
    }
    return idx;
}

typedef struct aw_parse_ctx {
    aw_app_t   *app;
    aw_tab_t   *tab;
    const char *raw_html;
    size_t      raw_len;
    size_t      svg_cursor;
    int         cur_form_node;
    char        cur_form_action[AW_MAX_URL];
    char        cur_form_method[8];
} aw_parse_ctx_t;

static int aw_register_form_field(aw_parse_ctx_t *pc, int node_idx, const char *tag,
                                  const char *name, const char *val, const char *itype) {
    aw_tab_t *tab = pc->tab;
    if (pc->cur_form_node < 0) return -1;
    if (!tab->forms) {
        tab->forms = (aw_form_field_t *)calloc(AW_MAX_FORM_FIELDS, sizeof(aw_form_field_t));
        if (!tab->forms) return -1;
    }
    if (tab->form_count >= AW_MAX_FORM_FIELDS) return -1;
    int fi = tab->form_count++;
    aw_form_field_t *ff = &tab->forms[fi];
    memset(ff, 0, sizeof(*ff));
    ff->form_node = (int16_t)pc->cur_form_node;
    ff->field_node = (int16_t)node_idx;
    snprintf(ff->action, sizeof(ff->action), "%s", pc->cur_form_action);
    snprintf(ff->method, sizeof(ff->method), "%s", pc->cur_form_method[0] ? pc->cur_form_method : "GET");
    snprintf(ff->name, sizeof(ff->name), "%s", name ? name : "");
    snprintf(ff->value, sizeof(ff->value), "%s", val ? val : "");
    snprintf(ff->input_type, sizeof(ff->input_type), "%s", itype && itype[0] ? itype : "text");
    if (strcasecmp(tag, "button") == 0 ||
        strcasecmp(ff->input_type, "submit") == 0 ||
        strcasecmp(ff->input_type, "button") == 0) {
        ff->is_submit = true;
    }
    if (strcasecmp(ff->input_type, "password") == 0) {
        ff->is_password = true;
    }
    return fi;
}

static void aw_walk_lexbor(aw_parse_ctx_t *pc, lxb_dom_node_t *ln, int parent) {
    aw_app_t *app = pc->app;
    aw_tab_t *tab = pc->tab;
    for (lxb_dom_node_t *ch = ln->first_child; ch; ch = ch->next) {
        if (ch->type == LXB_DOM_NODE_TYPE_TEXT) {
            size_t tlen = 0;
            const lxb_char_t *t = lxb_dom_node_text_content(ch, &tlen);
            if (t && tlen > 0) {
                if (parent >= 0 && tab->nodes[parent].tag &&
                    strcasecmp(tab->nodes[parent].tag, "style") == 0) {
                    continue; /* Already parsed into tab->rules; save DOM slots */
                }
                bool in_pre = (parent >= 0 && tab->nodes[parent].tag &&
                               (strcasecmp(tab->nodes[parent].tag, "pre") == 0 ||
                                strcasecmp(tab->nodes[parent].tag, "script") == 0));
                if (!in_pre) {
                    bool all_ws = true;
                    for (size_t k = 0; k < tlen; k++) {
                        if (!isspace((unsigned char)t[k])) { all_ws = false; break; }
                    }
                    if (all_ws) continue;
                }
                int idx = aw_add_dom_node(app, tab, parent, true, "#text");
                if (idx >= 0) {
                    tab->nodes[idx].text = aw_arena_strdup_n(&tab->doc_arena, (const char *)t, tlen);
                    tab->nodes[idx].text_len = (uint32_t)tlen;
                }
            }
        } else if (ch->type == LXB_DOM_NODE_TYPE_ELEMENT) {
            lxb_dom_element_t *el = lxb_dom_interface_element(ch);
            size_t nlen = 0;
            const lxb_char_t *nm = lxb_dom_element_local_name(el, &nlen);
            char tag[24] = "";
            if (nm && nlen > 0) {
                size_t k = nlen < sizeof(tag) - 1 ? nlen : sizeof(tag) - 1;
                memcpy(tag, nm, k);
                tag[k] = 0;
            }
            /* Skip non-visual metadata tags to maximize DOM capacity for content */
            if (strcasecmp(tag, "meta") == 0 || strcasecmp(tag, "noscript") == 0) continue;

            int idx = aw_add_dom_node(app, tab, parent, false, tag);
            if (idx < 0) continue;
            aw_dom_node_t *dn = &tab->nodes[idx];
            dn->id_attr     = aw_node_get_attr_arena(tab, el, "id");
            dn->id_hash     = dn->id_attr ? aw_hash_cs(dn->id_attr) : 0U;
            dn->class_attr  = aw_node_get_attr_arena(tab, el, "class");
            dn->href        = aw_node_get_attr_arena(tab, el, "href");
            dn->src         = aw_node_get_attr_arena(tab, el, "src");
            dn->alt         = aw_node_get_attr_arena(tab, el, "alt");
            dn->style_attr  = aw_node_get_attr_arena(tab, el, "style");
            dn->script_type = aw_node_get_attr_arena(tab, el, "type");
            dn->bgcolor     = aw_node_get_attr_arena(tab, el, "bgcolor");
            dn->align_attr  = aw_node_get_attr_arena(tab, el, "align");
            dn->name_attr   = aw_node_get_attr_arena(tab, el, "name");
            dn->value_attr  = aw_node_get_attr_arena(tab, el, "value");
            dn->action_attr = aw_node_get_attr_arena(tab, el, "action");
            const char *cs = aw_node_get_attr_arena(tab, el, "colspan");
            if (cs) {
                int cv = atoi(cs);
                dn->colspan = (cv > 1 && cv <= 32) ? (uint8_t)cv : 1U;
            }

            if (strcasecmp(tag, "body") == 0) {
                bool ok = false;
                if (dn->bgcolor) {
                    uint32_t c = aw_parse_color(dn->bgcolor, &ok);
                    if (ok && (c >> 24) != 0) tab->page_bg = c;
                }
                const char *txc = aw_node_get_attr_arena(tab, el, "text");
                if (txc) {
                    uint32_t c = aw_parse_color(txc, &ok);
                    if (ok) tab->page_fg = c;
                } else if (aw_color_is_light(tab->page_bg)) {
                    tab->page_fg = 0xFF1A202CU;
                }
                const char *lkc = aw_node_get_attr_arena(tab, el, "link");
                if (lkc) {
                    uint32_t c = aw_parse_color(lkc, &ok);
                    if (ok) tab->page_link = c;
                } else if (aw_color_is_light(tab->page_bg)) {
                    tab->page_link = 0xFF1A0DABU;
                }
            } else if (strcasecmp(tag, "title") == 0) {
                size_t tl = 0;
                const lxb_char_t *tv = lxb_dom_node_text_content(ch, &tl);
                if (tv && tl > 0) {
                    size_t k = tl < sizeof(tab->title) - 1 ? tl : sizeof(tab->title) - 1;
                    memcpy(tab->title, tv, k);
                    tab->title[k] = 0;
                    aw_trim_inplace(tab->title);
                }
            } else if (strcasecmp(tag, "style") == 0) {
                size_t sl = 0;
                const lxb_char_t *sv = lxb_dom_node_text_content(ch, &sl);
                if (sv && sl > 0) aw_css_parse_sheet(app, tab, (const char *)sv, sl);
                continue;
            } else if (strcasecmp(tag, "link") == 0 && dn->href && dn->href[0]) {
                size_t rlen = 0;
                const lxb_char_t *rv = lxb_dom_element_get_attribute(el, (const lxb_char_t *)"rel", 3, &rlen);
                if (rv && rlen == 10 && strncasecmp((const char *)rv, "stylesheet", 10) == 0) {
                    char full[AW_MAX_URL];
                    aw_resolve_url(tab->url, dn->href, full, sizeof(full));
                    aw_net_resp_t resp;
                    if (aw_net_fetch(app, full, "GET", NULL, 0, &resp) == 0 && resp.body) {
                        aw_css_parse_sheet(app, tab, (const char *)resp.body, resp.body_len);
                    }
                    aw_net_resp_free(&resp);
                }
                continue;
            } else if (strcasecmp(tag, "form") == 0) {
                int saved_fn = pc->cur_form_node;
                char saved_act[AW_MAX_URL];
                char saved_meth[8];
                snprintf(saved_act, sizeof(saved_act), "%s", pc->cur_form_action);
                snprintf(saved_meth, sizeof(saved_meth), "%s", pc->cur_form_method);
                pc->cur_form_node = idx;
                snprintf(pc->cur_form_action, sizeof(pc->cur_form_action), "%s", dn->action_attr ? dn->action_attr : "");
                size_t mlen = 0;
                const lxb_char_t *mv = lxb_dom_element_get_attribute(el, (const lxb_char_t *)"method", 6, &mlen);
                if (mv && mlen == 4 && strncasecmp((const char *)mv, "POST", 4) == 0) {
                    strcpy(pc->cur_form_method, "POST");
                } else {
                    strcpy(pc->cur_form_method, "GET");
                }
                aw_walk_lexbor(pc, ch, idx);
                pc->cur_form_node = saved_fn;
                snprintf(pc->cur_form_action, sizeof(pc->cur_form_action), "%s", saved_act);
                snprintf(pc->cur_form_method, sizeof(pc->cur_form_method), "%s", saved_meth);
                continue;
            } else if (strcasecmp(tag, "input") == 0 || strcasecmp(tag, "button") == 0) {
                aw_register_form_field(pc, idx, tag, dn->name_attr, dn->value_attr, dn->script_type);
            } else if (strcasecmp(tag, "textarea") == 0) {
                int fi = aw_register_form_field(pc, idx, tag, dn->name_attr, dn->value_attr, "textarea");
                aw_walk_lexbor(pc, ch, idx);
                if (fi >= 0 && tab->forms && !tab->forms[fi].value[0]) {
                    aw_dom_get_text(tab, idx, tab->forms[fi].value, sizeof(tab->forms[fi].value));
                }
                continue;
            } else if (strcasecmp(tag, "select") == 0) {
                int fi = aw_register_form_field(pc, idx, tag, dn->name_attr, "", "select");
                aw_walk_lexbor(pc, ch, idx);
                if (fi >= 0 && tab->forms) {
                    bool found_sel = false;
                    char first_val[192] = "";
                    for (lxb_dom_node_t *opt = ch->first_child; opt; opt = opt->next) {
                        if (opt->type != LXB_DOM_NODE_TYPE_ELEMENT) continue;
                        lxb_dom_element_t *oel = lxb_dom_interface_element(opt);
                        size_t onl = 0;
                        const lxb_char_t *onm = lxb_dom_element_local_name(oel, &onl);
                        if (!onm || onl != 6 || strncasecmp((const char *)onm, "option", 6) != 0) continue;
                        size_t ovl = 0, osl = 0, otl = 0;
                        const lxb_char_t *ov = lxb_dom_element_get_attribute(oel, (const lxb_char_t *)"value", 5, &ovl);
                        const lxb_char_t *os = lxb_dom_element_get_attribute(oel, (const lxb_char_t *)"selected", 8, &osl);
                        char val_buf[192] = "";
                        if (ov && ovl > 0) {
                            size_t cpy = ovl < sizeof(val_buf) - 1 ? ovl : sizeof(val_buf) - 1;
                            memcpy(val_buf, ov, cpy);
                            val_buf[cpy] = 0;
                        } else {
                            const lxb_char_t *ot = lxb_dom_node_text_content(opt, &otl);
                            if (ot && otl > 0) {
                                size_t cpy = otl < sizeof(val_buf) - 1 ? otl : sizeof(val_buf) - 1;
                                memcpy(val_buf, ot, cpy);
                                val_buf[cpy] = 0;
                            }
                        }
                        if (!first_val[0] && val_buf[0]) snprintf(first_val, sizeof(first_val), "%s", val_buf);
                        if (os != NULL) {
                            snprintf(tab->forms[fi].value, sizeof(tab->forms[fi].value), "%s", val_buf);
                            found_sel = true;
                            break;
                        }
                    }
                    if (!found_sel && first_val[0]) {
                        snprintf(tab->forms[fi].value, sizeof(tab->forms[fi].value), "%s", first_val);
                    }
                }
                continue;
            } else if (strcasecmp(tag, "svg") == 0) {
                if (pc->raw_html && pc->svg_cursor < pc->raw_len) {
                    const char *sp = strcasestr(pc->raw_html + pc->svg_cursor, "<svg");
                    const char *ep = sp ? strcasestr(sp, "</svg>") : NULL;
                    if (sp && ep) {
                        size_t sl = (size_t)((ep + 6) - sp);
                        if (sl <= 16384U) {
                            tab->nodes[idx].text = aw_arena_strdup_n(&tab->doc_arena, sp, sl);
                            tab->nodes[idx].text_len = (uint32_t)sl;
                        }
                        pc->svg_cursor = (size_t)((ep + 6) - pc->raw_html);
                    }
                }
                continue;
            }
            aw_walk_lexbor(pc, ch, idx);
        }
    }
}

int aw_dom_parse_html_cs(aw_app_t *app, aw_tab_t *tab, const char *html, size_t len, const char *content_type) {
    aw_tab_clear_doc(tab);
    snprintf(tab->title, sizeof(tab->title), "AmigaWeb");

    char *conv = NULL;
    const char *src = html ? html : "";
    size_t slen = len;
    if (content_type && (strcasestr(content_type, "iso-8859") ||
                         strcasestr(content_type, "latin1") ||
                         strcasestr(content_type, "windows-1252"))) {
        size_t cl = 0;
        conv = aw_latin1_to_utf8(src, slen, &cl);
        if (conv) { src = conv; slen = cl; }
    }

    lxb_html_document_t *doc = lxb_html_document_create();
    if (!doc) { free(conv); return -1; }
    lxb_status_t st = lxb_html_document_parse(doc, (const lxb_char_t *)src, slen);
    if (st != LXB_STATUS_OK) {
        lxb_html_document_destroy(doc);
        free(conv);
        return -1;
    }
    int root = aw_add_dom_node(app, tab, -1, false, "document");
    aw_parse_ctx_t pc;
    memset(&pc, 0, sizeof(pc));
    pc.app = app;
    pc.tab = tab;
    pc.raw_html = src;
    pc.raw_len = slen;
    pc.cur_form_node = -1;
    aw_walk_lexbor(&pc, lxb_dom_interface_node(doc), root);
    lxb_html_document_destroy(doc);
    free(conv);
    return 0;
}

int aw_dom_parse_html(aw_app_t *app, aw_tab_t *tab, const char *html, size_t len) {
    return aw_dom_parse_html_cs(app, tab, html, len, NULL);
}

int aw_dom_find_by_id(aw_tab_t *tab, const char *id) {
    if (!tab || !id || !id[0]) return -1;
    uint32_t h = aw_hash_cs(id);
    for (int i = 0; i < tab->node_count; i++) {
        if (!tab->nodes[i].is_text && tab->nodes[i].id_hash == h &&
            tab->nodes[i].id_attr && strcmp(tab->nodes[i].id_attr, id) == 0) return i;
    }
    return -1;
}

int aw_dom_find_selector(aw_tab_t *tab, const char *sel) {
    if (!tab || !sel || !sel[0]) return -1;
    if (sel[0] == '#') return aw_dom_find_by_id(tab, sel + 1);
    uint32_t th = (sel[0] != '.') ? aw_hash_ci(sel) : 0U;
    for (int i = 0; i < tab->node_count; i++) {
        aw_dom_node_t *n = &tab->nodes[i];
        if (n->is_text) continue;
        if (sel[0] == '.') {
            if (n->class_attr && strstr(n->class_attr, sel + 1)) return i;
        } else if (n->tag_hash == th && n->tag && strcasecmp(n->tag, sel) == 0) {
            return i;
        }
    }
    return -1;
}

void aw_dom_set_text(aw_tab_t *tab, int node_idx, const char *text) {
    if (!tab || node_idx < 0 || node_idx >= tab->node_count) return;
    const char *s = text ? text : "";
    size_t sl = strlen(s);
    aw_dom_node_t *n = &tab->nodes[node_idx];
    if (n->is_text) {
        n->text = aw_arena_strdup_n(&tab->doc_arena, s, sl);
        n->text_len = (uint32_t)sl;
        return;
    }
    if (n->first_child >= 0 && tab->nodes[n->first_child].is_text) {
        aw_dom_node_t *c = &tab->nodes[n->first_child];
        c->text = aw_arena_strdup_n(&tab->doc_arena, s, sl);
        c->text_len = (uint32_t)sl;
        c->next_sibling = -1;
    } else {
        int c = aw_add_dom_node(NULL, tab, node_idx, true, "#text");
        if (c >= 0) {
            tab->nodes[c].text = aw_arena_strdup_n(&tab->doc_arena, s, sl);
            tab->nodes[c].text_len = (uint32_t)sl;
            tab->nodes[node_idx].first_child = (int16_t)c;
        }
    }
}

static void aw_dom_get_text_rec(aw_tab_t *tab, int node_idx, char *out, size_t *pos, size_t cap) {
    if (node_idx < 0 || node_idx >= tab->node_count || *pos + 1U >= cap) return;
    aw_dom_node_t *n = &tab->nodes[node_idx];
    if (!n->is_text && n->tag &&
        (strcasecmp(n->tag, "script") == 0 || strcasecmp(n->tag, "style") == 0)) {
        return;
    }
    if (n->is_text && n->text) {
        size_t avail = cap - 1U - *pos;
        size_t tl = n->text_len ? (size_t)n->text_len : strlen(n->text);
        if (tl > avail) tl = avail;
        if (tl > 0) {
            memcpy(out + *pos, n->text, tl);
            *pos += tl;
            out[*pos] = 0;
        }
        return;
    }
    for (int c = n->first_child; c >= 0 && *pos + 1U < cap; c = tab->nodes[c].next_sibling) {
        size_t before = *pos;
        aw_dom_get_text_rec(tab, c, out, pos, cap);
        if (*pos > before && tab->nodes[c].next_sibling >= 0 && !tab->nodes[c].is_text &&
            *pos + 1U < cap && out[*pos - 1] != ' ' && out[*pos - 1] != '\n') {
            out[(*pos)++] = ' ';
            out[*pos] = 0;
        }
    }
}

void aw_dom_get_text(aw_tab_t *tab, int node_idx, char *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = 0;
    if (!tab || node_idx < 0 || node_idx >= tab->node_count) return;
    size_t pos = 0;
    aw_dom_get_text_rec(tab, node_idx, out, &pos, cap);
}

static bool aw_rule_matches(const aw_dom_node_t *n, const aw_css_rule_t *r) {
    if (n->is_text || !r || !r->selector || !r->selector[0]) return false;
    if (r->sel_kind == AW_SEL_ID) {
        return n->id_hash == r->sel_hash && n->id_attr && strcmp(n->id_attr, r->selector + 1) == 0;
    }
    if (r->sel_kind == AW_SEL_CLASS) {
        if (!n->class_attr) return false;
        const char *p = strstr(n->class_attr, r->selector + 1);
        if (!p) return false;
        size_t sl = strlen(r->selector + 1);
        return (p == n->class_attr || isspace((unsigned char)p[-1])) &&
               (p[sl] == 0 || isspace((unsigned char)p[sl]));
    }
    return n->tag_hash == r->sel_hash && n->tag && strcasecmp(n->tag, r->selector) == 0;
}

static void aw_merge_style(aw_css_style_t *dst, const aw_css_style_t *src) {
    if (src->flags & AW_CSS_HAS_BG)     { dst->flags |= AW_CSS_HAS_BG; dst->bg = src->bg; }
    if (src->flags & AW_CSS_HAS_FG)     { dst->flags |= AW_CSS_HAS_FG; dst->fg = src->fg; }
    if (src->flags & AW_CSS_HAS_BORDER) {
        dst->flags |= AW_CSS_HAS_BORDER;
        dst->border_color = src->border_color;
        dst->border_w = src->border_w;
    }
    if (src->font_size) dst->font_size = src->font_size;
    if (src->flags & AW_CSS_BOLD)         dst->flags |= AW_CSS_BOLD;
    if (src->flags & AW_CSS_ITALIC)       dst->flags |= AW_CSS_ITALIC;
    if (src->flags & AW_CSS_MONO)         dst->flags |= AW_CSS_MONO;
    if (src->flags & AW_CSS_DISPLAY_NONE) dst->flags |= AW_CSS_DISPLAY_NONE;
    if (src->flags & AW_CSS_ALIGN_CENTER) dst->flags |= AW_CSS_ALIGN_CENTER;
    if (src->flags & AW_CSS_ALIGN_RIGHT)  dst->flags |= AW_CSS_ALIGN_RIGHT;
    if (src->margin_top)    dst->margin_top = src->margin_top;
    if (src->margin_bottom) dst->margin_bottom = src->margin_bottom;
    if (src->margin_left)   dst->margin_left = src->margin_left;
    if (src->margin_right)  dst->margin_right = src->margin_right;
    if (src->pad_top)       dst->pad_top = src->pad_top;
    if (src->pad_bottom)    dst->pad_bottom = src->pad_bottom;
    if (src->pad_left)      dst->pad_left = src->pad_left;
    if (src->pad_right)     dst->pad_right = src->pad_right;
}

static bool aw_is_spacer_img(const char *src) {
    if (!src) return true;
    return (strcasestr(src, "pix.gif") != NULL ||
            strcasestr(src, "blank.gif") != NULL ||
            strcasestr(src, "spacer.gif") != NULL ||
            strcasestr(src, "clear.gif") != NULL ||
            strncasecmp(src, "data:", 5) == 0);
}

static int aw_load_img_cached(aw_app_t *app, aw_tab_t *tab, const char *key,
                              const uint8_t *raw_svg, size_t svg_len, int *img_fetches) {
    if (!app || !key || !key[0]) return -1;
    if (!raw_svg && aw_is_spacer_img(key)) return -1;
    int hit = aw_img_cache_get(app, key);
    if (hit >= 0) return hit;
    int max_imgs = app->max_page_imgs > 0 ? app->max_page_imgs : 20;
    if (!raw_svg && img_fetches && *img_fetches >= max_imgs) return -1;
    uint32_t *argb = NULL;
    int iw = 0, ih = 0;
    if (raw_svg && svg_len > 0) {
        if (aw_decode_svg_bytes((const char *)raw_svg, &argb, &iw, &ih) != 0) return -1;
    } else {
        if (img_fetches) (*img_fetches)++;
        char full[AW_MAX_URL];
        aw_resolve_url(tab->url, key, full, sizeof(full));
        aw_net_resp_t resp;
        if (aw_net_fetch(app, full, "GET", NULL, 0, &resp) != 0 || !resp.body) {
            aw_net_resp_free(&resp);
            return -1;
        }
        int rc = aw_decode_image_bytes(resp.body, resp.body_len, key, &argb, &iw, &ih);
        aw_net_resp_free(&resp);
        if (rc != 0) return -1;
    }
    return aw_img_cache_put(app, key, argb, iw, ih);
}

static int aw_find_form_field(aw_tab_t *tab, int node_idx) {
    if (!tab || !tab->forms) return -1;
    for (int i = 0; i < tab->form_count; i++) {
        if (tab->forms[i].field_node == node_idx) return i;
    }
    return -1;
}

typedef struct aw_lay_ctx {
    aw_app_t *app;
    aw_tab_t *tab;
    int view_w;
    int cur_y;
    int img_fetches;
    bool light_page;
} aw_lay_ctx_t;

static bool aw_has_block_or_ctrl(aw_tab_t *t, int nidx, int depth) {
    if (depth > 5) return false;
    aw_dom_node_t *n = &t->nodes[nidx];
    for (int c = n->first_child; c >= 0; c = t->nodes[c].next_sibling) {
        aw_dom_node_t *cn = &t->nodes[c];
        if (cn->is_text || !cn->tag) continue;
        if (aw_is_block_tag(cn->tag) ||
            strcasecmp(cn->tag, "input") == 0 ||
            strcasecmp(cn->tag, "button") == 0 ||
            strcasecmp(cn->tag, "textarea") == 0 ||
            strcasecmp(cn->tag, "select") == 0 ||
            strcasecmp(cn->tag, "img") == 0 ||
            strcasecmp(cn->tag, "svg") == 0) {
            return true;
        }
        if (aw_has_block_or_ctrl(t, c, depth + 1)) return true;
    }
    return false;
}

static void aw_layout_node(aw_lay_ctx_t *lc, int nidx, int x, int w,
                           uint32_t inh_fg, int inh_fs, bool inh_bold, bool inh_mono,
                           bool inh_center, const char *inh_href) {
    aw_tab_t *t = lc->tab;
    aw_dom_node_t *n = &t->nodes[nidx];
    if (n->is_text || !n->tag) return;
    const char *tag = n->tag;
    if (strcasecmp(tag, "head") == 0 || strcasecmp(tag, "script") == 0 ||
        strcasecmp(tag, "style") == 0 || strcasecmp(tag, "title") == 0 ||
        strcasecmp(tag, "meta") == 0 || strcasecmp(tag, "link") == 0) return;

    aw_css_style_t st;
    memset(&st, 0, sizeof(st));
    if (aw_is_block_tag(tag)) st.flags |= AW_CSS_IS_BLOCK;
    if (strcasecmp(tag, "center") == 0) st.flags |= AW_CSS_ALIGN_CENTER;
    if (strcasecmp(tag, "h1") == 0) { st.font_size = 20; st.flags |= AW_CSS_BOLD; st.margin_bottom = 8; }
    else if (strcasecmp(tag, "h2") == 0) { st.font_size = 16; st.flags |= AW_CSS_BOLD; st.margin_bottom = 6; }
    else if (strcasecmp(tag, "h3") == 0 || strcasecmp(tag, "h4") == 0) { st.font_size = 14; st.flags |= AW_CSS_BOLD; st.margin_bottom = 4; }
    else if (strcasecmp(tag, "p") == 0) { st.margin_bottom = 6; }
    else if (strcasecmp(tag, "a") == 0) { st.flags |= AW_CSS_HAS_FG; st.fg = t->page_link; }
    else if (strcasecmp(tag, "pre") == 0 || strcasecmp(tag, "code") == 0) {
        st.flags |= AW_CSS_MONO;
        if (strcasecmp(tag, "pre") == 0) { st.margin_bottom = 6; st.font_size = 12; }
    } else if (strcasecmp(tag, "blockquote") == 0) {
        st.pad_left = 10; st.margin_bottom = 6; st.flags |= AW_CSS_HAS_BORDER; st.border_w = 2; st.border_color = 0xFF4A5568U;
    } else if (strcasecmp(tag, "hr") == 0) {
        if (aw_ensure_boxes(lc->app, t)) {
            aw_layout_box_t *b = &t->boxes[t->box_count++];
            memset(b, 0, sizeof(*b));
            b->x = x; b->y = lc->cur_y + 4; b->w = w; b->h = 1;
            b->flags = AW_BOX_HAS_BG; b->bg = lc->light_page ? 0xFFCBD5E0U : 0xFF4A5568U; b->node_idx = (int16_t)nidx;
        }
        lc->cur_y += 10;
        return;
    } else if (strcasecmp(tag, "br") == 0) {
        lc->cur_y += inh_fs > 0 ? inh_fs : 12;
        return;
    } else if (strcasecmp(tag, "tr") == 0) {
        st.margin_bottom = 1;
    }

    for (int r = 0; r < t->rule_count; r++) {
        if (aw_rule_matches(n, &t->rules[r])) aw_merge_style(&st, &t->rules[r].st);
    }
    if (n->bgcolor && n->bgcolor[0]) {
        bool ok = false;
        uint32_t bgc = aw_parse_color(n->bgcolor, &ok);
        if (ok && (bgc >> 24) != 0) { st.flags |= AW_CSS_HAS_BG; st.bg = bgc; }
    }
    if (n->align_attr && n->align_attr[0]) {
        if (strcasecmp(n->align_attr, "center") == 0) st.flags |= AW_CSS_ALIGN_CENTER;
        else if (strcasecmp(n->align_attr, "right") == 0) st.flags |= AW_CSS_ALIGN_RIGHT;
    }
    if (n->style_attr && n->style_attr[0]) aw_parse_decls(&st, n->style_attr, strlen(n->style_attr));
    n->comp = st;
    if (st.flags & AW_CSS_DISPLAY_NONE) return;

    uint32_t fg = (st.flags & AW_CSS_HAS_FG) ? st.fg : inh_fg;
    int fs = st.font_size ? st.font_size : inh_fs;
    if (lc->app && lc->app->zoom_pct > 0 && lc->app->zoom_pct != 100) {
        fs = (fs * lc->app->zoom_pct) / 100;
        if (fs < 9) fs = 9;
        if (fs > 28) fs = 28;
    }
    bool bold = ((st.flags & AW_CSS_BOLD) != 0) || inh_bold;
    bool mono = ((st.flags & AW_CSS_MONO) != 0) || inh_mono;
    bool centered = ((st.flags & AW_CSS_ALIGN_CENTER) != 0) || inh_center;
    const char *href = (strcasecmp(tag, "a") == 0 && n->href && n->href[0]) ? n->href : inh_href;

    /* Form controls (<input>, <button>, <textarea>, <select>) */
    if (strcasecmp(tag, "input") == 0 || strcasecmp(tag, "button") == 0 ||
        strcasecmp(tag, "textarea") == 0 || strcasecmp(tag, "select") == 0) {
        int fi = aw_find_form_field(t, nidx);
        if (fi >= 0) {
            aw_form_field_t *ff = &t->forms[fi];
            if (strcasecmp(ff->input_type, "hidden") == 0) return;
            if (aw_ensure_boxes(lc->app, t)) {
                aw_layout_box_t *b = &t->boxes[t->box_count++];
                memset(b, 0, sizeof(*b));
                if (ff->is_submit) {
                    char lbl[64];
                    if (ff->value[0]) snprintf(lbl, sizeof(lbl), "%.63s", ff->value);
                    else aw_dom_get_text(t, nidx, lbl, sizeof(lbl));
                    if (!lbl[0]) strcpy(lbl, "Search");
                    int bw = (int)strlen(lbl) * 8 + 24;
                    if (bw < 72) bw = 72;
                    if (bw > w) bw = w;
                    b->x = centered ? x + (w - bw) / 2 : x;
                    b->y = lc->cur_y + 4;
                    b->w = bw; b->h = 26;
                    b->flags = AW_BOX_IS_BUTTON | AW_BOX_HAS_BG | AW_BOX_HAS_BORDER;
                    b->bg = lc->light_page ? 0xFFF2F2F2U : 0xFF2B6CB0U;
                    b->border_color = lc->light_page ? 0xFFD0D7DEU : 0xFF63B3EDU;
                    b->border_w = 1;
                    b->fg = lc->light_page ? 0xFF1F2328U : 0xFFFFFFFFU;
                    b->font_size = 12;
                    b->img_idx = (int16_t)fi;
                    b->node_idx = (int16_t)nidx;
                    b->text = aw_arena_strdup(&t->layout_arena, lbl);
                    lc->cur_y = b->y + b->h + 6;
                } else {
                    int iw = w > 380 ? 380 : w;
                    int ih = (strcasecmp(tag, "textarea") == 0) ? 48 : 28;
                    b->x = centered ? x + (w - iw) / 2 : x;
                    b->y = lc->cur_y + 4;
                    b->w = iw; b->h = ih;
                    b->flags = AW_BOX_IS_INPUT | AW_BOX_HAS_BG | AW_BOX_HAS_BORDER;
                    b->bg = 0xFFFFFFFFU;
                    b->border_color = 0xFF718096U;
                    b->border_w = 1;
                    b->fg = 0xFF1A202CU;
                    b->font_size = 13;
                    b->img_idx = (int16_t)fi;
                    b->node_idx = (int16_t)nidx;
                    lc->cur_y = b->y + b->h + 6;
                }
            }
        }
        return;
    }

    if (strcasecmp(tag, "svg") == 0 && n->text && n->text_len > 0) {
        if (aw_ensure_boxes(lc->app, t)) {
            char key[64];
            snprintf(key, sizeof(key), "inline_svg_%.40s_%d", t->url[0] ? t->url : "tab", nidx);
            int im = aw_load_img_cached(lc->app, t, key, (const uint8_t *)n->text, n->text_len, &lc->img_fetches);
            if (im >= 0) {
                aw_layout_box_t *b = &t->boxes[t->box_count++];
                memset(b, 0, sizeof(*b));
                int iw = lc->app->img_cache[im].w;
                b->x = centered && iw < w ? x + (w - iw) / 2 : x;
                b->y = lc->cur_y + 4;
                b->w = iw; b->h = lc->app->img_cache[im].h;
                b->flags = AW_BOX_IS_IMAGE; b->img_idx = (int16_t)im; b->node_idx = (int16_t)nidx;
                lc->cur_y = b->y + b->h + 8;
            }
        }
        return;
    }

    if (strcasecmp(tag, "img") == 0 && n->src && n->src[0]) {
        if (aw_is_spacer_img(n->src)) return;
        int im = aw_load_img_cached(lc->app, t, n->src, NULL, 0, &lc->img_fetches);
        if (im >= 0 && aw_ensure_boxes(lc->app, t)) {
            aw_layout_box_t *b = &t->boxes[t->box_count++];
            memset(b, 0, sizeof(*b));
            int iw = lc->app->img_cache[im].w;
            b->x = centered && iw < w ? x + (w - iw) / 2 : x;
            b->y = lc->cur_y + 4;
            b->w = iw; b->h = lc->app->img_cache[im].h;
            b->flags = AW_BOX_IS_IMAGE; b->img_idx = (int16_t)im; b->node_idx = (int16_t)nidx;
            lc->cur_y = b->y + b->h + 8;
        } else if (n->alt && n->alt[0] && aw_ensure_boxes(lc->app, t)) {
            aw_layout_box_t *b = &t->boxes[t->box_count++];
            memset(b, 0, sizeof(*b));
            b->x = x; b->y = lc->cur_y + 4; b->w = w; b->h = 20;
            b->fg = fg; b->font_size = (uint8_t)fs;
            b->flags = centered ? AW_BOX_CENTER : 0;
            b->text = aw_arena_strdup(&t->layout_arena, n->alt);
            lc->cur_y += 24;
        }
        return;
    }

    lc->cur_y += st.margin_top;
    int box_idx = -1;
    int start_y = lc->cur_y;
    if (((st.flags & AW_CSS_HAS_BG) || (st.flags & AW_CSS_HAS_BORDER)) && aw_ensure_boxes(lc->app, t)) {
        box_idx = t->box_count++;
        aw_layout_box_t *b = &t->boxes[box_idx];
        memset(b, 0, sizeof(*b));
        b->x = x; b->y = start_y; b->w = w; b->h = 20;
        if (st.flags & AW_CSS_HAS_BG)     { b->flags |= AW_BOX_HAS_BG; b->bg = st.bg; }
        if (st.flags & AW_CSS_HAS_BORDER) { b->flags |= AW_BOX_HAS_BORDER; b->border_color = st.border_color; b->border_w = (uint8_t)st.border_w; }
        b->node_idx = (int16_t)nidx;
    }

    int ix = x + st.pad_left;
    int iw = w - st.pad_left - st.pad_right;
    if (iw < 40) iw = 40;
    lc->cur_y += st.pad_top;

    /* Real horizontal multi-column layout for <tr> table rows */
    if (strcasecmp(tag, "tr") == 0) {
        int cols = 0;
        int total_span = 0;
        for (int c = n->first_child; c >= 0; c = t->nodes[c].next_sibling) {
            if (!t->nodes[c].is_text && t->nodes[c].tag &&
                (strcasecmp(t->nodes[c].tag, "td") == 0 || strcasecmp(t->nodes[c].tag, "th") == 0)) {
                cols++;
                total_span += t->nodes[c].colspan > 0 ? t->nodes[c].colspan : 1;
            }
        }
        if (cols > 0) {
            if (total_span < cols) total_span = cols;
            bool row_has_form = false;
            for (int c = n->first_child; c >= 0; c = t->nodes[c].next_sibling) {
                aw_dom_node_t *cn = &t->nodes[c];
                for (int gc = cn->first_child; gc >= 0; gc = t->nodes[gc].next_sibling) {
                    if (!t->nodes[gc].is_text && t->nodes[gc].tag &&
                        (strcasecmp(t->nodes[gc].tag, "input") == 0 ||
                         strcasecmp(t->nodes[gc].tag, "button") == 0 ||
                         strcasecmp(t->nodes[gc].tag, "form") == 0 ||
                         strcasecmp(t->nodes[gc].tag, "table") == 0)) {
                        row_has_form = true; break;
                    }
                }
            }
            if (row_has_form) {
                /* Recurse normally when table row contains forms or nested tables (e.g. Google/Aminet) */
                for (int c = n->first_child; c >= 0; c = t->nodes[c].next_sibling) {
                    aw_layout_node(lc, c, ix, iw, fg, fs, bold, mono, centered, href);
                }
            } else {
                int unit_w = iw / total_span;
                if (unit_w < 32) unit_w = 32;
                int cur_x = ix;
                int row_max_h = fs + 8;
                int row_y = lc->cur_y;
                uint32_t row_bg = 0;
                bool has_row_bg = false;
                if (st.flags & AW_CSS_HAS_BG) { row_bg = st.bg; has_row_bg = true; }
                uint32_t row_fg = (has_row_bg && aw_color_is_light(row_bg)) ? 0xFF1A202CU : fg;
                uint32_t row_lk = (has_row_bg && aw_color_is_light(row_bg)) ? 0xFF1A0DABU : t->page_link;

                for (int c = n->first_child; c >= 0; c = t->nodes[c].next_sibling) {
                    aw_dom_node_t *cn = &t->nodes[c];
                    if (cn->is_text || !cn->tag ||
                        (strcasecmp(cn->tag, "td") != 0 && strcasecmp(cn->tag, "th") != 0)) continue;
                    int sp = cn->colspan > 0 ? cn->colspan : 1;
                    int cw = sp * unit_w;
                    if (cur_x + cw > ix + iw) cw = ix + iw - cur_x;
                    if (cw < 24) cw = 24;

                    char cell_txt[512] = "";
                    aw_dom_get_text(t, c, cell_txt, sizeof(cell_txt));
                    aw_trim_inplace(cell_txt);
                    const char *cell_href = NULL;
                    for (int gc = cn->first_child; gc >= 0; gc = t->nodes[gc].next_sibling) {
                        if (!t->nodes[gc].is_text && t->nodes[gc].tag &&
                            strcasecmp(t->nodes[gc].tag, "a") == 0 && t->nodes[gc].href) {
                            cell_href = t->nodes[gc].href;
                            break;
                        }
                    }
                    uint32_t cbg = row_bg;
                    bool has_cbg = has_row_bg;
                    if (cn->bgcolor) {
                        bool ok = false;
                        uint32_t parsed = aw_parse_color(cn->bgcolor, &ok);
                        if (ok && (parsed >> 24) != 0) { cbg = parsed; has_cbg = true; }
                    }
                    uint32_t cfg = (has_cbg && aw_color_is_light(cbg)) ? 0xFF1A202CU : row_fg;
                    uint32_t clk = (has_cbg && aw_color_is_light(cbg)) ? 0xFF1A0DABU : row_lk;

                    int char_w = (fs * 62) / 100;
                    if (char_w < 6) char_w = 6;
                    int mc = (cw - 6) / char_w;
                    if (mc < 6) mc = 6;
                    int lines = cell_txt[0] ? (((int)strlen(cell_txt) + mc - 1) / mc) : 1;
                    if (lines > 4) lines = 4;
                    int ch = lines * (fs + 4) + 4;
                    if (ch > row_max_h) row_max_h = ch;

                    if (aw_ensure_boxes(lc->app, t)) {
                        aw_layout_box_t *b = &t->boxes[t->box_count++];
                        memset(b, 0, sizeof(*b));
                        b->x = cur_x; b->y = row_y; b->w = cw - 1; b->h = ch;
                        if (has_cbg) { b->flags |= AW_BOX_HAS_BG; b->bg = cbg; }
                        b->fg = cell_href ? clk : cfg;
                        b->font_size = (uint8_t)fs;
                        b->node_idx = (int16_t)c;
                        if (strcasecmp(cn->tag, "th") == 0) b->flags |= AW_BOX_BOLD;
                        if (cn->align_attr && strcasecmp(cn->align_attr, "center") == 0) b->flags |= AW_BOX_CENTER;
                        if (cn->align_attr && strcasecmp(cn->align_attr, "right") == 0) b->flags |= AW_BOX_RIGHT;
                        if (cell_txt[0]) b->text = aw_arena_strdup(&t->layout_arena, cell_txt);
                        if (cell_href) { b->flags |= AW_BOX_IS_LINK; b->href = aw_arena_strdup(&t->layout_arena, cell_href); }
                    }
                    cur_x += cw;
                }
                lc->cur_y = row_y + row_max_h + 1;
            }
            lc->cur_y += st.pad_bottom;
            if (box_idx >= 0) {
                t->boxes[box_idx].h = lc->cur_y - start_y;
                if (t->boxes[box_idx].h < 18) t->boxes[box_idx].h = 18;
            }
            lc->cur_y += st.margin_bottom;
            return;
        }
    }

    bool has_block_child = aw_has_block_or_ctrl(t, nidx, 0);

    bool is_pre = (strcasecmp(tag, "pre") == 0);
    if (!has_block_child && (strcasecmp(tag, "p") == 0 || strcasecmp(tag, "h1") == 0 ||
        strcasecmp(tag, "h2") == 0 || strcasecmp(tag, "h3") == 0 || strcasecmp(tag, "h4") == 0 ||
        strcasecmp(tag, "li") == 0 || strcasecmp(tag, "a") == 0 || is_pre ||
        strcasecmp(tag, "div") == 0 || strcasecmp(tag, "span") == 0 ||
        strcasecmp(tag, "blockquote") == 0 || strcasecmp(tag, "td") == 0 || strcasecmp(tag, "th") == 0 ||
        strcasecmp(tag, "center") == 0 || strcasecmp(tag, "font") == 0)) {
        char txt[2048] = "";
        aw_dom_get_text(t, nidx, txt, sizeof(txt));
        char norm[2048];
        size_t o = 0;
        if (is_pre) {
            for (size_t i = 0; txt[i] && o + 1 < sizeof(norm); i++) {
                if (txt[i] != '\r') norm[o++] = txt[i];
            }
            norm[o] = 0;
        } else {
            if (strcasecmp(tag, "li") == 0) { norm[o++] = '-'; norm[o++] = ' '; }
            bool sp = (o > 0);
            for (size_t i = 0; txt[i] && o + 1 < sizeof(norm); i++) {
                if (isspace((unsigned char)txt[i])) {
                    if (!sp) { norm[o++] = ' '; sp = true; }
                } else {
                    norm[o++] = txt[i];
                    sp = false;
                }
            }
            while (o > 0 && norm[o - 1] == ' ') o--;
            norm[o] = 0;
        }
        if (norm[0] && aw_ensure_boxes(lc->app, t)) {
            int cw = fs > 0 ? (fs * (mono ? 62 : 64)) / 100 : 8;
            if (cw < 6) cw = 6;
            int max_chars = iw / cw;
            if (max_chars < 16) max_chars = 16;
            int lh = fs + 5;
            int lines = 1;
            if (is_pre) {
                int col = 0;
                lines = 1;
                for (size_t i = 0; norm[i]; i++) {
                    if (norm[i] == '\n') { lines++; col = 0; }
                    else if (++col >= max_chars) { lines++; col = 0; }
                }
                if (lines > 40) lines = 40;
            } else {
                lines = ((int)strlen(norm) + max_chars - 1) / max_chars;
                if (lines < 1) lines = 1;
            }
            aw_layout_box_t *b = &t->boxes[t->box_count++];
            memset(b, 0, sizeof(*b));
            b->x = ix; b->y = lc->cur_y; b->w = iw; b->h = lines * lh + 2;
            b->fg = fg; b->font_size = (uint8_t)fs;
            if (bold) b->flags |= AW_BOX_BOLD;
            if (mono) b->flags |= AW_BOX_MONO;
            if (centered) b->flags |= AW_BOX_CENTER;
            if (st.flags & AW_CSS_ALIGN_RIGHT) b->flags |= AW_BOX_RIGHT;
            b->node_idx = (int16_t)nidx;
            b->text = aw_arena_strdup(&t->layout_arena, norm);
            if (href && href[0]) {
                b->flags |= AW_BOX_IS_LINK;
                b->href = aw_arena_strdup(&t->layout_arena, href);
            }
            lc->cur_y += b->h + 2;
        }
    } else {
        for (int c = n->first_child; c >= 0; c = t->nodes[c].next_sibling) {
            aw_layout_node(lc, c, ix, iw, fg, fs, bold, mono, centered, href);
        }
    }

    lc->cur_y += st.pad_bottom;
    if (box_idx >= 0) {
        t->boxes[box_idx].h = lc->cur_y - start_y;
        if (t->boxes[box_idx].h < 18) t->boxes[box_idx].h = 18;
    }
    lc->cur_y += st.margin_bottom;
}

void aw_layout_tab(aw_app_t *app, aw_tab_t *tab, int view_w) {
    if (!tab) return;
    aw_tab_shed_layout(tab);
    if (tab->node_count <= 0) return;
    uint32_t bg = tab->page_bg ? tab->page_bg : 0xFF101C2EU;
    uint32_t fg = tab->page_fg ? tab->page_fg : 0xFFE8EEF6U;
    for (int r = 0; r < tab->rule_count; r++) {
        if (tab->rules[r].selector && strcasecmp(tab->rules[r].selector, "body") == 0) {
            if (tab->rules[r].st.flags & AW_CSS_HAS_BG) bg = tab->rules[r].st.bg;
            if (tab->rules[r].st.flags & AW_CSS_HAS_FG) fg = tab->rules[r].st.fg;
        }
    }
    bool light = aw_color_is_light(bg);
    if (light && fg == 0xFFE8EEF6U) fg = 0xFF1A202CU;
    if (light && tab->page_link == 0xFF63B3EDU) tab->page_link = 0xFF1A0DABU;
    tab->page_bg = bg;
    tab->page_fg = fg;

    if (aw_ensure_boxes(app, tab)) {
        aw_layout_box_t *bb = &tab->boxes[tab->box_count++];
        memset(bb, 0, sizeof(*bb));
        bb->x = 0; bb->y = 0; bb->w = view_w; bb->h = 4096;
        bb->flags = AW_BOX_HAS_BG; bb->bg = bg; bb->node_idx = 0;
    }
    aw_lay_ctx_t lc = { app, tab, view_w, 10, 0, light };
    aw_layout_node(&lc, 0, 14, view_w - 28, fg, 13, false, false, false, NULL);
    tab->content_h = lc.cur_y + 24;
    if (tab->box_count > 0 && tab->boxes[0].node_idx == 0) {
        tab->boxes[0].h = tab->content_h > 4096 ? tab->content_h : 4096;
    }
    tab->layout_valid = true;
}

void aw_dom_dump(aw_tab_t *tab) {
    if (!tab) return;
    printf("=== DOM DUMP: %s (title='%s', nodes=%d, rules=%d, forms=%d) ===\n",
           tab->url, tab->title, tab->node_count, tab->rule_count, tab->form_count);
    for (int i = 0; i < tab->node_count; i++) {
        aw_dom_node_t *n = &tab->nodes[i];
        if (!n->is_text && n->tag &&
            ((n->id_attr && n->id_attr[0]) || strcasecmp(n->tag, "h1") == 0 ||
             strcasecmp(n->tag, "p") == 0 || strcasecmp(n->tag, "title") == 0 ||
             strcasecmp(n->tag, "a") == 0 || strcasecmp(n->tag, "td") == 0)) {
            char txt[256];
            aw_dom_get_text(tab, i, txt, sizeof(txt));
            aw_trim_inplace(txt);
            if (txt[0]) {
                printf("  <%s%s%s> %s\n", n->tag,
                       (n->id_attr && n->id_attr[0]) ? " id=" : "",
                       (n->id_attr && n->id_attr[0]) ? n->id_attr : "", txt);
            }
        }
    }
}
