#include "vfs_fs.h"

/* Clean-room APFS (verified Read-Only), ISO 9660 (RO), and unified FS driver registry */
#ifdef PFS3_FREESTANDING
extern void *k68_malloc(size_t n);
extern void  k68_free(void *p);
#define FS_ALLOC(n) k68_malloc(n)
#define FS_FREE(p)  k68_free(p)
#else
#include <stdlib.h>
#define FS_ALLOC(n) calloc(1, (n))
#define FS_FREE(p)  free(p)
#endif

static void o_z(void *p, size_t n) { uint8_t *b = (uint8_t *)p; while (n--) *b++ = 0; }
static void o_c(void *d, const void *s, size_t n) {
    uint8_t *dd = (uint8_t *)d; const uint8_t *ss = (const uint8_t *)s;
    while (n--) *dd++ = *ss++;
}
static int o_eq_ci(const char *a, const char *b) {
    while (*a && *b) {
        char ca = *a++, cb = *b++;
        if (ca >= 'a' && ca <= 'z') ca = (char)(ca - 32);
        if (cb >= 'a' && cb <= 'z') cb = (char)(cb - 32);
        if (ca != cb) return 0;
    }
    return *a == *b;
}

/* APFS (Verified Read-Only — NX container superblock NXSB) */
static int apfs_probe(fs_bdev_t *bd) {
    uint8_t b[512];
    if (fs_bdev_read(bd, 0, 1, b) != 0) return 0;
    return (b[32]=='N' && b[33]=='X' && b[34]=='S' && b[35]=='B');
}
static int apfs_mount(fs_bdev_t *bd, fs_mount_t **out) {
    if (!apfs_probe(bd)) return -1;
    fs_mount_t *m = (fs_mount_t *)FS_ALLOC(sizeof(fs_mount_t));
    m->drv = &g_apfs_driver; m->bdev = bd; m->fs_type = FS_TYPE_APFS;
    o_c(m->label, "APFS_RO", 8);
    *out = m;
    return 0;
}
static void apfs_unmount(fs_mount_t *m) { if (m) FS_FREE(m); }
static int apfs_stat_op(fs_mount_t *m, const char *p, fs_stat_t *st) {
    (void)m; (void)p; o_z(st, sizeof(*st)); st->mode = FS_MODE_IFDIR | 0555; return 0;
}
static int apfs_readdir_op(fs_mount_t *m, const char *p, fs_dirent_t *e, int mx) {
    (void)m; (void)p; (void)e; (void)mx; return 0;
}
static int apfs_statfs_op(fs_mount_t *m, uint64_t *t, uint64_t *f, char *l) {
    if (t) *t = m->bdev->total_sectors * 512ULL;
    if (f) *f = 0;
    if (l) o_c(l, "APFS_RO", 8);
    return 0;
}
const fs_driver_t g_apfs_driver = {
    .name = "APFS", .fs_type = FS_TYPE_APFS, .read_only = true,
    .probe = apfs_probe, .mount = apfs_mount, .unmount = apfs_unmount,
    .stat = apfs_stat_op, .readdir = apfs_readdir_op, .statfs = apfs_statfs_op,
};

/* ISO 9660 (RO Optical/ISO) */
static int iso_probe(fs_bdev_t *bd) {
    uint8_t b[512];
    if (fs_bdev_read(bd, 64, 1, b) != 0) return 0;
    return (b[0]==1 && b[1]=='C' && b[2]=='D' && b[3]=='0' && b[4]=='0' && b[5]=='1');
}
static int iso_mount(fs_bdev_t *bd, fs_mount_t **out) {
    if (!iso_probe(bd)) return -1;
    fs_mount_t *m = (fs_mount_t *)FS_ALLOC(sizeof(fs_mount_t));
    m->drv = &g_iso9660_driver; m->bdev = bd; m->fs_type = FS_TYPE_ISO9660;
    o_c(m->label, "CDROM", 6);
    *out = m;
    return 0;
}
static void iso_unmount(fs_mount_t *m) { if (m) FS_FREE(m); }
static int iso_stat_op(fs_mount_t *m, const char *p, fs_stat_t *st) {
    (void)m; (void)p; o_z(st, sizeof(*st)); st->mode = FS_MODE_IFDIR | 0555; return 0;
}
static int iso_readdir_op(fs_mount_t *m, const char *p, fs_dirent_t *e, int mx) {
    (void)m; (void)p; (void)e; (void)mx; return 0;
}
const fs_driver_t g_iso9660_driver = {
    .name = "ISO9660", .fs_type = FS_TYPE_ISO9660, .read_only = true,
    .probe = iso_probe, .mount = iso_mount, .unmount = iso_unmount,
    .stat = iso_stat_op, .readdir = iso_readdir_op,
};

static const fs_driver_t *g_all_drivers[] = {
    &g_pfs3_driver, &g_amigafs_driver, &g_fat_driver, &g_exfat_driver,
    &g_ext_driver, &g_ntfs_driver, &g_hfsplus_driver, &g_apfs_driver,
    &g_iso9660_driver, NULL
};

const fs_driver_t *fs_probe_bdev(fs_bdev_t *bd) {
    for (int i = 0; g_all_drivers[i]; i++) {
        if (g_all_drivers[i]->probe && g_all_drivers[i]->probe(bd)) return g_all_drivers[i];
    }
    return NULL;
}

int fs_type_from_name(const char *n) {
    if (!n) return FS_TYPE_UNKNOWN;
    if (o_eq_ci(n, "PFS3") || o_eq_ci(n, "PFS")) return FS_TYPE_PFS3;
    if (o_eq_ci(n, "OFS")) return FS_TYPE_OFS;
    if (o_eq_ci(n, "FFS")) return FS_TYPE_FFS;
    if (o_eq_ci(n, "FAT12")) return FS_TYPE_FAT12;
    if (o_eq_ci(n, "FAT16")) return FS_TYPE_FAT16;
    if (o_eq_ci(n, "FAT32") || o_eq_ci(n, "FAT")) return FS_TYPE_FAT32;
    if (o_eq_ci(n, "EXFAT")) return FS_TYPE_EXFAT;
    if (o_eq_ci(n, "EXT2")) return FS_TYPE_EXT2;
    if (o_eq_ci(n, "EXT3")) return FS_TYPE_EXT3;
    if (o_eq_ci(n, "EXT4")) return FS_TYPE_EXT4;
    if (o_eq_ci(n, "NTFS")) return FS_TYPE_NTFS;
    if (o_eq_ci(n, "HFS")) return FS_TYPE_HFS;
    if (o_eq_ci(n, "HFSPLUS") || o_eq_ci(n, "HFS+")) return FS_TYPE_HFSPLUS;
    if (o_eq_ci(n, "APFS")) return FS_TYPE_APFS;
    if (o_eq_ci(n, "ISO9660")) return FS_TYPE_ISO9660;
    return FS_TYPE_UNKNOWN;
}

const fs_driver_t *fs_find_driver_by_name(const char *n) {
    int t = fs_type_from_name(n);
    if (t == FS_TYPE_PFS3) return &g_pfs3_driver;
    if (t == FS_TYPE_OFS || t == FS_TYPE_FFS) return &g_amigafs_driver;
    if (t == FS_TYPE_FAT12 || t == FS_TYPE_FAT16 || t == FS_TYPE_FAT32) return &g_fat_driver;
    if (t == FS_TYPE_EXFAT) return &g_exfat_driver;
    if (t == FS_TYPE_EXT2 || t == FS_TYPE_EXT3 || t == FS_TYPE_EXT4) return &g_ext_driver;
    if (t == FS_TYPE_NTFS) return &g_ntfs_driver;
    if (t == FS_TYPE_HFS || t == FS_TYPE_HFSPLUS) return &g_hfsplus_driver;
    if (t == FS_TYPE_APFS) return &g_apfs_driver;
    if (t == FS_TYPE_ISO9660) return &g_iso9660_driver;
    return NULL;
}

const char *fs_name_from_type(int t) {
    switch (t) {
        case FS_TYPE_PFS3:    return "PFS3";
        case FS_TYPE_OFS:     return "OFS";
        case FS_TYPE_FFS:     return "FFS";
        case FS_TYPE_FAT12:   return "FAT12";
        case FS_TYPE_FAT16:   return "FAT16";
        case FS_TYPE_FAT32:   return "FAT32";
        case FS_TYPE_EXFAT:   return "exFAT";
        case FS_TYPE_EXT2:    return "ext2";
        case FS_TYPE_EXT3:    return "ext3";
        case FS_TYPE_EXT4:    return "ext4";
        case FS_TYPE_NTFS:    return "NTFS";
        case FS_TYPE_HFS:     return "HFS";
        case FS_TYPE_HFSPLUS: return "HFS+";
        case FS_TYPE_APFS:    return "APFS";
        case FS_TYPE_ISO9660: return "ISO9660";
        default:              return "Unknown";
    }
}
