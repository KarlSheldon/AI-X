#ifndef AMIGAOS68K_POSIX_BRIDGE_H
#define AMIGAOS68K_POSIX_BRIDGE_H

#include "amigaos68k/amiga_lvo.h"

/* Linux/m68k syscall #499 (SYS_AMIGA_LVO) contract for hybrid POSIX/glibc apps:
 *   op=0: OpenLibrary(d2=name_uva, d3=version) -> lib_base
 *   op=1: CloseLibrary(d2=lib_base) -> 0
 *   op=2: CallLVO(d2=lib_base, d3=neg_lvo, d4=regs14_uva, d5=ptr_mask) -> d0
 *   op=3: MountContainer(d2=image_uva, d3=dev_hint_uva, d4=out_dev32_uva) -> 0/-err
 *   op=4: UnmountContainer(d2=dev_uva) -> 0/-err
 *   op=5: DTProbe(d2=path_uva, d3=amiga_dt_info_t_uva) -> 0/-ENOENT
 *   op=6: GetSysBase() -> AbsExecBase
 */
#define SYS_AMIGA_LVO           499L
#define AMIGA_LVO_OPENLIB       0L
#define AMIGA_LVO_CLOSELIB      1L
#define AMIGA_LVO_CALL          2L
#define AMIGA_LVO_MOUNT         3L
#define AMIGA_LVO_UNMOUNT       4L
#define AMIGA_LVO_DTPROBE       5L
#define AMIGA_LVO_SYSBASE       6L

#endif /* AMIGAOS68K_POSIX_BRIDGE_H */
