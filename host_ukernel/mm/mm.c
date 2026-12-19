#include "ukernel.h"

/* Simple bitmap PMM covering up to 4 GiB (1M pages = 128 KiB bitmap) */
#define PMM_MAX_PAGES (1024U * 1024U)
static uint8_t  g_pmm_bitmap[PMM_MAX_PAGES / 8];
static uint64_t g_pmm_total_pages = 0;
static uint64_t g_pmm_free_pages  = 0;
static spinlock_t g_pmm_lock = {0};

static inline void bm_set(uint64_t p) { g_pmm_bitmap[p >> 3] |=  (uint8_t)(1U << (p & 7)); }
static inline void bm_clr(uint64_t p) { g_pmm_bitmap[p >> 3] &= (uint8_t)~(1U << (p & 7)); }
static inline int  bm_get(uint64_t p) { return (g_pmm_bitmap[p >> 3] >> (p & 7)) & 1; }

static void pmm_mark_region(uint64_t start, uint64_t len, int used) {
    uint64_t first = start / 4096ULL;
    uint64_t last  = (start + len + 4095ULL) / 4096ULL;
    if (last > PMM_MAX_PAGES) last = PMM_MAX_PAGES;
    for (uint64_t p = first; p < last; p++) {
        int cur = bm_get(p);
        if (used && !cur) {
            bm_set(p);
            if (g_pmm_free_pages > 0) g_pmm_free_pages--;
        } else if (!used && cur) {
            bm_clr(p);
            g_pmm_free_pages++;
        }
    }
}

void pmm_init(const BootInfo *bi) {
    kmemset(g_pmm_bitmap, 0xFF, sizeof(g_pmm_bitmap));
    g_pmm_total_pages = 0;
    g_pmm_free_pages = 0;

    for (uint32_t i = 0; i < bi->mmap_count; i++) {
        const BootMemEntry *e = &bi->mmap[i];
        if (e->type == BI_MEM_CONVENTIONAL || e->type == BI_MEM_BS_CODE || e->type == BI_MEM_BS_DATA) {
            uint64_t len = e->num_pages * 4096ULL;
            if (e->phys_start < (4ULL << 30)) {
                pmm_mark_region(e->phys_start, len, 0);
                g_pmm_total_pages += e->num_pages;
            }
        }
    }

    /* Protect low 1 MiB (real-mode trampoline, IVT, EBDA) */
    pmm_mark_region(0, 0x100000ULL, 1);
    /* Protect kernel image */
    pmm_mark_region(bi->kernel_phys_base, bi->kernel_size, 1);
    /* Protect BootInfo & loaded modules */
    pmm_mark_region((uint64_t)(uintptr_t)bi, sizeof(BootInfo), 1);
    if (bi->kickstart_rom.phys_addr) pmm_mark_region(bi->kickstart_rom.phys_addr, bi->kickstart_rom.size, 1);
    if (bi->kickstart_ext.phys_addr) pmm_mark_region(bi->kickstart_ext.phys_addr, bi->kickstart_ext.size, 1);
    if (bi->initrd.phys_addr)        pmm_mark_region(bi->initrd.phys_addr, bi->initrd.size, 1);
    for (uint32_t i = 0; i < bi->num_kmods; i++) {
        pmm_mark_region(bi->kmods[i].phys_addr, bi->kmods[i].size, 1);
    }
    if (bi->fb.fb_phys && bi->fb.fb_phys < (4ULL << 30)) {
        pmm_mark_region(bi->fb.fb_phys, bi->fb.fb_size, 1);
    }
    /* Reserve 0x8000 explicitly for SMP AP trampoline */
    pmm_mark_region(0x8000, 0x2000, 1);
}

uint64_t pmm_alloc_pages(size_t count) {
    if (count == 0) count = 1;
    uint64_t f = spin_lock_irqsave(&g_pmm_lock);
    uint64_t run = 0;
    uint64_t start = 0;
    /* Start above 1 MiB so DMA buffers stay cleanly in low 4 GiB RAM */
    for (uint64_t p = 256; p < PMM_MAX_PAGES; p++) {
        if (!bm_get(p)) {
            if (run == 0) start = p;
            run++;
            if (run == count) {
                for (uint64_t k = 0; k < count; k++) bm_set(start + k);
                g_pmm_free_pages -= count;
                spin_unlock_irqrestore(&g_pmm_lock, f);
                uint64_t phys = start * 4096ULL;
                kmemset((void *)phys, 0, count * 4096ULL);
                return phys;
            }
        } else {
            run = 0;
        }
    }
    spin_unlock_irqrestore(&g_pmm_lock, f);
    kprintf("[PMM] Out of physical pages (requested %lu)\n", (unsigned long)count);
    return 0;
}

void pmm_free_pages(uint64_t phys, size_t count) {
    uint64_t f = spin_lock_irqsave(&g_pmm_lock);
    uint64_t start = phys / 4096ULL;
    for (size_t k = 0; k < count && (start + k) < PMM_MAX_PAGES; k++) {
        if (bm_get(start + k)) {
            bm_clr(start + k);
            g_pmm_free_pages++;
        }
    }
    spin_unlock_irqrestore(&g_pmm_lock, f);
}

uint64_t pmm_total_bytes(void) { return g_pmm_total_pages * 4096ULL; }
uint64_t pmm_free_bytes(void)  { return g_pmm_free_pages  * 4096ULL; }

/* 4-level paging: build clean identity map for 0..4 GiB (2 MiB huge pages)
 * plus dynamic 4 KiB MMIO mapping above 4 GiB (e.g. PCIe 64-bit BARs / ECAM / GOP) */
static uint64_t *g_pml4 = NULL;
static spinlock_t g_vmm_lock = {0};

static uint64_t *vmm_next_table(uint64_t *tbl, size_t idx, uint64_t flags) {
    if (tbl[idx] & VMM_PRESENT) {
        if (tbl[idx] & (1ULL << 7)) {
            /* Split 2 MiB page? Only needed if mapping inside 0..4G; skip for now */
            return NULL;
        }
        return (uint64_t *)(uintptr_t)(tbl[idx] & 0x000FFFFFFFFFF000ULL);
    }
    uint64_t next = pmm_alloc_pages(1);
    if (!next) kpanic("VMM out of page table memory");
    tbl[idx] = next | flags | VMM_PRESENT | VMM_WRITABLE;
    return (uint64_t *)(uintptr_t)next;
}

void vmm_init(const BootInfo *bi) {
    g_pml4 = (uint64_t *)(uintptr_t)pmm_alloc_pages(1);
    uint64_t *pdpt = (uint64_t *)(uintptr_t)pmm_alloc_pages(1);
    g_pml4[0] = (uint64_t)(uintptr_t)pdpt | VMM_PRESENT | VMM_WRITABLE;

    /* Identity map 0..4 GiB using four 1 GiB PDs of 2 MiB huge pages */
    for (int g = 0; g < 4; g++) {
        uint64_t *pd = (uint64_t *)(uintptr_t)pmm_alloc_pages(1);
        pdpt[g] = (uint64_t)(uintptr_t)pd | VMM_PRESENT | VMM_WRITABLE;
        for (int i = 0; i < 512; i++) {
            uint64_t phys = ((uint64_t)g << 30) | ((uint64_t)i << 21);
            pd[i] = phys | VMM_PRESENT | VMM_WRITABLE | (1ULL << 7);
        }
    }
    /* Ensure LAPIC, IOAPIC, and GOP FB are mapped (also covers >4 GiB GOP/ECAM) */
    write_cr3((uint64_t)(uintptr_t)g_pml4);
    if (bi->fb.fb_phys >= (4ULL << 30) && bi->fb.fb_size > 0) {
        vmm_map_mmio(bi->fb.fb_phys, bi->fb.fb_size);
    }
}

void vmm_map_page(uint64_t virt, uint64_t phys, uint64_t flags) {
    uint64_t f = spin_lock_irqsave(&g_vmm_lock);
    size_t i4 = (virt >> 39) & 0x1FF;
    size_t i3 = (virt >> 30) & 0x1FF;
    size_t i2 = (virt >> 21) & 0x1FF;
    size_t i1 = (virt >> 12) & 0x1FF;
    uint64_t *pdpt = vmm_next_table(g_pml4, i4, 0);
    if (pdpt) {
        uint64_t *pd = vmm_next_table(pdpt, i3, 0);
        if (pd) {
            uint64_t *pt = vmm_next_table(pd, i2, 0);
            if (pt) {
                pt[i1] = (phys & ~0xFFFULL) | flags | VMM_PRESENT;
                __asm__ volatile("invlpg (%0)" : : "r"(virt) : "memory");
            }
        }
    }
    spin_unlock_irqrestore(&g_vmm_lock, f);
}

void vmm_map_mmio(uint64_t phys, uint64_t size) {
    if (phys < (4ULL << 30) && (phys + size) <= (4ULL << 30)) return;
    uint64_t start = phys & ~0xFFFULL;
    uint64_t end   = (phys + size + 0xFFFULL) & ~0xFFFULL;
    for (uint64_t p = start; p < end; p += 4096ULL) {
        vmm_map_page(p, p, VMM_WRITABLE | VMM_PCD | VMM_PWT);
    }
}

/* Kernel Heap (coalescing free-list backed by 16 MiB PMM arena) */
typedef struct heap_hdr {
    uint64_t size;
    uint32_t free;
    uint32_t magic;
    struct heap_hdr *next;
} heap_hdr_t;

#define HEAP_MAGIC 0x48454150U
static heap_hdr_t *g_heap_head = NULL;
static spinlock_t g_heap_lock = {0};

void heap_init(void) {
    size_t pages = 4096; /* 16 MiB kernel heap */
    uint64_t base = pmm_alloc_pages(pages);
    if (!base) kpanic("heap_init: cannot allocate 16 MiB heap");
    g_heap_head = (heap_hdr_t *)(uintptr_t)base;
    g_heap_head->size  = (pages * 4096ULL) - sizeof(heap_hdr_t);
    g_heap_head->free  = 1;
    g_heap_head->magic = HEAP_MAGIC;
    g_heap_head->next  = NULL;
}

void *kmalloc(size_t size) {
    if (size == 0) size = 16;
    size = (size + 15ULL) & ~15ULL;
    uint64_t f = spin_lock_irqsave(&g_heap_lock);
    for (heap_hdr_t *b = g_heap_head; b; b = b->next) {
        if (b->free && b->size >= size) {
            if (b->size >= size + sizeof(heap_hdr_t) + 32ULL) {
                heap_hdr_t *n = (heap_hdr_t *)((uint8_t *)b + sizeof(heap_hdr_t) + size);
                n->size  = b->size - size - sizeof(heap_hdr_t);
                n->free  = 1;
                n->magic = HEAP_MAGIC;
                n->next  = b->next;
                b->size  = size;
                b->next  = n;
            }
            b->free = 0;
            spin_unlock_irqrestore(&g_heap_lock, f);
            return (void *)((uint8_t *)b + sizeof(heap_hdr_t));
        }
    }
    spin_unlock_irqrestore(&g_heap_lock, f);
    /* Fallback for very large allocations (> heap): direct PMM */
    if (size >= 65536) {
        size_t pages = (size + 4095ULL) / 4096ULL;
        return (void *)(uintptr_t)pmm_alloc_pages(pages);
    }
    kprintf("[HEAP] Out of memory (req %lu)\n", (unsigned long)size);
    return NULL;
}

void *kzalloc(size_t size) {
    void *p = kmalloc(size);
    if (p) kmemset(p, 0, size);
    return p;
}

void kfree(void *ptr) {
    if (!ptr) return;
    heap_hdr_t *b = (heap_hdr_t *)((uint8_t *)ptr - sizeof(heap_hdr_t));
    if (b->magic != HEAP_MAGIC) return; /* ignore direct PMM blocks */
    uint64_t f = spin_lock_irqsave(&g_heap_lock);
    b->free = 1;
    for (heap_hdr_t *c = g_heap_head; c && c->next; ) {
        if (c->free && c->next->free &&
            ((uint8_t *)c + sizeof(heap_hdr_t) + c->size == (uint8_t *)c->next)) {
            c->size += sizeof(heap_hdr_t) + c->next->size;
            c->next = c->next->next;
        } else {
            c = c->next;
        }
    }
    spin_unlock_irqrestore(&g_heap_lock, f);
}

void *dma_alloc_coherent(size_t size, uint64_t *out_phys) {
    size_t pages = (size + 4095ULL) / 4096ULL;
    if (pages == 0) pages = 1;
    uint64_t phys = pmm_alloc_pages(pages);
    if (out_phys) *out_phys = phys;
    return (void *)(uintptr_t)phys;
}
