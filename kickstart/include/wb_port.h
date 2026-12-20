#ifndef WB_PORT_H
#define WB_PORT_H

/* Clean-room portability layer so Kickstart 3.1/3.2 libraries (Utility, Keymap,
 * Locale, IFFParse, Icon, Fonts, Datatypes, Layers, Commodities) compile cleanly
 * BOTH in freestanding MC68060 ROM (-DPFS3_FREESTANDING) AND in native host
 * C11 unit tests (Linux GCC/Clang & Windows 11 MSVC). */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdarg.h>
#include "exec/types.h"

#ifdef PFS3_FREESTANDING
#include "k68_kernel.h"
#define wb_malloc(n)          k68_malloc(n)
#define wb_zalloc(n)          k68_zalloc(n)
#define wb_free(p)            k68_free(p)
#define wb_memset(d,c,n)      k68_memset(d,c,n)
#define wb_memcpy(d,s,n)      k68_memcpy(d,s,n)
#define wb_memcmp(a,b,n)      k68_memcmp(a,b,n)
#define wb_strlen(s)          k68_strlen(s)
#define wb_strcmp(a,b)        k68_strcmp(a,b)
#define wb_stricmp(a,b)       k68_stricmp(a,b)
#define wb_strncmp(a,b,n)     k68_strncmp(a,b,n)
#define wb_strnicmp(a,b,n)    k68_strnicmp(a,b,n)
#define wb_strcpy(d,s)        k68_strcpy(d,s)
#define wb_strncpy(d,s,n)     k68_strncpy(d,s,n)
#define wb_strcat(d,s)        k68_strcat(d,s)
#define wb_strchr(s,c)        k68_strchr(s,c)
#define wb_strstr(h,n)        k68_strstr(h,n)
#define wb_snprintf           k68_snprintf
#define wb_vsnprintf          k68_vsnprintf
#define wb_atoi(s)            k68_atoi(s)

static inline int wb_file_read_all(const char *path, uint8_t **out_buf, uint32_t *out_len) {
    fs_stat_t st;
    if (!path || vfs_stat(path, &st) != 0 || st.size > (16U * 1024U * 1024U)) return -1;
    uint32_t sz = (uint32_t)st.size;
    uint8_t *buf = (uint8_t *)k68_malloc(sz ? sz + 1 : 1);
    if (!buf) return -1;
    uint32_t got = 0;
    if (sz > 0 && vfs_read_all(path, buf, sz, &got) != 0) {
        k68_free(buf);
        return -1;
    }
    buf[got] = 0;
    *out_buf = buf;
    if (out_len) *out_len = got;
    return 0;
}
static inline int wb_file_write_all(const char *path, const void *buf, uint32_t len) {
    return vfs_write_all(path, buf, len);
}
static inline int wb_file_delete(const char *path) { return vfs_unlink(path); }
static inline int wb_file_exists(const char *path) {
    fs_stat_t st;
    return (path && vfs_stat(path, &st) == 0) ? 1 : 0;
}
static inline uint32_t wb_millis(void) { return pv_r32(KPV_RTC_BASE + 0x08); }
static inline uint32_t wb_unix_time(void) { return pv_r32(KPV_RTC_BASE + 0x00); }
#else
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _MSC_VER
#define wb_stricmp _stricmp
#define wb_strnicmp _strnicmp
#else
#include <strings.h>
#define wb_stricmp strcasecmp
#define wb_strnicmp strncasecmp
#endif
#define wb_malloc(n)          malloc(n)
#define wb_zalloc(n)          calloc(1, (n) ? (n) : 1)
#define wb_free(p)            free(p)
#define wb_memset(d,c,n)      memset(d,c,n)
#define wb_memcpy(d,s,n)      memcpy(d,s,n)
#define wb_memcmp(a,b,n)      memcmp(a,b,n)
#define wb_strlen(s)          strlen(s)
#define wb_strcmp(a,b)        strcmp(a,b)
#define wb_strncmp(a,b,n)     strncmp(a,b,n)
#define wb_strcpy(d,s)        strcpy(d,s)
#define wb_strncpy(d,s,n)     strncpy(d,s,n)
#define wb_strcat(d,s)        strcat(d,s)
#define wb_strchr(s,c)        strchr(s,c)
#define wb_strstr(h,n)        strstr(h,n)
#define wb_snprintf           snprintf
#define wb_vsnprintf          vsnprintf
#define wb_atoi(s)            atoi(s)

static inline int wb_file_read_all(const char *path, uint8_t **out_buf, uint32_t *out_len) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return -1;
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    if (sz < 0 || sz > 32 * 1024 * 1024) { fclose(fp); return -1; }
    fseek(fp, 0, SEEK_SET);
    uint8_t *buf = (uint8_t *)malloc((size_t)(sz ? sz + 1 : 1));
    if (!buf) { fclose(fp); return -1; }
    size_t got = sz > 0 ? fread(buf, 1, (size_t)sz, fp) : 0;
    fclose(fp);
    buf[got] = 0;
    *out_buf = buf;
    if (out_len) *out_len = (uint32_t)got;
    return 0;
}
static inline int wb_file_write_all(const char *path, const void *buf, uint32_t len) {
    FILE *fp = fopen(path, "wb");
    if (!fp) return -1;
    size_t wr = len > 0 ? fwrite(buf, 1, len, fp) : 0;
    fclose(fp);
    return (wr == len) ? 0 : -1;
}
static inline int wb_file_delete(const char *path) { return remove(path); }
static inline int wb_file_exists(const char *path) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return 0;
    fclose(fp);
    return 1;
}
static inline uint32_t wb_millis(void) { return (uint32_t)(clock() * 1000 / CLOCKS_PER_SEC); }
static inline uint32_t wb_unix_time(void) { return (uint32_t)time(NULL); }
#endif

static inline uint16_t wb_be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}
static inline int16_t wb_bes16(const uint8_t *p) { return (int16_t)wb_be16(p); }
static inline uint32_t wb_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}
static inline int32_t wb_bes32(const uint8_t *p) { return (int32_t)wb_be32(p); }
static inline uint16_t wb_le16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[1] << 8) | p[0]);
}
static inline uint32_t wb_le32(const uint8_t *p) {
    return ((uint32_t)p[3] << 24) | ((uint32_t)p[2] << 16) | ((uint32_t)p[1] << 8) | p[0];
}
static inline void wb_wbe16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v;
}
static inline void wb_wbe32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);  p[3] = (uint8_t)v;
}
static inline void wb_wle16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
}
static inline void wb_wle32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static inline void wb_memmove(void *d, const void *s, size_t n) {
    uint8_t *dst = (uint8_t *)d;
    const uint8_t *src = (const uint8_t *)s;
    if (dst == src || n == 0) return;
    if (dst < src) { for (size_t i = 0; i < n; i++) dst[i] = src[i]; }
    else { for (size_t i = n; i > 0; i--) dst[i - 1] = src[i - 1]; }
}

#endif /* WB_PORT_H */
