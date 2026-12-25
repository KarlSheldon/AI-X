#define _GNU_SOURCE
#include "aw_common.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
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
    if (!rel || !rel[0]) { snprintf(out, cap, "%s", base ? base : ""); return; }
    if (strstr(rel, "://") || strncasecmp(rel, "SYS:", 4) == 0 || strncasecmp(rel, "RAM:", 4) == 0) {
        snprintf(out, cap, "%s", rel);
        return;
    }
    if (!base || !base[0]) { snprintf(out, cap, "%s", rel); return; }
    if (rel[0] == '/') {
        const char *scheme = strstr(base, "://");
        if (scheme) {
            const char *slash = strchr(scheme + 3, '/');
            size_t plen = slash ? (size_t)(slash - base) : strlen(base);
            if (plen >= cap - 1) plen = cap - 1;
            memcpy(out, base, plen);
            out[plen] = 0;
            strncat(out, rel, cap - 1 - strlen(out));
            return;
        }
    }
    const char *ls = strrchr(base, '/');
    if (ls) {
        size_t plen = (size_t)(ls + 1 - base);
        if (plen >= cap - 1) plen = cap - 1;
        memcpy(out, base, plen);
        out[plen] = 0;
        strncat(out, rel, cap - 1 - strlen(out));
    } else {
        snprintf(out, cap, "%s", rel);
    }
}

int aw_tab_new(aw_app_t *app, const char *url) {
    if (app->tab_count >= AW_MAX_TABS) return app->active_tab;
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
    aw_tab_clear_doc(&app->tabs[idx]);
    for (int i = idx; i < app->tab_count - 1; i++) app->tabs[i] = app->tabs[i + 1];
    app->tab_count--;
    if (app->active_tab >= app->tab_count) app->active_tab = app->tab_count - 1;
    app->dirty = true;
}

int aw_navigate(aw_app_t *app, aw_tab_t *tab, const char *url, bool push_hist) {
    if (!tab || !url || !url[0]) return -1;
    char norm_url[AW_MAX_URL];
    if (!strstr(url, "://") &&
        strncasecmp(url, "SYS:", 4) != 0 &&
        strncasecmp(url, "RAM:", 4) != 0 &&
        strncasecmp(url, "DH0:", 4) != 0 &&
        url[0] != '/') {
        snprintf(norm_url, sizeof(norm_url), "https://%s", url);
        url = norm_url;
    }
    snprintf(tab->url, sizeof(tab->url), "%s", url);
    if (push_hist) {
        if (tab->hist_pos < tab->hist_len) tab->hist_len = tab->hist_pos;
        if (tab->hist_len < AW_MAX_HISTORY) {
            snprintf(tab->history[tab->hist_len++], AW_MAX_URL, "%s", url);
            tab->hist_pos = tab->hist_len;
        }
    }
    aw_net_resp_t resp;
    int rc = aw_net_fetch(app, url, "GET", NULL, 0, &resp);
    tab->last_status = resp.status;
    if (rc != 0 || !resp.body) {
        char err_html[1024];
        snprintf(err_html, sizeof(err_html),
                 "<html><head><title>Load Error</title></head>"
                 "<body style=\"background:#1c1215;color:#fed7d7\">"
                 "<h1>Cannot Load Page</h1><p>%.256s</p><p>%.200s</p></body></html>",
                 url, resp.err[0] ? resp.err : "Network error");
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

    if (strstr(resp.content_type, "svg")) {
        char wrap[16384];
        snprintf(wrap, sizeof(wrap), "<html><head><title>SVG Viewer</title></head><body>%s</body></html>",
                 (const char *)resp.body);
        aw_dom_parse_html(app, tab, wrap, strlen(wrap));
    } else if (strstr(resp.content_type, "html") || strcasestr((const char *)resp.body, "<html") ||
               strcasestr((const char *)resp.body, "<!doctype")) {
        aw_dom_parse_html(app, tab, (const char *)resp.body, resp.body_len);
        aw_run_page_scripts(app, tab);
    } else {
        /* Plain text / JSON / CSS / JS display */
        char *wrap = (char *)malloc(resp.body_len + 256);
        if (wrap) {
            snprintf(wrap, resp.body_len + 256,
                     "<html><head><title>%s</title></head><body><pre>%s</pre></body></html>",
                     url, (const char *)resp.body);
            aw_dom_parse_html(app, tab, wrap, strlen(wrap));
            free(wrap);
        }
    }
    aw_net_resp_free(&resp);
    aw_layout_tab(app, tab, app->win_w);
    if (app->wb_win >= 0) {
        char wt[160];
        snprintf(wt, sizeof(wt), "AmigaWeb - %.140s", tab->title[0] ? tab->title : tab->url);
        amiga_wb_win_set_title(app->wb_win, wt);
    }
    app->dirty = true;
    return 0;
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
                else { app->active_tab = i; app->dirty = true; }
                return;
            }
            tx += tw;
        }
        if (x >= tx && x < tx + 28) aw_tab_new(app, "SYS:Samples/welcome_web.html");
        return;
    }
    if (y < AW_CHROME_TOP) {
        app->url_focused = false;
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
        if (x < 92) { app->devtools_tab = 0; app->dirty = true; }
        else if (x < 182) { app->devtools_tab = 1; app->dirty = true; }
        return;
    }
    const char *href = aw_hit_test_link(tab, x, y - AW_CHROME_TOP);
    if (href) {
        char full[AW_MAX_URL];
        aw_resolve_url(tab->url, href, full, sizeof(full));
        aw_navigate(app, tab, full, true);
    }
}

int main(int argc, char **argv) {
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
    strcpy(app->bookmarks[0][0], "Welcome");
    strcpy(app->bookmarks[0][1], "SYS:Samples/welcome_web.html");
    strcpy(app->bookmarks[1][0], "SVG Demo");
    strcpy(app->bookmarks[1][1], "SYS:Samples/Web/sample.svg");
    app->bookmark_count = 2;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--url") == 0 && i + 1 < argc) url = argv[++i];
        else if (strcmp(argv[i], "--download") == 0 && i + 1 < argc) dl_url = argv[++i];
        else if (strcmp(argv[i], "--insecure") == 0) app->insecure_tls = true;
        else if (strcmp(argv[i], "--open-devtools") == 0) app->show_devtools = true;
        else if (strcmp(argv[i], "--devtools-network") == 0) { app->show_devtools = true; app->devtools_tab = 1; }
        else if (strcmp(argv[i], "--dump-dom") == 0) dump_dom = true;
        else if (strcmp(argv[i], "--ready-marker") == 0 && i + 1 < argc)
            snprintf(app->ready_marker, sizeof(app->ready_marker), "%s", argv[++i]);
        else if (strcmp(argv[i], "--hold-ms") == 0 && i + 1 < argc) app->hold_ms = atoi(argv[++i]);
        else if (argv[i][0] != '-') url = argv[i];
    }

    aw_net_init();
    aw_render_init();
    aw_refresh_downloads_dir(app);

    if (dl_url) {
        char saved[256] = "";
        size_t bytes = 0;
        int rc = aw_net_download(app, dl_url, saved, sizeof(saved), &bytes);
        printf("[AW-DL] rc=%d saved='%s' bytes=%lu\n", rc, saved, (unsigned long)bytes);
        fflush(stdout);
        if (dump_dom || app->hold_ms <= 0) {
            aw_render_shutdown();
            aw_net_shutdown();
            free(app);
            return (rc == 0) ? 0 : 1;
        }
    }

    aw_tab_new(app, url);
    if (dump_dom) aw_dom_dump(&app->tabs[app->active_tab]);
    if (app->ready_marker[0]) {
        printf("%s\n", app->ready_marker);
        fflush(stdout);
    }

    app->wb_win = amiga_wb_win_open("AmigaWeb 1.0 (MC68060)", (unsigned long)app->win_w, (unsigned long)app->win_h, 0);
    if (app->wb_win < 0) {
        /* Headless fallback: already loaded, executed JS/Wasm/Lua, dumped DOM if asked */
        aw_render_shutdown();
        aw_net_shutdown();
        free(app);
        return 0;
    }

    app->fb = (uint32_t *)calloc((size_t)(app->win_w * app->win_h), sizeof(uint32_t));
    uint32_t t_start = g_monotonic_ms();
    bool printed_ready = false;

    while (app->running && app->fb) {
        if (app->dirty) {
            aw_render_frame(app);
            amiga_wb_win_blit(app->wb_win, app->fb, (unsigned long)app->win_w, (unsigned long)app->win_h);
            app->dirty = false;
            if (!printed_ready) {
                printed_ready = true;
                aw_tab_t *at = &app->tabs[app->active_tab];
                printf("[AMIGAWEB-READY] tab='%s' url='%s' status=%ld http=%s tls=%d\n",
                       at->title, at->url, at->last_status,
                       at->http_ver[0] ? at->http_ver : "NONE",
                       at->is_tls ? 1 : 0);
                fflush(stdout);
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
                if (ev.code == '\r' || ev.code == '\n') {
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
            }
        }
        if (app->hold_ms > 0 && (int)(g_monotonic_ms() - t_start) >= app->hold_ms) {
            app->running = false;
        }
    }

    amiga_wb_win_close(app->wb_win);
    free(app->fb);
    for (int i = 0; i < app->tab_count; i++) aw_tab_clear_doc(&app->tabs[i]);
    aw_render_shutdown();
    aw_net_shutdown();
    free(app);
    return 0;
}
