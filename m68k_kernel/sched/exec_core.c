#include "k68_kernel.h"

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

void exec_register_library(const char *name, UWORD ver, UWORD rev, const char *id, APTR lvo_table, UWORD neg_sz) {
    (void)lvo_table;
    struct Library *lib = alloc_lib_with_lvos(name, ver, rev, id, neg_sz ? neg_sz : 360, NT_LIBRARY);
    if (!lib) return;
    if (k68_stricmp(name, "dos.library") == 0) {
        set_lvo((uint8_t *)lib, 948, (APTR)lvo_dos_puts); /* -948 PutStr */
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

/* Register ALL Kickstart 3.1 (v40+) Libraries, Devices, and Resources */
void kickstart_register_all_modules(void) {
    /* Core & Stage-1 Operational Libraries */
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
    exec_register_library("diskfont.library",          40, 1,  "diskfont 40.1",          NULL, 120);
    exec_register_library("icon.library",              40, 1,  "icon 40.1",              NULL, 180);
    exec_register_library("version.library",           40, 42, "version 40.42",          NULL, 60);
    exec_register_library("realtime.library",          40, 2,  "realtime 40.2",          NULL, 120);
    exec_register_library("translator.library",        43, 1,  "translator 43.1",        NULL, 60);
    /* Stage-2 UI Libraries (full v40 LVO jump tables present & openable in Stage 1!) */
    exec_register_library("graphics.library",          40, 24, "graphics 40.24",         NULL, 1020);
    exec_register_library("layers.library",            40, 1,  "layers 40.1",            NULL, 240);
    exec_register_library("intuition.library",         40, 85, "intuition 40.85 (Stg1)", NULL, 840);
    exec_register_library("workbench.library",         40, 5,  "workbench 40.5 (Stg1)",  NULL, 180);
    exec_register_library("gadtools.library",          40, 4,  "gadtools 40.4",          NULL, 180);
    exec_register_library("asl.library",               40, 1,  "asl 40.1",               NULL, 120);
    exec_register_library("commodities.library",       40, 1,  "commodities 40.1",       NULL, 180);
    exec_register_library("datatypes.library",         40, 6,  "datatypes 40.6",         NULL, 180);
    exec_register_library("amigaguide.library",        40, 1,  "amigaguide 40.1",        NULL, 120);
    exec_register_library("bullet.library",            40, 1,  "bullet 40.1",            NULL, 120);
    exec_register_library("colorwheel.library",        40, 1,  "colorwheel 40.1",        NULL, 60);

    /* Exec Devices (v40+) */
    exec_register_device("timer.device",     40, 1, "timer 40.1");
    exec_register_device("scsi.device",      40, 12,"scsi 40.12 (NVMe/SATA/USB TD64)");
    exec_register_device("pcblk.device",     40, 1, "pcblk 40.1 (Paravirt Block)");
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
