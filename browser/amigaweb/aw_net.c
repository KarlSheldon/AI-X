#define _POSIX_C_SOURCE 200809L
#include "aw_common.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <sys/stat.h>
#include <curl/curl.h>
#include <amigaos68k/amiga_lvo.h>

static uint32_t aw_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL);
}

typedef struct aw_mem {
    uint8_t *buf;
    size_t len;
    size_t cap;
    char content_type[96];
    char content_enc[32];
} aw_mem_t;

static size_t aw_write_cb(void *ptr, size_t size, size_t nmemb, void *ud) {
    aw_mem_t *m = (aw_mem_t *)ud;
    size_t n = size * nmemb;
    if (m->len + n > 4U * 1024U * 1024U) return 0; /* 4 MiB cap */
    if (m->len + n + 1 > m->cap) {
        size_t nc = m->cap ? m->cap * 2 : 8192;
        while (nc < m->len + n + 1) nc *= 2;
        uint8_t *nb = (uint8_t *)realloc(m->buf, nc);
        if (!nb) return 0;
        m->buf = nb;
        m->cap = nc;
    }
    memcpy(m->buf + m->len, ptr, n);
    m->len += n;
    m->buf[m->len] = 0;
    return n;
}

static size_t aw_hdr_cb(char *buf, size_t size, size_t nmemb, void *ud) {
    aw_mem_t *m = (aw_mem_t *)ud;
    size_t n = size * nmemb;
    if (n > 17 && strncasecmp(buf, "Content-Encoding:", 17) == 0) {
        const char *p = buf + 17;
        while (*p == ' ' || *p == '\t') p++;
        size_t k = 0;
        while (k + 1 < sizeof(m->content_enc) && p[k] && p[k] != '\r' && p[k] != '\n') {
            m->content_enc[k] = p[k];
            k++;
        }
        m->content_enc[k] = 0;
    } else if (n > 13 && strncasecmp(buf, "Content-Type:", 13) == 0) {
        const char *p = buf + 13;
        while (*p == ' ' || *p == '\t') p++;
        size_t k = 0;
        while (k + 1 < sizeof(m->content_type) && p[k] && p[k] != '\r' && p[k] != '\n') {
            m->content_type[k] = p[k];
            k++;
        }
        m->content_type[k] = 0;
    }
    return n;
}

static CURL *g_aw_curl = NULL;

int aw_net_init(void) {
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) return -1;
    g_aw_curl = curl_easy_init();
    return 0;
}

void aw_net_shutdown(void) {
    if (g_aw_curl) { curl_easy_cleanup(g_aw_curl); g_aw_curl = NULL; }
    curl_global_cleanup();
}

void aw_net_resp_free(aw_net_resp_t *r) {
    if (!r) return;
    free(r->body);
    memset(r, 0, sizeof(*r));
}

static void aw_map_local_path(const char *url, char *out, size_t cap) {
    const char *p = url;
    if (strncasecmp(p, "file://", 7) == 0) p += 7;
    if (strncasecmp(p, "SYS:", 4) == 0) {
        snprintf(out, cap, "/sys%s%s", (p[4] && p[4] != '/') ? "/" : "", p + 4);
    } else if (strncasecmp(p, "RAM:", 4) == 0) {
        snprintf(out, cap, "/tmp%s%s", (p[4] && p[4] != '/') ? "/" : "", p + 4);
    } else if (strncasecmp(p, "DH0:", 4) == 0) {
        snprintf(out, cap, "/sys%s%s", (p[4] && p[4] != '/') ? "/" : "", p + 4);
    } else {
        snprintf(out, cap, "%s", p);
    }
}

static int aw_fetch_local(aw_app_t *app, const char *url, aw_net_resp_t *out) {
    uint32_t t0 = aw_now_ms();
    char path[AW_MAX_URL];
    aw_map_local_path(url, path, sizeof(path));
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        snprintf(out->err, sizeof(out->err), "Cannot open %.140s", path);
        out->status = 404;
        aw_log_net(app, "FILE", url, 404, "local", "none", 0, aw_now_ms() - t0);
        return -1;
    }
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    if (sz < 0) sz = 0;
    if (sz > 4 * 1024 * 1024) sz = 4 * 1024 * 1024;
    fseek(fp, 0, SEEK_SET);
    out->body = (uint8_t *)malloc((size_t)sz + 1);
    if (!out->body) { fclose(fp); return -1; }
    out->body_len = fread(out->body, 1, (size_t)sz, fp);
    out->body[out->body_len] = 0;
    fclose(fp);
    out->status = 200;
    strcpy(out->http_ver, "LOCAL");
    snprintf(out->final_url, sizeof(out->final_url), "%s", url);
    if (strstr(path, ".html") || strstr(path, ".htm")) strcpy(out->content_type, "text/html");
    else if (strstr(path, ".css")) strcpy(out->content_type, "text/css");
    else if (strstr(path, ".svg")) strcpy(out->content_type, "image/svg+xml");
    else if (strstr(path, ".png")) strcpy(out->content_type, "image/png");
    else if (strstr(path, ".jpg") || strstr(path, ".jpeg")) strcpy(out->content_type, "image/jpeg");
    else if (strstr(path, ".webp")) strcpy(out->content_type, "image/webp");
    else if (strstr(path, ".json")) strcpy(out->content_type, "application/json");
    else strcpy(out->content_type, "application/octet-stream");
    out->elapsed_ms = aw_now_ms() - t0;
    aw_log_net(app, "FILE", url, 200, "local", "none", out->body_len, out->elapsed_ms);
    return 0;
}

int aw_net_fetch(aw_app_t *app, const char *url, const char *method,
                 const char *body_in, size_t body_in_len, aw_net_resp_t *out) {
    memset(out, 0, sizeof(*out));
    if (!url || !url[0]) return -1;
    if (strncasecmp(url, "file://", 7) == 0 ||
        strncasecmp(url, "SYS:", 4) == 0 ||
        strncasecmp(url, "RAM:", 4) == 0 ||
        url[0] == '/') {
        return aw_fetch_local(app, url, out);
    }

    uint32_t t0 = aw_now_ms();
    CURL *c = g_aw_curl ? g_aw_curl : curl_easy_init();
    if (!c) {
        strcpy(out->err, "curl_easy_init failed");
        return -1;
    }
    if (c == g_aw_curl) curl_easy_reset(c);
    aw_mem_t mem;
    memset(&mem, 0, sizeof(mem));
    curl_easy_setopt(c, CURLOPT_URL, url);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_MAXREDIRS, 8L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 240L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 120L);
    curl_easy_setopt(c, CURLOPT_USERAGENT, "AmigaWeb/1.0 (AmigaOS68k MC68060) libcurl/8.11.1");
    curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, "br, gzip, deflate");
    curl_easy_setopt(c, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_2TLS);
    if (app && app->insecure_tls) {
        curl_easy_setopt(c, CURLOPT_CAINFO, "/dev/null");
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 0L);
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 0L);
    } else {
        curl_easy_setopt(c, CURLOPT_CAINFO, "/etc/ssl/certs/ca-certificates.crt");
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 2L);
    }
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, aw_write_cb);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &mem);
    curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, aw_hdr_cb);
    curl_easy_setopt(c, CURLOPT_HEADERDATA, &mem);
    curl_easy_setopt(c, CURLOPT_ERRORBUFFER, out->err);
    if (method && strcasecmp(method, "POST") == 0) {
        curl_easy_setopt(c, CURLOPT_POST, 1L);
        curl_easy_setopt(c, CURLOPT_POSTFIELDS, body_in ? body_in : "");
        curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE, (long)body_in_len);
    }
    CURLcode rc = curl_easy_perform(c);
    long hv = 0;
    char *eff = NULL;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &out->status);
    curl_easy_getinfo(c, CURLINFO_HTTP_VERSION, &hv);
    curl_easy_getinfo(c, CURLINFO_EFFECTIVE_URL, &eff);
    if (hv == CURL_HTTP_VERSION_2_0 || hv == CURL_HTTP_VERSION_2TLS) strcpy(out->http_ver, "HTTP/2");
    else if (hv == CURL_HTTP_VERSION_1_0) strcpy(out->http_ver, "HTTP/1.0");
    else strcpy(out->http_ver, "HTTP/1.1");
    snprintf(out->final_url, sizeof(out->final_url), "%s", eff ? eff : url);
    out->is_tls = (strncasecmp(out->final_url, "https://", 8) == 0);
    snprintf(out->content_type, sizeof(out->content_type), "%s", mem.content_type);
    snprintf(out->content_enc, sizeof(out->content_enc), "%s", mem.content_enc[0] ? mem.content_enc : "identity");
    out->body = mem.buf;
    out->body_len = mem.len;
    out->elapsed_ms = aw_now_ms() - t0;
    if (c != g_aw_curl) curl_easy_cleanup(c);

    aw_log_net(app, method ? method : "GET", url, out->status, out->http_ver,
               out->content_enc, out->body_len, out->elapsed_ms);
    if (rc != CURLE_OK) {
        if (!out->err[0]) snprintf(out->err, sizeof(out->err), "%s", curl_easy_strerror(rc));
        return -1;
    }
    return 0;
}

static size_t aw_dl_write_cb(void *ptr, size_t size, size_t nmemb, void *ud) {
    return fwrite(ptr, size, nmemb, (FILE *)ud);
}

static void aw_url_filename(const char *url, char *out, size_t cap) {
    const char *slash = strrchr(url, '/');
    const char *name = slash ? slash + 1 : url;
    size_t k = 0;
    while (name[k] && name[k] != '?' && name[k] != '#' && k + 1 < cap) {
        out[k] = name[k];
        k++;
    }
    out[k] = 0;
    if (!out[0]) snprintf(out, cap, "download.bin");
}

int aw_net_download(aw_app_t *app, const char *url, char *saved_path, size_t cap, size_t *out_bytes) {
    if (out_bytes) *out_bytes = 0;
    aw_refresh_downloads_dir(app);
    mkdir(app->downloads_dir_posix, 0755);
    char fname[96];
    aw_url_filename(url, fname, sizeof(fname));
    char dest[320];
    snprintf(dest, sizeof(dest), "%s/%s", app->downloads_dir_posix, fname);

    uint32_t t0 = aw_now_ms();
    FILE *fp = fopen(dest, "wb");
    if (!fp) {
        aw_log_console(app, 'E', "Download failed: cannot open destination file");
        return -1;
    }
    CURL *c = g_aw_curl ? g_aw_curl : curl_easy_init();
    if (!c) { fclose(fp); return -1; }
    if (c == g_aw_curl) curl_easy_reset(c);
    char errbuf[160] = "";
    curl_easy_setopt(c, CURLOPT_URL, url);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 240L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 120L);
    curl_easy_setopt(c, CURLOPT_USERAGENT, "AmigaWeb/1.0 (AmigaOS68k MC68060)");
    if (app && app->insecure_tls) {
        curl_easy_setopt(c, CURLOPT_CAINFO, "/dev/null");
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 0L);
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 0L);
    } else {
        curl_easy_setopt(c, CURLOPT_CAINFO, "/etc/ssl/certs/ca-certificates.crt");
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 2L);
    }
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, aw_dl_write_cb);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, fp);
    curl_easy_setopt(c, CURLOPT_ERRORBUFFER, errbuf);
    CURLcode rc = curl_easy_perform(c);
    long status = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
    if (c != g_aw_curl) curl_easy_cleanup(c);
    long sz = ftell(fp);
    fclose(fp);
    if (sz < 0) sz = 0;

    if (saved_path && cap) snprintf(saved_path, cap, "%s", dest);
    if (out_bytes) *out_bytes = (size_t)sz;
    if (app && app->download_count < AW_MAX_DOWNLOADS) {
        aw_download_entry_t *de = &app->downloads[app->download_count++];
        snprintf(de->filename, sizeof(de->filename), "%.*s", (int)sizeof(de->filename) - 1, fname);
        snprintf(de->full_path, sizeof(de->full_path), "%.*s", (int)sizeof(de->full_path) - 1, dest);
        de->bytes = (size_t)sz;
        de->ok = (rc == CURLE_OK && status >= 200 && status < 400);
        snprintf(de->status, sizeof(de->status), de->ok ? "Saved" : "Failed");
    }
    aw_log_net(app, "DL", url, status, "HTTP", "stream", (size_t)sz, aw_now_ms() - t0);
    if (rc != CURLE_OK) {
        char m[200];
        snprintf(m, sizeof(m), "Download error: %s", errbuf[0] ? errbuf : curl_easy_strerror(rc));
        aw_log_console(app, 'E', m);
        return -1;
    }
    char okm[320];
    snprintf(okm, sizeof(okm), "Downloaded %s (%ld bytes) -> %s", fname, sz, app->downloads_dir_amiga);
    aw_log_console(app, 'I', okm);
    return 0;
}

int aw_net_ws_roundtrip(aw_app_t *app, const char *ws_url, const char *msg, char *reply, size_t cap) {
    if (!ws_url || !msg || !reply || cap == 0) return -1;
    reply[0] = 0;
    CURL *c = curl_easy_init();
    if (!c) return -1;
    curl_easy_setopt(c, CURLOPT_URL, ws_url);
    curl_easy_setopt(c, CURLOPT_CONNECT_ONLY, 2L); /* WebSocket mode */
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 30L);
    if (app && app->insecure_tls) {
        curl_easy_setopt(c, CURLOPT_CAINFO, "/dev/null");
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 0L);
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 0L);
    } else {
        curl_easy_setopt(c, CURLOPT_CAINFO, "/etc/ssl/certs/ca-certificates.crt");
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 2L);
    }
    CURLcode rc = curl_easy_perform(c);
    if (rc != CURLE_OK) {
        char em[192];
        snprintf(em, sizeof(em), "WebSocket connect error: %s", curl_easy_strerror(rc));
        aw_log_console(app, 'E', em);
        curl_easy_cleanup(c);
        return -1;
    }
    size_t sent = 0, rlen = 0;
    rc = curl_ws_send(c, msg, strlen(msg), &sent, 0, CURLWS_TEXT);
    if (rc == CURLE_OK) {
        const struct curl_ws_frame *meta = NULL;
        for (int tries = 0; tries < 30; tries++) {
            rc = curl_ws_recv(c, reply, cap - 1, &rlen, &meta);
            if (rc == CURLE_OK) {
                reply[rlen] = 0;
                break;
            }
            if (rc != CURLE_AGAIN) break;
            struct timespec ts = { 0, 20000000L };
            nanosleep(&ts, NULL);
        }
    }
    size_t cl = 0;
    curl_ws_send(c, "", 0, &cl, 0, CURLWS_CLOSE);
    curl_easy_cleanup(c);
    aw_log_net(app, "WS", ws_url, rc == CURLE_OK ? 101 : 0, "RFC6455", "text", rlen, 0);
    return (rc == CURLE_OK && rlen > 0) ? 0 : -1;
}
