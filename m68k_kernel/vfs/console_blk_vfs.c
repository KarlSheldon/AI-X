#include "k68_kernel.h"
#include <stdarg.h>

/* ==================== Console (GOP FB + ANSI/CSI + Serial + USB HID) ==================== */
static uint32_t g_con_fg = 0xFFFFFFFFU;
static uint32_t g_con_bg = 0xFF0055AAU; /* Classic Amiga Workbench Blue! */

static void (*g_gui_putc)(char) = NULL;
static void (*g_gui_clear)(void) = NULL;
static int  (*g_gui_try_getc)(void) = NULL;

void kcon_set_gui_sink(void (*putc_fn)(char), void (*clear_fn)(void), int (*try_getc_fn)(void)) {
    g_gui_putc = putc_fn;
    g_gui_clear = clear_fn;
    g_gui_try_getc = try_getc_fn;
}

int kcon_gui_active(void) {
    return g_gui_putc != NULL;
}

void kcon_serial_putc_raw(char c) {
    if (c == '\n') pv_w32(KPV_SER_BASE + 0x00, '\r');
    pv_w32(KPV_SER_BASE + 0x00, (uint8_t)c);
}

int kcon_serial_try_getc(void) {
    uint32_t s = pv_r32(KPV_SER_BASE + 0x04);
    if (s != 0xFFFFFFFFU) {
        if (s == '\r') return '\n';
        return (int)(s & 0xFF);
    }
    return -1;
}

void kcon_init(void) {
    kcon_set_colors(0xFFFFFFFFU, 0xFF0055AAU);
    kcon_clear();
}

void kcon_set_colors(uint32_t fg, uint32_t bg) {
    g_con_fg = fg; g_con_bg = bg;
    pv_w32(KPV_FB_BASE + 0x20, fg);
    pv_w32(KPV_FB_BASE + 0x24, bg);
}

void kcon_clear(void) {
    if (g_gui_clear) { g_gui_clear(); return; }
    pv_w32(KPV_FB_BASE + 0x24, g_con_bg);
    pv_w32(KPV_FB_BASE + 0x0C, 1); /* clear */
}

void kcon_putc(char c) {
    kcon_serial_putc_raw(c);
    if (g_gui_putc) {
        g_gui_putc(c);
        return;
    }
    /* Mirror to GOP framebuffer console */
    pv_w32(KPV_FB_BASE + 0x20, g_con_fg);
    pv_w32(KPV_FB_BASE + 0x24, g_con_bg);
    pv_w32(KPV_FB_BASE + 0x28, (uint8_t)c);
    pv_w32(KPV_FB_BASE + 0x0C, 5); /* console_putc */
}

void kcon_puts(const char *s) {
    while (s && *s) kcon_putc(*s++);
}

void kcon_printf(const char *fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    k68_vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    kcon_puts(buf);
}

int kcon_try_getc(void) {
    if (g_gui_try_getc) return g_gui_try_getc();
    /* 1. Poll serial RX (QEMU automated stdin / serial console) */
    int sc = kcon_serial_try_getc();
    if (sc >= 0) return sc;
    /* 2. Poll USB HID keyboard (xHCI usb_hid.kmod!) */
    if (pv_r32(KPV_HID_BASE + 0x00) != 0) {
        uint32_t type = pv_r32(KPV_HID_BASE + 0x04);
        uint32_t key  = pv_r32(KPV_HID_BASE + 0x08);
        if (type == 1) { /* KEY_DOWN */
            char ch = (char)((key >> 8) & 0xFF);
            if (ch) return (int)(uint8_t)ch;
        }
    }
    return -1;
}

int kcon_getc(void) {
    for (;;) {
        int ch = kcon_try_getc();
        if (ch >= 0) return ch;
        /* Light pause to keep QEMU responsive */
        for (volatile int i = 0; i < 200; i++) {}
    }
}

int kcon_readline(char *buf, int max_len) {
    int pos = 0;
    for (;;) {
        int ch = kcon_getc();
        if (ch == '\r' || ch == '\n') {
            kcon_putc('\n');
            buf[pos] = '\0';
            return pos;
        } else if (ch == '\b' || ch == 127) {
            if (pos > 0) {
                pos--;
                kcon_putc('\b');
            }
        } else if (ch >= 32 && ch < 127 && pos < max_len - 1) {
            buf[pos++] = (char)ch;
            kcon_putc((char)ch);
        }
    }
}

/* ==================== Block Layer (PV_BLK: NVMe, AHCI, USB MSC) ==================== */
static k68_disk_t g_disks[K68_MAX_BLKDEVS];
static int g_disk_count = 0;

uint32_t k68_pv_buf_to_pa(const void *ptr) {
    uint32_t va = (uint32_t)(uintptr_t)ptr;
    if (va >= K68_SHARED_EXEC_VA && va < K68_SHARED_EXEC_VA + K68_SHARED_EXEC_SZ) {
        return K68_SHARED_EXEC_PA + (va - K68_SHARED_EXEC_VA);
    }
    if (va >= K68_PHYS_WIN_VA + K68_POSIX_POOL_PA && va < K68_PHYS_WIN_VA + K68_POSIX_POOL_PA + K68_POSIX_POOL_MAX) {
        return va - K68_PHYS_WIN_VA;
    }
    return va;
}

static inline uint32_t pv_buf_to_pa(const void *ptr) {
    return k68_pv_buf_to_pa(ptr);
}

static int pv_bdev_read(fs_bdev_t *bd, uint64_t lba, uint32_t count, void *buf) {
    k68_disk_t *dk = (k68_disk_t *)bd->ctx;
    uint32_t done = 0;
    uint8_t *dst = (uint8_t *)buf;
    while (done < count) {
        uint32_t ch = count - done; if (ch > 64) ch = 64;
        pv_w32(KPV_BLK_BASE + 0x04, (uint32_t)dk->pv_index);
        pv_w32(KPV_BLK_BASE + 0x14, (uint32_t)(lba + done));
        pv_w32(KPV_BLK_BASE + 0x18, (uint32_t)((lba + done) >> 32));
        pv_w32(KPV_BLK_BASE + 0x1C, ch);
        pv_w32(KPV_BLK_BASE + 0x20, pv_buf_to_pa(dst + done * bd->sector_size));
        pv_w32(KPV_BLK_BASE + 0x24, 1); /* READ */
        if (pv_r32(KPV_BLK_BASE + 0x28) != 0) return -1;
        done += ch;
    }
    return 0;
}

static int pv_bdev_write(fs_bdev_t *bd, uint64_t lba, uint32_t count, const void *buf) {
    k68_disk_t *dk = (k68_disk_t *)bd->ctx;
    uint32_t done = 0;
    const uint8_t *src = (const uint8_t *)buf;
    while (done < count) {
        uint32_t ch = count - done; if (ch > 64) ch = 64;
        pv_w32(KPV_BLK_BASE + 0x04, (uint32_t)dk->pv_index);
        pv_w32(KPV_BLK_BASE + 0x14, (uint32_t)(lba + done));
        pv_w32(KPV_BLK_BASE + 0x18, (uint32_t)((lba + done) >> 32));
        pv_w32(KPV_BLK_BASE + 0x1C, ch);
        pv_w32(KPV_BLK_BASE + 0x20, pv_buf_to_pa(src + done * bd->sector_size));
        pv_w32(KPV_BLK_BASE + 0x24, 2); /* WRITE */
        if (pv_r32(KPV_BLK_BASE + 0x28) != 0) return -1;
        done += ch;
    }
    return 0;
}

static int pv_bdev_flush(fs_bdev_t *bd) {
    k68_disk_t *dk = (k68_disk_t *)bd->ctx;
    pv_w32(KPV_BLK_BASE + 0x04, (uint32_t)dk->pv_index);
    pv_w32(KPV_BLK_BASE + 0x24, 3);
    return (int)pv_r32(KPV_BLK_BASE + 0x28);
}

void k68_blk_init(void) {
    g_disk_count = 0;
    uint32_t n = pv_r32(KPV_BLK_BASE + 0x00);
    if (n > K68_MAX_BLKDEVS) n = K68_MAX_BLKDEVS;
    for (uint32_t i = 0; i < n; i++) {
        k68_disk_t *dk = &g_disks[g_disk_count++];
        k68_memset(dk, 0, sizeof(*dk));
        dk->pv_index = (int)i;
        pv_w32(KPV_BLK_BASE + 0x04, i);
        dk->sector_size = pv_r32(KPV_BLK_BASE + 0x08);
        if (!dk->sector_size) dk->sector_size = 512;
        uint32_t lo = pv_r32(KPV_BLK_BASE + 0x0C), hi = pv_r32(KPV_BLK_BASE + 0x10);
        dk->total_sectors = ((uint64_t)hi << 32) | lo;

        pv_w32(KPV_BLK_BASE + 0x20, (uint32_t)(uintptr_t)dk->name);
        pv_w32(KPV_BLK_BASE + 0x24, 4); /* copy name */
        pv_w32(KPV_BLK_BASE + 0x20, (uint32_t)(uintptr_t)dk->model);
        pv_w32(KPV_BLK_BASE + 0x24, 5); /* copy model */

        dk->bdev.total_sectors = dk->total_sectors;
        dk->bdev.sector_size   = dk->sector_size;
        dk->bdev.part_lba      = 0;
        dk->bdev.ctx           = dk;
        dk->bdev.read          = pv_bdev_read;
        dk->bdev.write         = pv_bdev_write;
        dk->bdev.flush         = pv_bdev_flush;
    }
}
int k68_blk_count(void) { return g_disk_count; }
k68_disk_t *k68_blk_get(int idx) { return (idx >= 0 && idx < g_disk_count) ? &g_disks[idx] : NULL; }
k68_disk_t *k68_blk_find(const char *name) {
    for (int i = 0; i < g_disk_count; i++) if (k68_stricmp(g_disks[i].name, name) == 0) return &g_disks[i];
    return NULL;
}

/* ==================== RAM: In-Memory Filesystem ==================== */
#define RAM_MAX_FILES 48
#define RAM_MAX_DATA  8192
typedef struct {
    bool     used;
    bool     is_dir;
    char     path[96];
    char     comment[64];
    uint8_t *data;
    uint32_t size;
    uint32_t cap;
} ram_node_t;
static ram_node_t g_ram_nodes[RAM_MAX_FILES];

static ram_node_t *ram_find(const char *rel) {
    for (int i = 0; i < RAM_MAX_FILES; i++) {
        if (g_ram_nodes[i].used && k68_stricmp(g_ram_nodes[i].path, rel) == 0) return &g_ram_nodes[i];
    }
    return NULL;
}
static ram_node_t *ram_alloc(const char *rel, bool is_dir) {
    ram_node_t *r = ram_find(rel); if (r) return r;
    for (int i = 0; i < RAM_MAX_FILES; i++) {
        if (!g_ram_nodes[i].used) {
            r = &g_ram_nodes[i]; k68_memset(r, 0, sizeof(*r));
            r->used = true; r->is_dir = is_dir;
            k68_strncpy(r->path, rel, sizeof(r->path));
            return r;
        }
    }
    return NULL;
}

/* ==================== Unified VFS + Mounts + AmigaDOS Assigns ==================== */
static k68_mount_t g_mounts[K68_MAX_MOUNTS];
static int g_mount_count = 0;
#define MAX_ASSIGNS 24
static k68_assign_t g_assigns[MAX_ASSIGNS];
static int g_assign_count = 0;

void vfs_init(void) {
    g_mount_count = 0;
    g_assign_count = 0;
    k68_memset(g_ram_nodes, 0, sizeof(g_ram_nodes));
    ram_alloc("/", true);
    ram_alloc("/T", true);
    ram_alloc("/ENV", true);
    vfs_rescan_and_mount();
    /* Default AmigaDOS 3.1 Assigns */
    vfs_assign_set("SYS",    "/sys", NULL);
    vfs_assign_set("C",      "/sys/C", NULL);
    vfs_assign_set("S",      "/sys/S", NULL);
    vfs_assign_set("L",      "/sys/L", NULL);
    vfs_assign_set("LIBS",   "/sys/LIBS", NULL);
    vfs_assign_set("DEVS",   "/sys/DEVS", NULL);
    vfs_assign_set("REXX",   "/sys/REXX", NULL);
    vfs_assign_set("PLUGINS","/sys/Plugins", NULL);
    vfs_assign_set("TESTS",  "/sys/Tests", NULL);
    vfs_assign_set("T",      "/ram/T", NULL);
    vfs_assign_set("ENV",    "/ram/ENV", NULL);
    vfs_assign_set("ENVARC", "/sys/ENVARC", NULL);
    /* Ensure /tmp exists on PFS3 SYS: */
    fs_stat_t st;
    if (g_mount_count > 0 && vfs_stat("/tmp", &st) != 0) {
        vfs_mkdir("/tmp");
    }
}

int vfs_mount_partition(const char *dev_name, const char *mnt_path, k68_disk_t *dk, uint64_t lba, uint64_t secs) {
    if (g_mount_count >= K68_MAX_MOUNTS) return -1;
    k68_mount_t *mt = &g_mounts[g_mount_count];
    k68_memset(mt, 0, sizeof(*mt));
    mt->bdev = dk->bdev;
    mt->bdev.part_lba = lba;
    mt->bdev.total_sectors = secs;
    const fs_driver_t *drv = fs_probe_bdev(&mt->bdev);
    if (!drv) return -1;
    if (drv->mount(&mt->bdev, &mt->mnt) != 0) return -1;
    k68_strncpy(mt->dev_name, dev_name, 16);
    k68_strncpy(mt->mount_path, mnt_path, 32);
    k68_strncpy(mt->disk_name, dk->name, 24);
    mt->part_lba = lba;
    mt->part_secs = secs;
    mt->is_sys = (k68_strcmp(mnt_path, "/sys") == 0);
    g_mount_count++;
    return 0;
}

void vfs_rescan_and_mount(void) {
    /* Unmount old */
    for (int i = 0; i < g_mount_count; i++) {
        if (g_mounts[i].mnt && g_mounts[i].mnt->drv->unmount) {
            g_mounts[i].mnt->drv->unmount(g_mounts[i].mnt);
        }
    }
    g_mount_count = 0;
    int dh_idx = 1;
    bool got_sys = false;
    for (int d = 0; d < g_disk_count; d++) {
        k68_disk_t *dk = &g_disks[d];
        part_table_t pt;
        if (part_read(&dk->bdev, &pt) != 0) continue;
        if (pt.scheme == PART_SCHEME_NONE) {
            char dn[16], mp[32];
            k68_snprintf(dn, sizeof(dn), "DF%d", d);
            k68_snprintf(mp, sizeof(mp), "/mnt/df%d", d);
            vfs_mount_partition(dn, mp, dk, 0, dk->total_sectors);
            continue;
        }
        for (int p = 0; p < pt.count; p++) {
            const part_entry_t *e = &pt.entries[p];
            if (!e->num_sectors) continue;
            fs_bdev_t test = dk->bdev;
            test.part_lba = e->start_lba;
            test.total_sectors = e->num_sectors;
            const fs_driver_t *drv = fs_probe_bdev(&test);
            if (!drv) continue;
            char dn[16], mp[32];
            if (!got_sys && drv->fs_type == FS_TYPE_PFS3) {
                k68_strcpy(dn, "DH0");
                k68_strcpy(mp, "/sys");
                got_sys = true;
                dh_idx = (dh_idx == 0) ? 1 : dh_idx;
            } else {
                k68_snprintf(dn, sizeof(dn), "DH%d", dh_idx);
                k68_snprintf(mp, sizeof(mp), "/mnt/dh%d", dh_idx);
                dh_idx++;
            }
            vfs_mount_partition(dn, mp, dk, e->start_lba, e->num_sectors);
        }
    }
}

int vfs_mount_count(void) { return g_mount_count; }
k68_mount_t *vfs_get_mount(int idx) { return (idx >= 0 && idx < g_mount_count) ? &g_mounts[idx] : NULL; }

int vfs_assign_set(const char *name, const char *target, const char *cwd) {
    char clean[24]; k68_strncpy(clean, name, 24);
    size_t l = k68_strlen(clean); if (l && clean[l - 1] == ':') clean[l - 1] = '\0';
    char resolved[128];
    if (target[0] == '/') k68_strncpy(resolved, target, sizeof(resolved));
    else vfs_translate_path(target, cwd ? cwd : "SYS:", resolved, sizeof(resolved));
    for (int i = 0; i < g_assign_count; i++) {
        if (k68_stricmp(g_assigns[i].name, clean) == 0) {
            k68_strncpy(g_assigns[i].target, resolved, sizeof(g_assigns[i].target));
            return 0;
        }
    }
    if (g_assign_count >= MAX_ASSIGNS) return -1;
    k68_strncpy(g_assigns[g_assign_count].name, clean, 24);
    k68_strncpy(g_assigns[g_assign_count].target, resolved, sizeof(g_assigns[g_assign_count].target));
    g_assign_count++;
    return 0;
}
int vfs_assign_remove(const char *name) {
    char clean[24]; k68_strncpy(clean, name, 24);
    size_t l = k68_strlen(clean); if (l && clean[l - 1] == ':') clean[l - 1] = '\0';
    for (int i = 0; i < g_assign_count; i++) {
        if (k68_stricmp(g_assigns[i].name, clean) == 0) {
            for (int j = i; j < g_assign_count - 1; j++) g_assigns[j] = g_assigns[j + 1];
            g_assign_count--;
            return 0;
        }
    }
    return -1;
}
int vfs_assign_list(k68_assign_t *out, int max) {
    int n = g_assign_count < max ? g_assign_count : max;
    for (int i = 0; i < n; i++) out[i] = g_assigns[i];
    return n;
}

static void vfs_normalize_path(const char *in, char *out, size_t out_sz) {
    const char *segs[32];
    size_t lens[32];
    int n = 0;
    const char *p = in;
    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;
        const char *s = p;
        while (*p && *p != '/') p++;
        size_t l = (size_t)(p - s);
        if (l == 1 && s[0] == '.') continue;
        if (l == 2 && s[0] == '.' && s[1] == '.') { if (n > 0) n--; continue; }
        if (n < 32) { segs[n] = s; lens[n] = l; n++; }
    }
    size_t pos = 0;
    if (out_sz < 2) return;
    if (n == 0) { out[0] = '/'; out[1] = '\0'; return; }
    for (int i = 0; i < n; i++) {
        if (pos + 1 + lens[i] >= out_sz) break;
        out[pos++] = '/';
        k68_memcpy(out + pos, segs[i], lens[i]);
        pos += lens[i];
    }
    out[pos] = '\0';
}

/* Translate AmigaDOS path (SYS:C/Dir, DH0:S, RAM:foo, foo/bar) OR POSIX path (/sys/C/Dir) -> POSIX */
int vfs_translate_path(const char *in_path, const char *cwd, char *out, size_t out_sz) {
    char raw[512];
    if (!in_path || !in_path[0]) in_path = cwd ? cwd : "SYS:";
    if (in_path[0] == '/') {
        vfs_normalize_path(in_path, out, out_sz);
        return 0;
    }
    const char *colon = k68_strchr(in_path, ':');
    if (colon) {
        char vol[32]; size_t vl = (size_t)(colon - in_path); if (vl > 31) vl = 31;
        k68_memcpy(vol, in_path, vl); vol[vl] = '\0';
        const char *rest = colon + 1;
        if (*rest == '/') rest++;
        if (k68_stricmp(vol, "RAM") == 0) {
            k68_snprintf(raw, sizeof(raw), rest[0] ? "/ram/%s" : "/ram", rest);
            vfs_normalize_path(raw, out, out_sz);
            return 0;
        }
        if (k68_stricmp(vol, "ROOT") == 0) {
            k68_snprintf(raw, sizeof(raw), rest[0] ? "/%s" : "/", rest);
            vfs_normalize_path(raw, out, out_sz);
            return 0;
        }
        for (int i = 0; i < g_assign_count; i++) {
            if (k68_stricmp(g_assigns[i].name, vol) == 0) {
                if (rest[0]) k68_snprintf(raw, sizeof(raw), "%s/%s", g_assigns[i].target, rest);
                else k68_strncpy(raw, g_assigns[i].target, sizeof(raw));
                vfs_normalize_path(raw, out, out_sz);
                return 0;
            }
        }
        for (int i = 0; i < g_mount_count; i++) {
            if (k68_stricmp(g_mounts[i].dev_name, vol) == 0 ||
                k68_stricmp(g_mounts[i].mnt->label, vol) == 0) {
                if (rest[0]) k68_snprintf(raw, sizeof(raw), "%s/%s", g_mounts[i].mount_path, rest);
                else k68_strncpy(raw, g_mounts[i].mount_path, sizeof(raw));
                vfs_normalize_path(raw, out, out_sz);
                return 0;
            }
        }
        k68_snprintf(raw, sizeof(raw), "/sys/%s", rest);
        vfs_normalize_path(raw, out, out_sz);
        return -1;
    }
    char base[384];
    vfs_translate_path(cwd ? cwd : "SYS:", NULL, base, sizeof(base));
    if (k68_strcmp(in_path, "/") == 0) {
        char *sl = NULL; for (char *p = base; *p; p++) if (*p == '/') sl = p;
        if (sl && sl != base) *sl = '\0';
        k68_strncpy(out, base, out_sz);
        return 0;
    }
    if (k68_strcmp(base, "/") == 0) k68_snprintf(raw, sizeof(raw), "/%s", in_path);
    else k68_snprintf(raw, sizeof(raw), "%s/%s", base, in_path);
    vfs_normalize_path(raw, out, out_sz);
    return 0;
}

static int route_raw(const char *px, k68_mount_t **out_m, char *rel_out, size_t rel_sz, int *out_is_ram) {
    if (k68_strncmp(px, "/ram", 4) == 0 && (px[4] == '\0' || px[4] == '/')) {
        *out_is_ram = 1;
        *out_m = NULL;
        k68_strncpy(rel_out, px[4] ? (px + 4) : "/", rel_sz);
        return 0;
    }
    *out_is_ram = 0;
    int best = -1; size_t best_len = 0;
    for (int i = 0; i < g_mount_count; i++) {
        size_t ml = k68_strlen(g_mounts[i].mount_path);
        if (k68_strncmp(px, g_mounts[i].mount_path, ml) == 0 && (px[ml] == '\0' || px[ml] == '/')) {
            if (ml > best_len) { best = i; best_len = ml; }
        }
    }
    if (best >= 0) {
        *out_m = &g_mounts[best];
        const char *r = px + best_len;
        k68_strncpy(rel_out, (*r == '\0') ? "/" : r, rel_sz);
        return 0;
    }
    for (int i = 0; i < g_mount_count; i++) {
        if (g_mounts[i].is_sys) {
            *out_m = &g_mounts[i];
            k68_strncpy(rel_out, px, rel_sz);
            return 0;
        }
    }
    return -1;
}

static int route_vfs_ex(const char *path, k68_mount_t **out_m, char *rel_out, size_t rel_sz, int *out_is_ram, int follow_last) {
    char cur[512];
    vfs_translate_path(path, g_cwd, cur, sizeof(cur));
    for (int depth = 0; depth < 8; depth++) {
        if (k68_strcmp(cur, "/") == 0) break;
        if (k68_strncmp(cur, "/ram", 4) == 0 && (cur[4] == '\0' || cur[4] == '/')) break;
        char prefix[512];
        size_t cur_len = k68_strlen(cur);
        size_t pos = 1;
        bool restarted = false;
        while (pos <= cur_len) {
            const char *sl = k68_strchr(cur + pos, '/');
            size_t end = sl ? (size_t)(sl - cur) : cur_len;
            bool is_last = (end == cur_len);
            if (is_last && !follow_last) break;
            if (end >= sizeof(prefix)) break;
            k68_memcpy(prefix, cur, end);
            prefix[end] = '\0';
            k68_mount_t *m = NULL; char rel[384]; int is_ram = 0;
            if (route_raw(prefix, &m, rel, sizeof(rel), &is_ram) == 0 && !is_ram &&
                m->mnt->drv->lstat && m->mnt->drv->readlink) {
                fs_stat_t st;
                if (m->mnt->drv->lstat(m->mnt, rel, &st) == 0 &&
                    (st.mode & FS_MODE_IFMT) == FS_MODE_IFLNK) {
                    char target[256];
                    if (m->mnt->drv->readlink(m->mnt, rel, target, sizeof(target)) > 0) {
                        char joined[512];
                        const char *rest = cur + end;
                        if (target[0] == '/') {
                            k68_snprintf(joined, sizeof(joined), "%s%s", target, rest);
                        } else {
                            char parent[384];
                            k68_memcpy(parent, prefix, end);
                            parent[end] = '\0';
                            char *ps = NULL;
                            for (char *q = parent; *q; q++) if (*q == '/') ps = q;
                            if (ps && ps != parent) *ps = '\0';
                            else { parent[0] = '/'; parent[1] = '\0'; }
                            if (k68_strcmp(parent, "/") == 0)
                                k68_snprintf(joined, sizeof(joined), "/%s%s", target, rest);
                            else
                                k68_snprintf(joined, sizeof(joined), "%s/%s%s", parent, target, rest);
                        }
                        vfs_normalize_path(joined, cur, sizeof(cur));
                        restarted = true;
                        break;
                    }
                }
            }
            if (is_last) break;
            pos = end + 1;
        }
        if (!restarted) break;
    }
    return route_raw(cur, out_m, rel_out, rel_sz, out_is_ram);
}

/* Unified VFS ops */
int vfs_lstat(const char *path, fs_stat_t *st) {
    char px[512]; vfs_translate_path(path, g_cwd, px, sizeof(px));
    if (k68_strncmp(px, "/proc", 5) == 0) { k68_memset(st, 0, sizeof(*st)); st->mode = FS_MODE_IFREG | 0444; st->size = 64; return 0; }
    k68_mount_t *m = NULL; char rel[384]; int is_ram = 0;
    if (route_vfs_ex(path, &m, rel, sizeof(rel), &is_ram, 0) != 0) return -1;
    if (is_ram) {
        ram_node_t *r = ram_find(rel); if (!r) return -1;
        k68_memset(st, 0, sizeof(*st));
        st->ino = (uint32_t)(r - g_ram_nodes) + 100000U;
        st->mode = r->is_dir ? (FS_MODE_IFDIR | 0755) : (FS_MODE_IFREG | 0644);
        st->size = r->size;
        k68_strncpy(st->comment, r->comment, 79);
        return 0;
    }
    if (m->mnt->drv->lstat) return m->mnt->drv->lstat(m->mnt, rel, st);
    return m->mnt->drv->stat(m->mnt, rel, st);
}

int vfs_stat(const char *path, fs_stat_t *st) {
    char px[512]; vfs_translate_path(path, g_cwd, px, sizeof(px));
    if (k68_strncmp(px, "/proc", 5) == 0) { k68_memset(st, 0, sizeof(*st)); st->mode = FS_MODE_IFREG | 0444; st->size = 64; return 0; }
    k68_mount_t *m = NULL; char rel[384]; int is_ram = 0;
    if (route_vfs_ex(path, &m, rel, sizeof(rel), &is_ram, 1) != 0) return -1;
    if (is_ram) {
        ram_node_t *r = ram_find(rel); if (!r) return -1;
        k68_memset(st, 0, sizeof(*st));
        st->ino = (uint32_t)(r - g_ram_nodes) + 100000U;
        st->mode = r->is_dir ? (FS_MODE_IFDIR | 0755) : (FS_MODE_IFREG | 0644);
        st->size = r->size;
        k68_strncpy(st->comment, r->comment, 79);
        return 0;
    }
    return m->mnt->drv->stat(m->mnt, rel, st);
}

int vfs_symlink(const char *target, const char *linkpath) {
    k68_mount_t *m = NULL; char rel[384]; int is_ram = 0;
    if (route_vfs_ex(linkpath, &m, rel, sizeof(rel), &is_ram, 0) != 0) return -1;
    if (is_ram || m->mnt->drv->read_only || !m->mnt->drv->symlink) return -1;
    return m->mnt->drv->symlink(m->mnt, target, rel);
}

int vfs_readlink(const char *path, char *buf, uint32_t bufsz) {
    k68_mount_t *m = NULL; char rel[384]; int is_ram = 0;
    if (route_vfs_ex(path, &m, rel, sizeof(rel), &is_ram, 0) != 0) return -1;
    if (is_ram || !m->mnt->drv->readlink) return -1;
    return m->mnt->drv->readlink(m->mnt, rel, buf, bufsz);
}

int vfs_chmod(const char *path, uint32_t mode) {
    k68_mount_t *m = NULL; char rel[384]; int is_ram = 0;
    if (route_vfs_ex(path, &m, rel, sizeof(rel), &is_ram, 1) != 0) return -1;
    if (is_ram) return 0;
    if (m->mnt->drv->read_only || !m->mnt->drv->chmod) return -1;
    return m->mnt->drv->chmod(m->mnt, rel, mode);
}

int vfs_truncate(const char *path, uint64_t size) {
    k68_mount_t *m = NULL; char rel[384]; int is_ram = 0;
    if (route_vfs_ex(path, &m, rel, sizeof(rel), &is_ram, 1) != 0) return -1;
    if (is_ram) {
        ram_node_t *r = ram_find(rel); if (!r || r->is_dir) return -1;
        if (size == 0) { if (r->data) k68_free(r->data); r->data = NULL; r->size = r->cap = 0; return 0; }
        if (size < r->size) { r->size = (uint32_t)size; return 0; }
        if (size > r->cap) {
            uint8_t *nd = (uint8_t *)k68_zalloc((size_t)size);
            if (!nd) return -1;
            if (r->data && r->size) k68_memcpy(nd, r->data, r->size);
            if (r->data) k68_free(r->data);
            r->data = nd; r->cap = (uint32_t)size;
        }
        r->size = (uint32_t)size;
        return 0;
    }
    if (m->mnt->drv->read_only || !m->mnt->drv->truncate) return -1;
    return m->mnt->drv->truncate(m->mnt, rel, size);
}

int vfs_readdir(const char *path, fs_dirent_t *ents, int max_e) {
    k68_mount_t *m = NULL; char rel[384]; int is_ram = 0;
    if (route_vfs_ex(path, &m, rel, sizeof(rel), &is_ram, 1) != 0) return -1;
    if (is_ram) {
        int cnt = 0;
        size_t rl = k68_strlen(rel);
        for (int i = 0; i < RAM_MAX_FILES && cnt < max_e; i++) {
            if (!g_ram_nodes[i].used || k68_stricmp(g_ram_nodes[i].path, rel) == 0) continue;
            const char *np = g_ram_nodes[i].path;
            const char *rest = NULL;
            if (rl == 1 && rel[0] == '/' && np[0] == '/') rest = np + 1;
            else if (k68_strnicmp(np, rel, rl) == 0 && np[rl] == '/') rest = np + rl + 1;
            if (!rest || !rest[0] || k68_strchr(rest, '/')) continue;
            k68_memset(&ents[cnt], 0, sizeof(fs_dirent_t));
            k68_strncpy(ents[cnt].name, rest, 127);
            ents[cnt].ino = (uint32_t)i + 100000U;
            ents[cnt].is_dir = g_ram_nodes[i].is_dir;
            ents[cnt].size = g_ram_nodes[i].size;
            cnt++;
        }
        return cnt;
    }
    return m->mnt->drv->readdir(m->mnt, rel, ents, max_e);
}

int vfs_read_at(const char *path, uint64_t off, void *buf, uint32_t len, uint32_t *out_len) {
    if (out_len) *out_len = 0;
    k68_mount_t *m = NULL; char rel[384]; int is_ram = 0;
    if (route_vfs_ex(path, &m, rel, sizeof(rel), &is_ram, 1) != 0) return -1;
    if (is_ram) {
        ram_node_t *r = ram_find(rel); if (!r || r->is_dir) return -1;
        if (off >= r->size) return 0;
        uint32_t n = r->size - (uint32_t)off;
        if (n > len) n = len;
        if (n && r->data) k68_memcpy(buf, r->data + off, n);
        if (out_len) *out_len = n;
        return 0;
    }
    if (!m->mnt->drv->read_file) return -1;
    return m->mnt->drv->read_file(m->mnt, rel, off, buf, len, out_len);
}

int vfs_write_at(const char *path, uint64_t off, const void *buf, uint32_t len, uint32_t *out_wr) {
    if (out_wr) *out_wr = 0;
    k68_mount_t *m = NULL; char rel[384]; int is_ram = 0;
    if (route_vfs_ex(path, &m, rel, sizeof(rel), &is_ram, 1) != 0) return -1;
    if (is_ram) {
        ram_node_t *r = ram_alloc(rel, false); if (!r) return -1;
        uint32_t end = (uint32_t)off + len;
        if (end > r->cap) {
            uint32_t nc = end < 256 ? 256 : end;
            uint8_t *nd = (uint8_t *)k68_zalloc(nc);
            if (!nd) return -1;
            if (r->data && r->size) k68_memcpy(nd, r->data, r->size);
            if (r->data) k68_free(r->data);
            r->data = nd; r->cap = nc;
        }
        if (len) k68_memcpy(r->data + off, buf, len);
        if (end > r->size) r->size = end;
        if (out_wr) *out_wr = len;
        return 0;
    }
    if (m->mnt->drv->read_only || !m->mnt->drv->write_file) return -1;
    fs_stat_t st;
    if (m->mnt->drv->stat(m->mnt, rel, &st) != 0 && m->mnt->drv->create) {
        m->mnt->drv->create(m->mnt, rel, 0644);
    }
    return m->mnt->drv->write_file(m->mnt, rel, off, buf, len, out_wr);
}

int vfs_read_all(const char *path, void *buf, uint32_t max_len, uint32_t *out_len) {
    return vfs_read_at(path, 0, buf, max_len, out_len);
}

int vfs_write_all(const char *path, const void *buf, uint32_t len) {
    k68_mount_t *m = NULL; char rel[384]; int is_ram = 0;
    if (route_vfs_ex(path, &m, rel, sizeof(rel), &is_ram, 1) != 0) return -1;
    if (is_ram) {
        ram_node_t *r = ram_alloc(rel, false); if (!r) return -1;
        if (r->data) k68_free(r->data);
        r->data = len ? (uint8_t *)k68_malloc(len) : NULL;
        if (len && r->data) k68_memcpy(r->data, buf, len);
        r->size = len; r->cap = len;
        return 0;
    }
    if (m->mnt->drv->read_only || !m->mnt->drv->write_file) return -1;
    if (m->mnt->drv->truncate) m->mnt->drv->truncate(m->mnt, rel, 0);
    uint32_t wr = 0;
    return m->mnt->drv->write_file(m->mnt, rel, 0, buf, len, &wr);
}

int vfs_mkdir(const char *path) {
    k68_mount_t *m = NULL; char rel[384]; int is_ram = 0;
    if (route_vfs_ex(path, &m, rel, sizeof(rel), &is_ram, 0) != 0) return -1;
    if (is_ram) return ram_alloc(rel, true) ? 0 : -1;
    return (m->mnt->drv->mkdir) ? m->mnt->drv->mkdir(m->mnt, rel, 0755) : -1;
}

int vfs_unlink(const char *path) {
    k68_mount_t *m = NULL; char rel[384]; int is_ram = 0;
    if (route_vfs_ex(path, &m, rel, sizeof(rel), &is_ram, 0) != 0) return -1;
    if (is_ram) {
        ram_node_t *r = ram_find(rel); if (!r) return -1;
        if (r->data) k68_free(r->data);
        r->used = false; return 0;
    }
    return (m->mnt->drv->unlink) ? m->mnt->drv->unlink(m->mnt, rel) : -1;
}

int vfs_rmdir(const char *path) {
    k68_mount_t *m = NULL; char rel[384]; int is_ram = 0;
    if (route_vfs_ex(path, &m, rel, sizeof(rel), &is_ram, 0) != 0) return -1;
    if (is_ram) return vfs_unlink(path);
    return (m->mnt->drv->rmdir) ? m->mnt->drv->rmdir(m->mnt, rel) : -1;
}

int vfs_rename(const char *oldp, const char *newp) {
    k68_mount_t *m1 = NULL, *m2 = NULL; char r1[384], r2[384]; int ram1 = 0, ram2 = 0;
    if (route_vfs_ex(oldp, &m1, r1, sizeof(r1), &ram1, 0) != 0 ||
        route_vfs_ex(newp, &m2, r2, sizeof(r2), &ram2, 0) != 0) return -1;
    if (ram1 && ram2) {
        ram_node_t *n = ram_find(r1); if (!n) return -1;
        k68_strncpy(n->path, r2, sizeof(n->path)); return 0;
    }
    if (!ram1 && !ram2 && m1 == m2 && m1->mnt->drv->rename) return m1->mnt->drv->rename(m1->mnt, r1, r2);
    /* Cross-device streaming copy+delete */
    uint8_t *tmp = (uint8_t *)k68_malloc(32768);
    if (!tmp) return -1;
    vfs_truncate(newp, 0);
    uint64_t off = 0;
    int rc = 0;
    for (;;) {
        uint32_t rd = 0, wr = 0;
        if (vfs_read_at(oldp, off, tmp, 32768, &rd) != 0) { rc = -1; break; }
        if (rd == 0) break;
        if (vfs_write_at(newp, off, tmp, rd, &wr) != 0 || wr != rd) { rc = -1; break; }
        off += rd;
    }
    k68_free(tmp);
    if (rc == 0) vfs_unlink(oldp);
    return rc;
}

int vfs_set_comment(const char *path, const char *comment) {
    k68_mount_t *m = NULL; char rel[384]; int is_ram = 0;
    if (route_vfs_ex(path, &m, rel, sizeof(rel), &is_ram, 1) != 0) return -1;
    if (is_ram) {
        ram_node_t *r = ram_find(rel); if (!r) return -1;
        k68_strncpy(r->comment, comment, 63); return 0;
    }
    return m->mnt->drv->set_comment ? m->mnt->drv->set_comment(m->mnt, rel, comment) : 0;
}

int vfs_statfs(const char *path, uint64_t *total_bytes, uint64_t *free_bytes) {
    k68_mount_t *m = NULL; char rel[384]; int is_ram = 0;
    if (route_vfs_ex(path, &m, rel, sizeof(rel), &is_ram, 1) != 0) return -1;
    if (is_ram) {
        if (total_bytes) *total_bytes = 2ULL * 1024ULL * 1024ULL;
        if (free_bytes) *free_bytes = 1024ULL * 1024ULL;
        return 0;
    }
    if (m->mnt->drv->statfs) {
        char lbl[36];
        return m->mnt->drv->statfs(m->mnt, total_bytes, free_bytes, lbl);
    }
    if (total_bytes) *total_bytes = m->part_secs * 512ULL;
    if (free_bytes) *free_bytes = m->part_secs * 256ULL;
    return 0;
}

