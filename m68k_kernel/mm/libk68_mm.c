#include "k68_kernel.h"
#include <stdarg.h>

/* Freestanding string/memory routines */
void *k68_memset(void *d, int c, size_t n) {
    uint8_t *p = (uint8_t *)d;
    while (n--) *p++ = (uint8_t)c;
    return d;
}
void *k68_memcpy(void *d, const void *s, size_t n) {
    uint8_t *dd = (uint8_t *)d; const uint8_t *ss = (const uint8_t *)s;
    while (n--) *dd++ = *ss++;
    return d;
}
void *memset(void *d, int c, size_t n) { return k68_memset(d, c, n); }
void *memcpy(void *d, const void *s, size_t n) { return k68_memcpy(d, s, n); }
int k68_memcmp(const void *a, const void *b, size_t n) {
    const uint8_t *pa = (const uint8_t *)a, *pb = (const uint8_t *)b;
    for (size_t i = 0; i < n; i++) if (pa[i] != pb[i]) return pa[i] - pb[i];
    return 0;
}
size_t k68_strlen(const char *s) { size_t n = 0; while (s && s[n]) n++; return n; }
int k68_strcmp(const char *a, const char *b) {
    while (*a && (*a == *b)) { a++; b++; }
    return (uint8_t)*a - (uint8_t)*b;
}
int k68_stricmp(const char *a, const char *b) {
    while (*a && *b) {
        char ca = *a++, cb = *b++;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca + 32);
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + 32);
        if (ca != cb) return (uint8_t)ca - (uint8_t)cb;
    }
    return (uint8_t)*a - (uint8_t)*b;
}
int k68_strncmp(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (a[i] != b[i]) return (uint8_t)a[i] - (uint8_t)b[i];
        if (!a[i]) return 0;
    }
    return 0;
}
int k68_strnicmp(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        char ca = a[i], cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca + 32);
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + 32);
        if (ca != cb) return (uint8_t)ca - (uint8_t)cb;
        if (!ca) return 0;
    }
    return 0;
}
char *k68_strcpy(char *d, const char *s) { char *r = d; while ((*d++ = *s++) != 0); return r; }
char *k68_strncpy(char *d, const char *s, size_t n) {
    if (!n) return d;
    size_t i = 0; for (; i < n - 1 && s[i]; i++) d[i] = s[i];
    d[i] = '\0'; return d;
}
char *k68_strcat(char *d, const char *s) { char *p = d + k68_strlen(d); while ((*p++ = *s++) != 0); return d; }
char *k68_strchr(const char *s, int c) {
    for (; *s; s++) if (*s == (char)c) return (char *)s;
    return (c == 0) ? (char *)s : NULL;
}
char *k68_strstr(const char *hay, const char *ndl) {
    size_t nl = k68_strlen(ndl); if (!nl) return (char *)hay;
    for (; *hay; hay++) if (k68_strncmp(hay, ndl, nl) == 0) return (char *)hay;
    return NULL;
}
long k68_strtol(const char *s, char **end, int base) {
    while (*s == ' ' || *s == '\t') s++;
    int neg = 0; if (*s == '-') { neg = 1; s++; } else if (*s == '+') s++;
    if (base == 0) {
        if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) { base = 16; s += 2; }
        else if (s[0] == '$') { base = 16; s++; }
        else base = 10;
    }
    long v = 0;
    while (*s) {
        int d = -1;
        if (*s >= '0' && *s <= '9') d = *s - '0';
        else if (*s >= 'a' && *s <= 'f') d = *s - 'a' + 10;
        else if (*s >= 'A' && *s <= 'F') d = *s - 'A' + 10;
        if (d < 0 || d >= base) break;
        v = v * base + d; s++;
    }
    if (end) *end = (char *)s;
    return neg ? -v : v;
}
int k68_atoi(const char *s) { return (int)k68_strtol(s, NULL, 10); }

static void emit_ch(char **p, char *end, char c) { if (*p < end) **p = c; (*p)++; }
static void emit_num(char **p, char *end, uint32_t v, int base, int upper, int neg, int w, char pad, int left) {
    const char *dg = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    char tmp[32]; int i = 0;
    if (v == 0) tmp[i++] = '0';
    while (v && i < 32) { tmp[i++] = dg[v % (uint32_t)base]; v /= (uint32_t)base; }
    int total = i + (neg ? 1 : 0);
    if (left) {
        if (neg) emit_ch(p, end, '-');
        while (i > 0) emit_ch(p, end, tmp[--i]);
        while (total < w) { emit_ch(p, end, ' '); total++; }
    } else if (pad == '0') {
        if (neg) emit_ch(p, end, '-');
        while (total < w) { emit_ch(p, end, '0'); total++; }
        while (i > 0) emit_ch(p, end, tmp[--i]);
    } else {
        while (total < w) { emit_ch(p, end, ' '); total++; }
        if (neg) emit_ch(p, end, '-');
        while (i > 0) emit_ch(p, end, tmp[--i]);
    }
}
int k68_vsnprintf(char *buf, size_t sz, const char *fmt, va_list ap) {
    if (!sz) return 0;
    char *p = buf, *end = buf + sz - 1;
    for (; *fmt; fmt++) {
        if (*fmt != '%') { emit_ch(&p, end, *fmt); continue; }
        fmt++;
        int left = 0; char pad = ' ';
        while (*fmt == '-' || *fmt == '0') {
            if (*fmt == '-') left = 1;
            else if (*fmt == '0') pad = '0';
            fmt++;
        }
        if (left) pad = ' ';
        int w = 0; while (*fmt >= '0' && *fmt <= '9') { w = w * 10 + (*fmt - '0'); fmt++; }
        if (*fmt == 'l') fmt++;
        if (*fmt == 'l') fmt++;
        switch (*fmt) {
            case '%': emit_ch(&p, end, '%'); break;
            case 'c': emit_ch(&p, end, (char)va_arg(ap, int)); break;
            case 's': {
                const char *s = va_arg(ap, const char *); if (!s) s = "(null)";
                int len = (int)k68_strlen(s);
                if (!left) { while (len < w) { emit_ch(&p, end, ' '); w--; } }
                while (*s) emit_ch(&p, end, *s++);
                if (left) { while (len < w) { emit_ch(&p, end, ' '); len++; } }
                break;
            }
            case 'd': case 'i': {
                int v = va_arg(ap, int); int neg = 0; uint32_t uv;
                if (v < 0) { neg = 1; uv = (uint32_t)(-(v + 1)) + 1U; }
                else uv = (uint32_t)v;
                emit_num(&p, end, uv, 10, 0, neg, w, pad, left); break;
            }
            case 'u': emit_num(&p, end, va_arg(ap, uint32_t), 10, 0, 0, w, pad, left); break;
            case 'x': emit_num(&p, end, va_arg(ap, uint32_t), 16, 0, 0, w, pad, left); break;
            case 'X': emit_num(&p, end, va_arg(ap, uint32_t), 16, 1, 0, w, pad, left); break;
            default: emit_ch(&p, end, '%'); if (*fmt) emit_ch(&p, end, *fmt); break;
        }
    }
    if (p > end) p = end;
    *p = '\0';
    return (int)(p - buf);
}
int k68_snprintf(char *buf, size_t sz, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); int r = k68_vsnprintf(buf, sz, fmt, ap); va_end(ap); return r;
}

/* Kernel Heap ($00300000..$006FFFFF, 4 MiB) */
typedef struct khdr { uint32_t sz; uint32_t free; uint32_t magic; struct khdr *next; } khdr_t;
#define KHEAP_MAGIC 0x4B363848U
static khdr_t *g_kh = NULL;

void k68_heap_init(void) {
    g_kh = (khdr_t *)K68_KHEAP_BASE;
    g_kh->sz = K68_KHEAP_SZ - sizeof(khdr_t);
    g_kh->free = 1; g_kh->magic = KHEAP_MAGIC; g_kh->next = NULL;
}
void *k68_malloc(size_t n) {
    if (!n) n = 8;
    n = (n + 7U) & ~7U;
    for (khdr_t *b = g_kh; b; b = b->next) {
        if (b->free && b->sz >= n) {
            if (b->sz >= n + sizeof(khdr_t) + 16U) {
                khdr_t *nx = (khdr_t *)((uint8_t *)b + sizeof(khdr_t) + n);
                nx->sz = b->sz - (uint32_t)n - sizeof(khdr_t);
                nx->free = 1; nx->magic = KHEAP_MAGIC; nx->next = b->next;
                b->sz = (uint32_t)n; b->next = nx;
            }
            b->free = 0;
            return (uint8_t *)b + sizeof(khdr_t);
        }
    }
    return NULL;
}
void *k68_zalloc(size_t n) { void *p = k68_malloc(n); if (p) k68_memset(p, 0, n); return p; }
void k68_free(void *ptr) {
    if (!ptr) return;
    khdr_t *b = (khdr_t *)((uint8_t *)ptr - sizeof(khdr_t));
    if (b->magic != KHEAP_MAGIC) return;
    b->free = 1;
    for (khdr_t *c = g_kh; c && c->next; ) {
        if (c->free && c->next->free && ((uint8_t *)c + sizeof(khdr_t) + c->sz == (uint8_t *)c->next)) {
            c->sz += sizeof(khdr_t) + c->next->sz; c->next = c->next->next;
        } else c = c->next;
    }
}

/* Global Shared Exec Memory Pool (VA $80000000..$80FFFFFF -> PA $01000000..$01FFFFFF) */
static khdr_t *g_eh = NULL;
static uint32_t g_exec_free = K68_SHARED_EXEC_SZ;

void exec_mem_init(void) {
    g_eh = (khdr_t *)K68_SHARED_EXEC_VA;
    g_eh->sz = K68_SHARED_EXEC_SZ - sizeof(khdr_t);
    g_eh->free = 1; g_eh->magic = 0x45584543U; g_eh->next = NULL;
    g_exec_free = g_eh->sz;
}
APTR exec_alloc_mem(ULONG size, ULONG flags) {
    if (!size) return NULL;
    size = (size + 7U) & ~7U;
    for (khdr_t *b = g_eh; b; b = b->next) {
        if (b->free && b->sz >= size) {
            if (b->sz >= size + sizeof(khdr_t) + 16U) {
                khdr_t *nx = (khdr_t *)((uint8_t *)b + sizeof(khdr_t) + size);
                nx->sz = b->sz - size - sizeof(khdr_t);
                nx->free = 1; nx->magic = 0x45584543U; nx->next = b->next;
                b->sz = size; b->next = nx;
            }
            b->free = 0;
            g_exec_free -= b->sz;
            APTR p = (uint8_t *)b + sizeof(khdr_t);
            if (flags & MEMF_CLEAR) k68_memset(p, 0, size);
            return p;
        }
    }
    return NULL;
}
void exec_free_mem(APTR ptr, ULONG size) {
    (void)size; if (!ptr) return;
    khdr_t *b = (khdr_t *)((uint8_t *)ptr - sizeof(khdr_t));
    if (b->magic != 0x45584543U || b->free) return;
    b->free = 1; g_exec_free += b->sz;
    for (khdr_t *c = g_eh; c && c->next; ) {
        if (c->free && c->next->free && ((uint8_t *)c + sizeof(khdr_t) + c->sz == (uint8_t *)c->next)) {
            c->sz += sizeof(khdr_t) + c->next->sz; c->next = c->next->next;
        } else c = c->next;
    }
}
APTR exec_alloc_vec(ULONG size, ULONG flags) {
    ULONG *p = (ULONG *)exec_alloc_mem(size + 4, flags);
    if (!p) return NULL;
    *p = size + 4;
    return p + 1;
}
void exec_free_vec(APTR ptr) {
    if (!ptr) return;
    ULONG *p = (ULONG *)ptr - 1;
    exec_free_mem(p, *p);
}
ULONG exec_avail_mem(ULONG flags) {
    if (flags & MEMF_TOTAL) return K68_SHARED_EXEC_SZ;
    if (flags & MEMF_LARGEST) {
        ULONG mx = 0;
        for (khdr_t *b = g_eh; b; b = b->next) if (b->free && b->sz > mx) mx = b->sz;
        return mx;
    }
    return g_exec_free;
}

/* ==================== 68060 3-Level Paged MMU & COW Frame Allocator ==================== */
extern void k68_enable_mmu_asm(uint32_t srp, uint32_t urp, uint32_t dtt0);
extern void k68_set_urp_asm(uint32_t urp);
extern void k68_pflusha_asm(void);

#define POSIX_FRAMES (K68_POSIX_POOL_SZ / 4096U) /* 8192 frames */
static uint16_t g_frame_ref[POSIX_FRAMES];
static uint32_t g_srp = 0;
static uint32_t g_urp = 0;

static uint32_t alloc_pt_page(void) {
    /* 68060 root/pointer tables are 512 bytes (128x4B) aligned to 512B; page tables are 256B aligned to 256B */
    uint8_t *raw = (uint8_t *)k68_zalloc(512 + 512);
    if (!raw) return 0;
    uint32_t addr = ((uint32_t)(uintptr_t)raw + 511U) & ~511U;
    k68_memset((void *)addr, 0, 512);
    return addr;
}

uint32_t mmu68_alloc_frame(void) {
    for (uint32_t i = 0; i < POSIX_FRAMES; i++) {
        if (g_frame_ref[i] == 0) {
            g_frame_ref[i] = 1;
            uint32_t pa = K68_POSIX_POOL_PA + i * 4096U;
            k68_memset((void *)pa, 0, 4096);
            return pa;
        }
    }
    return 0;
}
void mmu68_free_frame(uint32_t pa) {
    if (pa < K68_POSIX_POOL_PA || pa >= K68_POSIX_POOL_PA + K68_POSIX_POOL_SZ) return;
    uint32_t i = (pa - K68_POSIX_POOL_PA) / 4096U;
    if (g_frame_ref[i] > 0) g_frame_ref[i]--;
}

static void map_4k(uint32_t root, uint32_t va, uint32_t pa, uint32_t pte_flags) {
    uint32_t ri = (va >> 25) & 0x7FU;
    uint32_t pi = (va >> 18) & 0x7FU;
    uint32_t pgi = (va >> 12) & 0x3FU;
    uint32_t *rt = (uint32_t *)root;
    if ((rt[ri] & 3U) < 2U) rt[ri] = alloc_pt_page() | 0x02U;
    uint32_t *pt = (uint32_t *)(rt[ri] & 0xFFFFFE00U);
    if ((pt[pi] & 3U) < 2U) pt[pi] = alloc_pt_page() | 0x02U;
    uint32_t *pg = (uint32_t *)(pt[pi] & 0xFFFFFF00U);
    pg[pgi] = (pa & 0xFFFFF000U) | pte_flags | 0x01U;
}

static void populate_shared_maps(uint32_t root, bool is_super) {
    /* 0..16 MiB identity map (Vectors, KRAM, Ext ROM $00E00000, Primary ROM $00F80000) */
    for (uint32_t pa = 0; pa < 0x01000000U; pa += 4096U) {
        uint32_t fl = 0;
        if (!is_super) {
            /* User can read vector page $0 (SysBase at $4) and execute Kickstart ROMs */
            if (pa >= 0x00E00000U && pa < 0x00E80000U) fl = (1U << 2); /* RO */
            else if (pa >= 0x00F80000U) fl = (1U << 2); /* RO */
            else if (pa == 0) fl = (1U << 2); /* RO SysBase */
            else fl = (1U << 7); /* Supervisor-only for kernel RAM */
        }
        map_4k(root, pa, pa, fl);
    }
    /* Shared Exec Pool: VA $80000000..$80FFFFFF -> PA $01000000..$01FFFFFF (U:RWX / S:RWX!) */
    for (uint32_t off = 0; off < K68_SHARED_EXEC_SZ; off += 4096U) {
        map_4k(root, K68_SHARED_EXEC_VA + off, K68_SHARED_EXEC_PA + off, 0);
    }
    /* Supervisor kernel also maps POSIX physical pool identity ($02000000..$03FFFFFF) */
    if (is_super) {
        for (uint32_t off = 0; off < K68_POSIX_POOL_SZ; off += 4096U) {
            map_4k(root, K68_POSIX_POOL_PA + off, K68_POSIX_POOL_PA + off, (1U << 7));
        }
    }
}

void mmu68_init(void) {
    g_srp = alloc_pt_page();
    g_urp = alloc_pt_page();
    populate_shared_maps(g_srp, true);
    populate_shared_maps(g_urp, false);
    /* DTT0: $FF000000..$FFFFFFFF Transparently translated, Supervisor-only (S=1), non-cacheable */
    uint32_t dtt0 = 0xFF00A040U;
    k68_enable_mmu_asm(g_srp, g_urp, dtt0);
}

uint32_t mmu68_create_user_space(void) {
    uint32_t urp = alloc_pt_page();
    populate_shared_maps(urp, false);
    return urp;
}

int mmu68_map_user_page(uint32_t urp, uint32_t va, uint32_t pa, bool writable) {
    map_4k(urp, va, pa, writable ? 0 : (1U << 2));
    k68_pflusha_asm();
    return 0;
}

uint32_t mmu68_clone_cow(uint32_t src_urp) {
    uint32_t dst_urp = mmu68_create_user_space();
    uint32_t *srt = (uint32_t *)src_urp;
    /* Clone private POSIX range ($01000000..$7FFFFFFF -> ri 0..63) with Write-Protect (COW)! */
    for (uint32_t ri = 0; ri < 64; ri++) {
        if (ri == 0) continue; /* low 32 MiB handled carefully below */
        if ((srt[ri] & 3U) < 2U) continue;
        uint32_t *spt = (uint32_t *)(srt[ri] & 0xFFFFFE00U);
        for (uint32_t pi = 0; pi < 128; pi++) {
            if ((spt[pi] & 3U) < 2U) continue;
            uint32_t *spg = (uint32_t *)(spt[pi] & 0xFFFFFF00U);
            for (uint32_t pgi = 0; pgi < 64; pgi++) {
                uint32_t pte = spg[pgi];
                if ((pte & 3U) == 0) continue;
                uint32_t pa = pte & 0xFFFFF000U;
                uint32_t va = (ri << 25) | (pi << 18) | (pgi << 12);
                if (pa >= K68_POSIX_POOL_PA && pa < K68_POSIX_POOL_PA + K68_POSIX_POOL_SZ) {
                    /* Mark BOTH parent and child PTE write-protected & increment refcount! */
                    spg[pgi] = pte | (1U << 2);
                    g_frame_ref[(pa - K68_POSIX_POOL_PA) / 4096U]++;
                    map_4k(dst_urp, va, pa, (1U << 2));
                }
            }
        }
    }
    k68_pflusha_asm();
    return dst_urp;
}

int mmu68_handle_access_fault(uint32_t fa, uint32_t fslw) {
    /* COW write-protect fault (FSLW bit 11 = WP) */
    if ((fslw & (1U << 11)) && fa >= K68_POSIX_VA_BASE && fa < K68_POSIX_VA_END) {
        uint32_t *rt = (uint32_t *)g_urp;
        uint32_t ri = (fa >> 25) & 0x7FU, pi = (fa >> 18) & 0x7FU, pgi = (fa >> 12) & 0x3FU;
        if ((rt[ri] & 3U) >= 2U) {
            uint32_t *pt = (uint32_t *)(rt[ri] & 0xFFFFFE00U);
            if ((pt[pi] & 3U) >= 2U) {
                uint32_t *pg = (uint32_t *)(pt[pi] & 0xFFFFFF00U);
                uint32_t pte = pg[pgi];
                uint32_t old_pa = pte & 0xFFFFF000U;
                if (old_pa >= K68_POSIX_POOL_PA && old_pa < K68_POSIX_POOL_PA + K68_POSIX_POOL_SZ) {
                    uint32_t idx = (old_pa - K68_POSIX_POOL_PA) / 4096U;
                    if (g_frame_ref[idx] > 1) {
                        uint32_t new_pa = mmu68_alloc_frame();
                        if (!new_pa) return -1;
                        k68_memcpy((void *)new_pa, (const void *)old_pa, 4096);
                        g_frame_ref[idx]--;
                        pg[pgi] = new_pa | 0x01U; /* writable! */
                    } else {
                        pg[pgi] = old_pa | 0x01U;
                    }
                    k68_pflusha_asm();
                    return 0; /* Fault resolved via Copy-On-Write! */
                }
            }
        }
    }
    kcon_printf("\n[68060 MMU FAULT] fa=0x%08x fslw=0x%08x\n", fa, fslw);
    return -1;
}

void mmu68_switch_urp(uint32_t urp) {
    g_urp = urp;
    k68_set_urp_asm(urp);
}
