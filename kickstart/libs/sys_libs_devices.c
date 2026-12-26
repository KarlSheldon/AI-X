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
#include "devices/narrator_synth.h"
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
        } else if (ior->io_Command == 10U /* PRD_PRTCOMMAND */ || ior->io_Command == 11U /* PRD_DUMPRPORT */) {
            io->io_Actual = 0;
            return 0;
        } else if (ior->io_Command == 12U /* PRD_QUERY */) {
            if (io->io_Data && io->io_Length >= 2U) {
                uint8_t *q = (uint8_t *)io->io_Data;
                q[0] = 0; q[1] = 0; /* parallel printer ready, online */
                io->io_Actual = 2;
            }
            return 0;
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
                off64 |= ((uint64_t)hi_off << 32);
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

    if (k68_stricmp(devName, "trackfile.device") == 0) {
        static ULONG g_tf_motor[8];
        static ULONG g_tf_chgnum[8];
        int unit = (int)(uintptr_t)ior->io_Unit;
        if (unit < 0 || unit >= 8) unit = 0;
        switch (ior->io_Command) {
            case CMD_READ:
                if (io->io_Data && io->io_Offset < sizeof(g_ramdrive_buf)) {
                    ULONG n = io->io_Length;
                    if (io->io_Offset + n > sizeof(g_ramdrive_buf)) n = sizeof(g_ramdrive_buf) - io->io_Offset;
                    k68_memcpy(io->io_Data, g_ramdrive_buf + io->io_Offset, n);
                    io->io_Actual = n;
                } else { io->io_Actual = 0; }
                return 0;
            case CMD_WRITE:
            case 11U /* TD_FORMAT */:
                if (io->io_Data && io->io_Offset < sizeof(g_ramdrive_buf)) {
                    ULONG n = io->io_Length;
                    if (io->io_Offset + n > sizeof(g_ramdrive_buf)) n = sizeof(g_ramdrive_buf) - io->io_Offset;
                    k68_memcpy(g_ramdrive_buf + io->io_Offset, io->io_Data, n);
                    io->io_Actual = n;
                } else { io->io_Actual = 0; }
                return 0;
            case 9U /* TD_MOTOR */:
                io->io_Actual = g_tf_motor[unit];
                g_tf_motor[unit] = io->io_Length ? 1U : 0U;
                return 0;
            case 13U /* TD_CHANGENUM */:
                io->io_Actual = g_tf_chgnum[unit];
                return 0;
            case 14U /* TD_CHANGESTATE */:
                io->io_Actual = 0U; /* disk present if inserted */
                return 0;
            case 15U /* TD_PROTSTATUS */:
                io->io_Actual = 0U; /* writable */
                return 0;
            case TD_GETGEOMETRY:
                if (io->io_Data) {
                    uint8_t *g = (uint8_t *)io->io_Data;
                    k68_memset(g, 0, 32);
                    fs_wr32be(g + 0, 512U);   /* dg_SectorSize */
                    fs_wr32be(g + 4, 1760U);  /* dg_TotalSectors (880 KiB DD ADF) */
                    fs_wr32be(g + 8, 80U);    /* dg_Cylinders */
                    fs_wr32be(g + 12, 22U);   /* dg_CylSectors */
                    fs_wr32be(g + 16, 2U);    /* dg_Heads */
                    fs_wr32be(g + 20, 11U);   /* dg_TrackSectors */
                    io->io_Actual = 32;
                }
                return 0;
            case CMD_UPDATE:
            case CMD_CLEAR:
            default:
                io->io_Actual = 0;
                return 0;
        }
    }

    if (k68_stricmp(devName, "scsi.device") == 0 ||
        k68_stricmp(devName, "pcblk.device") == 0 ||
        k68_stricmp(devName, "trackdisk.device") == 0) {
        static ULONG g_td_motor[8];
        int unit = (int)(uintptr_t)ior->io_Unit;
        k68_disk_t *dk = k68_blk_get(unit);
        if (!dk) dk = k68_blk_get(0);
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
            static const UWORD cmds[] = {
                CMD_READ, CMD_WRITE,
                9U /* TD_MOTOR */, 11U /* TD_FORMAT */, 13U /* TD_CHANGENUM */, 14U /* TD_CHANGESTATE */,
                15U /* TD_PROTSTATUS */, 18U /* TD_GETDRIVETYPE */, 19U /* TD_GETNUMTRACKS */, TD_GETGEOMETRY,
                TD_READ64, TD_WRITE64, 28U /* HD_SCSICMD */, NSCMD_DEVICEQUERY, 0
            };
            uint8_t *q = (uint8_t *)io->io_Data;
            fs_wr32be(q + 0, 0);
            fs_wr32be(q + 4, 16);
            q[8] = 0; q[9] = 5; /* NSDEVTYPE_TRACKDISK */
            fs_wr32be(q + 12, (uint32_t)(uintptr_t)cmds);
            io->io_Actual = 16;
            return 0;
        } else if (ior->io_Command == 9U /* TD_MOTOR */) {
            int ui = (unit >= 0 && unit < 8) ? unit : 0;
            io->io_Actual = g_td_motor[ui];
            g_td_motor[ui] = io->io_Length ? 1U : 0U;
            return 0;
        } else if (ior->io_Command == 13U /* TD_CHANGENUM */) {
            io->io_Actual = 1;
            return 0;
        } else if (ior->io_Command == 14U /* TD_CHANGESTATE */) {
            io->io_Actual = dk ? 0U : 1U; /* 0 = disk present */
            return 0;
        } else if (ior->io_Command == 15U /* TD_PROTSTATUS */) {
            io->io_Actual = 0; /* writable */
            return 0;
        } else if (ior->io_Command == 18U /* TD_GETDRIVETYPE */) {
            io->io_Actual = 1; /* DRIVE3_5 */
            return 0;
        } else if (ior->io_Command == 19U /* TD_GETNUMTRACKS */) {
            io->io_Actual = dk ? (ULONG)(dk->total_sectors / 64ULL) : 0U;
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
        } else if ((ior->io_Command == CMD_WRITE || ior->io_Command == TD_WRITE64 ||
                    ior->io_Command == 11U /* TD_FORMAT */) && io->io_Data && dk) {
            uint64_t lba = (((uint64_t)hi_off << 32) | io->io_Offset) / 512ULL;
            uint32_t secs = io->io_Length / 512U;
            if (secs > 0 && dk->bdev.write && dk->bdev.write(&dk->bdev, lba, secs, io->io_Data) == 0) {
                io->io_Actual = secs * 512U;
                return 0;
            }
            ior->io_Error = -1;
            return -1;
        } else if (ior->io_Command == 28U /* HD_SCSICMD */ && io->io_Data && dk) {
            uint8_t *sc = (uint8_t *)io->io_Data;
            uint8_t *sdata = (uint8_t *)(uintptr_t)fs_rd32be(sc + 0);
            uint32_t slen = fs_rd32be(sc + 4);
            const uint8_t *cdb = (const uint8_t *)(uintptr_t)fs_rd32be(sc + 12);
            uint16_t clen = fs_rd16be(sc + 16);
            fs_wr32be(sc + 8, 0);
            fs_wr16be(sc + 18, clen);
            sc[21] = 0; /* scsi_Status = GOOD */
            if (!cdb || clen == 0) { ior->io_Error = 45; return 45; }
            uint8_t op = cdb[0];
            if (op == 0x00U) { /* TEST UNIT READY */
                io->io_Actual = sizeof(uint32_t) * 7U;
                return 0;
            } else if (op == 0x12U && sdata && slen >= 36U) { /* INQUIRY */
                k68_memset(sdata, 0, 36);
                sdata[0] = 0x00; /* direct-access block device */
                sdata[2] = 0x02; /* SCSI-2 */
                sdata[3] = 0x02;
                sdata[4] = 31;
                k68_memcpy(sdata + 8,  "AMIGA68K", 8);
                k68_memcpy(sdata + 16, "VIRTUAL SCSI HD ", 16);
                k68_memcpy(sdata + 32, "4710", 4);
                fs_wr32be(sc + 8, 36);
                io->io_Actual = 36;
                return 0;
            } else if (op == 0x25U && sdata && slen >= 8U) { /* READ CAPACITY */
                uint32_t last_lba = dk->total_sectors ? (uint32_t)(dk->total_sectors - 1ULL) : 0U;
                uint32_t blk_sz = dk->sector_size ? dk->sector_size : 512U;
                fs_wr32be(sdata + 0, last_lba);
                fs_wr32be(sdata + 4, blk_sz);
                fs_wr32be(sc + 8, 8);
                io->io_Actual = 8;
                return 0;
            } else if (op == 0x28U && sdata && clen >= 10U) { /* READ(10) */
                uint32_t lba = fs_rd32be(cdb + 2);
                uint32_t cnt = fs_rd16be(cdb + 7);
                if (cnt > 0 && slen >= cnt * 512U && dk->bdev.read(&dk->bdev, lba, cnt, sdata) == 0) {
                    fs_wr32be(sc + 8, cnt * 512U);
                    io->io_Actual = cnt * 512U;
                    return 0;
                }
                sc[21] = 2; ior->io_Error = -1; return -1;
            } else if (op == 0x2AU && sdata && clen >= 10U) { /* WRITE(10) */
                uint32_t lba = fs_rd32be(cdb + 2);
                uint32_t cnt = fs_rd16be(cdb + 7);
                if (cnt > 0 && slen >= cnt * 512U && dk->bdev.write && dk->bdev.write(&dk->bdev, lba, cnt, sdata) == 0) {
                    fs_wr32be(sc + 8, cnt * 512U);
                    io->io_Actual = cnt * 512U;
                    return 0;
                }
                sc[21] = 2; ior->io_Error = -1; return -1;
            }
            sc[21] = 2; /* CHECK CONDITION */
            ior->io_Error = 45;
            return 45;
        }
        return 0;
    }

    if (k68_stricmp(devName, "input.device") == 0) {
        static APTR g_inp_handlers[8];
        if (ior->io_Command == 9U /* IND_ADDHANDLER */ && io->io_Data) {
            for (int i = 0; i < 8; i++) {
                if (!g_inp_handlers[i]) { g_inp_handlers[i] = io->io_Data; break; }
            }
            return 0;
        } else if (ior->io_Command == 10U /* IND_REMHANDLER */ && io->io_Data) {
            for (int i = 0; i < 8; i++) {
                if (g_inp_handlers[i] == io->io_Data) { g_inp_handlers[i] = NULL; break; }
            }
            return 0;
        } else if (ior->io_Command >= 11U && ior->io_Command <= 16U) {
            /* IND_WRITEEVENT / SETTHRESH / SETPERIOD / SETMPORT / SETMTYPE / SETMTRIG */
            return 0;
        }
        return 0;
    }

    if (k68_stricmp(devName, "keyboard.device") == 0) {
        if (ior->io_Command == 10U /* KBD_READMATRIX */ && io->io_Data) {
            ULONG n = io->io_Length < 16U ? io->io_Length : 16U;
            k68_memset(io->io_Data, 0, n);
            io->io_Actual = n;
            return 0;
        } else if (ior->io_Command == 9U /* KBD_READEVENT */) {
            io->io_Actual = 0;
            return 0;
        }
        return 0;
    }

    if (k68_stricmp(devName, "gameport.device") == 0) {
        static uint8_t g_gp_ctype = 1; /* GPCT_MOUSE */
        static uint8_t g_gp_trig[8];
        if (ior->io_Command == 10U /* GPD_ASKCTYPE */ && io->io_Data && io->io_Length >= 1U) {
            *(uint8_t *)io->io_Data = g_gp_ctype;
            io->io_Actual = 1;
            return 0;
        } else if (ior->io_Command == 11U /* GPD_SETCTYPE */ && io->io_Data && io->io_Length >= 1U) {
            g_gp_ctype = *(const uint8_t *)io->io_Data;
            io->io_Actual = 1;
            return 0;
        } else if (ior->io_Command == 12U /* GPD_ASKTRIGGER */ && io->io_Data && io->io_Length >= 8U) {
            k68_memcpy(io->io_Data, g_gp_trig, 8);
            io->io_Actual = 8;
            return 0;
        } else if (ior->io_Command == 13U /* GPD_SETTRIGGER */ && io->io_Data && io->io_Length >= 8U) {
            k68_memcpy(g_gp_trig, io->io_Data, 8);
            io->io_Actual = 8;
            return 0;
        } else if (ior->io_Command == 9U /* GPD_READEVENT */) {
            io->io_Actual = 0;
            return 0;
        }
        return 0;
    }

    if (k68_stricmp(devName, "serial.device") == 0) {
        if (ior->io_Command == CMD_WRITE && io->io_Data) {
            const char *s = (const char *)io->io_Data;
            for (ULONG i = 0; i < io->io_Length; i++) kcon_serial_putc_raw(s[i]);
            io->io_Actual = io->io_Length;
            return 0;
        } else if (ior->io_Command == CMD_READ && io->io_Data) {
            char *d = (char *)io->io_Data;
            ULONG n = 0;
            while (n < io->io_Length) {
                int c = kcon_serial_try_getc();
                if (c < 0) break;
                d[n++] = (char)c;
            }
            io->io_Actual = n;
            return 0;
        } else if (ior->io_Command == 9U /* SDCMD_QUERY */) {
            if (ior->io_Message.mn_Length >= 34) {
                uint8_t *raw = (uint8_t *)ior;
                raw[32] = 0; raw[33] = 0; /* io_Status = ready */
            }
            io->io_Actual = 0;
            return 0;
        } else if (ior->io_Command == 11U /* SDCMD_SETPARAMS */) {
            return 0;
        }
        return 0;
    }

    if (k68_stricmp(devName, "parallel.device") == 0) {
        if (ior->io_Command == CMD_WRITE && io->io_Data) {
            char msg[160];
            int rc = prn_write_job(NULL, (const uint8_t *)io->io_Data, io->io_Length, msg, sizeof(msg));
            io->io_Actual = (rc == 0) ? io->io_Length : 0;
            return rc;
        } else if (ior->io_Command == 9U /* PDCMD_QUERY */) {
            if (ior->io_Message.mn_Length >= 33) ((uint8_t *)ior)[32] = 0;
            io->io_Actual = 0;
            return 0;
        } else if (ior->io_Command == 10U /* PDCMD_SETPARAMS */) {
            return 0;
        }
        return 0;
    }

    if (k68_stricmp(devName, "amiganet.device") == 0) {
        static BOOL g_s2_online = TRUE;
        if (ior->io_Command == 9U /* S2_DEVICEQUERY */ && io->io_Data) {
            uint8_t *q = (uint8_t *)io->io_Data;
            uint32_t avail = fs_rd32be(q + 0);
            if (avail >= 30U) {
                fs_wr32be(q + 4, 30U);         /* SizeSupplied */
                fs_wr32be(q + 8, 0U);          /* DevQueryFormat */
                fs_wr32be(q + 12, 0U);         /* DeviceLevel */
                fs_wr16be(q + 16, 48U);        /* AddrFieldSize (bits) */
                fs_wr32be(q + 18, 1500U);      /* MTU */
                fs_wr32be(q + 22, 100000000U); /* BPS (100 Mbps) */
                fs_wr32be(q + 26, 1U);         /* S2WireType_Ethernet */
            }
            io->io_Actual = 0;
            return 0;
        } else if (ior->io_Command == 10U /* S2_GETSTATIONADDRESS */) {
            uint32_t mlo = pv_r32(KPV_NET_BASE + 0x04);
            uint32_t mhi = pv_r32(KPV_NET_BASE + 0x08);
            uint8_t mac[6];
            mac[0] = (uint8_t)(mlo >> 24); mac[1] = (uint8_t)(mlo >> 16);
            mac[2] = (uint8_t)(mlo >> 8);  mac[3] = (uint8_t)mlo;
            mac[4] = (uint8_t)(mhi >> 8);  mac[5] = (uint8_t)mhi;
            if (ior->io_Message.mn_Length >= 74) {
                uint8_t *raw = (uint8_t *)ior;
                k68_memcpy(raw + 52, mac, 6); /* ios2_SrcAddr */
                k68_memcpy(raw + 68, mac, 6); /* ios2_DstAddr */
            }
            return 0;
        } else if (ior->io_Command == 11U /* S2_CONFIGINTERFACE */) {
            g_s2_online = TRUE;
            return 0;
        } else if (ior->io_Command == 18U /* S2_GETGLOBALSTATS */ && io->io_Data) {
            k68_memset(io->io_Data, 0, io->io_Length ? io->io_Length : 64U);
            return 0;
        } else if (ior->io_Command == 22U /* S2_OFFLINE */) {
            g_s2_online = FALSE;
            return 0;
        } else if (ior->io_Command == 23U /* S2_ONLINE */) {
            g_s2_online = TRUE;
            return 0;
        } else if (ior->io_Command == CMD_WRITE || ior->io_Command == 26U /* S2_BROADCAST */) {
            if (!g_s2_online) { ior->io_Error = 1; return 1; }
            io->io_Actual = io->io_Length;
            return 0;
        } else if (ior->io_Command == CMD_READ) {
            io->io_Actual = 0;
            return 0;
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

    if (k68_stricmp(devName, "narrator.device") == 0) {
        if (ior->io_Command == CMD_WRITE && io->io_Data && io->io_Length > 0) {
            ULONG len = io->io_Length;
            if (len > 511U) len = 511U;
            char ph[512];
            k68_memcpy(ph, io->io_Data, len);
            ph[len] = '\0';
            int speed_pct = 100, pitch_pct = 100;
            BOOL female = FALSE;
            if (ior->io_Message.mn_Length >= 56) {
                const UBYTE *raw = (const UBYTE *)ior;
                UWORD nrate  = (UWORD)(((UWORD)raw[48] << 8) | raw[49]);
                UWORD npitch = (UWORD)(((UWORD)raw[50] << 8) | raw[51]);
                UWORD nsex   = (UWORD)(((UWORD)raw[54] << 8) | raw[55]);
                if (nrate >= 40U && nrate <= 400U) speed_pct = (int)(((ULONG)nrate * 100U) / 150U);
                if (npitch >= 65U && npitch <= 320U) pitch_pct = (int)(((ULONG)npitch * 100U) / 110U);
                if (nsex == 1U) female = TRUE;
            }
            int16_t *pcm = (int16_t *)k68_malloc((size_t)NARRATOR_MAX_SAMPLES * sizeof(int16_t));
            if (pcm) {
                ULONG n = narrator_synth_phonemes(ph, pitch_pct, speed_pct, female, pcm, NARRATOR_MAX_SAMPLES);
                if (n > 0U) narrator_play_pcm16(pcm, n, NARRATOR_SAMPLE_RATE);
                k68_free(pcm);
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

static UWORD g_inp_qual = 0;
UWORD inp_PeekQualifier(void) { return g_inp_qual; }

void bm_ObtainSemaphore(void)  { }
void bm_ReleaseSemaphore(void) { }
ULONG bm_ReadBattMem(APTR buf, ULONG offset, ULONG len) {
    if (!buf || offset + len > (ULONG)(sizeof(g_battmem_store) * 8U)) return 1;
    uint8_t *d = (uint8_t *)buf;
    ULONG nbytes = (len + 7U) / 8U;
    k68_memset(d, 0, nbytes);
    for (ULONG i = 0; i < len; i++) {
        ULONG sbit = offset + i;
        uint8_t bit = (uint8_t)((g_battmem_store[sbit >> 3] >> (7U - (sbit & 7U))) & 1U);
        if (bit) d[i >> 3] |= (uint8_t)(1U << (7U - (i & 7U)));
    }
    return 0;
}
ULONG bm_WriteBattMem(CONST_APTR buf, ULONG offset, ULONG len) {
    if (!buf || offset + len > (ULONG)(sizeof(g_battmem_store) * 8U)) return 1;
    const uint8_t *s = (const uint8_t *)buf;
    for (ULONG i = 0; i < len; i++) {
        ULONG dbit = offset + i;
        uint8_t bit = (uint8_t)((s[i >> 3] >> (7U - (i & 7U))) & 1U);
        uint8_t mask = (uint8_t)(1U << (7U - (dbit & 7U)));
        if (bit) g_battmem_store[dbit >> 3] |= mask;
        else     g_battmem_store[dbit >> 3] &= (uint8_t)~mask;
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
        g_fsr.fsr_Node.ln_Name = "FileSystem.resource";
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
    return narrator_translate_english(in, inlen, out, outlen);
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

/* ==================== OS 3.2 ReAction / BOOPSI Class Libraries (implemented in reaction_classes.c) ==================== */
extern struct IClass *reaction_get_class(int idx);
extern struct IClass *PAGE_GetClass(void);

static const struct {
    const char *name;
    UWORD       neg_sz;
} g_rx_lib_defs[39] = {
    { "window.class",                60 },
    { "requester.class",             60 },
    { "gadgets/layout.gadget",       84 },
    { "gadgets/button.gadget",       60 },
    { "gadgets/string.gadget",       60 },
    { "gadgets/checkbox.gadget",     60 },
    { "gadgets/chooser.gadget",      78 },
    { "gadgets/listbrowser.gadget", 132 },
    { "gadgets/integer.gadget",      60 },
    { "gadgets/clicktab.gadget",     66 },
    { "gadgets/scroller.gadget",     60 },
    { "gadgets/slider.gadget",       60 },
    { "images/bevel.image",          60 },
    { "images/label.image",          60 },
    { "images/bitmap.image",         60 },
    { "images/penmap.image",         60 },
    { "gadgets/fuelgauge.gadget",    60 },
    { "gadgets/radiobutton.gadget",  66 },
    { "gadgets/space.gadget",        60 },
    { "gadgets/speedbar.gadget",     66 },
    { "gadgets/getfile.gadget",      60 },
    { "gadgets/getfont.gadget",      60 },
    { "gadgets/getscreenmode.gadget",60 },
    { "gadgets/texteditor.gadget",   60 },
    { "images/glyph.image",          60 },
    { "arexx.class",                 60 },
    { "gadgets/page.gadget",         48 },
    { "gadgets/datebrowser.gadget",  60 },
    { "gadgets/virtual.gadget",      54 },
    { "images/drawlist.image",       48 },
    { "gadgets/getcolor.gadget",     48 },
    { "gadgets/palette.gadget",      48 },
    { "gadgets/sketchboard.gadget",  48 },
    { "gadgets/colorwheel.gadget",   48 },
    { "gadgets/gradientslider.gadget",48 },
    { "gadgets/tapedeck.gadget",     48 },
    { "gadgets/tabs.gadget",         48 },
    { "gadgets/listview.gadget",     48 },
    { "images/led.image",            48 },
};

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
    /* Pre-register all 39 OS 3.2 ReAction/BOOPSI class libraries with exact LVO jump table sizes */
    for (int i = 0; i < 39; i++) {
        exec_register_library(g_rx_lib_defs[i].name, 47, 10, g_rx_lib_defs[i].name, NULL, g_rx_lib_defs[i].neg_sz);
        (void)reaction_get_class(i);
    }
#ifdef PFS3_FREESTANDING
    mui_init();
#endif
}
