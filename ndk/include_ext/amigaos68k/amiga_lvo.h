#ifndef AMIGAOS68K_AMIGA_LVO_H
#define AMIGAOS68K_AMIGA_LVO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Generic MC68060 AmigaOS library LVO invocation trampoline.
 * regs14 layout: [0..7] = D0..D7, [8..13] = A0..A5; A6 = base. */
unsigned long __amiga_lvo_call(void *base, long neg_lvo, const unsigned long *regs14);

typedef struct amiga_dt_info {
    uint32_t group_id;
    uint32_t w;
    uint32_t h;
    uint32_t frames;
    uint32_t pcm_rate;
    uint32_t pcm_len;
    uint32_t arc_count;
    char     base_name[36];
} amiga_dt_info_t;

#ifdef __AMIGAOS68K_POSIX__
void *amiga_sysbase(void);
void *amiga_open_library(const char *name, unsigned long version);
void  amiga_close_library(void *lib_base);
int   amiga_mount_container(const char *image_path, const char *dev_hint, char out_dev[32]);
int   amiga_unmount_container(const char *dev_or_path);
int   amiga_dt_probe(const char *path, amiga_dt_info_t *out_info);
#endif

#ifdef __cplusplus
}
#endif

#endif /* AMIGAOS68K_AMIGA_LVO_H */
