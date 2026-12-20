#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/mman.h>
#include <sys/utsname.h>
#include <sys/random.h>
#include <time.h>
#include <pthread.h>
#include <regex.h>
#include <dlfcn.h>

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, name) do { \
    if (cond) { g_pass++; printf("  PASS: %s\n", name); } \
    else { g_fail++; printf("  FAIL: %s (errno=%d)\n", name, errno); } \
    fflush(stdout); \
} while (0)

static _Thread_local int tls_val = 42;
static pthread_mutex_t g_mtx = PTHREAD_MUTEX_INITIALIZER;

static int cmp_int(const void *a, const void *b) {
    return (*(const int *)a - *(const int *)b);
}

int main(int argc, char **argv) {
    printf("[GLIBC-TEST] argc=%d argv0=%s\n", argc, argc > 0 ? argv[0] : "(null)");
    fflush(stdout);

    /* 1. uname */
    struct utsname uts;
    CHECK(uname(&uts) == 0 && strcmp(uts.machine, "m68k") == 0, "uname m68k");

    /* 2. printf/snprintf float + double + long double */
    char fbuf[128];
    double dval = 3.14159265358979;
    long double ldval = 2.718281828459L;
    snprintf(fbuf, sizeof(fbuf), "%.4f %.4Lf", dval, ldval);
    CHECK(strcmp(fbuf, "3.1416 2.7183") == 0, "snprintf double & long double");

    /* 3. malloc/realloc/calloc/free */
    int *arr = (int *)calloc(64, sizeof(int));
    CHECK(arr != NULL && arr[0] == 0 && arr[63] == 0, "calloc zero-initialized");
    for (int i = 0; i < 64; i++) arr[i] = 64 - i;
    arr = (int *)realloc(arr, 128 * sizeof(int));
    CHECK(arr != NULL && arr[0] == 64 && arr[63] == 1, "realloc preserves data");
    qsort(arr, 64, sizeof(int), cmp_int);
    CHECK(arr[0] == 1 && arr[63] == 64, "qsort");
    free(arr);

    /* 4. math.h (68060 FPU + libm) */
    double m_ok = fabs(sin(0.0)) < 1e-6 &&
                  fabs(cos(0.0) - 1.0) < 1e-6 &&
                  fabs(sqrt(144.0) - 12.0) < 1e-6 &&
                  fabs(exp(1.0) - 2.7182818) < 1e-4 &&
                  fabs(log(exp(2.0)) - 2.0) < 1e-4 &&
                  fabs(pow(2.0, 10.0) - 1024.0) < 1e-3 &&
                  fabs(atan2(1.0, 1.0) - 0.785398) < 1e-4 &&
                  floor(3.9) == 3.0 && ceil(3.1) == 4.0;
    CHECK(m_ok, "math.h sin/cos/sqrt/exp/log/pow/atan2/floor/ceil");

    /* 5. stdio + file I/O + stat/lstat/symlink/readlink/chmod/rename/opendir/readdir */
    const char *dirp = "/tmp/glt_dir";
    mkdir(dirp, 0755);
    const char *fp = "/tmp/glt_dir/test.txt";
    FILE *f = fopen(fp, "w+");
    CHECK(f != NULL, "fopen write");
    if (f) {
        fprintf(f, "HELLO_GLIBC_%d\n", 239);
        fseek(f, 0, SEEK_SET);
        char rb[64] = {0};
        fgets(rb, sizeof(rb), f);
        fclose(f);
        CHECK(strcmp(rb, "HELLO_GLIBC_239\n") == 0, "stdio fprintf/fseek/fgets");
    }
    struct stat st;
    CHECK(stat(fp, &st) == 0 && S_ISREG(st.st_mode) && st.st_size == 16, "stat regular file");
    CHECK(chmod(fp, 0751) == 0, "chmod");
    const char *lp = "/tmp/glt_dir/test_link";
    unlink(lp);
    CHECK(symlink(fp, lp) == 0, "symlink");
    struct stat lst;
    CHECK(lstat(lp, &lst) == 0 && S_ISLNK(lst.st_mode), "lstat symlink");
    char lbuf[128] = {0};
    ssize_t rl = readlink(lp, lbuf, sizeof(lbuf) - 1);
    CHECK(rl > 0 && strcmp(lbuf, fp) == 0, "readlink");
    DIR *d = opendir(dirp);
    int found = 0;
    if (d) {
        struct dirent *de;
        while ((de = readdir(d)) != NULL) {
            if (strcmp(de->d_name, "test.txt") == 0) found++;
            if (strcmp(de->d_name, "test_link") == 0) found++;
        }
        closedir(d);
    }
    CHECK(found == 2, "opendir/readdir");
    const char *fp2 = "/tmp/glt_dir/test2.txt";
    CHECK(rename(fp, fp2) == 0 && access(fp2, F_OK) == 0, "rename + access");
    unlink(lp); unlink(fp2); rmdir(dirp);

    /* 6. mmap / mprotect / munmap */
    void *mp = mmap(NULL, 8192, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(mp != MAP_FAILED, "mmap anon 8K");
    if (mp != MAP_FAILED) {
        memset(mp, 0x5A, 8192);
        CHECK(((unsigned char *)mp)[4096] == 0x5A, "mmap write/read");
        CHECK(mprotect(mp, 4096, PROT_READ) == 0, "mprotect PROT_READ");
        CHECK(munmap(mp, 8192) == 0, "munmap");
    }

    /* 7. TLS + pthread_mutex */
    tls_val += 58;
    pthread_mutex_lock(&g_mtx);
    int mtx_ok = (tls_val == 100);
    pthread_mutex_unlock(&g_mtx);
    CHECK(mtx_ok, "TLS + pthread_mutex_lock/unlock");

    /* 8. regex.h */
    regex_t re;
    int reg_ok = (regcomp(&re, "^Amiga[0-9]+$", REG_EXTENDED) == 0);
    if (reg_ok) {
        reg_ok = (regexec(&re, "Amiga68060", 0, NULL, 0) == 0 &&
                  regexec(&re, "Other", 0, NULL, 0) != 0);
        regfree(&re);
    }
    CHECK(reg_ok, "regex regcomp/regexec");

    /* 9. clock_gettime + getrandom + env + getcwd/chdir */
    struct timespec ts;
    CHECK(clock_gettime(CLOCK_REALTIME, &ts) == 0 && ts.tv_sec > 0, "clock_gettime REALTIME");
    struct timespec tm;
    CHECK(clock_gettime(CLOCK_MONOTONIC, &tm) == 0, "clock_gettime MONOTONIC");
    unsigned char rnd[16] = {0};
    CHECK(getrandom(rnd, sizeof(rnd), 0) == 16, "getrandom 16B");
    setenv("AMIGA_TEST_VAR", "OK68060", 1);
    CHECK(getenv("AMIGA_TEST_VAR") && strcmp(getenv("AMIGA_TEST_VAR"), "OK68060") == 0, "setenv/getenv");
    char cwd[256] = {0};
    CHECK(getcwd(cwd, sizeof(cwd)) != NULL && chdir("/tmp") == 0, "getcwd/chdir");
    char cwd2[256] = {0};
    CHECK(getcwd(cwd2, sizeof(cwd2)) != NULL && strcmp(cwd2, "/tmp") == 0, "chdir persisted /tmp");
    if (cwd[0]) chdir(cwd);

    /* 10. fork + pipe + dup2 + waitpid */
    int pfd[2];
    CHECK(pipe(pfd) == 0, "pipe");
    pid_t pid = fork();
    if (pid == 0) {
        close(pfd[0]);
        dup2(pfd[1], 10);
        close(pfd[1]);
        const char *msg = "CHILD_PIPE_OK";
        write(10, msg, strlen(msg));
        close(10);
        _exit(7);
    }
    close(pfd[1]);
    char pbuf[32] = {0};
    int status = 0;
    pid_t wp = waitpid(pid, &status, 0);
    ssize_t pn = read(pfd[0], pbuf, sizeof(pbuf) - 1);
    close(pfd[0]);
    CHECK(pid > 0 && wp == pid && WIFEXITED(status) && WEXITSTATUS(status) == 7 &&
          pn == 13 && strcmp(pbuf, "CHILD_PIPE_OK") == 0, "fork/pipe/dup2/waitpid");

    /* 11. dlopen/dlsym (dynamic mode works on self or libm.so.6) */
    void *dl = dlopen(NULL, RTLD_LAZY);
    CHECK(dl != NULL, "dlopen(NULL)");
    if (dl) dlclose(dl);

    printf("[GLIBC-TEST] SUMMARY: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
