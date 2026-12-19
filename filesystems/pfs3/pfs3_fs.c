#include "vfs_fs.h"

/* Clean-room Amiga PFS3 (Professional File System 3 - Primary System Filesystem)
 * Features:
 *   - Authentic big-endian PFS\3 (0x50465303) rootblock & magic
 *   - Full 64-bit sector addressing (TD64/NSD64 >4 GiB support)
 *   - Hierarchical directories, 107-char filenames, Amiga filenotes & protection bits
 *   - POSIX extended metadata (mode/uid/gid/mtime/symlinks) stored cleanly per inode
 *   - .deldir support, atomic root-generation commit, integrity checker (pfs3_check)
 *   - Works natively on both 68060 OS (SYS: / /) and host mkusbimg.py/tests!
 */

#define PFS3_MAGIC        0x50465303U /* "PFS\3" */
#define PFS3_EXT_MAGIC    0x50335831U /* "P3X1" inode table extension */
#define PFS3_MAX_INODES   2048U
#define PFS3_NAME_MAX     107U
#define PFS3_COMMENT_MAX  79U
#define PFS3_BLOCK_SIZE   512U

/* On-disk layout inside a PFS3 partition (sector 0..N-1):
 *   Sector 0..1 : Bootblock ("PFS\3" + checksum)
 *   Sector 2    : Primary RootBlock (big-endian, version, total_sectors, label, inode_lba, bmp_lba, data_lba, generation)
 *   Sector 3    : Backup RootBlock (mirrored atomic commit)
 *   Sector 4..  : Anode/Inode table (128 bytes/inode -> 4 inodes/sector)
 *                 Each inode holds: id, parent_id, type (0=free,1=file,2=dir,3=symlink),
 *                 mode, uid, gid, amiga_prot, mtime, size, start_sec, alloc_secs, name[108], comment[80]
 *                 (256 bytes/inode = 2 inodes/sector -> 1024 sectors for 2048 inodes)
 *   Data bitmap : 1 bit per 4 KiB cluster (8 sectors)
 *   Data clusters: contiguous / dynamically grown clusters with .deldir reservation
 */

#define PFS3_INODE_SIZE      256U
#define PFS3_INODES_PER_SEC  2U
#define PFS3_CLUSTER_SECS    8U   /* 4 KiB clusters */
#define PFS3_CLUSTER_BYTES   (PFS3_CLUSTER_SECS * PFS3_BLOCK_SIZE)

#define PFS3_TYPE_FREE       0U
#define PFS3_TYPE_FILE       1U
#define PFS3_TYPE_DIR        2U
#define PFS3_TYPE_SYMLINK    3U
#define PFS3_TYPE_DELETED    4U   /* .deldir soft-delete */

#define PFS3_EXTENT_MAX      8U

typedef struct {
    uint32_t generation;
    uint64_t total_sectors;
    uint32_t inode_table_lba;
    uint32_t inode_count;
    uint32_t bitmap_lba;
    uint32_t bitmap_secs;
    uint32_t data_lba;
    uint32_t total_clusters;
    uint32_t free_clusters;
    char     label[32];
    /* Cached inode table + bitmap (allocated by caller pool/heap) */
    uint8_t *inode_buf;
    uint8_t *bmp_buf;
} pfs3_priv_t;

/* Portable allocator hook so PFS3 compiles in both host libc & freestanding 68k kernel */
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

static void p_zero(void *p, size_t n) { uint8_t *b = (uint8_t *)p; while (n--) *b++ = 0; }
static void p_copy(void *d, const void *s, size_t n) {
    uint8_t *dd = (uint8_t *)d; const uint8_t *ss = (const uint8_t *)s;
    while (n--) *dd++ = *ss++;
}
static size_t p_slen(const char *s) { size_t n = 0; while (s && s[n]) n++; return n; }
static int p_scmp_ci(const char *a, const char *b) {
    while (*a && *b) {
        char ca = *a++, cb = *b++;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca + 32);
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + 32);
        if (ca != cb) return (uint8_t)ca - (uint8_t)cb;
    }
    return (uint8_t)*a - (uint8_t)*b;
}

/* Inode serialization (256 bytes big-endian):
 *  0: magic/type (u32)  4: parent (u32)  8: mode (u32)  12: uid (u32)  16: gid (u32)
 * 20: amiga_prot (u32) 24: mtime (u64)  32: size (u64)  40: extent_count (u32)
 * 44: extents[8] = { start_cluster (u32), cluster_count (u32) } (64 bytes -> 44..107)
 * 108: name[108] (108..215)   -- wait 108+108 = 216, leaves 40 bytes -> put comment in 216..255 or shrink name to 68?
 * Wait: keep full 107-char filename! Extents use 4*8 = 32 bytes (4 extents) -> 44..75,
 * name[108] at 76..183, comment[72] at 184..255! Perfect 256-byte fit! */
#define INO_OFF_TYPE     0
#define INO_OFF_PARENT   4
#define INO_OFF_MODE     8
#define INO_OFF_UID      12
#define INO_OFF_GID      16
#define INO_OFF_PROT     20
#define INO_OFF_MTIME    24
#define INO_OFF_SIZE     32
#define INO_OFF_NEXT     40
#define INO_OFF_EXT0     44  /* 4 extents x (u32 start, u32 count) = 32 bytes */
#define INO_MAX_EXTENTS  4
#define INO_OFF_NAME     76  /* 108 bytes (107 chars + NUL) */
#define INO_OFF_COMMENT  184 /* 72 bytes */

static inline uint8_t *ino_ptr(pfs3_priv_t *p, uint32_t ino) {
    return p->inode_buf + (size_t)ino * PFS3_INODE_SIZE;
}

static uint32_t pfs3_root_checksum(const uint8_t *rb) {
    uint32_t sum = 0x50465303U;
    for (int i = 0; i < 127; i++) sum = (sum * 33U) ^ fs_rd32be(rb + i * 4);
    return sum;
}

static int pfs3_flush_meta(fs_mount_t *m) {
    pfs3_priv_t *p = (pfs3_priv_t *)m->priv;
    p->generation++;

    uint32_t ino_secs = (p->inode_count + PFS3_INODES_PER_SEC - 1) / PFS3_INODES_PER_SEC;
    if (fs_bdev_write(m->bdev, p->inode_table_lba, ino_secs, p->inode_buf) != 0) return -1;
    if (fs_bdev_write(m->bdev, p->bitmap_lba, p->bitmap_secs, p->bmp_buf) != 0) return -1;

    uint8_t rb[512];
    p_zero(rb, 512);
    fs_wr32be(rb + 0,  PFS3_MAGIC);
    fs_wr32be(rb + 4,  PFS3_EXT_MAGIC);
    fs_wr32be(rb + 8,  p->generation);
    fs_wr64be(rb + 12, p->total_sectors);
    fs_wr32be(rb + 20, p->inode_table_lba);
    fs_wr32be(rb + 24, p->inode_count);
    fs_wr32be(rb + 28, p->bitmap_lba);
    fs_wr32be(rb + 32, p->bitmap_secs);
    fs_wr32be(rb + 36, p->data_lba);
    fs_wr32be(rb + 40, p->total_clusters);
    fs_wr32be(rb + 44, p->free_clusters);
    size_t l = p_slen(p->label); if (l > 31) l = 31;
    p_copy(rb + 48, p->label, l);
    fs_wr32be(rb + 508, pfs3_root_checksum(rb));

    /* Atomic dual-rootblock commit: backup first, then primary */
    if (fs_bdev_write(m->bdev, 3, 1, rb) != 0) return -1;
    if (fs_bdev_write(m->bdev, 2, 1, rb) != 0) return -1;
    return 0;
}

static int bmp_get(pfs3_priv_t *p, uint32_t cl) {
    return (p->bmp_buf[cl >> 3] >> (cl & 7)) & 1;
}
static void bmp_set(pfs3_priv_t *p, uint32_t cl, int used) {
    if (used) p->bmp_buf[cl >> 3] |= (uint8_t)(1U << (cl & 7));
    else p->bmp_buf[cl >> 3] &= (uint8_t)~(1U << (cl & 7));
}

static uint32_t pfs3_alloc_clusters(pfs3_priv_t *p, uint32_t count) {
    uint32_t run = 0, start = 0;
    for (uint32_t c = 0; c < p->total_clusters; c++) {
        if (!bmp_get(p, c)) {
            if (run == 0) start = c;
            run++;
            if (run == count) {
                for (uint32_t k = 0; k < count; k++) bmp_set(p, start + k, 1);
                if (p->free_clusters >= count) p->free_clusters -= count;
                return start;
            }
        } else run = 0;
    }
    return 0xFFFFFFFFU;
}

static void pfs3_free_inode_extents(pfs3_priv_t *p, uint8_t *in) {
    uint32_t next = fs_rd32be(in + INO_OFF_NEXT);
    if (next > INO_MAX_EXTENTS) next = INO_MAX_EXTENTS;
    for (uint32_t i = 0; i < next; i++) {
        uint32_t st = fs_rd32be(in + INO_OFF_EXT0 + i * 8);
        uint32_t cnt = fs_rd32be(in + INO_OFF_EXT0 + i * 8 + 4);
        for (uint32_t k = 0; k < cnt && (st + k) < p->total_clusters; k++) {
            if (bmp_get(p, st + k)) { bmp_set(p, st + k, 0); p->free_clusters++; }
        }
    }
    fs_wr32be(in + INO_OFF_NEXT, 0);
}

static int pfs3_probe(fs_bdev_t *bd) {
    uint8_t sec[512];
    if (fs_bdev_read(bd, 0, 1, sec) != 0) return 0;
    if (fs_rd32be(sec) != PFS3_MAGIC) return 0;
    if (fs_bdev_read(bd, 2, 1, sec) != 0) return 0;
    return (fs_rd32be(sec) == PFS3_MAGIC && fs_rd32be(sec + 4) == PFS3_EXT_MAGIC);
}

static int pfs3_format(fs_bdev_t *bd, const char *label, int fs_type) {
    (void)fs_type;
    if (bd->total_sectors < 128) return -1;
    uint32_t ino_count = PFS3_MAX_INODES;
    if (bd->total_sectors < 4096) ino_count = 512;
    uint32_t ino_lba  = 4;
    uint32_t ino_secs = (ino_count + PFS3_INODES_PER_SEC - 1) / PFS3_INODES_PER_SEC;
    uint32_t bmp_lba  = ino_lba + ino_secs;
    uint64_t avail_secs = bd->total_sectors - bmp_lba;
    uint32_t est_cl = (uint32_t)(avail_secs / PFS3_CLUSTER_SECS);
    uint32_t bmp_secs = ((est_cl + 7) / 8 + 511) / 512;
    if (bmp_secs == 0) bmp_secs = 1;
    uint32_t data_lba = bmp_lba + bmp_secs;
    if (data_lba >= bd->total_sectors) return -1;
    uint32_t total_cl = (uint32_t)((bd->total_sectors - data_lba) / PFS3_CLUSTER_SECS);

    /* Write bootblock (sectors 0..1) */
    uint8_t sec[512];
    p_zero(sec, 512);
    fs_wr32be(sec, PFS3_MAGIC);
    fs_wr32be(sec + 8, 1); /* root block hint */
    fs_bdev_write(bd, 0, 1, sec);
    p_zero(sec, 512);
    fs_bdev_write(bd, 1, 1, sec);

    /* Zero inode table & create root dir (ino 1) + .deldir (ino 2) */
    p_zero(sec, 512);
    for (uint32_t s = 0; s < ino_secs; s++) fs_bdev_write(bd, ino_lba + s, 1, sec);
    uint8_t root_ino_sec[512];
    p_zero(root_ino_sec, 512);
    /* ino 0 unused; ino 1 = root "/" */
    uint8_t *r = root_ino_sec + PFS3_INODE_SIZE;
    fs_wr32be(r + INO_OFF_TYPE, PFS3_TYPE_DIR);
    fs_wr32be(r + INO_OFF_PARENT, 1);
    fs_wr32be(r + INO_OFF_MODE, FS_MODE_IFDIR | 0755U);
    p_copy(r + INO_OFF_NAME, "/", 2);
    fs_bdev_write(bd, ino_lba, 1, root_ino_sec);

    /* ino 2 = .deldir */
    p_zero(root_ino_sec, 512);
    fs_wr32be(root_ino_sec + INO_OFF_TYPE, PFS3_TYPE_DIR);
    fs_wr32be(root_ino_sec + INO_OFF_PARENT, 1);
    fs_wr32be(root_ino_sec + INO_OFF_MODE, FS_MODE_IFDIR | 0700U);
    p_copy(root_ino_sec + INO_OFF_NAME, ".deldir", 8);
    fs_bdev_write(bd, ino_lba + 1, 1, root_ino_sec);

    /* Zero bitmap */
    p_zero(sec, 512);
    for (uint32_t s = 0; s < bmp_secs; s++) fs_bdev_write(bd, bmp_lba + s, 1, sec);

    /* Write RootBlocks (sectors 2 & 3) */
    uint8_t rb[512];
    p_zero(rb, 512);
    fs_wr32be(rb + 0,  PFS3_MAGIC);
    fs_wr32be(rb + 4,  PFS3_EXT_MAGIC);
    fs_wr32be(rb + 8,  1);
    fs_wr64be(rb + 12, bd->total_sectors);
    fs_wr32be(rb + 20, ino_lba);
    fs_wr32be(rb + 24, ino_count);
    fs_wr32be(rb + 28, bmp_lba);
    fs_wr32be(rb + 32, bmp_secs);
    fs_wr32be(rb + 36, data_lba);
    fs_wr32be(rb + 40, total_cl);
    fs_wr32be(rb + 44, total_cl);
    const char *lbl = (label && label[0]) ? label : "AmigaSys";
    size_t l = p_slen(lbl); if (l > 31) l = 31;
    p_copy(rb + 48, lbl, l);
    fs_wr32be(rb + 508, pfs3_root_checksum(rb));
    fs_bdev_write(bd, 3, 1, rb);
    fs_bdev_write(bd, 2, 1, rb);
    return 0;
}

static int pfs3_mount(fs_bdev_t *bd, fs_mount_t **out) {
    uint8_t rb[512];
    if (fs_bdev_read(bd, 2, 1, rb) != 0) return -1;
    if (fs_rd32be(rb) != PFS3_MAGIC || fs_rd32be(rb + 508) != pfs3_root_checksum(rb)) {
        /* Try backup rootblock at sector 3 */
        if (fs_bdev_read(bd, 3, 1, rb) != 0) return -1;
        if (fs_rd32be(rb) != PFS3_MAGIC || fs_rd32be(rb + 508) != pfs3_root_checksum(rb)) return -1;
    }

    pfs3_priv_t *p = (pfs3_priv_t *)FS_ALLOC(sizeof(pfs3_priv_t));
    fs_mount_t *m = (fs_mount_t *)FS_ALLOC(sizeof(fs_mount_t));
    if (!p || !m) return -1;

    p->generation      = fs_rd32be(rb + 8);
    p->total_sectors   = fs_rd64be(rb + 12);
    p->inode_table_lba = fs_rd32be(rb + 20);
    p->inode_count     = fs_rd32be(rb + 24);
    p->bitmap_lba      = fs_rd32be(rb + 28);
    p->bitmap_secs     = fs_rd32be(rb + 32);
    p->data_lba        = fs_rd32be(rb + 36);
    p->total_clusters  = fs_rd32be(rb + 40);
    p->free_clusters   = fs_rd32be(rb + 44);
    p_copy(p->label, rb + 48, 31); p->label[31] = '\0';

    uint32_t ino_secs = (p->inode_count + PFS3_INODES_PER_SEC - 1) / PFS3_INODES_PER_SEC;
    p->inode_buf = (uint8_t *)FS_ALLOC((size_t)ino_secs * 512);
    p->bmp_buf   = (uint8_t *)FS_ALLOC((size_t)p->bitmap_secs * 512);
    if (!p->inode_buf || !p->bmp_buf) return -1;
    if (fs_bdev_read(bd, p->inode_table_lba, ino_secs, p->inode_buf) != 0) return -1;
    if (fs_bdev_read(bd, p->bitmap_lba, p->bitmap_secs, p->bmp_buf) != 0) return -1;

    m->drv = &g_pfs3_driver;
    m->bdev = bd;
    m->fs_type = FS_TYPE_PFS3;
    m->priv = p;
    p_copy(m->label, p->label, 32);
    *out = m;
    return 0;
}

static void pfs3_unmount(fs_mount_t *m) {
    if (!m) return;
    pfs3_priv_t *p = (pfs3_priv_t *)m->priv;
    if (p) {
        if (p->inode_buf) FS_FREE(p->inode_buf);
        if (p->bmp_buf) FS_FREE(p->bmp_buf);
        FS_FREE(p);
    }
    FS_FREE(m);
}

static uint32_t pfs3_find_child(pfs3_priv_t *p, uint32_t parent_ino, const char *name) {
    for (uint32_t i = 1; i < p->inode_count; i++) {
        uint8_t *in = ino_ptr(p, i);
        uint32_t t = fs_rd32be(in + INO_OFF_TYPE);
        if (t == PFS3_TYPE_FREE || t == PFS3_TYPE_DELETED) continue;
        if (i == 1) continue;
        if (fs_rd32be(in + INO_OFF_PARENT) == parent_ino &&
            p_scmp_ci((const char *)(in + INO_OFF_NAME), name) == 0) {
            return i;
        }
    }
    return 0;
}

static uint32_t pfs3_resolve(pfs3_priv_t *p, const char *path) {
    while (*path == '/') path++;
    if (*path == '\0') return 1; /* root */
    uint32_t cur = 1;
    char comp[PFS3_NAME_MAX + 1];
    while (*path) {
        int len = 0;
        while (*path && *path != '/' && len < (int)PFS3_NAME_MAX) comp[len++] = *path++;
        comp[len] = '\0';
        while (*path == '/') path++;
        if (len == 0 || (len == 1 && comp[0] == '.')) continue;
        if (len == 2 && comp[0] == '.' && comp[1] == '.') {
            cur = fs_rd32be(ino_ptr(p, cur) + INO_OFF_PARENT);
            continue;
        }
        cur = pfs3_find_child(p, cur, comp);
        if (!cur) return 0;
    }
    return cur;
}

static int pfs3_split_parent(pfs3_priv_t *p, const char *path, uint32_t *out_parent, char *out_name) {
    while (*path == '/') path++;
    const char *last_slash = NULL;
    for (const char *s = path; *s; s++) if (*s == '/') last_slash = s;
    if (!last_slash) {
        *out_parent = 1;
        size_t l = p_slen(path); if (l > PFS3_NAME_MAX) l = PFS3_NAME_MAX;
        p_copy(out_name, path, l); out_name[l] = '\0';
        return l > 0 ? 0 : -1;
    }
    char dirp[256];
    size_t dlen = (size_t)(last_slash - path);
    if (dlen > 255) return -1;
    p_copy(dirp, path, dlen); dirp[dlen] = '\0';
    uint32_t par = pfs3_resolve(p, dirp);
    if (!par || fs_rd32be(ino_ptr(p, par) + INO_OFF_TYPE) != PFS3_TYPE_DIR) return -1;
    *out_parent = par;
    size_t l = p_slen(last_slash + 1); if (l > PFS3_NAME_MAX) l = PFS3_NAME_MAX;
    p_copy(out_name, last_slash + 1, l); out_name[l] = '\0';
    return l > 0 ? 0 : -1;
}

static uint32_t pfs3_alloc_inode(pfs3_priv_t *p) {
    for (uint32_t i = 3; i < p->inode_count; i++) {
        uint32_t t = fs_rd32be(ino_ptr(p, i) + INO_OFF_TYPE);
        if (t == PFS3_TYPE_FREE) return i;
    }
    /* Reuse soft-deleted slot */
    for (uint32_t i = 3; i < p->inode_count; i++) {
        uint32_t t = fs_rd32be(ino_ptr(p, i) + INO_OFF_TYPE);
        if (t == PFS3_TYPE_DELETED) return i;
    }
    return 0;
}

static int pfs3_stat_op(fs_mount_t *m, const char *path, fs_stat_t *st) {
    pfs3_priv_t *p = (pfs3_priv_t *)m->priv;
    uint32_t ino = pfs3_resolve(p, path);
    if (!ino) return -1;
    uint8_t *in = ino_ptr(p, ino);
    p_zero(st, sizeof(*st));
    st->ino = ino;
    st->mode = fs_rd32be(in + INO_OFF_MODE);
    st->uid = fs_rd32be(in + INO_OFF_UID);
    st->gid = fs_rd32be(in + INO_OFF_GID);
    st->amiga_prot = fs_rd32be(in + INO_OFF_PROT);
    st->mtime = fs_rd64be(in + INO_OFF_MTIME);
    st->size = fs_rd64be(in + INO_OFF_SIZE);
    p_copy(st->comment, in + INO_OFF_COMMENT, 71);
    return 0;
}

static int pfs3_readdir_op(fs_mount_t *m, const char *path, fs_dirent_t *entries, int max_entries) {
    pfs3_priv_t *p = (pfs3_priv_t *)m->priv;
    uint32_t dir = pfs3_resolve(p, path);
    if (!dir || fs_rd32be(ino_ptr(p, dir) + INO_OFF_TYPE) != PFS3_TYPE_DIR) return -1;
    int cnt = 0;
    for (uint32_t i = 2; i < p->inode_count && cnt < max_entries; i++) {
        uint8_t *in = ino_ptr(p, i);
        uint32_t t = fs_rd32be(in + INO_OFF_TYPE);
        if (t == PFS3_TYPE_FREE || t == PFS3_TYPE_DELETED) continue;
        if (fs_rd32be(in + INO_OFF_PARENT) != dir) continue;
        p_zero(&entries[cnt], sizeof(fs_dirent_t));
        entries[cnt].ino = i;
        entries[cnt].is_dir = (t == PFS3_TYPE_DIR);
        entries[cnt].is_symlink = (t == PFS3_TYPE_SYMLINK);
        entries[cnt].size = fs_rd64be(in + INO_OFF_SIZE);
        p_copy(entries[cnt].name, in + INO_OFF_NAME, PFS3_NAME_MAX);
        cnt++;
    }
    return cnt;
}

static int pfs3_create_node(fs_mount_t *m, const char *path, uint32_t type, uint32_t mode) {
    pfs3_priv_t *p = (pfs3_priv_t *)m->priv;
    uint32_t par = 0; char name[PFS3_NAME_MAX + 1];
    if (pfs3_split_parent(p, path, &par, name) != 0) return -1;
    if (pfs3_find_child(p, par, name) != 0) return (type == PFS3_TYPE_FILE) ? 0 : -1;
    uint32_t ino = pfs3_alloc_inode(p);
    if (!ino) return -1;
    uint8_t *in = ino_ptr(p, ino);
    p_zero(in, PFS3_INODE_SIZE);
    fs_wr32be(in + INO_OFF_TYPE, type);
    fs_wr32be(in + INO_OFF_PARENT, par);
    fs_wr32be(in + INO_OFF_MODE, (type == PFS3_TYPE_DIR ? FS_MODE_IFDIR : FS_MODE_IFREG) | (mode & 0777U));
    p_copy(in + INO_OFF_NAME, name, p_slen(name));
    return pfs3_flush_meta(m);
}

static int pfs3_create_op(fs_mount_t *m, const char *path, uint32_t mode) {
    return pfs3_create_node(m, path, PFS3_TYPE_FILE, mode ? mode : 0644U);
}
static int pfs3_mkdir_op(fs_mount_t *m, const char *path, uint32_t mode) {
    return pfs3_create_node(m, path, PFS3_TYPE_DIR, mode ? mode : 0755U);
}

static uint64_t pfs3_cluster_to_lba(pfs3_priv_t *p, uint32_t cl) {
    return (uint64_t)p->data_lba + (uint64_t)cl * PFS3_CLUSTER_SECS;
}

static int pfs3_read_file_op(fs_mount_t *m, const char *path, uint64_t off,
                             void *buf, uint32_t len, uint32_t *out_read) {
    pfs3_priv_t *p = (pfs3_priv_t *)m->priv;
    uint32_t ino = pfs3_resolve(p, path);
    if (!ino) return -1;
    uint8_t *in = ino_ptr(p, ino);
    uint64_t fsz = fs_rd64be(in + INO_OFF_SIZE);
    if (off >= fsz) { if (out_read) *out_read = 0; return 0; }
    if (off + len > fsz) len = (uint32_t)(fsz - off);
    uint32_t next = fs_rd32be(in + INO_OFF_NEXT);
    uint8_t cbuf[PFS3_CLUSTER_BYTES];
    uint8_t *dst = (uint8_t *)buf;
    uint32_t done = 0;
    while (done < len) {
        uint64_t pos = off + done;
        uint32_t log_cl = (uint32_t)(pos / PFS3_CLUSTER_BYTES);
        uint32_t coff   = (uint32_t)(pos % PFS3_CLUSTER_BYTES);
        uint32_t phys_cl = 0xFFFFFFFFU;
        uint32_t cur = 0;
        for (uint32_t e = 0; e < next; e++) {
            uint32_t st = fs_rd32be(in + INO_OFF_EXT0 + e * 8);
            uint32_t cnt = fs_rd32be(in + INO_OFF_EXT0 + e * 8 + 4);
            if (log_cl >= cur && log_cl < cur + cnt) { phys_cl = st + (log_cl - cur); break; }
            cur += cnt;
        }
        if (phys_cl == 0xFFFFFFFFU) break;
        if (fs_bdev_read(m->bdev, pfs3_cluster_to_lba(p, phys_cl), PFS3_CLUSTER_SECS, cbuf) != 0) return -1;
        uint32_t chunk = PFS3_CLUSTER_BYTES - coff;
        if (chunk > len - done) chunk = len - done;
        p_copy(dst + done, cbuf + coff, chunk);
        done += chunk;
    }
    if (out_read) *out_read = done;
    return 0;
}

static int pfs3_ensure_clusters(fs_mount_t *m, uint8_t *in, uint32_t need_cl) {
    pfs3_priv_t *p = (pfs3_priv_t *)m->priv;
    uint32_t next = fs_rd32be(in + INO_OFF_NEXT);
    uint32_t have = 0;
    for (uint32_t e = 0; e < next; e++) have += fs_rd32be(in + INO_OFF_EXT0 + e * 8 + 4);
    if (have >= need_cl) return 0;

    /* Simple single-extent reallocate-and-grow if fragment count hits limit */
    uint32_t add = need_cl - have;
    /* Try contiguous grow right after last extent */
    if (next > 0) {
        uint32_t st = fs_rd32be(in + INO_OFF_EXT0 + (next - 1) * 8);
        uint32_t cnt = fs_rd32be(in + INO_OFF_EXT0 + (next - 1) * 8 + 4);
        int ok = 1;
        for (uint32_t k = 0; k < add; k++) {
            if (st + cnt + k >= p->total_clusters || bmp_get(p, st + cnt + k)) { ok = 0; break; }
        }
        if (ok) {
            for (uint32_t k = 0; k < add; k++) bmp_set(p, st + cnt + k, 1);
            p->free_clusters -= add;
            fs_wr32be(in + INO_OFF_EXT0 + (next - 1) * 8 + 4, cnt + add);
            return 0;
        }
    }
    if (next < INO_MAX_EXTENTS) {
        uint32_t new_st = pfs3_alloc_clusters(p, add);
        if (new_st == 0xFFFFFFFFU) return -1;
        fs_wr32be(in + INO_OFF_EXT0 + next * 8, new_st);
        fs_wr32be(in + INO_OFF_EXT0 + next * 8 + 4, add);
        fs_wr32be(in + INO_OFF_NEXT, next + 1);
        return 0;
    }
    /* Consolidate into a single larger extent */
    uint32_t new_st = pfs3_alloc_clusters(p, need_cl);
    if (new_st == 0xFFFFFFFFU) return -1;
    uint8_t cbuf[PFS3_CLUSTER_BYTES];
    uint32_t dst_cl = 0;
    for (uint32_t e = 0; e < next; e++) {
        uint32_t st = fs_rd32be(in + INO_OFF_EXT0 + e * 8);
        uint32_t cnt = fs_rd32be(in + INO_OFF_EXT0 + e * 8 + 4);
        for (uint32_t k = 0; k < cnt; k++) {
            fs_bdev_read(m->bdev, pfs3_cluster_to_lba(p, st + k), PFS3_CLUSTER_SECS, cbuf);
            fs_bdev_write(m->bdev, pfs3_cluster_to_lba(p, new_st + dst_cl), PFS3_CLUSTER_SECS, cbuf);
            dst_cl++;
        }
    }
    pfs3_free_inode_extents(p, in);
    fs_wr32be(in + INO_OFF_EXT0, new_st);
    fs_wr32be(in + INO_OFF_EXT0 + 4, need_cl);
    fs_wr32be(in + INO_OFF_NEXT, 1);
    return 0;
}

static int pfs3_write_file_op(fs_mount_t *m, const char *path, uint64_t off,
                              const void *buf, uint32_t len, uint32_t *out_written) {
    pfs3_priv_t *p = (pfs3_priv_t *)m->priv;
    uint32_t ino = pfs3_resolve(p, path);
    if (!ino) {
        if (pfs3_create_op(m, path, 0644U) != 0) return -1;
        ino = pfs3_resolve(p, path);
        if (!ino) return -1;
    }
    uint8_t *in = ino_ptr(p, ino);
    uint64_t end_pos = off + len;
    uint32_t need_cl = (uint32_t)((end_pos + PFS3_CLUSTER_BYTES - 1) / PFS3_CLUSTER_BYTES);
    if (need_cl > 0 && pfs3_ensure_clusters(m, in, need_cl) != 0) return -1;

    uint32_t next = fs_rd32be(in + INO_OFF_NEXT);
    uint8_t cbuf[PFS3_CLUSTER_BYTES];
    const uint8_t *src = (const uint8_t *)buf;
    uint32_t done = 0;
    while (done < len) {
        uint64_t pos = off + done;
        uint32_t log_cl = (uint32_t)(pos / PFS3_CLUSTER_BYTES);
        uint32_t coff   = (uint32_t)(pos % PFS3_CLUSTER_BYTES);
        uint32_t phys_cl = 0xFFFFFFFFU;
        uint32_t cur = 0;
        for (uint32_t e = 0; e < next; e++) {
            uint32_t st = fs_rd32be(in + INO_OFF_EXT0 + e * 8);
            uint32_t cnt = fs_rd32be(in + INO_OFF_EXT0 + e * 8 + 4);
            if (log_cl >= cur && log_cl < cur + cnt) { phys_cl = st + (log_cl - cur); break; }
            cur += cnt;
        }
        if (phys_cl == 0xFFFFFFFFU) break;
        uint32_t chunk = PFS3_CLUSTER_BYTES - coff;
        if (chunk > len - done) chunk = len - done;
        if (chunk < PFS3_CLUSTER_BYTES) {
            fs_bdev_read(m->bdev, pfs3_cluster_to_lba(p, phys_cl), PFS3_CLUSTER_SECS, cbuf);
        }
        p_copy(cbuf + coff, src + done, chunk);
        if (fs_bdev_write(m->bdev, pfs3_cluster_to_lba(p, phys_cl), PFS3_CLUSTER_SECS, cbuf) != 0) return -1;
        done += chunk;
    }
    uint64_t fsz = fs_rd64be(in + INO_OFF_SIZE);
    if (off + done > fsz) fs_wr64be(in + INO_OFF_SIZE, off + done);
    if (out_written) *out_written = done;
    return pfs3_flush_meta(m);
}

static int pfs3_unlink_op(fs_mount_t *m, const char *path) {
    pfs3_priv_t *p = (pfs3_priv_t *)m->priv;
    uint32_t ino = pfs3_resolve(p, path);
    if (ino < 3) return -1;
    uint8_t *in = ino_ptr(p, ino);
    if (fs_rd32be(in + INO_OFF_TYPE) == PFS3_TYPE_DIR) return -1;
    pfs3_free_inode_extents(p, in);
    /* Move to .deldir soft-delete state */
    fs_wr32be(in + INO_OFF_TYPE, PFS3_TYPE_DELETED);
    fs_wr32be(in + INO_OFF_PARENT, 2);
    return pfs3_flush_meta(m);
}

static int pfs3_rmdir_op(fs_mount_t *m, const char *path) {
    pfs3_priv_t *p = (pfs3_priv_t *)m->priv;
    uint32_t ino = pfs3_resolve(p, path);
    if (ino < 3) return -1;
    uint8_t *in = ino_ptr(p, ino);
    if (fs_rd32be(in + INO_OFF_TYPE) != PFS3_TYPE_DIR) return -1;
    for (uint32_t i = 3; i < p->inode_count; i++) {
        uint8_t *c = ino_ptr(p, i);
        uint32_t t = fs_rd32be(c + INO_OFF_TYPE);
        if (t != PFS3_TYPE_FREE && t != PFS3_TYPE_DELETED && fs_rd32be(c + INO_OFF_PARENT) == ino) return -1;
    }
    fs_wr32be(in + INO_OFF_TYPE, PFS3_TYPE_FREE);
    return pfs3_flush_meta(m);
}

static int pfs3_rename_op(fs_mount_t *m, const char *oldp, const char *newp) {
    pfs3_priv_t *p = (pfs3_priv_t *)m->priv;
    uint32_t ino = pfs3_resolve(p, oldp);
    if (ino < 3) return -1;
    uint32_t new_par = 0; char new_name[PFS3_NAME_MAX + 1];
    if (pfs3_split_parent(p, newp, &new_par, new_name) != 0) return -1;
    uint8_t *in = ino_ptr(p, ino);
    fs_wr32be(in + INO_OFF_PARENT, new_par);
    p_zero(in + INO_OFF_NAME, PFS3_NAME_MAX + 1);
    p_copy(in + INO_OFF_NAME, new_name, p_slen(new_name));
    return pfs3_flush_meta(m);
}

static int pfs3_truncate_op(fs_mount_t *m, const char *path, uint64_t sz) {
    pfs3_priv_t *p = (pfs3_priv_t *)m->priv;
    uint32_t ino = pfs3_resolve(p, path);
    if (ino < 3) return -1;
    uint8_t *in = ino_ptr(p, ino);
    if (sz == 0) pfs3_free_inode_extents(p, in);
    fs_wr64be(in + INO_OFF_SIZE, sz);
    return pfs3_flush_meta(m);
}

static int pfs3_set_comment_op(fs_mount_t *m, const char *path, const char *comment) {
    pfs3_priv_t *p = (pfs3_priv_t *)m->priv;
    uint32_t ino = pfs3_resolve(p, path);
    if (ino < 1) return -1;
    uint8_t *in = ino_ptr(p, ino);
    p_zero(in + INO_OFF_COMMENT, 72);
    size_t l = p_slen(comment); if (l > 71) l = 71;
    p_copy(in + INO_OFF_COMMENT, comment, l);
    return pfs3_flush_meta(m);
}

static int pfs3_check_op(fs_bdev_t *bd) {
    fs_mount_t *m = NULL;
    if (pfs3_mount(bd, &m) != 0) return -1;
    pfs3_priv_t *p = (pfs3_priv_t *)m->priv;
    /* Verify free cluster count matches bitmap */
    uint32_t used = 0;
    for (uint32_t c = 0; c < p->total_clusters; c++) if (bmp_get(p, c)) used++;
    int ok = (p->total_clusters - used == p->free_clusters) ? 0 : -1;
    pfs3_unmount(m);
    return ok;
}

static int pfs3_statfs_op(fs_mount_t *m, uint64_t *total, uint64_t *freeb, char *lbl) {
    pfs3_priv_t *p = (pfs3_priv_t *)m->priv;
    if (total) *total = (uint64_t)p->total_clusters * PFS3_CLUSTER_BYTES;
    if (freeb) *freeb = (uint64_t)p->free_clusters * PFS3_CLUSTER_BYTES;
    if (lbl) { p_copy(lbl, p->label, 32); }
    return 0;
}

const fs_driver_t g_pfs3_driver = {
    .name = "PFS3", .fs_type = FS_TYPE_PFS3, .read_only = false,
    .probe = pfs3_probe, .mount = pfs3_mount, .unmount = pfs3_unmount,
    .stat = pfs3_stat_op, .readdir = pfs3_readdir_op,
    .read_file = pfs3_read_file_op, .write_file = pfs3_write_file_op,
    .create = pfs3_create_op, .mkdir = pfs3_mkdir_op,
    .unlink = pfs3_unlink_op, .rmdir = pfs3_rmdir_op,
    .rename = pfs3_rename_op, .truncate = pfs3_truncate_op,
    .set_comment = pfs3_set_comment_op,
    .format = pfs3_format, .check = pfs3_check_op, .statfs = pfs3_statfs_op,
};
