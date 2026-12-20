#include "ukernel.h"

/* Clean-room SATA/AHCI HBA Block Driver */
#define HBA_GHC        0x04
#define HBA_PI         0x0C
#define HBA_PORT_BASE  0x100
#define HBA_PORT_SIZE  0x80

#define PX_CLB   0x00
#define PX_CLBU  0x04
#define PX_FB    0x08
#define PX_FBU   0x0C
#define PX_IS    0x10
#define PX_CMD   0x18
#define PX_TFD   0x20
#define PX_SIG   0x24
#define PX_SSTS  0x28
#define PX_SERR  0x30
#define PX_CI    0x38

typedef struct __attribute__((packed)) {
    uint16_t flags;
    uint16_t prdtl;
    uint32_t prdbc;
    uint32_t ctba;
    uint32_t ctbau;
    uint32_t rsvd[4];
} ahci_cmd_hdr_t;

typedef struct __attribute__((packed)) {
    uint32_t dba;
    uint32_t dbau;
    uint32_t rsvd;
    uint32_t dbc;
} ahci_prdt_t;

typedef struct __attribute__((packed)) {
    uint8_t cfis[64];
    uint8_t acmd[16];
    uint8_t rsvd[48];
    ahci_prdt_t prdt[1];
} ahci_cmd_tbl_t;

typedef struct {
    volatile uint8_t *port;
    ahci_cmd_hdr_t *clb; uint64_t clb_phys;
    uint8_t *fb;         uint64_t fb_phys;
    ahci_cmd_tbl_t *tbl; uint64_t tbl_phys;
    uint8_t *dma_buf;    uint64_t dma_phys;
    uk_blk_dev_t blk;
} ahci_disk_t;

static ahci_disk_t g_ahci_disks[8];
static int g_ahci_count = 0;

static inline uint32_t pr32(volatile uint8_t *p, uint32_t off) { return *(volatile uint32_t *)(p + off); }
static inline void pw32(volatile uint8_t *p, uint32_t off, uint32_t v) { *(volatile uint32_t *)(p + off) = v; }

static int ahci_issue_cmd(ahci_disk_t *dk, uint8_t ata_cmd, uint64_t lba, uint16_t sectors, bool write) {
    for (int t = 0; t < 1000000 && (pr32(dk->port, PX_TFD) & 0x88); t++) cpu_pause();
    pw32(dk->port, PX_IS, 0xFFFFFFFFU);

    kmemset(dk->tbl, 0, sizeof(ahci_cmd_tbl_t));
    uint8_t *cfis = dk->tbl->cfis;
    cfis[0] = 0x27; /* Reg H2D */
    cfis[1] = 0x80; /* Command bit */
    cfis[2] = ata_cmd;
    cfis[4] = (uint8_t)(lba & 0xFF);
    cfis[5] = (uint8_t)((lba >> 8) & 0xFF);
    cfis[6] = (uint8_t)((lba >> 16) & 0xFF);
    cfis[7] = (ata_cmd == 0xEC) ? 0 : 0x40; /* LBA mode */
    cfis[8] = (uint8_t)((lba >> 24) & 0xFF);
    cfis[9] = (uint8_t)((lba >> 32) & 0xFF);
    cfis[10]= (uint8_t)((lba >> 40) & 0xFF);
    cfis[12]= (uint8_t)(sectors & 0xFF);
    cfis[13]= (uint8_t)(sectors >> 8);

    uint32_t bytes = (uint32_t)(sectors ? sectors : 1) * 512U;
    dk->tbl->prdt[0].dba  = (uint32_t)dk->dma_phys;
    dk->tbl->prdt[0].dbau = (uint32_t)(dk->dma_phys >> 32);
    dk->tbl->prdt[0].dbc  = (bytes - 1U);

    kmemset(&dk->clb[0], 0, sizeof(ahci_cmd_hdr_t));
    dk->clb[0].flags = (uint16_t)(5 | (write ? (1U << 6) : 0)); /* CFL=5 dwords, W */
    dk->clb[0].prdtl = 1;
    dk->clb[0].ctba  = (uint32_t)dk->tbl_phys;
    dk->clb[0].ctbau = (uint32_t)(dk->tbl_phys >> 32);

    pw32(dk->port, PX_CI, 1U);
    for (int t = 0; t < 5000000; t++) {
        if ((pr32(dk->port, PX_CI) & 1U) == 0) {
            return (pr32(dk->port, PX_IS) & (1U << 30)) ? -1 : 0;
        }
        cpu_pause();
    }
    return -1;
}

static int ahci_rw(uk_blk_dev_t *dev, uint64_t lba, uint32_t count, void *buf, bool write) {
    ahci_disk_t *dk = (ahci_disk_t *)dev->priv;
    uint32_t done = 0;
    uint8_t *p = (uint8_t *)buf;
    while (done < count) {
        uint32_t chunk = count - done;
        if (chunk > 128) chunk = 128;
        if (write) kmemcpy(dk->dma_buf, p + done * 512U, chunk * 512U);
        int rc = ahci_issue_cmd(dk, write ? 0x35 : 0x25, lba + done, (uint16_t)chunk, write);
        if (rc != 0) return rc;
        if (!write) kmemcpy(p + done * 512U, dk->dma_buf, chunk * 512U);
        done += chunk;
    }
    return 0;
}
static int ahci_read(uk_blk_dev_t *d, uint64_t l, uint32_t c, void *b) { return ahci_rw(d, l, c, b, false); }
static int ahci_write(uk_blk_dev_t *d, uint64_t l, uint32_t c, const void *b) { return ahci_rw(d, l, c, (void *)b, true); }
static int ahci_flush(uk_blk_dev_t *d) { (void)d; return 0; }

static void ahci_probe_ctrl(const pci_dev_t *d) {
    uint64_t abar = d->bar[5];
    if (!abar) return;
    pci_enable_busmaster(d);
    vmm_map_mmio(abar, 0x2000);
    volatile uint8_t *hba = (volatile uint8_t *)(uintptr_t)abar;
    pw32(hba, HBA_GHC, pr32(hba, HBA_GHC) | (1U << 31)); /* AE=1 */
    uint32_t pi = pr32(hba, HBA_PI);
    for (int i = 0; i < 32 && g_ahci_count < 8; i++) {
        if (!(pi & (1U << i))) continue;
        volatile uint8_t *port = hba + HBA_PORT_BASE + (uint32_t)i * HBA_PORT_SIZE;
        uint32_t ssts = pr32(port, PX_SSTS);
        if ((ssts & 0x0F) != 3) continue; /* device present + phy comm */
        uint32_t sig = pr32(port, PX_SIG);
        if (sig == 0xEB140101U || sig == 0xC33C0101U || sig == 0x96690101U) continue; /* skip ATAPI/SEMB/PM */

        /* Stop port */
        pw32(port, PX_CMD, pr32(port, PX_CMD) & ~((1U << 0) | (1U << 4)));
        for (int t = 0; t < 500000 && (pr32(port, PX_CMD) & ((1U << 14) | (1U << 15))); t++) cpu_pause();

        ahci_disk_t *dk = &g_ahci_disks[g_ahci_count];
        kmemset(dk, 0, sizeof(*dk));
        dk->port = port;
        dk->clb = (ahci_cmd_hdr_t *)dma_alloc_coherent(4096, &dk->clb_phys);
        dk->fb  = (uint8_t *)dma_alloc_coherent(4096, &dk->fb_phys);
        dk->tbl = (ahci_cmd_tbl_t *)dma_alloc_coherent(4096, &dk->tbl_phys);
        dk->dma_buf = (uint8_t *)dma_alloc_coherent(65536, &dk->dma_phys);

        pw32(port, PX_CLB,  (uint32_t)dk->clb_phys);
        pw32(port, PX_CLBU, (uint32_t)(dk->clb_phys >> 32));
        pw32(port, PX_FB,   (uint32_t)dk->fb_phys);
        pw32(port, PX_FBU,  (uint32_t)(dk->fb_phys >> 32));
        pw32(port, PX_SERR, 0xFFFFFFFFU);
        pw32(port, PX_IS,   0xFFFFFFFFU);
        for (int t = 0; t < 500000 && (pr32(port, PX_TFD) & 0x88); t++) cpu_pause();
        pw32(port, PX_CMD,  pr32(port, PX_CMD) | (1U << 4)); /* FRE */
        pw32(port, PX_CMD,  pr32(port, PX_CMD) | (1U << 0)); /* ST */

        if (ahci_issue_cmd(dk, 0xEC, 0, 1, false) != 0) continue;
        uint16_t *id = (uint16_t *)dk->dma_buf;
        uint64_t lba48 = (uint64_t)id[100] | ((uint64_t)id[101] << 16) |
                         ((uint64_t)id[102] << 32) | ((uint64_t)id[103] << 48);
        if (lba48 == 0) lba48 = (uint64_t)id[60] | ((uint64_t)id[61] << 16);
        char model[40];
        for (int w = 0; w < 19; w++) {
            model[w * 2]     = (char)(id[27 + w] >> 8);
            model[w * 2 + 1] = (char)(id[27 + w] & 0xFF);
        }
        model[38] = '\0';
        for (int k = 37; k >= 0 && model[k] == ' '; k--) model[k] = '\0';

        ksnprintf(dk->blk.name, sizeof(dk->blk.name), "sd%c", (char)('a' + g_ahci_count));
        kstrncpy(dk->blk.model, model[0] ? model : "SATA Disk", sizeof(dk->blk.model));
        dk->blk.total_sectors = lba48;
        dk->blk.sector_size   = 512;
        dk->blk.priv          = dk;
        dk->blk.read          = ahci_read;
        dk->blk.write         = ahci_write;
        dk->blk.flush         = ahci_flush;
        g_ahci_count++;
        uk_blk_register(&dk->blk);
    }
}

int ahci_driver_init(void) {
    int n = pci_dev_count();
    for (int i = 0; i < n; i++) {
        const pci_dev_t *d = pci_get_dev(i);
        if (d && d->class_code == 0x01 && d->subclass == 0x06 && d->prog_if == 0x01) {
            ahci_probe_ctrl(d);
        }
    }
    return 0;
}
