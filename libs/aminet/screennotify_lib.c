/* Clean-room screennotify.library v1.0 (on-disk Amiga Hunk shared library).
 * Replaces placeholder in SYS:Libs/screennotify.library with a genuine
 * Exec client notification registry.
 * LVOs:
 *   -30 AddCloseScreenClient  -36 RemCloseScreenClient
 *   -42 AddPubScreenClient    -48 RemPubScreenClient
 *   -54 AddWorkbenchClient    -60 RemWorkbenchClient
 */
#include "aminet_lib_common.h"

#define MAX_SN_CLIENTS 32

typedef struct {
    struct MsgPort *port;
    APTR target;
    BYTE pri;
    UBYTE kind; /* 1=close, 2=pub, 3=wb */
    UBYTE used;
    UBYTE pad;
} sn_client_t;

static sn_client_t g_clients[MAX_SN_CLIENTS];

struct Library *sn_init(struct Library *lib, APTR seg, struct Library *sysbase) {
    (void)seg;
    g_sysbase = sysbase;
    memset(g_clients, 0, sizeof(g_clients));
    return lib;
}

static APTR sn_add(UBYTE kind, APTR target, struct MsgPort *port, BYTE pri) {
    if (!port) return NULL;
    for (int i = 0; i < MAX_SN_CLIENTS; i++) {
        if (!g_clients[i].used) {
            g_clients[i].used = 1;
            g_clients[i].kind = kind;
            g_clients[i].target = target;
            g_clients[i].port = port;
            g_clients[i].pri = pri;
            return &g_clients[i];
        }
    }
    return NULL;
}

static BOOL sn_rem(APTR handle) {
    for (int i = 0; i < MAX_SN_CLIENTS; i++) {
        if (&g_clients[i] == handle && g_clients[i].used) {
            g_clients[i].used = 0;
            return TRUE;
        }
    }
    return FALSE;
}

APTR c_AddCloseScreenClient(APTR scr, struct MsgPort *port, LONG pri) { return sn_add(1, scr, port, (BYTE)pri); }
BOOL c_RemCloseScreenClient(APTR h) { return sn_rem(h); }
APTR c_AddPubScreenClient(struct MsgPort *port, LONG pri) { return sn_add(2, NULL, port, (BYTE)pri); }
BOOL c_RemPubScreenClient(APTR h) { return sn_rem(h); }
APTR c_AddWorkbenchClient(struct MsgPort *port, LONG pri) { return sn_add(3, NULL, port, (BYTE)pri); }
BOOL c_RemWorkbenchClient(APTR h) { return sn_rem(h); }

AMINET_LIB_BASE_STUBS(sn, sn_init)
LVO_FN3(_sn_addclose, c_AddCloseScreenClient, "%a0", "%a1", "%d0")
LVO_FN1(_sn_remclose, c_RemCloseScreenClient, "%a0")
LVO_FN2(_sn_addpub,   c_AddPubScreenClient,   "%a0", "%d0")
LVO_FN1(_sn_rempub,   c_RemPubScreenClient,   "%a0")
LVO_FN2(_sn_addwb,    c_AddWorkbenchClient,   "%a0", "%d0")
LVO_FN1(_sn_remwb,    c_RemWorkbenchClient,   "%a0")

static const ULONG g_sn_functable[] __attribute__((used, section(".text.romtag"))) = {
    (ULONG)_sn_open_entry, (ULONG)_sn_close_entry, (ULONG)_sn_expunge_entry, (ULONG)_sn_extfunc_entry,
    (ULONG)_sn_addclose, /* -30 */
    (ULONG)_sn_remclose, /* -36 */
    (ULONG)_sn_addpub,   /* -42 */
    (ULONG)_sn_rempub,   /* -48 */
    (ULONG)_sn_addwb,    /* -54 */
    (ULONG)_sn_remwb,    /* -60 */
    0xFFFFFFFFUL
};
AMINET_LIB_ROMTAG(sn, "screennotify.library", "screennotify 1.0 (Clean-Room)", 1)
