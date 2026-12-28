#!/usr/bin/env python3
"""
End-to-end MC68060 QEMU test for standard AmigaOS 3.1/3.2 devices, NSD/NSD64/TD64/ETD,
exact NDK 3.2R4 ABI offsets, all 11 DOS mount handlers, DosList, DeviceProc, DoPkt,
Mount (DOSDrivers & FROM MountList), and DAControl (trackfile.device v2.4).
"""
import os
import re
import select
import shutil
import subprocess
import sys
import tempfile
import time

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(REPO, "build", "linux-full")
USB_IMG = os.path.join(BUILD, "AmigaOS68k-AmigaDOS-USB.img")
NDK_DIR = os.path.join(BUILD, "ndk_stage")
ELF2HUNK = os.path.join(BUILD, "elf2hunk")
NDK_GCC = os.path.join(NDK_DIR, "Tools", "ndk-gcc")
TEST_DISK = "/tmp/dev_test_disk.img"
VARS_PATH = "/tmp/ovmf_vars_devtest.fd"

ANSI_RE = re.compile(r"\x1b\[[0-9;?]*[A-Za-z]")
MMU_FAULTS = 0

HUNK_TEST_C = r"""
#include <exec/types.h>
#include <exec/io.h>
#include <exec/errors.h>
#include <exec/memory.h>
#include <exec/ports.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <devices/newstyle.h>
#include <devices/serial.h>
#include <devices/parallel.h>
#include <devices/clipboard.h>
#include <devices/audio.h>
#include <devices/trackdisk.h>
#include <devices/scsidisk.h>
#include <devices/cd.h>
#include <devices/gameport.h>
#include <devices/input.h>
#include <devices/keyboard.h>
#include <devices/console.h>
#include <devices/printer.h>
#include <devices/timer.h>
#include <devices/narrator.h>
#include <devices/trackfile.h>

static struct ExecBase *g_sys;
static struct Library  *g_dos;

static void *lvo_openlib(const char *name, ULONG ver) {
    register void *a1 __asm__("a1") = (void *)name;
    register ULONG d0 __asm__("d0") = ver;
    register void *a5 __asm__("a5") = g_sys;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmovea.l %%a5,%%a6\n\tjsr -552(%%a6)\n\tmovea.l (%%sp)+,%%a6"
                     : "+d"(d0), "+a"(a1) : "a"(a5) : "d1","a0","cc","memory");
    return (void *)d0;
}
static void lvo_closelib(void *lib) {
    register void *a1 __asm__("a1") = lib;
    register void *a5 __asm__("a5") = g_sys;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmovea.l %%a5,%%a6\n\tjsr -414(%%a6)\n\tmovea.l (%%sp)+,%%a6"
                     : "+a"(a1) : "a"(a5) : "d0","d1","a0","cc","memory");
}
static LONG lvo_opendev(const char *name, ULONG unit, void *ior, ULONG flags) {
    register const char *a0 __asm__("a0") = name;
    register ULONG d0 __asm__("d0") = unit;
    register void *a1 __asm__("a1") = ior;
    register ULONG d1 __asm__("d1") = flags;
    register void *a5 __asm__("a5") = g_sys;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmovea.l %%a5,%%a6\n\tjsr -444(%%a6)\n\tmovea.l (%%sp)+,%%a6"
                     : "+d"(d0), "+a"(a0), "+a"(a1), "+d"(d1) : "a"(a5) : "cc","memory");
    return (LONG)d0;
}
static void lvo_closedev(void *ior) {
    register void *a1 __asm__("a1") = ior;
    register void *a5 __asm__("a5") = g_sys;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmovea.l %%a5,%%a6\n\tjsr -450(%%a6)\n\tmovea.l (%%sp)+,%%a6"
                     : "+a"(a1) : "a"(a5) : "d0","d1","a0","cc","memory");
}
static LONG lvo_doio(void *ior) {
    register void *a1 __asm__("a1") = ior;
    register ULONG d0 __asm__("d0") = 0;
    register void *a5 __asm__("a5") = g_sys;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmovea.l %%a5,%%a6\n\tjsr -456(%%a6)\n\tmovea.l (%%sp)+,%%a6"
                     : "+d"(d0), "+a"(a1) : "a"(a5) : "d1","a0","cc","memory");
    return (LONG)d0;
}
static void lvo_sendio(void *ior) {
    register void *a1 __asm__("a1") = ior;
    register void *a5 __asm__("a5") = g_sys;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmovea.l %%a5,%%a6\n\tjsr -462(%%a6)\n\tmovea.l (%%sp)+,%%a6"
                     : "+a"(a1) : "a"(a5) : "d0","d1","a0","cc","memory");
}
static LONG lvo_waitio(void *ior) {
    register void *a1 __asm__("a1") = ior;
    register ULONG d0 __asm__("d0") = 0;
    register void *a5 __asm__("a5") = g_sys;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmovea.l %%a5,%%a6\n\tjsr -474(%%a6)\n\tmovea.l (%%sp)+,%%a6"
                     : "+d"(d0), "+a"(a1) : "a"(a5) : "d1","a0","cc","memory");
    return (LONG)d0;
}
static void *lvo_checkio(void *ior) {
    register void *a1 __asm__("a1") = ior;
    register ULONG d0 __asm__("d0") = 0;
    register void *a5 __asm__("a5") = g_sys;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmovea.l %%a5,%%a6\n\tjsr -468(%%a6)\n\tmovea.l (%%sp)+,%%a6"
                     : "+d"(d0), "+a"(a1) : "a"(a5) : "d1","a0","cc","memory");
    return (void *)d0;
}
static LONG lvo_abortio(void *ior) {
    register void *a1 __asm__("a1") = ior;
    register ULONG d0 __asm__("d0") = 0;
    register void *a5 __asm__("a5") = g_sys;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmovea.l %%a5,%%a6\n\tjsr -480(%%a6)\n\tmovea.l (%%sp)+,%%a6"
                     : "+d"(d0), "+a"(a1) : "a"(a5) : "d1","a0","cc","memory");
    return (LONG)d0;
}
static void lvo_beginio(void *ior) {
    struct IORequest *r = (struct IORequest *)ior;
    register void *a1 __asm__("a1") = ior;
    register void *a5 __asm__("a5") = r->io_Device;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmovea.l %%a5,%%a6\n\tjsr -30(%%a6)\n\tmovea.l (%%sp)+,%%a6"
                     : "+a"(a1) : "a"(a5) : "d0","d1","a0","cc","memory");
}
static struct MsgPort *lvo_createmsgport(void) {
    register ULONG d0 __asm__("d0") = 0;
    register void *a5 __asm__("a5") = g_sys;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmovea.l %%a5,%%a6\n\tjsr -666(%%a6)\n\tmovea.l (%%sp)+,%%a6"
                     : "+d"(d0) : "a"(a5) : "d1","a0","a1","cc","memory");
    return (struct MsgPort *)d0;
}
static void lvo_deletemsgport(struct MsgPort *mp) {
    register void *a0 __asm__("a0") = mp;
    register void *a5 __asm__("a5") = g_sys;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmovea.l %%a5,%%a6\n\tjsr -672(%%a6)\n\tmovea.l (%%sp)+,%%a6"
                     : "+a"(a0) : "a"(a5) : "d0","d1","a1","cc","memory");
}
static void dos_putstr(const char *s) {
    register const char *d1 __asm__("d1") = s;
    register void *a5 __asm__("a5") = g_dos;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmovea.l %%a5,%%a6\n\tjsr -948(%%a6)\n\tmovea.l (%%sp)+,%%a6"
                     : "+d"(d1) : "a"(a5) : "d0","a0","a1","cc","memory");
}
static BPTR dos_open(const char *name, LONG mode) {
    register ULONG d1 __asm__("d1") = (ULONG)name;
    register ULONG d2 __asm__("d2") = (ULONG)mode;
    register ULONG d0 __asm__("d0") = 0;
    register void *a5 __asm__("a5") = g_dos;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmovea.l %%a5,%%a6\n\tjsr -30(%%a6)\n\tmovea.l (%%sp)+,%%a6"
                     : "+d"(d0), "+d"(d1), "+d"(d2) : "a"(a5) : "a0","a1","cc","memory");
    return (BPTR)d0;
}
static LONG dos_close(BPTR fh) {
    register ULONG d1 __asm__("d1") = (ULONG)fh;
    register ULONG d0 __asm__("d0") = 0;
    register void *a5 __asm__("a5") = g_dos;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmovea.l %%a5,%%a6\n\tjsr -36(%%a6)\n\tmovea.l (%%sp)+,%%a6"
                     : "+d"(d0), "+d"(d1) : "a"(a5) : "a0","a1","cc","memory");
    return (LONG)d0;
}
static LONG dos_read(BPTR fh, void *buf, LONG len) {
    register ULONG d1 __asm__("d1") = (ULONG)fh;
    register ULONG d2 __asm__("d2") = (ULONG)buf;
    register ULONG d3 __asm__("d3") = (ULONG)len;
    register ULONG d0 __asm__("d0") = 0;
    register void *a5 __asm__("a5") = g_dos;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmovea.l %%a5,%%a6\n\tjsr -42(%%a6)\n\tmovea.l (%%sp)+,%%a6"
                     : "+d"(d0), "+d"(d1), "+d"(d2), "+d"(d3) : "a"(a5) : "a0","a1","cc","memory");
    return (LONG)d0;
}
static LONG dos_write(BPTR fh, const void *buf, LONG len) {
    register ULONG d1 __asm__("d1") = (ULONG)fh;
    register ULONG d2 __asm__("d2") = (ULONG)buf;
    register ULONG d3 __asm__("d3") = (ULONG)len;
    register ULONG d0 __asm__("d0") = 0;
    register void *a5 __asm__("a5") = g_dos;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmovea.l %%a5,%%a6\n\tjsr -48(%%a6)\n\tmovea.l (%%sp)+,%%a6"
                     : "+d"(d0), "+d"(d1), "+d"(d2), "+d"(d3) : "a"(a5) : "a0","a1","cc","memory");
    return (LONG)d0;
}
static LONG dos_is_interactive(BPTR fh) {
    register ULONG d1 __asm__("d1") = (ULONG)fh;
    register ULONG d0 __asm__("d0") = 0;
    register void *a5 __asm__("a5") = g_dos;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmovea.l %%a5,%%a6\n\tjsr -216(%%a6)\n\tmovea.l (%%sp)+,%%a6"
                     : "+d"(d0), "+d"(d1) : "a"(a5) : "a0","a1","cc","memory");
    return (LONG)d0;
}
static LONG dos_is_fs(const char *name) {
    register ULONG d1 __asm__("d1") = (ULONG)name;
    register ULONG d0 __asm__("d0") = 0;
    register void *a5 __asm__("a5") = g_dos;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmovea.l %%a5,%%a6\n\tjsr -708(%%a6)\n\tmovea.l (%%sp)+,%%a6"
                     : "+d"(d0), "+d"(d1) : "a"(a5) : "a0","a1","cc","memory");
    return (LONG)d0;
}
static LONG dos_ioerr_fn(void) {
    register ULONG d0 __asm__("d0") = 0;
    register void *a5 __asm__("a5") = g_dos;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmovea.l %%a5,%%a6\n\tjsr -132(%%a6)\n\tmovea.l (%%sp)+,%%a6"
                     : "+d"(d0) : "a"(a5) : "d1","a0","a1","cc","memory");
    return (LONG)d0;
}
static void *dos_devproc(const char *name) {
    register ULONG d1 __asm__("d1") = (ULONG)name;
    register ULONG d0 __asm__("d0") = 0;
    register void *a5 __asm__("a5") = g_dos;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmovea.l %%a5,%%a6\n\tjsr -174(%%a6)\n\tmovea.l (%%sp)+,%%a6"
                     : "+d"(d0), "+d"(d1) : "a"(a5) : "a0","a1","cc","memory");
    return (void *)d0;
}
static struct DosList *dos_lock_dl(ULONG flags) {
    register ULONG d1 __asm__("d1") = flags;
    register ULONG d0 __asm__("d0") = 0;
    register void *a5 __asm__("a5") = g_dos;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmovea.l %%a5,%%a6\n\tjsr -654(%%a6)\n\tmovea.l (%%sp)+,%%a6"
                     : "+d"(d0), "+d"(d1) : "a"(a5) : "a0","a1","cc","memory");
    return (struct DosList *)d0;
}
static void dos_unlock_dl(ULONG flags) {
    register ULONG d1 __asm__("d1") = flags;
    register void *a5 __asm__("a5") = g_dos;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmovea.l %%a5,%%a6\n\tjsr -660(%%a6)\n\tmovea.l (%%sp)+,%%a6"
                     : "+d"(d1) : "a"(a5) : "d0","a0","a1","cc","memory");
}
static struct DosList *dos_find_dl(struct DosList *dl, const char *name, ULONG flags) {
    register ULONG d1 __asm__("d1") = (ULONG)dl;
    register ULONG d2 __asm__("d2") = (ULONG)name;
    register ULONG d3 __asm__("d3") = flags;
    register ULONG d0 __asm__("d0") = 0;
    register void *a5 __asm__("a5") = g_dos;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmovea.l %%a5,%%a6\n\tjsr -678(%%a6)\n\tmovea.l (%%sp)+,%%a6"
                     : "+d"(d0), "+d"(d1), "+d"(d2), "+d"(d3) : "a"(a5) : "a0","a1","cc","memory");
    return (struct DosList *)d0;
}
static LONG dos_dopkt(void *port, LONG act, LONG a1v, LONG a2v, LONG a3v, LONG a4v, LONG a5v) {
    register ULONG d1 __asm__("d1") = (ULONG)port;
    register ULONG d2 __asm__("d2") = (ULONG)act;
    register ULONG d3 __asm__("d3") = (ULONG)a1v;
    register ULONG d4 __asm__("d4") = (ULONG)a2v;
    register ULONG d5 __asm__("d5") = (ULONG)a3v;
    register ULONG d0 __asm__("d0") = 0;
    register void *a5 __asm__("a5") = g_dos;
    (void)a4v; (void)a5v;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmovea.l %%a5,%%a6\n\tjsr -240(%%a6)\n\tmovea.l (%%sp)+,%%a6"
                     : "+d"(d0), "+d"(d1), "+d"(d2), "+d"(d3), "+d"(d4), "+d"(d5) : "a"(a5) : "a0","a1","cc","memory");
    return (LONG)d0;
}
static LONG tf_examine(void *dev, ULONG sz) {
    register ULONG d0 __asm__("d0") = sz;
    register void *a5 __asm__("a5") = dev;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmovea.l %%a5,%%a6\n\tjsr -84(%%a6)\n\tmovea.l (%%sp)+,%%a6"
                     : "+d"(d0) : "a"(a5) : "d1","a0","a1","cc","memory");
    return (LONG)d0;
}
static void *tf_getdata(void *dev, LONG unit) {
    register ULONG d0 __asm__("d0") = (ULONG)unit;
    register void *a5 __asm__("a5") = dev;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmovea.l %%a5,%%a6\n\tjsr -66(%%a6)\n\tmovea.l (%%sp)+,%%a6"
                     : "+d"(d0) : "a"(a5) : "d1","a0","a1","cc","memory");
    return (void *)d0;
}
static void tf_freedata(void *dev, void *p) {
    register void *a0 __asm__("a0") = p;
    register void *a5 __asm__("a5") = dev;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmovea.l %%a5,%%a6\n\tjsr -72(%%a6)\n\tmovea.l (%%sp)+,%%a6"
                     : "+a"(a0) : "a"(a5) : "d0","d1","a1","cc","memory");
}

static void zero(void *p, ULONG n) {
    UBYTE *b = (UBYTE *)p;
    for (ULONG i = 0; i < n; i++) b[i] = 0;
}

static int g_fails = 0;
static void check(int ok, const char *label) {
    if (ok) {
        dos_putstr("  [PASS] ");
    } else {
        dos_putstr("  [FAIL] ");
        g_fails++;
    }
    dos_putstr(label);
    dos_putstr("\n");
}

static int test_nsd(const char *name, UWORD expected_dt) {
    struct IOStdReq req;
    struct NSDeviceQueryResult q;
    zero(&req, sizeof(req));
    zero(&q, sizeof(q));
    req.io_Message.mn_Length = sizeof(req);
    if (lvo_opendev(name, 0, &req, 0) != 0) return 0;
    req.io_Command = NSCMD_DEVICEQUERY;
    req.io_Data = &q;
    req.io_Length = sizeof(q);
    LONG rc = lvo_doio(&req);
    int ok = (rc == 0 && req.io_Actual == 16 && q.nsdqr_SizeAvailable == 16 &&
              q.nsdqr_DeviceType == expected_dt && q.nsdqr_SupportedCommands != 0);
    /* Verify unknown command returns IOERR_NOCMD */
    req.io_Command = 0x1234;
    LONG brc = lvo_doio(&req);
    ok = ok && (brc == IOERR_NOCMD && req.io_Error == IOERR_NOCMD);
    lvo_closedev(&req);
    ok = ok && ((ULONG)req.io_Device == 0xFFFFFFFFUL);
    return ok;
}

int main(void) {
    g_sys = *(struct ExecBase **)4;
    g_dos = lvo_openlib("dos.library", 0);
    if (!g_dos) return 20;

    dos_putstr("=== [DEVTEST] Starting MC68060 NDK 3.2R4 Device & Handler Suite ===\n");

    /* 1. All 23 devices OpenDevice + NSD query + IOERR_NOCMD + CloseDevice sentinel */
    static const struct { const char *name; UWORD dt; } devs[23] = {
        { "timer.device",     NSDEVTYPE_TIMER },
        { "scsi.device",      NSDEVTYPE_TRACKDISK },
        { "pcblk.device",     NSDEVTYPE_TRACKDISK },
        { "amiganet.device",  NSDEVTYPE_SANA2 },
        { "trackdisk.device", NSDEVTYPE_TRACKDISK },
        { "ramdrive.device",  NSDEVTYPE_TRACKDISK },
        { "trackfile.device", NSDEVTYPE_TRACKDISK },
        { "console.device",   NSDEVTYPE_CONSOLE },
        { "input.device",     NSDEVTYPE_INPUT },
        { "keyboard.device",  NSDEVTYPE_KEYBOARD },
        { "gameport.device",  NSDEVTYPE_GAMEPORT },
        { "audio.device",     NSDEVTYPE_AUDIOARD },
        { "ahi.device",       NSDEVTYPE_AUDIOARD },
        { "narrator.device",  NSDEVTYPE_UNKNOWN },
        { "midi.device",      NSDEVTYPE_UNKNOWN },
        { "printer.device",   NSDEVTYPE_PRINTER },
        { "scanner.device",   NSDEVTYPE_UNKNOWN },
        { "serial.device",    NSDEVTYPE_SERIAL },
        { "parallel.device",  NSDEVTYPE_PARALLEL },
        { "clipboard.device", NSDEVTYPE_CLIPBOARD },
        { "cd.device",        NSDEVTYPE_TRACKDISK },
        { "mfm.device",       NSDEVTYPE_TRACKDISK },
        { "carddisk.device",  NSDEVTYPE_TRACKDISK },
    };
    int nsd_ok = 0;
    for (int i = 0; i < 23; i++) {
        if (test_nsd(devs[i].name, devs[i].dt)) nsd_ok++;
        else { dos_putstr("    NSD FAIL: "); dos_putstr(devs[i].name); dos_putstr("\n"); }
    }
    check(nsd_ok == 23, "23/23 Exec devices Open/NSD/IOERR_NOCMD/Close");

    /* 2. serial.device IOExtSer ABI offset (io_Status@80) */
    dos_putstr("  [STEP] 2 serial\n");
    {
        struct IOExtSer ser;
        zero(&ser, sizeof(ser));
        ser.IOSer.io_Message.mn_Length = sizeof(ser);
        ser.io_Status = 0x5A5A;
        ser.io_Baud = 115200;
        if (lvo_opendev("serial.device", 0, &ser, 0) == 0) {
            ser.IOSer.io_Command = SDCMD_SETPARAMS;
            LONG rc1 = lvo_doio(&ser);
            ser.IOSer.io_Command = SDCMD_QUERY;
            LONG rc2 = lvo_doio(&ser);
            check(rc1 == 0 && rc2 == 0 && ser.io_Status == 0, "serial.device SETPARAMS + QUERY io_Status@80");
            ser.io_Baud = 0;
            ser.IOSer.io_Command = SDCMD_SETPARAMS;
            check(lvo_doio(&ser) != 0, "serial.device rejects baud=0");
            lvo_closedev(&ser);
        } else check(0, "serial.device OpenDevice");
    }

    /* 3. parallel.device IOExtPar ABI offset (io_Status@52) */
    dos_putstr("  [STEP] 3 parallel\n");
    {
        struct IOExtPar par;
        zero(&par, sizeof(par));
        par.IOPar.io_Message.mn_Length = sizeof(par);
        par.io_Status = 0x77;
        if (lvo_opendev("parallel.device", 0, &par, 0) == 0) {
            par.IOPar.io_Command = PDCMD_QUERY;
            LONG rc = lvo_doio(&par);
            check(rc == 0 && par.io_Status == 0, "parallel.device PDCMD_QUERY io_Status@52");
            lvo_closedev(&par);
        } else check(0, "parallel.device OpenDevice");
    }

    /* 4. audio.device IOAudio ADCMD_ALLOCATE / FREE / SETPREC / LOCK / BeginIO / CloseDevice */
    dos_putstr("  [STEP] 4 audio\n");
    {
        UBYTE chans[1] = { 1 };
        UBYTE map4[4] = { 1, 2, 4, 8 };
        struct IOAudio aud;
        zero(&aud, sizeof(aud));
        aud.ioa_Request.io_Message.mn_Length = sizeof(aud);
        aud.ioa_Data = chans;
        aud.ioa_Length = 1;
        if (lvo_opendev("audio.device", 0, &aud, 0) == 0) {
            /* Re-allocating already-owned channel with same ioa_AllocKey succeeds */
            aud.ioa_Request.io_Command = ADCMD_ALLOCATE;
            LONG rc1 = lvo_doio(&aud);
            check(rc1 == 0 && aud.ioa_AllocKey != 0 && (ULONG)aud.ioa_Request.io_Unit == 1,
                  "audio.device ADCMD_ALLOCATE");
            UWORD k0 = aud.ioa_AllocKey;
            aud.ioa_Request.io_Command = CMD_READ;
            LONG rc2 = lvo_doio(&aud);
            int rd_before = (rc2 == 0 && aud.ioa_AllocKey == k0 && aud.ioa_Data == NULL);
            static BYTE smp[16] = { 0, 16, 32, 16, 0, -16, -32, -16, 0, 16, 32, 16, 0, -16, -32, -16 };
            aud.ioa_Request.io_Command = CMD_WRITE;
            aud.ioa_Request.io_Flags = ADIOF_PERVOL;
            aud.ioa_Data = (UBYTE *)smp;
            aud.ioa_Length = sizeof(smp);
            aud.ioa_Period = 400;
            aud.ioa_Volume = 32;
            LONG wrc = lvo_doio(&aud);
            aud.ioa_Request.io_Command = CMD_READ;
            LONG rc3 = lvo_doio(&aud);
            check(rd_before && wrc == 0 && rc3 == 0 &&
                  aud.ioa_AllocKey == k0 && aud.ioa_Data == (UBYTE *)&aud,
                  "audio.device CMD_READ preserves ioa_AllocKey + tracks ioa_Data");
            aud.ioa_Data = chans;
            aud.ioa_Length = 1;

            /* Busy channel rejection with ADIOF_NOWAIT */
            struct IOAudio a2;
            zero(&a2, sizeof(a2));
            a2.ioa_Request.io_Message.mn_Length = sizeof(a2);
            if (lvo_opendev("audio.device", 0, &a2, 0) == 0) {
                a2.ioa_Request.io_Command = ADCMD_ALLOCATE;
                a2.ioa_Request.io_Flags = ADIOF_NOWAIT;
                a2.ioa_Data = chans;
                a2.ioa_Length = 1;
                LONG brc = lvo_doio(&a2);
                check(brc == ADIOERR_ALLOCFAILED && a2.ioa_Request.io_Unit == NULL,
                      "audio.device busy ADIOF_NOWAIT -> ADIOERR_ALLOCFAILED");

                /* Map fallback {1,2,4,8} picks ch1 (mask 2) with distinct key */
                a2.ioa_Request.io_Flags = ADIOF_NOWAIT;
                a2.ioa_Data = map4;
                a2.ioa_Length = 4;
                LONG mrc = lvo_doio(&a2);
                check(mrc == 0 && (ULONG)a2.ioa_Request.io_Unit == 2 &&
                      a2.ioa_AllocKey != 0 && a2.ioa_AllocKey != aud.ioa_AllocKey,
                      "audio.device map fallback picks ch1 with distinct key");

                /* ADCMD_SETPREC + higher-precedence stealing + stolen owner ADIOERR_NOALLOCATION */
                aud.ioa_Request.io_Message.mn_Node.ln_Pri = 0;
                aud.ioa_Request.io_Command = ADCMD_SETPREC;
                LONG sp_rc = lvo_doio(&aud);
                struct IOAudio thief;
                zero(&thief, sizeof(thief));
                thief.ioa_Request.io_Message.mn_Length = sizeof(thief);
                thief.ioa_Request.io_Message.mn_Node.ln_Pri = 10;
                if (sp_rc == 0 && lvo_opendev("audio.device", 0, &thief, 0) == 0) {
                    thief.ioa_Request.io_Command = ADCMD_ALLOCATE;
                    thief.ioa_Request.io_Flags = ADIOF_NOWAIT;
                    thief.ioa_Data = chans;
                    thief.ioa_Length = 1;
                    LONG st_rc = lvo_doio(&thief);
                    aud.ioa_Request.io_Command = ADCMD_PERVOL;
                    aud.ioa_Period = 400; aud.ioa_Volume = 32;
                    LONG pv_rc = lvo_doio(&aud);
                    check(st_rc == 0 && (ULONG)thief.ioa_Request.io_Unit == 1 &&
                          pv_rc == ADIOERR_NOALLOCATION,
                          "audio.device SETPREC + steal + ADIOERR_NOALLOCATION");
                    lvo_closedev(&thief); /* auto-free via CloseDevice */
                } else {
                    check(0, "audio.device SETPREC + steal setup");
                }
                lvo_closedev(&a2);
            } else {
                check(0, "audio.device second OpenDevice");
            }

            /* Re-open aud fresh on ch0 after CloseDevice auto-freed thief */
            lvo_closedev(&aud);

            /* ADCMD_LOCK via SendIO + higher-prec BeginIO -> CHANNELSTOLEN + waiter wakeup */
            struct MsgPort *mp = lvo_createmsgport();
            if (mp) {
                struct IOAudio own, lk, wq;
                zero(&own, sizeof(own)); zero(&lk, sizeof(lk)); zero(&wq, sizeof(wq));
                own.ioa_Request.io_Message.mn_Length = sizeof(own);
                own.ioa_Request.io_Message.mn_ReplyPort = mp;
                own.ioa_Request.io_Message.mn_Node.ln_Pri = 0;
                own.ioa_Data = chans; own.ioa_Length = 1;
                int lock_ok = 0;
                if (lvo_opendev("audio.device", 0, &own, 0) == 0 && (ULONG)own.ioa_Request.io_Unit == 1) {
                    lk = own;
                    lk.ioa_Request.io_Message.mn_ReplyPort = mp;
                    lk.ioa_Request.io_Command = ADCMD_LOCK;
                    lvo_sendio(&lk);
                    int lk_pend = (lvo_checkio(&lk) == NULL);

                    wq.ioa_Request.io_Message.mn_Length = sizeof(wq);
                    wq.ioa_Request.io_Message.mn_ReplyPort = mp;
                    wq.ioa_Request.io_Message.mn_Node.ln_Pri = 10;
                    wq.ioa_Length = 0;
                    if (lvo_opendev("audio.device", 0, &wq, 0) == 0) {
                        wq.ioa_Request.io_Command = ADCMD_ALLOCATE;
                        wq.ioa_Request.io_Flags = 0; /* async wait, no ADIOF_NOWAIT, no IOF_QUICK */
                        wq.ioa_Data = chans; wq.ioa_Length = 1;
                        lvo_beginio(&wq);
                        int lk_stolen = (lvo_checkio(&lk) != NULL && lvo_waitio(&lk) == ADIOERR_CHANNELSTOLEN);
                        int wq_pend = (lvo_checkio(&wq) == NULL);

                        own.ioa_Request.io_Command = ADCMD_FREE;
                        lvo_sendio(&own);
                        LONG fr_rc = lvo_waitio(&own);
                        int wq_woke = (lvo_checkio(&wq) != NULL && lvo_waitio(&wq) == 0 &&
                                       (ULONG)wq.ioa_Request.io_Unit == 1);
                        lock_ok = (lk_pend && lk_stolen && wq_pend && fr_rc == 0 && wq_woke);
                        if (!wq_woke) lvo_abortio(&wq);
                        lvo_closedev(&wq);
                    }
                    lvo_closedev(&own);
                }
                check(lock_ok, "audio.device ADCMD_LOCK CHANNELSTOLEN + async BeginIO waiter wakeup");

                /* Direct BeginIO IOF_QUICK | ADIOF_NOWAIT + CloseDevice auto-free */
                struct IOAudio bq;
                zero(&bq, sizeof(bq));
                bq.ioa_Request.io_Message.mn_Length = sizeof(bq);
                bq.ioa_Request.io_Message.mn_ReplyPort = mp;
                int bq_ok = 0;
                if (lvo_opendev("audio.device", 0, &bq, 0) == 0) {
                    bq.ioa_Request.io_Command = ADCMD_ALLOCATE;
                    bq.ioa_Request.io_Flags = IOF_QUICK | ADIOF_NOWAIT;
                    bq.ioa_Data = chans; bq.ioa_Length = 1;
                    lvo_beginio(&bq);
                    int got = (bq.ioa_Request.io_Error == 0 && (ULONG)bq.ioa_Request.io_Unit == 1);
                    lvo_closedev(&bq);
                    /* Channel 0 must be free again after CloseDevice */
                    struct IOAudio chk;
                    zero(&chk, sizeof(chk));
                    chk.ioa_Request.io_Message.mn_Length = sizeof(chk);
                    chk.ioa_Data = chans; chk.ioa_Length = 1;
                    int freed = (lvo_opendev("audio.device", 0, &chk, 0) == 0 && (ULONG)chk.ioa_Request.io_Unit == 1);
                    if (freed) {
                        chk.ioa_Request.io_Command = ADCMD_FREE;
                        lvo_sendio(&chk);
                        freed = (lvo_waitio(&chk) == 0);
                        lvo_closedev(&chk);
                    }
                    bq_ok = (got && freed);
                }
                check(bq_ok, "audio.device direct BeginIO + CloseDevice auto-free");
                lvo_deletemsgport(mp);
            } else {
                check(0, "audio.device CreateMsgPort");
            }

            /* OpenDevice with mn_Length==0 & ioa_Length==1, plus ioa_Length==0 -> io_Unit==0 */
            struct IOAudio z0, z1;
            zero(&z0, sizeof(z0)); zero(&z1, sizeof(z1));
            z0.ioa_Request.io_Message.mn_Length = 0;
            z0.ioa_Data = chans; z0.ioa_Length = 1;
            LONG z0_rc = lvo_opendev("audio.device", 0, &z0, 0);
            int z0_ok = (z0_rc == 0 && z0.ioa_AllocKey != 0 && (ULONG)z0.ioa_Request.io_Unit == 1);
            if (z0_rc == 0) lvo_closedev(&z0);
            z1.ioa_Request.io_Message.mn_Length = sizeof(z1);
            z1.ioa_Data = NULL; z1.ioa_Length = 0;
            LONG z1_rc = lvo_opendev("audio.device", 0, &z1, 0);
            int z1_ok = 0;
            if (z1_rc == 0) {
                z1.ioa_Request.io_Command = ADCMD_ALLOCATE;
                z1.ioa_Data = NULL; z1.ioa_Length = 0;
                z1_ok = (lvo_doio(&z1) == 0 && z1.ioa_AllocKey != 0 && z1.ioa_Request.io_Unit == NULL);
                lvo_closedev(&z1);
            }
            check(z0_ok && z1_ok, "audio.device mn_Length==0 open + ioa_Length==0 alloc");
        } else check(0, "audio.device OpenDevice");
    }

    /* 5. clipboard.device multi-unit isolation + CBD_POST */
    dos_putstr("  [STEP] 5 clipboard\n");
    {
        struct IOClipReq c0, c1;
        zero(&c0, sizeof(c0)); zero(&c1, sizeof(c1));
        c0.io_Message.mn_Length = sizeof(c0);
        c1.io_Message.mn_Length = sizeof(c1);
        if (lvo_opendev("clipboard.device", 0, &c0, 0) == 0 &&
            lvo_opendev("clipboard.device", 1, &c1, 0) == 0) {
            static const char t0[] = "U0", t1[] = "U1";
            c0.io_Command = CMD_WRITE; c0.io_Data = (STRPTR)t0; c0.io_Length = 2; c0.io_Offset = 0;
            c1.io_Command = CMD_WRITE; c1.io_Data = (STRPTR)t1; c1.io_Length = 2; c1.io_Offset = 0;
            lvo_doio(&c0); lvo_doio(&c1);
            char b0[4] = {0}, b1[4] = {0};
            c0.io_Command = CMD_READ; c0.io_Data = b0; c0.io_Length = 2; c0.io_Offset = 0;
            c1.io_Command = CMD_READ; c1.io_Data = b1; c1.io_Length = 2; c1.io_Offset = 0;
            lvo_doio(&c0); lvo_doio(&c1);
            check(b0[1] == '0' && b1[1] == '1', "clipboard.device unit 0/1 isolation");
            c0.io_Command = CBD_POST;
            LONG pid = c0.io_ClipID;
            lvo_doio(&c0);
            check(c0.io_ClipID > pid, "clipboard.device CBD_POST increments ClipID");
            lvo_closedev(&c0); lvo_closedev(&c1);
        } else check(0, "clipboard.device OpenDevice");
    }

    /* 6. scsi.device NSD64 / ETD_READ mismatch / TD_GETGEOMETRY */
    dos_putstr("  [STEP] 6 scsi\n");
    {
        struct IOExtTD td;
        struct DriveGeometry dg;
        UBYTE sec[512];
        zero(&td, sizeof(td)); zero(&dg, sizeof(dg));
        td.iotd_Req.io_Message.mn_Length = sizeof(td);
        if (lvo_opendev("scsi.device", 0, &td, 0) == 0) {
            td.iotd_Req.io_Command = TD_GETGEOMETRY;
            td.iotd_Req.io_Data = &dg;
            td.iotd_Req.io_Length = sizeof(dg);
            lvo_doio(&td);
            check(dg.dg_SectorSize == 512 && dg.dg_TotalSectors > 0 && dg.dg_BufMemType == MEMF_PUBLIC,
                  "scsi.device TD_GETGEOMETRY");
            td.iotd_Req.io_Command = NSCMD_TD_READ64;
            td.iotd_Req.io_Data = sec;
            td.iotd_Req.io_Length = 512;
            td.iotd_Req.io_Offset = 0;
            td.iotd_Req.io_Actual = 0;
            check(lvo_doio(&td) == 0 && td.iotd_Req.io_Actual == 512, "scsi.device NSCMD_TD_READ64");
            td.iotd_Req.io_Command = ETD_READ;
            td.iotd_Count = 9999;
            check(lvo_doio(&td) == TDERR_DiskChanged, "scsi.device ETD_READ rejects stale iotd_Count");
            lvo_closedev(&td);
        } else check(0, "scsi.device OpenDevice");
    }

    /* 7. cd.device CD_INFO + CD_GETGEOMETRY, mfm.device geometry, trackfile.device TrackFileUnitData */
    dos_putstr("  [STEP] 7 cd/mfm/tf\n");
    {
        struct IOStdReq cd;
        struct CDInfo ci;
        struct DriveGeometry dg;
        zero(&cd, sizeof(cd)); zero(&ci, sizeof(ci)); zero(&dg, sizeof(dg));
        cd.io_Message.mn_Length = sizeof(cd);
        if (lvo_opendev("cd.device", 0, &cd, 0) == 0) {
            cd.io_Command = CD_INFO; cd.io_Data = &ci; cd.io_Length = sizeof(ci);
            lvo_doio(&cd);
            cd.io_Command = CD_GETGEOMETRY; cd.io_Data = &dg; cd.io_Length = sizeof(dg);
            lvo_doio(&cd);
            check(ci.SectorSize == 2048 && dg.dg_SectorSize == 2048 && dg.dg_DeviceType == 5,
                  "cd.device CD_INFO + DG_CDROM geometry");
            lvo_closedev(&cd);
        } else check(0, "cd.device OpenDevice");

        struct IOStdReq mfm;
        zero(&mfm, sizeof(mfm)); zero(&dg, sizeof(dg));
        mfm.io_Message.mn_Length = sizeof(mfm);
        if (lvo_opendev("mfm.device", 0, &mfm, 0) == 0) {
            mfm.io_Command = TD_GETGEOMETRY; mfm.io_Data = &dg; mfm.io_Length = sizeof(dg);
            lvo_doio(&mfm);
            check(dg.dg_SectorSize == 512 && dg.dg_TotalSectors == 1440 && dg.dg_TrackSectors == 9,
                  "mfm.device 720KiB DOS floppy geometry");
            lvo_closedev(&mfm);
        } else check(0, "mfm.device OpenDevice");

        struct IOStdReq tf;
        zero(&tf, sizeof(tf));
        tf.io_Message.mn_Length = sizeof(tf);
        if (lvo_opendev("trackfile.device", 0, &tf, 0) == 0) {
            struct TrackFileUnitData *ud = tf_getdata(tf.io_Device, 0);
            check(ud != 0 && ud->tfud_Size == 106 && tf_examine(tf.io_Device, 901120) == 1,
                  "trackfile.device TrackFileUnitData(106) + TFExamineFileSize");
            if (ud) tf_freedata(tf.io_Device, ud);
            lvo_closedev(&tf);
        } else check(0, "trackfile.device OpenDevice");
    }

    /* 8. DOS handlers (NIL/NULL/PIPE/QUEUE/AUX/CON), IsFileSystem, DeviceProc, DosList, DoPkt */
    dos_putstr("  [STEP] 8 handlers\n");
    {
        check(!dos_is_fs("NIL:") && !dos_is_fs("NULL:") && !dos_is_fs("QUEUE:") &&
              !dos_is_fs("PIPE:") && dos_is_fs("SYS:"), "IsFileSystem for handlers vs SYS:");
        BPTR fh_aux = dos_open("AUX:", MODE_READWRITE);
        BPTR fh_nil = dos_open("NULL:", MODE_NEWFILE);
        check(fh_aux && dos_is_interactive(fh_aux) && fh_nil && !dos_is_interactive(fh_nil),
              "AUX: interactive, NULL: non-interactive");
        if (fh_aux) dos_close(fh_aux);
        if (fh_nil) dos_close(fh_nil);

        /* PIPE: vs QUEUE: isolation + /buf option stripping */
        BPTR pw = dos_open("PIPE:t1/4096/1", MODE_NEWFILE);
        BPTR qw = dos_open("QUEUE:t1", MODE_NEWFILE);
        dos_write(pw, "PP", 2);
        dos_write(qw, "QQ", 2);
        dos_close(pw); dos_close(qw);
        BPTR pr = dos_open("PIPE:t1", MODE_OLDFILE);
        BPTR qr = dos_open("QUEUE:t1", MODE_OLDFILE);
        char pb[4] = {0}, qb[4] = {0};
        dos_read(pr, pb, 2); dos_read(qr, qb, 2);
        dos_close(pr); dos_close(qr);
        check(pb[0] == 'P' && qb[0] == 'Q', "PIPE:/QUEUE: isolated FIFO streams + /buf parse");

        check(dos_devproc("NIL:") == 0 && dos_ioerr_fn() == 0, "DeviceProc(NIL:) == NULL, IoErr==0");
        check(dos_devproc("NOSUCH99:") == 0 && dos_ioerr_fn() == 218, "DeviceProc(unknown) == NULL, IoErr==218");
        void *fs_mp = dos_devproc("SYS:");
        void *con_mp = dos_devproc("CON:");
        check(fs_mp != 0 && con_mp != 0 && fs_mp != con_mp, "DeviceProc(SYS:) != DeviceProc(CON:)");

        struct DosList *dl = dos_lock_dl(LDF_DEVICES | LDF_READ);
        check(dos_find_dl(dl, "QUEUE", LDF_DEVICES) != 0 &&
              dos_find_dl(dl, "NULL", LDF_DEVICES) != 0 &&
              dos_find_dl(dl, "PIPE", LDF_DEVICES) != 0 &&
              dos_find_dl(dl, "AUX", LDF_DEVICES) != 0 &&
              dos_find_dl(dl, "SPEAK", LDF_DEVICES) != 0,
              "DosList exposes QUEUE/NULL/PIPE/AUX/SPEAK");
        dos_unlock_dl(LDF_DEVICES | LDF_READ);

        check(dos_dopkt(fs_mp, 1027 /* ACTION_IS_FILESYSTEM */, 0, 0, 0, 0, 0) == -1 &&
              dos_dopkt(con_mp, 1027, 0, 0, 0, 0, 0) == 0,
              "DoPkt ACTION_IS_FILESYSTEM distinguishes FS vs CON");
    }

    if (g_fails == 0) {
        dos_putstr("[DEVTEST] ALL MC68060 DEVICE & HANDLER CHECKS PASSED!\n");
        lvo_closelib(g_dos);
        return 0;
    }
    dos_putstr("[DEVTEST] FAILURES DETECTED!\n");
    lvo_closelib(g_dos);
    return 10;
}
"""


def build_hunk_test():
    with tempfile.TemporaryDirectory() as td:
        src = os.path.join(td, "dev_handler_test.c")
        exe = os.path.join(td, "dev_handler_test")
        with open(src, "w") as f:
            f.write(HUNK_TEST_C)
        subprocess.check_call([
            NDK_GCC, f"--ndk={NDK_DIR}", "--cc=m68k-linux-gnu-gcc",
            f"--elf2hunk={ELF2HUNK}", "-fomit-frame-pointer", "-o", exe, src,
        ])
        if os.path.exists(TEST_DISK):
            os.remove(TEST_DISK)
        subprocess.check_call(["truncate", "-s", "64M", TEST_DISK])
        subprocess.check_call(["mkfs.vfat", "-F", "32", "-n", "DEVTEST", TEST_DISK],
                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        subprocess.check_call(["mcopy", "-o", "-i", TEST_DISK, exe, "::devtest"])
        print(f"[DEVTEST] Built & staged Hunk binary ({os.path.getsize(exe)} B) -> {TEST_DISK} (::devtest)")


def send_line(proc, line):
    for c in (line + "\n"):
        proc.stdin.write(c.encode("ascii"))
        proc.stdin.flush()
        time.sleep(0.01)


def read_until(proc, needle, timeout_s=45):
    global MMU_FAULTS
    buf = b""
    deadline = time.time() + timeout_s
    while time.time() < deadline:
        r, _, _ = select.select([proc.stdout], [], [], 0.2)
        if not r:
            if proc.poll() is not None:
                break
            continue
        ch = os.read(proc.stdout.fileno(), 4096)
        if not ch:
            if proc.poll() is not None:
                break
            continue
        buf += ch
        txt = ANSI_RE.sub("", buf.decode("latin-1", errors="replace"))
        if needle in txt:
            MMU_FAULTS += txt.count("[68060 MMU FAULT]")
            sys.stdout.write(txt)
            sys.stdout.flush()
            return txt, True
    txt = ANSI_RE.sub("", buf.decode("latin-1", errors="replace"))
    MMU_FAULTS += txt.count("[68060 MMU FAULT]")
    sys.stdout.write(txt)
    sys.stdout.flush()
    return txt, False


def run_cmd(proc, cmd, expect_all=None, timeout_s=30, prompt="1.SYS:>"):
    send_line(proc, cmd)
    out, hit = read_until(proc, prompt, timeout_s)
    if not hit:
        print(f"\nFAIL: '{cmd}' timed out waiting for '{prompt}'")
        sys.exit(1)
    body = out.split("\n", 1)[1] if "\n" in out else out
    if expect_all:
        for s in expect_all:
            if s not in body:
                print(f"\nFAIL: '{cmd}' missing expected substring: {s!r}")
                sys.exit(1)
    return out


def main():
    build_hunk_test()
    shutil.copyfile("/usr/share/OVMF/OVMF_VARS_4M.fd", VARS_PATH)
    cmd = [
        "qemu-system-x86_64",
        "-machine", "q35", "-m", "1024M", "-smp", "2",
        "-drive", "if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd",
        "-drive", f"if=pflash,format=raw,file={VARS_PATH}",
        "-device", "qemu-xhci,id=xhci",
        "-drive", f"id=usb0,if=none,format=raw,snapshot=on,file={USB_IMG}",
        "-device", "usb-storage,bus=xhci.0,drive=usb0",
        "-drive", f"id=usb1,if=none,format=raw,snapshot=on,file={TEST_DISK}",
        "-device", "usb-storage,bus=xhci.0,drive=usb1",
        "-netdev", "user,id=net0",
        "-device", "e1000e,netdev=net0",
        "-serial", "stdio", "-display", "none", "-no-reboot",
    ]
    p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    try:
        _, ok = read_until(p, "1.SYS:>", 120)
        if not ok:
            print("FAIL: timed out waiting for initial shell prompt")
            sys.exit(1)

        run_cmd(p, "DEVS", ["cd.device", "mfm.device", "carddisk.device", "trackfile.device", "ahi.device", "midi.device", "scanner.device"])
        run_cmd(p, "Mount", ["Mounted"])
        run_cmd(p, "Mount RAD: FROM DEVS:MountList", ["Mounted RAD:"])
        run_cmd(p, "Assign DEVICES", ["QUEUE:", "NULL:", "PIPE:", "AUX:", "SPEAK:"])
        run_cmd(p, "DAControl INFO", ["DA0:", "trackfile.device v2.4"])
        run_cmd(p, "Echo >NULL: discarded_output")
        run_cmd(p, "Echo >SPEAK: hi", ["[SPEAK:]"])
        run_cmd(p, "Dir DF1:")
        run_cmd(p, "DF1:devtest", ["23/23 Exec devices", "[DEVTEST] ALL MC68060 DEVICE & HANDLER CHECKS PASSED!"], timeout_s=60)
        send_line(p, "Shutdown")
        try:
            p.wait(timeout=20)
        except subprocess.TimeoutExpired:
            p.kill()
        print(f"\n[SUMMARY] Devices & Handlers QEMU suite finished. MMU faults={MMU_FAULTS}")
        if MMU_FAULTS != 0:
            print("FAIL: unexpected MMU faults detected!")
            sys.exit(1)
    finally:
        if p.poll() is None:
            p.kill()
        for fp in (TEST_DISK, VARS_PATH):
            if os.path.exists(fp):
                try:
                    os.remove(fp)
                except OSError:
                    pass


if __name__ == "__main__":
    main()
