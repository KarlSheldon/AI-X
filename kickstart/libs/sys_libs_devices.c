/* Clean-room AmigaOS 3.1/3.2 Devices, Resources, System Libraries & ReAction Classes (.extrom)
 * Covers:
 *   - Device I/O: timer, clipboard, console, printer, scsi/trackdisk/ramdrive/pcblk,
 *                 serial, parallel, input, keyboard, gameport, audio, amiganet
 *   - Resources:  battclock, battmem, misc, potgo, ciaa/ciab, disk, filesysres, card
 *   - Libraries:  expansion, lowlevel, nonvolatile, realtime, translator,
 *                 colorwheel NDK ABI wrappers, and 16 OS 3.2 ReAction/BOOPSI classes
 */
#include "k68_kernel.h"
#include "intuition/classusr.h"
#include "libraries/locale.h"
#include "libraries/keymap.h"
#include "devices/ahi_api.h"
#include "rtg/rtg_api.h"

/* ==================== Shared Clipboard Storage (clipboard.device + iffparse) ==================== */
#define CLIP_MAX_UNITS 4
#define CLIP_MAX_SIZE  16384U

static uint8_t *g_clip_buf[CLIP_MAX_UNITS];
static ULONG    g_clip_len[CLIP_MAX_UNITS];
static LONG     g_clip_id[CLIP_MAX_UNITS];

static void clip_ensure(int unit) {
    if (unit < 0 || unit >= CLIP_MAX_UNITS) return;
    if (!g_clip_buf[unit]) {
        g_clip_buf[unit] = (uint8_t *)exec_alloc_mem(CLIP_MAX_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    }
}

ULONG sys_clip_write(int unit, ULONG offset, const void *data, ULONG len) {
    if (unit < 0 || unit >= CLIP_MAX_UNITS || !data) return 0;
    clip_ensure(unit);
    if (!g_clip_buf[unit] || offset >= CLIP_MAX_SIZE) return 0;
    ULONG n = len;
    if (offset + n > CLIP_MAX_SIZE) n = CLIP_MAX_SIZE - offset;
    k68_memcpy(g_clip_buf[unit] + offset, data, n);
    if (offset + n > g_clip_len[unit]) g_clip_len[unit] = offset + n;
    g_clip_id[unit]++;
    return n;
}

ULONG sys_clip_read(int unit, ULONG offset, void *data, ULONG len) {
    if (unit < 0 || unit >= CLIP_MAX_UNITS || !data) return 0;
    clip_ensure(unit);
    if (!g_clip_buf[unit] || offset >= g_clip_len[unit]) return 0;
    ULONG n = len;
    if (offset + n > g_clip_len[unit]) n = g_clip_len[unit] - offset;
    k68_memcpy(data, g_clip_buf[unit] + offset, n);
    return n;
}

/* ==================== timer.device LVOs (-42..-66) ==================== */
void timer_AddTime(struct k68_timeval *dest, const struct k68_timeval *src) {
    if (!dest || !src) return;
    dest->tv_secs += src->tv_secs;
    dest->tv_micro += src->tv_micro;
    if (dest->tv_micro >= 1000000U) {
        dest->tv_secs++;
        dest->tv_micro -= 1000000U;
    }
}

void timer_SubTime(struct k68_timeval *dest, const struct k68_timeval *src) {
    if (!dest || !src) return;
    if (dest->tv_micro < src->tv_micro) {
        dest->tv_secs--;
        dest->tv_micro += 1000000U;
    }
    dest->tv_micro -= src->tv_micro;
    dest->tv_secs  -= src->tv_secs;
}

LONG timer_CmpTime(const struct k68_timeval *dest, const struct k68_timeval *src) {
    if (!dest || !src) return 0;
    if (dest->tv_secs < src->tv_secs) return 1;
    if (dest->tv_secs > src->tv_secs) return -1;
    if (dest->tv_micro < src->tv_micro) return 1;
    if (dest->tv_micro > src->tv_micro) return -1;
    return 0;
}

ULONG timer_ReadEClock(struct EClockVal *dest) {
    ULONG ms = pv_r32(KPV_RTC_BASE + 0x08);
    uint64_t ticks = (uint64_t)ms * 715U;
    if (dest) {
        dest->ev_hi = (ULONG)(ticks >> 32);
        dest->ev_lo = (ULONG)(ticks & 0xFFFFFFFFU);
    }
    return 715909U; /* NTSC Amiga E-clock Hz */
}

void timer_GetSysTime(struct k68_timeval *dest) {
    if (!dest) return;
    uint32_t unix_s = k68_rtc_now_sec();
    dest->tv_secs = (unix_s > 252460800U) ? (unix_s - 252460800U) : unix_s;
    dest->tv_micro = (pv_r32(KPV_RTC_BASE + 0x08) % 1000U) * 1000U;
}

/* ==================== console.device LVO (-48) ==================== */
LONG console_RawKeyConvert(APTR ie_p, STRPTR buf, LONG len, const struct KeyMap *km) {
    if (!ie_p || !buf || len <= 0) return 0;
    uint8_t *ie = (uint8_t *)ie_p;
    UWORD code = (UWORD)(((UWORD)ie[6] << 8) | ie[7]);
    UWORD qual = (UWORD)(((UWORD)ie[8] << 8) | ie[9]);
    return (LONG)MapRawKey(code, qual, buf, len, km);
}

/* ==================== Central Exec Device I/O Dispatcher ==================== */
static uint8_t g_ramdrive_buf[65536];

LONG sys_dev_dispatch(const char *devName, struct IORequest *ior) {
    if (!devName || !ior) return -1;
    ior->io_Error = 0;

    if (k68_stricmp(devName, "timer.device") == 0) {
        struct timerequest *tr = (struct timerequest *)ior;
        if (ior->io_Command == TR_GETSYSTIME) {
            timer_GetSysTime(&tr->tr_time);
            return 0;
        } else if (ior->io_Command == TR_SETSYSTIME) {
            return 0;
        } else if (ior->io_Command == TR_ADDREQUEST) {
            uint32_t ms = tr->tr_time.tv_secs * 1000U + tr->tr_time.tv_micro / 1000U;
            if (ms > 2000U) ms = 2000U;
            uint32_t st = pv_r32(KPV_RTC_BASE + 0x08);
            while ((pv_r32(KPV_RTC_BASE + 0x08) - st) < ms) { }
            return 0;
        }
        return 0;
    }

    struct IOStdReq *io = (struct IOStdReq *)ior;
    ULONG hi_off = (ior->io_Command == TD_READ64 || ior->io_Command == TD_WRITE64) ? io->io_Actual : 0U;
    io->io_Actual = 0;

    if (k68_stricmp(devName, "clipboard.device") == 0) {
        struct IOClipReq *cr = (struct IOClipReq *)ior;
        int unit = 0;
        if (ior->io_Command == CMD_WRITE) {
            io->io_Actual = sys_clip_write(unit, io->io_Offset, io->io_Data, io->io_Length);
            io->io_Offset += io->io_Actual;
            cr->io_ClipID = g_clip_id[unit];
            return 0;
        } else if (ior->io_Command == CMD_READ) {
            io->io_Actual = sys_clip_read(unit, io->io_Offset, io->io_Data, io->io_Length);
            io->io_Offset += io->io_Actual;
            return 0;
        } else if (ior->io_Command == CMD_UPDATE || ior->io_Command == CMD_CLEAR) {
            if (ior->io_Command == CMD_CLEAR) g_clip_len[unit] = 0;
            return 0;
        } else if (ior->io_Command == CBD_CURRENTREADID || ior->io_Command == CBD_CURRENTWRITEID) {
            cr->io_ClipID = g_clip_id[unit];
            return 0;
        }
        return 0;
    }

    if (k68_stricmp(devName, "console.device") == 0) {
        if (ior->io_Command == CMD_WRITE && io->io_Data) {
            const char *s = (const char *)io->io_Data;
            for (ULONG i = 0; i < io->io_Length; i++) kcon_putc(s[i]);
            io->io_Actual = io->io_Length;
            return 0;
        } else if (ior->io_Command == CMD_READ && io->io_Data) {
            char *d = (char *)io->io_Data;
            ULONG n = 0;
            while (n < io->io_Length) {
                int c = kcon_try_getc();
                if (c < 0) break;
                d[n++] = (char)c;
            }
            io->io_Actual = n;
            return 0;
        }
        return 0;
    }

    if (k68_stricmp(devName, "printer.device") == 0) {
        if (ior->io_Command == CMD_RESET) {
            char st[96];
            return prn_reset(st, sizeof(st));
        } else if ((ior->io_Command == CMD_WRITE || ior->io_Command == PRD_RAWWRITE) && io->io_Data) {
            char msg[160];
            int rc = prn_write_job(NULL, (const uint8_t *)io->io_Data, io->io_Length, msg, sizeof(msg));
            io->io_Actual = (rc == 0) ? io->io_Length : 0;
            return rc;
        }
        return 0;
    }

    if (k68_stricmp(devName, "ramdrive.device") == 0) {
        extern int hmem_rad_unit0_rw(bool is_write, uint64_t byte_off, void *buf, uint32_t len, uint32_t *out_done);
        if ((ior->io_Command == CMD_READ || ior->io_Command == CMD_WRITE ||
             ior->io_Command == TD_READ64 || ior->io_Command == TD_WRITE64) && io->io_Data) {
            bool wr = (ior->io_Command == CMD_WRITE || ior->io_Command == TD_WRITE64);
            uint64_t off64 = io->io_Offset;
            if (ior->io_Command == TD_READ64 || ior->io_Command == TD_WRITE64) {
                off64 |= ((uint64_t)io->io_Actual << 32);
            }
            uint32_t done = 0;
            if (hmem_rad_unit0_rw(wr, off64, io->io_Data, io->io_Length, &done) == 0) {
                io->io_Actual = done;
                return 0;
            }
        }
        if (ior->io_Command == CMD_READ && io->io_Data && io->io_Offset < sizeof(g_ramdrive_buf)) {
            ULONG n = io->io_Length;
            if (io->io_Offset + n > sizeof(g_ramdrive_buf)) n = sizeof(g_ramdrive_buf) - io->io_Offset;
            k68_memcpy(io->io_Data, g_ramdrive_buf + io->io_Offset, n);
            io->io_Actual = n;
        } else if (ior->io_Command == CMD_WRITE && io->io_Data && io->io_Offset < sizeof(g_ramdrive_buf)) {
            ULONG n = io->io_Length;
            if (io->io_Offset + n > sizeof(g_ramdrive_buf)) n = sizeof(g_ramdrive_buf) - io->io_Offset;
            k68_memcpy(g_ramdrive_buf + io->io_Offset, io->io_Data, n);
            io->io_Actual = n;
        }
        return 0;
    }

    if (k68_stricmp(devName, "scsi.device") == 0 ||
        k68_stricmp(devName, "pcblk.device") == 0 ||
        k68_stricmp(devName, "trackdisk.device") == 0) {
        k68_disk_t *dk = k68_blk_get(0);
        if (ior->io_Command == TD_GETGEOMETRY && io->io_Data && dk) {
            uint8_t *g = (uint8_t *)io->io_Data;
            k68_memset(g, 0, 32);
            fs_wr32be(g + 0, dk->sector_size ? dk->sector_size : 512U);
            fs_wr32be(g + 4, (uint32_t)dk->total_sectors);
            fs_wr32be(g + 8, (uint32_t)(dk->total_sectors / 64ULL));
            fs_wr32be(g + 12, 64U);
            fs_wr32be(g + 16, 1U);
            fs_wr32be(g + 20, 64U);
            io->io_Actual = 32;
            return 0;
        } else if (ior->io_Command == NSCMD_DEVICEQUERY && io->io_Data) {
            static const UWORD cmds[] = { CMD_READ, CMD_WRITE, TD_GETGEOMETRY, TD_READ64, TD_WRITE64, NSCMD_DEVICEQUERY, 0 };
            uint8_t *q = (uint8_t *)io->io_Data;
            fs_wr32be(q + 0, 0);
            fs_wr32be(q + 4, 16);
            q[8] = 0; q[9] = 5; /* NSDEVTYPE_TRACKDISK */
            fs_wr32be(q + 12, (uint32_t)(uintptr_t)cmds);
            io->io_Actual = 16;
            return 0;
        } else if ((ior->io_Command == CMD_READ || ior->io_Command == TD_READ64) && io->io_Data && dk) {
            uint64_t lba = (((uint64_t)hi_off << 32) | io->io_Offset) / 512ULL;
            uint32_t secs = io->io_Length / 512U;
            if (secs > 0 && dk->bdev.read(&dk->bdev, lba, secs, io->io_Data) == 0) {
                io->io_Actual = secs * 512U;
                return 0;
            }
            ior->io_Error = -1;
            return -1;
        }
        return 0;
    }

    if (k68_stricmp(devName, "ahi.device") == 0) {
        return ahi_dev_dispatch(ior);
    }

    if (k68_stricmp(devName, "midi.device") == 0) {
        extern LONG midi_dev_dispatch(struct IORequest *ior);
        return midi_dev_dispatch(ior);
    }
    if (k68_stricmp(devName, "scanner.device") == 0) {
        extern LONG scanner_dev_dispatch(struct IORequest *ior);
        return scanner_dev_dispatch(ior);
    }

    if (k68_stricmp(devName, "audio.device") == 0) {
        if (ior->io_Command == CMD_WRITE && io->io_Data && io->io_Length > 0) {
            const signed char *s8 = (const signed char *)io->io_Data;
            ULONG len = io->io_Length;
            if (len > 65536U) len = 65536U;
            UBYTE *u8 = (UBYTE *)k68_malloc(len);
            if (u8) {
                for (ULONG i = 0; i < len; i++) u8[i] = (UBYTE)((int)s8[i] + 128);
                /* Classic IOAudio period (UWORD at offset 54) -> PAL clock / period */
                UWORD period = 0;
                if (ior->io_Message.mn_Length >= 56) {
                    const UBYTE *raw = (const UBYTE *)ior;
                    period = (UWORD)(((UWORD)raw[54] << 8) | raw[55]);
                }
                ULONG rate = (period >= 74 && period <= 886) ? (3546895U / (ULONG)period) : 11025U;
                if (rate < 4000U) rate = 4000U;
                if (rate > 48000U) rate = 48000U;
                pv_w32(KPV_AUD_BASE + 0x04, rate);
                pv_w32(KPV_AUD_BASE + 0x08, (1U << 8) | 8U);
                pv_w32(KPV_AUD_BASE + 0x00, 1);
                pv_w32(KPV_AUD_BASE + 0x0C, k68_pv_buf_to_pa(u8));
                pv_w32(KPV_AUD_BASE + 0x10, len);
                pv_w32(KPV_AUD_BASE + 0x00, 2);
                pv_w32(KPV_AUD_BASE + 0x00, 3);
                k68_free(u8);
            }
            io->io_Actual = io->io_Length;
            return 0;
        } else if (ior->io_Command == CMD_STOP || ior->io_Command == CMD_FLUSH || ior->io_Command == CMD_RESET) {
            pv_w32(KPV_AUD_BASE + 0x00, 4);
            return 0;
        }
        return 0;
    }

    if (ior->io_Command == CMD_WRITE) io->io_Actual = io->io_Length;
    return 0;
}

/* ==================== Resources ==================== */
static uint8_t g_battmem_store[32];
static uint32_t g_potgo_bits = 0xFFFFU;
static char *g_misc_owners[4] = { NULL, NULL, NULL, NULL };
static ULONG g_battclock_offset = 0;
static struct FileSysResource g_fsr;

void  bc_ResetBattClock(void) { g_battclock_offset = 0; }
ULONG bc_ReadBattClock(void) {
    uint32_t u = k68_rtc_now_sec();
    ULONG am = (u > 252460800U) ? (u - 252460800U) : u;
    return am + g_battclock_offset;
}
void  bc_WriteBattClock(ULONG secs) {
    uint32_t u = k68_rtc_now_sec();
    ULONG am = (u > 252460800U) ? (u - 252460800U) : u;
    g_battclock_offset = secs - am;
}

void bm_ObtainSemaphore(void)  { }
void bm_ReleaseSemaphore(void) { }
ULONG bm_ReadBattMem(APTR buf, ULONG offset, ULONG len) {
    if (!buf) return 1;
    uint8_t *d = (uint8_t *)buf;
    ULONG nbytes = (len + 7U) / 8U;
    ULONG b0 = offset / 8U;
    for (ULONG i = 0; i < nbytes; i++) {
        d[i] = (b0 + i < sizeof(g_battmem_store)) ? g_battmem_store[b0 + i] : 0;
    }
    return 0;
}
ULONG bm_WriteBattMem(CONST_APTR buf, ULONG offset, ULONG len) {
    if (!buf) return 1;
    const uint8_t *s = (const uint8_t *)buf;
    ULONG nbytes = (len + 7U) / 8U;
    ULONG b0 = offset / 8U;
    for (ULONG i = 0; i < nbytes; i++) {
        if (b0 + i < sizeof(g_battmem_store)) g_battmem_store[b0 + i] = s[i];
    }
    return 0;
}

char *misc_AllocMiscResource(ULONG unitNum, const char *name) {
    if (unitNum >= 4) return (char *)"INVALID";
    if (g_misc_owners[unitNum]) return g_misc_owners[unitNum];
    g_misc_owners[unitNum] = (char *)(name ? name : "owner");
    return NULL;
}
void misc_FreeMiscResource(ULONG unitNum) {
    if (unitNum < 4) g_misc_owners[unitNum] = NULL;
}

UWORD potgo_AllocPotBits(ULONG bits) { return (UWORD)(bits & 0xFFFFU); }
void  potgo_FreePotBits(ULONG bits)  { (void)bits; }
void  potgo_WritePotgo(ULONG word, ULONG mask) { g_potgo_bits = (g_potgo_bits & ~mask) | (word & mask); }

APTR  cia_AddICRVector(LONG icrBit, APTR interrupt) { (void)icrBit; (void)interrupt; return NULL; }
void  cia_RemICRVector(LONG icrBit, APTR interrupt) { (void)icrBit; (void)interrupt; }
WORD  cia_AbleICR(LONG mask) { (void)mask; return 0; }
WORD  cia_SetICR(LONG mask)  { (void)mask; return 0; }

BOOL  disk_AllocUnit(LONG unitNum) { (void)unitNum; return TRUE; }
void  disk_FreeUnit(LONG unitNum)  { (void)unitNum; }
APTR  disk_GetUnit(APTR uptr)      { return uptr; }
void  disk_GiveUnit(void)          { }
LONG  disk_GetUnitID(LONG unitNum) { (void)unitNum; return 0; } /* DRT_AMIGA */
LONG  disk_ReadUnitID(LONG unitNum){ (void)unitNum; return 0; }

struct FileSysResource *sys_get_filesysres(void) {
    if (!g_fsr.fsr_Creator) {
        g_fsr.fsr_Node.ln_Type = NT_RESOURCE;
        g_fsr.fsr_Node.ln_Name = "filesysres.resource";
        g_fsr.fsr_Creator = "AmigaOS68k Clean-Room ROM 40.68";
        exec_new_list(&g_fsr.fsr_FileSysEntries, NT_RESOURCE);
    }
    return &g_fsr;
}

ULONG card_OwnCard(APTR handle) { (void)handle; return 1; } /* no card */
void  card_ReleaseCard(APTR handle, ULONG flags) { (void)handle; (void)flags; }
APTR  card_GetCardMap(void) { return NULL; }
ULONG card_IfAmigaXIP(APTR handle) { (void)handle; return 0; }

/* ==================== expansion.library v40.2 ==================== */
#define MAX_CONFIG_DEVS 8
static uint8_t *g_cfgdevs[MAX_CONFIG_DEVS];
static int g_cfgdev_cnt = 0;
static APTR g_cur_binding = NULL;

APTR exp_AllocConfigDev(void) {
    return exec_alloc_mem(68, MEMF_PUBLIC | MEMF_CLEAR);
}
void exp_FreeConfigDev(APTR cd) {
    if (cd) exec_free_mem(cd, 68);
}
void exp_AddConfigDev(APTR cd) {
    if (cd && g_cfgdev_cnt < MAX_CONFIG_DEVS) g_cfgdevs[g_cfgdev_cnt++] = (uint8_t *)cd;
}
APTR exp_FindConfigDev(APTR oldcd, LONG man, LONG prod) {
    int start = 0;
    if (oldcd) {
        for (int i = 0; i < g_cfgdev_cnt; i++) {
            if (g_cfgdevs[i] == (uint8_t *)oldcd) { start = i + 1; break; }
        }
    }
    for (int i = start; i < g_cfgdev_cnt; i++) {
        uint8_t *cd = g_cfgdevs[i];
        LONG cm = (LONG)(((UWORD)cd[18] << 8) | cd[19]);
        LONG cp = (LONG)cd[17];
        if ((man < 0 || cm == man) && (prod < 0 || cp == prod)) return cd;
    }
    return NULL;
}
APTR exp_MakeDosNode(const ULONG *parm) {
    (void)parm;
    return exec_alloc_mem(44, MEMF_PUBLIC | MEMF_CLEAR);
}
BOOL exp_AddDosNode(LONG pri, ULONG flags, APTR node) { (void)pri; (void)flags; (void)node; return TRUE; }
ULONG exp_GetCurrentBinding(APTR cb, ULONG sz) {
    if (cb && g_cur_binding && sz > 0) k68_memcpy(cb, g_cur_binding, sz < 16 ? sz : 16);
    return sz;
}
void exp_SetCurrentBinding(APTR cb, ULONG sz) {
    (void)sz;
    g_cur_binding = cb;
}

/* ==================== lowlevel.library v40.1 ==================== */
static ULONG g_ll_last_ms = 0;
ULONG ll_ReadJoyPort(ULONG port) { (void)port; return 0; } /* JP_TYPE_NOTAVAIL */
UBYTE ll_GetLanguageSelection(void) { return 1; } /* LANG_ENGLISH */
ULONG ll_GetKey(void) { return 0xFFFFFFFFU; }
void  ll_QueryKeys(APTR queryArr, ULONG arrSize) { if (queryArr && arrSize) k68_memset(queryArr, 0, arrSize * 4U); }
ULONG ll_ElapsedTime(struct EClockVal *ctx) {
    ULONG now = pv_r32(KPV_RTC_BASE + 0x08);
    ULONG diff = now - g_ll_last_ms;
    g_ll_last_ms = now;
    if (ctx) { ctx->ev_hi = 0; ctx->ev_lo = diff * 715U; }
    return (ULONG)((diff * 65536ULL) / 1000ULL);
}
ULONG ll_SystemControlA(const struct TagItem *tags) { (void)tags; return 0; }
APTR  ll_AddTimerInt(APTR intRoutine, APTR intData) { (void)intRoutine; (void)intData; return NULL; }
void  ll_RemTimerInt(APTR h) { (void)h; }
void  ll_StartTimerInt(APTR h, ULONG timeInterval, BOOL continuous) { (void)h; (void)timeInterval; (void)continuous; }
void  ll_StopTimerInt(APTR h) { (void)h; }
APTR  ll_AddKBInt(APTR r, APTR d) { (void)r; (void)d; return NULL; }
void  ll_RemKBInt(APTR h) { (void)h; }
APTR  ll_AddVBlankInt(APTR r, APTR d) { (void)r; (void)d; return NULL; }
void  ll_RemVBlankInt(APTR h) { (void)h; }

/* ==================== nonvolatile.library v40.1 (backed by ENVARC:NV/) ==================== */
static void nv_build_path(const char *app, const char *item, char *out, size_t sz) {
    k68_snprintf(out, sz, "ENVARC:NV/%s_%s.nv", app ? app : "app", item ? item : "item");
}
APTR nv_GetCopyNV(const char *app, const char *item, BOOL killReq) {
    (void)killReq;
    char path[160]; nv_build_path(app, item, path, sizeof(path));
    fs_stat_t st;
    if (vfs_stat(path, &st) != 0 || st.size == 0 || st.size > 65536U) return NULL;
    APTR buf = exec_alloc_vec((ULONG)st.size + 1U, MEMF_PUBLIC | MEMF_CLEAR);
    if (!buf) return NULL;
    uint32_t rd = 0;
    if (vfs_read_all(path, buf, (uint32_t)st.size, &rd) != 0) {
        exec_free_vec(buf);
        return NULL;
    }
    return buf;
}
void nv_FreeNVData(APTR data) { if (data) exec_free_vec(data); }
UWORD nv_StoreNV(const char *app, const char *item, CONST_APTR data, ULONG len, BOOL killReq) {
    (void)killReq;
    if (!app || !item || !data) return 1; /* NVERR_BADNAME */
    fs_stat_t st;
    if (vfs_stat("ENVARC:NV", &st) != 0) (void)vfs_mkdir("ENVARC:NV");
    char path[160]; nv_build_path(app, item, path, sizeof(path));
    return (vfs_write_all(path, data, len * 10U) == 0) ? 0 : 3; /* length in 10-byte units per NDK */
}
BOOL nv_DeleteNV(const char *app, const char *item, BOOL killReq) {
    (void)killReq;
    char path[160]; nv_build_path(app, item, path, sizeof(path));
    return vfs_unlink(path) == 0;
}
APTR nv_GetNVInfo(BOOL killReq) {
    (void)killReq;
    ULONG *info = (ULONG *)exec_alloc_vec(8, MEMF_PUBLIC | MEMF_CLEAR);
    if (info) { info[0] = 65536U; info[1] = 32768U; }
    return info;
}
APTR nv_GetNVList(const char *app, BOOL killReq) { (void)app; (void)killReq; return NULL; }
BOOL nv_SetNVProtection(const char *app, const char *item, LONG mask, BOOL killReq) { (void)app; (void)item; (void)mask; (void)killReq; return TRUE; }

/* ==================== realtime.library v40.2 ==================== */
static ULONG g_rt_lock_token = 1;
APTR rt_LockRealTime(ULONG lockType) { (void)lockType; return &g_rt_lock_token; }
void rt_UnlockRealTime(APTR lock)   { (void)lock; }
APTR rt_CreatePlayerA(const struct TagItem *tags) { (void)tags; return exec_alloc_mem(32, MEMF_PUBLIC | MEMF_CLEAR); }
void rt_DeletePlayer(APTR player)   { if (player) exec_free_mem(player, 32); }
BOOL rt_SetPlayerAttrsA(APTR player, const struct TagItem *tags) { (void)player; (void)tags; return TRUE; }
LONG rt_SetConductorState(APTR player, ULONG state, LONG time) { (void)player; (void)state; (void)time; return 0; }
APTR rt_NextConductor(APTR prev)    { (void)prev; return NULL; }
APTR rt_FindConductor(const char *name) { (void)name; return NULL; }
ULONG rt_GetPlayerAttrsA(APTR player, const struct TagItem *tags) { (void)player; (void)tags; return 0; }

/* ==================== translator.library v43.1 ==================== */
LONG trans_Translate(const char *in, LONG inlen, STRPTR out, LONG outlen) {
    if (!in || !out || outlen <= 1) return -1;
    if (inlen <= 0) inlen = (LONG)k68_strlen(in);
    LONG o = 0;
    for (LONG i = 0; i < inlen && o + 4 < outlen; i++) {
        char c = in[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if (c == ' ') { out[o++] = ' '; }
        else if (c == 'a') { out[o++] = 'A'; out[o++] = 'E'; }
        else if (c == 'e') { out[o++] = 'E'; out[o++] = 'H'; }
        else if (c == 'i') { out[o++] = 'I'; out[o++] = 'H'; }
        else if (c == 'o') { out[o++] = 'O'; out[o++] = 'H'; }
        else if (c == 'u') { out[o++] = 'U'; out[o++] = 'H'; }
        else if (c >= 'b' && c <= 'z') { out[o++] = (char)(c - 32); }
    }
    out[o] = '\0';
    return 0; /* success */
}

/* ==================== colorwheel.library NDK ABI Adapters ==================== */
void cw_ConvertHSBToRGB_lvo(const struct ColorWheelHSB *hsb, struct ColorWheelRGB *rgb) {
    if (!hsb || !rgb) return;
    ULONG h = (ULONG)(((uint64_t)hsb->cw_Hue * 360ULL) >> 32);
    ULONG s = hsb->cw_Saturation >> 24;
    ULONG b = hsb->cw_Brightness >> 24;
    ULONG packed = ConvertHSBToRGB(h, s, b);
    rgb->cw_Red   = ((packed >> 16) & 0xFFU) * 0x01010101U;
    rgb->cw_Green = ((packed >> 8)  & 0xFFU) * 0x01010101U;
    rgb->cw_Blue  = (packed & 0xFFU) * 0x01010101U;
}

void cw_ConvertRGBToHSB_lvo(const struct ColorWheelRGB *rgb, struct ColorWheelHSB *hsb) {
    if (!rgb || !hsb) return;
    ULONG packed = 0xFF000000U | ((rgb->cw_Red >> 24) << 16) | ((rgb->cw_Green >> 24) << 8) | (rgb->cw_Blue >> 24);
    ULONG h = 0, s = 0, b = 0;
    ConvertRGBToHSB(packed, &h, &s, &b);
    hsb->cw_Hue        = (ULONG)(((uint64_t)(h % 360U) << 32) / 360ULL);
    hsb->cw_Saturation = s * 0x01010101U;
    hsb->cw_Brightness = b * 0x01010101U;
}

/* ==================== OS 3.2 ReAction / BOOPSI Class Libraries ==================== */
static struct IClass *g_reaction_classes[16];
static const char *const g_reaction_names[16] = {
    "window.class",
    "requester.class",
    "gadgets/layout.gadget",
    "gadgets/button.gadget",
    "gadgets/string.gadget",
    "gadgets/checkbox.gadget",
    "gadgets/chooser.gadget",
    "gadgets/listbrowser.gadget",
    "gadgets/integer.gadget",
    "gadgets/clicktab.gadget",
    "gadgets/scroller.gadget",
    "gadgets/slider.gadget",
    "images/bevel.image",
    "images/label.image",
    "images/bitmap.image",
    "images/penmap.image",
};

struct IClass *reaction_get_class(int idx) {
    if (idx < 0 || idx >= 16) return NULL;
    if (!g_reaction_classes[idx]) {
        g_reaction_classes[idx] = MakeClass((ClassID)g_reaction_names[idx], "rootclass", NULL, 32, 0);
        if (g_reaction_classes[idx]) AddClass(g_reaction_classes[idx]);
    }
    return g_reaction_classes[idx];
}

struct IClass *rx_get_window(void)      { return reaction_get_class(0); }
struct IClass *rx_get_requester(void)   { return reaction_get_class(1); }
struct IClass *rx_get_layout(void)      { return reaction_get_class(2); }
struct IClass *rx_get_button(void)      { return reaction_get_class(3); }
struct IClass *rx_get_string(void)      { return reaction_get_class(4); }
struct IClass *rx_get_checkbox(void)    { return reaction_get_class(5); }
struct IClass *rx_get_chooser(void)     { return reaction_get_class(6); }
struct IClass *rx_get_listbrowser(void) { return reaction_get_class(7); }
struct IClass *rx_get_integer(void)     { return reaction_get_class(8); }
struct IClass *rx_get_clicktab(void)    { return reaction_get_class(9); }
struct IClass *rx_get_scroller(void)    { return reaction_get_class(10); }
struct IClass *rx_get_slider(void)      { return reaction_get_class(11); }
struct IClass *rx_get_bevel(void)       { return reaction_get_class(12); }
struct IClass *rx_get_label(void)       { return reaction_get_class(13); }
struct IClass *rx_get_bitmap(void)      { return reaction_get_class(14); }
struct IClass *rx_get_penmap(void)      { return reaction_get_class(15); }

void sys_libs_register_all(void) {
    /* Seed default Autoconfig expansion device (AmigaOS68k Virtual PCI Bridge) */
    uint8_t *cd = (uint8_t *)exp_AllocConfigDev();
    if (cd) {
        cd[17] = 1;       /* er_Product */
        cd[18] = 0x07;    /* er_Manufacturer = 2011 (0x07DB) */
        cd[19] = 0xDB;
        exp_AddConfigDev(cd);
    }
    /* Register PicassoIV Zorro III RTG board (Village Tronic: Manuf 2167, Prod 24, 16 MiB VRAM) */
    uint8_t *piv = (uint8_t *)exp_AllocConfigDev();
    if (piv) {
        piv[16] = 0x80;   /* er_Type = ERT_ZORROIII */
        piv[17] = (uint8_t)PICASSOIV_PROD_ID;
        piv[18] = (uint8_t)(PICASSOIV_MANUF_ID >> 8);
        piv[19] = (uint8_t)(PICASSOIV_MANUF_ID & 0xFF);
        fs_wr32be(piv + 32, PICASSOIV_VRAM_BASE);
        fs_wr32be(piv + 36, PICASSOIV_VRAM_SIZE);
        exp_AddConfigDev(piv);
    }
    rtg_seed_picasso_modes();
#ifdef PFS3_FREESTANDING
    {
        extern void intuition_register_base_classes(void);
        intuition_register_base_classes();
    }
#endif
    /* Pre-register all 16 OS 3.2 ReAction/BOOPSI class libraries */
    for (int i = 0; i < 16; i++) {
        exec_register_library(g_reaction_names[i], 47, 10, g_reaction_names[i], NULL, 60);
        (void)reaction_get_class(i);
    }
#ifdef PFS3_FREESTANDING
    mui_init();
#endif
}
