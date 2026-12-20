#include "k68_kernel.h"
#include "k68_net.h"

/* Clean-room Multi-Process MC68060 User-Mode POSIX Runtime, Streaming ELF32 +
 * PT_INTERP (/lib/ld.so.1) + #! Loader, Complete Linux/m68k unistd_32.h Syscall
 * Layer (glibc 2.39 ABI), and AmigaDOS Hunk Executable Loader. */

extern int k68_enter_user_mode(trapframe_t *tf);

#define PAGE_SZ             4096U
#define PAGE_MASK           0xFFFFF000U
#define PAGE_ALIGN_UP(x)    (((x) + 4095U) & PAGE_MASK)
#define PAGE_ALIGN_DOWN(x)  ((x) & PAGE_MASK)

/* Linux/m68k errnos (negated) */
#define EPERM        1
#define ENOENT       2
#define ESRCH        3
#define EINTR        4
#define EIO          5
#define ENXIO        6
#define E2BIG        7
#define ENOEXEC      8
#define EBADF        9
#define ECHILD      10
#define EAGAIN      11
#define ENOMEM      12
#define EACCES      13
#define EFAULT      14
#define EEXIST      17
#define EXDEV       18
#define ENODEV      19
#define ENOTDIR     20
#define EISDIR      21
#define EINVAL      22
#define ENFILE      23
#define EMFILE      24
#define ENOTTY      25
#define ESPIPE      29
#define EROFS       30
#define EPIPE       32
#define ERANGE      34
#define ENOSYS      38
#define ENOTEMPTY   39
#define ENODATA     61
#define ETIMEDOUT  110

/* Linux/m68k open flags */
#define L_O_ACCMODE   0x00003U
#define L_O_RDONLY    0x00000U
#define L_O_WRONLY    0x00001U
#define L_O_RDWR      0x00002U
#define L_O_CREAT     0x00040U
#define L_O_EXCL      0x00080U
#define L_O_TRUNC     0x00200U
#define L_O_APPEND    0x00400U
#define L_O_NONBLOCK  0x00800U
#define L_O_DIRECTORY 0x04000U
#define L_O_NOFOLLOW  0x08000U
#define L_O_CLOEXEC   0x80000U
#define L_AT_FDCWD    (-100)
#define L_AT_SYMLINK_NOFOLLOW 0x100U
#define L_AT_REMOVEDIR        0x200U

/* mmap flags & prot */
#define L_PROT_READ   1U
#define L_PROT_WRITE  2U
#define L_PROT_EXEC   4U
#define L_MAP_FIXED   0x10U
#define L_MAP_ANON    0x20U

/* clone flags */
#define L_CLONE_VM      0x00000100U
#define L_CLONE_FILES   0x00000400U
#define L_CLONE_SIGHAND 0x00000800U
#define L_CLONE_VFORK   0x00004000U
#define L_CLONE_THREAD  0x00010000U
#define L_CLONE_SETTLS  0x00080000U
#define L_CLONE_PARENT_SETTID  0x00100000U
#define L_CLONE_CHILD_CLEARTID 0x00200000U
#define L_CLONE_CHILD_SETTID   0x01000000U

/* fcntl cmds */
#define L_F_DUPFD         0
#define L_F_GETFD         1
#define L_F_SETFD         2
#define L_F_GETFL         3
#define L_F_SETFL         4
#define L_F_DUPFD_CLOEXEC 1030

/* ioctl cmds (m68k verified) */
#define L_TCGETS     0x5401U
#define L_TCSETS     0x5402U
#define L_TCSETSW    0x5403U
#define L_TCSETSF    0x5404U
#define L_TIOCGPGRP  0x540FU
#define L_TIOCSPGRP  0x5410U
#define L_TIOCGWINSZ 0x5413U
#define L_FIONREAD   0x541BU
#define L_FIONBIO    0x5421U

/* ELF32 / auxv constants */
#define PT_LOAD    1U
#define PT_INTERP  3U
#define PT_PHDR    6U
#define ET_EXEC    2U
#define ET_DYN     3U
#define PF_W       2U

#define AT_NULL    0U
#define AT_PHDR    3U
#define AT_PHENT   4U
#define AT_PHNUM   5U
#define AT_PAGESZ  6U
#define AT_BASE    7U
#define AT_FLAGS   8U
#define AT_ENTRY   9U
#define AT_UID    11U
#define AT_EUID   12U
#define AT_GID    13U
#define AT_EGID   14U
#define AT_HWCAP  16U
#define AT_CLKTCK 17U
#define AT_SECURE 23U
#define AT_RANDOM 25U

#define K68_INTERP_BASE      0x70000000U
#define K68_PIE_BASE         0x20000000U
#define K68_MMAP_BASE        0x40000000U
#define K68_MMAP_LIMIT       0x6E000000U
#define K68_STACK_GROW_LIMIT 0xBF700000U /* 8 MiB below K68_USER_STACK_TOP */

/* Exact Linux/m68k unistd_32.h syscall numbers */
#define SYS_EXIT              1
#define SYS_FORK              2
#define SYS_READ              3
#define SYS_WRITE             4
#define SYS_OPEN              5
#define SYS_CLOSE             6
#define SYS_WAITPID           7
#define SYS_LINK              9
#define SYS_UNLINK           10
#define SYS_EXECVE           11
#define SYS_CHDIR            12
#define SYS_TIME             13
#define SYS_CHMOD            15
#define SYS_LSEEK            19
#define SYS_GETPID           20
#define SYS_GETUID           24
#define SYS_ACCESS           33
#define SYS_SYNC             36
#define SYS_KILL             37
#define SYS_RENAME           38
#define SYS_MKDIR            39
#define SYS_RMDIR            40
#define SYS_DUP              41
#define SYS_PIPE             42
#define SYS_TIMES            43
#define SYS_BRK              45
#define SYS_GETGID           47
#define SYS_GETEUID          49
#define SYS_GETEGID          50
#define SYS_IOCTL            54
#define SYS_FCNTL            55
#define SYS_SETPGID          57
#define SYS_UMASK            60
#define SYS_DUP2             63
#define SYS_GETPPID          64
#define SYS_GETPGRP          65
#define SYS_SETSID           66
#define SYS_SETRLIMIT        75
#define SYS_GETRUSAGE        77
#define SYS_GETTIMEOFDAY     78
#define SYS_SYMLINK          83
#define SYS_READLINK         85
#define SYS_MMAP             90
#define SYS_MUNMAP           91
#define SYS_TRUNCATE         92
#define SYS_FTRUNCATE        93
#define SYS_FCHMOD           94
#define SYS_STAT            106
#define SYS_LSTAT           107
#define SYS_FSTAT           108
#define SYS_WAIT4           114
#define SYS_SYSINFO         116
#define SYS_FSYNC           118
#define SYS_CLONE           120
#define SYS_UNAME           122
#define SYS_MPROTECT        125
#define SYS_GETPGID         132
#define SYS_FCHDIR          133
#define SYS_LLSEEK          140
#define SYS_GETDENTS        141
#define SYS_NEWSELECT       142
#define SYS_READV           145
#define SYS_WRITEV          146
#define SYS_FDATASYNC       148
#define SYS_SCHED_YIELD     158
#define SYS_NANOSLEEP       162
#define SYS_MREMAP          163
#define SYS_POLL            168
#define SYS_RT_SIGRETURN    173
#define SYS_RT_SIGACTION    174
#define SYS_RT_SIGPROCMASK  175
#define SYS_PREAD64         180
#define SYS_PWRITE64        181
#define SYS_GETCWD          183
#define SYS_SIGALTSTACK     186
#define SYS_VFORK           190
#define SYS_UGETRLIMIT      191
#define SYS_MMAP2           192
#define SYS_TRUNCATE64      193
#define SYS_FTRUNCATE64     194
#define SYS_STAT64          195
#define SYS_LSTAT64         196
#define SYS_FSTAT64         197
#define SYS_CHOWN32         198
#define SYS_GETUID32        199
#define SYS_GETGID32        200
#define SYS_GETEUID32       201
#define SYS_GETEGID32       202
#define SYS_GETGROUPS32     205
#define SYS_FCHOWN32        207
#define SYS_LCHOWN32        212
#define SYS_GETDENTS64      220
#define SYS_GETTID          221
#define SYS_TKILL           222
#define SYS_FUTEX           235
#define SYS_SENDFILE64      236
#define SYS_MADVISE         238
#define SYS_FCNTL64         239
#define SYS_EXIT_GROUP      247
#define SYS_SET_TID_ADDRESS 253
#define SYS_CLOCK_GETTIME   260
#define SYS_CLOCK_NANOSLEEP 262
#define SYS_STATFS64        263
#define SYS_FSTATFS64       264
#define SYS_TGKILL          265
#define SYS_OPENAT          288
#define SYS_MKDIRAT         289
#define SYS_FCHOWNAT        291
#define SYS_FSTATAT64       293
#define SYS_UNLINKAT        294
#define SYS_RENAMEAT        295
#define SYS_LINKAT          296
#define SYS_SYMLINKAT       297
#define SYS_READLINKAT      298
#define SYS_FCHMODAT        299
#define SYS_FACCESSAT       300
#define SYS_PSELECT6        301
#define SYS_PPOLL           302
#define SYS_SET_ROBUST_LIST 304
#define SYS_SCHED_GETAFF    312
#define SYS_UTIMENSAT       316
#define SYS_DUP3            326
#define SYS_PIPE2           327
#define SYS_GET_THREAD_AREA 333
#define SYS_SET_THREAD_AREA 334
#define SYS_ATOMIC_CMPXCHG  335
#define SYS_ATOMIC_BARRIER  336
#define SYS_PRLIMIT64       339
#define SYS_SOCKETCALL      102
#define SYS_RENAMEAT2       351
#define SYS_GETRANDOM       352
#define SYS_SOCKET          356
#define SYS_SOCKETPAIR      357
#define SYS_BIND            358
#define SYS_CONNECT         359
#define SYS_LISTEN          360
#define SYS_ACCEPT4         361
#define SYS_GETSOCKOPT      362
#define SYS_SETSOCKOPT      363
#define SYS_GETSOCKNAME     364
#define SYS_GETPEERNAME     365
#define SYS_SENDTO          366
#define SYS_SENDMSG         367
#define SYS_RECVFROM        368
#define SYS_RECVMSG         369
#define SYS_SHUTDOWN        370
#define SYS_COPY_FILE_RANGE 376
#define SYS_STATX           379
#define SYS_RSEQ            384
#define SYS_CLOCK_GETTIME64 403
#define SYS_CLOCK_NSLEEP64  407
#define SYS_UTIMENSAT64     412
#define SYS_PPOLL64         414
#define SYS_FUTEX64         422
#define SYS_FACCESSAT2      439

/* ==================== Kernel Process, File, Pipe, and VMA Tables ==================== */
#define MAX_PROCS     32
#define MAX_PROC_FDS  64
#define MAX_OFILES   128
#define MAX_PIPES     32
#define MAX_VMAS     128
#define PIPE_BUF_SZ 32768U

#define PROC_FREE       0
#define PROC_RUNNABLE   1
#define PROC_WAITING    2
#define PROC_ZOMBIE     3
#define PROC_WAIT_FUTEX 4

#define OF_NONE   0
#define OF_FILE   1
#define OF_DIR    2
#define OF_TTY    3
#define OF_PIPE_R 4
#define OF_PIPE_W 5
#define OF_DEV_NULL    6
#define OF_DEV_ZERO    7
#define OF_DEV_URANDOM 8
#define OF_PROC_MEM    9
#define OF_SOCKET      10

typedef struct {
    bool     used;
    uint8_t *buf;
    uint32_t rpos, wpos, count;
    int      readers, writers;
} pipe_t;

typedef struct {
    int      refcnt;
    uint8_t  kind;
    uint32_t flags;
    uint64_t pos;
    int      pipe_idx;
    int      sock_id;
    char     path[256];
    char    *vdata;      /* for /proc virtual files */
    uint32_t vlen;
} ofile_t;

typedef struct {
    uint32_t start;
    uint32_t end;
    uint8_t  prot;
    uint8_t  is_anon;
} vma_t;

typedef struct {
    int     refcnt;
    int16_t fds[MAX_PROC_FDS];
    uint8_t fd_cloexec[MAX_PROC_FDS];
} fd_table_t;

typedef struct {
    int         state;
    int         parent_idx;     /* -1 = AmigaDOS shell */
    uint32_t    pid, tgid, ppid, pgid, sid;
    bool        is_thread;
    uint32_t    exit_status;    /* POSIX wait status ((code & 0xFF) << 8) */
    int32_t     wait_pid;
    uint32_t    wait_status_uva;
    int         wait_pipe_idx;  /* >=0 waiting on pipe */
    int         wait_vfork_child; /* >=0 blocked in vfork until child exec/exit */
    uint32_t    futex_wait_urp;
    uint32_t    futex_wait_uva;
    uint32_t    futex_wait_mask;
    uint32_t    urp;
    bool        shares_vm;      /* true for CLONE_VM threads */
    bool        shares_fds;
    int         fd_tbl_idx;
    trapframe_t tf;
    uint8_t     fpu_state[108];
    uint32_t    brk_base, brk_cur;
    uint32_t    mmap_hint;
    uint32_t    tls_tp;
    uint32_t    clear_child_tid;
    uint32_t    robust_list;
    uint32_t    umask_val;
    char        cwd[256];
    char        exe_path[256];
    vma_t       vmas[MAX_VMAS];
    int         vma_count;
    uint8_t     sig_actions[64][20]; /* Linux/m68k kernel_sigaction blob */
    uint32_t    sig_mask[2];         /* [0]=sigs 1..32, [1]=sigs 33..64 */
    uint32_t    sig_pending[2];
} proc_t;

#define K68_SIGFRAME_MAGIC 0x53494752U
typedef struct {
    uint32_t    ret_pc;         /* +0   -> frame_uva + 16 */
    uint32_t    arg_sig;        /* +4 */
    uint32_t    arg_info;       /* +8   -> frame_uva + 116 */
    uint32_t    arg_ucontext;   /* +12  -> frame_uva + 36 */
    uint16_t    tramp[4];       /* +16: moveq #82,%d0; not.b %d0; trap #0; nop */
    uint32_t    magic;          /* +24: K68_SIGFRAME_MAGIC */
    uint32_t    saved_mask[2];  /* +28 */
    trapframe_t saved_tf;       /* +36 (80 bytes -> +116) */
    uint8_t     siginfo[64];    /* +116 */
} k68_sigframe_t;

static proc_t     g_procs[MAX_PROCS];
static fd_table_t g_fdtbls[MAX_PROCS];
static ofile_t    g_ofiles[MAX_OFILES];
static pipe_t     g_pipes[MAX_PIPES];
static int        g_cur_proc = -1;
static uint32_t   g_next_pid = 10;
static uint32_t   g_prng_state = 0x68060314U;
static volatile uint32_t g_timer_ticks = 0;
int g_last_user_rc = 0;

static uint32_t next_rand32(void) {
    uint32_t x = g_prng_state ^ pv_r32(KPV_RTC_BASE + 0x08);
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    if (!x) x = 0xA5A55A5AU;
    g_prng_state = x;
    return x;
}

void sched68_init(void) {
    k68_memset(g_procs, 0, sizeof(g_procs));
    k68_memset(g_fdtbls, 0, sizeof(g_fdtbls));
    k68_memset(g_ofiles, 0, sizeof(g_ofiles));
    k68_memset(g_pipes, 0, sizeof(g_pipes));
    for (int i = 0; i < MAX_PROCS; i++) g_procs[i].fd_tbl_idx = -1;
    g_cur_proc = -1;
    g_next_pid = 10;
    g_last_user_rc = 0;
}

void k68_timer_tick(void) {
    g_timer_ticks++;
    if (g_sysbase) g_sysbase->Elapsed = g_timer_ticks;
}

static int ofile_alloc(uint8_t kind) {
    for (int i = 0; i < MAX_OFILES; i++) {
        if (g_ofiles[i].refcnt == 0) {
            k68_memset(&g_ofiles[i], 0, sizeof(ofile_t));
            g_ofiles[i].refcnt = 1;
            g_ofiles[i].kind = kind;
            g_ofiles[i].pipe_idx = -1;
            g_ofiles[i].sock_id = -1;
            return i;
        }
    }
    return -1;
}

static void wake_pipe_waiters(int pidx) {
    if (pidx < 0 || pidx >= MAX_PIPES) return;
    for (int i = 0; i < MAX_PROCS; i++) {
        if (g_procs[i].state == PROC_WAITING && g_procs[i].wait_pipe_idx == pidx) {
            g_procs[i].wait_pipe_idx = -1;
            g_procs[i].state = PROC_RUNNABLE;
        }
    }
}

static void ofile_put(int idx) {
    if (idx < 0 || idx >= MAX_OFILES || g_ofiles[idx].refcnt <= 0) return;
    g_ofiles[idx].refcnt--;
    if (g_ofiles[idx].refcnt > 0) return;
    ofile_t *of = &g_ofiles[idx];
    if (of->kind == OF_SOCKET && of->sock_id >= 0) {
        bsd_close_socket(of->sock_id);
        of->sock_id = -1;
    }
    if (of->pipe_idx >= 0 && of->pipe_idx < MAX_PIPES) {
        pipe_t *pp = &g_pipes[of->pipe_idx];
        if (of->kind == OF_PIPE_R && pp->readers > 0) pp->readers--;
        if (of->kind == OF_PIPE_W && pp->writers > 0) pp->writers--;
        wake_pipe_waiters(of->pipe_idx);
        if (pp->readers == 0 && pp->writers == 0) {
            if (pp->buf) k68_free(pp->buf);
            k68_memset(pp, 0, sizeof(*pp));
        }
    }
    if (of->vdata) k68_free(of->vdata);
    k68_memset(of, 0, sizeof(*of));
}

static int fdtbl_alloc(void) {
    for (int i = 0; i < MAX_PROCS; i++) {
        if (g_fdtbls[i].refcnt == 0) {
            g_fdtbls[i].refcnt = 1;
            for (int j = 0; j < MAX_PROC_FDS; j++) {
                g_fdtbls[i].fds[j] = -1;
                g_fdtbls[i].fd_cloexec[j] = 0;
            }
            return i;
        }
    }
    return -1;
}

static int fdtbl_clone(int src_idx) {
    int dst = fdtbl_alloc();
    if (dst < 0) return -1;
    if (src_idx >= 0 && src_idx < MAX_PROCS) {
        for (int j = 0; j < MAX_PROC_FDS; j++) {
            int16_t ofi = g_fdtbls[src_idx].fds[j];
            g_fdtbls[dst].fds[j] = ofi;
            g_fdtbls[dst].fd_cloexec[j] = g_fdtbls[src_idx].fd_cloexec[j];
            if (ofi >= 0 && ofi < MAX_OFILES) g_ofiles[ofi].refcnt++;
        }
    }
    return dst;
}

static void fdtbl_put(int idx) {
    if (idx < 0 || idx >= MAX_PROCS || g_fdtbls[idx].refcnt <= 0) return;
    g_fdtbls[idx].refcnt--;
    if (g_fdtbls[idx].refcnt > 0) return;
    for (int j = 0; j < MAX_PROC_FDS; j++) {
        int16_t ofi = g_fdtbls[idx].fds[j];
        if (ofi >= 0) {
            g_fdtbls[idx].fds[j] = -1;
            g_fdtbls[idx].fd_cloexec[j] = 0;
            ofile_put(ofi);
        }
    }
}

static fd_table_t *proc_fdtbl(proc_t *p) {
    if (!p || p->fd_tbl_idx < 0 || p->fd_tbl_idx >= MAX_PROCS) return NULL;
    return &g_fdtbls[p->fd_tbl_idx];
}

static int proc_alloc_fd(proc_t *p, int min_fd) {
    fd_table_t *ft = proc_fdtbl(p);
    if (!ft) return -EMFILE;
    if (min_fd < 0) min_fd = 0;
    for (int i = min_fd; i < MAX_PROC_FDS; i++) {
        if (ft->fds[i] < 0) return i;
    }
    return -EMFILE;
}

static ofile_t *proc_get_of(proc_t *p, int fd) {
    fd_table_t *ft = proc_fdtbl(p);
    if (!ft || fd < 0 || fd >= MAX_PROC_FDS) return NULL;
    int idx = ft->fds[fd];
    if (idx < 0 || idx >= MAX_OFILES || g_ofiles[idx].refcnt <= 0) return NULL;
    return &g_ofiles[idx];
}

static void proc_close_fd(proc_t *p, int fd) {
    fd_table_t *ft = proc_fdtbl(p);
    if (!ft || fd < 0 || fd >= MAX_PROC_FDS) return;
    int idx = ft->fds[fd];
    if (idx >= 0) {
        ft->fds[fd] = -1;
        ft->fd_cloexec[fd] = 0;
        ofile_put(idx);
    }
}

static void sync_vm_siblings(proc_t *p) {
    if (!p || !p->urp) return;
    for (int i = 0; i < MAX_PROCS; i++) {
        proc_t *q = &g_procs[i];
        if (q == p || q->state == PROC_FREE || q->state == PROC_ZOMBIE) continue;
        if (q->urp != p->urp) continue;
        q->brk_cur = p->brk_cur;
        q->mmap_hint = p->mmap_hint;
        q->vma_count = p->vma_count;
        k68_memcpy(q->vmas, p->vmas, sizeof(p->vmas));
    }
}

static void vma_add(proc_t *p, uint32_t start, uint32_t end, uint8_t prot, uint8_t is_anon) {
    if (end <= start) return;
    for (int i = 0; i < p->vma_count; i++) {
        if (p->vmas[i].start == start && p->vmas[i].end == end) {
            p->vmas[i].prot = prot;
            p->vmas[i].is_anon = is_anon;
            sync_vm_siblings(p);
            return;
        }
    }
    if (p->vma_count < MAX_VMAS) {
        p->vmas[p->vma_count].start = start;
        p->vmas[p->vma_count].end = end;
        p->vmas[p->vma_count].prot = prot;
        p->vmas[p->vma_count].is_anon = is_anon;
        p->vma_count++;
        sync_vm_siblings(p);
    }
}

static vma_t *vma_find(proc_t *p, uint32_t va) {
    for (int i = 0; i < p->vma_count; i++) {
        if (va >= p->vmas[i].start && va < p->vmas[i].end) return &p->vmas[i];
    }
    return NULL;
}

static void vma_remove_range(proc_t *p, uint32_t start, uint32_t end) {
    int out = 0;
    for (int i = 0; i < p->vma_count; i++) {
        vma_t v = p->vmas[i];
        if (v.end <= start || v.start >= end) {
            p->vmas[out++] = v;
        } else if (v.start < start && v.end > end) {
            p->vmas[out++] = (vma_t){ v.start, start, v.prot, v.is_anon };
            if (out < MAX_VMAS) p->vmas[out++] = (vma_t){ end, v.end, v.prot, v.is_anon };
        } else if (v.start < start) {
            p->vmas[out++] = (vma_t){ v.start, start, v.prot, v.is_anon };
        } else if (v.end > end) {
            p->vmas[out++] = (vma_t){ end, v.end, v.prot, v.is_anon };
        }
    }
    p->vma_count = out;
    sync_vm_siblings(p);
}

static void vma_set_prot(proc_t *p, uint32_t start, uint32_t end, uint8_t prot) {
    if (end <= start) return;
    vma_t out_v[MAX_VMAS];
    int out = 0;
    for (int i = 0; i < p->vma_count && out < MAX_VMAS; i++) {
        vma_t v = p->vmas[i];
        if (v.end <= start || v.start >= end) {
            out_v[out++] = v;
        } else {
            if (v.start < start && out < MAX_VMAS) {
                out_v[out++] = (vma_t){ v.start, start, v.prot, v.is_anon };
            }
            uint32_t ov_s = (v.start > start) ? v.start : start;
            uint32_t ov_e = (v.end < end) ? v.end : end;
            if (ov_e > ov_s && out < MAX_VMAS) {
                out_v[out++] = (vma_t){ ov_s, ov_e, prot, v.is_anon };
            }
            if (v.end > end && out < MAX_VMAS) {
                out_v[out++] = (vma_t){ end, v.end, v.prot, v.is_anon };
            }
        }
    }
    p->vma_count = out;
    for (int i = 0; i < out; i++) p->vmas[i] = out_v[i];
    sync_vm_siblings(p);
}

static int proc_demand_page(proc_t *p, uint32_t va, bool write) {
    if (va < K68_POSIX_VA_BASE || va >= K68_POSIX_VA_END) return -1;
    uint32_t pg = PAGE_ALIGN_DOWN(va);
    if (mmu68_resolve_cow(p->urp, pg) == 0) return 0;
    uint32_t pa = 0;
    if (mmu68_translate_user(p->urp, pg, false, &pa) == 0) {
        return -1; /* mapped, just not COW / protection violation */
    }
    /* Stack auto-growth */
    if (pg >= K68_STACK_GROW_LIMIT && pg < K68_USER_STACK_TOP) {
        uint32_t nframe = mmu68_alloc_frame();
        if (!nframe) return -1;
        return mmu68_map_user_page(p->urp, pg, nframe, true);
    }
    /* Demand-zero anonymous VMA */
    vma_t *v = vma_find(p, va);
    if (v && v->is_anon && (!write || (v->prot & L_PROT_WRITE))) {
        uint32_t nframe = mmu68_alloc_frame();
        if (!nframe) return -1;
        return mmu68_map_user_page(p->urp, pg, nframe, (v->prot & L_PROT_WRITE) != 0);
    }
    return -1;
}

static int u_copy_from(proc_t *p, void *dst, uint32_t uva, size_t n) {
    if (!n) return 0;
    uint32_t cur = uva, end = uva + (uint32_t)n;
    if (end < cur) return -EFAULT;
    for (uint32_t pg = PAGE_ALIGN_DOWN(cur); pg < end; pg += PAGE_SZ) {
        uint32_t pa = 0;
        if (mmu68_translate_user(p->urp, pg, false, &pa) != 0) {
            if (proc_demand_page(p, pg, false) != 0) return -EFAULT;
        }
        if (pg >= 0xFFFFF000U) break;
    }
    return copy_from_user(p->urp, dst, uva, n);
}

static int u_copy_to(proc_t *p, uint32_t uva, const void *src, size_t n) {
    if (!n) return 0;
    uint32_t cur = uva, end = uva + (uint32_t)n;
    if (end < cur) return -EFAULT;
    for (uint32_t pg = PAGE_ALIGN_DOWN(cur); pg < end; pg += PAGE_SZ) {
        uint32_t pa = 0;
        if (mmu68_translate_user(p->urp, pg, true, &pa) != 0) {
            if (proc_demand_page(p, pg, true) != 0) return -EFAULT;
        }
        if (pg >= 0xFFFFF000U) break;
    }
    return copy_to_user(p->urp, uva, src, n);
}

static int u_copy_str(proc_t *p, char *dst, uint32_t uva, size_t max) {
    if (!uva) return -EFAULT;
    int rc = copy_str_from_user(p->urp, dst, uva, max);
    if (rc < 0 && proc_demand_page(p, uva, false) == 0) {
        rc = copy_str_from_user(p->urp, dst, uva, max);
    }
    return rc;
}

/* Resolve path relative to dirfd/cwd */
static void resolve_proc_path(proc_t *p, int dirfd, const char *in, char *out, size_t out_sz) {
    if (!in || !in[0]) { k68_strncpy(out, p->cwd, out_sz); return; }
    if (in[0] == '/' || k68_strchr(in, ':')) {
        vfs_translate_path(in, p->cwd, out, out_sz);
        return;
    }
    const char *base = p->cwd;
    if (dirfd != L_AT_FDCWD && dirfd >= 0) {
        ofile_t *of = proc_get_of(p, dirfd);
        if (of && of->kind == OF_DIR && of->path[0]) base = of->path;
    }
    char joined[512];
    if (k68_strcmp(base, "/") == 0) k68_snprintf(joined, sizeof(joined), "/%s", in);
    else k68_snprintf(joined, sizeof(joined), "%s/%s", base, in);
    vfs_translate_path(joined, "/", out, out_sz);
}

/* Exact m68k struct stat64 (0x5C bytes), struct stat (0x40 bytes), struct statx (0x100 bytes) */
static void wr_be16(uint8_t *p, uint16_t v) { fs_wr16be(p, v); }
static void wr_be32(uint8_t *p, uint32_t v) { fs_wr32be(p, v); }
static void wr_be64(uint8_t *p, uint64_t v) { fs_wr64be(p, v); }

static void fill_stat64(uint8_t *b, const fs_stat_t *st) {
    k68_memset(b, 0, 0x5C);
    uint64_t ino = st->ino ? (uint64_t)st->ino : 1ULL;
    uint32_t nlink = (st->mode & FS_MODE_IFDIR) ? 2U : 1U;
    uint32_t mt = st->mtime ? (uint32_t)st->mtime : pv_r32(KPV_RTC_BASE + 0x00);
    uint64_t blks = (st->size + 511ULL) / 512ULL;
    wr_be64(b + 0x00, 1ULL);      /* st_dev */
    wr_be32(b + 0x0A, (uint32_t)ino); /* __st_ino */
    wr_be32(b + 0x0E, st->mode);  /* st_mode */
    wr_be32(b + 0x12, nlink);     /* st_nlink */
    wr_be32(b + 0x16, st->uid);   /* st_uid */
    wr_be32(b + 0x1A, st->gid);   /* st_gid */
    wr_be64(b + 0x1E, 0ULL);      /* st_rdev */
    wr_be64(b + 0x28, st->size);  /* st_size */
    wr_be32(b + 0x30, 4096U);     /* st_blksize */
    wr_be64(b + 0x34, blks);      /* st_blocks */
    wr_be32(b + 0x3C, mt);        /* st_atime */
    wr_be32(b + 0x44, mt);        /* st_mtime */
    wr_be32(b + 0x4C, mt);        /* st_ctime */
    wr_be64(b + 0x54, ino);       /* st_ino */
}

static void fill_old_stat(uint8_t *b, const fs_stat_t *st) {
    k68_memset(b, 0, 0x40);
    uint32_t mt = st->mtime ? (uint32_t)st->mtime : pv_r32(KPV_RTC_BASE + 0x00);
    wr_be16(b + 0x00, 1);
    wr_be32(b + 0x04, st->ino ? st->ino : 1U);
    wr_be16(b + 0x08, (uint16_t)st->mode);
    wr_be16(b + 0x0A, (st->mode & FS_MODE_IFDIR) ? 2 : 1);
    wr_be16(b + 0x0C, (uint16_t)st->uid);
    wr_be16(b + 0x0E, (uint16_t)st->gid);
    wr_be32(b + 0x14, (uint32_t)st->size);
    wr_be32(b + 0x18, 4096U);
    wr_be32(b + 0x1C, (uint32_t)((st->size + 511ULL) / 512ULL));
    wr_be32(b + 0x20, mt);
    wr_be32(b + 0x28, mt);
    wr_be32(b + 0x30, mt);
}

static void fill_statx(uint8_t *b, const fs_stat_t *st) {
    k68_memset(b, 0, 0x100);
    uint64_t ino = st->ino ? (uint64_t)st->ino : 1ULL;
    uint64_t mt = st->mtime ? st->mtime : (uint64_t)pv_r32(KPV_RTC_BASE + 0x00);
    wr_be32(b + 0x00, 0x07FFU); /* STATX_BASIC_STATS */
    wr_be32(b + 0x04, 4096U);
    wr_be32(b + 0x10, (st->mode & FS_MODE_IFDIR) ? 2U : 1U);
    wr_be32(b + 0x14, st->uid);
    wr_be32(b + 0x18, st->gid);
    wr_be16(b + 0x1C, (uint16_t)st->mode);
    wr_be64(b + 0x20, ino);
    wr_be64(b + 0x28, st->size);
    wr_be64(b + 0x30, (st->size + 511ULL) / 512ULL);
    wr_be64(b + 0x40, mt); /* atime.tv_sec */
    wr_be64(b + 0x50, mt); /* btime.tv_sec */
    wr_be64(b + 0x60, mt); /* ctime.tv_sec */
    wr_be64(b + 0x70, mt); /* mtime.tv_sec */
    wr_be32(b + 0x88, 1);  /* dev_major */
    wr_be32(b + 0x8C, 1);  /* dev_minor */
}

static void fill_statfs64(uint8_t *b, const char *path) {
    k68_memset(b, 0, 0x54);
    uint64_t tot = 64ULL * 1024ULL * 1024ULL, fre = 32ULL * 1024ULL * 1024ULL;
    vfs_statfs(path, &tot, &fre);
    uint64_t blks = tot / 4096ULL, bfre = fre / 4096ULL;
    wr_be32(b + 0x00, 0x50465303U); /* PFS3 */
    wr_be32(b + 0x04, 4096U);
    wr_be64(b + 0x08, blks);
    wr_be64(b + 0x10, bfre);
    wr_be64(b + 0x18, bfre);
    wr_be64(b + 0x20, 16384ULL);
    wr_be64(b + 0x28, 12000ULL);
    wr_be32(b + 0x38, 107U); /* namelen */
    wr_be32(b + 0x3C, 4096U);
}

static int stat_virtual_or_vfs(proc_t *p, const char *px, bool nofollow, fs_stat_t *st) {
    if (k68_strcmp(px, "/dev/null") == 0 || k68_strcmp(px, "/dev/zero") == 0 ||
        k68_strcmp(px, "/dev/urandom") == 0 || k68_strcmp(px, "/dev/random") == 0 ||
        k68_strcmp(px, "/dev/tty") == 0 || k68_strcmp(px, "/dev/console") == 0) {
        k68_memset(st, 0, sizeof(*st));
        st->ino = 90001U;
        st->mode = 0020666U; /* S_IFCHR | 0666 */
        return 0;
    }
    if (k68_strcmp(px, "/dev") == 0 || k68_strcmp(px, "/proc") == 0 || k68_strcmp(px, "/proc/self") == 0) {
        k68_memset(st, 0, sizeof(*st));
        st->ino = 90002U;
        st->mode = FS_MODE_IFDIR | 0555U;
        return 0;
    }
    if (k68_strcmp(px, "/proc/self/exe") == 0) {
        if (nofollow) {
            k68_memset(st, 0, sizeof(*st));
            st->ino = 90003U;
            st->mode = FS_MODE_IFLNK | 0777U;
            st->size = k68_strlen(p->exe_path);
            return 0;
        }
        return vfs_stat(p->exe_path, st);
    }
    if (k68_strcmp(px, "/proc/cpuinfo") == 0 || k68_strcmp(px, "/proc/meminfo") == 0) {
        k68_memset(st, 0, sizeof(*st));
        st->ino = 90004U;
        st->mode = FS_MODE_IFREG | 0444U;
        st->size = 0;
        return 0;
    }
    return nofollow ? vfs_lstat(px, st) : vfs_stat(px, st);
}

static int fstat_ofile(proc_t *p, ofile_t *of, fs_stat_t *st) {
    k68_memset(st, 0, sizeof(*st));
    switch (of->kind) {
        case OF_TTY:
        case OF_DEV_NULL:
        case OF_DEV_ZERO:
        case OF_DEV_URANDOM:
            st->ino = 90010U + of->kind;
            st->mode = 0020666U;
            return 0;
        case OF_PIPE_R:
        case OF_PIPE_W:
            st->ino = 90020U + (uint32_t)(of->pipe_idx >= 0 ? of->pipe_idx : 0);
            st->mode = 0010600U; /* S_IFIFO */
            return 0;
        case OF_PROC_MEM:
            st->ino = 90030U;
            st->mode = FS_MODE_IFREG | 0444U;
            st->size = of->vlen;
            return 0;
        case OF_SOCKET:
            st->ino = 90040U + (uint32_t)(of->sock_id >= 0 ? of->sock_id : 0);
            st->mode = 0140666U; /* S_IFSOCK */
            return 0;
        default:
            (void)p;
            return vfs_stat(of->path, st);
    }
}

/* ==================== Context Switch Helper ==================== */
static void switch_to_proc(int next_idx) {
    if (next_idx < 0 || next_idx >= MAX_PROCS) return;
    if (g_cur_proc >= 0 && g_cur_proc < MAX_PROCS && g_procs[g_cur_proc].state != PROC_FREE &&
        g_cur_proc != next_idx) {
        k68_save_fpu(g_procs[g_cur_proc].fpu_state);
    }
    int prev = g_cur_proc;
    g_cur_proc = next_idx;
    mmu68_switch_urp(g_procs[next_idx].urp);
    if (prev != next_idx) {
        k68_restore_fpu(g_procs[next_idx].fpu_state);
    }
}

static int pick_runnable_other(int skip_idx) {
    for (int step = 1; step <= MAX_PROCS; step++) {
        int i = (skip_idx + step) % MAX_PROCS;
        if (i != skip_idx && g_procs[i].state == PROC_RUNNABLE) return i;
    }
    return -1;
}

static void wake_vfork_parent(proc_t *child) {
    int pi = child->parent_idx;
    if (pi >= 0 && pi < MAX_PROCS) {
        proc_t *par = &g_procs[pi];
        if (par->state == PROC_WAITING && par->wait_vfork_child == (int)(child - g_procs)) {
            par->wait_vfork_child = -1;
            par->state = PROC_RUNNABLE;
        }
    }
}

static uint32_t futex_wake_addr(uint32_t urp, uint32_t uva, uint32_t max_wake, uint32_t bitset) {
    if (!urp || !uva || max_wake == 0) return 0;
    uint32_t woken = 0;
    int start = (g_cur_proc >= 0 && g_cur_proc < MAX_PROCS) ? (g_cur_proc + 1) : 0;
    for (int step = 0; step < MAX_PROCS && woken < max_wake; step++) {
        int i = (start + step) % MAX_PROCS;
        proc_t *q = &g_procs[i];
        if (q->state == PROC_WAIT_FUTEX &&
            q->futex_wait_urp == urp &&
            q->futex_wait_uva == uva &&
            (q->futex_wait_mask & bitset) != 0) {
            q->futex_wait_urp = 0;
            q->futex_wait_uva = 0;
            q->futex_wait_mask = 0;
            q->state = PROC_RUNNABLE;
            q->tf.d[0] = 0;
            woken++;
        }
    }
    return woken;
}

static bool urp_shared_by_other(int self_idx, uint32_t urp) {
    if (!urp) return false;
    for (int j = 0; j < MAX_PROCS; j++) {
        if (j == self_idx) continue;
        if (g_procs[j].state != PROC_FREE && g_procs[j].state != PROC_ZOMBIE &&
            g_procs[j].urp == urp) {
            return true;
        }
    }
    return false;
}

static void proc_release_resources(proc_t *p) {
    int idx = (int)(p - g_procs);
    if (p->fd_tbl_idx >= 0) {
        fdtbl_put(p->fd_tbl_idx);
        p->fd_tbl_idx = -1;
    }
    if (p->urp && !urp_shared_by_other(idx, p->urp)) {
        mmu68_free_user_space(p->urp);
    }
    p->urp = 0;
}

static void proc_clear_tid_and_wake(proc_t *p) {
    if (p->clear_child_tid && p->urp) {
        uint32_t zero = 0;
        uint32_t tid_uva = p->clear_child_tid;
        uint32_t urp = p->urp;
        p->clear_child_tid = 0;
        if (u_copy_to(p, tid_uva, &zero, 4) == 0) {
            futex_wake_addr(urp, tid_uva, 1, 0xFFFFFFFFU);
        }
    }
}

static void teardown_tgid_siblings(int leader_idx, uint32_t tgid) {
    for (int j = 0; j < MAX_PROCS; j++) {
        if (j == leader_idx) continue;
        proc_t *s = &g_procs[j];
        if (s->state != PROC_FREE && s->state != PROC_ZOMBIE && s->tgid == tgid) {
            proc_clear_tid_and_wake(s);
            wake_vfork_parent(s);
            proc_release_resources(s);
            k68_memset(s, 0, sizeof(*s));
            s->fd_tbl_idx = -1;
        }
    }
}

static bool sig_is_default_ignore(int sig) {
    return (sig == 17 /* SIGCHLD */ || sig == 18 /* SIGCONT */ ||
            sig == 23 /* SIGURG */  || sig == 28 /* SIGWINCH */);
}

static void proc_set_sig_pending(proc_t *t, int sig) {
    if (sig >= 1 && sig <= 64) {
        t->sig_pending[(sig - 1) >> 5] |= (1U << ((sig - 1) & 31));
    }
}

static void proc_kill_other(int idx, int sig) {
    if (idx < 0 || idx >= MAX_PROCS) return;
    proc_t *t = &g_procs[idx];
    if (t->state == PROC_FREE || t->state == PROC_ZOMBIE) return;
    uint32_t tgid = t->tgid;
    int pi = t->parent_idx;
    teardown_tgid_siblings(idx, tgid);
    proc_clear_tid_and_wake(t);
    wake_vfork_parent(t);
    proc_release_resources(t);
    t->pid = tgid;
    t->is_thread = false;
    t->exit_status = (uint32_t)(sig & 0x7F);
    t->state = PROC_ZOMBIE;
    if (pi >= 0 && pi < MAX_PROCS) {
        proc_t *par = &g_procs[pi];
        if (par->state == PROC_WAITING && par->wait_pipe_idx < 0 && par->wait_vfork_child < 0) {
            bool match = (par->wait_pid == -1) || (par->wait_pid == 0) ||
                         (par->wait_pid > 0 && (uint32_t)par->wait_pid == tgid);
            if (match) {
                uint32_t st = t->exit_status;
                uint32_t wuva = par->wait_status_uva;
                k68_memset(t, 0, sizeof(*t));
                t->fd_tbl_idx = -1;
                par->wait_pid = 0;
                par->state = PROC_RUNNABLE;
                par->tf.d[0] = tgid;
                if (wuva) u_copy_to(par, wuva, &st, 4);
            }
        }
    }
}

/* Terminate current process/thread and choose next trapframe_t* (or NULL to return to shell) */
static trapframe_t *proc_do_exit(int idx, int exit_code, int sig, bool exit_group) {
    proc_t *p = &g_procs[idx];
    uint32_t tgid = p->tgid;
    int pi = p->parent_idx;
    bool was_thread = p->is_thread;

    proc_clear_tid_and_wake(p);
    wake_vfork_parent(p);

    /* Non-group thread exit via SYS_EXIT: do NOT zombie or return to AmigaDOS shell */
    if (!exit_group && sig == 0 && was_thread) {
        proc_release_resources(p);
        k68_memset(p, 0, sizeof(*p));
        p->fd_tbl_idx = -1;
        int nxt = pick_runnable_other(idx);
        if (nxt >= 0) {
            switch_to_proc(nxt);
            return &g_procs[nxt].tf;
        }
        g_cur_proc = -1;
        mmu68_switch_urp(0);
        return NULL;
    }

    teardown_tgid_siblings(idx, tgid);
    proc_release_resources(p);
    p->pid = tgid;
    p->is_thread = false;
    p->exit_status = sig ? (uint32_t)(sig & 0x7F) : (((uint32_t)exit_code & 0xFFU) << 8);
    p->state = PROC_ZOMBIE;

    if (pi < 0) {
        /* Returned to AmigaDOS shell */
        g_last_user_rc = sig ? (128 + sig) : (exit_code & 0xFF);
        k68_memset(p, 0, sizeof(*p));
        p->fd_tbl_idx = -1;
        g_cur_proc = -1;
        mmu68_switch_urp(0);
        return NULL;
    }

    proc_t *par = &g_procs[pi];
    if (par->state == PROC_WAITING && par->wait_pipe_idx < 0 && par->wait_vfork_child < 0) {
        bool match = (par->wait_pid == -1) || (par->wait_pid == 0) ||
                     (par->wait_pid > 0 && (uint32_t)par->wait_pid == p->pid);
        if (match) {
            uint32_t cpid = p->pid;
            uint32_t st = p->exit_status;
            uint32_t wuva = par->wait_status_uva;
            k68_memset(p, 0, sizeof(*p));
            p->fd_tbl_idx = -1;
            par->wait_pid = 0;
            par->state = PROC_RUNNABLE;
            par->tf.d[0] = cpid;
            switch_to_proc(pi);
            if (wuva) u_copy_to(par, wuva, &st, 4);
            return &par->tf;
        }
    }
    int nxt = pick_runnable_other(idx);
    if (nxt >= 0) {
        switch_to_proc(nxt);
        return &g_procs[nxt].tf;
    }
    /* Fallback: resume parent if waiting */
    if (par->state == PROC_WAITING) {
        par->state = PROC_RUNNABLE;
        switch_to_proc(pi);
        return &par->tf;
    }
    g_last_user_rc = exit_code & 0xFF;
    g_cur_proc = -1;
    mmu68_switch_urp(0);
    return NULL;
}

/* Deliver unmasked pending signals to process ci before returning to user mode */
static trapframe_t *deliver_pending_signals(int ci) {
    if (ci < 0 || ci >= MAX_PROCS) return NULL;
    proc_t *p = &g_procs[ci];
    if (p->state == PROC_FREE || p->state == PROC_ZOMBIE) return &p->tf;

    /* SIGKILL (9) and SIGSTOP (19) can never be masked */
    uint32_t eff_mask0 = p->sig_mask[0] & ~((1U << (9 - 1)) | (1U << (19 - 1)));
    uint32_t eff_mask1 = p->sig_mask[1];

    for (int sig = 1; sig <= 64; sig++) {
        int w = (sig - 1) >> 5;
        uint32_t bit = 1U << ((sig - 1) & 31);
        uint32_t emask = (w == 0) ? eff_mask0 : eff_mask1;
        if (!(p->sig_pending[w] & bit) || (emask & bit)) continue;

        p->sig_pending[w] &= ~bit;
        if (sig == 9 /* SIGKILL */) return proc_do_exit(ci, 0, 9, true);

        const uint8_t *act = p->sig_actions[sig];
        uint32_t handler  = fs_rd32be(act + 0);
        uint32_t sa_flags = fs_rd32be(act + 4);
        uint32_t mask0    = fs_rd32be(act + 12);
        uint32_t mask1    = fs_rd32be(act + 16);

        if (handler == 1U /* SIG_IGN */) continue;
        if (handler == 0U /* SIG_DFL */) {
            if (sig_is_default_ignore(sig)) continue;
            return proc_do_exit(ci, 0, sig, true);
        }

        /* User-space handler: push k68_sigframe_t with moveq #82,d0; not.b d0; trap #0 trampoline */
        uint32_t frame_uva = (p->tf.usp - (uint32_t)sizeof(k68_sigframe_t)) & ~3U;
        if (frame_uva < K68_POSIX_VA_BASE || frame_uva >= K68_USER_STACK_TOP) {
            return proc_do_exit(ci, 0, 11, true);
        }
        k68_sigframe_t sf;
        k68_memset(&sf, 0, sizeof(sf));
        sf.ret_pc       = frame_uva + 16U;
        sf.arg_sig      = (uint32_t)sig;
        sf.arg_info     = frame_uva + 116U;
        sf.arg_ucontext = frame_uva + 36U;
        sf.tramp[0]     = 0x7052U; /* moveq #82, %d0 */
        sf.tramp[1]     = 0x4600U; /* not.b %d0 -> 173 (SYS_RT_SIGRETURN) */
        sf.tramp[2]     = 0x4E40U; /* trap #0 */
        sf.tramp[3]     = 0x4E71U; /* nop */
        sf.magic        = K68_SIGFRAME_MAGIC;
        sf.saved_mask[0] = p->sig_mask[0];
        sf.saved_mask[1] = p->sig_mask[1];
        sf.saved_tf     = p->tf;
        fs_wr32be(sf.siginfo + 0, (uint32_t)sig);
        fs_wr32be(sf.siginfo + 12, p->tgid);

        if (u_copy_to(p, frame_uva, &sf, sizeof(sf)) != 0) {
            return proc_do_exit(ci, 0, 11, true);
        }

        p->sig_mask[0] |= mask0;
        p->sig_mask[1] |= mask1;
        if (!(sa_flags & 0x40000000U /* SA_NODEFER */)) {
            p->sig_mask[w] |= bit;
        }
        p->sig_mask[0] &= ~((1U << (9 - 1)) | (1U << (19 - 1)));
        if (sa_flags & 0x80000000U /* SA_RESETHAND */) {
            k68_memset(p->sig_actions[sig], 0, 20);
        }
        p->tf.usp = frame_uva;
        p->tf.pc  = handler;
        return &p->tf;
    }
    return &p->tf;
}

/* Preemptive Level 6 Timer IRQ handler for User Mode */
trapframe_t *posix_timer_preempt_trap(trapframe_t *tf) {
    k68_timer_tick();
    int ci = g_cur_proc;
    if (ci < 0 || ci >= MAX_PROCS || g_procs[ci].state == PROC_FREE) {
        g_last_user_rc = 1;
        return NULL;
    }
    g_procs[ci].tf = *tf;
    int other = pick_runnable_other(ci);
    if (other >= 0) {
        switch_to_proc(other);
        ci = other;
    }
    return deliver_pending_signals(ci);
}

/* ==================== Streaming ELF32 + PT_INTERP + #! Loader ==================== */
typedef struct __attribute__((packed)) {
    uint8_t  e_ident[16];
    uint16_t e_type, e_machine;
    uint32_t e_version, e_entry, e_phoff, e_shoff, e_flags;
    uint16_t e_ehsize, e_phentsize, e_phnum;
} Elf32_Ehdr;

typedef struct __attribute__((packed)) {
    uint32_t p_type, p_offset, p_vaddr, p_paddr, p_filesz, p_memsz, p_flags, p_align;
} Elf32_Phdr;

static int map_elf_segments(proc_t *p, const char *path, uint32_t urp, const Elf32_Ehdr *eh,
                            uint32_t load_bias, uint32_t *out_max_va, uint32_t *out_phdr_va,
                            char *interp_out, size_t interp_sz) {
    if (eh->e_phnum == 0 || eh->e_phnum > 32 || eh->e_phentsize < sizeof(Elf32_Phdr)) return -ENOEXEC;
    Elf32_Phdr phdrs[32];
    uint32_t ph_bytes = (uint32_t)eh->e_phnum * (uint32_t)eh->e_phentsize;
    if (eh->e_phentsize == sizeof(Elf32_Phdr)) {
        uint32_t rd = 0;
        if (vfs_read_at(path, eh->e_phoff, phdrs, ph_bytes, &rd) != 0 || rd < ph_bytes) return -ENOEXEC;
    } else {
        for (uint16_t i = 0; i < eh->e_phnum; i++) {
            uint32_t rd = 0;
            if (vfs_read_at(path, eh->e_phoff + (uint32_t)i * eh->e_phentsize,
                            &phdrs[i], sizeof(Elf32_Phdr), &rd) != 0 || rd < sizeof(Elf32_Phdr)) return -ENOEXEC;
        }
    }

    uint32_t max_va = 0;
    uint32_t phdr_va = 0;
    bool got_pt_phdr = false;
    uint8_t *io = (uint8_t *)k68_malloc(131072);
    if (!io) return -ENOMEM;

    for (uint16_t i = 0; i < eh->e_phnum; i++) {
        Elf32_Phdr *ph = &phdrs[i];
        if (ph->p_type == PT_INTERP && interp_out && interp_sz > 0) {
            uint32_t ilen = ph->p_filesz < (interp_sz - 1) ? ph->p_filesz : (uint32_t)(interp_sz - 1);
            uint32_t rd = 0;
            if (vfs_read_at(path, ph->p_offset, interp_out, ilen, &rd) == 0) {
                interp_out[rd] = '\0';
            }
            continue;
        }
        if (ph->p_type == PT_PHDR) {
            phdr_va = load_bias + ph->p_vaddr;
            got_pt_phdr = true;
            continue;
        }
        if (ph->p_type != PT_LOAD || ph->p_memsz == 0) continue;

        uint32_t seg_vaddr = load_bias + ph->p_vaddr;
        uint32_t seg_end   = seg_vaddr + ph->p_memsz;
        uint32_t pg_start  = PAGE_ALIGN_DOWN(seg_vaddr);
        uint32_t pg_end    = PAGE_ALIGN_UP(seg_end);
        if (pg_start < K68_POSIX_VA_BASE || pg_end > K68_POSIX_VA_END) {
            k68_free(io);
            return -ENOMEM;
        }
        if (!got_pt_phdr && ph->p_offset <= eh->e_phoff &&
            eh->e_phoff < ph->p_offset + ph->p_filesz) {
            phdr_va = seg_vaddr + (eh->e_phoff - ph->p_offset);
        }

        /* Allocate missing pages (safe across shared boundary pages between adjacent PT_LOADs) */
        for (uint32_t va = pg_start; va < pg_end; va += PAGE_SZ) {
            uint32_t pa = 0;
            if (mmu68_translate_user(urp, va, false, &pa) != 0) {
                pa = mmu68_alloc_frame();
                if (!pa) { k68_free(io); return -ENOMEM; }
                mmu68_map_user_page(urp, va, pa, true);
            } else {
                mmu68_protect_user_page(urp, va, true);
            }
        }

        /* Stream-read p_filesz bytes directly into mapped physical frames */
        uint32_t rem = ph->p_filesz;
        uint32_t foff = ph->p_offset;
        uint32_t dst_va = seg_vaddr;
        while (rem > 0) {
            uint32_t ch = rem < 131072U ? rem : 131072U;
            uint32_t rd = 0;
            if (vfs_read_at(path, foff, io, ch, &rd) != 0 || rd == 0) {
                k68_free(io);
                return -ENOEXEC;
            }
            if (copy_to_user(urp, dst_va, io, rd) != 0) {
                k68_free(io);
                return -EFAULT;
            }
            rem -= rd; foff += rd; dst_va += rd;
        }

        /* Protect segment pages according to PF_W */
        bool writable = (ph->p_flags & PF_W) != 0;
        for (uint32_t va = pg_start; va < pg_end; va += PAGE_SZ) {
            /* Keep page writable if another overlapping VMA already marked it writable */
            vma_t *old = vma_find(p, va);
            bool keep_w = writable || (old && (old->prot & L_PROT_WRITE));
            mmu68_protect_user_page(urp, va, keep_w);
        }
        vma_add(p, pg_start, pg_end, (uint8_t)(ph->p_flags & 7U), 0);
        if (pg_end > max_va) max_va = pg_end;
    }

    k68_free(io);
    if (out_max_va) *out_max_va = max_va;
    if (out_phdr_va) *out_phdr_va = phdr_va;
    return 0;
}

static int build_user_stack(proc_t *p, uint32_t urp, int argc, char **argv, int envc, char **envp,
                            uint32_t phdr_va, uint16_t phent, uint16_t phnum,
                            uint32_t interp_base, uint32_t main_entry, uint32_t *out_sp) {
    /* Pre-map initial 256 KiB stack at K68_USER_STACK_TOP */
    uint32_t st_lo = K68_USER_STACK_TOP - K68_USER_STACK_INIT;
    for (uint32_t va = st_lo; va < K68_USER_STACK_TOP; va += PAGE_SZ) {
        uint32_t pa = mmu68_alloc_frame();
        if (!pa) return -ENOMEM;
        mmu68_map_user_page(urp, va, pa, true);
    }
    vma_add(p, K68_STACK_GROW_LIMIT, K68_USER_STACK_TOP, L_PROT_READ | L_PROT_WRITE, 1);

    uint32_t sp = K68_USER_STACK_TOP;
    /* 16 random bytes for AT_RANDOM */
    uint8_t rnd[16];
    for (int i = 0; i < 4; i++) fs_wr32be(rnd + i * 4, next_rand32());
    sp -= 16;
    uint32_t at_random = sp;
    copy_to_user(urp, sp, rnd, 16);

    uint32_t env_uvas[32]; if (envc > 32) envc = 32;
    for (int i = envc - 1; i >= 0; i--) {
        uint32_t l = (uint32_t)k68_strlen(envp[i]) + 1U;
        sp -= l;
        copy_to_user(urp, sp, envp[i], l);
        env_uvas[i] = sp;
    }

    uint32_t arg_uvas[64]; if (argc > 64) argc = 64;
    for (int i = argc - 1; i >= 0; i--) {
        uint32_t l = (uint32_t)k68_strlen(argv[i]) + 1U;
        sp -= l;
        copy_to_user(urp, sp, argv[i], l);
        arg_uvas[i] = sp;
    }

    sp &= ~15U;

    uint32_t aux[32];
    int na = 0;
    aux[na++] = AT_PHDR;    aux[na++] = phdr_va;
    aux[na++] = AT_PHENT;   aux[na++] = phent;
    aux[na++] = AT_PHNUM;   aux[na++] = phnum;
    aux[na++] = AT_PAGESZ;  aux[na++] = PAGE_SZ;
    aux[na++] = AT_BASE;    aux[na++] = interp_base;
    aux[na++] = AT_FLAGS;   aux[na++] = 0;
    aux[na++] = AT_ENTRY;   aux[na++] = main_entry;
    aux[na++] = AT_UID;     aux[na++] = 0;
    aux[na++] = AT_EUID;    aux[na++] = 0;
    aux[na++] = AT_GID;     aux[na++] = 0;
    aux[na++] = AT_EGID;    aux[na++] = 0;
    aux[na++] = AT_HWCAP;   aux[na++] = 0;
    aux[na++] = AT_CLKTCK;  aux[na++] = 100;
    aux[na++] = AT_SECURE;  aux[na++] = 0;
    aux[na++] = AT_RANDOM;  aux[na++] = at_random;
    aux[na++] = AT_NULL;    aux[na++] = 0;

    uint32_t total_words = 1U + (uint32_t)argc + 1U + (uint32_t)envc + 1U + (uint32_t)na;
    sp -= total_words * 4U;
    sp &= ~15U;
    uint32_t base_sp = sp;

    uint32_t w = base_sp;
    uint32_t be;
    be = (uint32_t)argc; copy_to_user(urp, w, &be, 4); w += 4;
    for (int i = 0; i < argc; i++) { copy_to_user(urp, w, &arg_uvas[i], 4); w += 4; }
    be = 0; copy_to_user(urp, w, &be, 4); w += 4;
    for (int i = 0; i < envc; i++) { copy_to_user(urp, w, &env_uvas[i], 4); w += 4; }
    be = 0; copy_to_user(urp, w, &be, 4); w += 4;
    for (int i = 0; i < na; i++) { copy_to_user(urp, w, &aux[i], 4); w += 4; }

    *out_sp = base_sp;
    return 0;
}

static int load_elf_into_proc(proc_t *p, const char *posix_path, int argc, char **argv, int envc, char **envp, int depth) {
    if (depth > 4) return -ENOEXEC;
    uint8_t hdr[256];
    uint32_t rd = 0;
    if (vfs_read_at(posix_path, 0, hdr, sizeof(hdr), &rd) != 0 || rd < 4) return -ENOENT;

    /* Handle #! shebang scripts */
    if (hdr[0] == '#' && hdr[1] == '!') {
        uint32_t len = rd < 255 ? rd : 255;
        hdr[len] = '\0';
        char *s = (char *)(hdr + 2);
        while (*s == ' ' || *s == '\t') s++;
        char *interp = s;
        while (*s && *s != ' ' && *s != '\t' && *s != '\r' && *s != '\n') s++;
        char *opt = NULL;
        if (*s == ' ' || *s == '\t') {
            *s++ = '\0';
            while (*s == ' ' || *s == '\t') s++;
            if (*s && *s != '\r' && *s != '\n') {
                opt = s;
                while (*s && *s != '\r' && *s != '\n') s++;
            }
        }
        *s = '\0';
        if (!interp[0]) return -ENOEXEC;
        char *nargv[64];
        int na = 0;
        nargv[na++] = interp;
        if (opt && opt[0] && na < 62) nargv[na++] = opt;
        nargv[na++] = (char *)posix_path;
        for (int i = 1; i < argc && na < 63; i++) nargv[na++] = argv[i];
        char ipx[256];
        vfs_translate_path(interp, "/", ipx, sizeof(ipx));
        return load_elf_into_proc(p, ipx, na, nargv, envc, envp, depth + 1);
    }

    if (rd < sizeof(Elf32_Ehdr)) return -ENOEXEC;
    const Elf32_Ehdr *eh = (const Elf32_Ehdr *)hdr;
    if (eh->e_ident[0] != 0x7F || eh->e_ident[1] != 'E' || eh->e_ident[2] != 'L' || eh->e_ident[3] != 'F' ||
        eh->e_ident[4] != 1 /* ELFCLASS32 */ || eh->e_ident[5] != 2 /* ELFDATA2MSB */ ||
        eh->e_machine != 4 /* EM_68K */) {
        return -ENOEXEC;
    }

    uint32_t new_urp = mmu68_create_user_space();
    if (!new_urp) return -ENOMEM;

    uint32_t old_urp = p->urp;
    bool old_shared = p->shares_vm;
    vma_t saved_vmas[MAX_VMAS];
    int saved_vcnt = p->vma_count;
    k68_memcpy(saved_vmas, p->vmas, sizeof(saved_vmas));
    p->vma_count = 0;

    uint32_t load_bias = (eh->e_type == ET_DYN) ? K68_PIE_BASE : 0U;
    uint32_t max_va = 0, phdr_va = 0;
    char interp_path[160]; interp_path[0] = '\0';

    int rc = map_elf_segments(p, posix_path, new_urp, eh, load_bias, &max_va, &phdr_va, interp_path, sizeof(interp_path));
    if (rc != 0) {
        mmu68_free_user_space(new_urp);
        k68_memcpy(p->vmas, saved_vmas, sizeof(saved_vmas));
        p->vma_count = saved_vcnt;
        return rc;
    }

    uint32_t main_entry = load_bias + eh->e_entry;
    uint32_t start_pc = main_entry;
    uint32_t interp_base = 0;

    if (interp_path[0]) {
        char ipx[256];
        vfs_translate_path(interp_path, "/", ipx, sizeof(ipx));
        Elf32_Ehdr ieh;
        uint32_t ird = 0;
        if (vfs_read_at(ipx, 0, &ieh, sizeof(ieh), &ird) != 0 || ird < sizeof(ieh) ||
            ieh.e_ident[0] != 0x7F || ieh.e_ident[1] != 'E' || ieh.e_machine != 4) {
            kcon_printf("[ELF] Failed to load PT_INTERP: %s\n", ipx);
            mmu68_free_user_space(new_urp);
            k68_memcpy(p->vmas, saved_vmas, sizeof(saved_vmas));
            p->vma_count = saved_vcnt;
            return -ENOENT;
        }
        interp_base = K68_INTERP_BASE;
        rc = map_elf_segments(p, ipx, new_urp, &ieh, interp_base, NULL, NULL, NULL, 0);
        if (rc != 0) {
            mmu68_free_user_space(new_urp);
            k68_memcpy(p->vmas, saved_vmas, sizeof(saved_vmas));
            p->vma_count = saved_vcnt;
            return rc;
        }
        start_pc = interp_base + ieh.e_entry;
    }

    uint32_t user_sp = 0;
    rc = build_user_stack(p, new_urp, argc, argv, envc, envp, phdr_va, eh->e_phentsize, eh->e_phnum,
                          interp_base, main_entry, &user_sp);
    if (rc != 0) {
        mmu68_free_user_space(new_urp);
        k68_memcpy(p->vmas, saved_vmas, sizeof(saved_vmas));
        p->vma_count = saved_vcnt;
        return rc;
    }

    /* Commit new address space */
    p->urp = new_urp;
    p->shares_vm = false;
    if (max_va < K68_POSIX_VA_BASE) max_va = K68_POSIX_VA_BASE;
    p->brk_base = p->brk_cur = PAGE_ALIGN_UP(max_va);
    p->mmap_hint = K68_MMAP_BASE;
    p->tls_tp = 0;
    p->clear_child_tid = 0;
    k68_strncpy(p->exe_path, posix_path, sizeof(p->exe_path));
    k68_memset(&p->tf, 0, sizeof(p->tf));
    p->tf.usp = user_sp;
    p->tf.sr = 0x0000U; /* MC68060 User Mode! */
    p->tf.pc = start_pc;
    k68_memset(p->fpu_state, 0, sizeof(p->fpu_state));

    if (!old_shared && old_urp) mmu68_free_user_space(old_urp);
    return 0;
}

/* ==================== Core Syscall Helpers ==================== */
static int do_open_path(proc_t *p, int dirfd, const char *path, uint32_t flags, uint32_t mode) {
    (void)mode;
    fd_table_t *ft = proc_fdtbl(p);
    if (!ft) return -EMFILE;
    char px[512];
    resolve_proc_path(p, dirfd, path, px, sizeof(px));

    int fd = proc_alloc_fd(p, 0);
    if (fd < 0) return fd;

    if (k68_strcmp(px, "/dev/null") == 0)    { int o = ofile_alloc(OF_DEV_NULL); if (o < 0) return -ENFILE; g_ofiles[o].flags = flags; ft->fds[fd] = (int16_t)o; return fd; }
    if (k68_strcmp(px, "/dev/zero") == 0)    { int o = ofile_alloc(OF_DEV_ZERO); if (o < 0) return -ENFILE; g_ofiles[o].flags = flags; ft->fds[fd] = (int16_t)o; return fd; }
    if (k68_strcmp(px, "/dev/urandom") == 0 || k68_strcmp(px, "/dev/random") == 0) {
        int o = ofile_alloc(OF_DEV_URANDOM); if (o < 0) return -ENFILE; g_ofiles[o].flags = flags; ft->fds[fd] = (int16_t)o; return fd;
    }
    if (k68_strcmp(px, "/dev/tty") == 0 || k68_strcmp(px, "/dev/console") == 0) {
        int o = ofile_alloc(OF_TTY); if (o < 0) return -ENFILE; g_ofiles[o].flags = flags; ft->fds[fd] = (int16_t)o; return fd;
    }
    if (k68_strcmp(px, "/proc/cpuinfo") == 0 || k68_strcmp(px, "/proc/meminfo") == 0) {
        int o = ofile_alloc(OF_PROC_MEM); if (o < 0) return -ENFILE;
        char *txt = (char *)k68_zalloc(512);
        if (!txt) { ofile_put(o); return -ENOMEM; }
        if (k68_strcmp(px, "/proc/cpuinfo") == 0) {
            k68_snprintf(txt, 512, "CPU:\t\t68060\nMMU:\t\t68060\nFPU:\t\t68060\nClocking:\t100.0MHz\nBogoMips:\t200.00\nCalibration:\t1000000 loops\n");
        } else {
            uint32_t tot_kb = mmu68_total_frames() * 4U;
            uint32_t fre_kb = mmu68_free_frames() * 4U;
            k68_snprintf(txt, 512, "MemTotal:\t%u kB\nMemFree:\t%u kB\nMemAvailable:\t%u kB\n", tot_kb, fre_kb, fre_kb);
        }
        g_ofiles[o].vdata = txt;
        g_ofiles[o].vlen = (uint32_t)k68_strlen(txt);
        g_ofiles[o].flags = flags;
        ft->fds[fd] = (int16_t)o;
        return fd;
    }

    fs_stat_t st;
    int exists = (vfs_stat(px, &st) == 0);
    if (exists && (flags & L_O_CREAT) && (flags & L_O_EXCL)) return -EEXIST;
    if (!exists) {
        if (!(flags & L_O_CREAT)) return -ENOENT;
        if (vfs_write_all(px, "", 0) != 0) return -EIO;
        if (vfs_stat(px, &st) != 0) return -EIO;
        if (mode & 07777U) vfs_chmod(px, (mode & ~p->umask_val) & 07777U);
    }
    if ((flags & L_O_DIRECTORY) && !(st.mode & FS_MODE_IFDIR)) return -ENOTDIR;
    if ((flags & L_O_TRUNC) && !(st.mode & FS_MODE_IFDIR)) {
        vfs_truncate(px, 0);
    }

    int o = ofile_alloc((st.mode & FS_MODE_IFDIR) ? OF_DIR : OF_FILE);
    if (o < 0) return -ENFILE;
    g_ofiles[o].flags = flags;
    k68_strncpy(g_ofiles[o].path, px, sizeof(g_ofiles[o].path));
    ft->fds[fd] = (int16_t)o;
    ft->fd_cloexec[fd] = (flags & L_O_CLOEXEC) ? 1 : 0;
    return fd;
}

static int do_mmap_common(proc_t *p, uint32_t addr, uint32_t len, uint32_t prot, uint32_t flags, int fd, uint64_t off) {
    if (len == 0) return -EINVAL;
    uint32_t plen = PAGE_ALIGN_UP(len);
    uint32_t base;
    if (flags & L_MAP_FIXED) {
        if (addr & 0xFFFU) return -EINVAL;
        base = addr;
    } else {
        if (addr >= K68_POSIX_VA_BASE && addr + plen < K68_STACK_GROW_LIMIT) {
            base = PAGE_ALIGN_DOWN(addr);
        } else {
            if (p->mmap_hint + plen >= K68_MMAP_LIMIT) p->mmap_hint = K68_MMAP_BASE;
            base = p->mmap_hint;
            p->mmap_hint += plen;
        }
    }
    if (base < K68_POSIX_VA_BASE || base + plen > K68_POSIX_VA_END) return -ENOMEM;

    bool is_anon = (flags & L_MAP_ANON) != 0 || fd < 0;
    bool writable = (prot & L_PROT_WRITE) != 0;
    bool eager = (!is_anon) || (plen <= 1024U * 1024U);

    if (eager) {
        for (uint32_t va = base; va < base + plen; va += PAGE_SZ) {
            uint32_t pa = 0;
            if (mmu68_translate_user(p->urp, va, false, &pa) != 0) {
                pa = mmu68_alloc_frame();
                if (!pa) return -ENOMEM;
                mmu68_map_user_page(p->urp, va, pa, true);
            } else {
                mmu68_protect_user_page(p->urp, va, true);
                k68_memset(k68_phys_to_kva(pa), 0, PAGE_SZ);
            }
        }
    }

    if (!is_anon && fd >= 0) {
        ofile_t *of = proc_get_of(p, fd);
        if (!of) return -EBADF;
        if (of->kind == OF_FILE) {
            uint8_t *io = (uint8_t *)k68_malloc(32768);
            if (!io) return -ENOMEM;
            uint32_t done = 0;
            while (done < len) {
                uint32_t ch = (len - done) < 32768U ? (len - done) : 32768U;
                uint32_t rd = 0;
                if (vfs_read_at(of->path, off + done, io, ch, &rd) != 0 || rd == 0) break;
                copy_to_user(p->urp, base + done, io, rd);
                done += rd;
            }
            k68_free(io);
        }
    }

    if (eager && !writable) {
        for (uint32_t va = base; va < base + plen; va += PAGE_SZ) {
            mmu68_protect_user_page(p->urp, va, false);
        }
    }
    vma_add(p, base, base + plen, (uint8_t)(prot & 7U), is_anon ? 1 : 0);
    return (int)base;
}

static int do_getdents(proc_t *p, int fd, uint32_t buf_uva, uint32_t count, bool is64) {
    ofile_t *of = proc_get_of(p, fd);
    if (!of || of->kind != OF_DIR) return -ENOTDIR;
    const int MAX_DE = 512;
    fs_dirent_t *ents = (fs_dirent_t *)k68_zalloc((size_t)MAX_DE * sizeof(fs_dirent_t));
    if (!ents) return -ENOMEM;
    int real_n = vfs_readdir(of->path, ents, MAX_DE);
    if (real_n < 0) { k68_free(ents); return -ENOENT; }
    int total_n = real_n + 2; /* . and .. */
    uint32_t written = 0;
    while ((int)of->pos < total_n) {
        int idx = (int)of->pos;
        const char *name; uint64_t ino; uint8_t dtype;
        if (idx == 0) { name = "."; ino = 1; dtype = 4; }
        else if (idx == 1) { name = ".."; ino = 1; dtype = 4; }
        else {
            fs_dirent_t *e = &ents[idx - 2];
            name = e->name;
            ino = e->ino ? (uint64_t)e->ino : (uint64_t)(idx + 10);
            dtype = e->is_symlink ? 10 : (e->is_dir ? 4 : 8);
        }
        uint32_t nl = (uint32_t)k68_strlen(name);
        if (is64) {
            uint16_t rec = (uint16_t)((19U + nl + 1U + 3U) & ~3U);
            if (written + rec > count) break;
            uint8_t tmp[256]; if (rec > sizeof(tmp)) break;
            k68_memset(tmp, 0, rec);
            wr_be64(tmp + 0, ino);
            wr_be64(tmp + 8, (uint64_t)(idx + 1));
            wr_be16(tmp + 16, rec);
            tmp[18] = dtype;
            k68_memcpy(tmp + 19, name, nl);
            if (u_copy_to(p, buf_uva + written, tmp, rec) != 0) { k68_free(ents); return -EFAULT; }
            written += rec;
        } else {
            uint16_t rec = (uint16_t)((10U + nl + 2U + 3U) & ~3U);
            if (written + rec > count) break;
            uint8_t tmp[256]; if (rec > sizeof(tmp)) break;
            k68_memset(tmp, 0, rec);
            wr_be32(tmp + 0, (uint32_t)ino);
            wr_be32(tmp + 4, (uint32_t)(idx + 1));
            wr_be16(tmp + 8, rec);
            k68_memcpy(tmp + 10, name, nl);
            tmp[rec - 1] = dtype;
            if (u_copy_to(p, buf_uva + written, tmp, rec) != 0) { k68_free(ents); return -EFAULT; }
            written += rec;
        }
        of->pos++;
    }
    k68_free(ents);
    return (int)written;
}

static int do_fork_or_clone(int cur_idx, uint32_t flags, uint32_t new_usp, uint32_t ptid_uva, uint32_t tls_val, uint32_t ctid_uva) {
    int ci = -1;
    for (int i = 0; i < MAX_PROCS; i++) if (g_procs[i].state == PROC_FREE) { ci = i; break; }
    if (ci < 0) return -EAGAIN;

    proc_t *par = &g_procs[cur_idx];
    proc_t *ch = &g_procs[ci];
    k68_memset(ch, 0, sizeof(*ch));
    ch->fd_tbl_idx = -1;

    bool is_thread = (flags & L_CLONE_THREAD) != 0;
    bool share_vm  = (flags & L_CLONE_VM) != 0 && !(flags & L_CLONE_VFORK);
    bool share_fds = (flags & L_CLONE_FILES) != 0 || is_thread;
    ch->urp = share_vm ? par->urp : mmu68_clone_cow(par->urp);
    if (!ch->urp) return -ENOMEM;

    int nft = share_fds ? par->fd_tbl_idx : fdtbl_clone(par->fd_tbl_idx);
    if (nft < 0) {
        if (!share_vm) mmu68_free_user_space(ch->urp);
        return -EMFILE;
    }
    if (share_fds) g_fdtbls[nft].refcnt++;

    ch->shares_vm  = share_vm;
    ch->shares_fds = share_fds;
    ch->fd_tbl_idx = nft;
    ch->state      = PROC_RUNNABLE;
    ch->is_thread  = is_thread;
    ch->pid        = g_next_pid++;
    ch->tgid       = is_thread ? par->tgid : ch->pid;
    ch->ppid       = is_thread ? par->ppid : par->pid;
    ch->parent_idx = is_thread ? par->parent_idx : cur_idx;
    ch->pgid       = par->pgid;
    ch->sid        = par->sid;
    ch->wait_pipe_idx    = -1;
    ch->wait_vfork_child = -1;
    ch->tf = par->tf;
    k68_save_fpu(par->fpu_state);
    k68_memcpy(ch->fpu_state, par->fpu_state, sizeof(ch->fpu_state));
    ch->tf.d[0] = 0; /* child returns 0 */
    if (new_usp) ch->tf.usp = new_usp;
    ch->brk_base = par->brk_base;
    ch->brk_cur = par->brk_cur;
    ch->mmap_hint = par->mmap_hint;
    ch->tls_tp = (flags & L_CLONE_SETTLS) ? tls_val : par->tls_tp;
    ch->clear_child_tid = (flags & L_CLONE_CHILD_CLEARTID) ? ctid_uva : 0;
    ch->umask_val = par->umask_val;
    k68_strncpy(ch->cwd, par->cwd, sizeof(ch->cwd));
    k68_strncpy(ch->exe_path, par->exe_path, sizeof(ch->exe_path));
    ch->vma_count = par->vma_count;
    k68_memcpy(ch->vmas, par->vmas, sizeof(ch->vmas));
    k68_memcpy(ch->sig_actions, par->sig_actions, sizeof(ch->sig_actions));
    ch->sig_mask[0] = par->sig_mask[0];
    ch->sig_mask[1] = par->sig_mask[1];
    if (flags & L_CLONE_PARENT_SETTID && ptid_uva) u_copy_to(par, ptid_uva, &ch->pid, 4);
    if (flags & L_CLONE_CHILD_SETTID && ctid_uva) u_copy_to(ch, ctid_uva, &ch->pid, 4);
    return ci;
}

static int32_t do_read_ofile(proc_t *p, ofile_t *of, uint32_t buf_uva, uint32_t len, bool use_pos, uint64_t off, bool *would_block) {
    if (would_block) *would_block = false;
    if (!len) return 0;
    if (of->kind == OF_DEV_NULL) return 0;
    if (of->kind == OF_DEV_ZERO) {
        uint8_t z[256]; k68_memset(z, 0, sizeof(z));
        uint32_t done = 0;
        while (done < len) {
            uint32_t ch = (len - done) < 256U ? (len - done) : 256U;
            if (u_copy_to(p, buf_uva + done, z, ch) != 0) return -EFAULT;
            done += ch;
        }
        return (int32_t)done;
    }
    if (of->kind == OF_DEV_URANDOM) {
        uint8_t rb[256];
        uint32_t done = 0;
        while (done < len) {
            uint32_t ch = (len - done) < 256U ? (len - done) : 256U;
            for (uint32_t i = 0; i < ch; i += 4) {
                uint32_t v = next_rand32();
                uint32_t k = (ch - i) < 4U ? (ch - i) : 4U;
                k68_memcpy(rb + i, &v, k);
            }
            if (u_copy_to(p, buf_uva + done, rb, ch) != 0) return -EFAULT;
            done += ch;
        }
        return (int32_t)done;
    }
    if (of->kind == OF_TTY) {
        char line[512];
        uint32_t lim = len < 511U ? len : 511U;
        int n = kcon_readline(line, (int)lim);
        if (n < 0) return 0;
        if (n < (int)len) line[n++] = '\n';
        if (u_copy_to(p, buf_uva, line, (size_t)n) != 0) return -EFAULT;
        return n;
    }
    if (of->kind == OF_PIPE_R) {
        pipe_t *pp = &g_pipes[of->pipe_idx];
        if (pp->count == 0) {
            if (pp->writers == 0) return 0;
            if (of->flags & L_O_NONBLOCK) return -EAGAIN;
            if (would_block) *would_block = true;
            return -EAGAIN;
        }
        uint32_t n = len < pp->count ? len : pp->count;
        uint32_t done = 0;
        while (done < n) {
            uint32_t ch = PIPE_BUF_SZ - pp->rpos;
            if (ch > n - done) ch = n - done;
            if (u_copy_to(p, buf_uva + done, pp->buf + pp->rpos, ch) != 0) return -EFAULT;
            pp->rpos = (pp->rpos + ch) % PIPE_BUF_SZ;
            pp->count -= ch;
            done += ch;
        }
        wake_pipe_waiters(of->pipe_idx);
        return (int32_t)done;
    }
    if (of->kind == OF_PROC_MEM) {
        uint64_t pos = use_pos ? off : of->pos;
        if (pos >= of->vlen) return 0;
        uint32_t n = of->vlen - (uint32_t)pos;
        if (n > len) n = len;
        if (u_copy_to(p, buf_uva, of->vdata + pos, n) != 0) return -EFAULT;
        if (!use_pos) of->pos += n;
        return (int32_t)n;
    }
    if (of->kind == OF_SOCKET) {
        uint32_t lim = len < 4096U ? len : 4096U;
        uint8_t *io = (uint8_t *)k68_malloc(lim);
        if (!io) return -ENOMEM;
        int r = bsd_recv(of->sock_id, io, lim, (of->flags & L_O_NONBLOCK) ? K68_MSG_DONTWAIT : 0);
        if (r > 0 && u_copy_to(p, buf_uva, io, (size_t)r) != 0) { k68_free(io); return -EFAULT; }
        k68_free(io);
        return (r < 0) ? -bsd_errno() : r;
    }
    if (of->kind == OF_DIR) return -EISDIR;
    uint8_t *io = (uint8_t *)k68_malloc(len < 32768U ? len : 32768U);
    if (!io) return -ENOMEM;
    uint64_t pos = use_pos ? off : of->pos;
    uint32_t done = 0;
    while (done < len) {
        uint32_t ch = (len - done) < 32768U ? (len - done) : 32768U;
        uint32_t rd = 0;
        if (vfs_read_at(of->path, pos + done, io, ch, &rd) != 0) {
            k68_free(io);
            return done ? (int32_t)done : -EIO;
        }
        if (rd == 0) break;
        if (u_copy_to(p, buf_uva + done, io, rd) != 0) { k68_free(io); return -EFAULT; }
        done += rd;
        if (rd < ch) break;
    }
    k68_free(io);
    if (!use_pos) of->pos += done;
    return (int32_t)done;
}

static int32_t do_write_ofile(proc_t *p, ofile_t *of, uint32_t buf_uva, uint32_t len, bool use_pos, uint64_t off, bool *would_block) {
    if (would_block) *would_block = false;
    if (!len) return 0;
    if (of->kind == OF_DEV_NULL || of->kind == OF_DEV_ZERO || of->kind == OF_DEV_URANDOM) return (int32_t)len;
    if (of->kind == OF_TTY) {
        char io[256];
        uint32_t done = 0;
        while (done < len) {
            uint32_t ch = (len - done) < 256U ? (len - done) : 256U;
            if (u_copy_from(p, io, buf_uva + done, ch) != 0) return -EFAULT;
            for (uint32_t i = 0; i < ch; i++) kcon_putc(io[i]);
            done += ch;
        }
        return (int32_t)done;
    }
    if (of->kind == OF_PIPE_W) {
        pipe_t *pp = &g_pipes[of->pipe_idx];
        if (pp->readers == 0) return -EPIPE;
        uint32_t sp = PIPE_BUF_SZ - pp->count;
        if (sp == 0) {
            if (of->flags & L_O_NONBLOCK) return -EAGAIN;
            if (would_block) *would_block = true;
            return -EAGAIN;
        }
        uint32_t n = len < sp ? len : sp;
        uint32_t done = 0;
        while (done < n) {
            uint32_t ch = PIPE_BUF_SZ - pp->wpos;
            if (ch > n - done) ch = n - done;
            if (u_copy_from(p, pp->buf + pp->wpos, buf_uva + done, ch) != 0) return -EFAULT;
            pp->wpos = (pp->wpos + ch) % PIPE_BUF_SZ;
            pp->count += ch;
            done += ch;
        }
        wake_pipe_waiters(of->pipe_idx);
        return (int32_t)done;
    }
    if (of->kind == OF_SOCKET) {
        uint32_t lim = len < 4096U ? len : 4096U;
        uint8_t *io = (uint8_t *)k68_malloc(lim);
        if (!io) return -ENOMEM;
        if (u_copy_from(p, io, buf_uva, lim) != 0) { k68_free(io); return -EFAULT; }
        int s = bsd_send(of->sock_id, io, lim, 0);
        k68_free(io);
        return (s < 0) ? -bsd_errno() : s;
    }
    if (of->kind != OF_FILE) return -EBADF;
    uint64_t pos = use_pos ? off : of->pos;
    if (!use_pos && (of->flags & L_O_APPEND)) {
        fs_stat_t st;
        if (vfs_stat(of->path, &st) == 0) pos = st.size;
    }
    uint8_t *io = (uint8_t *)k68_malloc(len < 32768U ? len : 32768U);
    if (!io) return -ENOMEM;
    uint32_t done = 0;
    while (done < len) {
        uint32_t ch = (len - done) < 32768U ? (len - done) : 32768U;
        if (u_copy_from(p, io, buf_uva + done, ch) != 0) { k68_free(io); return -EFAULT; }
        uint32_t wr = 0;
        if (vfs_write_at(of->path, pos + done, io, ch, &wr) != 0) {
            k68_free(io);
            return done ? (int32_t)done : -EIO;
        }
        done += wr;
        if (wr < ch) break;
    }
    k68_free(io);
    if (!use_pos) of->pos = pos + done;
    return (int32_t)done;
}

/* ==================== Main TRAP #0 Syscall Dispatcher (User Mode) ==================== */
trapframe_t *posix_syscall_trap(trapframe_t *tf) {
    int ci = g_cur_proc;
    if (ci < 0 || ci >= MAX_PROCS || g_procs[ci].state == PROC_FREE) {
        g_last_user_rc = 1;
        return NULL;
    }
    proc_t *p = &g_procs[ci];
    p->tf = *tf;

    uint32_t nr = tf->d[0];
    uint32_t d1 = tf->d[1], d2 = tf->d[2], d3 = tf->d[3], d4 = tf->d[4], d5 = tf->d[5];
    uint32_t a0 = tf->a[0];
    int32_t  res = 0;

    switch (nr) {
        case SYS_EXIT:
            return proc_do_exit(ci, (int)d1, 0, false);
        case SYS_EXIT_GROUP:
            return proc_do_exit(ci, (int)d1, 0, true);

        case SYS_GETPID:  res = (int32_t)p->tgid; break;
        case SYS_GETTID:  res = (int32_t)p->pid; break;
        case SYS_GETPPID: res = (int32_t)p->ppid; break;
        case SYS_GETUID: case SYS_GETUID32:
        case SYS_GETEUID: case SYS_GETEUID32:
        case SYS_GETGID: case SYS_GETGID32:
        case SYS_GETEGID: case SYS_GETEGID32:
            res = 0; break;
        case SYS_GETGROUPS32:
            if (d1 > 0 && d2) { uint32_t g0 = 0; u_copy_to(p, d2, &g0, 4); }
            res = 1; break;
        case SYS_GETPGRP: res = (int32_t)p->pgid; break;
        case SYS_GETPGID: res = (int32_t)(d1 == 0 ? p->pgid : p->pgid); break;
        case SYS_SETPGID: if (d1 == 0 || d1 == p->pid) p->pgid = d2 ? d2 : p->pid; res = 0; break;
        case SYS_SETSID:  p->sid = p->pgid = p->pid; res = (int32_t)p->sid; break;
        case SYS_UMASK:   res = (int32_t)p->umask_val; p->umask_val = d1 & 0777U; break;
        case SYS_SET_TID_ADDRESS:
            p->clear_child_tid = d1;
            res = (int32_t)p->pid; break;
        case SYS_SET_ROBUST_LIST:
            p->robust_list = d1;
            res = 0; break;
        case SYS_RSEQ:
            res = -ENOSYS; break;
        case SYS_GET_THREAD_AREA:
            res = (int32_t)p->tls_tp; break;
        case SYS_SET_THREAD_AREA:
            p->tls_tp = d1; res = 0; break;
        case SYS_ATOMIC_CMPXCHG: {
            /* Linux/m68k ABI: d1=newval, d2=oldval, a0=mem */
            uint32_t cur = 0;
            if (u_copy_from(p, &cur, a0, 4) != 0) { res = -EFAULT; break; }
            if (cur == d2) {
                if (u_copy_to(p, a0, &d1, 4) != 0) { res = -EFAULT; break; }
            }
            res = (int32_t)cur;
            break;
        }
        case SYS_ATOMIC_BARRIER:
            res = 0; break;

        case SYS_UNAME: {
            char uts[390];
            k68_memset(uts, 0, sizeof(uts));
            /* glibc 2.39 checks uname().release >= 4.19 in _dl_discover_osversion */
            k68_strcpy(uts + 0,   "Linux");
            k68_strcpy(uts + 65,  "amiga060");
            k68_strcpy(uts + 130, "6.6.0-amiga060");
            k68_strcpy(uts + 195, "#1 AmigaOS68k Clean-Room MC68060 POSIX+Exec");
            k68_strcpy(uts + 260, "m68k");
            k68_strcpy(uts + 325, "(none)");
            res = u_copy_to(p, d1, uts, sizeof(uts));
            break;
        }

        case SYS_BRK: {
            if (d1 == 0 || d1 < p->brk_base) { res = (int32_t)p->brk_cur; break; }
            uint32_t nend = PAGE_ALIGN_UP(d1);
            uint32_t brk_lim = (p->brk_base < K68_MMAP_BASE) ? K68_MMAP_BASE : K68_STACK_GROW_LIMIT;
            if (nend >= brk_lim) { res = (int32_t)p->brk_cur; break; }
            uint32_t oend = PAGE_ALIGN_UP(p->brk_cur);
            if (nend > oend) {
                for (uint32_t va = oend; va < nend; va += PAGE_SZ) {
                    uint32_t pa = mmu68_alloc_frame();
                    if (!pa) { res = (int32_t)p->brk_cur; goto out_res; }
                    mmu68_map_user_page(p->urp, va, pa, true);
                }
                vma_add(p, oend, nend, L_PROT_READ | L_PROT_WRITE, 1);
            } else if (nend < oend) {
                for (uint32_t va = nend; va < oend; va += PAGE_SZ) {
                    mmu68_unmap_user_page(p->urp, va);
                }
                vma_remove_range(p, nend, oend);
            }
            p->brk_cur = d1;
            sync_vm_siblings(p);
            res = (int32_t)p->brk_cur;
            break;
        }

        case SYS_MMAP2:
            res = do_mmap_common(p, d1, d2, d3, d4, (int32_t)d5, (uint64_t)a0 * 4096ULL);
            break;

        case SYS_MMAP: {
            uint32_t args[6];
            if (u_copy_from(p, args, d1, sizeof(args)) != 0) { res = -EFAULT; break; }
            res = do_mmap_common(p, args[0], args[1], args[2], args[3], (int32_t)args[4], (uint64_t)args[5]);
            break;
        }

        case SYS_MUNMAP: {
            uint32_t s = PAGE_ALIGN_DOWN(d1), e = PAGE_ALIGN_UP(d1 + d2);
            if (s >= K68_POSIX_VA_BASE && e <= K68_POSIX_VA_END) {
                for (uint32_t va = s; va < e; va += PAGE_SZ) mmu68_unmap_user_page(p->urp, va);
                vma_remove_range(p, s, e);
            }
            res = 0; break;
        }

        case SYS_MPROTECT: {
            uint32_t s = PAGE_ALIGN_DOWN(d1), e = PAGE_ALIGN_UP(d1 + d2);
            uint8_t prot = (uint8_t)(d3 & 7U);
            bool w = (prot & L_PROT_WRITE) != 0;
            vma_set_prot(p, s, e, prot);
            for (uint32_t va = s; va < e; va += PAGE_SZ) {
                uint32_t pa = 0;
                if (mmu68_translate_user(p->urp, va, false, &pa) == 0) {
                    mmu68_protect_user_page(p->urp, va, w);
                }
            }
            res = 0; break;
        }

        case SYS_MREMAP: {
            uint32_t old_a = PAGE_ALIGN_DOWN(d1), old_sz = PAGE_ALIGN_UP(d2), new_sz = PAGE_ALIGN_UP(d3);
            if (new_sz <= old_sz) {
                for (uint32_t va = old_a + new_sz; va < old_a + old_sz; va += PAGE_SZ)
                    mmu68_unmap_user_page(p->urp, va);
                vma_remove_range(p, old_a + new_sz, old_a + old_sz);
                res = (int32_t)old_a;
                break;
            }
            int na = do_mmap_common(p, 0, new_sz, L_PROT_READ | L_PROT_WRITE, L_MAP_ANON, -1, 0);
            if (na < 0) { res = na; break; }
            for (uint32_t off = 0; off < old_sz; off += PAGE_SZ) {
                uint32_t spa = 0, dpa = 0;
                if (mmu68_translate_user(p->urp, old_a + off, false, &spa) == 0 &&
                    mmu68_translate_user(p->urp, (uint32_t)na + off, true, &dpa) == 0) {
                    k68_memcpy(k68_phys_to_kva(dpa), k68_phys_to_kva(spa), PAGE_SZ);
                }
                mmu68_unmap_user_page(p->urp, old_a + off);
            }
            vma_remove_range(p, old_a, old_a + old_sz);
            res = na;
            break;
        }

        case SYS_MADVISE: res = 0; break;

        case SYS_OPEN: {
            char path[256];
            if (u_copy_str(p, path, d1, sizeof(path)) < 0) { res = -EFAULT; break; }
            res = do_open_path(p, L_AT_FDCWD, path, d2, d3);
            break;
        }
        case SYS_OPENAT: {
            char path[256];
            if (u_copy_str(p, path, d2, sizeof(path)) < 0) { res = -EFAULT; break; }
            res = do_open_path(p, (int32_t)d1, path, d3, d4);
            break;
        }
        case SYS_CLOSE: {
            fd_table_t *ft = proc_fdtbl(p);
            if (!ft || d1 >= MAX_PROC_FDS || ft->fds[d1] < 0) res = -EBADF;
            else { proc_close_fd(p, (int)d1); res = 0; }
            break;
        }

        case SYS_READ:
        case SYS_PREAD64: {
            ofile_t *of = proc_get_of(p, (int)d1);
            if (!of) { res = -EBADF; break; }
            bool use_pos = (nr == SYS_PREAD64);
            uint64_t off = use_pos ? (((uint64_t)d4 << 32) | d5) : 0;
            bool wb = false;
            res = do_read_ofile(p, of, d2, d3, use_pos, off, &wb);
            if (wb) {
                int other = pick_runnable_other(ci);
                if (other >= 0) {
                    p->tf.pc -= 2; /* retry TRAP #0 */
                    p->wait_pipe_idx = of->pipe_idx;
                    p->state = PROC_WAITING;
                    switch_to_proc(other);
                    return &g_procs[other].tf;
                }
            }
            break;
        }

        case SYS_WRITE:
        case SYS_PWRITE64: {
            ofile_t *of = proc_get_of(p, (int)d1);
            if (!of) { res = -EBADF; break; }
            bool use_pos = (nr == SYS_PWRITE64);
            uint64_t off = use_pos ? (((uint64_t)d4 << 32) | d5) : 0;
            bool wb = false;
            res = do_write_ofile(p, of, d2, d3, use_pos, off, &wb);
            if (wb) {
                int other = pick_runnable_other(ci);
                if (other >= 0) {
                    p->tf.pc -= 2;
                    p->wait_pipe_idx = of->pipe_idx;
                    p->state = PROC_WAITING;
                    switch_to_proc(other);
                    return &g_procs[other].tf;
                }
            }
            break;
        }

        case SYS_READV:
        case SYS_WRITEV: {
            ofile_t *of = proc_get_of(p, (int)d1);
            if (!of) { res = -EBADF; break; }
            int32_t tot = 0;
            for (uint32_t i = 0; i < d3 && i < 64; i++) {
                uint32_t iov[2];
                if (u_copy_from(p, iov, d2 + i * 8U, 8) != 0) { tot = -EFAULT; break; }
                if (!iov[1]) continue;
                bool wb = false;
                int32_t r = (nr == SYS_READV) ? do_read_ofile(p, of, iov[0], iov[1], false, 0, &wb)
                                              : do_write_ofile(p, of, iov[0], iov[1], false, 0, &wb);
                if (r < 0) { if (tot == 0) tot = r; break; }
                tot += r;
                if ((uint32_t)r < iov[1]) break;
            }
            res = tot;
            break;
        }

        case SYS_LSEEK: {
            ofile_t *of = proc_get_of(p, (int)d1);
            if (!of) { res = -EBADF; break; }
            if (of->kind == OF_PIPE_R || of->kind == OF_PIPE_W || of->kind == OF_TTY) { res = -ESPIPE; break; }
            int64_t off = (int64_t)(int32_t)d2;
            int64_t np = (int64_t)of->pos;
            if (d3 == 0) np = off;
            else if (d3 == 1) np += off;
            else if (d3 == 2) {
                fs_stat_t st;
                if (fstat_ofile(p, of, &st) != 0) { res = -EIO; break; }
                np = (int64_t)st.size + off;
            }
            if (np < 0) { res = -EINVAL; break; }
            of->pos = (uint64_t)np;
            res = (int32_t)np;
            break;
        }

        case SYS_LLSEEK: {
            ofile_t *of = proc_get_of(p, (int)d1);
            if (!of) { res = -EBADF; break; }
            if (of->kind == OF_PIPE_R || of->kind == OF_PIPE_W || of->kind == OF_TTY) { res = -ESPIPE; break; }
            int64_t off = (int64_t)(((uint64_t)d2 << 32) | d3);
            int64_t np = (int64_t)of->pos;
            if (d5 == 0) np = off;
            else if (d5 == 1) np += off;
            else if (d5 == 2) {
                fs_stat_t st;
                if (fstat_ofile(p, of, &st) != 0) { res = -EIO; break; }
                np = (int64_t)st.size + off;
            }
            if (np < 0) { res = -EINVAL; break; }
            of->pos = (uint64_t)np;
            if (d4) u_copy_to(p, d4, &of->pos, 8);
            res = 0;
            break;
        }

        case SYS_DUP: {
            fd_table_t *ft = proc_fdtbl(p);
            ofile_t *of = proc_get_of(p, (int)d1);
            if (!ft || !of) { res = -EBADF; break; }
            int nf = proc_alloc_fd(p, 0);
            if (nf < 0) { res = nf; break; }
            ft->fds[nf] = ft->fds[d1];
            ft->fd_cloexec[nf] = 0;
            of->refcnt++;
            res = nf;
            break;
        }

        case SYS_DUP2:
        case SYS_DUP3: {
            fd_table_t *ft = proc_fdtbl(p);
            ofile_t *of = proc_get_of(p, (int)d1);
            if (!ft || !of || d2 >= MAX_PROC_FDS) { res = -EBADF; break; }
            if (d1 == d2) {
                if (nr == SYS_DUP3) { res = -EINVAL; break; }
                res = (int32_t)d2;
                break;
            }
            proc_close_fd(p, (int)d2);
            ft->fds[d2] = ft->fds[d1];
            ft->fd_cloexec[d2] = (nr == SYS_DUP3 && (d3 & L_O_CLOEXEC)) ? 1 : 0;
            of->refcnt++;
            res = (int32_t)d2;
            break;
        }

        case SYS_PIPE:
        case SYS_PIPE2: {
            fd_table_t *ft = proc_fdtbl(p);
            if (!ft) { res = -EMFILE; break; }
            int pidx = -1;
            for (int i = 0; i < MAX_PIPES; i++) if (!g_pipes[i].used) { pidx = i; break; }
            if (pidx < 0) { res = -ENFILE; break; }
            uint8_t *pbuf = (uint8_t *)k68_zalloc(PIPE_BUF_SZ);
            if (!pbuf) { res = -ENOMEM; break; }
            int rfd = proc_alloc_fd(p, 0);
            if (rfd < 0) { k68_free(pbuf); res = rfd; break; }
            ft->fds[rfd] = 999; /* reserve slot temporarily */
            int wfd = proc_alloc_fd(p, 0);
            if (wfd < 0) { ft->fds[rfd] = -1; k68_free(pbuf); res = wfd; break; }
            int ro = ofile_alloc(OF_PIPE_R), wo = ofile_alloc(OF_PIPE_W);
            if (ro < 0 || wo < 0) {
                ft->fds[rfd] = ft->fds[wfd] = -1;
                if (ro >= 0) ofile_put(ro);
                if (wo >= 0) ofile_put(wo);
                k68_free(pbuf); res = -ENFILE; break;
            }
            g_pipes[pidx].used = true;
            g_pipes[pidx].buf = pbuf;
            g_pipes[pidx].rpos = g_pipes[pidx].wpos = g_pipes[pidx].count = 0;
            g_pipes[pidx].readers = g_pipes[pidx].writers = 1;
            g_ofiles[ro].pipe_idx = g_ofiles[wo].pipe_idx = pidx;
            uint32_t pf = (nr == SYS_PIPE2) ? d2 : 0;
            g_ofiles[ro].flags = pf & L_O_NONBLOCK;
            g_ofiles[wo].flags = pf & L_O_NONBLOCK;
            ft->fds[rfd] = (int16_t)ro;
            ft->fds[wfd] = (int16_t)wo;
            ft->fd_cloexec[rfd] = ft->fd_cloexec[wfd] = (pf & L_O_CLOEXEC) ? 1 : 0;
            int pair[2] = { rfd, wfd };
            res = u_copy_to(p, d1, pair, sizeof(pair));
            break;
        }

        case SYS_FCNTL:
        case SYS_FCNTL64: {
            fd_table_t *ft = proc_fdtbl(p);
            ofile_t *of = proc_get_of(p, (int)d1);
            if (!ft || !of) { res = -EBADF; break; }
            switch (d2) {
                case L_F_DUPFD:
                case L_F_DUPFD_CLOEXEC: {
                    int nf = proc_alloc_fd(p, (int)d3);
                    if (nf < 0) { res = nf; break; }
                    ft->fds[nf] = ft->fds[d1];
                    ft->fd_cloexec[nf] = (d2 == L_F_DUPFD_CLOEXEC) ? 1 : 0;
                    of->refcnt++;
                    res = nf;
                    break;
                }
                case L_F_GETFD: res = ft->fd_cloexec[d1] ? 1 : 0; break;
                case L_F_SETFD: ft->fd_cloexec[d1] = (d3 & 1U) ? 1 : 0; res = 0; break;
                case L_F_GETFL: res = (int32_t)of->flags; break;
                case L_F_SETFL:
                    of->flags = (of->flags & L_O_ACCMODE) | (d3 & ~L_O_ACCMODE);
                    if (of->kind == OF_SOCKET) bsd_set_nonblock(of->sock_id, (of->flags & L_O_NONBLOCK) != 0);
                    res = 0;
                    break;
                default: res = 0; break;
            }
            break;
        }

        case SYS_IOCTL: {
            ofile_t *of = proc_get_of(p, (int)d1);
            if (!of) { res = -EBADF; break; }
            if (d2 == L_FIONREAD && of->kind == OF_PIPE_R) {
                uint32_t cnt = g_pipes[of->pipe_idx].count;
                res = u_copy_to(p, d3, &cnt, 4);
                break;
            }
            if (of->kind == OF_SOCKET && (d2 == L_FIONREAD || d2 == L_FIONBIO)) {
                uint32_t v = 0;
                if (d2 == L_FIONBIO && u_copy_from(p, &v, d3, 4) != 0) { res = -EFAULT; break; }
                int rc = bsd_ioctl_socket(of->sock_id, d2, &v);
                if (d2 == L_FIONREAD && rc == 0) res = u_copy_to(p, d3, &v, 4);
                else res = rc;
                break;
            }
            if (of->kind != OF_TTY) { res = -ENOTTY; break; }
            if (d2 == L_TCGETS) {
                uint8_t tio[36]; k68_memset(tio, 0, sizeof(tio));
                wr_be32(tio + 0,  0x0500U); /* ICRNL|IXON */
                wr_be32(tio + 4,  0x0005U); /* OPOST|ONLCR */
                wr_be32(tio + 8,  0x00BFU); /* B38400|CS8|CREAD */
                wr_be32(tio + 12, 0x8A3BU); /* ISIG|ICANON|ECHO... */
                res = u_copy_to(p, d3, tio, sizeof(tio));
            } else if (d2 == L_TIOCGWINSZ) {
                uint16_t ws[4] = { 25, 80, 640, 400 };
                res = u_copy_to(p, d3, ws, sizeof(ws));
            } else if (d2 == L_TIOCGPGRP) {
                res = u_copy_to(p, d3, &p->pgid, 4);
            } else {
                res = 0;
            }
            break;
        }

        case SYS_GETDENTS:
            res = do_getdents(p, (int)d1, d2, d3, false);
            break;
        case SYS_GETDENTS64:
            res = do_getdents(p, (int)d1, d2, d3, true);
            break;

        case SYS_STAT: case SYS_LSTAT: {
            char path[256], px[512];
            if (u_copy_str(p, path, d1, sizeof(path)) < 0) { res = -EFAULT; break; }
            resolve_proc_path(p, L_AT_FDCWD, path, px, sizeof(px));
            fs_stat_t st;
            if (stat_virtual_or_vfs(p, px, nr == SYS_LSTAT, &st) != 0) { res = -ENOENT; break; }
            uint8_t b[0x40]; fill_old_stat(b, &st);
            res = u_copy_to(p, d2, b, sizeof(b));
            break;
        }
        case SYS_FSTAT: {
            ofile_t *of = proc_get_of(p, (int)d1);
            if (!of) { res = -EBADF; break; }
            fs_stat_t st;
            if (fstat_ofile(p, of, &st) != 0) { res = -ENOENT; break; }
            uint8_t b[0x40]; fill_old_stat(b, &st);
            res = u_copy_to(p, d2, b, sizeof(b));
            break;
        }
        case SYS_STAT64: case SYS_LSTAT64: {
            char path[256], px[512];
            if (u_copy_str(p, path, d1, sizeof(path)) < 0) { res = -EFAULT; break; }
            resolve_proc_path(p, L_AT_FDCWD, path, px, sizeof(px));
            fs_stat_t st;
            if (stat_virtual_or_vfs(p, px, nr == SYS_LSTAT64, &st) != 0) { res = -ENOENT; break; }
            uint8_t b[0x5C]; fill_stat64(b, &st);
            res = u_copy_to(p, d2, b, sizeof(b));
            break;
        }
        case SYS_FSTAT64: {
            ofile_t *of = proc_get_of(p, (int)d1);
            if (!of) { res = -EBADF; break; }
            fs_stat_t st;
            if (fstat_ofile(p, of, &st) != 0) { res = -ENOENT; break; }
            uint8_t b[0x5C]; fill_stat64(b, &st);
            res = u_copy_to(p, d2, b, sizeof(b));
            break;
        }
        case SYS_FSTATAT64: {
            char path[256], px[512];
            if (u_copy_str(p, path, d2, sizeof(path)) < 0) { res = -EFAULT; break; }
            fs_stat_t st;
            if ((d4 & 0x1000U) && !path[0]) { /* AT_EMPTY_PATH */
                ofile_t *of = proc_get_of(p, (int)d1);
                if (!of || fstat_ofile(p, of, &st) != 0) { res = -EBADF; break; }
            } else {
                resolve_proc_path(p, (int32_t)d1, path, px, sizeof(px));
                if (stat_virtual_or_vfs(p, px, (d4 & L_AT_SYMLINK_NOFOLLOW) != 0, &st) != 0) { res = -ENOENT; break; }
            }
            uint8_t b[0x5C]; fill_stat64(b, &st);
            res = u_copy_to(p, d3, b, sizeof(b));
            break;
        }
        case SYS_STATX: {
            char path[256], px[512];
            if (u_copy_str(p, path, d2, sizeof(path)) < 0) { res = -EFAULT; break; }
            fs_stat_t st;
            if ((d3 & 0x1000U) && !path[0]) {
                ofile_t *of = proc_get_of(p, (int)d1);
                if (!of || fstat_ofile(p, of, &st) != 0) { res = -EBADF; break; }
            } else {
                resolve_proc_path(p, (int32_t)d1, path, px, sizeof(px));
                if (stat_virtual_or_vfs(p, px, (d3 & L_AT_SYMLINK_NOFOLLOW) != 0, &st) != 0) { res = -ENOENT; break; }
            }
            uint8_t b[0x100]; fill_statx(b, &st);
            res = u_copy_to(p, d5, b, sizeof(b));
            break;
        }

        case SYS_STATFS64: {
            char path[256], px[512];
            if (u_copy_str(p, path, d1, sizeof(path)) < 0) { res = -EFAULT; break; }
            resolve_proc_path(p, L_AT_FDCWD, path, px, sizeof(px));
            uint8_t b[0x54]; fill_statfs64(b, px);
            res = u_copy_to(p, d3, b, d2 < sizeof(b) ? d2 : sizeof(b));
            break;
        }
        case SYS_FSTATFS64: {
            ofile_t *of = proc_get_of(p, (int)d1);
            if (!of) { res = -EBADF; break; }
            uint8_t b[0x54]; fill_statfs64(b, of->path[0] ? of->path : "/");
            res = u_copy_to(p, d3, b, d2 < sizeof(b) ? d2 : sizeof(b));
            break;
        }

        case SYS_ACCESS:
        case SYS_FACCESSAT:
        case SYS_FACCESSAT2: {
            char path[256], px[512];
            uint32_t puva = (nr == SYS_ACCESS) ? d1 : d2;
            int dfd = (nr == SYS_ACCESS) ? L_AT_FDCWD : (int32_t)d1;
            if (u_copy_str(p, path, puva, sizeof(path)) < 0) { res = -EFAULT; break; }
            resolve_proc_path(p, dfd, path, px, sizeof(px));
            fs_stat_t st;
            res = (stat_virtual_or_vfs(p, px, false, &st) == 0) ? 0 : -ENOENT;
            break;
        }

        case SYS_CHDIR: {
            char path[256], px[512];
            if (u_copy_str(p, path, d1, sizeof(path)) < 0) { res = -EFAULT; break; }
            resolve_proc_path(p, L_AT_FDCWD, path, px, sizeof(px));
            fs_stat_t st;
            if (vfs_stat(px, &st) != 0) { res = -ENOENT; break; }
            if (!(st.mode & FS_MODE_IFDIR)) { res = -ENOTDIR; break; }
            k68_strncpy(p->cwd, px, sizeof(p->cwd));
            res = 0; break;
        }
        case SYS_FCHDIR: {
            ofile_t *of = proc_get_of(p, (int)d1);
            if (!of || of->kind != OF_DIR) { res = -ENOTDIR; break; }
            k68_strncpy(p->cwd, of->path, sizeof(p->cwd));
            res = 0; break;
        }
        case SYS_GETCWD: {
            size_t cl = k68_strlen(p->cwd) + 1U;
            if (d2 < cl) { res = -ERANGE; break; }
            if (u_copy_to(p, d1, p->cwd, cl) != 0) { res = -EFAULT; break; }
            res = (int32_t)cl;
            break;
        }

        case SYS_MKDIR:
        case SYS_MKDIRAT: {
            char path[256], px[512];
            int dfd = (nr == SYS_MKDIR) ? L_AT_FDCWD : (int32_t)d1;
            uint32_t puva = (nr == SYS_MKDIR) ? d1 : d2;
            uint32_t mode = (nr == SYS_MKDIR) ? d2 : d3;
            if (u_copy_str(p, path, puva, sizeof(path)) < 0) { res = -EFAULT; break; }
            resolve_proc_path(p, dfd, path, px, sizeof(px));
            if (vfs_mkdir(px) != 0) { res = -EEXIST; break; }
            if (mode & 07777U) vfs_chmod(px, (mode & ~p->umask_val) & 07777U);
            res = 0; break;
        }

        case SYS_UNLINK:
        case SYS_RMDIR:
        case SYS_UNLINKAT: {
            char path[256], px[512];
            int dfd = (nr == SYS_UNLINKAT) ? (int32_t)d1 : L_AT_FDCWD;
            uint32_t puva = (nr == SYS_UNLINKAT) ? d2 : d1;
            bool is_dir = (nr == SYS_RMDIR) || (nr == SYS_UNLINKAT && (d3 & L_AT_REMOVEDIR));
            if (u_copy_str(p, path, puva, sizeof(path)) < 0) { res = -EFAULT; break; }
            resolve_proc_path(p, dfd, path, px, sizeof(px));
            res = (is_dir ? vfs_rmdir(px) : vfs_unlink(px)) == 0 ? 0 : -ENOENT;
            break;
        }

        case SYS_RENAME:
        case SYS_RENAMEAT:
        case SYS_RENAMEAT2: {
            char op[256], np[256], opx[512], npx[512];
            int od = (nr == SYS_RENAME) ? L_AT_FDCWD : (int32_t)d1;
            uint32_t ou = (nr == SYS_RENAME) ? d1 : d2;
            int nd = (nr == SYS_RENAME) ? L_AT_FDCWD : (int32_t)d3;
            uint32_t nu = (nr == SYS_RENAME) ? d2 : d4;
            if (u_copy_str(p, op, ou, sizeof(op)) < 0 || u_copy_str(p, np, nu, sizeof(np)) < 0) { res = -EFAULT; break; }
            resolve_proc_path(p, od, op, opx, sizeof(opx));
            resolve_proc_path(p, nd, np, npx, sizeof(npx));
            res = vfs_rename(opx, npx) == 0 ? 0 : -ENOENT;
            break;
        }

        case SYS_SYMLINK:
        case SYS_SYMLINKAT: {
            char tgt[256], lp[256], lpx[512];
            uint32_t tu = d1;
            int lfd = (nr == SYS_SYMLINK) ? L_AT_FDCWD : (int32_t)d2;
            uint32_t lu = (nr == SYS_SYMLINK) ? d2 : d3;
            if (u_copy_str(p, tgt, tu, sizeof(tgt)) < 0 || u_copy_str(p, lp, lu, sizeof(lp)) < 0) { res = -EFAULT; break; }
            resolve_proc_path(p, lfd, lp, lpx, sizeof(lpx));
            res = vfs_symlink(tgt, lpx) == 0 ? 0 : -EIO;
            break;
        }

        case SYS_READLINK:
        case SYS_READLINKAT: {
            char path[256], px[512], out[256];
            int dfd = (nr == SYS_READLINK) ? L_AT_FDCWD : (int32_t)d1;
            uint32_t pu = (nr == SYS_READLINK) ? d1 : d2;
            uint32_t bu = (nr == SYS_READLINK) ? d2 : d3;
            uint32_t bs = (nr == SYS_READLINK) ? d3 : d4;
            if (u_copy_str(p, path, pu, sizeof(path)) < 0) { res = -EFAULT; break; }
            resolve_proc_path(p, dfd, path, px, sizeof(px));
            if (k68_strcmp(px, "/proc/self/exe") == 0) {
                uint32_t n = (uint32_t)k68_strlen(p->exe_path);
                if (n > bs) n = bs;
                res = (u_copy_to(p, bu, p->exe_path, n) == 0) ? (int32_t)n : -EFAULT;
                break;
            }
            int rl = vfs_readlink(px, out, sizeof(out));
            if (rl < 0) { res = -EINVAL; break; }
            if ((uint32_t)rl > bs) rl = (int)bs;
            res = (u_copy_to(p, bu, out, (size_t)rl) == 0) ? rl : -EFAULT;
            break;
        }

        case SYS_LINK:
        case SYS_LINKAT: {
            /* Copy-link fallback (preserves content on PFS3 without hardlink refcounts) */
            char op[256], np[256], opx[512], npx[512];
            int od = (nr == SYS_LINK) ? L_AT_FDCWD : (int32_t)d1;
            uint32_t ou = (nr == SYS_LINK) ? d1 : d2;
            int nd = (nr == SYS_LINK) ? L_AT_FDCWD : (int32_t)d3;
            uint32_t nu = (nr == SYS_LINK) ? d2 : d4;
            if (u_copy_str(p, op, ou, sizeof(op)) < 0 || u_copy_str(p, np, nu, sizeof(np)) < 0) { res = -EFAULT; break; }
            resolve_proc_path(p, od, op, opx, sizeof(opx));
            resolve_proc_path(p, nd, np, npx, sizeof(npx));
            res = vfs_symlink(opx, npx) == 0 ? 0 : -EIO;
            break;
        }

        case SYS_CHMOD:
        case SYS_FCHMODAT: {
            char path[256], px[512];
            int dfd = (nr == SYS_CHMOD) ? L_AT_FDCWD : (int32_t)d1;
            uint32_t pu = (nr == SYS_CHMOD) ? d1 : d2;
            uint32_t mode = (nr == SYS_CHMOD) ? d2 : d3;
            if (u_copy_str(p, path, pu, sizeof(path)) < 0) { res = -EFAULT; break; }
            resolve_proc_path(p, dfd, path, px, sizeof(px));
            res = vfs_chmod(px, mode) == 0 ? 0 : -ENOENT;
            break;
        }
        case SYS_FCHMOD: {
            ofile_t *of = proc_get_of(p, (int)d1);
            if (!of) { res = -EBADF; break; }
            res = (of->kind == OF_FILE || of->kind == OF_DIR) ? (vfs_chmod(of->path, d2) == 0 ? 0 : -EIO) : 0;
            break;
        }
        case SYS_CHOWN32: case SYS_FCHOWN32: case SYS_LCHOWN32: case SYS_FCHOWNAT:
        case SYS_UTIMENSAT: case SYS_UTIMENSAT64:
        case SYS_SYNC: case SYS_FSYNC: case SYS_FDATASYNC:
            res = 0; break;

        case SYS_TRUNCATE:
        case SYS_TRUNCATE64: {
            char path[256], px[512];
            if (u_copy_str(p, path, d1, sizeof(path)) < 0) { res = -EFAULT; break; }
            resolve_proc_path(p, L_AT_FDCWD, path, px, sizeof(px));
            uint64_t sz = (nr == SYS_TRUNCATE64) ? (((uint64_t)d2 << 32) | d3) : d2;
            res = vfs_truncate(px, sz) == 0 ? 0 : -EIO;
            break;
        }
        case SYS_FTRUNCATE:
        case SYS_FTRUNCATE64: {
            ofile_t *of = proc_get_of(p, (int)d1);
            if (!of || of->kind != OF_FILE) { res = -EBADF; break; }
            uint64_t sz = (nr == SYS_FTRUNCATE64) ? (((uint64_t)d2 << 32) | d3) : d2;
            res = vfs_truncate(of->path, sz) == 0 ? 0 : -EIO;
            break;
        }

        case SYS_TIME: {
            uint32_t ep = pv_r32(KPV_RTC_BASE + 0x00);
            if (d1) u_copy_to(p, d1, &ep, 4);
            res = (int32_t)ep;
            break;
        }
        case SYS_GETTIMEOFDAY: {
            uint32_t tv[2] = { pv_r32(KPV_RTC_BASE + 0x00), (pv_r32(KPV_RTC_BASE + 0x08) % 1000U) * 1000U };
            if (d1) u_copy_to(p, d1, tv, 8);
            res = 0; break;
        }
        case SYS_CLOCK_GETTIME: {
            uint32_t ts[2];
            if (d1 == 1 /* CLOCK_MONOTONIC */) {
                uint32_t ms = pv_r32(KPV_RTC_BASE + 0x08);
                ts[0] = ms / 1000U;
                ts[1] = (ms % 1000U) * 1000000U;
            } else {
                ts[0] = pv_r32(KPV_RTC_BASE + 0x00);
                ts[1] = (pv_r32(KPV_RTC_BASE + 0x08) % 1000U) * 1000000U;
            }
            res = u_copy_to(p, d2, ts, 8);
            break;
        }
        case SYS_CLOCK_GETTIME64: {
            uint8_t ts[16];
            uint64_t sec, nsec;
            if (d1 == 1 /* CLOCK_MONOTONIC */) {
                uint64_t ms = ((uint64_t)pv_r32(KPV_RTC_BASE + 0x0C) << 32) | pv_r32(KPV_RTC_BASE + 0x08);
                sec = ms / 1000ULL;
                nsec = (ms % 1000ULL) * 1000000ULL;
            } else {
                sec = ((uint64_t)pv_r32(KPV_RTC_BASE + 0x04) << 32) | pv_r32(KPV_RTC_BASE + 0x00);
                nsec = (uint64_t)(pv_r32(KPV_RTC_BASE + 0x08) % 1000U) * 1000000ULL;
            }
            wr_be64(ts + 0, sec);
            wr_be64(ts + 8, nsec);
            res = u_copy_to(p, d2, ts, 16);
            break;
        }
        case SYS_NANOSLEEP: case SYS_CLOCK_NANOSLEEP: case SYS_CLOCK_NSLEEP64: {
            int other = pick_runnable_other(ci);
            if (other >= 0) {
                p->tf.d[0] = 0;
                switch_to_proc(other);
                return &g_procs[other].tf;
            }
            res = 0; break;
        }
        case SYS_TIMES: case SYS_GETRUSAGE:
            res = 0; break;

        case SYS_SYSINFO: {
            uint8_t si[64]; k68_memset(si, 0, sizeof(si));
            wr_be32(si + 0, pv_r32(KPV_RTC_BASE + 0x08) / 1000U);
            wr_be32(si + 16, mmu68_total_frames() * 4096U);
            wr_be32(si + 20, mmu68_free_frames() * 4096U);
            wr_be16(si + 36, 1);
            wr_be32(si + 52, 1);
            res = u_copy_to(p, d1, si, sizeof(si));
            break;
        }

        case SYS_GETRANDOM: {
            uint8_t rb[256];
            uint32_t done = 0;
            while (done < d2) {
                uint32_t ch = (d2 - done) < 256U ? (d2 - done) : 256U;
                for (uint32_t i = 0; i < ch; i += 4) {
                    uint32_t v = next_rand32();
                    uint32_t k = (ch - i) < 4U ? (ch - i) : 4U;
                    k68_memcpy(rb + i, &v, k);
                }
                if (u_copy_to(p, d1 + done, rb, ch) != 0) { res = -EFAULT; goto out_res; }
                done += ch;
            }
            res = (int32_t)done;
            break;
        }

        case SYS_UGETRLIMIT:
        case SYS_PRLIMIT64: {
            if (nr == SYS_UGETRLIMIT && d2) {
                uint32_t rl[2] = { 0xFFFFFFFFU, 0xFFFFFFFFU };
                if (d1 == 3) rl[0] = K68_USER_STACK_MAX;
                else if (d1 == 7) rl[0] = MAX_PROC_FDS;
                u_copy_to(p, d2, rl, 8);
            } else if (nr == SYS_PRLIMIT64 && d4) {
                uint64_t rl[2] = { 0xFFFFFFFFULL, 0xFFFFFFFFULL };
                if (d2 == 3) rl[0] = K68_USER_STACK_MAX;
                else if (d2 == 7) rl[0] = MAX_PROC_FDS;
                u_copy_to(p, d4, rl, 16);
            }
            res = 0; break;
        }
        case SYS_SETRLIMIT: res = 0; break;
        case SYS_SCHED_GETAFF: {
            uint8_t mask[16]; k68_memset(mask, 0, sizeof(mask)); mask[0] = 1;
            uint32_t n = d2 < sizeof(mask) ? d2 : sizeof(mask);
            res = (u_copy_to(p, d3, mask, n) == 0) ? (int32_t)n : -EFAULT;
            break;
        }

        case SYS_RT_SIGACTION: {
            int sig = (int)d1;
            if (sig < 1 || sig >= 64) { res = -EINVAL; break; }
            if (d3) u_copy_to(p, d3, p->sig_actions[sig], 20);
            if (d2) {
                uint8_t act[20];
                if (u_copy_from(p, act, d2, 20) != 0) { res = -EFAULT; break; }
                k68_memcpy(p->sig_actions[sig], act, 20);
                for (int i = 0; i < MAX_PROCS; i++) {
                    if (g_procs[i].state != PROC_FREE && g_procs[i].state != PROC_ZOMBIE &&
                        g_procs[i].tgid == p->tgid) {
                        k68_memcpy(g_procs[i].sig_actions[sig], act, 20);
                    }
                }
            }
            res = 0; break;
        }
        case SYS_RT_SIGPROCMASK: {
            if (d3) u_copy_to(p, d3, p->sig_mask, 8);
            if (d2) {
                uint32_t set[2] = { 0, 0 };
                if (u_copy_from(p, set, d2, 8) != 0) { res = -EFAULT; break; }
                if (d1 == 0) { p->sig_mask[0] |= set[0]; p->sig_mask[1] |= set[1]; }
                else if (d1 == 1) { p->sig_mask[0] &= ~set[0]; p->sig_mask[1] &= ~set[1]; }
                else { p->sig_mask[0] = set[0]; p->sig_mask[1] = set[1]; }
                p->sig_mask[0] &= ~((1U << (9 - 1)) | (1U << (19 - 1)));
            }
            res = 0; break;
        }
        case SYS_SIGALTSTACK:
            res = 0; break;
        case SYS_RT_SIGRETURN: {
            uint32_t frame_uva = p->tf.usp - 4U;
            k68_sigframe_t sf;
            if (u_copy_from(p, &sf, frame_uva, sizeof(sf)) != 0 || sf.magic != K68_SIGFRAME_MAGIC) {
                return proc_do_exit(ci, 0, 11, true);
            }
            p->sig_mask[0] = sf.saved_mask[0] & ~((1U << (9 - 1)) | (1U << (19 - 1)));
            p->sig_mask[1] = sf.saved_mask[1];
            p->tf = sf.saved_tf;
            return deliver_pending_signals(ci);
        }

        case SYS_KILL:
        case SYS_TKILL:
        case SYS_TGKILL: {
            int sig = (nr == SYS_TGKILL) ? (int)d3 : (int)d2;
            if (sig < 0 || sig >= 64) { res = -EINVAL; break; }
            bool found = false;
            bool killed_self = false;
            int self_sig = 0;
            for (int i = 0; i < MAX_PROCS; i++) {
                proc_t *t = &g_procs[i];
                if (t->state == PROC_FREE || t->state == PROC_ZOMBIE) continue;
                bool match = false;
                if (nr == SYS_TGKILL)      match = (t->tgid == d1 && t->pid == d2);
                else if (nr == SYS_TKILL)  match = (t->pid == d1);
                else {
                    uint32_t target = (d1 == 0) ? p->tgid : d1;
                    match = (t->pid == target || t->tgid == target);
                }
                if (!match) continue;
                found = true;
                if (sig == 0) continue;
                if (i == ci) {
                    uint32_t handler = fs_rd32be(t->sig_actions[sig] + 0);
                    if (sig == 9 || (handler == 0 && !sig_is_default_ignore(sig))) {
                        killed_self = true;
                        self_sig = sig;
                    } else {
                        proc_set_sig_pending(t, sig);
                    }
                    break;
                }
                uint32_t handler = fs_rd32be(t->sig_actions[sig] + 0);
                if (sig == 9 || (handler == 0 && !sig_is_default_ignore(sig))) {
                    proc_kill_other(i, sig);
                } else {
                    proc_set_sig_pending(t, sig);
                    if (t->state == PROC_WAIT_FUTEX || (t->state == PROC_WAITING && t->wait_pipe_idx >= 0)) {
                        t->wait_pipe_idx = -1;
                        t->futex_wait_urp = 0;
                        t->futex_wait_uva = 0;
                        t->state = PROC_RUNNABLE;
                        t->tf.d[0] = (uint32_t)-EINTR;
                    }
                }
                if (nr != SYS_KILL) break;
            }
            if (killed_self) return proc_do_exit(ci, 0, self_sig, true);
            res = found ? 0 : -ESRCH;
            break;
        }

        case SYS_FUTEX:
        case SYS_FUTEX64: {
            int op = (int)(d2 & 0x7FU); /* strip FUTEX_PRIVATE_FLAG (0x80) & CLOCK_REALTIME (0x100) */
            if (op == 0 /* FUTEX_WAIT */ || op == 9 /* FUTEX_WAIT_BITSET */) {
                uint32_t cur = 0;
                if (u_copy_from(p, &cur, d1, 4) != 0) { res = -EFAULT; break; }
                if (cur != d3) { res = -EAGAIN; break; }
                uint32_t bitset = (op == 9) ? a0 : 0xFFFFFFFFU;
                int other = pick_runnable_other(ci);
                if (other < 0) {
                    /* Avoid single-thread deadlock */
                    res = (d4 != 0) ? -ETIMEDOUT : 0;
                    break;
                }
                p->futex_wait_urp  = p->urp;
                p->futex_wait_uva  = d1;
                p->futex_wait_mask = bitset ? bitset : 0xFFFFFFFFU;
                p->state = PROC_WAIT_FUTEX;
                p->tf.d[0] = 0;
                switch_to_proc(other);
                return deliver_pending_signals(other);
            } else if (op == 1 /* FUTEX_WAKE */ || op == 10 /* FUTEX_WAKE_BITSET */) {
                uint32_t bitset = (op == 10) ? a0 : 0xFFFFFFFFU;
                res = (int32_t)futex_wake_addr(p->urp, d1, d3, bitset ? bitset : 0xFFFFFFFFU);
            } else if (op == 3 /* FUTEX_REQUEUE */ || op == 4 /* FUTEX_CMP_REQUEUE */) {
                if (op == 4) {
                    uint32_t cur = 0;
                    if (u_copy_from(p, &cur, d1, 4) != 0) { res = -EFAULT; break; }
                    if (cur != a0) { res = -EAGAIN; break; }
                }
                uint32_t woken = futex_wake_addr(p->urp, d1, d3, 0xFFFFFFFFU);
                uint32_t req = 0;
                for (int i = 0; i < MAX_PROCS && req < d4; i++) {
                    proc_t *q = &g_procs[i];
                    if (q->state == PROC_WAIT_FUTEX && q->futex_wait_urp == p->urp && q->futex_wait_uva == d1) {
                        q->futex_wait_uva = d5;
                        req++;
                    }
                }
                res = (int32_t)(woken + req);
            } else if (op == 5 /* FUTEX_WAKE_OP */) {
                uint32_t oldv = 0;
                if (u_copy_from(p, &oldv, d5, 4) != 0) { res = -EFAULT; break; }
                uint32_t opc = (a0 >> 28) & 7U;
                uint32_t cmp = (a0 >> 24) & 0xFU;
                uint32_t oparg = (a0 >> 12) & 0xFFFU;
                uint32_t cmparg = a0 & 0xFFFU;
                if (oparg & 0x800U) oparg |= 0xFFFFF000U;
                if (cmparg & 0x800U) cmparg |= 0xFFFFF000U;
                if (a0 & 0x80000000U) oparg = 1U << (oparg & 31U);
                uint32_t newv = oldv;
                switch (opc) {
                    case 0: newv = oparg; break;
                    case 1: newv = oldv + oparg; break;
                    case 2: newv = oldv | oparg; break;
                    case 3: newv = oldv & ~oparg; break;
                    case 4: newv = oldv ^ oparg; break;
                    default: break;
                }
                u_copy_to(p, d5, &newv, 4);
                uint32_t woken = futex_wake_addr(p->urp, d1, d3, 0xFFFFFFFFU);
                bool c_ok = false;
                switch (cmp) {
                    case 0: c_ok = (oldv == cmparg); break;
                    case 1: c_ok = (oldv != cmparg); break;
                    case 2: c_ok = ((int32_t)oldv < (int32_t)cmparg); break;
                    case 3: c_ok = ((int32_t)oldv <= (int32_t)cmparg); break;
                    case 4: c_ok = ((int32_t)oldv > (int32_t)cmparg); break;
                    case 5: c_ok = ((int32_t)oldv >= (int32_t)cmparg); break;
                    default: break;
                }
                if (c_ok) woken += futex_wake_addr(p->urp, d5, d4, 0xFFFFFFFFU);
                res = (int32_t)woken;
            } else if (op == 6 || op == 7 /* LOCK_PI / UNLOCK_PI */) {
                res = -ENOSYS;
            } else {
                res = 0;
            }
            break;
        }

        case SYS_POLL:
        case SYS_PPOLL:
        case SYS_PPOLL64:
        case SYS_NEWSELECT:
        case SYS_PSELECT6: {
            if ((nr == SYS_POLL || nr == SYS_PPOLL || nr == SYS_PPOLL64) && d1 && d2 > 0) {
                int ready = 0;
                for (uint32_t i = 0; i < d2 && i < 64; i++) {
                    uint8_t pfd[8];
                    if (u_copy_from(p, pfd, d1 + i * 8U, 8) != 0) break;
                    int32_t fd = (int32_t)fs_rd32be(pfd);
                    uint16_t ev = fs_rd16be(pfd + 4), rev = 0;
                    ofile_t *of = proc_get_of(p, fd);
                    if (!of) rev = 0x0020; /* POLLNVAL */
                    else if (of->kind == OF_SOCKET) {
                        if ((ev & 1) && bsd_poll_readable(of->sock_id)) rev |= 1;
                        if (ev & 4) rev |= 4;
                    } else {
                        if (ev & 1) rev |= 1;
                        if (ev & 4) rev |= 4;
                    }
                    fs_wr16be(pfd + 6, rev);
                    u_copy_to(p, d1 + i * 8U, pfd, 8);
                    if (rev) ready++;
                }
                res = ready;
            } else {
                res = 1;
            }
            break;
        }

        case SYS_SENDFILE64:
        case SYS_COPY_FILE_RANGE: {
            int out_fd = (int)d1, in_fd = (int)d2;
            uint32_t cnt = (nr == SYS_SENDFILE64) ? d4 : d5;
            if (nr == SYS_COPY_FILE_RANGE) { in_fd = (int)d1; out_fd = (int)d3; }
            ofile_t *oin = proc_get_of(p, in_fd), *oout = proc_get_of(p, out_fd);
            if (!oin || !oout) { res = -EBADF; break; }
            uint8_t *tmp = (uint8_t *)k68_malloc(32768);
            if (!tmp) { res = -ENOMEM; break; }
            uint32_t done = 0;
            while (done < cnt) {
                uint32_t ch = (cnt - done) < 32768U ? (cnt - done) : 32768U;
                uint32_t rd = 0, wr = 0;
                if (vfs_read_at(oin->path, oin->pos, tmp, ch, &rd) != 0 || rd == 0) break;
                if (vfs_write_at(oout->path, oout->pos, tmp, rd, &wr) != 0 || wr == 0) break;
                oin->pos += rd; oout->pos += wr; done += wr;
            }
            k68_free(tmp);
            res = (int32_t)done;
            break;
        }

        case SYS_SCHED_YIELD: {
            int other = pick_runnable_other(ci);
            if (other >= 0) {
                p->tf.d[0] = 0;
                switch_to_proc(other);
                return &g_procs[other].tf;
            }
            res = 0; break;
        }

        case SYS_FORK: {
            int child = do_fork_or_clone(ci, 0, 0, 0, 0, 0);
            res = (child < 0) ? child : (int32_t)g_procs[child].pid;
            break;
        }

        case SYS_VFORK: {
            int child = do_fork_or_clone(ci, L_CLONE_VFORK, 0, 0, 0, 0);
            if (child < 0) { res = child; break; }
            p->tf.d[0] = g_procs[child].pid;
            p->wait_vfork_child = child;
            p->state = PROC_WAITING;
            switch_to_proc(child);
            return &g_procs[child].tf;
        }

        case SYS_CLONE: {
            /* Linux/m68k clone(flags=d1, newsp=d2, parent_tid=d3, child_tid=d4, tls=d5) */
            int child = do_fork_or_clone(ci, d1, d2, d3, d5, d4);
            if (child < 0) { res = child; break; }
            if (d1 & L_CLONE_VFORK) {
                p->tf.d[0] = g_procs[child].pid;
                p->wait_vfork_child = child;
                p->state = PROC_WAITING;
                switch_to_proc(child);
                return &g_procs[child].tf;
            }
            res = (int32_t)g_procs[child].pid;
            break;
        }

        case SYS_EXECVE: {
            char path[256], px[512];
            if (u_copy_str(p, path, d1, sizeof(path)) < 0) { res = -EFAULT; break; }
            resolve_proc_path(p, L_AT_FDCWD, path, px, sizeof(px));

            /* Copy argv and envp BEFORE replacing address space */
            char *argv_k[64]; char *envp_k[32];
            int argc = 0, envc = 0;
            k68_memset(argv_k, 0, sizeof(argv_k));
            k68_memset(envp_k, 0, sizeof(envp_k));
            if (d2) {
                while (argc < 63) {
                    uint32_t sp = 0;
                    if (u_copy_from(p, &sp, d2 + (uint32_t)argc * 4U, 4) != 0 || sp == 0) break;
                    char tmp[256];
                    if (u_copy_str(p, tmp, sp, sizeof(tmp)) < 0) break;
                    size_t l = k68_strlen(tmp) + 1U;
                    argv_k[argc] = (char *)k68_malloc(l);
                    if (argv_k[argc]) k68_memcpy(argv_k[argc], tmp, l);
                    argc++;
                }
            }
            if (argc == 0) {
                size_t l = k68_strlen(px) + 1U;
                argv_k[0] = (char *)k68_malloc(l);
                if (argv_k[0]) k68_memcpy(argv_k[0], px, l);
                argc = 1;
            }
            if (d3) {
                while (envc < 31) {
                    uint32_t sp = 0;
                    if (u_copy_from(p, &sp, d3 + (uint32_t)envc * 4U, 4) != 0 || sp == 0) break;
                    char tmp[256];
                    if (u_copy_str(p, tmp, sp, sizeof(tmp)) < 0) break;
                    size_t l = k68_strlen(tmp) + 1U;
                    envp_k[envc] = (char *)k68_malloc(l);
                    if (envp_k[envc]) k68_memcpy(envp_k[envc], tmp, l);
                    envc++;
                }
            }

            int erc = load_elf_into_proc(p, px, argc, argv_k, envc, envp_k, 0);
            for (int i = 0; i < argc; i++) if (argv_k[i]) k68_free(argv_k[i]);
            for (int i = 0; i < envc; i++) if (envp_k[i]) k68_free(envp_k[i]);
            if (erc != 0) { res = erc; break; }

            /* Close FD_CLOEXEC descriptors */
            {
                fd_table_t *ft = proc_fdtbl(p);
                if (ft) {
                    for (int i = 0; i < MAX_PROC_FDS; i++) {
                        if (ft->fd_cloexec[i]) proc_close_fd(p, i);
                    }
                }
            }
            wake_vfork_parent(p);
            mmu68_switch_urp(p->urp);
            k68_restore_fpu(p->fpu_state);
            return &p->tf;
        }

        case SYS_WAITPID:
        case SYS_WAIT4: {
            int32_t target = (int32_t)d1;
            uint32_t st_uva = d2;
            uint32_t opts = d3;
            bool has_child = false;
            int run_child = -1;
            for (int i = 0; i < MAX_PROCS; i++) {
                if (g_procs[i].state == PROC_FREE || g_procs[i].is_thread || g_procs[i].parent_idx != ci) continue;
                bool match = (target == -1 || target == 0 || (target > 0 && (uint32_t)target == g_procs[i].pid));
                if (!match) continue;
                has_child = true;
                if (g_procs[i].state == PROC_ZOMBIE) {
                    uint32_t cpid = g_procs[i].pid, cst = g_procs[i].exit_status;
                    k68_memset(&g_procs[i], 0, sizeof(proc_t));
                    g_procs[i].fd_tbl_idx = -1;
                    if (st_uva) u_copy_to(p, st_uva, &cst, 4);
                    res = (int32_t)cpid;
                    goto out_res;
                }
                if (g_procs[i].state == PROC_RUNNABLE && run_child < 0) run_child = i;
            }
            if (!has_child) { res = -ECHILD; break; }
            if (opts & 1U /* WNOHANG */) { res = 0; break; }
            if (run_child >= 0) {
                p->wait_pid = target;
                p->wait_status_uva = st_uva;
                p->wait_pipe_idx = -1;
                p->wait_vfork_child = -1;
                p->state = PROC_WAITING;
                switch_to_proc(run_child);
                return &g_procs[run_child].tf;
            }
            res = -ECHILD;
            break;
        }

        case SYS_SOCKETCALL: {
            uint32_t sc_args[6] = {0,0,0,0,0,0};
            if (u_copy_from(p, sc_args, d2, sizeof(sc_args)) != 0) { res = -EFAULT; break; }
            switch (d1) {
                case 1:  nr = SYS_SOCKET; break;
                case 2:  nr = SYS_BIND; break;
                case 3:  nr = SYS_CONNECT; break;
                case 4:  nr = SYS_LISTEN; break;
                case 5:  nr = SYS_ACCEPT4; sc_args[3] = 0; break;
                case 6:  nr = SYS_GETSOCKNAME; break;
                case 7:  nr = SYS_GETPEERNAME; break;
                case 8:  nr = SYS_SOCKETPAIR; break;
                case 9:  nr = SYS_SENDTO; sc_args[4] = 0; sc_args[5] = 0; break;
                case 10: nr = SYS_RECVFROM; sc_args[4] = 0; sc_args[5] = 0; break;
                case 11: nr = SYS_SENDTO; break;
                case 12: nr = SYS_RECVFROM; break;
                case 13: nr = SYS_SHUTDOWN; break;
                case 14: nr = SYS_SETSOCKOPT; break;
                case 15: nr = SYS_GETSOCKOPT; break;
                case 16: nr = SYS_SENDMSG; break;
                case 17: nr = SYS_RECVMSG; break;
                case 18: nr = SYS_ACCEPT4; break;
                default: res = -ENOSYS; goto out_res;
            }
            d1 = sc_args[0]; d2 = sc_args[1]; d3 = sc_args[2];
            d4 = sc_args[3]; d5 = sc_args[4]; a0 = sc_args[5];
            goto sock_dispatch;
        }

        case SYS_SOCKET:
        case SYS_BIND:
        case SYS_CONNECT:
        case SYS_LISTEN:
        case SYS_ACCEPT4:
        case SYS_GETSOCKOPT:
        case SYS_SETSOCKOPT:
        case SYS_GETSOCKNAME:
        case SYS_GETPEERNAME:
        case SYS_SENDTO:
        case SYS_RECVFROM:
        case SYS_SHUTDOWN:
        sock_dispatch:
            if (nr == SYS_SOCKET) {
                fd_table_t *ft = proc_fdtbl(p);
                int fd = proc_alloc_fd(p, 0);
                if (!ft || fd < 0) { res = fd < 0 ? fd : -EMFILE; break; }
                int o = ofile_alloc(OF_SOCKET);
                if (o < 0) { res = -ENFILE; break; }
                int sid = bsd_socket((int)d1, (int)(d2 & 0x0FU), (int)d3);
                if (sid < 0) { ofile_put(o); res = -bsd_errno(); break; }
                g_ofiles[o].sock_id = sid;
                if (d2 & 0x800U) { g_ofiles[o].flags |= L_O_NONBLOCK; bsd_set_nonblock(sid, true); }
                ft->fds[fd] = (int16_t)o;
                ft->fd_cloexec[fd] = (d2 & 0x80000U) ? 1 : 0;
                res = fd;
            } else if (nr == SYS_BIND || nr == SYS_CONNECT) {
                ofile_t *of = proc_get_of(p, (int)d1);
                if (!of || of->kind != OF_SOCKET) { res = -EBADF; break; }
                uint8_t sa[128]; uint32_t al = d3 > sizeof(sa) ? sizeof(sa) : d3;
                if (al < 8 || u_copy_from(p, sa, d2, al) != 0) { res = -EFAULT; break; }
                int rc = (nr == SYS_BIND) ? bsd_bind(of->sock_id, sa, al)
                                          : bsd_connect(of->sock_id, sa, al);
                res = (rc < 0) ? -bsd_errno() : 0;
            } else if (nr == SYS_LISTEN) {
                ofile_t *of = proc_get_of(p, (int)d1);
                if (!of || of->kind != OF_SOCKET) { res = -EBADF; break; }
                res = (bsd_listen(of->sock_id, (int)d2) < 0) ? -bsd_errno() : 0;
            } else if (nr == SYS_ACCEPT4) {
                fd_table_t *ft = proc_fdtbl(p);
                ofile_t *of = proc_get_of(p, (int)d1);
                if (!ft || !of || of->kind != OF_SOCKET) { res = -EBADF; break; }
                uint8_t sa[128]; uint32_t al = sizeof(sa);
                if (d3) u_copy_from(p, &al, d3, 4);
                if (al > sizeof(sa)) al = sizeof(sa);
                int csid = bsd_accept(of->sock_id, sa, d2 ? &al : NULL);
                if (csid < 0) { res = -bsd_errno(); break; }
                int nfd = proc_alloc_fd(p, 0);
                int no  = ofile_alloc(OF_SOCKET);
                if (nfd < 0 || no < 0) { bsd_close_socket(csid); if (no >= 0) ofile_put(no); res = -EMFILE; break; }
                g_ofiles[no].sock_id = csid;
                ft->fds[nfd] = (int16_t)no;
                ft->fd_cloexec[nfd] = (d4 & 0x80000U) ? 1 : 0;
                if (d2 && al) u_copy_to(p, d2, sa, al);
                if (d3) u_copy_to(p, d3, &al, 4);
                res = nfd;
            } else if (nr == SYS_SENDTO) {
                ofile_t *of = proc_get_of(p, (int)d1);
                if (!of || of->kind != OF_SOCKET) { res = -EBADF; break; }
                uint32_t blen = d3 > 16384U ? 16384U : d3;
                uint8_t *buf = (uint8_t *)k68_malloc(blen ? blen : 1);
                if (!buf) { res = -ENOMEM; break; }
                if (blen && u_copy_from(p, buf, d2, blen) != 0) { k68_free(buf); res = -EFAULT; break; }
                uint8_t sa[128]; uint32_t al = (d5 && a0) ? (a0 > sizeof(sa) ? sizeof(sa) : a0) : 0;
                if (al && u_copy_from(p, sa, d5, al) != 0) { k68_free(buf); res = -EFAULT; break; }
                int r = bsd_sendto(of->sock_id, buf, blen, d4, al ? sa : NULL, al);
                k68_free(buf);
                res = (r < 0) ? -bsd_errno() : r;
            } else if (nr == SYS_RECVFROM) {
                ofile_t *of = proc_get_of(p, (int)d1);
                if (!of || of->kind != OF_SOCKET) { res = -EBADF; break; }
                uint32_t blen = d3 > 16384U ? 16384U : d3;
                uint8_t *buf = (uint8_t *)k68_malloc(blen ? blen : 1);
                if (!buf) { res = -ENOMEM; break; }
                uint8_t sa[128]; uint32_t al = sizeof(sa);
                if (a0) u_copy_from(p, &al, a0, 4);
                if (al > sizeof(sa)) al = sizeof(sa);
                int r = bsd_recvfrom(of->sock_id, buf, blen, d4, d5 ? sa : NULL, a0 ? &al : NULL);
                if (r > 0 && u_copy_to(p, d2, buf, (size_t)r) != 0) { k68_free(buf); res = -EFAULT; break; }
                k68_free(buf);
                if (r >= 0 && d5 && al) u_copy_to(p, d5, sa, al);
                if (r >= 0 && a0) u_copy_to(p, a0, &al, 4);
                res = (r < 0) ? -bsd_errno() : r;
            } else if (nr == SYS_SHUTDOWN) {
                ofile_t *of = proc_get_of(p, (int)d1);
                if (!of || of->kind != OF_SOCKET) { res = -EBADF; break; }
                res = bsd_shutdown(of->sock_id, (int)d2);
            } else if (nr == SYS_SETSOCKOPT) {
                ofile_t *of = proc_get_of(p, (int)d1);
                if (!of || of->kind != OF_SOCKET) { res = -EBADF; break; }
                res = bsd_setsockopt(of->sock_id, (int)d2, (int)d3, NULL, d5);
            } else if (nr == SYS_GETSOCKOPT) {
                ofile_t *of = proc_get_of(p, (int)d1);
                if (!of || of->kind != OF_SOCKET) { res = -EBADF; break; }
                uint32_t v = 0, ol = 4;
                int rc = bsd_getsockopt(of->sock_id, (int)d2, (int)d3, &v, &ol);
                if (rc == 0 && d4) u_copy_to(p, d4, &v, 4);
                if (rc == 0 && d5) u_copy_to(p, d5, &ol, 4);
                res = rc;
            } else if (nr == SYS_GETSOCKNAME || nr == SYS_GETPEERNAME) {
                ofile_t *of = proc_get_of(p, (int)d1);
                if (!of || of->kind != OF_SOCKET) { res = -EBADF; break; }
                uint8_t sa[128]; uint32_t al = sizeof(sa);
                if (d3) u_copy_from(p, &al, d3, 4);
                if (al > sizeof(sa)) al = sizeof(sa);
                int rc = (nr == SYS_GETSOCKNAME) ? bsd_getsockname(of->sock_id, sa, &al)
                                                 : bsd_getpeername(of->sock_id, sa, &al);
                if (rc == 0 && d2 && al) u_copy_to(p, d2, sa, al);
                if (rc == 0 && d3) u_copy_to(p, d3, &al, 4);
                res = (rc < 0) ? -bsd_errno() : 0;
            } else {
                res = -ENOSYS;
            }
            break;

        default:
            res = -ENOSYS;
            break;
    }

out_res:
    p->tf.d[0] = (uint32_t)res;
    return deliver_pending_signals(ci);
}

/* Legacy supervisor TRAP #0 wrapper (kept for kernel internal callers like cmd_posixsh fallback) */
uint32_t posix_syscall(uint32_t nr, uint32_t d1, uint32_t d2, uint32_t d3,
                       uint32_t d4, uint32_t d5, uint32_t a0) {
    (void)d2; (void)d3; (void)d4; (void)d5; (void)a0;
    if (nr == SYS_UNAME && d1) {
        char *u = (char *)(uintptr_t)d1;
        k68_memset(u, 0, 390);
        k68_strcpy(u + 0,   "Linux");
        k68_strcpy(u + 65,  "amiga060");
        k68_strcpy(u + 130, "6.6.0-amiga060");
        k68_strcpy(u + 195, "#1 AmigaOS68k Clean-Room MC68060 POSIX+Exec");
        k68_strcpy(u + 260, "m68k");
        return 0;
    }
    return (uint32_t)-ENOSYS;
}

/* Format $4 Access Fault handler for User Mode */
trapframe_t *mmu68_handle_fault_trap(trapframe_t *tf) {
    int ci = g_cur_proc;
    if (ci < 0 || ci >= MAX_PROCS || g_procs[ci].state == PROC_FREE) {
        kcon_printf("\n[68060 FAULT] no active proc fa=0x%08x fslw=0x%08x pc=0x%08x\n",
                    tf->fa, tf->fslw, tf->pc);
        g_last_user_rc = 139;
        return NULL;
    }
    proc_t *p = &g_procs[ci];
    p->tf = *tf;

    bool is_write = (tf->fslw & (1U << 23)) != 0 || (tf->fslw & (1U << 11)) != 0;
    if (proc_demand_page(p, tf->fa, is_write) == 0) {
        return &p->tf;
    }
    kcon_printf("\n[SIGSEGV] pid=%u exe=%s pc=0x%08x fa=0x%08x fslw=0x%08x usp=0x%08x\n",
                p->pid, p->exe_path, tf->pc, tf->fa, tf->fslw, tf->usp);
    return proc_do_exit(ci, 0, 11, true);
}

/* ==================== Entry Point from AmigaDOS Shell ==================== */
int elf32_m68k_exec(const char *path, int argc, char **argv) {
    int slot = -1;
    for (int i = 0; i < MAX_PROCS; i++) if (g_procs[i].state == PROC_FREE) { slot = i; break; }
    if (slot < 0) return -1;

    int ft_idx = fdtbl_alloc();
    if (ft_idx < 0) return -1;

    char px[512];
    vfs_translate_path(path, g_cwd, px, sizeof(px));

    proc_t *p = &g_procs[slot];
    k68_memset(p, 0, sizeof(*p));
    p->state = PROC_RUNNABLE;
    p->parent_idx = -1;
    p->pid = g_next_pid++;
    p->tgid = p->pid;
    p->is_thread = false;
    p->ppid = 1;
    p->pgid = p->sid = p->pid;
    p->wait_pipe_idx = -1;
    p->wait_vfork_child = -1;
    p->fd_tbl_idx = ft_idx;
    p->umask_val = 0022U;
    vfs_translate_path(g_cwd, NULL, p->cwd, sizeof(p->cwd));
    if (k68_strcmp(p->cwd, "/sys") == 0) {
        k68_strcpy(p->cwd, "/");
    } else if (k68_strncmp(p->cwd, "/sys/", 5) == 0) {
        size_t l = k68_strlen(p->cwd + 4);
        k68_memcpy(p->cwd, p->cwd + 4, l + 1);
    }

    /* Standard stdin/stdout/stderr attached to console TTY */
    fd_table_t *ft = proc_fdtbl(p);
    for (int fd = 0; fd < 3; fd++) {
        int o = ofile_alloc(OF_TTY);
        if (o >= 0) ft->fds[fd] = (int16_t)o;
    }

    char *def_argv[1] = { px };
    if (argc <= 0 || !argv) { argc = 1; argv = def_argv; }
    char *def_env[6] = {
        "PATH=/usr/bin:/bin",
        "HOME=/root",
        "TMPDIR=/tmp",
        "TERM=vt100",
        "SHELL=/bin/bash",
        "LC_ALL=C"
    };

    int rc = load_elf_into_proc(p, px, argc, argv, 6, def_env, 0);
    if (rc != 0) {
        proc_release_resources(p);
        k68_memset(p, 0, sizeof(*p));
        p->fd_tbl_idx = -1;
        return -1;
    }

    g_cur_proc = slot;
    g_last_user_rc = 0;
    mmu68_switch_urp(p->urp);
    k68_restore_fpu(p->fpu_state);
    return k68_enter_user_mode(&p->tf);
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

    typedef int (*hunk_entry_t)(void);
    hunk_entry_t fn = (hunk_entry_t)(uintptr_t)segs[0];
    int rc = fn();
    for (uint32_t i = 0; i < nhunks; i++) if (segs[i]) exec_free_mem(segs[i], seg_sz[i] ? seg_sz[i] : 64);
    return rc;
}

int exec_any_binary(const char *path, const char *args) {
    uint8_t magic[4]; uint32_t n = 0;
    if (vfs_read_all(path, magic, 4, &n) != 0 || n < 2) return -1;
    if ((magic[0] == 0x7F && magic[1] == 'E' && n >= 4 && magic[2] == 'L' && magic[3] == 'F') ||
        (magic[0] == '#' && magic[1] == '!')) {
        /* Tokenize args respecting single/double quotes into argv[] */
        char abuf[512];
        char *argv[64];
        int argc = 0;
        argv[argc++] = (char *)path;
        if (args && args[0]) {
            k68_strncpy(abuf, args, sizeof(abuf));
            char *s = abuf;
            while (*s && argc < 63) {
                while (*s == ' ' || *s == '\t') s++;
                if (!*s) break;
                char q = 0;
                if (*s == '"' || *s == '\'') q = *s++;
                char *start = s;
                char *dst = s;
                while (*s) {
                    if (q) {
                        if (*s == '\\' && s[1] && q == '"') { s++; *dst++ = *s++; continue; }
                        if (*s == q) { s++; break; }
                        *dst++ = *s++;
                    } else {
                        if (*s == ' ' || *s == '\t') { s++; break; }
                        *dst++ = *s++;
                    }
                }
                *dst = '\0';
                argv[argc++] = start;
            }
        }
        return elf32_m68k_exec(path, argc, argv);
    }
    if (n >= 4 && fs_rd32be(magic) == HUNK_HEADER) {
        return hunk_amiga_exec(path, args);
    }
    return -1;
}
