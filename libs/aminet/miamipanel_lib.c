/* Clean-room miamipanel.library v1.2 (on-disk Amiga Hunk shared library).
 * Tracks MiamiDX/Roadshow interface panel state. 0 B ROM cost.
 */
#include "aminet_lib_common.h"

struct PanelIf {
    int   used;
    LONG  unit;
    LONG  state;
    char  name[32];
};

static struct PanelIf g_pifs[8];
static LONG g_panel_inited = 0;

static void mp_copy(char *d, const char *s, int cap) {
    int i = 0;
    if (!d || cap <= 0) return;
    if (s) { while (i + 1 < cap && s[i]) { d[i] = s[i]; i++; } }
    d[i] = '\0';
}

LONG c_mp_init(APTR synch_fn, APTR asynch_fn, ULONG flags, APTR tags) {
    (void)synch_fn; (void)asynch_fn; (void)flags; (void)tags;
    g_panel_inited = 1;
    return 0;
}
void c_mp_cleanup(void) { g_panel_inited = 0; }
ULONG c_mp_get_async(void) { return 0; }
LONG c_mp_add_if(LONG unit, const char *name, LONG state, ULONG speed, ULONG flags) {
    (void)speed; (void)flags;
    for (int i = 0; i < 8; i++) {
        if (!g_pifs[i].used || g_pifs[i].unit == unit) {
            g_pifs[i].used = 1; g_pifs[i].unit = unit; g_pifs[i].state = state;
            mp_copy(g_pifs[i].name, name ? name : "eth0", 32);
            return 0;
        }
    }
    return -1;
}
void c_mp_del_if(LONG unit) {
    for (int i = 0; i < 8; i++) if (g_pifs[i].used && g_pifs[i].unit == unit) g_pifs[i].used = 0;
}
void c_mp_set_state(LONG unit, LONG state, ULONG speed) {
    (void)speed;
    for (int i = 0; i < 8; i++) if (g_pifs[i].used && g_pifs[i].unit == unit) g_pifs[i].state = state;
}
void c_mp_report(LONG unit, ULONG rate, ULONG now, ULONG total_in, ULONG total_out) {
    (void)unit; (void)rate; (void)now; (void)total_in; (void)total_out;
}
void c_mp_to_front(void) {}
ULONG c_mp_version(void) { return (1U << 16) | 2U; }

struct Library *miamipanel_init(struct Library *lib, APTR seglist, struct Library *sysbase) {
    (void)seglist; (void)sysbase;
    memset(g_pifs, 0, sizeof(g_pifs));
    lib->lib_Version = 1;
    lib->lib_Revision = 2;
    return lib;
}

AMINET_LIB_BASE_STUBS(miamipanel, miamipanel_init)
LVO_FN4(_mp_init,    c_mp_init,      "%a0", "%a1", "%d0", "%a2")
LVO_FN0(_mp_cleanup, c_mp_cleanup)
LVO_FN0(_mp_async,   c_mp_get_async)
LVO_FN5(_mp_addif,   c_mp_add_if,    "%d0", "%a0", "%d1", "%d2", "%d3")
LVO_FN1(_mp_delif,   c_mp_del_if,    "%d0")
LVO_FN3(_mp_state,   c_mp_set_state, "%d0", "%d1", "%d2")
LVO_FN5(_mp_report,  c_mp_report,    "%d0", "%d1", "%d2", "%d3", "%d4")
LVO_FN0(_mp_front,   c_mp_to_front)
LVO_FN0(_mp_ver,     c_mp_version)

static const APTR g_miamipanel_functable[] __attribute__((section(".rodata"))) = {
    (APTR)_miamipanel_open_entry,
    (APTR)_miamipanel_close_entry,
    (APTR)_miamipanel_expunge_entry,
    (APTR)_miamipanel_extfunc_entry,
    (APTR)_mp_init,    /* -30 MiamiPanelInit */
    (APTR)_mp_cleanup, /* -36 MiamiPanelCleanup */
    (APTR)_mp_async,   /* -42 MiamiPanelGetAsyncMsg */
    (APTR)_mp_addif,   /* -48 MiamiPanelAddInterface */
    (APTR)_mp_delif,   /* -54 MiamiPanelDelInterface */
    (APTR)_mp_state,   /* -60 MiamiPanelSetInterfaceState */
    (APTR)_mp_report,  /* -66 MiamiPanelInterfaceReport */
    (APTR)_mp_front,   /* -72 MiamiPanelToFront */
    (APTR)_mp_ver,     /* -78 MiamiPanelGetVersion */
    (APTR)0xFFFFFFFFUL
};

AMINET_LIB_ROMTAG(miamipanel, "miamipanel.library", "miamipanel 1.2 (Ai-X MiamiDX compat)", 1)
