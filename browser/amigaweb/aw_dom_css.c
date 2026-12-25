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

static char *aw_strdup_n(const char *s, size_t n) {
    char *p = (char *)malloc(n + 1);
    if (!p) return NULL;
    if (n && s) memcpy(p, s, n);
    p[n] = 0;
    return p;
}

static void aw_trim_inplace(char *s) {
    size_t n = strlen(s);
    while (n > 0 && isspace((unsigned char)s[n - 1])) s[--n] = 0;
    size_t i = 0;
    while (s[i] && isspace((unsigned char)s[i])) i++;
    if (i > 0) memmove(s, s + i, n - i + 1);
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
        { "grey", 0xFFA0AEC0U },  { "orange", 0xFFED8936U },{ "navy", 0xFF102A43U },
        { "transparent", 0x00000000U }
    };
    for (size_t i = 0; i < sizeof(named) / sizeof(named[0]); i++) {
        if (strcasecmp(buf, named[i].n) == 0) {
            if (ok) *ok = true;
            return named[i].c;
        }
    }
    return 0xFF000000U;
}

static int aw_parse_px(const char *val) {
    if (!val) return 0;
    return atoi(val);
}

static void aw_apply_decl(aw_css_style_t *st, const char *prop, const char *val) {
    bool ok = false;
    if (strcasecmp(prop, "color") == 0) {
        uint32_t c = aw_parse_color(val, &ok);
        if (ok) { st->has_fg = true; st->fg = c; }
    } else if (strcasecmp(prop, "background") == 0 || strcasecmp(prop, "background-color") == 0) {
        char tok[64];
        snprintf(tok, sizeof(tok), "%s", val);
        char *sp = strchr(tok, ' ');
        if (sp) *sp = 0;
        uint32_t c = aw_parse_color(tok, &ok);
        if (ok && (c >> 24) != 0) { st->has_bg = true; st->bg = c; }
    } else if (strcasecmp(prop, "font-size") == 0) {
        int px = aw_parse_px(val);
        if (px >= 8 && px <= 48) st->font_size = px;
    } else if (strcasecmp(prop, "font-weight") == 0) {
        st->bold = (strcasecmp(val, "bold") == 0 || atoi(val) >= 600);
    } else if (strcasecmp(prop, "font-style") == 0) {
        st->italic = (strcasecmp(val, "italic") == 0);
    } else if (strcasecmp(prop, "margin") == 0) {
        int m = aw_parse_px(val);
        st->margin_top = st->margin_bottom = m;
        st->margin_left = st->margin_right = m;
    } else if (strcasecmp(prop, "margin-top") == 0) {
        st->margin_top = aw_parse_px(val);
    } else if (strcasecmp(prop, "margin-bottom") == 0) {
        st->margin_bottom = aw_parse_px(val);
    } else if (strcasecmp(prop, "padding") == 0) {
        int p = aw_parse_px(val);
        st->pad_top = st->pad_bottom = p;
        st->pad_left = st->pad_right = p;
    } else if (strcasecmp(prop, "padding-bottom") == 0) {
        st->pad_bottom = aw_parse_px(val);
    } else if (strcasecmp(prop, "border") == 0 || strcasecmp(prop, "border-bottom") == 0) {
        int bw = aw_parse_px(val);
        if (bw <= 0) bw = 1;
        const char *hp = strchr(val, '#');
        uint32_t c = hp ? aw_parse_color(hp, &ok) : 0xFF3C6EA8U;
        if (!ok && hp) c = 0xFF3C6EA8U;
        st->has_border = true;
        st->border_w = bw;
        st->border_color = c;
    } else if (strcasecmp(prop, "display") == 0) {
        if (strcasecmp(val, "none") == 0) st->display_none = true;
        else if (strcasecmp(val, "block") == 0) st->is_block = true;
        else if (strcasecmp(val, "inline") == 0) st->is_block = false;
    }
}

static void aw_parse_decls(aw_css_style_t *st, const char *decls, size_t len) {
    char *copy = aw_strdup_n(decls, len);
    if (!copy) return;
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
    free(copy);
}

void aw_css_parse_sheet(aw_tab_t *tab, const char *css, size_t len) {
    if (!tab || !css || len == 0) return;
    size_t i = 0;
    while (i < len && tab->rule_count < AW_MAX_RULES) {
        /* Skip comments */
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

        char *sels = aw_strdup_n(css + i, sel_len);
        if (sels) {
            char *save = NULL;
            char *sel = strtok_r(sels, ",", &save);
            while (sel && tab->rule_count < AW_MAX_RULES) {
                aw_trim_inplace(sel);
                if (sel[0]) {
                    aw_css_rule_t *r = &tab->rules[tab->rule_count++];
                    memset(r, 0, sizeof(*r));
                    snprintf(r->selector, sizeof(r->selector), "%s", sel);
                    aw_parse_decls(&r->st, ob + 1, body_len);
                }
                sel = strtok_r(NULL, ",", &save);
            }
            free(sels);
        }
        i = (size_t)(cb + 1 - css);
    }
}

void aw_tab_clear_doc(aw_tab_t *tab) {
    if (!tab) return;
    free(tab->raw_html);
    tab->raw_html = NULL;
    tab->raw_len = 0;
    for (int i = 0; i < tab->node_count; i++) {
        free(tab->nodes[i].text);
        tab->nodes[i].text = NULL;
    }
    tab->node_count = 0;
    tab->rule_count = 0;
    tab->box_count = 0;
    for (int i = 0; i < tab->image_count; i++) {
        free(tab->images[i].argb);
        tab->images[i].argb = NULL;
    }
    tab->image_count = 0;
    tab->content_h = 0;
    tab->scroll_y = 0;
}

static bool aw_is_block_tag(const char *tag) {
    static const char *const blks[] = {
        "html", "body", "div", "p", "h1", "h2", "h3", "h4", "h5", "h6",
        "section", "article", "header", "footer", "main", "nav", "ul", "ol",
        "li", "pre", "blockquote", "form", "table", "tr", "hr", "br", "svg", "img"
    };
    for (size_t i = 0; i < sizeof(blks) / sizeof(blks[0]); i++) {
        if (strcasecmp(tag, blks[i]) == 0) return true;
    }
    return false;
}

static void aw_node_get_attr(lxb_dom_element_t *el, const char *name, char *out, size_t cap) {
    out[0] = 0;
    size_t vlen = 0;
    const lxb_char_t *v = lxb_dom_element_get_attribute(el, (const lxb_char_t *)name, strlen(name), &vlen);
    if (v && vlen > 0) {
        size_t n = vlen < cap - 1 ? vlen : cap - 1;
        memcpy(out, v, n);
        out[n] = 0;
    }
}

static int aw_add_dom_node(aw_tab_t *tab, int parent, bool is_text, const char *tag) {
    if (tab->node_count >= AW_MAX_DOM_NODES) return -1;
    int idx = tab->node_count++;
    aw_dom_node_t *n = &tab->nodes[idx];
    memset(n, 0, sizeof(*n));
    n->id_num = idx;
    n->parent = parent;
    n->first_child = -1;
    n->next_sibling = -1;
    n->is_text = is_text;
    snprintf(n->tag, sizeof(n->tag), "%s", tag ? tag : "");
    if (!is_text && tag) n->comp.is_block = aw_is_block_tag(tag);
    if (parent >= 0) {
        aw_dom_node_t *p = &tab->nodes[parent];
        if (p->first_child < 0) {
            p->first_child = idx;
        } else {
            int s = p->first_child;
            while (tab->nodes[s].next_sibling >= 0) s = tab->nodes[s].next_sibling;
            tab->nodes[s].next_sibling = idx;
        }
    }
    return idx;
}

static void aw_walk_lexbor(aw_app_t *app, aw_tab_t *tab, lxb_dom_node_t *ln, int parent) {
    for (lxb_dom_node_t *ch = ln->first_child; ch; ch = ch->next) {
        if (ch->type == LXB_DOM_NODE_TYPE_TEXT) {
            size_t tlen = 0;
            const lxb_char_t *t = lxb_dom_node_text_content(ch, &tlen);
            if (t && tlen > 0) {
                int idx = aw_add_dom_node(tab, parent, true, "#text");
                if (idx >= 0) {
                    tab->nodes[idx].text = aw_strdup_n((const char *)t, tlen);
                    tab->nodes[idx].text_len = tlen;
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
            int idx = aw_add_dom_node(tab, parent, false, tag);
            if (idx < 0) continue;
            aw_dom_node_t *dn = &tab->nodes[idx];
            aw_node_get_attr(el, "id", dn->id_attr, sizeof(dn->id_attr));
            aw_node_get_attr(el, "class", dn->class_attr, sizeof(dn->class_attr));
            aw_node_get_attr(el, "href", dn->href, sizeof(dn->href));
            aw_node_get_attr(el, "src", dn->src, sizeof(dn->src));
            aw_node_get_attr(el, "style", dn->style_attr, sizeof(dn->style_attr));
            aw_node_get_attr(el, "type", dn->script_type, sizeof(dn->script_type));

            if (strcasecmp(tag, "title") == 0) {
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
                if (sv && sl > 0) aw_css_parse_sheet(tab, (const char *)sv, sl);
            } else if (strcasecmp(tag, "link") == 0 && dn->href[0]) {
                char rel[32];
                aw_node_get_attr(el, "rel", rel, sizeof(rel));
                if (strcasecmp(rel, "stylesheet") == 0) {
                    char full[AW_MAX_URL];
                    aw_resolve_url(tab->url, dn->href, full, sizeof(full));
                    aw_net_resp_t resp;
                    if (aw_net_fetch(app, full, "GET", NULL, 0, &resp) == 0 && resp.body) {
                        aw_css_parse_sheet(tab, (const char *)resp.body, resp.body_len);
                    }
                    aw_net_resp_free(&resp);
                }
            } else if (strcasecmp(tag, "svg") == 0) {
                /* Preserve raw SVG slice from raw_html for NanoSVG rasterizer */
                if (tab->raw_html) {
                    const char *sp = strcasestr(tab->raw_html, "<svg");
                    const char *ep = sp ? strcasestr(sp, "</svg>") : NULL;
                    if (sp && ep) {
                        size_t sl = (size_t)((ep + 6) - sp);
                        dn->text = aw_strdup_n(sp, sl);
                        dn->text_len = sl;
                    }
                }
                continue;
            }
            aw_walk_lexbor(app, tab, ch, idx);
        }
    }
}

int aw_dom_parse_html(aw_app_t *app, aw_tab_t *tab, const char *html, size_t len) {
    aw_tab_clear_doc(tab);
    tab->raw_html = aw_strdup_n(html ? html : "", len);
    tab->raw_len = len;
    snprintf(tab->title, sizeof(tab->title), "AmigaWeb");

    lxb_html_document_t *doc = lxb_html_document_create();
    if (!doc) return -1;
    lxb_status_t st = lxb_html_document_parse(doc, (const lxb_char_t *)(html ? html : ""), len);
    if (st != LXB_STATUS_OK) {
        lxb_html_document_destroy(doc);
        return -1;
    }
    int root = aw_add_dom_node(tab, -1, false, "document");
    aw_walk_lexbor(app, tab, lxb_dom_interface_node(doc), root);
    lxb_html_document_destroy(doc);
    return 0;
}

int aw_dom_find_by_id(aw_tab_t *tab, const char *id) {
    if (!tab || !id || !id[0]) return -1;
    for (int i = 0; i < tab->node_count; i++) {
        if (!tab->nodes[i].is_text && strcmp(tab->nodes[i].id_attr, id) == 0) return i;
    }
    return -1;
}

int aw_dom_find_selector(aw_tab_t *tab, const char *sel) {
    if (!tab || !sel || !sel[0]) return -1;
    if (sel[0] == '#') return aw_dom_find_by_id(tab, sel + 1);
    for (int i = 0; i < tab->node_count; i++) {
        aw_dom_node_t *n = &tab->nodes[i];
        if (n->is_text) continue;
        if (sel[0] == '.') {
            if (strstr(n->class_attr, sel + 1)) return i;
        } else if (strcasecmp(n->tag, sel) == 0) {
            return i;
        }
    }
    return -1;
}

void aw_dom_set_text(aw_tab_t *tab, int node_idx, const char *text) {
    if (!tab || node_idx < 0 || node_idx >= tab->node_count) return;
    aw_dom_node_t *n = &tab->nodes[node_idx];
    if (n->is_text) {
        free(n->text);
        n->text = aw_strdup_n(text ? text : "", text ? strlen(text) : 0);
        n->text_len = text ? strlen(text) : 0;
        return;
    }
    if (n->first_child >= 0 && tab->nodes[n->first_child].is_text) {
        aw_dom_node_t *c = &tab->nodes[n->first_child];
        free(c->text);
        c->text = aw_strdup_n(text ? text : "", text ? strlen(text) : 0);
        c->text_len = text ? strlen(text) : 0;
        c->next_sibling = -1;
    } else {
        int c = aw_add_dom_node(tab, node_idx, true, "#text");
        if (c >= 0) {
            tab->nodes[c].text = aw_strdup_n(text ? text : "", text ? strlen(text) : 0);
            tab->nodes[c].text_len = text ? strlen(text) : 0;
            n->first_child = c;
        }
    }
}

void aw_dom_get_text(aw_tab_t *tab, int node_idx, char *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = 0;
    if (!tab || node_idx < 0 || node_idx >= tab->node_count) return;
    aw_dom_node_t *n = &tab->nodes[node_idx];
    if (n->is_text && n->text) {
        strncat(out, n->text, cap - 1 - strlen(out));
        return;
    }
    for (int c = n->first_child; c >= 0; c = tab->nodes[c].next_sibling) {
        aw_dom_get_text(tab, c, out, cap);
    }
}

static bool aw_sel_matches(const aw_dom_node_t *n, const char *sel) {
    if (n->is_text) return false;
    if (sel[0] == '#') return strcmp(n->id_attr, sel + 1) == 0;
    if (sel[0] == '.') {
        const char *p = strstr(n->class_attr, sel + 1);
        if (!p) return false;
        size_t sl = strlen(sel + 1);
        return (p == n->class_attr || isspace((unsigned char)p[-1])) &&
               (p[sl] == 0 || isspace((unsigned char)p[sl]));
    }
    return strcasecmp(n->tag, sel) == 0;
}

static void aw_merge_style(aw_css_style_t *dst, const aw_css_style_t *src) {
    if (src->has_bg) { dst->has_bg = true; dst->bg = src->bg; }
    if (src->has_fg) { dst->has_fg = true; dst->fg = src->fg; }
    if (src->has_border) {
        dst->has_border = true;
        dst->border_color = src->border_color;
        dst->border_w = src->border_w;
    }
    if (src->font_size) dst->font_size = src->font_size;
    if (src->bold) dst->bold = true;
    if (src->italic) dst->italic = true;
    if (src->margin_top) dst->margin_top = src->margin_top;
    if (src->margin_bottom) dst->margin_bottom = src->margin_bottom;
    if (src->margin_left) dst->margin_left = src->margin_left;
    if (src->margin_right) dst->margin_right = src->margin_right;
    if (src->pad_top) dst->pad_top = src->pad_top;
    if (src->pad_bottom) dst->pad_bottom = src->pad_bottom;
    if (src->pad_left) dst->pad_left = src->pad_left;
    if (src->pad_right) dst->pad_right = src->pad_right;
    if (src->display_none) dst->display_none = true;
}

static int aw_load_img_cached(aw_app_t *app, aw_tab_t *tab, const char *key,
                              const uint8_t *raw_svg, size_t svg_len) {
    for (int i = 0; i < tab->image_count; i++) {
        if (strcmp(tab->images[i].url, key) == 0) return i;
    }
    if (tab->image_count >= AW_MAX_IMAGES) return -1;
    uint32_t *argb = NULL;
    int iw = 0, ih = 0;
    if (raw_svg && svg_len > 0) {
        if (aw_decode_svg_bytes((const char *)raw_svg, &argb, &iw, &ih) != 0) return -1;
    } else {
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
    int idx = tab->image_count++;
    snprintf(tab->images[idx].url, sizeof(tab->images[idx].url), "%s", key);
    tab->images[idx].argb = argb;
    tab->images[idx].w = iw;
    tab->images[idx].h = ih;
    return idx;
}

typedef struct aw_lay_ctx {
    aw_app_t *app;
    aw_tab_t *tab;
    int view_w;
    int cur_y;
} aw_lay_ctx_t;

static void aw_layout_node(aw_lay_ctx_t *lc, int nidx, int x, int w,
                           uint32_t inh_fg, int inh_fs, bool inh_bold, const char *inh_href) {
    aw_tab_t *t = lc->tab;
    aw_dom_node_t *n = &t->nodes[nidx];
    if (n->is_text) return;
    if (strcasecmp(n->tag, "head") == 0 || strcasecmp(n->tag, "script") == 0 ||
        strcasecmp(n->tag, "style") == 0 || strcasecmp(n->tag, "title") == 0 ||
        strcasecmp(n->tag, "meta") == 0 || strcasecmp(n->tag, "link") == 0) return;

    aw_css_style_t st;
    memset(&st, 0, sizeof(st));
    st.is_block = aw_is_block_tag(n->tag);
    if (strcasecmp(n->tag, "h1") == 0) { st.font_size = 22; st.bold = true; st.margin_bottom = 8; }
    else if (strcasecmp(n->tag, "h2") == 0) { st.font_size = 18; st.bold = true; st.margin_bottom = 6; }
    else if (strcasecmp(n->tag, "h3") == 0) { st.font_size = 15; st.bold = true; st.margin_bottom = 4; }
    else if (strcasecmp(n->tag, "p") == 0) { st.margin_bottom = 6; }
    else if (strcasecmp(n->tag, "a") == 0) { st.has_fg = true; st.fg = 0xFF63B3EDU; }
    for (int r = 0; r < t->rule_count; r++) {
        if (aw_sel_matches(n, t->rules[r].selector)) aw_merge_style(&st, &t->rules[r].st);
    }
    if (n->style_attr[0]) aw_parse_decls(&st, n->style_attr, strlen(n->style_attr));
    n->comp = st;
    if (st.display_none) return;

    uint32_t fg = st.has_fg ? st.fg : inh_fg;
    int fs = st.font_size ? st.font_size : inh_fs;
    bool bold = st.bold || inh_bold;
    const char *href = (strcasecmp(n->tag, "a") == 0 && n->href[0]) ? n->href : inh_href;

    if (strcasecmp(n->tag, "svg") == 0 && n->text && n->text_len > 0) {
        if (t->box_count < AW_MAX_BOXES) {
            char key[64];
            snprintf(key, sizeof(key), "inline_svg_%d", nidx);
            int im = aw_load_img_cached(lc->app, t, key, (const uint8_t *)n->text, n->text_len);
            if (im >= 0) {
                aw_layout_box_t *b = &t->boxes[t->box_count++];
                memset(b, 0, sizeof(*b));
                b->x = x; b->y = lc->cur_y + 4;
                b->w = t->images[im].w; b->h = t->images[im].h;
                b->is_image = true; b->img_idx = im; b->node_idx = nidx;
                lc->cur_y = b->y + b->h + 8;
            }
        }
        return;
    }

    if (strcasecmp(n->tag, "img") == 0 && n->src[0]) {
        if (t->box_count < AW_MAX_BOXES) {
            int im = aw_load_img_cached(lc->app, t, n->src, NULL, 0);
            if (im >= 0) {
                aw_layout_box_t *b = &t->boxes[t->box_count++];
                memset(b, 0, sizeof(*b));
                b->x = x; b->y = lc->cur_y + 4;
                b->w = t->images[im].w; b->h = t->images[im].h;
                b->is_image = true; b->img_idx = im; b->node_idx = nidx;
                lc->cur_y = b->y + b->h + 8;
            }
        }
        return;
    }

    lc->cur_y += st.margin_top;
    int box_idx = -1;
    int start_y = lc->cur_y;
    if ((st.has_bg || st.has_border) && t->box_count < AW_MAX_BOXES) {
        box_idx = t->box_count++;
        aw_layout_box_t *b = &t->boxes[box_idx];
        memset(b, 0, sizeof(*b));
        b->x = x; b->y = start_y; b->w = w; b->h = 20;
        b->has_bg = st.has_bg; b->bg = st.bg;
        b->has_border = st.has_border; b->border_color = st.border_color; b->border_w = st.border_w;
        b->node_idx = nidx;
    }

    int ix = x + st.pad_left;
    int iw = w - st.pad_left - st.pad_right;
    if (iw < 40) iw = 40;
    lc->cur_y += st.pad_top;

    /* Collect leaf text/inline runs if this element has direct text */
    bool has_block_child = false;
    for (int c = n->first_child; c >= 0; c = t->nodes[c].next_sibling) {
        if (!t->nodes[c].is_text && aw_is_block_tag(t->nodes[c].tag)) {
            has_block_child = true;
            break;
        }
    }

    if (!has_block_child && (strcasecmp(n->tag, "p") == 0 || strcasecmp(n->tag, "h1") == 0 ||
        strcasecmp(n->tag, "h2") == 0 || strcasecmp(n->tag, "h3") == 0 ||
        strcasecmp(n->tag, "li") == 0 || strcasecmp(n->tag, "a") == 0 ||
        strcasecmp(n->tag, "div") == 0 || strcasecmp(n->tag, "span") == 0)) {
        char txt[512] = "";
        aw_dom_get_text(t, nidx, txt, sizeof(txt));
        /* Collapse whitespace */
        char norm[512];
        size_t o = 0; bool sp = true;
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
        if (norm[0] && t->box_count < AW_MAX_BOXES) {
            int cw = fs > 0 ? (fs * 64) / 100 : 8;
            if (cw < 6) cw = 6;
            int max_chars = iw / cw;
            if (max_chars < 16) max_chars = 16;
            int lh = fs + 6;
            int lines = ((int)strlen(norm) + max_chars - 1) / max_chars;
            if (lines < 1) lines = 1;
            aw_layout_box_t *b = &t->boxes[t->box_count++];
            memset(b, 0, sizeof(*b));
            b->x = ix; b->y = lc->cur_y; b->w = iw; b->h = lines * lh;
            b->fg = fg; b->font_size = fs; b->bold = bold;
            b->node_idx = nidx;
            snprintf(b->text, sizeof(b->text), "%s", norm);
            if (href && href[0]) {
                b->is_link = true;
                snprintf(b->href, sizeof(b->href), "%s", href);
            }
            lc->cur_y += b->h + 2;
        }
    } else {
        for (int c = n->first_child; c >= 0; c = t->nodes[c].next_sibling) {
            aw_layout_node(lc, c, ix, iw, fg, fs, bold, href);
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
    tab->box_count = 0;
    if (tab->node_count <= 0) return;
    uint32_t bg = 0xFF101C2EU;
    uint32_t fg = 0xFFE8EEF6U;
    for (int r = 0; r < tab->rule_count; r++) {
        if (strcasecmp(tab->rules[r].selector, "body") == 0) {
            if (tab->rules[r].st.has_bg) bg = tab->rules[r].st.bg;
            if (tab->rules[r].st.has_fg) fg = tab->rules[r].st.fg;
        }
    }
    if (tab->box_count < AW_MAX_BOXES) {
        aw_layout_box_t *bb = &tab->boxes[tab->box_count++];
        memset(bb, 0, sizeof(*bb));
        bb->x = 0; bb->y = 0; bb->w = view_w; bb->h = 4096;
        bb->has_bg = true; bb->bg = bg; bb->node_idx = 0;
    }
    aw_lay_ctx_t lc = { app, tab, view_w, 12 };
    aw_layout_node(&lc, 0, 14, view_w - 28, fg, 14, false, NULL);
    tab->content_h = lc.cur_y + 24;
    if (tab->box_count > 0 && tab->boxes[0].node_idx == 0) {
        tab->boxes[0].h = tab->content_h > 4096 ? tab->content_h : 4096;
    }
}

void aw_dom_dump(aw_tab_t *tab) {
    printf("=== DOM DUMP: %s (title='%s', nodes=%d, rules=%d) ===\n",
           tab->url, tab->title, tab->node_count, tab->rule_count);
    for (int i = 0; i < tab->node_count; i++) {
        aw_dom_node_t *n = &tab->nodes[i];
        if (!n->is_text && (n->id_attr[0] || strcasecmp(n->tag, "h1") == 0 ||
            strcasecmp(n->tag, "p") == 0 || strcasecmp(n->tag, "title") == 0)) {
            char txt[256];
            aw_dom_get_text(tab, i, txt, sizeof(txt));
            aw_trim_inplace(txt);
            if (txt[0]) {
                printf("  <%s%s%s> %s\n", n->tag,
                       n->id_attr[0] ? " id=" : "",
                       n->id_attr[0] ? n->id_attr : "", txt);
            }
        }
    }
}
