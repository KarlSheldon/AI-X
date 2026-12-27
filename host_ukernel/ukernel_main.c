#include "ukernel.h"

static void run_boot_banner(const BootInfo *bi) {
    fb_console_set_colors(0xFFFFFFFFU, 0xFF0055AAU);
    fb_clear(0xFF0055AAU);
    fb_console_puts("================================================================\n");
    fb_console_puts("  Ai XBench 64 v0.7 / Ai X Rom v.07 x86_64 Microkernel\n");
    fb_console_puts("================================================================\n");

    kprintf("\n================================================================\n");
    kprintf("  Ai X Rom v.07 x86_64 Microkernel (MC68060 Platform)\n");
    kprintf("  Total usable RAM: %lu MiB | Framebuffer: %ux%u\n",
            bi->total_usable_bytes / (1024ULL * 1024ULL), bi->fb.width, bi->fb.height);
    kprintf("================================================================\n");
}

void ukernel_main(BootInfo *bi) {
    serial_init();
    if (!bi || bi->magic != BOOTINFO_MAGIC) {
        kpanic("Invalid BootInfo magic from UEFI bootloader");
    }

    fb_init(&bi->fb);
    run_boot_banner(bi);

    gdt_init();
    idt_init();
    pmm_init(bi);
    vmm_init(bi);
    heap_init();
    hmem_init(bi);
    kprintf("[MM] PMM total=%lu MiB free=%lu MiB\n",
            pmm_total_bytes() / (1024ULL * 1024ULL), pmm_free_bytes() / (1024ULL * 1024ULL));

    acpi_init(bi->rsdp_phys);
    apic_init();
    timer_init(100);
    sched_init();
    smp_init();
    hid_init();
    kmod_init_subsystem();

    irq_enable();

    pci_init();

    /* Initialize core PC hardware driver modules */
    nvme_driver_init();
    ahci_driver_init();
    xhci_driver_init();
    ps2_hid_init();
    hda_driver_init();
    printer_driver_init();
    midi_driver_init();
    scanner_driver_init();
    net_driver_init();

    /* Dynamically load all ELF64 .kmod expansion modules staged in \boot\kmods\ */
    for (uint32_t i = 0; i < bi->num_kmods; i++) {
        kmod_load_memory(bi->kmods[i].name,
                         (const void *)(uintptr_t)bi->kmods[i].phys_addr,
                         (size_t)bi->kmods[i].size);
    }

    uk_rtc_time_t rt;
    rtc_read_time(&rt);
    kprintf("[RTC] %04u-%02u-%02u %02u:%02u:%02u UTC | BlkDevs=%d | KMods=%d\n",
            rt.year, rt.month, rt.day, rt.hour, rt.minute, rt.second,
            uk_blk_count(), kmod_count());

    char line[128];
    ksnprintf(line, sizeof(line), "[UKERNEL] RAM=%lu MiB  PCI=%d  Disks=%d  KMods=%d  FB=%ux%u\n",
              mm_total_ram_bytes() / (1024ULL * 1024ULL), pci_dev_count(),
              uk_blk_count(), kmod_count(), bi->fb.width, bi->fb.height);
    fb_console_puts(line);
    if (uk_blk_count() == 0) {
        fb_console_puts("[UKERNEL] WARN: No block disks registered! PCI storage/USB devices:\n");
        for (int i = 0; i < pci_dev_count(); i++) {
            const pci_dev_t *pd = pci_get_dev(i);
            if (!pd) continue;
            if (pd->class_code == 0x01 || (pd->class_code == 0x0C && pd->subclass == 0x03)) {
                ksnprintf(line, sizeof(line), "  %02x:%02x.%u %04x:%04x class=%02x.%02x.%02x bar0=0x%lx\n",
                          pd->bus, pd->dev, pd->func, pd->vendor_id, pd->device_id,
                          pd->class_code, pd->subclass, pd->prog_if, (unsigned long)pd->bar[0]);
                fb_console_puts(line);
            }
        }
    }

    /* Hand off low-level system control to the clean-room MC68060 CPU/FPU/MMU emulator */
    kprintf("[UKERNEL] Handing system control to clean-room MC68060 CPU/FPU/MMU...\n");
    fb_console_puts("[UKERNEL] Starting MC68060 CPU/FPU/MMU & Ai X Rom v.07...\n");
    m68060_boot_and_run(bi);

    if (m68060_was_explicit_poweroff()) {
        kprintf("[UKERNEL] 68060 requested clean shutdown.\n");
        acpi_poweroff();
    }
    kprintf("[UKERNEL] Unexpected 68060 halt! Keeping VM open for diagnostics.\n");
    fb_console_puts("\n[UKERNEL] HALTED UNEXPECTEDLY (VM kept open for diagnostics).\n");
    for (;;) { irq_disable(); cpu_halt(); }
}
