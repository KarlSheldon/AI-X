#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include "vfs_fs.h"

/* Host CLI & verification harness compiled with exact same filesystems/ sources
 * used inside the 68060 OS!
 * Modes:
 *   fs_host_tool selftest
 *   fs_host_tool mkpfs3 <img_path> <offset_lba> <num_sectors> <label> <src_tree_dir>
 *   fs_host_tool probe <img_path> [offset_lba] [num_sectors]
 *   fs_host_tool test_rw <img_path> <fs_name>
 */

typedef struct { FILE *fp; } file_bdev_ctx_t;

static int fb_read(fs_bdev_t *bd, uint64_t lba, uint32_t count, void *buf) {
    FILE *fp = ((file_bdev_ctx_t *)bd->ctx)->fp;
    if (fseeko(fp, (off_t)(lba * 512ULL), SEEK_SET) != 0) return -1;
    return fread(buf, 512, count, fp) == count ? 0 : -1;
}
static int fb_write(fs_bdev_t *bd, uint64_t lba, uint32_t count, const void *buf) {
    FILE *fp = ((file_bdev_ctx_t *)bd->ctx)->fp;
    if (fseeko(fp, (off_t)(lba * 512ULL), SEEK_SET) != 0) return -1;
    int rc = fwrite(buf, 512, count, fp) == count ? 0 : -1;
    fflush(fp);
    return rc;
}
static int fb_flush(fs_bdev_t *bd) { fflush(((file_bdev_ctx_t *)bd->ctx)->fp); return 0; }

static void open_bdev(const char *path, uint64_t part_lba, uint64_t nsec, fs_bdev_t *bd, file_bdev_ctx_t *ctx) {
    FILE *fp = fopen(path, "r+b");
    if (!fp) { perror(path); exit(1); }
    fseeko(fp, 0, SEEK_END);
    uint64_t fsz = (uint64_t)ftello(fp);
    ctx->fp = fp;
    memset(bd, 0, sizeof(*bd));
    bd->sector_size = 512;
    bd->part_lba = part_lba;
    bd->total_sectors = nsec ? nsec : ((fsz / 512ULL) - part_lba);
    bd->ctx = ctx;
    bd->read = fb_read;
    bd->write = fb_write;
    bd->flush = fb_flush;
}

#include <dirent.h>
#include <sys/stat.h>

static void import_dir_rec(fs_mount_t *m, const char *host_dir, const char *vfs_dir) {
    DIR *d = opendir(host_dir);
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
        char hp[2048], vp[1024];
        snprintf(hp, sizeof(hp), "%s/%s", host_dir, de->d_name);
        if (strcmp(vfs_dir, "/") == 0) snprintf(vp, sizeof(vp), "/%s", de->d_name);
        else snprintf(vp, sizeof(vp), "%s/%s", vfs_dir, de->d_name);
        struct stat st;
        if (lstat(hp, &st) != 0) continue;
        if (S_ISLNK(st.st_mode)) {
            char target[512];
            ssize_t tl = readlink(hp, target, sizeof(target) - 1);
            if (tl >= 0) {
                target[tl] = '\0';
                if (m->drv->symlink && m->drv->symlink(m, target, vp) != 0) {
                    fprintf(stderr, "warn: symlink failed %s -> %s\n", vp, target);
                }
            }
        } else if (S_ISDIR(st.st_mode)) {
            uint32_t mode = (uint32_t)(st.st_mode & 07777U);
            m->drv->mkdir(m, vp, mode);
            if (m->drv->chmod) m->drv->chmod(m, vp, mode);
            import_dir_rec(m, hp, vp);
        } else if (S_ISREG(st.st_mode)) {
            FILE *fp = fopen(hp, "rb");
            if (!fp) continue;
            uint32_t mode = (uint32_t)(st.st_mode & 07777U);
            if (m->drv->create(m, vp, mode) == 0) {
                static uint8_t chunk[262144];
                uint64_t off = 0;
                for (;;) {
                    size_t got = fread(chunk, 1, sizeof(chunk), fp);
                    if (got == 0) break;
                    uint32_t wr = 0;
                    if (m->drv->write_file(m, vp, off, chunk, (uint32_t)got, &wr) != 0 || wr != (uint32_t)got) {
                        fprintf(stderr, "error: write failed %s at offset %llu\n", vp, (unsigned long long)off);
                        break;
                    }
                    off += got;
                }
                if (m->drv->chmod) m->drv->chmod(m, vp, mode);
            } else {
                fprintf(stderr, "error: create failed %s\n", vp);
            }
            fclose(fp);
        }
    }
    closedir(d);
}

static int run_part_selftest(void) {
    const char *schemes[] = { "GPT", "MBR", "RDB" };
    int vals[] = { PART_SCHEME_GPT, PART_SCHEME_MBR, PART_SCHEME_RDB };
    for (int i = 0; i < 3; i++) {
        char path[64];
        snprintf(path, sizeof(path), "/tmp/test_part_%s.img", schemes[i]);
        FILE *fp = fopen(path, "w+b");
        if (ftruncate(fileno(fp), 16 * 1024 * 1024) != 0) { fclose(fp); return 1; }
        fclose(fp);
        fs_bdev_t bd; file_bdev_ctx_t ctx;
        open_bdev(path, 0, 0, &bd, &ctx);
        part_table_t pt, rt;
        memset(&pt, 0, sizeof(pt));
        pt.scheme = vals[i];
        pt.count = 2;
        strcpy(pt.entries[0].name, "ESP");
        pt.entries[0].start_lba = 2048; pt.entries[0].num_sectors = 8192;
        pt.entries[0].role = PART_ROLE_ESP; pt.entries[0].mbr_type = 0xEF;
        pt.entries[0].dos_type = 0x50465303U;
        strcpy(pt.entries[1].name, "DH0");
        pt.entries[1].start_lba = 10240; pt.entries[1].num_sectors = 16384;
        pt.entries[1].role = PART_ROLE_SYS; pt.entries[1].mbr_type = 0x76;
        pt.entries[1].dos_type = 0x50465303U;
        if (part_write(&bd, &pt) != 0 || part_read(&bd, &rt) != 0 || rt.scheme != vals[i] || rt.count != 2) {
            fprintf(stderr, "FAIL partition round-trip %s\n", schemes[i]);
            return 1;
        }
        fclose(ctx.fp);
        printf("PASS partition scheme %s (%d entries)\n", schemes[i], rt.count);
    }
    return 0;
}

static int run_rw_test(const char *path, const char *fs_name, int do_format) {
    fs_bdev_t bd; file_bdev_ctx_t ctx;
    open_bdev(path, 0, 0, &bd, &ctx);
    int fstype = fs_type_from_name(fs_name);
    const fs_driver_t *drv = fs_find_driver_by_name(fs_name);
    if (!drv) { fprintf(stderr, "Unknown FS %s\n", fs_name); return 1; }
    if (do_format && drv->format) {
        if (drv->format(&bd, "TESTVOL", fstype) != 0) {
            fprintf(stderr, "FAIL format %s\n", fs_name); return 1;
        }
    }
    if (!drv->probe(&bd)) { fprintf(stderr, "FAIL probe %s\n", fs_name); return 1; }
    fs_mount_t *m = NULL;
    if (drv->mount(&bd, &m) != 0) { fprintf(stderr, "FAIL mount %s\n", fs_name); return 1; }
    if (!drv->read_only && drv->write_file) {
        const char *payload = "Hello from AmigaOS68k clean-room VFS on 68060!\n";
        uint32_t wr = 0, rd = 0;
        char buf[128]; memset(buf, 0, sizeof(buf));
        if (drv->mkdir) drv->mkdir(m, "/docs", 0755);
        if (drv->write_file(m, "/hello.txt", 0, payload, (uint32_t)strlen(payload), &wr) != 0 || wr != strlen(payload)) {
            fprintf(stderr, "FAIL write %s\n", fs_name); return 1;
        }
        if (drv->read_file(m, "/hello.txt", 0, buf, sizeof(buf), &rd) != 0 || strcmp(buf, payload) != 0) {
            fprintf(stderr, "FAIL read verify %s (got '%s')\n", fs_name, buf); return 1;
        }
        if (drv->set_comment) drv->set_comment(m, "/hello.txt", "AmigaOS68k PFS3 filenote OK");
        fs_dirent_t ents[32];
        int n = drv->readdir(m, "/", ents, 32);
        if (n < 1) { fprintf(stderr, "FAIL readdir %s\n", fs_name); return 1; }
    }
    if (drv->check && drv->check(&bd) != 0) {
        fprintf(stderr, "FAIL check %s\n", fs_name); return 1;
    }
    drv->unmount(m);
    fclose(ctx.fp);
    printf("PASS filesystem %s (%s)\n", fs_name, drv->read_only ? "RO" : "R/W");
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) return 1;
    if (strcmp(argv[1], "selftest") == 0) return run_part_selftest();
    if (strcmp(argv[1], "test_rw") == 0 && argc >= 4) {
        return run_rw_test(argv[2], argv[3], argc >= 5 && strcmp(argv[4], "fmt") == 0);
    }
    if (strcmp(argv[1], "mkpfs3") == 0 && argc >= 7) {
        fs_bdev_t bd; file_bdev_ctx_t ctx;
        uint64_t off = strtoull(argv[3], NULL, 0);
        uint64_t nsec = strtoull(argv[4], NULL, 0);
        open_bdev(argv[2], off, nsec, &bd, &ctx);
        if (g_pfs3_driver.format(&bd, argv[5], FS_TYPE_PFS3) != 0) { fprintf(stderr, "mkpfs3 format failed\n"); return 1; }
        fs_mount_t *m = NULL;
        if (g_pfs3_driver.mount(&bd, &m) != 0) { fprintf(stderr, "mkpfs3 mount failed\n"); return 1; }
        if (g_pfs3_driver.set_defer_flush) g_pfs3_driver.set_defer_flush(m, 1);
        import_dir_rec(m, argv[6], "/");
        if (g_pfs3_driver.set_defer_flush) g_pfs3_driver.set_defer_flush(m, 0);
        g_pfs3_driver.unmount(m);
        if (g_pfs3_driver.check(&bd) != 0) { fprintf(stderr, "mkpfs3 check failed\n"); return 1; }
        fclose(ctx.fp);
        printf("mkpfs3 OK: %s @ LBA %llu (%llu secs) label=%s\n", argv[2], (unsigned long long)off, (unsigned long long)nsec, argv[5]);
        return 0;
    }
    return 1;
}
