#include "ukernel.h"

/* Clean-room USB 3.x xHCI Host Controller + HID (Kbd/Mouse/Gamepad) + MSC BOT */
typedef struct __attribute__((packed)) {
    uint32_t d0, d1, d2, d3;
} xhci_trb_t;

#define TRB_NORMAL        1U
#define TRB_SETUP         2U
#define TRB_DATA          3U
#define TRB_STATUS        4U
#define TRB_LINK          6U
#define TRB_ENABLE_SLOT   9U
#define TRB_ADDRESS_DEV   11U
#define TRB_CONFIG_EP     12U
#define TRB_TRANSFER_EVT  32U
#define TRB_CMD_COMP_EVT  33U
#define TRB_PORT_CHG_EVT  34U

#define XHCI_RING_SIZE 64

typedef struct {
    volatile uint8_t *cap;
    volatile uint8_t *op;
    volatile uint8_t *rt;
    volatile uint32_t *db;
    uint32_t max_slots, max_ports, ctx_size;
    uint64_t *dcbaa;      uint64_t dcbaa_phys;
    xhci_trb_t *cmd_ring; uint64_t cmd_phys;
    uint32_t cmd_idx, cmd_cycle;
    xhci_trb_t *evt_ring; uint64_t evt_phys;
    uint32_t evt_idx, evt_cycle;
    void *erst;           uint64_t erst_phys;
} xhci_ctrl_t;

typedef struct {
    xhci_ctrl_t *ctrl;
    uint8_t slot_id;
    uint8_t port_num;
    uint8_t speed;
    void *out_ctx; uint64_t out_ctx_phys;
    void *in_ctx;  uint64_t in_ctx_phys;
    xhci_trb_t *ep_rings[32];
    uint64_t ep_ring_phys[32];
    uint32_t ep_idx[32];
    uint32_t ep_cycle[32];
    uint8_t *dma_buf; uint64_t dma_phys;
} xhci_dev_t;

static xhci_ctrl_t g_xhci;
static xhci_dev_t  g_xhci_devs[16];
static int g_xhci_dev_count = 0;

static inline uint32_t xr32(volatile uint8_t *b, uint32_t o) { return *(volatile uint32_t *)(b + o); }
static inline void xw32(volatile uint8_t *b, uint32_t o, uint32_t v) { *(volatile uint32_t *)(b + o) = v; }
static inline void xw64(volatile uint8_t *b, uint32_t o, uint64_t v) {
    xw32(b, o, (uint32_t)v);
    xw32(b, o + 4, (uint32_t)(v >> 32));
}

static void trb_enqueue(xhci_trb_t *ring, uint64_t ring_phys, uint32_t *idx, uint32_t *cycle,
                        uint32_t d0, uint32_t d1, uint32_t d2, uint32_t d3_no_cycle) {
    if (*idx >= XHCI_RING_SIZE - 1) {
        ring[*idx].d0 = (uint32_t)ring_phys;
        ring[*idx].d1 = (uint32_t)(ring_phys >> 32);
        ring[*idx].d2 = 0;
        ring[*idx].d3 = (TRB_LINK << 10) | (1U << 1) | *cycle; /* TC=1 */
        *idx = 0;
        *cycle ^= 1;
    }
    ring[*idx].d0 = d0;
    ring[*idx].d1 = d1;
    ring[*idx].d2 = d2;
    ring[*idx].d3 = d3_no_cycle | *cycle;
    (*idx)++;
}

static int xhci_wait_event(xhci_ctrl_t *x, uint32_t want_type, xhci_trb_t *out, int timeout_iters) {
    for (int t = 0; t < timeout_iters; t++) {
        volatile xhci_trb_t *ev = &x->evt_ring[x->evt_idx];
        uint32_t d3 = ev->d3;
        if ((d3 & 1U) == x->evt_cycle) {
            uint32_t type = (d3 >> 10) & 0x3FU;
            if (out) { out->d0 = ev->d0; out->d1 = ev->d1; out->d2 = ev->d2; out->d3 = d3; }
            x->evt_idx++;
            if (x->evt_idx >= XHCI_RING_SIZE) {
                x->evt_idx = 0;
                x->evt_cycle ^= 1;
            }
            uint64_t erdp = x->evt_phys + (uint64_t)x->evt_idx * sizeof(xhci_trb_t);
            xw64(x->rt, 0x38, erdp | (1ULL << 3)); /* EHB=1 */
            if (type == want_type) return 0;
            if (want_type == 0) return (int)type;
            /* Ignore port status change events while waiting for command/transfer */
        }
        cpu_pause();
    }
    return -1;
}

static int xhci_send_cmd(xhci_ctrl_t *x, uint32_t d0, uint32_t d1, uint32_t d2, uint32_t d3_nc, xhci_trb_t *ev) {
    trb_enqueue(x->cmd_ring, x->cmd_phys, &x->cmd_idx, &x->cmd_cycle, d0, d1, d2, d3_nc);
    x->db[0] = 0;
    if (xhci_wait_event(x, TRB_CMD_COMP_EVT, ev, 2000000) != 0) return -1;
    uint32_t cc = (ev->d2 >> 24) & 0xFF;
    return (cc == 1) ? 0 : -(int)cc;
}

static void xhci_alloc_ep_ring(xhci_dev_t *dev, uint32_t dci) {
    if (dev->ep_rings[dci]) return;
    dev->ep_rings[dci] = (xhci_trb_t *)dma_alloc_coherent(4096, &dev->ep_ring_phys[dci]);
    dev->ep_idx[dci] = 0;
    dev->ep_cycle[dci] = 1;
}

static uint32_t speed_default_mps(uint8_t speed) {
    if (speed == 4) return 512; /* SuperSpeed */
    if (speed == 3 || speed == 2) return 64; /* HS / FS */
    return 8; /* LS */
}

int xhci_control_xfer(uk_usb_iface_t *u, uint8_t req_type, uint8_t req,
                      uint16_t val, uint16_t idx, void *buf, uint16_t len) {
    xhci_dev_t *d = (xhci_dev_t *)u->ctrl_priv;
    xhci_ctrl_t *x = d->ctrl;
    uint32_t dci = 1; /* EP0 */
    uint32_t trt = (len == 0) ? 0 : ((req_type & 0x80) ? 3U : 2U);

    if (len > 0 && !(req_type & 0x80) && buf) kmemcpy(d->dma_buf, buf, len);
    uint32_t sd0 = (uint32_t)req_type | ((uint32_t)req << 8) | ((uint32_t)val << 16);
    uint32_t sd1 = (uint32_t)idx | ((uint32_t)len << 16);
    trb_enqueue(d->ep_rings[dci], d->ep_ring_phys[dci], &d->ep_idx[dci], &d->ep_cycle[dci],
                sd0, sd1, 8U, (TRB_SETUP << 10) | (1U << 6) | (trt << 16));
    if (len > 0) {
        uint32_t dir = (req_type & 0x80) ? (1U << 16) : 0;
        trb_enqueue(d->ep_rings[dci], d->ep_ring_phys[dci], &d->ep_idx[dci], &d->ep_cycle[dci],
                    (uint32_t)d->dma_phys, (uint32_t)(d->dma_phys >> 32), len,
                    (TRB_DATA << 10) | dir);
    }
    uint32_t st_dir = (len > 0 && (req_type & 0x80)) ? 0 : (1U << 16);
    trb_enqueue(d->ep_rings[dci], d->ep_ring_phys[dci], &d->ep_idx[dci], &d->ep_cycle[dci],
                0, 0, 0, (TRB_STATUS << 10) | (1U << 5) | st_dir); /* IOC=1 */
    x->db[d->slot_id] = dci;

    xhci_trb_t ev;
    if (xhci_wait_event(x, TRB_TRANSFER_EVT, &ev, 2000000) != 0) return -1;
    uint32_t cc = (ev.d2 >> 24) & 0xFF;
    if (cc != 1 && cc != 13) return -(int)cc; /* Success or Short Packet */
    if (len > 0 && (req_type & 0x80) && buf) kmemcpy(buf, d->dma_buf, len);
    return 0;
}

static uint32_t ep_to_dci(uint8_t ep_addr) {
    uint32_t num = ep_addr & 0x0F;
    uint32_t is_in = (ep_addr & 0x80) ? 1 : 0;
    return num * 2 + is_in;
}

int xhci_bulk_xfer(uk_usb_iface_t *u, bool dir_in, void *buf, uint32_t len, uint32_t *actual) {
    xhci_dev_t *d = (xhci_dev_t *)u->ctrl_priv;
    xhci_ctrl_t *x = d->ctrl;
    uint8_t ep = dir_in ? u->ep_in : u->ep_out;
    uint32_t dci = ep_to_dci(ep);
    if (!d->ep_rings[dci] || len > 16384) return -1;
    if (!dir_in && len > 0) kmemcpy(d->dma_buf, buf, len);
    trb_enqueue(d->ep_rings[dci], d->ep_ring_phys[dci], &d->ep_idx[dci], &d->ep_cycle[dci],
                (uint32_t)d->dma_phys, (uint32_t)(d->dma_phys >> 32), len,
                (TRB_NORMAL << 10) | (1U << 5)); /* IOC=1 */
    x->db[d->slot_id] = dci;
    xhci_trb_t ev;
    if (xhci_wait_event(x, TRB_TRANSFER_EVT, &ev, 3000000) != 0) return -1;
    uint32_t cc = (ev.d2 >> 24) & 0xFF;
    uint32_t rem = ev.d2 & 0xFFFFFFU;
    if (cc != 1 && cc != 13) return -(int)cc;
    uint32_t xferred = (len >= rem) ? (len - rem) : len;
    if (dir_in && xferred > 0) kmemcpy(buf, d->dma_buf, xferred);
    if (actual) *actual = xferred;
    return 0;
}

int xhci_intr_poll(uk_usb_iface_t *u, void *buf, uint16_t len, uint32_t *actual) {
    /* Non-blocking single-shot poll: arm TRB once, drain event if ready */
    xhci_dev_t *d = (xhci_dev_t *)u->ctrl_priv;
    xhci_ctrl_t *x = d->ctrl;
    uint32_t dci = ep_to_dci(u->ep_in);
    if (!d->ep_rings[dci]) return -1;
    trb_enqueue(d->ep_rings[dci], d->ep_ring_phys[dci], &d->ep_idx[dci], &d->ep_cycle[dci],
                (uint32_t)d->dma_phys, (uint32_t)(d->dma_phys >> 32), len,
                (TRB_NORMAL << 10) | (1U << 5));
    x->db[d->slot_id] = dci;
    xhci_trb_t ev;
    if (xhci_wait_event(x, TRB_TRANSFER_EVT, &ev, 1000) != 0) return -1;
    uint32_t cc = (ev.d2 >> 24) & 0xFF;
    if (cc != 1 && cc != 13) return -1;
    kmemcpy(buf, d->dma_buf, len);
    if (actual) *actual = len - (ev.d2 & 0xFFFFFFU);
    return 0;
}

static int xhci_configure_endpoint(xhci_dev_t *d, uint8_t ep_addr, uint8_t ep_type, uint16_t maxpkt, uint8_t interval) {
    uint32_t dci = ep_to_dci(ep_addr);
    xhci_alloc_ep_ring(d, dci);
    uint8_t *in = (uint8_t *)d->in_ctx;
    kmemset(in, 0, 4096);
    uint32_t *icc = (uint32_t *)in;
    icc[1] = (1U << 0) | (1U << dci); /* add slot + endpoint */
    uint32_t *slot = (uint32_t *)(in + d->ctrl->ctx_size);
    slot[0] = (d->speed << 20) | (dci << 27);
    slot[1] = ((uint32_t)d->port_num << 16);
    uint32_t *ep = (uint32_t *)(in + (1 + dci) * d->ctrl->ctx_size);
    uint32_t xhci_eptype = ep_type & 3U; /* 2=Bulk, 3=Interrupt */
    if (ep_addr & 0x80) xhci_eptype |= 4U; /* IN */
    ep[0] = ((uint32_t)(interval ? interval : 4) << 16);
    ep[1] = (3U << 1) | (xhci_eptype << 3) | ((uint32_t)maxpkt << 16);
    ep[2] = (uint32_t)d->ep_ring_phys[dci] | 1U;
    ep[3] = (uint32_t)(d->ep_ring_phys[dci] >> 32);
    ep[4] = maxpkt;

    xhci_trb_t ev;
    return xhci_send_cmd(d->ctrl, (uint32_t)d->in_ctx_phys, (uint32_t)(d->in_ctx_phys >> 32),
                         0, (TRB_CONFIG_EP << 10) | ((uint32_t)d->slot_id << 24), &ev);
}

/* ==================== USB HID Driver ==================== */
static uk_usb_iface_t g_hid_ifaces[8];
static int g_hid_count = 0;
static uint8_t g_prev_keys[8][6];

/* USB HID Usage ID -> ASCII (unshifted, shifted) */
static const char g_hid_ascii_lo[128] = {
    0,0,0,0,'a','b','c','d','e','f','g','h','i','j','k','l','m','n','o','p','q','r','s','t','u','v','w','x','y','z',
    '1','2','3','4','5','6','7','8','9','0','\n',0x1B,'\b','\t',' ','-','=','[',']','\\','#',';','\'','`',',','.','/'
};
static const char g_hid_ascii_hi[128] = {
    0,0,0,0,'A','B','C','D','E','F','G','H','I','J','K','L','M','N','O','P','Q','R','S','T','U','V','W','X','Y','Z',
    '!','@','#','$','%','^','&','*','(',')','\n',0x1B,'\b','\t',' ','_','+','{','}','|','~',':','"','~','<','>','?'
};

/* USB HID Usage ID -> Amiga Rawkey translation table (clean-room) */
static const uint8_t g_hid_to_amiga_rawkey[128] = {
    /* 0x00..0x03 */ 0x00, 0x00, 0x00, 0x00,
    /* 0x04..0x09 a..f */ 0x20, 0x35, 0x33, 0x22, 0x12, 0x23,
    /* 0x0A..0x0F g..l */ 0x24, 0x25, 0x17, 0x26, 0x27, 0x28,
    /* 0x10..0x15 m..r */ 0x37, 0x36, 0x18, 0x19, 0x10, 0x13,
    /* 0x16..0x1B s..x */ 0x21, 0x14, 0x16, 0x34, 0x11, 0x32,
    /* 0x1C..0x1D y..z */ 0x15, 0x31,
    /* 0x1E..0x27 1..0 */ 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A,
    /* 0x28 Enter, 0x29 Esc, 0x2A BS, 0x2B Tab, 0x2C Space */ 0x44, 0x45, 0x41, 0x42, 0x40,
    /* 0x2D - 0x2E = 0x2F [ 0x30 ] 0x31 \ 0x32 # */ 0x0B, 0x0C, 0x1A, 0x1B, 0x0D, 0x2B,
    /* 0x33 ; 0x34 ' 0x35 ` 0x36 , 0x37 . 0x38 / 0x39 Caps */ 0x29, 0x2A, 0x00, 0x38, 0x39, 0x3A, 0x62,
    /* 0x3A..0x43 F1..F10 */ 0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59,
    /* 0x44 F11, 0x45 F12, 0x46 PrtSc, 0x47 ScrLk, 0x48 Pause */ 0x5A, 0x5B, 0x5D, 0x5E, 0x5F,
    /* 0x49 Ins(Help), 0x4A Home, 0x4B PgUp, 0x4C Del, 0x4D End, 0x4E PgDn */ 0x5F, 0x4C, 0x4C, 0x46, 0x4D, 0x4D,
    /* 0x4F Right, 0x50 Left, 0x51 Down, 0x52 Up */ 0x4E, 0x4F, 0x4D, 0x4C,
    /* 0x53 NumLk, 0x54..0x58 KP / * - + Enter */ 0x5A, 0x5C, 0x5D, 0x4A, 0x5E, 0x43,
    /* 0x59..0x62 KP 1..0, 0x63 KP . */ 0x1D, 0x1E, 0x1F, 0x2D, 0x2E, 0x2F, 0x3D, 0x3E, 0x3F, 0x0F, 0x3C,
    /* 0x64..0x7F */ 0x30, 0x5F
};

static uint8_t hid_to_amiga_rawkey(uint8_t usage) {
    return (usage < 128) ? g_hid_to_amiga_rawkey[usage] : 0;
}

static void usb_hid_poll_all(void) {
    for (int i = 0; i < g_hid_count; i++) {
        uk_usb_iface_t *u = &g_hid_ifaces[i];
        if (u->iface_proto == 1) { /* Boot Keyboard */
            uint8_t rep[8];
            uint32_t act = 0;
            if (xhci_intr_poll(u, rep, 8, &act) == 0 && act >= 3) {
                uint8_t mod = rep[0];
                int shift = (mod & 0x22) != 0;
                /* Emit KEY_UP for released keys */
                for (int p = 0; p < 6; p++) {
                    uint8_t prev = g_prev_keys[i][p];
                    if (prev == 0) continue;
                    int still = 0;
                    for (int k = 0; k < 6; k++) if (rep[2 + k] == prev) still = 1;
                    if (!still) {
                        uk_hid_event_t ev;
                        kmemset(&ev, 0, sizeof(ev));
                        ev.type = UK_HID_KEY_UP;
                        ev.amiga_rawkey = hid_to_amiga_rawkey(prev);
                        ev.modifiers = mod;
                        if (prev < 128) ev.ascii = (uint8_t)(shift ? g_hid_ascii_hi[prev] : g_hid_ascii_lo[prev]);
                        hid_push_event(&ev);
                    }
                }
                /* Emit KEY_DOWN for newly pressed keys */
                for (int k = 0; k < 6; k++) {
                    uint8_t code = rep[2 + k];
                    if (code == 0) continue;
                    int seen = 0;
                    for (int p = 0; p < 6; p++) if (g_prev_keys[i][p] == code) seen = 1;
                    if (!seen) {
                        uk_hid_event_t ev;
                        kmemset(&ev, 0, sizeof(ev));
                        ev.type = UK_HID_KEY_DOWN;
                        ev.amiga_rawkey = hid_to_amiga_rawkey(code);
                        ev.modifiers = mod;
                        if (code < 128) ev.ascii = (uint8_t)(shift ? g_hid_ascii_hi[code] : g_hid_ascii_lo[code]);
                        hid_push_event(&ev);
                    }
                }
                kmemcpy(g_prev_keys[i], &rep[2], 6);
            }
        } else if (u->iface_proto == 2) { /* Boot Mouse */
            int8_t rep[4];
            uint32_t act = 0;
            if (xhci_intr_poll(u, rep, 4, &act) == 0 && act >= 3) {
                uk_hid_event_t ev;
                kmemset(&ev, 0, sizeof(ev));
                ev.type = UK_HID_MOUSE_MOVE;
                ev.buttons = (uint16_t)(uint8_t)rep[0];
                ev.dx = rep[1];
                ev.dy = rep[2];
                hid_push_event(&ev);
            }
        }
    }
}

void usb_hid_bind(uk_usb_iface_t *u) {
    if (g_hid_count >= 8) return;
    /* SET_PROTOCOL(0 = boot protocol), SET_IDLE(0) */
    xhci_control_xfer(u, 0x21, 0x0B, 0, u->iface_num, NULL, 0);
    xhci_control_xfer(u, 0x21, 0x0A, 0, u->iface_num, NULL, 0);
    g_hid_ifaces[g_hid_count] = *u;
    g_hid_count++;
    kprintf("[USB-HID] Bound slot=%u iface=%u proto=%u (%s)\n",
            u->slot_id, u->iface_num, u->iface_proto,
            u->iface_proto == 1 ? "Keyboard" : (u->iface_proto == 2 ? "Mouse" : "HID/Gamepad"));
}

/* ==================== USB Mass Storage BOT Driver ==================== */
typedef struct {
    uk_usb_iface_t u;
    uk_blk_dev_t blk;
    uint32_t tag;
} usb_msc_dev_t;

static usb_msc_dev_t g_msc_devs[4];
static int g_msc_count = 0;

static int msc_bot_cmd(usb_msc_dev_t *m, const uint8_t *cdb, uint8_t cdb_len,
                       bool dir_in, void *data, uint32_t data_len) {
    uint8_t cbw[31];
    kmemset(cbw, 0, sizeof(cbw));
    cbw[0]='U'; cbw[1]='S'; cbw[2]='B'; cbw[3]='C';
    uint32_t tag = ++m->tag;
    kmemcpy(cbw + 4, &tag, 4);
    kmemcpy(cbw + 8, &data_len, 4);
    cbw[12] = dir_in ? 0x80 : 0x00;
    cbw[14] = cdb_len;
    kmemcpy(cbw + 15, cdb, cdb_len);
    uint32_t act = 0;
    if (xhci_bulk_xfer(&m->u, false, cbw, 31, &act) != 0) return -1;
    if (data_len > 0 && data) {
        if (xhci_bulk_xfer(&m->u, dir_in, data, data_len, &act) != 0) return -1;
    }
    uint8_t csw[13];
    if (xhci_bulk_xfer(&m->u, true, csw, 13, &act) != 0) return -1;
    if (csw[0]!='U' || csw[1]!='S' || csw[2]!='B' || csw[3]!='S') return -1;
    return csw[12] == 0 ? 0 : -1;
}

static int msc_read(uk_blk_dev_t *dev, uint64_t lba, uint32_t count, void *buf) {
    usb_msc_dev_t *m = (usb_msc_dev_t *)dev->priv;
    uint32_t done = 0;
    uint8_t *p = (uint8_t *)buf;
    while (done < count) {
        uint32_t chunk = count - done;
        if (chunk > 32) chunk = 32;
        uint32_t l = (uint32_t)(lba + done);
        uint8_t cdb[10] = {0x28, 0, (uint8_t)(l>>24), (uint8_t)(l>>16), (uint8_t)(l>>8), (uint8_t)l,
                           0, (uint8_t)(chunk>>8), (uint8_t)chunk, 0};
        if (msc_bot_cmd(m, cdb, 10, true, p + done * dev->sector_size, chunk * dev->sector_size) != 0) return -1;
        done += chunk;
    }
    return 0;
}

static int msc_write(uk_blk_dev_t *dev, uint64_t lba, uint32_t count, const void *buf) {
    usb_msc_dev_t *m = (usb_msc_dev_t *)dev->priv;
    uint32_t done = 0;
    const uint8_t *p = (const uint8_t *)buf;
    while (done < count) {
        uint32_t chunk = count - done;
        if (chunk > 32) chunk = 32;
        uint32_t l = (uint32_t)(lba + done);
        uint8_t cdb[10] = {0x2A, 0, (uint8_t)(l>>24), (uint8_t)(l>>16), (uint8_t)(l>>8), (uint8_t)l,
                           0, (uint8_t)(chunk>>8), (uint8_t)chunk, 0};
        if (msc_bot_cmd(m, cdb, 10, false, (void *)(p + done * dev->sector_size), chunk * dev->sector_size) != 0) return -1;
        done += chunk;
    }
    return 0;
}
static int msc_flush(uk_blk_dev_t *d) { (void)d; return 0; }

void usb_msc_bind(uk_usb_iface_t *u) {
    if (g_msc_count >= 4) return;
    usb_msc_dev_t *m = &g_msc_devs[g_msc_count];
    kmemset(m, 0, sizeof(*m));
    m->u = *u;

    uint8_t inq_cdb[6] = {0x12, 0, 0, 0, 36, 0};
    uint8_t inq[36];
    kmemset(inq, 0, sizeof(inq));
    msc_bot_cmd(m, inq_cdb, 6, true, inq, 36);

    uint8_t tur[6] = {0};
    msc_bot_cmd(m, tur, 6, true, NULL, 0);

    uint8_t rcap_cdb[10] = {0x25, 0,0,0,0,0,0,0,0,0};
    uint8_t rcap[8];
    kmemset(rcap, 0, sizeof(rcap));
    if (msc_bot_cmd(m, rcap_cdb, 10, true, rcap, 8) != 0) {
        kprintf("[USB-MSC] READ CAPACITY failed on slot=%u\n", u->slot_id);
        return;
    }
    uint32_t last_lba = ((uint32_t)rcap[0]<<24)|((uint32_t)rcap[1]<<16)|((uint32_t)rcap[2]<<8)|rcap[3];
    uint32_t blk_sz   = ((uint32_t)rcap[4]<<24)|((uint32_t)rcap[5]<<16)|((uint32_t)rcap[6]<<8)|rcap[7];
    if (blk_sz == 0) blk_sz = 512;

    ksnprintf(m->blk.name, sizeof(m->blk.name), "usb%d", g_msc_count);
    kmemcpy(m->blk.model, inq + 8, 24);
    m->blk.model[24] = '\0';
    m->blk.total_sectors = (uint64_t)last_lba + 1ULL;
    m->blk.sector_size   = blk_sz;
    m->blk.removable     = true;
    m->blk.priv          = m;
    m->blk.read          = msc_read;
    m->blk.write         = msc_write;
    m->blk.flush         = msc_flush;
    g_msc_count++;
    uk_blk_register(&m->blk);
}

/* ==================== Enumerate xHCI Root Hub Port ==================== */
static void xhci_enum_port(xhci_ctrl_t *x, uint8_t port_num) {
    volatile uint8_t *pr = x->op + 0x400 + (uint32_t)(port_num - 1) * 0x10;
    uint32_t portsc = xr32(pr, 0);
    if (!(portsc & 1U)) return; /* CCS=0: no device */
    uint8_t speed = (uint8_t)((portsc >> 10) & 0x0F);

    /* Port Reset if not enabled */
    if (!(portsc & (1U << 1))) {
        xw32(pr, 0, (portsc & 0x0E00C3E0U) | (1U << 4) | (1U << 9)); /* PR=1, PP=1 */
        timer_sleep_ms(20);
        for (int t = 0; t < 500000 && !(xr32(pr, 0) & (1U << 1)); t++) cpu_pause();
        portsc = xr32(pr, 0);
        speed = (uint8_t)((portsc >> 10) & 0x0F);
    }

    xhci_trb_t ev;
    if (xhci_send_cmd(x, 0, 0, 0, (TRB_ENABLE_SLOT << 10), &ev) != 0) return;
    uint8_t slot_id = (uint8_t)((ev.d3 >> 24) & 0xFF);
    if (!slot_id || g_xhci_dev_count >= 16) return;

    xhci_dev_t *d = &g_xhci_devs[g_xhci_dev_count++];
    kmemset(d, 0, sizeof(*d));
    d->ctrl = x;
    d->slot_id = slot_id;
    d->port_num = port_num;
    d->speed = speed;
    d->out_ctx = dma_alloc_coherent(4096, &d->out_ctx_phys);
    d->in_ctx  = dma_alloc_coherent(4096, &d->in_ctx_phys);
    uint64_t raw_phys = 0;
    uint8_t *raw = (uint8_t *)dma_alloc_coherent(32768, &raw_phys);
    if ((raw_phys & 0xFFFFULL) > 0xC000ULL) { raw_phys += 16384ULL; raw += 16384; }
    d->dma_buf = raw;
    d->dma_phys = raw_phys;
    xhci_alloc_ep_ring(d, 1); /* EP0 control ring */

    x->dcbaa[slot_id] = d->out_ctx_phys;
    uint32_t *icc = (uint32_t *)d->in_ctx;
    icc[1] = (1U << 0) | (1U << 1);
    uint32_t *slot = (uint32_t *)((uint8_t *)d->in_ctx + x->ctx_size);
    slot[0] = ((uint32_t)speed << 20) | (1U << 27);
    slot[1] = ((uint32_t)port_num << 16);
    uint32_t *ep0 = (uint32_t *)((uint8_t *)d->in_ctx + 2 * x->ctx_size);
    ep0[1] = (3U << 1) | (4U << 3) | (speed_default_mps(speed) << 16); /* Control Bidir */
    ep0[2] = (uint32_t)d->ep_ring_phys[1] | 1U;
    ep0[3] = (uint32_t)(d->ep_ring_phys[1] >> 32);
    ep0[4] = 8;

    if (xhci_send_cmd(x, (uint32_t)d->in_ctx_phys, (uint32_t)(d->in_ctx_phys >> 32),
                      0, (TRB_ADDRESS_DEV << 10) | ((uint32_t)slot_id << 24), &ev) != 0) {
        kprintf("[XHCI] AddressDevice failed on port %u slot %u\n", port_num, slot_id);
        return;
    }

    uk_usb_iface_t tmp;
    kmemset(&tmp, 0, sizeof(tmp));
    tmp.slot_id = slot_id;
    tmp.ctrl_priv = d;

    uint8_t dev_desc[18];
    if (xhci_control_xfer(&tmp, 0x80, 0x06, 0x0100, 0, dev_desc, 18) != 0) return;

    uint8_t cfg_hdr[9];
    if (xhci_control_xfer(&tmp, 0x80, 0x06, 0x0200, 0, cfg_hdr, 9) != 0) return;
    uint16_t tot_len = (uint16_t)(cfg_hdr[2] | (cfg_hdr[3] << 8));
    if (tot_len > 256) tot_len = 256;
    uint8_t cfg[256];
    kmemset(cfg, 0, sizeof(cfg));
    if (xhci_control_xfer(&tmp, 0x80, 0x06, 0x0200, 0, cfg, tot_len) != 0) return;
    uint8_t cfg_val = cfg[5];

    /* Set configuration */
    xhci_control_xfer(&tmp, 0x00, 0x09, cfg_val, 0, NULL, 0);

    /* Walk descriptors to find interface + endpoints */
    uk_usb_iface_t cur;
    kmemset(&cur, 0, sizeof(cur));
    int in_iface = 0;
    for (uint16_t off = 0; off + 2 <= tot_len; ) {
        uint8_t dlen = cfg[off];
        uint8_t dtype = cfg[off + 1];
        if (dlen < 2) break;
        if (dtype == 4 && dlen >= 9) { /* Interface descriptor */
            if (in_iface) {
                if (cur.iface_class == 0x03) usb_hid_bind(&cur);
                else if (cur.iface_class == 0x08 && cur.iface_proto == 0x50) usb_msc_bind(&cur);
                else if (cur.iface_class == 0x07) usb_printer_bind(&cur);
            }
            kmemset(&cur, 0, sizeof(cur));
            cur.slot_id = slot_id;
            cur.ctrl_priv = d;
            cur.iface_num = cfg[off + 2];
            cur.iface_class = cfg[off + 5];
            cur.iface_subclass = cfg[off + 6];
            cur.iface_proto = cfg[off + 7];
            in_iface = 1;
        } else if (dtype == 5 && dlen >= 7 && in_iface) { /* Endpoint descriptor */
            uint8_t addr = cfg[off + 2];
            uint8_t attr = cfg[off + 3] & 3;
            uint16_t mps = (uint16_t)(cfg[off + 4] | (cfg[off + 5] << 8));
            uint8_t interval = cfg[off + 6];
            if (attr == 2 || attr == 3) { /* Bulk or Interrupt */
                xhci_configure_endpoint(d, addr, attr, mps, interval);
                if (addr & 0x80) { cur.ep_in = addr; cur.ep_in_type = attr; cur.ep_in_maxpkt = mps; }
                else { cur.ep_out = addr; cur.ep_out_type = attr; cur.ep_out_maxpkt = mps; }
            }
        }
        off = (uint16_t)(off + dlen);
    }
    if (in_iface) {
        if (cur.iface_class == 0x03) usb_hid_bind(&cur);
        else if (cur.iface_class == 0x08 && cur.iface_proto == 0x50) usb_msc_bind(&cur);
        else if (cur.iface_class == 0x07) usb_printer_bind(&cur);
    }
}

int xhci_driver_init(void) {
    const pci_dev_t *d = NULL;
    for (int i = 0; i < pci_dev_count(); i++) {
        const pci_dev_t *p = pci_get_dev(i);
        if (p && p->class_code == 0x0C && p->subclass == 0x03 && p->prog_if == 0x30) { d = p; break; }
    }
    if (!d || !d->bar[0]) {
        kprintf("[XHCI] No USB 3.x xHCI controller found\n");
        return 0;
    }
    pci_enable_busmaster(d);
    vmm_map_mmio(d->bar[0], 0x10000);

    xhci_ctrl_t *x = &g_xhci;
    kmemset(x, 0, sizeof(*x));
    x->cap = (volatile uint8_t *)(uintptr_t)d->bar[0];
    uint8_t caplen = *(volatile uint8_t *)(x->cap + 0);
    x->op = x->cap + caplen;
    x->rt = x->cap + (xr32(x->cap, 0x18) & ~0x1FU);
    x->db = (volatile uint32_t *)(x->cap + (xr32(x->cap, 0x14) & ~3U));
    uint32_t hcs1 = xr32(x->cap, 0x04);
    uint32_t hcc1 = xr32(x->cap, 0x10);
    x->max_slots = hcs1 & 0xFF;
    x->max_ports = (hcs1 >> 24) & 0xFF;
    x->ctx_size  = (hcc1 & (1U << 2)) ? 64 : 32;

    /* Halt & Reset xHCI */
    xw32(x->op, 0x00, xr32(x->op, 0x00) & ~1U);
    for (int t = 0; t < 200000 && !(xr32(x->op, 0x04) & 1U); t++) cpu_pause();
    xw32(x->op, 0x00, (1U << 1)); /* HCRST */
    for (int t = 0; t < 500000 && (xr32(x->op, 0x00) & (1U << 1)); t++) cpu_pause();
    for (int t = 0; t < 500000 && (xr32(x->op, 0x04) & (1U << 11)); t++) cpu_pause(); /* CNR */

    xw32(x->op, 0x38, x->max_slots); /* CONFIG */
    x->dcbaa    = (uint64_t *)dma_alloc_coherent(4096, &x->dcbaa_phys);
    x->cmd_ring = (xhci_trb_t *)dma_alloc_coherent(4096, &x->cmd_phys);
    x->evt_ring = (xhci_trb_t *)dma_alloc_coherent(4096, &x->evt_phys);
    x->erst     = dma_alloc_coherent(4096, &x->erst_phys);
    x->cmd_cycle = 1; x->evt_cycle = 1;

    uint64_t *erst_e = (uint64_t *)x->erst;
    erst_e[0] = x->evt_phys;
    erst_e[1] = XHCI_RING_SIZE;

    xw64(x->op, 0x30, x->dcbaa_phys);
    xw64(x->op, 0x18, x->cmd_phys | 1ULL); /* CRCR RCS=1 */
    xw32(x->rt, 0x28, 1);                  /* ERSTSZ */
    xw64(x->rt, 0x38, x->evt_phys);        /* ERDP */
    xw64(x->rt, 0x30, x->erst_phys);       /* ERSTBA */
    xw32(x->rt, 0x20, 2);                  /* IMAN enable */
    xw32(x->op, 0x00, 1U | (1U << 2));     /* RS=1, INTE=1 */

    kprintf("[XHCI] USB 3.x online: %u slots, %u ports, ctx=%uB\n",
            x->max_slots, x->max_ports, x->ctx_size);
    timer_sleep_ms(10);
    for (uint8_t p = 1; p <= x->max_ports && p <= 16; p++) {
        xhci_enum_port(x, p);
    }
    hid_register_poller(usb_hid_poll_all);
    return 0;
}
