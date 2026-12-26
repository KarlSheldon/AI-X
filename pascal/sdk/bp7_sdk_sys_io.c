/* Pascal SDK System, MMU, HighMem, DataTypes, Commodities, Locale, Keymap,
 * Devices, Printing, Scanning, USB (poseidon.library) & DriverKit (Wave 5). */
#include "bp7_sdk_common.h"

/* ==================== SystemExt / CPU / MMU / HighMem ==================== */
int32_t bp7_sys_query_cpu(uint32_t out_ptr) {
    if (!out_ptr) return -1;
#ifdef BP7_TARGET_POSIX
    return (int32_t)amiga_cpu_query((amiga_cpu_info_t *)(uintptr_t)out_ptr);
#else
    uint32_t *w = (uint32_t *)(uintptr_t)out_ptr;
    w[0] = 68060U; w[1] = 1U; w[2] = 1U; w[3] = 0U; w[4] = 0x80008000U;
    w[5] = 0U; w[6] = 0U; w[7] = 0U; w[8] = 0U;
    return 0;
#endif
}

int32_t bp7_sys_query_mem(uint32_t out_ptr) {
    if (!out_ptr) return -1;
#ifdef BP7_TARGET_POSIX
    return (int32_t)amiga_mem_query((amiga_mem_info_t *)(uintptr_t)out_ptr);
#else
    uint32_t *w = (uint32_t *)(uintptr_t)out_ptr;
    w[0] = bp7_amiga_avail_mem(0U);
    w[1] = bp7_amiga_avail_mem(4U);
    w[2] = 660U; w[3] = 640U; w[4] = 1U; w[5] = 0U;
    return 0;
#endif
}

void *bp7_mmu_open_lib(void) {
    static const uint8_t nm[] = { 11, 'm','m','u','.','l','i','b','r','a','r','y' };
    return (void *)(uintptr_t)bp7_amiga_open_lib(nm, 46U);
}

void *bp7_dt_open_lib(void) {
    static const uint8_t nm[] = { 17, 'd','a','t','a','t','y','p','e','s','.','l','i','b','r','a','r','y' };
    return (void *)(uintptr_t)bp7_amiga_open_lib(nm, 44U);
}

void *bp7_cx_open_lib(void) {
    static const uint8_t nm[] = { 19, 'c','o','m','m','o','d','i','t','i','e','s','.','l','i','b','r','a','r','y' };
    return (void *)(uintptr_t)bp7_amiga_open_lib(nm, 37U);
}

void *bp7_locale_open_lib(void) {
    static const uint8_t nm[] = { 14, 'l','o','c','a','l','e','.','l','i','b','r','a','r','y' };
    return (void *)(uintptr_t)bp7_amiga_open_lib(nm, 38U);
}

void *bp7_keymap_open_lib(void) {
    static const uint8_t nm[] = { 14, 'k','e','y','m','a','p','.','l','i','b','r','a','r','y' };
    return (void *)(uintptr_t)bp7_amiga_open_lib(nm, 37U);
}

void *bp7_exec_find_task(void) {
    uint32_t sb = bp7_amiga_sysbase();
    if (!sb) return NULL;
    uint32_t r[14]; bp7sdk_zero_regs(r);
    return (void *)(uintptr_t)bp7sdk_call_lvo(sb, -294, r);
}

void *bp7_exec_alloc_vec(uint32_t sz, uint32_t reqs) {
    uint32_t sb = bp7_amiga_sysbase();
    if (!sb) return NULL;
    uint32_t r[14]; bp7sdk_zero_regs(r);
    r[0] = sz; r[1] = reqs;
    return (void *)(uintptr_t)bp7sdk_call_lvo(sb, -684, r);
}

void bp7_exec_free_vec(uint32_t ptr) {
    uint32_t sb = bp7_amiga_sysbase();
    if (!sb || !ptr) return;
    uint32_t r[14]; bp7sdk_zero_regs(r);
    r[9] = ptr;
    (void)bp7sdk_call_lvo(sb, -690, r);
}

int32_t bp7_dt_probe_file(const uint8_t *path_sstr, uint32_t out_group_ptr) {
    char p[256]; bp7_sstr_to_cstr(path_sstr, p, sizeof(p));
#ifdef BP7_TARGET_POSIX
    amiga_dt_info_t info;
    int rc = amiga_dt_probe(p, &info);
    if (rc == 0 && out_group_ptr) *(uint32_t *)(uintptr_t)out_group_ptr = info.group_id;
    return (int32_t)rc;
#else
    (void)p;
    if (out_group_ptr) *(uint32_t *)(uintptr_t)out_group_ptr = 0U;
    return 0;
#endif
}

/* ==================== Printing (SYS_AMIGA_LVO op 34) ==================== */
int32_t bp7_prn_get_status(uint32_t out_ptr) {
    if (!out_ptr) return -1;
#ifdef BP7_TARGET_POSIX
    return (int32_t)amiga_printer_ctl(0, (void *)(uintptr_t)out_ptr);
#else
    uint8_t *b = (uint8_t *)(uintptr_t)out_ptr;
    for (int i = 0; i < 12; i++) b[i] = 0;
    b[6] = 1; /* copies = 1 */
    b[7] = 1; /* online = 1 */
    return 0;
#endif
}

int32_t bp7_prn_print_test(void) {
#ifdef BP7_TARGET_POSIX
    return (int32_t)amiga_printer_ctl(1, NULL);
#else
    return 0;
#endif
}

/* ==================== Scanning (SYS_AMIGA_LVO op 35) ==================== */
int32_t bp7_scan_get_status(uint32_t out_ptr) {
    if (!out_ptr) return -1;
#ifdef BP7_TARGET_POSIX
    return (int32_t)amiga_scanner_ctl(0, (void *)(uintptr_t)out_ptr);
#else
    uint8_t *b = (uint8_t *)(uintptr_t)out_ptr;
    for (int i = 0; i < 8; i++) b[i] = 0;
    b[4] = 0; b[5] = 150; /* dpi = 150 LE? keep host-safe via uint16_t */
    *(uint16_t *)(uintptr_t)(out_ptr + 4U) = 150U;
    return 0;
#endif
}

int32_t bp7_scan_preview_pixels(void) {
#ifdef BP7_TARGET_POSIX
    return (int32_t)amiga_scanner_ctl(1, NULL);
#else
    return 320 * 240;
#endif
}

/* ==================== USB / poseidon.library (SYS_AMIGA_LVO op 36) ==================== */
static uint32_t g_psd_base = 0;

void *bp7_usb_open_poseidon(void) {
    if (!g_psd_base) {
        static const uint8_t nm[] = { 16, 'p','o','s','e','i','d','o','n','.','l','i','b','r','a','r','y' };
        g_psd_base = bp7_amiga_open_lib(nm, 4U);
    }
    return (void *)(uintptr_t)g_psd_base;
}

int32_t bp7_usb_device_count(void) {
    (void)bp7_usb_open_poseidon();
    if (g_psd_base) {
        uint32_t r[14]; bp7sdk_zero_regs(r);
        return (int32_t)bp7sdk_call_lvo(g_psd_base, -30, r);
    }
#ifdef BP7_TARGET_POSIX
    return (int32_t)amiga_usb_enum(NULL, 0);
#else
    return 5;
#endif
}

uint32_t bp7_usb_device_ids(int32_t idx) {
    (void)bp7_usb_open_poseidon();
    if (g_psd_base) {
        uint32_t r[14]; bp7sdk_zero_regs(r);
        r[0] = (uint32_t)idx;
        return bp7sdk_call_lvo(g_psd_base, -36, r);
    }
    return 0U;
}

void bp7_usb_device_name(int32_t idx, uint8_t *out_sstr) {
    (void)bp7_usb_open_poseidon();
    if (g_psd_base) {
        uint32_t r[14]; bp7sdk_zero_regs(r);
        r[0] = (uint32_t)idx;
        const char *nm = (const char *)(uintptr_t)bp7sdk_call_lvo(g_psd_base, -42, r);
        bp7_sstr_from_cstr(out_sstr, 255, nm ? nm : "");
        return;
    }
    bp7_sstr_from_cstr(out_sstr, 255, "USB Device");
}

int32_t bp7_usb_enum_all(uint32_t out_ptr, int32_t max_devs) {
#ifdef BP7_TARGET_POSIX
    return (int32_t)amiga_usb_enum((void *)(uintptr_t)out_ptr, (unsigned long)max_devs);
#else
    (void)out_ptr; (void)max_devs;
    return bp7_usb_device_count();
#endif
}

/* ==================== DriverKit & Shared Library Metadata Helpers ==================== */
void bp7_drv_build_romtag(uint32_t out_ptr, uint32_t pri, uint32_t ver, uint32_t ntype) {
    if (!out_ptr) return;
    uint32_t *w = (uint32_t *)(uintptr_t)out_ptr;
    w[0] = 0x4AFC0000U; /* RTC_MATCHWORD */
    w[1] = out_ptr;     /* rt_MatchTag */
    w[2] = out_ptr + 26U;
    w[3] = ((ver & 0xFFU) << 16) | ((ntype & 0xFFU) << 8) | (pri & 0xFFU);
}

int32_t bp7_drv_io_reply(uint32_t err_code, uint32_t actual) {
    (void)actual;
    return (int32_t)err_code;
}
