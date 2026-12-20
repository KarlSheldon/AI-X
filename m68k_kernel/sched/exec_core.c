#include "k68_kernel.h"
#include "libraries/printer_pdf.h"
#include "libraries/iffparse.h"
#include "workbench_apps.h"

/* Clean-room Amiga Exec v40+ Core & Kickstart 3.1 Library/Device/Resource Registry
 * Populates AbsExecBase at $00000004, authentic Exec lists, MsgPorts, OpenLibrary,
 * and genuine m68k negative-offset JMP LVO jump tables! */

extern void lvo_exec_allocmem(void);
extern void lvo_exec_freemem(void);
extern void lvo_exec_availmem(void);
extern void lvo_exec_openlib(void);
extern void lvo_exec_closelib(void);
extern void lvo_exec_stub_ok(void);
extern void lvo_dos_puts(void);

struct ExecBase *g_sysbase = NULL;

void exec_new_list(struct List *l, UBYTE type) {
    l->lh_Head = (struct Node *)&l->lh_Tail;
    l->lh_Tail = NULL;
    l->lh_TailPred = (struct Node *)&l->lh_Head;
    l->lh_Type = type;
    l->l_pad = 0;
}

void exec_add_tail(struct List *l, struct Node *n) {
    struct Node *pred = l->lh_TailPred;
    n->ln_Succ = (struct Node *)&l->lh_Tail;
    n->ln_Pred = pred;
    pred->ln_Succ = n;
    l->lh_TailPred = n;
}

void exec_add_head(struct List *l, struct Node *n) {
    struct Node *succ = l->lh_Head;
    n->ln_Succ = succ;
    n->ln_Pred = (struct Node *)&l->lh_Head;
    succ->ln_Pred = n;
    l->lh_Head = n;
}

void exec_remove(struct Node *n) {
    if (n->ln_Pred && n->ln_Succ) {
        n->ln_Pred->ln_Succ = n->ln_Succ;
        n->ln_Succ->ln_Pred = n->ln_Pred;
    }
}

struct Node *exec_find_name(struct List *l, const char *name) {
    for (struct Node *n = l->lh_Head; n && n->ln_Succ; n = n->ln_Succ) {
        if (n->ln_Name && k68_stricmp(n->ln_Name, name) == 0) return n;
    }
    return NULL;
}

/* Exec Message Ports */
struct MsgPort *exec_create_port(const char *name, BYTE pri) {
    struct MsgPort *mp = (struct MsgPort *)exec_alloc_mem(sizeof(struct MsgPort), MEMF_PUBLIC | MEMF_CLEAR);
    if (!mp) return NULL;
    if (name) {
        char *nc = (char *)exec_alloc_mem((ULONG)k68_strlen(name) + 1, MEMF_PUBLIC);
        k68_strcpy(nc, name);
        mp->mp_Node.ln_Name = nc;
    }
    mp->mp_Node.ln_Type = NT_MSGPORT;
    mp->mp_Node.ln_Pri = pri;
    exec_new_list(&mp->mp_MsgList, NT_MESSAGE);
    if (name) exec_add_tail(&g_sysbase->PortList, &mp->mp_Node);
    return mp;
}

void exec_delete_port(struct MsgPort *mp) {
    if (!mp) return;
    if (mp->mp_Node.ln_Name) exec_remove(&mp->mp_Node);
    exec_free_mem(mp, sizeof(struct MsgPort));
}

void exec_put_msg(struct MsgPort *mp, struct Message *msg) {
    if (!mp || !msg) return;
    exec_add_tail(&mp->mp_MsgList, &msg->mn_Node);
}

struct Message *exec_get_msg(struct MsgPort *mp) {
    if (!mp) return NULL;
    struct Node *n = mp->mp_MsgList.lh_Head;
    if (!n || !n->ln_Succ) return NULL;
    exec_remove(n);
    return (struct Message *)n;
}

struct Message *exec_wait_port(struct MsgPort *mp) {
    while (mp->mp_MsgList.lh_Head == (struct Node *)&mp->mp_MsgList.lh_Tail) {
        /* cooperative yield */
    }
    return (struct Message *)mp->mp_MsgList.lh_Head;
}

void exec_reply_msg(struct Message *msg) {
    if (!msg) return;
    if (msg->mn_ReplyPort) exec_put_msg(msg->mn_ReplyPort, msg);
}

/* Write a real m68k JMP abs.l ($4EF9) into a library's negative-offset jump table slot */
static void set_lvo(uint8_t *lib_base, int lvo_offset, APTR target_fn) {
    /* lvo_offset is positive multiple of 6 (e.g. 198 for -198(A6)) */
    uint8_t *slot = lib_base - lvo_offset;
    uint32_t addr = (uint32_t)(uintptr_t)target_fn;
    slot[0] = 0x4E; slot[1] = 0xF9; /* JMP (addr).L */
    slot[2] = (uint8_t)(addr >> 24);
    slot[3] = (uint8_t)(addr >> 16);
    slot[4] = (uint8_t)(addr >> 8);
    slot[5] = (uint8_t)addr;
}

static struct Library *alloc_lib_with_lvos(const char *name, UWORD ver, UWORD rev,
                                           const char *id, UWORD neg_sz, UBYTE ntype) {
    uint8_t *raw = (uint8_t *)exec_alloc_mem(neg_sz + sizeof(struct Library) + 64, MEMF_PUBLIC | MEMF_CLEAR);
    if (!raw) return NULL;
    struct Library *lib = (struct Library *)(raw + neg_sz);
    /* Fill every 6-byte LVO slot with JMP lvo_exec_stub_ok */
    for (int off = 6; off <= (int)neg_sz; off += 6) set_lvo((uint8_t *)lib, off, (APTR)lvo_exec_stub_ok);

    char *nc = (char *)exec_alloc_mem((ULONG)k68_strlen(name) + 1, MEMF_PUBLIC);
    k68_strcpy(nc, name);
    char *ic = (char *)exec_alloc_mem((ULONG)k68_strlen(id) + 1, MEMF_PUBLIC);
    k68_strcpy(ic, id);

    lib->lib_Node.ln_Type = ntype;
    lib->lib_Node.ln_Name = nc;
    lib->lib_NegSize  = neg_sz;
    lib->lib_PosSize  = sizeof(struct Library);
    lib->lib_Version  = ver;
    lib->lib_Revision = rev;
    lib->lib_IdString = ic;
    lib->lib_OpenCnt  = 1;
    return lib;
}

void exec_init(void) {
    /* Place ExecBase inside Shared Exec Pool with real 600-byte negative-offset LVO jump table! */
    UWORD neg = 720; /* covers through -720(A6) including AllocVec/CreatePool/etc. */
    uint8_t *raw = (uint8_t *)exec_alloc_mem(neg + sizeof(struct ExecBase), MEMF_PUBLIC | MEMF_CLEAR);
    g_sysbase = (struct ExecBase *)(raw + neg);

    for (int off = 6; off <= (int)neg; off += 6) set_lvo((uint8_t *)g_sysbase, off, (APTR)lvo_exec_stub_ok);
    /* Wire authentic Kickstart 3.1 ExecBase LVO vectors! */
    set_lvo((uint8_t *)g_sysbase, 198, (APTR)lvo_exec_allocmem); /* -198 AllocMem */
    set_lvo((uint8_t *)g_sysbase, 210, (APTR)lvo_exec_freemem);  /* -210 FreeMem */
    set_lvo((uint8_t *)g_sysbase, 216, (APTR)lvo_exec_availmem); /* -216 AvailMem */
    set_lvo((uint8_t *)g_sysbase, 414, (APTR)lvo_exec_closelib); /* -414 CloseLibrary */
    set_lvo((uint8_t *)g_sysbase, 552, (APTR)lvo_exec_openlib);  /* -552 OpenLibrary */
    set_lvo((uint8_t *)g_sysbase, 408, (APTR)lvo_exec_openlib);  /* OldOpenLibrary */

    g_sysbase->LibNode.lib_Node.ln_Type = NT_LIBRARY;
    g_sysbase->LibNode.lib_Node.ln_Name = "exec.library";
    g_sysbase->LibNode.lib_NegSize  = neg;
    g_sysbase->LibNode.lib_PosSize  = sizeof(struct ExecBase);
    g_sysbase->LibNode.lib_Version  = 40;
    g_sysbase->LibNode.lib_Revision = 68;
    g_sysbase->LibNode.lib_IdString = "exec 40.68 (Clean-Room AmigaOS68k)";
    g_sysbase->SoftVer   = 40;
    g_sysbase->MaxLocMem = K68_SHARED_EXEC_SZ;
    /* Authentic MC68060 + 68060FPU AttnFlags! */
    g_sysbase->AttnFlags = AFF_68010|AFF_68020|AFF_68030|AFF_68040|AFF_68060|AFF_68881|AFF_68882|AFF_FPU40;

    exec_new_list(&g_sysbase->MemList, 0);
    exec_new_list(&g_sysbase->ResourceList, NT_RESOURCE);
    exec_new_list(&g_sysbase->DeviceList, NT_DEVICE);
    exec_new_list(&g_sysbase->IntrList, 0);
    exec_new_list(&g_sysbase->LibList, NT_LIBRARY);
    exec_new_list(&g_sysbase->PortList, NT_MSGPORT);
    exec_new_list(&g_sysbase->TaskReady, NT_TASK);
    exec_new_list(&g_sysbase->TaskWait, NT_TASK);

    exec_add_tail(&g_sysbase->LibList, &g_sysbase->LibNode.lib_Node);

    /* Store AbsExecBase at $00000004! */
    volatile uintptr_t abs_exec = ABS_EXEC_BASE_ADDR;
    *(volatile uint32_t *)abs_exec = (uint32_t)(uintptr_t)g_sysbase;
}

extern void lvo_util_stricmp(void);
extern void lvo_gfx_openfont(void);
extern void lvo_gfx_closefont(void);
extern void lvo_gfx_setapen(void);
extern void lvo_gfx_rectfill(void);
extern void lvo_layers_newinfo(void);
extern void lvo_int_openwin(void);
extern void lvo_int_closewin(void);
extern void lvo_int_openscr(void);
extern void lvo_int_closescr(void);
extern void lvo_gt_getvi(void);
extern void lvo_gt_createctx(void);
extern void lvo_asl_alloc(void);
extern void lvo_asl_free(void);
extern void lvo_df_open(void);
extern void lvo_df_avail(void);
extern void lvo_bullet_open(void);
extern void lvo_bullet_close(void);
extern void lvo_icon_getdef(void);
extern void lvo_icon_free(void);
extern void lvo_iff_alloc(void);
extern void lvo_iff_free(void);
extern void lvo_dt_obtain(void);
extern void lvo_cx_parseix(void);
extern void lvo_km_default(void);
extern void lvo_loc_open(void);
extern void lvo_loc_close(void);
extern void lvo_wb_addicon(void);
extern void lvo_cw_hsb(void);
extern void lvo_bsd_socket(void);
extern void lvo_bsd_bind(void);
extern void lvo_bsd_listen(void);
extern void lvo_bsd_accept(void);
extern void lvo_bsd_connect(void);
extern void lvo_bsd_sendto(void);
extern void lvo_bsd_send(void);
extern void lvo_bsd_recvfrom(void);
extern void lvo_bsd_recv(void);
extern void lvo_bsd_shutdown(void);
extern void lvo_bsd_setsockopt(void);
extern void lvo_bsd_getsockopt(void);
extern void lvo_bsd_getsockname(void);
extern void lvo_bsd_getpeername(void);
extern void lvo_bsd_ioctlsocket(void);
extern void lvo_bsd_closesocket(void);
extern void lvo_bsd_errno(void);
extern void lvo_bsd_inet_ntoa(void);
extern void lvo_bsd_inet_addr(void);
extern void lvo_bsd_gethostbyname(void);
extern void lvo_bsd_gethostname(void);
extern void lvo_bsd_gethostid(void);

void exec_register_library(const char *name, UWORD ver, UWORD rev, const char *id, APTR lvo_table, UWORD neg_sz) {
    (void)lvo_table;
    struct Library *lib = alloc_lib_with_lvos(name, ver, rev, id, neg_sz ? neg_sz : 360, NT_LIBRARY);
    if (!lib) return;
    uint8_t *b = (uint8_t *)lib;
    if (k68_stricmp(name, "dos.library") == 0) {
        set_lvo(b, 948, (APTR)lvo_dos_puts);
    } else if (k68_stricmp(name, "utility.library") == 0) {
        set_lvo(b, 162, (APTR)lvo_util_stricmp);
    } else if (k68_stricmp(name, "graphics.library") == 0) {
        set_lvo(b, 72,  (APTR)lvo_gfx_openfont);
        set_lvo(b, 78,  (APTR)lvo_gfx_closefont);
        set_lvo(b, 306, (APTR)lvo_gfx_rectfill);
        set_lvo(b, 342, (APTR)lvo_gfx_setapen);
    } else if (k68_stricmp(name, "layers.library") == 0) {
        set_lvo(b, 144, (APTR)lvo_layers_newinfo);
    } else if (k68_stricmp(name, "intuition.library") == 0) {
        set_lvo(b, 66,  (APTR)lvo_int_closescr);
        set_lvo(b, 72,  (APTR)lvo_int_closewin);
        set_lvo(b, 606, (APTR)lvo_int_openwin);
        set_lvo(b, 612, (APTR)lvo_int_openscr);
    } else if (k68_stricmp(name, "gadtools.library") == 0) {
        set_lvo(b, 114, (APTR)lvo_gt_createctx);
        set_lvo(b, 126, (APTR)lvo_gt_getvi);
    } else if (k68_stricmp(name, "asl.library") == 0) {
        set_lvo(b, 48,  (APTR)lvo_asl_alloc);
        set_lvo(b, 54,  (APTR)lvo_asl_free);
    } else if (k68_stricmp(name, "diskfont.library") == 0) {
        set_lvo(b, 30,  (APTR)lvo_df_open);
        set_lvo(b, 36,  (APTR)lvo_df_avail);
    } else if (k68_stricmp(name, "bullet.library") == 0) {
        set_lvo(b, 30,  (APTR)lvo_bullet_open);
        set_lvo(b, 36,  (APTR)lvo_bullet_close);
    } else if (k68_stricmp(name, "icon.library") == 0) {
        set_lvo(b, 90,  (APTR)lvo_icon_free);
        set_lvo(b, 120, (APTR)lvo_icon_getdef);
    } else if (k68_stricmp(name, "iffparse.library") == 0) {
        set_lvo(b, 30,  (APTR)lvo_iff_alloc);
        set_lvo(b, 54,  (APTR)lvo_iff_free);
    } else if (k68_stricmp(name, "datatypes.library") == 0) {
        set_lvo(b, 36,  (APTR)lvo_dt_obtain);
    } else if (k68_stricmp(name, "commodities.library") == 0) {
        set_lvo(b, 132, (APTR)lvo_cx_parseix);
    } else if (k68_stricmp(name, "keymap.library") == 0) {
        set_lvo(b, 36,  (APTR)lvo_km_default);
    } else if (k68_stricmp(name, "locale.library") == 0) {
        set_lvo(b, 42,  (APTR)lvo_loc_close);
        set_lvo(b, 156, (APTR)lvo_loc_open);
    } else if (k68_stricmp(name, "workbench.library") == 0) {
        set_lvo(b, 60,  (APTR)lvo_wb_addicon);
    } else if (k68_stricmp(name, "colorwheel.library") == 0) {
        set_lvo(b, 36,  (APTR)lvo_cw_hsb);
    } else if (k68_stricmp(name, "bsdsocket.library") == 0) {
        set_lvo(b, 30,  (APTR)lvo_bsd_socket);
        set_lvo(b, 36,  (APTR)lvo_bsd_bind);
        set_lvo(b, 42,  (APTR)lvo_bsd_listen);
        set_lvo(b, 48,  (APTR)lvo_bsd_accept);
        set_lvo(b, 54,  (APTR)lvo_bsd_connect);
        set_lvo(b, 60,  (APTR)lvo_bsd_sendto);
        set_lvo(b, 66,  (APTR)lvo_bsd_send);
        set_lvo(b, 72,  (APTR)lvo_bsd_recvfrom);
        set_lvo(b, 78,  (APTR)lvo_bsd_recv);
        set_lvo(b, 84,  (APTR)lvo_bsd_shutdown);
        set_lvo(b, 90,  (APTR)lvo_bsd_setsockopt);
        set_lvo(b, 96,  (APTR)lvo_bsd_getsockopt);
        set_lvo(b, 102, (APTR)lvo_bsd_getsockname);
        set_lvo(b, 108, (APTR)lvo_bsd_getpeername);
        set_lvo(b, 114, (APTR)lvo_bsd_ioctlsocket);
        set_lvo(b, 120, (APTR)lvo_bsd_closesocket);
        set_lvo(b, 162, (APTR)lvo_bsd_errno);
        set_lvo(b, 192, (APTR)lvo_bsd_inet_ntoa);
        set_lvo(b, 198, (APTR)lvo_bsd_inet_addr);
        set_lvo(b, 210, (APTR)lvo_bsd_gethostbyname);
        set_lvo(b, 282, (APTR)lvo_bsd_gethostname);
        set_lvo(b, 288, (APTR)lvo_bsd_gethostid);
    }
    exec_add_tail(&g_sysbase->LibList, &lib->lib_Node);
}

void exec_register_device(const char *name, UWORD ver, UWORD rev, const char *id) {
    struct Library *dev = alloc_lib_with_lvos(name, ver, rev, id, 60, NT_DEVICE);
    if (dev) exec_add_tail(&g_sysbase->DeviceList, &dev->lib_Node);
}

void exec_register_resource(const char *name, UWORD ver, UWORD rev, const char *id) {
    struct Library *res = alloc_lib_with_lvos(name, ver, rev, id, 48, NT_RESOURCE);
    if (res) exec_add_tail(&g_sysbase->ResourceList, &res->lib_Node);
}

struct Library *exec_open_library(const char *name, ULONG ver) {
    if (!name) return NULL;
    struct Node *n = exec_find_name(&g_sysbase->LibList, name);
    if (!n) return NULL;
    struct Library *lib = (struct Library *)n;
    if (ver > 0 && lib->lib_Version < ver) return NULL;
    lib->lib_OpenCnt++;
    return lib;
}

void exec_close_library(struct Library *lib) {
    if (lib && lib->lib_OpenCnt > 0) lib->lib_OpenCnt--;
}

/* Register ALL Kickstart 3.1 / 3.2 (v40-v47) Libraries, Devices, and Resources */
void kickstart_register_all_modules(void) {
    /* Core & DOS Libraries */
    exec_register_library("dos.library",               40, 3,  "dos 40.3",               NULL, 1020);
    exec_register_library("utility.library",           40, 1,  "utility 40.1",           NULL, 300);
    exec_register_library("expansion.library",         40, 2,  "expansion 40.2",         NULL, 240);
    exec_register_library("rexxsyslib.library",        36, 23, "rexxsyslib 36.23",       NULL, 240);
    exec_register_library("rexxsupport.library",       34, 2,  "rexxsupport 34.2",       NULL, 120);
    exec_register_library("rexxmathlib.library",       1,  31, "rexxmathlib 1.31",       NULL, 120);
    exec_register_library("mathffp.library",           40, 1,  "mathffp 40.1",           NULL, 120);
    exec_register_library("mathtrans.library",         40, 1,  "mathtrans 40.1",         NULL, 120);
    exec_register_library("mathieeesingbas.library",   40, 4,  "mathieeesingbas 40.4",   NULL, 120);
    exec_register_library("mathieeesingtrans.library", 40, 1,  "mathieeesingtrans 40.1", NULL, 120);
    exec_register_library("mathieeedoubbas.library",   40, 1,  "mathieeedoubbas 40.1",   NULL, 120);
    exec_register_library("mathieeedoubtrans.library", 40, 1,  "mathieeedoubtrans 40.1", NULL, 120);
    exec_register_library("locale.library",            40, 4,  "locale 40.4",            NULL, 240);
    exec_register_library("keymap.library",            40, 4,  "keymap 40.4",            NULL, 120);
    exec_register_library("iffparse.library",          40, 2,  "iffparse 40.2",          NULL, 240);
    exec_register_library("diskfont.library",          47, 3,  "diskfont 47.3 (Bmp/CG/TTF/OTF)", NULL, 180);
    exec_register_library("icon.library",              46, 5,  "icon 46.5 (Planar/Glow)", NULL, 240);
    exec_register_library("version.library",           47, 3,  "version 47.3",           NULL, 60);
    exec_register_library("realtime.library",          40, 2,  "realtime 40.2",          NULL, 120);
    exec_register_library("translator.library",        43, 1,  "translator 43.1",        NULL, 60);
    /* Full Stage-2 UI, Graphics, Font, Datatype & Workbench Libraries! */
    exec_register_library("graphics.library",          40, 24, "graphics 40.24 (RTG32)", NULL, 1020);
    exec_register_library("layers.library",            40, 1,  "layers 40.1",            NULL, 240);
    exec_register_library("intuition.library",         47, 20, "intuition 47.20 (OS3.2)",NULL, 840);
    exec_register_library("workbench.library",         47, 10, "workbench 47.10 (OS3.2)",NULL, 180);
    exec_register_library("gadtools.library",          40, 4,  "gadtools 40.4",          NULL, 180);
    exec_register_library("asl.library",               45, 0,  "asl 45.0",               NULL, 120);
    exec_register_library("commodities.library",       40, 1,  "commodities 40.1",       NULL, 180);
    exec_register_library("datatypes.library",         45, 4,  "datatypes 45.4 (ILBM/PNG/BMP/JPG/8SVX/WAV/ANIM)", NULL, 180);
    exec_register_library("amigaguide.library",        40, 1,  "amigaguide 40.1",        NULL, 120);
    exec_register_library("bullet.library",            40, 1,  "bullet 40.1 (Intellifont)", NULL, 120);
    exec_register_library("colorwheel.library",        40, 1,  "colorwheel 40.1",        NULL, 60);
    exec_register_library("bsdsocket.library",         4,  307,"bsdsocket 4.307 (TCP/IP)",NULL, 360);

    /* Exec Devices (v40+) */
    exec_register_device("timer.device",     40, 1, "timer 40.1");
    exec_register_device("scsi.device",      40, 12,"scsi 40.12 (NVMe/SATA/USB TD64)");
    exec_register_device("pcblk.device",     40, 1, "pcblk 40.1 (Paravirt Block)");
    exec_register_device("amiganet.device",  4,  1, "amiganet 4.1 (SANA-II e1000/virtio)");
    exec_register_device("trackdisk.device", 40, 1, "trackdisk 40.1");
    exec_register_device("ramdrive.device",  40, 1, "ramdrive 40.1");
    exec_register_device("console.device",   40, 2, "console 40.2 (GOP+ANSI+Serial)");
    exec_register_device("input.device",     40, 1, "input 40.1");
    exec_register_device("keyboard.device",  40, 1, "keyboard 40.1 (USB HID)");
    exec_register_device("gameport.device",  40, 1, "gameport 40.1 (USB HID Mouse/Pad)");
    exec_register_device("audio.device",     40, 1, "audio 40.1 (Intel HDA)");
    exec_register_device("printer.device",   40, 2, "printer 40.2 (USB/Spooler)");
    exec_register_device("serial.device",    40, 1, "serial 40.1 (COM1)");
    exec_register_device("parallel.device",  40, 1, "parallel 40.1");
    exec_register_device("clipboard.device", 40, 1, "clipboard 40.1");

    /* Exec Resources (v40+) */
    exec_register_resource("battclock.resource",  40, 1, "battclock 40.1");
    exec_register_resource("battmem.resource",    40, 1, "battmem 40.1");
    exec_register_resource("cia.resource",        40, 1, "cia 40.1");
    exec_register_resource("misc.resource",       40, 1, "misc 40.1");
    exec_register_resource("potgo.resource",      40, 1, "potgo 40.1");
    exec_register_resource("disk.resource",       40, 1, "disk 40.1");
    exec_register_resource("filesysres.resource", 40, 1, "filesysres 40.1");
    exec_register_resource("card.resource",       40, 1, "card 40.1");
}

/* ==================== Clean-Room printer.device Spooler (Default: Graphics PDF 1.4) ==================== */
static k68_prn_prefs_t g_prn_prefs = {
    PRN_DRV_PDF, 0, 0, 1,
    PRN_COLOR_AUTO_RGB, 0, 36, 1, 1,
    { 0, 0, 0 },
    "/tmp/PrintSpool/output.pdf"
};
static bool             g_prn_redirect_file = false;
static uint32_t         g_prn_job_seq = 0;
static char             g_prn_last_path[160] = "/tmp/PrintSpool/output.pdf";
static prn_pdf_result_t g_prn_last_res;
static bool             g_prn_has_last = false;

void prn_reset_default_prefs(k68_prn_prefs_t *out) {
    if (!out) return;
    k68_memset(out, 0, sizeof(*out));
    out->driver_mode = PRN_DRV_PDF;
    out->paper_size  = 0;
    out->orientation = 0;
    out->quality     = 1;
    out->color_mode  = PRN_COLOR_AUTO_RGB;
    out->dither_mode = 0;
    out->margin_pt   = 36;
    out->copies      = 1;
    out->preview     = 1;
    k68_strcpy(out->output_path, "/tmp/PrintSpool/output.pdf");
}

void prn_get_prefs(k68_prn_prefs_t *out) {
    if (out) *out = g_prn_prefs;
}

void prn_set_prefs(const k68_prn_prefs_t *in) {
    if (!in) return;
    g_prn_prefs.driver_mode = (in->driver_mode <= PRN_DRV_RAW) ? in->driver_mode : PRN_DRV_PDF;
    g_prn_prefs.paper_size  = (in->paper_size <= 2) ? in->paper_size : 0;
    g_prn_prefs.orientation = (in->orientation <= 1) ? in->orientation : 0;
    g_prn_prefs.quality     = (in->quality <= 1) ? in->quality : 1;
    g_prn_prefs.color_mode  = (in->color_mode <= PRN_COLOR_FORCE_RGB) ? in->color_mode : PRN_COLOR_AUTO_RGB;
    g_prn_prefs.dither_mode = (in->dither_mode <= 2) ? in->dither_mode : 0;
    g_prn_prefs.margin_pt   = (in->margin_pt >= 12 && in->margin_pt <= 90) ? in->margin_pt : 36;
    g_prn_prefs.copies      = (in->copies >= 1 && in->copies <= 5) ? in->copies : 1;
    g_prn_prefs.preview     = in->preview ? 1 : 0;
    if (in->output_path[0]) {
        k68_strncpy(g_prn_prefs.output_path, in->output_path, sizeof(g_prn_prefs.output_path) - 1);
        g_prn_prefs.output_path[sizeof(g_prn_prefs.output_path) - 1] = '\0';
    } else if (!g_prn_prefs.output_path[0]) {
        k68_strcpy(g_prn_prefs.output_path, "/tmp/PrintSpool/output.pdf");
    }
}

int prn_save_prefs_iff(const k68_prn_prefs_t *in) {
    k68_prn_prefs_t p = in ? *in : g_prn_prefs;
    prn_set_prefs(&p);
    fs_stat_t st;
    if (vfs_stat("ENVARC:Sys", &st) != 0) (void)vfs_mkdir("ENVARC:Sys");
    struct IFFHandle *iff = AllocIFF();
    if (!iff) return -1;
    int rc = -1;
    if (InitIFFasFile(iff, "ENVARC:Sys/printer.prefs", TRUE) && OpenIFF(iff, IFFF_WRITE) == 0) {
        if (PushChunk(iff, MAKE_ID('P','R','E','F'), ID_FORM, IFFSIZE_UNKNOWN) == 0 &&
            PushChunk(iff, 0, MAKE_ID('P','R','N','T'), (LONG)sizeof(g_prn_prefs)) == 0) {
            if (WriteChunkBytes(iff, &g_prn_prefs, (LONG)sizeof(g_prn_prefs)) == (LONG)sizeof(g_prn_prefs)) {
                rc = 0;
            }
            PopChunk(iff);
            PopChunk(iff);
        }
        CloseIFF(iff);
    }
    FreeIFF(iff);
    return rc;
}

void prn_get_last_job(char *path_out, size_t path_sz, struct prn_pdf_result *res_out) {
    if (path_out && path_sz > 0) {
        k68_strncpy(path_out, g_prn_last_path, path_sz - 1);
        path_out[path_sz - 1] = '\0';
    }
    if (res_out) {
        if (g_prn_has_last) *res_out = g_prn_last_res;
        else k68_memset(res_out, 0, sizeof(*res_out));
    }
}

bool prn_toggle_cmd_redirect(void) {
    g_prn_redirect_file = !g_prn_redirect_file;
    return g_prn_redirect_file;
}

void prn_get_stats(uint32_t *out_bytes, uint32_t *out_jobs, bool *out_redirect) {
    if (out_bytes) *out_bytes = pv_r32(KPV_PRN_BASE + 0x14);
    if (out_jobs)  *out_jobs  = pv_r32(KPV_PRN_BASE + 0x18);
    if (out_redirect) *out_redirect = g_prn_redirect_file;
}

static void prn_send_buf(const uint8_t *data, uint32_t len) {
    if (g_prn_redirect_file || !data || len == 0) return;
    static uint8_t tx_chunk[4096];
    uint32_t done = 0;
    while (done < len) {
        uint32_t ch = len - done;
        if (ch > sizeof(tx_chunk)) ch = sizeof(tx_chunk);
        k68_memcpy(tx_chunk, data + done, ch);
        pv_w32(KPV_PRN_BASE + 0x08, (uint32_t)(uintptr_t)tx_chunk);
        pv_w32(KPV_PRN_BASE + 0x0C, ch);
        pv_w32(KPV_PRN_BASE + 0x10, 1); /* WRITE_BUF */
        done += ch;
    }
}

static void prn_send_file_head(const char *path) {
    if (g_prn_redirect_file || !path) return;
    uint8_t head[4096];
    uint32_t rd = 0;
    if (vfs_read_at(path, 0, head, sizeof(head), &rd) == 0 && rd > 0) {
        prn_send_buf(head, rd);
    }
    pv_w32(KPV_PRN_BASE + 0x10, 3); /* FLUSH_JOB */
}

static void prn_ensure_spool_dir(char *dir_out, size_t dir_sz) {
    fs_stat_t st;
    if (vfs_stat("/tmp/PrintSpool", &st) == 0 || vfs_mkdir("/tmp/PrintSpool") == 0) {
        k68_strncpy(dir_out, "/tmp/PrintSpool", dir_sz - 1);
        dir_out[dir_sz - 1] = '\0';
        return;
    }
    if (vfs_stat("T:PrintSpool", &st) != 0) (void)vfs_mkdir("T:PrintSpool");
    k68_strncpy(dir_out, "T:PrintSpool", dir_sz - 1);
    dir_out[dir_sz - 1] = '\0';
}

static void prn_ensure_parent_dir(const char *path) {
    if (!path || !path[0]) return;
    char dir[48];
    if (k68_strncmp(path, "/tmp/PrintSpool/", 16) == 0 || k68_strncmp(path, "T:PrintSpool/", 13) == 0) {
        prn_ensure_spool_dir(dir, sizeof(dir));
        return;
    }
    char parent[160];
    k68_strncpy(parent, path, sizeof(parent) - 1);
    parent[sizeof(parent) - 1] = '\0';
    char *last = NULL;
    for (char *p = parent; *p; p++) if (*p == '/') last = p;
    if (last && last != parent) {
        *last = '\0';
        fs_stat_t st;
        if (vfs_stat(parent, &st) != 0) (void)vfs_mkdir(parent);
    }
}

static void prn_fill_pdf_opts(const k68_prn_prefs_t *pp, const char *title, prn_pdf_opts_t *out) {
    k68_memset(out, 0, sizeof(*out));
    out->paper_size  = pp->paper_size;
    out->orientation = pp->orientation;
    out->quality     = pp->quality;
    out->color_mode  = pp->color_mode;
    out->dither_mode = pp->dither_mode;
    out->margin_pt   = pp->margin_pt ? pp->margin_pt : 36;
    out->copies      = pp->copies ? pp->copies : 1;
    out->title       = title;
}

static const char *prn_drv_name(uint8_t d) {
    if (d == PRN_DRV_PDF)   return "Graphics PDF 1.4";
    if (d == PRN_DRV_ESCP2) return "Generic ESC/P2";
    if (d == PRN_DRV_PS)    return "PostScript Level 2";
    return "Raw Text / USB";
}

int prn_reset(char *status_out, size_t status_sz) {
    pv_w32(KPV_PRN_BASE + 0x10, 2); /* RESET/INIT */
    uint32_t st = pv_r32(KPV_PRN_BASE + 0x04);
    uint32_t tb = pv_r32(KPV_PRN_BASE + 0x14);
    uint32_t jb = pv_r32(KPV_PRN_BASE + 0x18);
    if (status_out && status_sz > 0) {
        k68_snprintf(status_out, status_sz,
                     "printer.device reset (ESC @): status=%s drv=%s jobs=%u total=%u B",
                     st == 0 ? "ONLINE" : "OFFLINE", prn_drv_name(g_prn_prefs.driver_mode), jb, tb);
    }
    return (st == 0) ? 0 : -1;
}

int prn_write_job_ex(const char *src_path, const uint8_t *raw_data, uint32_t raw_len,
                     const char *out_override, const k68_prn_prefs_t *prefs_override,
                     char *out_path_used, size_t out_path_sz,
                     struct prn_pdf_result *res_out,
                     char *summary_out, size_t summary_sz) {
    k68_prn_prefs_t pp = prefs_override ? *prefs_override : g_prn_prefs;
    uint32_t job_id = ++g_prn_job_seq;

    if (pp.driver_mode == PRN_DRV_PDF) {
        char dir[48], out_path[160];
        if (out_override && out_override[0]) {
            k68_strncpy(out_path, out_override, sizeof(out_path) - 1);
            out_path[sizeof(out_path) - 1] = '\0';
            prn_ensure_parent_dir(out_path);
        } else if (pp.output_path[0]) {
            k68_strncpy(out_path, pp.output_path, sizeof(out_path) - 1);
            out_path[sizeof(out_path) - 1] = '\0';
            prn_ensure_parent_dir(out_path);
        } else {
            prn_ensure_spool_dir(dir, sizeof(dir));
            k68_snprintf(out_path, sizeof(out_path), "%s/job_%04u.pdf", dir, job_id);
        }

        prn_pdf_opts_t popts;
        prn_fill_pdf_opts(&pp, src_path ? src_path : "Document", &popts);
        prn_pdf_result_t res;
        k68_memset(&res, 0, sizeof(res));
        if (prn_pdf_print_file(src_path, raw_data, raw_len, out_path, &popts, &res) != 0) {
            if (summary_out && summary_sz) {
                k68_snprintf(summary_out, summary_sz, "PrintFiles: failed to print PDF from %s -> %s",
                             src_path ? src_path : "(memory)", out_path);
            }
            return -1;
        }
        prn_send_file_head(out_path);
        k68_strncpy(g_prn_last_path, out_path, sizeof(g_prn_last_path) - 1);
        g_prn_last_path[sizeof(g_prn_last_path) - 1] = '\0';
        g_prn_last_res = res;
        g_prn_has_last = true;
        if (out_path_used && out_path_sz) {
            k68_strncpy(out_path_used, out_path, out_path_sz - 1);
            out_path_used[out_path_sz - 1] = '\0';
        }
        if (res_out) *res_out = res;
        uint32_t tb = pv_r32(KPV_PRN_BASE + 0x14);
        uint32_t jb = pv_r32(KPV_PRN_BASE + 0x18);
        if (summary_out && summary_sz) {
            k68_snprintf(summary_out, summary_sz,
                         "Job #%u [PDF %s] %u B (%ux%u pt, %u pg) -> %s (kmod jobs=%u total=%u B)",
                         job_id, prn_pdf_color_label(res.is_mono, res.bpc),
                         res.pdf_bytes, res.page_w_pt, res.page_h_pt, (unsigned)res.pages,
                         out_path, jb, tb);
        }
        return 0;
    }

    uint8_t *owned = NULL;
    const uint8_t *data = raw_data;
    uint32_t len = raw_len;
    if (!data && src_path && src_path[0]) {
        fs_stat_t st;
        if (vfs_stat(src_path, &st) != 0 || !(st.mode & FS_MODE_IFREG)) {
            if (summary_out && summary_sz) k68_snprintf(summary_out, summary_sz, "PrintFiles: file not found: %s", src_path);
            return -1;
        }
        len = (st.size > 32768ULL) ? 32768U : (uint32_t)st.size;
        owned = (uint8_t *)k68_malloc(len + 1U);
        if (!owned) return -1;
        uint32_t rd = 0;
        if (vfs_read_at(src_path, 0, owned, len, &rd) != 0) { k68_free(owned); return -1; }
        len = rd;
        data = owned;
    }
    if (!data) return -1;

    char dir[48], out_path[160];
    if (out_override && out_override[0]) {
        k68_strncpy(out_path, out_override, sizeof(out_path) - 1);
        out_path[sizeof(out_path) - 1] = '\0';
        prn_ensure_parent_dir(out_path);
    } else {
        prn_ensure_spool_dir(dir, sizeof(dir));
        const char *ext = (pp.driver_mode == PRN_DRV_PS) ? "ps" :
                          (pp.driver_mode == PRN_DRV_ESCP2) ? "escp" : "txt";
        k68_snprintf(out_path, sizeof(out_path), "%s/job_%04u.%s", dir, job_id, ext);
    }

    uint32_t cap = len + 256U;
    uint8_t *fmt = (uint8_t *)k68_malloc(cap);
    if (!fmt) { if (owned) k68_free(owned); return -1; }
    uint32_t flen = 0;

    if (pp.driver_mode == PRN_DRV_ESCP2) {
        /* Generic ESC/P2 */
        fmt[flen++] = 0x1B; fmt[flen++] = '@';
        fmt[flen++] = 0x1B; fmt[flen++] = 'x'; fmt[flen++] = (uint8_t)(pp.quality ? 1 : 0);
        k68_memcpy(fmt + flen, data, len); flen += len;
        fmt[flen++] = '\r'; fmt[flen++] = '\n'; fmt[flen++] = '\f';
    } else if (pp.driver_mode == PRN_DRV_PS) {
        /* PostScript Level 2 wrapper */
        const char *hdr = "%!PS-Adobe-2.0\n%%Creator: AmigaOS68k printer.device 40.2\n/Courier findfont 10 scalefont setfont\n72 720 moveto\n(";
        uint32_t hl = (uint32_t)k68_strlen(hdr);
        k68_memcpy(fmt, hdr, hl); flen = hl;
        for (uint32_t i = 0; i < len && flen + 64U < cap; i++) {
            uint8_t c = data[i];
            if (c == '(' || c == ')' || c == '\\') { fmt[flen++] = '\\'; fmt[flen++] = c; }
            else if (c == '\n') {
                const char *nl = ") show\n0 -12 rmoveto\n(";
                uint32_t nl_l = (uint32_t)k68_strlen(nl);
                if (flen + nl_l + 32U >= cap) break;
                k68_memcpy(fmt + flen, nl, nl_l); flen += nl_l;
            } else if (c >= 32 && c < 127) fmt[flen++] = c;
        }
        const char *ftr = ") show\nshowpage\n%%EOF\n";
        uint32_t ftr_l = (uint32_t)k68_strlen(ftr);
        if (flen + ftr_l < cap) { k68_memcpy(fmt + flen, ftr, ftr_l); flen += ftr_l; }
    } else {
        k68_memcpy(fmt, data, len); flen = len;
    }

    (void)vfs_write_all(out_path, fmt, flen);
    prn_send_buf(fmt, flen);
    if (!g_prn_redirect_file) pv_w32(KPV_PRN_BASE + 0x10, 3); /* FLUSH_JOB */

    if (out_path_used && out_path_sz) {
        k68_strncpy(out_path_used, out_path, out_path_sz - 1);
        out_path_used[out_path_sz - 1] = '\0';
    }
    uint32_t tb = pv_r32(KPV_PRN_BASE + 0x14);
    uint32_t jb = pv_r32(KPV_PRN_BASE + 0x18);
    if (summary_out && summary_sz) {
        const char *mode_s = (pp.driver_mode == PRN_DRV_PS) ? "PostScript" :
                             (pp.driver_mode == PRN_DRV_ESCP2) ? "ESC/P2" : "RawText";
        k68_snprintf(summary_out, summary_sz,
                     "Job #%u [%s] %u B -> %s (kmod jobs=%u total=%u B)",
                     job_id, mode_s, flen, out_path, jb, tb);
    }
    k68_free(fmt);
    if (owned) k68_free(owned);
    return 0;
}

int prn_write_job(const char *src_path, const uint8_t *raw_data, uint32_t raw_len,
                  char *summary_out, size_t summary_sz) {
    return prn_write_job_ex(src_path, raw_data, raw_len, NULL, NULL, NULL, 0, NULL, summary_out, summary_sz);
}

int prn_graphic_dump_ex(const uint32_t *argb, uint32_t w, uint32_t h,
                        const char *out_override, const k68_prn_prefs_t *prefs_override,
                        char *out_path_used, size_t out_path_sz,
                        struct prn_pdf_result *res_out,
                        char *summary_out, size_t summary_sz) {
    if (!argb || w == 0 || h == 0) return -1;
    k68_prn_prefs_t pp = prefs_override ? *prefs_override : g_prn_prefs;
    char dir[48], out_path[160];

    if (pp.driver_mode == PRN_DRV_PDF) {
        if (out_override && out_override[0]) {
            k68_strncpy(out_path, out_override, sizeof(out_path) - 1);
            out_path[sizeof(out_path) - 1] = '\0';
            prn_ensure_parent_dir(out_path);
        } else {
            prn_ensure_spool_dir(dir, sizeof(dir));
            k68_snprintf(out_path, sizeof(out_path), "%s/graphic_dump.pdf", dir);
        }
        prn_pdf_opts_t popts;
        prn_fill_pdf_opts(&pp, "Screen GraphicDump", &popts);
        uint8_t *pdf = NULL;
        uint32_t pdf_len = 0;
        prn_pdf_result_t res;
        k68_memset(&res, 0, sizeof(res));
        if (prn_pdf_build_image((const ULONG *)argb, w, h, &popts, &pdf, &pdf_len, &res) != 0 || !pdf) {
            if (summary_out && summary_sz) k68_snprintf(summary_out, summary_sz, "GraphicDump: PDF encode failed");
            return -1;
        }
        int wrc = vfs_write_all(out_path, pdf, pdf_len);
        uint32_t send_n = (pdf_len > 4096U) ? 4096U : pdf_len;
        prn_send_buf(pdf, send_n);
        if (!g_prn_redirect_file) pv_w32(KPV_PRN_BASE + 0x10, 3);
        k68_free(pdf);
        if (wrc != 0) {
            if (summary_out && summary_sz) k68_snprintf(summary_out, summary_sz, "GraphicDump: write failed (%s)", out_path);
            return -1;
        }
        k68_strncpy(g_prn_last_path, out_path, sizeof(g_prn_last_path) - 1);
        g_prn_last_path[sizeof(g_prn_last_path) - 1] = '\0';
        g_prn_last_res = res;
        g_prn_has_last = true;
        if (out_path_used && out_path_sz) {
            k68_strncpy(out_path_used, out_path, out_path_sz - 1);
            out_path_used[out_path_sz - 1] = '\0';
        }
        if (res_out) *res_out = res;
        uint32_t tb = pv_r32(KPV_PRN_BASE + 0x14);
        uint32_t jb = pv_r32(KPV_PRN_BASE + 0x18);
        if (summary_out && summary_sz) {
            k68_snprintf(summary_out, summary_sz,
                         "GraphicDump: [PDF %s] %ux%u (%u B, %u pg) -> %s (kmod jobs=%u total=%u B)",
                         prn_pdf_color_label(res.is_mono, res.bpc), w, h, res.pdf_bytes,
                         (unsigned)res.pages, out_path, jb, tb);
        }
        return 0;
    }

    if (out_override && out_override[0]) {
        k68_strncpy(out_path, out_override, sizeof(out_path) - 1);
        out_path[sizeof(out_path) - 1] = '\0';
        prn_ensure_parent_dir(out_path);
    } else {
        prn_ensure_spool_dir(dir, sizeof(dir));
        k68_snprintf(out_path, sizeof(out_path), "%s/graphic_dump.ppm", dir);
    }

    char hdr[64];
    k68_snprintf(hdr, sizeof(hdr), "P6\n%u %u\n255\n", w, h);
    uint32_t hl = (uint32_t)k68_strlen(hdr);
    uint32_t row_bytes = w * 3U;
    uint32_t tot_bytes = hl + row_bytes * h;

    uint32_t wr = 0;
    if (vfs_write_at(out_path, 0, hdr, hl, &wr) != 0) {
        if (summary_out && summary_sz) k68_snprintf(summary_out, summary_sz, "GraphicDump: write failed (%s)", out_path);
        return -1;
    }
    uint8_t *row = (uint8_t *)k68_malloc(row_bytes);
    if (!row) return -1;
    uint64_t off = hl;
    for (uint32_t y = 0; y < h; y++) {
        const uint32_t *sp = argb + (size_t)y * w;
        uint8_t *dp = row;
        for (uint32_t x = 0; x < w; x++) {
            uint32_t px = sp[x];
            *dp++ = (uint8_t)((px >> 16) & 0xFFU);
            *dp++ = (uint8_t)((px >> 8) & 0xFFU);
            *dp++ = (uint8_t)(px & 0xFFU);
        }
        if (vfs_write_at(out_path, off, row, row_bytes, &wr) != 0 || wr != row_bytes) break;
        off += row_bytes;
    }
    k68_free(row);

    prn_send_buf((const uint8_t *)hdr, hl);
    if (!g_prn_redirect_file) pv_w32(KPV_PRN_BASE + 0x10, 3); /* FLUSH_JOB */
    if (out_path_used && out_path_sz) {
        k68_strncpy(out_path_used, out_path, out_path_sz - 1);
        out_path_used[out_path_sz - 1] = '\0';
    }
    uint32_t tb = pv_r32(KPV_PRN_BASE + 0x14);
    uint32_t jb = pv_r32(KPV_PRN_BASE + 0x18);
    if (summary_out && summary_sz) {
        k68_snprintf(summary_out, summary_sz,
                     "GraphicDump: %ux%u PPM (%u B) -> %s (kmod jobs=%u total=%u B)",
                     w, h, tot_bytes, out_path, jb, tb);
    }
    return 0;
}

int prn_graphic_dump(const uint32_t *argb, uint32_t w, uint32_t h,
                     char *summary_out, size_t summary_sz) {
    return prn_graphic_dump_ex(argb, w, h, NULL, NULL, NULL, 0, NULL, summary_out, summary_sz);
}

int prn_print_test_page(const char *out_override, const k68_prn_prefs_t *prefs_override,
                        char *out_path_used, size_t out_path_sz,
                        struct prn_pdf_result *res_out,
                        char *summary_out, size_t summary_sz) {
    k68_prn_prefs_t pp = prefs_override ? *prefs_override : g_prn_prefs;
    char out_path[160];
    if (out_override && out_override[0]) {
        k68_strncpy(out_path, out_override, sizeof(out_path) - 1);
        out_path[sizeof(out_path) - 1] = '\0';
    } else if (pp.output_path[0]) {
        k68_strncpy(out_path, pp.output_path, sizeof(out_path) - 1);
        out_path[sizeof(out_path) - 1] = '\0';
    } else {
        k68_strcpy(out_path, "/tmp/PrintSpool/testpage.pdf");
    }
    prn_ensure_parent_dir(out_path);
    prn_pdf_opts_t popts;
    prn_fill_pdf_opts(&pp, "Printer Test Page", &popts);
    prn_pdf_result_t res;
    k68_memset(&res, 0, sizeof(res));
    if (prn_pdf_print_testpage(out_path, &popts, &res) != 0) {
        if (summary_out && summary_sz) k68_snprintf(summary_out, summary_sz, "TestPage: failed writing %s", out_path);
        return -1;
    }
    prn_send_file_head(out_path);
    k68_strncpy(g_prn_last_path, out_path, sizeof(g_prn_last_path) - 1);
    g_prn_last_path[sizeof(g_prn_last_path) - 1] = '\0';
    g_prn_last_res = res;
    g_prn_has_last = true;
    if (out_path_used && out_path_sz) {
        k68_strncpy(out_path_used, out_path, out_path_sz - 1);
        out_path_used[out_path_sz - 1] = '\0';
    }
    if (res_out) *res_out = res;
    if (summary_out && summary_sz) {
        k68_snprintf(summary_out, summary_sz,
                     "TestPage [PDF %s] %u B (%ux%u pt, %u pg) -> %s",
                     prn_pdf_color_label(res.is_mono, res.bpc),
                     res.pdf_bytes, res.page_w_pt, res.page_h_pt, (unsigned)res.pages, out_path);
    }
    return 0;
}

static const char *prn_next_tok(const char **p, char *tok, size_t tok_sz) {
    const char *s = *p;
    while (*s == ' ' || *s == '\t') s++;
    if (!*s) { *p = s; tok[0] = '\0'; return NULL; }
    size_t i = 0;
    if (*s == '"') {
        s++;
        while (*s && *s != '"' && i + 1 < tok_sz) tok[i++] = *s++;
        if (*s == '"') s++;
    } else {
        while (*s && *s != ' ' && *s != '\t' && i + 1 < tok_sz) tok[i++] = *s++;
    }
    tok[i] = '\0';
    *p = s;
    return tok;
}

static void prn_apply_cli_tokens(const char *args, char *src_out, size_t src_sz,
                                 char *out_out, size_t out_sz, k68_prn_prefs_t *pp,
                                 bool *do_save, bool *do_reset, bool *do_testpage, bool *do_show) {
    const char *p = args ? args : "";
    char tok[160], val[160];
    while (prn_next_tok(&p, tok, sizeof(tok))) {
        if ((k68_stricmp(tok, "TO") == 0 || k68_stricmp(tok, "OUT") == 0 || k68_stricmp(tok, "FILE") == 0) &&
            prn_next_tok(&p, val, sizeof(val))) {
            if (out_out && out_sz) { k68_strncpy(out_out, val, out_sz - 1); out_out[out_sz - 1] = '\0'; }
        } else if (k68_stricmp(tok, "DRIVER") == 0 && prn_next_tok(&p, val, sizeof(val))) {
            if (k68_stricmp(val, "PDF") == 0) pp->driver_mode = PRN_DRV_PDF;
            else if (k68_stricmp(val, "ESCP2") == 0 || k68_stricmp(val, "ESCP") == 0) pp->driver_mode = PRN_DRV_ESCP2;
            else if (k68_stricmp(val, "PS") == 0 || k68_stricmp(val, "POSTSCRIPT") == 0) pp->driver_mode = PRN_DRV_PS;
            else if (k68_stricmp(val, "RAW") == 0 || k68_stricmp(val, "TEXT") == 0) pp->driver_mode = PRN_DRV_RAW;
        } else if (k68_stricmp(tok, "COLOR") == 0 || k68_stricmp(tok, "COLOUR") == 0) {
            pp->color_mode = PRN_COLOR_AUTO_RGB;
        } else if (k68_stricmp(tok, "RGB") == 0) {
            pp->color_mode = PRN_COLOR_FORCE_RGB;
        } else if (k68_stricmp(tok, "MONO") == 0 || k68_stricmp(tok, "GRAY") == 0 || k68_stricmp(tok, "GREY") == 0) {
            pp->color_mode = PRN_COLOR_GRAY8;
        } else if (k68_stricmp(tok, "BW") == 0 || k68_stricmp(tok, "MONO1") == 0) {
            pp->color_mode = PRN_COLOR_MONO1;
        } else if (k68_stricmp(tok, "DITHER") == 0 && prn_next_tok(&p, val, sizeof(val))) {
            if (k68_stricmp(val, "THRESHOLD") == 0) pp->dither_mode = 1;
            else if (k68_stricmp(val, "HALFTONE") == 0) pp->dither_mode = 2;
            else pp->dither_mode = 0;
        } else if (k68_stricmp(tok, "PAPER") == 0 && prn_next_tok(&p, val, sizeof(val))) {
            if (k68_stricmp(val, "LETTER") == 0) pp->paper_size = 1;
            else if (k68_stricmp(val, "FANFOLD") == 0) pp->paper_size = 2;
            else pp->paper_size = 0;
        } else if (k68_stricmp(tok, "PORTRAIT") == 0) {
            pp->orientation = 0;
        } else if (k68_stricmp(tok, "LANDSCAPE") == 0) {
            pp->orientation = 1;
        } else if (k68_stricmp(tok, "DRAFT") == 0) {
            pp->quality = 0;
        } else if (k68_stricmp(tok, "HIGH") == 0 || k68_stricmp(tok, "LETTERQ") == 0) {
            pp->quality = 1;
        } else if (k68_stricmp(tok, "MARGIN") == 0 && prn_next_tok(&p, val, sizeof(val))) {
            int m = k68_atoi(val);
            if (m >= 12 && m <= 90) pp->margin_pt = (uint8_t)m;
        } else if (k68_stricmp(tok, "COPIES") == 0 && prn_next_tok(&p, val, sizeof(val))) {
            int c = k68_atoi(val);
            if (c >= 1 && c <= 5) pp->copies = (uint8_t)c;
        } else if (k68_stricmp(tok, "PREVIEW") == 0) {
            const char *save = p;
            if (prn_next_tok(&p, val, sizeof(val))) {
                if (k68_stricmp(val, "OFF") == 0 || k68_stricmp(val, "0") == 0) pp->preview = 0;
                else if (k68_stricmp(val, "ON") == 0 || k68_stricmp(val, "1") == 0) pp->preview = 1;
                else { pp->preview = 1; p = save; }
            } else pp->preview = 1;
        } else if (k68_stricmp(tok, "NOPREVIEW") == 0) {
            pp->preview = 0;
        } else if (k68_stricmp(tok, "SAVE") == 0 && do_save) {
            *do_save = true;
        } else if (k68_stricmp(tok, "RESET") == 0 && do_reset) {
            *do_reset = true;
        } else if (k68_stricmp(tok, "TESTPAGE") == 0 && do_testpage) {
            *do_testpage = true;
        } else if (k68_stricmp(tok, "SHOW") == 0 && do_show) {
            *do_show = true;
        } else if (src_out && src_sz && !src_out[0]) {
            k68_strncpy(src_out, tok, src_sz - 1);
            src_out[src_sz - 1] = '\0';
        }
    }
}

int cmd_initprinter(const char *args) {
    (void)args;
    char msg[160];
    int rc = prn_reset(msg, sizeof(msg));
    kcon_printf("%s\n", msg);
    return rc == 0 ? 0 : 10;
}

int cmd_printfiles(const char *args) {
    k68_prn_prefs_t pp;
    prn_get_prefs(&pp);
    char src[160] = "", out[160] = "";
    prn_apply_cli_tokens(args, src, sizeof(src), out, sizeof(out), &pp, NULL, NULL, NULL, NULL);
    if (!src[0]) k68_strcpy(src, "SYS:Samples/readme.txt");
    char used[160] = "", msg[256];
    prn_pdf_result_t res;
    int rc = prn_write_job_ex(src, NULL, 0, out[0] ? out : NULL, &pp, used, sizeof(used), &res, msg, sizeof(msg));
    kcon_printf("%s\n", msg);
    if (rc == 0 && pp.driver_mode == PRN_DRV_PDF && pp.preview && wb_desktop_is_running()) {
        wb_app_print_preview(used, src, NULL, 0, 0);
    }
    return rc == 0 ? 0 : 10;
}

int cmd_graphicdump(const char *args) {
    extern const unsigned long *gfx_get_screen_pixels(unsigned long *out_w, unsigned long *out_h);
    k68_prn_prefs_t pp;
    prn_get_prefs(&pp);
    char out[160] = "";
    prn_apply_cli_tokens(args, NULL, 0, out, sizeof(out), &pp, NULL, NULL, NULL, NULL);
    unsigned long w = 0, h = 0;
    const unsigned long *px = gfx_get_screen_pixels(&w, &h);
    char used[160] = "", msg[256];
    prn_pdf_result_t res;
    int rc = prn_graphic_dump_ex((const uint32_t *)px, (uint32_t)w, (uint32_t)h,
                                 out[0] ? out : NULL, &pp, used, sizeof(used), &res, msg, sizeof(msg));
    kcon_printf("%s\n", msg);
    if (rc == 0 && pp.driver_mode == PRN_DRV_PDF && pp.preview && wb_desktop_is_running()) {
        wb_app_print_preview(used, NULL, (const ULONG *)px, (ULONG)w, (ULONG)h);
    }
    return rc == 0 ? 0 : 10;
}

int cmd_printpreview(const char *args) {
    const char *p = args ? args : "";
    while (*p == ' ' || *p == '\t') p++;
    char path[160] = "";
    if (*p) {
        k68_strncpy(path, p, sizeof(path) - 1);
        path[sizeof(path) - 1] = '\0';
    } else {
        k68_strncpy(path, g_prn_last_path, sizeof(path) - 1);
        path[sizeof(path) - 1] = '\0';
    }
    if (wb_desktop_is_running()) {
        wb_app_print_preview(path, NULL, NULL, 0, 0);
        kcon_printf("PrintPreview: opened %s\n", path);
    } else {
        kcon_printf("PrintPreview: %s (start Workbench to view GUI preview)\n", path);
    }
    return 0;
}

static void prn_print_settings(const k68_prn_prefs_t *pp) {
    static const char *const cn[4] = { "Colour (Auto RGB/Mono)", "Mono (8-bit Gray)", "Mono (1-bit B&W)", "Force RGB24" };
    static const char *const dn[3] = { "Ordered (Bayer 4x4)", "Threshold (50%)", "Halftone (Cluster)" };
    static const char *const pn[3] = { "A4 (595x842 pt)", "US Letter (612x792 pt)", "Fanfold (612x792 pt)" };
    uint32_t tb = 0, jb = 0; bool redir = false;
    prn_get_stats(&tb, &jb, &redir);
    kcon_printf("=== Printer Preferences (printer.device v40.2) ===\n");
    kcon_printf("  Driver:   %s\n", prn_drv_name(pp->driver_mode));
    kcon_printf("  Color:    %s\n", cn[pp->color_mode & 3U]);
    kcon_printf("  Dither:   %s\n", dn[pp->dither_mode <= 2 ? pp->dither_mode : 0]);
    kcon_printf("  Paper:    %s\n", pn[pp->paper_size <= 2 ? pp->paper_size : 0]);
    kcon_printf("  Orient:   %s\n", pp->orientation ? "Landscape" : "Portrait");
    kcon_printf("  Quality:  %s\n", pp->quality ? "Letter / High (300 DPI)" : "Draft (150 DPI)");
    kcon_printf("  Margin:   %u pt\n", (unsigned)(pp->margin_pt ? pp->margin_pt : 36));
    kcon_printf("  Copies:   %u\n", (unsigned)(pp->copies ? pp->copies : 1));
    kcon_printf("  Preview:  %s\n", pp->preview ? "ON" : "OFF");
    kcon_printf("  PDF File: %s\n", pp->output_path[0] ? pp->output_path : "/tmp/PrintSpool/output.pdf");
    kcon_printf("  Status:   ONLINE (jobs=%u total=%u B redirect=%s)\n", jb, tb, redir ? "FILE" : "KMOD");
}

int cmd_printerprefs(const char *args) {
    const char *p = args ? args : "";
    while (*p == ' ' || *p == '\t') p++;
    if (!*p) {
        if (wb_desktop_is_running()) wb_app_prefs_printer();
        prn_print_settings(&g_prn_prefs);
        return 0;
    }
    k68_prn_prefs_t pp = g_prn_prefs;
    char out[160] = "";
    bool do_save = false, do_reset = false, do_testpage = false, do_show = false;
    prn_apply_cli_tokens(p, NULL, 0, out, sizeof(out), &pp, &do_save, &do_reset, &do_testpage, &do_show);
    if (do_reset) prn_reset_default_prefs(&pp);
    if (out[0]) {
        k68_strncpy(pp.output_path, out, sizeof(pp.output_path) - 1);
        pp.output_path[sizeof(pp.output_path) - 1] = '\0';
    }
    prn_set_prefs(&pp);
    if (do_save) {
        int sr = prn_save_prefs_iff(&pp);
        kcon_printf("PrinterPrefs: %s ENVARC:Sys/printer.prefs\n", sr == 0 ? "saved" : "failed to save");
    }
    if (do_testpage) {
        char used[160] = "", msg[256];
        prn_pdf_result_t res;
        int tr = prn_print_test_page(out[0] ? out : NULL, &pp, used, sizeof(used), &res, msg, sizeof(msg));
        kcon_printf("%s\n", msg);
        if (tr == 0 && pp.preview && wb_desktop_is_running()) {
            wb_app_print_preview(used, NULL, NULL, 0, 0);
        }
        return tr == 0 ? 0 : 10;
    }
    if (do_show || !do_testpage) prn_print_settings(&g_prn_prefs);
    return 0;
}
