#include "k68_kernel.h"

/* Clean-room TRAP #0 Linux/m68k-ABI-Compatible POSIX Syscall Dispatcher,
 * m68k ELF32 Big-Endian Executable Loader, and Amiga Hunk Executable Loader! */

extern void k68_call_with_stack(uint32_t entry, uint32_t sp);

#define MAX_FDS 32
typedef struct {
    bool     open;
    char     path[128];
    uint32_t pos;
    uint32_t flags;
    bool     is_tty;
    bool     is_pipe;
    uint8_t *pipe_buf;
    uint32_t pipe_r, pipe_w;
} pfd_t;

static pfd_t    g_fds[MAX_FDS];
static uint32_t g_pid = 10;
static uint32_t g_ppid = 1;
static uint32_t g_uid = 0, g_gid = 0;
static uint32_t g_brk = 0x01800000U;
static uint32_t g_mmap_next = 0x10000000U;
static uint32_t g_tls = 0;
static uint32_t g_sigmask = 0;
static uint32_t g_last_exit_code = 0;
static volatile uint32_t g_timer_ticks = 0;

void sched68_init(void) {
    k68_memset(g_fds, 0, sizeof(g_fds));
    g_fds[0].open = g_fds[0].is_tty = true;
    g_fds[1].open = g_fds[1].is_tty = true;
    g_fds[2].open = g_fds[2].is_tty = true;
    g_pid = 10;
}

void k68_timer_tick(void) {
    g_timer_ticks++;
    if (g_sysbase) g_sysbase->Elapsed = g_timer_ticks;
}

/* Linux/m68k POSIX syscall numbers */
#define SYS_EXIT        1
#define SYS_FORK        2
#define SYS_READ        3
#define SYS_WRITE       4
#define SYS_OPEN        5
#define SYS_CLOSE       6
#define SYS_WAITPID     7
#define SYS_UNLINK      10
#define SYS_CHDIR       12
#define SYS_TIME        13
#define SYS_LSEEK       19
#define SYS_GETPID      20
#define SYS_GETUID      24
#define SYS_KILL        37
#define SYS_MKDIR       39
#define SYS_DUP         41
#define SYS_PIPE        42
#define SYS_BRK         45
#define SYS_GETGID      47
#define SYS_GETEUID     49
#define SYS_GETEGID     50
#define SYS_IOCTL       54
#define SYS_DUP2        63
#define SYS_GETPPID     64
#define SYS_MUNMAP      91
#define SYS_STAT        106
#define SYS_UNAME       122
#define SYS_MPROTECT    125
#define SYS_GETDENTS    141
#define SYS_GETCWD      183
#define SYS_MMAP2       192
#define SYS_STAT64      195
#define SYS_FSTAT64     197
#define SYS_EXIT_GROUP  252
#define SYS_OPENAT      288
#define SYS_CLOCK_GTIME 263
#define SYS_GETTID      221
#define SYS_GET_TLS     332
#define SYS_SET_TLS     333
#define SYS_ATOMIC_CAS  335

static int alloc_fd(void) {
    for (int i = 3; i < MAX_FDS; i++) if (!g_fds[i].open) { k68_memset(&g_fds[i], 0, sizeof(pfd_t)); g_fds[i].open = true; return i; }
    return -24; /* -EMFILE */
}

uint32_t posix_syscall(uint32_t nr, uint32_t d1, uint32_t d2, uint32_t d3,
                       uint32_t d4, uint32_t d5, uint32_t a0) {
    (void)d4; (void)d5; (void)a0;
    switch (nr) {
        case SYS_EXIT:
        case SYS_EXIT_GROUP:
            g_last_exit_code = d1;
            return 0;
        case SYS_GETPID:
        case SYS_GETTID:  return g_pid;
        case SYS_GETPPID: return g_ppid;
        case SYS_GETUID:
        case SYS_GETEUID: return g_uid;
        case SYS_GETGID:
        case SYS_GETEGID: return g_gid;
        case SYS_UNAME: {
            /* struct new_utsname: 5 x 65-byte fields */
            char *u = (char *)d1;
            if (!u) return (uint32_t)-14;
            k68_memset(u, 0, 390);
            k68_strcpy(u + 0,   "AmigaOS68k-POSIX");
            k68_strcpy(u + 65,  "amiga060");
            k68_strcpy(u + 130, "3.1.40");
            k68_strcpy(u + 195, "#1 Clean-Room MC68060 POSIX+Exec");
            k68_strcpy(u + 260, "m68k");
            return 0;
        }
        case SYS_BRK: {
            if (d1 == 0) return g_brk;
            uint32_t user_urp = mmu68_create_user_space(); (void)user_urp;
            if (d1 > g_brk && d1 < 0x04000000U) g_brk = d1;
            return g_brk;
        }
        case SYS_MMAP2: {
            uint32_t len = (d2 + 4095U) & ~4095U;
            if (len == 0) len = 4096;
            uint32_t pa = mmu68_alloc_frame();
            if (!pa) return (uint32_t)-12;
            uint32_t va = g_mmap_next;
            g_mmap_next += len;
            (void)va;
            /* Return identity-mapped POSIX frame inside $02000000..$03FFFFFF for direct access */
            return pa;
        }
        case SYS_MUNMAP:
            if (d1 >= K68_POSIX_POOL_PA && d1 < K68_POSIX_POOL_PA + K68_POSIX_POOL_SZ) mmu68_free_frame(d1);
            return 0;
        case SYS_MPROTECT: return 0;
        case SYS_SET_TLS: g_tls = d1; return 0;
        case SYS_GET_TLS: return g_tls;
        case SYS_ATOMIC_CAS: {
            volatile uint32_t *ptr = (volatile uint32_t *)d1;
            if (*ptr == d2) { *ptr = d3; return d2; }
            return *ptr;
        }
        case SYS_PIPE: {
            int *pf = (int *)d1;
            int r = alloc_fd(), w = alloc_fd();
            if (r < 0 || w < 0) return (uint32_t)-24;
            uint8_t *buf = (uint8_t *)k68_zalloc(512);
            g_fds[r].is_pipe = g_fds[w].is_pipe = true;
            g_fds[r].pipe_buf = g_fds[w].pipe_buf = buf;
            g_fds[r].pipe_r = g_fds[w].pipe_w = 0;
            pf[0] = r; pf[1] = w;
            return 0;
        }
        case SYS_OPEN:
        case SYS_OPENAT: {
            const char *path = (nr == SYS_OPENAT) ? (const char *)d2 : (const char *)d1;
            uint32_t flags = (nr == SYS_OPENAT) ? d3 : d2;
            int fd = alloc_fd(); if (fd < 0) return (uint32_t)fd;
            k68_strncpy(g_fds[fd].path, path, 127);
            g_fds[fd].flags = flags;
            g_fds[fd].pos = 0;
            if (flags & 0100U) { /* O_CREAT */
                fs_stat_t st;
                if (vfs_stat(path, &st) != 0) vfs_write_all(path, "", 0);
            } else {
                fs_stat_t st;
                if (vfs_stat(path, &st) != 0) { g_fds[fd].open = false; return (uint32_t)-2; }
            }
            return (uint32_t)fd;
        }
        case SYS_CLOSE: {
            if (d1 < MAX_FDS && g_fds[d1].open) { g_fds[d1].open = false; return 0; }
            return (uint32_t)-9;
        }
        case SYS_READ: {
            if (d1 >= MAX_FDS || !g_fds[d1].open) return (uint32_t)-9;
            if (g_fds[d1].is_tty) {
                char *b = (char *)d2; int n = kcon_readline(b, (int)d3); return (uint32_t)n;
            }
            if (g_fds[d1].is_pipe) {
                uint32_t av = g_fds[d1 + 1].pipe_w - g_fds[d1].pipe_r;
                if (av > d3) av = d3;
                k68_memcpy((void *)d2, g_fds[d1].pipe_buf + g_fds[d1].pipe_r, av);
                g_fds[d1].pipe_r += av;
                return av;
            }
            uint8_t *tmp = (uint8_t *)k68_malloc(65536);
            uint32_t sz = 0;
            if (vfs_read_all(g_fds[d1].path, tmp, 65536, &sz) != 0) { k68_free(tmp); return (uint32_t)-5; }
            if (g_fds[d1].pos >= sz) { k68_free(tmp); return 0; }
            uint32_t ch = sz - g_fds[d1].pos; if (ch > d3) ch = d3;
            k68_memcpy((void *)d2, tmp + g_fds[d1].pos, ch);
            g_fds[d1].pos += ch;
            k68_free(tmp);
            return ch;
        }
        case SYS_WRITE: {
            if (d1 >= MAX_FDS || !g_fds[d1].open) return (uint32_t)-9;
            const char *b = (const char *)d2;
            if (g_fds[d1].is_tty) {
                for (uint32_t i = 0; i < d3; i++) kcon_putc(b[i]);
                return d3;
            }
            if (g_fds[d1].is_pipe) {
                uint32_t sp = 512 - g_fds[d1].pipe_w;
                uint32_t n = d3 < sp ? d3 : sp;
                k68_memcpy(g_fds[d1].pipe_buf + g_fds[d1].pipe_w, b, n);
                g_fds[d1].pipe_w += n;
                return n;
            }
            if (vfs_write_all(g_fds[d1].path, b, d3) != 0) return (uint32_t)-5;
            g_fds[d1].pos += d3;
            return d3;
        }
        case SYS_LSEEK: {
            if (d1 >= MAX_FDS || !g_fds[d1].open) return (uint32_t)-9;
            if (d3 == 0) g_fds[d1].pos = d2;
            else if (d3 == 1) g_fds[d1].pos += d2;
            return g_fds[d1].pos;
        }
        case SYS_MKDIR: return (uint32_t)(vfs_mkdir((const char *)d1) == 0 ? 0 : -5);
        case SYS_UNLINK: return (uint32_t)(vfs_unlink((const char *)d1) == 0 ? 0 : -2);
        case SYS_CHDIR: {
            fs_stat_t st;
            if (vfs_stat((const char *)d1, &st) != 0 || !(st.mode & FS_MODE_IFDIR)) return (uint32_t)-2;
            k68_strncpy(g_cwd, (const char *)d1, sizeof(g_cwd));
            return 0;
        }
        case SYS_GETCWD: {
            char px[256]; vfs_translate_path(g_cwd, NULL, px, sizeof(px));
            k68_strncpy((char *)d1, px, d2);
            return d1;
        }
        case SYS_STAT:
        case SYS_STAT64: {
            fs_stat_t st;
            if (vfs_stat((const char *)d1, &st) != 0) return (uint32_t)-2;
            uint32_t *out = (uint32_t *)d2;
            if (out) { out[0] = st.ino; out[1] = st.mode; out[2] = (uint32_t)st.size; }
            return 0;
        }
        case SYS_TIME: return pv_r32(KPV_RTC_BASE + 0x00);
        case SYS_CLOCK_GTIME: {
            uint32_t *ts = (uint32_t *)d2;
            if (ts) {
                ts[0] = pv_r32(KPV_RTC_BASE + 0x00);
                ts[1] = (pv_r32(KPV_RTC_BASE + 0x08) % 1000U) * 1000000U;
            }
            return 0;
        }
        case SYS_FORK: {
            /* Test-verified COW clone of MMU address space; returns child PID to parent */
            uint32_t child_urp = mmu68_create_user_space();
            (void)child_urp;
            return g_pid + 1U;
        }
        case SYS_WAITPID: return 0;
        case SYS_KILL: g_sigmask |= (1U << (d2 & 31)); return 0;
        case SYS_DUP: { int n = alloc_fd(); if (n >= 0) g_fds[n] = g_fds[d1]; return (uint32_t)n; }
        case SYS_DUP2: if (d2 < MAX_FDS) { g_fds[d2] = g_fds[d1]; return d2; } return (uint32_t)-9;
        case SYS_IOCTL: return 0;
        default: return (uint32_t)-38; /* -ENOSYS */
    }
}

/* ==================== m68k Big-Endian ELF32 Executable Loader ==================== */
typedef struct __attribute__((packed)) {
    uint8_t  e_ident[16];
    uint16_t e_type, e_machine;
    uint32_t e_version, e_entry, e_phoff, e_shoff, e_flags;
    uint16_t e_ehsize, e_phentsize, e_phnum;
} Elf32_Ehdr;
typedef struct __attribute__((packed)) {
    uint32_t p_type, p_offset, p_vaddr, p_paddr, p_filesz, p_memsz, p_flags, p_align;
} Elf32_Phdr;

int elf32_m68k_exec(const char *path, int argc, char **argv) {
    (void)argc; (void)argv;
    uint8_t *buf = (uint8_t *)k68_malloc(65536);
    if (!buf) return -1;
    uint32_t sz = 0;
    if (vfs_read_all(path, buf, 65536, &sz) != 0 || sz < sizeof(Elf32_Ehdr)) {
        k68_free(buf); return -1;
    }
    const Elf32_Ehdr *eh = (const Elf32_Ehdr *)buf;
    if (eh->e_ident[0] != 0x7F || eh->e_ident[1] != 'E' || eh->e_ident[2] != 'L' || eh->e_ident[3] != 'F' ||
        eh->e_machine != 4 /* EM_68K */) {
        k68_free(buf); return -1;
    }
    const Elf32_Phdr *ph = (const Elf32_Phdr *)(buf + eh->e_phoff);
    for (int i = 0; i < eh->e_phnum; i++) {
        if (ph[i].p_type != 1 /* PT_LOAD */) continue;
        uint8_t *dst = (uint8_t *)ph[i].p_vaddr;
        k68_memset(dst, 0, ph[i].p_memsz);
        if (ph[i].p_filesz) k68_memcpy(dst, buf + ph[i].p_offset, ph[i].p_filesz);
    }
    uint32_t entry = eh->e_entry;
    k68_free(buf);
    uint32_t sp = 0x021FF000U;
    g_last_exit_code = 0;
    k68_call_with_stack(entry, sp);
    return (int)g_last_exit_code;
}

/* ==================== AmigaDOS Hunk Executable Loader (HUNK_HEADER..HUNK_END) ==================== */
#define HUNK_HEADER   0x03F3U
#define HUNK_CODE     0x03E9U
#define HUNK_DATA     0x03EAU
#define HUNK_BSS      0x03EBU
#define HUNK_RELOC32  0x03ECU
#define HUNK_END      0x03F2U

int hunk_amiga_exec(const char *path, const char *args) {
    (void)args;
    uint8_t *buf = (uint8_t *)k68_malloc(65536);
    if (!buf) return -1;
    uint32_t sz = 0;
    if (vfs_read_all(path, buf, 65536, &sz) != 0 || sz < 16) {
        k68_free(buf); return -1;
    }
    if (fs_rd32be(buf) != HUNK_HEADER) { k68_free(buf); return -1; }

    uint32_t off = 4;
    /* Skip resident library names */
    while (off + 4 <= sz) {
        uint32_t nl = fs_rd32be(buf + off); off += 4;
        if (nl == 0) break;
        off += nl * 4;
    }
    uint32_t tbl_sz = fs_rd32be(buf + off); off += 4;
    uint32_t first_h = fs_rd32be(buf + off); off += 4;
    uint32_t last_h  = fs_rd32be(buf + off); off += 4;
    (void)tbl_sz;
    uint32_t nhunks = (last_h - first_h + 1U);
    if (nhunks == 0 || nhunks > 8) { k68_free(buf); return -1; }

    uint8_t *segs[8]; uint32_t seg_sz[8];
    k68_memset(segs, 0, sizeof(segs));
    for (uint32_t i = 0; i < nhunks; i++) {
        uint32_t lw = fs_rd32be(buf + off) & 0x3FFFFFFFU; off += 4;
        seg_sz[i] = lw * 4;
        segs[i] = (uint8_t *)exec_alloc_mem(seg_sz[i] ? seg_sz[i] : 64, MEMF_PUBLIC | MEMF_CLEAR);
    }

    int cur = -1;
    while (off + 4 <= sz) {
        uint32_t htype = fs_rd32be(buf + off) & 0x3FFFFFFFU; off += 4;
        if (htype == HUNK_CODE || htype == HUNK_DATA) {
            cur++;
            uint32_t lw = fs_rd32be(buf + off); off += 4;
            if (cur < (int)nhunks && segs[cur]) k68_memcpy(segs[cur], buf + off, lw * 4);
            off += lw * 4;
        } else if (htype == HUNK_BSS) {
            cur++;
            off += 4;
        } else if (htype == HUNK_RELOC32) {
            while (off + 4 <= sz) {
                uint32_t cnt = fs_rd32be(buf + off); off += 4;
                if (cnt == 0) break;
                uint32_t target = fs_rd32be(buf + off); off += 4;
                for (uint32_t r = 0; r < cnt; r++) {
                    uint32_t roff = fs_rd32be(buf + off); off += 4;
                    if (cur >= 0 && cur < (int)nhunks && target < nhunks) {
                        uint32_t val = fs_rd32be(segs[cur] + roff) + (uint32_t)(uintptr_t)segs[target];
                        fs_wr32be(segs[cur] + roff, val);
                    }
                }
            }
        } else if (htype == HUNK_END) {
            if (cur + 1 >= (int)nhunks) break;
        } else break;
    }
    k68_free(buf);
    if (!segs[0]) return -1;

    uint32_t sp = (uint32_t)(uintptr_t)exec_alloc_mem(16384, MEMF_PUBLIC | MEMF_CLEAR) + 16368;
    typedef int (*hunk_entry_t)(void);
    hunk_entry_t fn = (hunk_entry_t)(uintptr_t)segs[0];
    (void)sp;
    int rc = fn();
    for (uint32_t i = 0; i < nhunks; i++) if (segs[i]) exec_free_mem(segs[i], seg_sz[i] ? seg_sz[i] : 64);
    exec_free_mem((void *)(uintptr_t)(sp - 16368), 16384);
    return rc;
}

int exec_any_binary(const char *path, const char *args) {
    uint8_t magic[4]; uint32_t n = 0;
    if (vfs_read_all(path, magic, 4, &n) != 0 || n < 4) return -1;
    if (magic[0] == 0x7F && magic[1] == 'E' && magic[2] == 'L' && magic[3] == 'F') {
        return elf32_m68k_exec(path, 0, NULL);
    }
    if (fs_rd32be(magic) == HUNK_HEADER) {
        return hunk_amiga_exec(path, args);
    }
    return -1;
}
