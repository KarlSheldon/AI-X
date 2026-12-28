/* Clean-room identify.library v43.1 (on-disk Amiga Hunk shared library).
 * Queries live PV_CPUCTL ($FF00D000) & ExecBase for CPU/FPU/MMU/RAM/OS info.
 * LVOs:
 *   -30 IdExpansion          -36 IdHardware         -42 IdAlert
 *   -48 IdFunction           -54 IdHardwareNum      -60 IdHardwareUpdate
 *   -66 IdFormatString       -72 IdEstimateFormatSize
 */
#include "aminet_lib_common.h"

#define PV_CPUCTL_BASE     0xFF00D000U
#define PV_CPUCTL_MAGIC    0x00U
#define PV_CPUCTL_PROFILE  0x04U
#define PV_CPUCTL_FPU_MODE 0x0CU
#define PV_CPUCTL_TC       0x20U

#define IDHW_SYSTEM    0
#define IDHW_CPU       1
#define IDHW_FPU       2
#define IDHW_MMU       3
#define IDHW_OSVER     4
#define IDHW_EXECVER   5
#define IDHW_WBVER     6
#define IDHW_RAM       8
#define IDHW_FASTRAM   10
#define IDHW_GFXSYS    15
#define IDHW_AUDIOSYS  16
#define IDHW_TCPIP     17
#define IDHW_CPUCLOCK  31

static inline ULONG id_pv_r32(ULONG off) {
    return *(volatile ULONG *)(uintptr_t)(PV_CPUCTL_BASE + off);
}

struct Library *id_init(struct Library *lib, APTR seg, struct Library *sysbase) {
    (void)seg;
    g_sysbase = sysbase;
    lib->lib_Version  = 43;
    lib->lib_Revision = 1;
    return lib;
}

LONG c_IdExpansion(const struct TagItem *tags) { (void)tags; return 0; }

ULONG c_IdHardwareNum(ULONG type, const struct TagItem *tags) {
    (void)tags;
    ULONG has_ctl = (id_pv_r32(PV_CPUCTL_MAGIC) == 0x43505536U);
    ULONG prof = has_ctl ? id_pv_r32(PV_CPUCTL_PROFILE) : 6U;
    ULONG fpu  = has_ctl ? id_pv_r32(PV_CPUCTL_FPU_MODE) : 6U;
    ULONG mmu  = (has_ctl && (id_pv_r32(PV_CPUCTL_TC) & 0x8000U)) ? prof : 0U;
    switch (type) {
        case IDHW_SYSTEM:   return 10; /* AmigaOS68k */
        case IDHW_CPU:      return prof;
        case IDHW_FPU:      return fpu;
        case IDHW_MMU:      return mmu;
        case IDHW_OSVER:    return (47U << 16) | 10U;
        case IDHW_EXECVER:  return g_sysbase ? (((ULONG)g_sysbase->lib_Version << 16) | g_sysbase->lib_Revision) : ((47U << 16) | 10U);
        case IDHW_WBVER:    return (47U << 16) | 3U;
        case IDHW_RAM:      return 256U * 1024U * 1024U;
        case IDHW_FASTRAM:  return 240U * 1024U * 1024U;
        case IDHW_GFXSYS:   return 4; /* Picasso96 / RTG */
        case IDHW_AUDIOSYS: return 2; /* AHI */
        case IDHW_TCPIP:    return 3; /* bsdsocket.library */
        case IDHW_CPUCLOCK: return 100U;
        default:            return 0;
    }
}

CONST_STRPTR c_IdHardware(ULONG type, const struct TagItem *tags) {
    ULONG v = c_IdHardwareNum(type, tags);
    switch (type) {
        case IDHW_SYSTEM:   return "AmigaOS68k UEFI";
        case IDHW_CPU:
            switch (v) {
                case 0: return "68000";
                case 1: return "68010";
                case 2: return "68020";
                case 3: return "68030";
                case 4: return "68040";
                default: return "68060";
            }
        case IDHW_FPU:
            switch (v) {
                case 0: return "None";
                case 1: return "68881";
                case 2: return "68882";
                case 4: return "68040FPU";
                default: return "68060FPU";
            }
        case IDHW_MMU:
            if (!v) return "None";
            return (v == 3) ? "68030MMU" : ((v == 4) ? "68040MMU" : "68060MMU");
        case IDHW_OSVER:    return "3.2 (47.10)";
        case IDHW_EXECVER:  return "47.10";
        case IDHW_WBVER:    return "47.3";
        case IDHW_RAM:      return "256 MiB";
        case IDHW_FASTRAM:  return "240 MiB";
        case IDHW_GFXSYS:   return "Picasso96 RTG";
        case IDHW_AUDIOSYS: return "AHI";
        case IDHW_TCPIP:    return "bsdsocket.library";
        case IDHW_CPUCLOCK: return "100 MHz (JIT)";
        default:            return "Unknown";
    }
}

LONG c_IdAlert(ULONG code, const struct TagItem *tags) {
    (void)code; (void)tags;
    return 0;
}
LONG c_IdFunction(CONST_STRPTR libname, LONG offset, const struct TagItem *tags) {
    (void)libname; (void)offset; (void)tags;
    return 0;
}
void c_IdHardwareUpdate(void) {}

ULONG c_IdFormatString(CONST_STRPTR fmt, STRPTR buf, ULONG len, const struct TagItem *tags) {
    (void)tags;
    if (!fmt || !buf || !len) return 0;
    ULONG di = 0;
    for (ULONG si = 0; fmt[si] && di + 1 < len; si++) {
        if (fmt[si] == '$' && fmt[si + 1] == 'C') {
            const char *s = c_IdHardware(IDHW_CPU, NULL);
            while (*s && di + 1 < len) buf[di++] = *s++;
            si++;
        } else if (fmt[si] == '$' && fmt[si + 1] == 'F') {
            const char *s = c_IdHardware(IDHW_FPU, NULL);
            while (*s && di + 1 < len) buf[di++] = *s++;
            si++;
        } else if (fmt[si] == '$' && fmt[si + 1] == 'M') {
            const char *s = c_IdHardware(IDHW_MMU, NULL);
            while (*s && di + 1 < len) buf[di++] = *s++;
            si++;
        } else {
            buf[di++] = fmt[si];
        }
    }
    buf[di] = '\0';
    return di;
}

ULONG c_IdEstimateFormatSize(CONST_STRPTR fmt, const struct TagItem *tags) {
    (void)tags;
    return am_strlen(fmt) + 128;
}

AMINET_LIB_BASE_STUBS(id, id_init)
LVO_FN1(_id_expansion, c_IdExpansion,          "%a0")
LVO_FN2(_id_hardware,  c_IdHardware,           "%d0", "%a0")
LVO_FN2(_id_alert,     c_IdAlert,              "%d0", "%a0")
LVO_FN3(_id_function,  c_IdFunction,           "%a0", "%d0", "%a1")
LVO_FN2(_id_hwnum,     c_IdHardwareNum,        "%d0", "%a0")
LVO_FN0(_id_hwupd,     c_IdHardwareUpdate)
LVO_FN4(_id_fmtstr,    c_IdFormatString,       "%a0", "%a1", "%d0", "%a2")
LVO_FN2(_id_estfmt,    c_IdEstimateFormatSize, "%a0", "%a1")

static const ULONG g_id_functable[] __attribute__((used, section(".text.romtag"))) = {
    (ULONG)_id_open_entry, (ULONG)_id_close_entry, (ULONG)_id_expunge_entry, (ULONG)_id_extfunc_entry,
    (ULONG)_id_expansion, /* -30 */
    (ULONG)_id_hardware,  /* -36 */
    (ULONG)_id_alert,     /* -42 */
    (ULONG)_id_function,  /* -48 */
    (ULONG)_id_hwnum,     /* -54 */
    (ULONG)_id_hwupd,     /* -60 */
    (ULONG)_id_fmtstr,    /* -66 */
    (ULONG)_id_estfmt,    /* -72 */
    0xFFFFFFFFUL
};
AMINET_LIB_ROMTAG(id, "identify.library", "identify 43.1 (Clean-Room)", 43)
