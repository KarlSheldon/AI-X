#define _GNU_SOURCE
#include "aw_common.h"
#include "aw_url.h"

#include <malloc.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include <amigaos68k/amiga_lvo.h>

static uint32_t g_monotonic_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL);
}

void aw_log_console(aw_app_t *app, char level, const char *msg) {
    if (!msg) return;
    printf("[AW-CON %c] %s\n", level, msg);
    fflush(stdout);
    if (!app) return;
    if (app->console_count >= AW_MAX_CONSOLE) {
        memmove(app->console, app->console + 1, sizeof(aw_console_entry_t) * (AW_MAX_CONSOLE - 1));
        app->console_count = AW_MAX_CONSOLE - 1;
    }
    aw_console_entry_t *e = &app->console[app->console_count++];
    e->level = level;
    snprintf(e->text, sizeof(e->text), "%s", msg);
    app->dirty = true;
}

void aw_log_net(aw_app_t *app, const char *method, const char *url,
                long status, const char *proto, const char *enc, size_t bytes, uint32_t ms) {
    if (!app) return;
    if (app->netlog_count >= AW_MAX_NETLOG) {
        memmove(app->netlog, app->netlog + 1, sizeof(aw_netlog_entry_t) * (AW_MAX_NETLOG - 1));
        app->netlog_count = AW_MAX_NETLOG - 1;
    }
    aw_netlog_entry_t *e = &app->netlog[app->netlog_count++];
    snprintf(e->method, sizeof(e->method), "%s", method ? method : "GET");
    snprintf(e->url, sizeof(e->url), "%s", url ? url : "");
    e->status = status;
    snprintf(e->proto, sizeof(e->proto), "%s", proto ? proto : "");
    snprintf(e->enc, sizeof(e->enc), "%s", enc ? enc : "identity");
    e->bytes = bytes;
    e->ms = ms;
    app->dirty = true;
}

void aw_refresh_downloads_dir(aw_app_t *app) {
    if (!app) return;
    if (amiga_downloads_get_dir(app->downloads_dir_amiga, sizeof(app->downloads_dir_amiga), 0) != 0) {
        strcpy(app->downloads_dir_amiga, "SYS:Downloads");
    }
    if (amiga_downloads_get_dir(app->downloads_dir_posix, sizeof(app->downloads_dir_posix), 1) != 0) {
        strcpy(app->downloads_dir_posix, "/sys/Downloads");
    }
}

void aw_resolve_url(const char *base, const char *rel, char *out, size_t cap) {
    aw_url_resolve(base, rel, out, cap);
}

void aw_collect_mem_stats(aw_app_t *app, aw_mem_stats_t *st) {
    memset(st, 0, sizeof(*st));
    st->app_struct_bytes = sizeof(aw_app_t);
    if (app) {
        for (int i = 0; i < app->tab_count; i++) {
            aw_tab_t *t = &app->tabs[i];
            st->arena_doc_bytes += t->doc_arena.total_bytes;
            st->arena_layout_bytes += t->layout_arena.total_bytes;
            st->array_bytes += (size_t)t->node_cap * sizeof(aw_dom_node_t) +
                               (size_t)t->rule_cap * sizeof(aw_css_rule_t) +
                               (size_t)t->box_cap * sizeof(aw_layout_box_t) +
                               (size_t)t->hist_cap * sizeof(char *);
            if (t->history) {
                for (int h = 0; h < t->hist_len; h++) {
                    if (t->history[h]) st->array_bytes += strlen(t->history[h]) + 1U;
                }
            }
            st->total_nodes += t->node_count;
            st->total_rules += t->rule_count;
            st->total_boxes += t->box_count;
            if (i != app->active_tab && !t->layout_valid) st->inactive_shed++;
        }
        st->img_cache_bytes = app->img_cache_bytes;
        st->img_hits = app->img_cache_hits;
        st->img_evictions = app->img_cache_evictions;
        for (int i = 0; i < AW_IMG_CACHE_SLOTS; i++) {
            if (app->img_cache[i].argb) st->img_slots_used++;
        }
        st->http_cache_bytes = app->http_cache_bytes;
        st->http_hits = app->http_cache_hits;
        st->http_misses = app->http_cache_misses;
        st->http_evictions = app->http_cache_evictions;
        for (int i = 0; i < AW_HTTP_CACHE_SLOTS; i++) {
            if (app->http_cache[i].body) st->http_slots_used++;
        }
        st->last_render_ms = app->last_render_ms;
        st->last_blit_ms = app->last_blit_ms;
        st->exec_free_bytes = app->exec_free_bytes;
        st->hmem_total_mib = app->hmem_total_mib;
        st->hmem_free_mib = app->hmem_free_mib;
        st->rad_count = app->rad_count;
        st->rad_hits = app->rad_cache_hits;
    }
    aw_glyph_cache_stats(&st->glyph_hits, &st->glyph_misses, &st->glyph_cache_bytes);
    struct mallinfo2 mi = mallinfo2();
    st->heap_used = mi.uordblks;
    st->heap_free = mi.fordblks;
    st->mmap_bytes = mi.hblkhd;
}

void aw_trim_memory(aw_app_t *app, bool clear_images) {
    if (!app) return;
    for (int i = 0; i < app->tab_count; i++) {
        if (i != app->active_tab) aw_tab_shed_layout(&app->tabs[i]);
    }
    if (clear_images) {
        aw_img_cache_clear(app);
        aw_http_cache_clear(app);
        aw_glyph_cache_clear();
    }
    malloc_trim(0);
    app->dirty = true;
}

void aw_print_mem_stats(aw_app_t *app) {
    aw_mem_stats_t ms;
    aw_collect_mem_stats(app, &ms);
    printf("[AMIGAWEB-MEM] struct=%lu arena=%lu nodes=%d boxes=%d img_cache=%lu http_cache=%lu glyph_cache=%lu heap_used=%lu mmap=%lu free_pool=%lu\n",
           (unsigned long)ms.app_struct_bytes,
           (unsigned long)(ms.arena_doc_bytes + ms.arena_layout_bytes),
           ms.total_nodes, ms.total_boxes,
           (unsigned long)ms.img_cache_bytes,
           (unsigned long)ms.http_cache_bytes,
           (unsigned long)ms.glyph_cache_bytes,
           (unsigned long)ms.heap_used,
           (unsigned long)ms.mmap_bytes,
           (unsigned long)ms.heap_free);
    fflush(stdout);
}

static void aw_tab_push_hist(aw_tab_t *tab, const char *url) {
    if (!tab || !url || !url[0]) return;
    if (tab->hist_pos < tab->hist_len) {
        for (int i = tab->hist_pos; i < tab->hist_len; i++) {
            free(tab->history[i]);
            tab->history[i] = NULL;
        }
        tab->hist_len = tab->hist_pos;
    }
    if (tab->hist_len >= AW_MAX_HISTORY) {
        free(tab->history[0]);
        memmove(tab->history, tab->history + 1, sizeof(char *) * (AW_MAX_HISTORY - 1));
        tab->hist_len = AW_MAX_HISTORY - 1;
    }
    if (tab->hist_len >= tab->hist_cap) {
        int nc = tab->hist_cap ? tab->hist_cap * 2 : 8;
        if (nc > AW_MAX_HISTORY) nc = AW_MAX_HISTORY;
        char **nh = (char **)realloc(tab->history, (size_t)nc * sizeof(char *));
        if (!nh) return;
        tab->history = nh;
        tab->hist_cap = nc;
    }
    tab->history[tab->hist_len++] = strdup(url);
    tab->hist_pos = tab->hist_len;
}

void aw_tab_switch(aw_app_t *app, int idx) {
    if (!app || idx < 0 || idx >= app->tab_count || idx == app->active_tab) return;
    aw_tab_shed_layout(&app->tabs[app->active_tab]);
    app->active_tab = idx;
    aw_tab_t *t = &app->tabs[idx];
    if (!t->layout_valid && t->node_count > 0) aw_layout_tab(app, t, app->win_w);
    malloc_trim(0);
    if (app->wb_win >= 0) {
        char wt[160];
        snprintf(wt, sizeof(wt), "AmigaWeb - %.140s", t->title[0] ? t->title : t->url);
        amiga_wb_win_set_title(app->wb_win, wt);
    }
    app->dirty = true;
}

int aw_tab_new(aw_app_t *app, const char *url) {
    if (app->tab_count >= AW_MAX_TABS) return app->active_tab;
    if (app->tab_count > 0) aw_tab_shed_layout(&app->tabs[app->active_tab]);
    int idx = app->tab_count++;
    aw_tab_t *t = &app->tabs[idx];
    memset(t, 0, sizeof(*t));
    t->used = true;
    strcpy(t->title, "New Tab");
    app->active_tab = idx;
    if (url && url[0]) aw_navigate(app, t, url, true);
    app->dirty = true;
    return idx;
}

void aw_tab_close(aw_app_t *app, int idx) {
    if (app->tab_count <= 1 || idx < 0 || idx >= app->tab_count) return;
    aw_tab_free_all(&app->tabs[idx]);
    for (int i = idx; i < app->tab_count - 1; i++) app->tabs[i] = app->tabs[i + 1];
    memset(&app->tabs[app->tab_count - 1], 0, sizeof(aw_tab_t));
    app->tab_count--;
    if (app->active_tab >= app->tab_count) app->active_tab = app->tab_count - 1;
    aw_tab_t *cur = &app->tabs[app->active_tab];
    if (!cur->layout_valid && cur->node_count > 0) aw_layout_tab(app, cur, app->win_w);
    malloc_trim(0);
    app->dirty = true;
}

static void aw_spawn_helper(const char *bin, const char *arg) {
    pid_t pid = fork();
    if (pid == 0) {
        if (arg && arg[0]) execl(bin, bin, arg, (char *)NULL);
        else execl(bin, bin, (char *)NULL);
        _exit(127);
    }
}

static bool aw_ext_is(const char *url, const char *ext) {
    size_t ul = strlen(url), el = strlen(ext);
    return ul >= el && strcasecmp(url + ul - el, ext) == 0;
}

static int aw_navigate_ex(aw_app_t *app, aw_tab_t *tab, const char *url, bool push_hist,
                          const char *method, const char *post_body, size_t post_len) {
    if (!tab || !url || !url[0]) return -1;
    bool is_post = (method && strcasecmp(method, "POST") == 0);
    char norm_url[AW_MAX_URL];
    if (!strstr(url, "://") &&
        strncasecmp(url, "SYS:", 4) != 0 &&
        strncasecmp(url, "RAM:", 4) != 0 &&
        strncasecmp(url, "RAD:", 4) != 0 &&
        strncasecmp(url, "RAD0:", 5) != 0 &&
        strncasecmp(url, "RAD1:", 5) != 0 &&
        strncasecmp(url, "RAD2:", 5) != 0 &&
        strncasecmp(url, "RAD3:", 5) != 0 &&
        strncasecmp(url, "GDRIVE:", 7) != 0 &&
        strncasecmp(url, "DH0:", 4) != 0 &&
        strncasecmp(url, "about:", 6) != 0 &&
        url[0] != '/') {
        snprintf(norm_url, sizeof(norm_url), "https://%s", url);
        url = norm_url;
    }
    snprintf(tab->url, sizeof(tab->url), "%s", url);
    if (push_hist && !is_post) aw_tab_push_hist(tab, url);

    /* Internal about: pages */
    if (strncasecmp(url, "about:", 6) == 0) {
        char *html = aw_about_page_html(app, url + 6);
        tab->is_tls = false;
        tab->last_status = 200;
        strcpy(tab->http_ver, "LOCAL");
        if (html) {
            aw_dom_parse_html(app, tab, html, strlen(html));
            free(html);
        }
        aw_layout_tab(app, tab, app->win_w);
        app->dirty = true;
        return 0;
    }

    /* Protocol handoff: irc://, ircs://, telnet:// */
    if (strncasecmp(url, "irc://", 6) == 0 || strncasecmp(url, "ircs://", 7) == 0) {
        aw_url_t u;
        aw_url_parse(url, &u);
        char html[1024];
        snprintf(html, sizeof(html),
                 "<html><head><title>IRC Handoff</title></head>"
                 "<body style=\"background:#101c2e;color:#e8eef6\">"
                 "<h1>AmigaWebIRC</h1><div class=\"card\">"
                 "<p>Server: %s:%u (%s)</p><p>Channel: %s</p>"
                 "<p>Launched /usr/bin/amigawebirc for live IRC session.</p></div></body></html>",
                 u.host[0] ? u.host : "irc.libera.chat", (unsigned)u.port,
                 u.is_tls ? "TLS" : "plain TCP", u.fragment[0] ? u.fragment : "#amiga");
        tab->is_tls = u.is_tls;
        tab->last_status = 200;
        strcpy(tab->http_ver, "IRC");
        aw_dom_parse_html(app, tab, html, strlen(html));
        aw_layout_tab(app, tab, app->win_w);
        if (!app->no_spawn && app->wb_win >= 0) aw_spawn_helper("/usr/bin/amigawebirc", url);
        app->dirty = true;
        return 0;
    }
    if (strncasecmp(url, "telnet://", 9) == 0) {
        aw_url_t u;
        aw_url_parse(url, &u);
        char html[1024];
        snprintf(html, sizeof(html),
                 "<html><head><title>Telnet Handoff</title></head>"
                 "<body style=\"background:#101c2e;color:#e8eef6\">"
                 "<h1>AmiTelnet</h1><div class=\"card\">"
                 "<p>Target: %s:%u</p>"
                 "<p>Run in Shell: AmiTelnet -p %u %s</p></div></body></html>",
                 u.host, (unsigned)u.port, (unsigned)u.port, u.host);
        tab->is_tls = false;
        tab->last_status = 200;
        strcpy(tab->http_ver, "TELNET");
        aw_dom_parse_html(app, tab, html, strlen(html));
        aw_layout_tab(app, tab, app->win_w);
        if (!app->no_spawn && app->wb_win >= 0) aw_spawn_helper("/usr/bin/amitelnet", url);
        app->dirty = true;
        return 0;
    }

    /* github://OWNER/REPO shortcut (validated via AmiWork github rules) */
    char api_url[AW_MAX_URL];
    if (strncasecmp(url, "github://", 9) == 0) {
        char clean[256];
        if (!aw_url_is_safe_github_repo(url + 9, clean, sizeof(clean))) {
            const char *eh = "<html><head><title>Invalid Repo</title></head><body><h1>Invalid github:// URL</h1><p>Use github://owner/repo</p></body></html>";
            aw_dom_parse_html(app, tab, eh, strlen(eh));
            aw_layout_tab(app, tab, app->win_w);
            app->dirty = true;
            return -1;
        }
        snprintf(api_url, sizeof(api_url), "https://api.github.com/repos/%s", clean);
        url = api_url;
    }

    aw_net_resp_t resp;
    int rc = aw_net_fetch(app, url, is_post ? "POST" : "GET", post_body, post_len, &resp);
    tab->last_status = resp.status;
    if (rc != 0 || !resp.body || (strcasestr(url, "aminet.com") != NULL && resp.status == 403)) {
        fprintf(stderr, "[AMIGAWEB-ERR] fetch '%s' failed: status=%ld err='%s'\n",
                url, resp.status, resp.err);
        fflush(stderr);
        char err_html[1400];
        if (strcasestr(url, "aminet.com") != NULL) {
            snprintf(err_html, sizeof(err_html),
                     "<html><head><title>Aminet Notice</title></head>"
                     "<body style=\"background:#101c2e;color:#e8eef6\">"
                     "<h1>Aminet Official Site</h1>"
                     "<p>www.aminet.com returned HTTP %ld (not the official Aminet server).</p>"
                     "<p>The official Amiga software archive is at:</p>"
                     "<p><a href=\"https://aminet.net/\">https://aminet.net/</a></p>"
                     "</body></html>", resp.status);
        } else {
            snprintf(err_html, sizeof(err_html),
                     "<html><head><title>Load Error</title></head>"
                     "<body style=\"background:#1c1215;color:#fed7d7\">"
                     "<h1>Cannot Load Page</h1><p>%.256s</p><p>%.200s</p></body></html>",
                     url, resp.err[0] ? resp.err : "Network error");
        }
        aw_dom_parse_html(app, tab, err_html, strlen(err_html));
        aw_layout_tab(app, tab, app->win_w);
        aw_net_resp_free(&resp);
        app->dirty = true;
        return -1;
    }
    snprintf(tab->url, sizeof(tab->url), "%s", resp.final_url[0] ? resp.final_url : url);
    tab->is_tls = resp.is_tls;
    tab->last_status = resp.status;
    snprintf(tab->http_ver, sizeof(tab->http_ver), "%s", resp.http_ver);

    if (strstr(resp.content_type, "ftp-listing")) {
        char *html = aw_ftp_listing_to_html(tab->url, (const char *)resp.body, resp.body_len);
        if (html) { aw_dom_parse_html(app, tab, html, strlen(html)); free(html); }
    } else if (strstr(resp.content_type, "markdown") || aw_ext_is(tab->url, ".md") || aw_ext_is(tab->url, ".markdown")) {
        char *html = aw_markdown_to_html((const char *)resp.body, resp.body_len, tab->url);
        if (html) { aw_dom_parse_html(app, tab, html, strlen(html)); free(html); }
    } else if (strstr(resp.content_type, "json") || aw_ext_is(tab->url, ".json")) {
        char *html = aw_json_to_html((const char *)resp.body, resp.body_len, tab->url);
        if (html) { aw_dom_parse_html(app, tab, html, strlen(html)); free(html); }
    } else if (strstr(resp.content_type, "pdf") || aw_ext_is(tab->url, ".pdf") ||
               (resp.body_len >= 5 && memcmp(resp.body, "%PDF-", 5) == 0)) {
        char *html = aw_pdf_to_html(app, resp.body, resp.body_len, tab->url);
        if (html) { aw_dom_parse_html(app, tab, html, strlen(html)); free(html); }
    } else if (strstr(resp.content_type, "csv") || aw_ext_is(tab->url, ".csv")) {
        char *html = aw_csv_to_html((const char *)resp.body, resp.body_len, ',', tab->url);
        if (html) { aw_dom_parse_html(app, tab, html, strlen(html)); free(html); }
    } else if (strstr(resp.content_type, "tab-separated") || aw_ext_is(tab->url, ".tsv")) {
        char *html = aw_csv_to_html((const char *)resp.body, resp.body_len, '\t', tab->url);
        if (html) { aw_dom_parse_html(app, tab, html, strlen(html)); free(html); }
    } else if (aw_ext_is(tab->url, ".docx") || aw_ext_is(tab->url, ".xlsx") ||
               aw_ext_is(tab->url, ".pptx") || aw_ext_is(tab->url, ".rtf") ||
               aw_ext_is(tab->url, ".sqlite") || aw_ext_is(tab->url, ".sqlite3") ||
               aw_ext_is(tab->url, ".db") || aw_ext_is(tab->url, ".yaml") ||
               aw_ext_is(tab->url, ".yml") || aw_ext_is(tab->url, ".toml") ||
               aw_ext_is(tab->url, ".woff") || aw_ext_is(tab->url, ".woff2") ||
               aw_ext_is(tab->url, ".mht") || aw_ext_is(tab->url, ".mhtml") ||
               aw_ext_is(tab->url, ".zip") || aw_ext_is(tab->url, ".lha") ||
               aw_ext_is(tab->url, ".7z") || aw_ext_is(tab->url, ".tar") ||
               aw_ext_is(tab->url, ".gz") || aw_ext_is(tab->url, ".bz2") ||
               aw_ext_is(tab->url, ".xz") || aw_ext_is(tab->url, ".rar")) {
        char lp[AW_MAX_URL];
        bool is_local = (strcmp(resp.http_ver, "LOCAL") == 0);
        if (is_local) {
            aw_map_local_path(tab->url, lp, sizeof(lp));
        } else {
            snprintf(lp, sizeof(lp), "/ram/.aw_dt_tmp");
            FILE *fp = fopen(lp, "wb");
            if (fp) { (void)fwrite(resp.body, 1, resp.body_len, fp); fclose(fp); }
        }
        amiga_dt_info_t dti;
        memset(&dti, 0, sizeof(dti));
        char *dt_txt = (char *)malloc(65536U);
        char *html = NULL;
        if (dt_txt && amiga_dt_decode_text(lp, &dti, dt_txt, 65536U) >= 0 && dti.base_name[0]) {
            html = aw_dt_to_html(tab->url, dti.base_name, dt_txt);
        }
        free(dt_txt);
        if (!is_local) remove(lp);
        if (html) { aw_dom_parse_html(app, tab, html, strlen(html)); free(html); }
        else { aw_dom_parse_html_cs(app, tab, (const char *)resp.body, resp.body_len, resp.content_type); }
    } else if (strstr(resp.content_type, "svg")) {
        size_t wcap = resp.body_len + 256U;
        char *wrap = (char *)malloc(wcap);
        if (wrap) {
            snprintf(wrap, wcap, "<html><head><title>SVG Viewer</title></head><body>%s</body></html>",
                     (const char *)resp.body);
            aw_dom_parse_html(app, tab, wrap, strlen(wrap));
            free(wrap);
        }
    } else if (strncasecmp(resp.content_type, "image/", 6) == 0) {
        char wrap[1024];
        snprintf(wrap, sizeof(wrap),
                 "<html><head><title>Image Viewer</title></head><body><img src=\"%.500s\"></body></html>",
                 tab->url);
        aw_dom_parse_html(app, tab, wrap, strlen(wrap));
    } else if (strstr(resp.content_type, "html") ||
               strcasestr((const char *)resp.body, "<html") ||
               strcasestr((const char *)resp.body, "<!doctype")) {
        aw_dom_parse_html_cs(app, tab, (const char *)resp.body, resp.body_len, resp.content_type);
        aw_run_page_scripts(app, tab);
    } else {
        size_t wcap = resp.body_len + 256U;
        char *wrap = (char *)malloc(wcap);
        if (wrap) {
            snprintf(wrap, wcap,
                     "<html><head><title>%s</title></head><body><pre>%s</pre></body></html>",
                     url, (const char *)resp.body);
            aw_dom_parse_html(app, tab, wrap, strlen(wrap));
            free(wrap);
        }
    }
    aw_net_resp_free(&resp);
    aw_layout_tab(app, tab, app->win_w);
    malloc_trim(0);
    if (app->wb_win >= 0) {
        char wt[160];
        snprintf(wt, sizeof(wt), "AmigaWeb - %.140s", tab->title[0] ? tab->title : tab->url);
        amiga_wb_win_set_title(app->wb_win, wt);
    }
    app->dirty = true;
    return 0;
}

static void aw_url_encode(const char *src, char *out, size_t cap) {
    static const char hex[] = "0123456789ABCDEF";
    size_t o = 0;
    for (const unsigned char *p = (const unsigned char *)src; *p && o + 4 < cap; p++) {
        unsigned char c = *p;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') {
            out[o++] = (char)c;
        } else if (c == ' ') {
            out[o++] = '+';
        } else {
            out[o++] = '%';
            out[o++] = hex[c >> 4];
            out[o++] = hex[c & 15];
        }
    }
    out[o] = 0;
}

int aw_navigate(aw_app_t *app, aw_tab_t *tab, const char *url, bool push_hist) {
    return aw_navigate_ex(app, tab, url, push_hist, "GET", NULL, 0);
}

static void aw_submit_form(aw_app_t *app, aw_tab_t *tab, int field_idx) {
    if (!tab || !tab->forms || field_idx < 0 || field_idx >= tab->form_count) return;
    int form_node = tab->forms[field_idx].form_node;
    bool is_post = (strcasecmp(tab->forms[field_idx].method, "POST") == 0);
    char base_action[AW_MAX_URL];
    aw_resolve_url(tab->url, tab->forms[field_idx].action[0] ? tab->forms[field_idx].action : "", base_action, sizeof(base_action));
    char query[AW_MAX_URL];
    query[0] = 0;
    bool first = true;
    for (int i = 0; i < tab->form_count; i++) {
        aw_form_field_t *ff = &tab->forms[i];
        if (ff->form_node != form_node || !ff->name[0]) continue;
        if (ff->is_submit && i != field_idx) continue;
        char ev[256];
        aw_url_encode(ff->value, ev, sizeof(ev));
        size_t ql = strlen(query);
        snprintf(query + ql, sizeof(query) - ql, "%s%s=%s", first ? "" : "&", ff->name, ev);
        first = false;
    }
    tab->focused_field = -1;
    if (is_post) {
        fprintf(stderr, "[AMIGAWEB-POST] url='%s' bytes=%lu\n", base_action, (unsigned long)strlen(query));
        fflush(stderr);
        aw_navigate_ex(app, tab, base_action, true, "POST", query, strlen(query));
        return;
    }
    char target[AW_MAX_URL];
    snprintf(target, sizeof(target), "%.250s%s%.250s", base_action,
             strchr(base_action, '?') ? "&" : "?", query);
    aw_navigate(app, tab, target, true);
}

static void aw_apply_mem_profile(aw_app_t *app, bool low, bool high) {
    app->low_mem = low;
    app->high_mem = high && !low;
    if (low) {
        app->max_nodes = AW_MAX_NODES_LOW;
        app->max_boxes = AW_MAX_BOXES_LOW;
        app->max_rules = AW_MAX_RULES_LOW;
        app->max_page_imgs = 12;
        app->img_cache_budget = AW_IMG_CACHE_LOW;
        app->http_cache_budget = AW_HTTP_CACHE_LOW;
        app->http_item_cap = AW_HTTP_CACHE_ITEM_LOW;
        app->js_mem_limit = 4U * 1024U * 1024U;
    } else if (high) {
        app->max_nodes = AW_MAX_NODES_HIGH;
        app->max_boxes = AW_MAX_BOXES_HIGH;
        app->max_rules = AW_MAX_RULES_HIGH;
        app->max_page_imgs = 40;
        app->img_cache_budget = AW_IMG_CACHE_HIGH;
        app->http_cache_budget = AW_HTTP_CACHE_HIGH;
        app->http_item_cap = AW_HTTP_CACHE_MAX_ITEM;
        app->js_mem_limit = 32U * 1024U * 1024U;
    } else {
        app->max_nodes = AW_MAX_NODES_DEF;
        app->max_boxes = AW_MAX_BOXES_DEF;
        app->max_rules = AW_MAX_RULES_DEF;
        app->max_page_imgs = 24;
        app->img_cache_budget = AW_IMG_CACHE_DEF;
        app->http_cache_budget = AW_HTTP_CACHE_DEF;
        app->http_item_cap = AW_HTTP_CACHE_ITEM_DEF;
        app->js_mem_limit = 16U * 1024U * 1024U;
    }
}

static void aw_handle_click(aw_app_t *app, int x, int y) {
    aw_tab_t *tab = &app->tabs[app->active_tab];
    int dt_h = app->show_devtools ? AW_DEVTOOLS_H : 0;
    int sh_h = (app->download_count > 0) ? AW_SHELF_H : 0;
    int vy1 = app->win_h - dt_h - sh_h;

    if (y < AW_TABBAR_H) {
        int tw = 152, tx = 6;
        for (int i = 0; i < app->tab_count; i++) {
            if (x >= tx && x < tx + tw - 4) {
                if (x >= tx + tw - 24 && app->tab_count > 1) aw_tab_close(app, i);
                else aw_tab_switch(app, i);
                return;
            }
            tx += tw;
        }
        if (x >= tx && x < tx + 28) aw_tab_new(app, "SYS:Samples/welcome_web.html");
        return;
    }
    if (y < AW_CHROME_TOP) {
        app->url_focused = false;
        tab->focused_field = -1;
        if (x >= 6 && x < 30 && tab->hist_pos > 1) {
            tab->hist_pos--;
            aw_navigate(app, tab, tab->history[tab->hist_pos - 1], false);
        } else if (x >= 34 && x < 58 && tab->hist_pos < tab->hist_len) {
            aw_navigate(app, tab, tab->history[tab->hist_pos++], false);
        } else if (x >= 62 && x < 86) {
            aw_navigate(app, tab, tab->url, false);
        } else if (x >= 90 && x < 114) {
            aw_navigate(app, tab, "SYS:Samples/welcome_web.html", true);
        } else if (x >= app->win_w - 66) {
            app->show_devtools = !app->show_devtools; app->dirty = true;
        } else if (x >= app->win_w - 126) {
            aw_refresh_downloads_dir(app);
            amiga_wb_open_drawer(app->downloads_dir_amiga);
        } else if (x >= app->win_w - 186) {
            app->show_bookmarks = !app->show_bookmarks; app->dirty = true;
        } else if (x >= 122 && x < app->win_w - 196) {
            app->url_focused = true;
            snprintf(app->url_edit, sizeof(app->url_edit), "%s", tab->url);
            app->dirty = true;
        }
        return;
    }
    if (app->show_bookmarks) {
        int bx = app->win_w - 260, by = AW_CHROME_TOP + 2;
        int bh = app->bookmark_count * 22 + 8;
        if (x >= bx && x < bx + 240 && y >= by && y < by + bh) {
            int bi = (y - by - 4) / 22;
            app->show_bookmarks = false;
            if (bi >= 0 && bi < app->bookmark_count) {
                aw_navigate(app, tab, app->bookmarks[bi][1], true);
            }
            return;
        }
        app->show_bookmarks = false;
        app->dirty = true;
    }
    if (sh_h > 0 && y >= vy1 && y < vy1 + sh_h) {
        aw_download_entry_t *dl = &app->downloads[app->download_count - 1];
        if (x >= app->win_w - 160 && x < app->win_w - 92) amiga_wb_open_file(dl->full_path);
        else if (x >= app->win_w - 82) {
            aw_refresh_downloads_dir(app);
            amiga_wb_open_drawer(app->downloads_dir_amiga);
        }
        return;
    }
    if (dt_h > 0 && y >= app->win_h - dt_h && y < app->win_h - dt_h + 24) {
        if (x >= 6 && x < 80) { app->devtools_tab = 0; app->dirty = true; }
        else if (x >= 84 && x < 158) { app->devtools_tab = 1; app->dirty = true; }
        else if (x >= 162 && x < 236) { app->devtools_tab = 2; app->dirty = true; }
        else if (x >= app->win_w - 72 && x < app->win_w - 6) {
            aw_trim_memory(app, true);
            aw_log_console(app, 'I', "Memory trimmed (cache cleared + inactive layouts shed + malloc_trim)");
        }
        return;
    }
    int bi = aw_hit_test_box(tab, x, y - AW_CHROME_TOP);
    if (bi >= 0) {
        aw_layout_box_t *b = &tab->boxes[bi];
        if (b->flags & AW_BOX_IS_INPUT) {
            app->url_focused = false;
            tab->focused_field = b->img_idx;
            app->dirty = true;
            return;
        } else if (b->flags & AW_BOX_IS_BUTTON) {
            app->url_focused = false;
            aw_submit_form(app, tab, b->img_idx);
            return;
        } else if ((b->flags & AW_BOX_IS_LINK) && b->href) {
            char full[AW_MAX_URL];
            aw_resolve_url(tab->url, b->href, full, sizeof(full));
            aw_navigate(app, tab, full, true);
            return;
        }
    }
    tab->focused_field = -1;
    app->url_focused = false;
    app->dirty = true;
}

int main(int argc, char **argv) {
    signal(SIGPIPE, SIG_IGN);
    const char *url = "SYS:Samples/welcome_web.html";
    const char *dl_url = NULL;
    bool dump_dom = false;

    aw_app_t *app = (aw_app_t *)calloc(1, sizeof(aw_app_t));
    if (!app) return 1;
    app->win_w = AW_DEFAULT_W;
    app->win_h = AW_DEFAULT_H;
    app->wb_win = -1;
    app->running = true;
    app->dirty = true;
    app->js_engine = AW_JS_ENGINE_QJS;
    aw_apply_mem_profile(app, false, false);

#ifdef __AMIGAOS68K_POSIX__
    {
        amiga_mem_info_t mi;
        memset(&mi, 0, sizeof(mi));
        if (amiga_mem_query(&mi) == 0) {
            app->exec_free_bytes = mi.exec_free_bytes;
            app->hmem_total_mib  = mi.hmem_total_mib;
            app->hmem_free_mib   = mi.hmem_free_mib;
            app->rad_count       = mi.rad_count;
            if (mi.rad_count > 0 && mi.rad_path[0]) {
                snprintf(app->rad_cache_dir, sizeof(app->rad_cache_dir), "%s/.aw_cache", mi.rad_path);
            }
            if (mi.exec_free_bytes > 0 && mi.exec_free_bytes < (4U * 1024U * 1024U)) {
                aw_apply_mem_profile(app, true, false);
            } else if (mi.hmem_total_mib >= 1024U) {
                aw_apply_mem_profile(app, false, true);
            }
        }
    }
#endif

    static const char *const def_bm[][2] = {
        { "Welcome",  "SYS:Samples/welcome_web.html" },
        { "Google",   "https://www.google.com/" },
        { "Aminet",   "https://aminet.net/" },
        { "SVG Demo", "SYS:Samples/Web/sample.svg" },
        { "Markdown", "SYS:Samples/Web/sample.md" },
        { "SQLite",   "SYS:Samples/Web/sample.sqlite" },
        { "GDRIVE:",  "GDRIVE:" },
        { "Plugins",  "about:plugins" },
        { "Apps",     "about:apps" },
        { "Memory",   "about:memory" },
    };
    for (size_t i = 0; i < sizeof(def_bm) / sizeof(def_bm[0]) && i < AW_MAX_BOOKMARKS; i++) {
        snprintf(app->bookmarks[i][0], sizeof(app->bookmarks[i][0]), "%s", def_bm[i][0]);
        snprintf(app->bookmarks[i][1], sizeof(app->bookmarks[i][1]), "%s", def_bm[i][1]);
        app->bookmark_count++;
    }

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--url") == 0 && i + 1 < argc) url = argv[++i];
        else if (strcmp(argv[i], "--download") == 0 && i + 1 < argc) dl_url = argv[++i];
        else if (strcmp(argv[i], "--insecure") == 0) app->insecure_tls = true;
        else if (strcmp(argv[i], "--low-mem") == 0) aw_apply_mem_profile(app, true, false);
        else if (strcmp(argv[i], "--high-mem") == 0) aw_apply_mem_profile(app, false, true);
        else if (strcmp(argv[i], "--no-cache") == 0) app->no_cache = true;
        else if (strcmp(argv[i], "--full-ca") == 0) app->use_full_ca = true;
        else if (strcmp(argv[i], "--http2") == 0) app->use_http2 = true;
        else if (strcmp(argv[i], "--js-engine") == 0 && i + 1 < argc) {
            const char *je = argv[++i];
            if (strcasecmp(je, "mujs") == 0) app->js_engine = AW_JS_ENGINE_MUJS;
            else if (strcasecmp(je, "off") == 0 || strcasecmp(je, "none") == 0) app->js_engine = AW_JS_ENGINE_OFF;
            else app->js_engine = AW_JS_ENGINE_QJS;
        }
        else if (strcmp(argv[i], "--mem-stats") == 0) app->mem_stats = true;
        else if (strcmp(argv[i], "--perf-stats") == 0) app->perf_stats = true;
        else if (strcmp(argv[i], "--no-spawn") == 0) app->no_spawn = true;
        else if (strcmp(argv[i], "--open-devtools") == 0) app->show_devtools = true;
        else if (strcmp(argv[i], "--devtools-network") == 0) { app->show_devtools = true; app->devtools_tab = 1; }
        else if (strcmp(argv[i], "--devtools-memory") == 0) { app->show_devtools = true; app->devtools_tab = 2; }
        else if (strcmp(argv[i], "--dump-dom") == 0) dump_dom = true;
        else if (strcmp(argv[i], "--ready-marker") == 0 && i + 1 < argc)
            snprintf(app->ready_marker, sizeof(app->ready_marker), "%s", argv[++i]);
        else if (strcmp(argv[i], "--hold-ms") == 0 && i + 1 < argc) app->hold_ms = atoi(argv[++i]);
        else if (strcmp(argv[i], "--version") == 0) {
            printf("AmigaWeb 1.4 (MC68060, app_struct=%lu B, tab_struct=%lu B)\n",
                   (unsigned long)sizeof(aw_app_t), (unsigned long)sizeof(aw_tab_t));
            free(app);
            return 0;
        }
        else if (argv[i][0] != '-') url = argv[i];
    }

    aw_net_init();
    aw_refresh_downloads_dir(app);

    if (dl_url) {
        char saved[256] = "";
        size_t bytes = 0;
        int rc = aw_net_download(app, dl_url, saved, sizeof(saved), &bytes);
        printf("[AW-DL] rc=%d saved='%s' bytes=%lu\n", rc, saved, (unsigned long)bytes);
        fflush(stdout);
        if (dump_dom || app->hold_ms <= 0) {
            if (app->mem_stats) aw_print_mem_stats(app);
            aw_http_cache_clear(app);
            aw_img_cache_clear(app);
            aw_net_shutdown();
            free(app);
            return (rc == 0) ? 0 : 1;
        }
    }

    aw_render_init();
    aw_tab_new(app, url);
    if (dump_dom) aw_dom_dump(&app->tabs[app->active_tab]);
    if (app->mem_stats) aw_print_mem_stats(app);
    if (app->ready_marker[0]) {
        printf("%s\n", app->ready_marker);
        fflush(stdout);
    }

    app->wb_win = amiga_wb_win_open("AmigaWeb 1.4 (MC68060)", (unsigned long)app->win_w, (unsigned long)app->win_h, 0);
    if (app->wb_win < 0) {
        fprintf(stderr, "[AMIGAWEB-ERR] amiga_wb_win_open failed (%d)\n", app->wb_win);
        fflush(stderr);
        for (int i = 0; i < app->tab_count; i++) aw_tab_free_all(&app->tabs[i]);
        aw_http_cache_clear(app);
        aw_img_cache_clear(app);
        aw_render_shutdown();
        aw_net_shutdown();
        free(app);
        return 0;
    }

    app->fb = (uint32_t *)calloc((size_t)(app->win_w * app->win_h), sizeof(uint32_t));
    if (!app->fb) {
        fprintf(stderr, "[AMIGAWEB-ERR] fb alloc failed\n");
        fflush(stderr);
    }
    uint32_t t_start = g_monotonic_ms();
    bool printed_ready = false;

    while (app->running && app->fb) {
        if (app->dirty) {
            uint32_t t_r0 = g_monotonic_ms();
            aw_render_frame(app);
            uint32_t t_r1 = g_monotonic_ms();
            app->last_render_ms = t_r1 - t_r0;
            amiga_wb_win_blit(app->wb_win, app->fb, (unsigned long)app->win_w, (unsigned long)app->win_h);
            app->last_blit_ms = g_monotonic_ms() - t_r1;
            app->dirty = false;
            if (!printed_ready) {
                printed_ready = true;
                aw_tab_t *at = &app->tabs[app->active_tab];
                if (app->mem_stats || app->perf_stats) {
                    uint32_t gh = 0, gm = 0; size_t gb = 0;
                    aw_glyph_cache_stats(&gh, &gm, &gb);
                    printf("[AMIGAWEB-PERF] render_ms=%u blit_ms=%u glyph_hits=%u glyph_misses=%u glyph_bytes=%lu http_hits=%u http_misses=%u rad_hits=%u hmem_free=%u rad=%u ca=%s profile=%s\n",
                           (unsigned)app->last_render_ms, (unsigned)app->last_blit_ms,
                           (unsigned)gh, (unsigned)gm, (unsigned long)gb,
                           (unsigned)app->http_cache_hits, (unsigned)app->http_cache_misses,
                           (unsigned)app->rad_cache_hits,
                           (unsigned)app->hmem_free_mib, (unsigned)app->rad_count,
                           app->use_full_ca ? "full" : "fast",
                           app->low_mem ? "low" : (app->high_mem ? "high" : "std"));
                    fflush(stdout);
                }
                printf("[AMIGAWEB-READY] tab='%s' url='%s' status=%ld http=%s tls=%d\n",
                       at->title, at->url, at->last_status,
                       at->http_ver[0] ? at->http_ver : "NONE",
                       at->is_tls ? 1 : 0);
                fflush(stdout);
                t_start = g_monotonic_ms();
            }
        }
        amiga_wb_event_t ev;
        if (amiga_wb_win_poll_event(app->wb_win, &ev, 50) > 0) {
            if (ev.type == AMIGA_WB_EV_CLOSE) {
                app->running = false;
            } else if (ev.type == AMIGA_WB_EV_MOUSE_DOWN) {
                aw_handle_click(app, ev.x, ev.y);
            } else if (ev.type == AMIGA_WB_EV_KEY && app->url_focused) {
                size_t ul = strlen(app->url_edit);
                if (ev.code == 27) {
                    app->url_focused = false;
                    app->dirty = true;
                } else if (ev.code == '\r' || ev.code == '\n') {
                    app->url_focused = false;
                    aw_navigate(app, &app->tabs[app->active_tab], app->url_edit, true);
                } else if (ev.code == 8 || ev.code == 127) {
                    if (ul > 0) app->url_edit[ul - 1] = 0;
                    app->dirty = true;
                } else if (ev.code >= 32 && ev.code < 127 && ul + 1 < sizeof(app->url_edit)) {
                    app->url_edit[ul] = (char)ev.code;
                    app->url_edit[ul + 1] = 0;
                    app->dirty = true;
                }
            } else if (ev.type == AMIGA_WB_EV_KEY && !app->url_focused) {
                aw_tab_t *at = &app->tabs[app->active_tab];
                int vh = app->win_h - AW_CHROME_TOP - (app->show_devtools ? AW_DEVTOOLS_H : 0) - ((app->download_count > 0) ? AW_SHELF_H : 0);
                int max_s = (at->content_h > vh) ? (at->content_h - vh) : 0;
                if (ev.code == 27) {
                    at->focused_field = -1;
                    app->dirty = true;
                } else if (ev.code == '\t' && at->forms && at->form_count > 0) {
                    int start = (at->focused_field >= 0 && at->focused_field < at->form_count) ? at->focused_field : -1;
                    for (int step = 1; step <= at->form_count; step++) {
                        int cand = (start + step) % at->form_count;
                        if (!at->forms[cand].is_submit && strcasecmp(at->forms[cand].input_type, "hidden") != 0) {
                            at->focused_field = cand;
                            app->dirty = true;
                            break;
                        }
                    }
                } else if (at->forms && at->focused_field >= 0 && at->focused_field < at->form_count) {
                    aw_form_field_t *ff = &at->forms[at->focused_field];
                    size_t vl = strlen(ff->value);
                    if (ev.code == '\r' || ev.code == '\n') {
                        aw_submit_form(app, at, at->focused_field);
                    } else if (ev.code == 8 || ev.code == 127) {
                        if (vl > 0) ff->value[vl - 1] = 0;
                        app->dirty = true;
                    } else if (ev.code >= 32 && ev.code < 127 && vl + 1 < sizeof(ff->value)) {
                        ff->value[vl] = (char)ev.code;
                        ff->value[vl + 1] = 0;
                        app->dirty = true;
                    }
                } else if (ev.code == 'j' || ev.code == 'J') {
                    if (at->scroll_y < max_s) { at->scroll_y += 60; if (at->scroll_y > max_s) at->scroll_y = max_s; app->dirty = true; }
                } else if (ev.code == 'k' || ev.code == 'K') {
                    at->scroll_y = at->scroll_y > 60 ? at->scroll_y - 60 : 0; app->dirty = true;
                } else if (ev.code == ' ') {
                    if (at->scroll_y < max_s) { at->scroll_y += 240; if (at->scroll_y > max_s) at->scroll_y = max_s; app->dirty = true; }
                } else if (ev.code == 'g') {
                    if (at->scroll_y != 0) { at->scroll_y = 0; app->dirty = true; }
                } else if (ev.code == 'G') {
                    if (at->scroll_y != max_s) { at->scroll_y = max_s; app->dirty = true; }
                } else if (ev.code == '/') {
                    app->url_focused = true;
                    snprintf(app->url_edit, sizeof(app->url_edit), "%s", at->url);
                    app->dirty = true;
                } else if (ev.code == 'b' || ev.code == 'B') {
                    if (at->hist_pos > 1) { at->hist_pos--; aw_navigate(app, at, at->history[at->hist_pos - 1], false); }
                } else if (ev.code == 'r' || ev.code == 'R') {
                    aw_navigate(app, at, at->url, false);
                }
            } else if (ev.type == AMIGA_WB_EV_RAWKEY && !app->url_focused) {
                aw_tab_t *at = &app->tabs[app->active_tab];
                if (at->focused_field < 0) {
                    int vh = app->win_h - AW_CHROME_TOP - (app->show_devtools ? AW_DEVTOOLS_H : 0) - ((app->download_count > 0) ? AW_SHELF_H : 0);
                    int max_s = (at->content_h > vh) ? (at->content_h - vh) : 0;
                    if (ev.code == 0x4C) { at->scroll_y = at->scroll_y > 60 ? at->scroll_y - 60 : 0; app->dirty = true; }
                    else if (ev.code == 0x4D) { if (at->scroll_y < max_s) { at->scroll_y += 60; if (at->scroll_y > max_s) at->scroll_y = max_s; app->dirty = true; } }
                    else if (ev.code == 0x48) { at->scroll_y = at->scroll_y > 240 ? at->scroll_y - 240 : 0; app->dirty = true; }
                    else if (ev.code == 0x49) { if (at->scroll_y < max_s) { at->scroll_y += 240; if (at->scroll_y > max_s) at->scroll_y = max_s; app->dirty = true; } }
                    else if (ev.code == 0x70) { if (at->scroll_y != 0) { at->scroll_y = 0; app->dirty = true; } }
                    else if (ev.code == 0x71) { if (at->scroll_y != max_s) { at->scroll_y = max_s; app->dirty = true; } }
                }
            }
        }
        if (app->hold_ms > 0 && (int)(g_monotonic_ms() - t_start) >= app->hold_ms) {
            app->running = false;
        }
    }

    amiga_wb_win_close(app->wb_win);
    free(app->fb);
    for (int i = 0; i < app->tab_count; i++) aw_tab_free_all(&app->tabs[i]);
    aw_http_cache_clear(app);
    aw_img_cache_clear(app);
    aw_render_shutdown();
    aw_net_shutdown();
    free(app);
    return 0;
}
