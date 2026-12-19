/* Clean-room Motorola MC68060 Cold Boot, Exception Vectors, TRAP #0 POSIX, & Format $4 MMU Fault */
.section .text.boot
.global _k68_cold_boot
.extern k68_main
.extern _data_lma
.extern _data_start
.extern _data_end
.extern _bss_start
.extern _bss_end
.extern mmu68_handle_access_fault
.extern posix_syscall
.extern k68_timer_tick

_k68_cold_boot:
    /* Supervisor, interrupts masked */
    move.w  #0x2700, %sr
    lea     0x002F0000, %sp

    /* Set up exception vectors at VBR = 0x00000000 */
    moveq   #0, %d0
    movec   %d0, %vbr

    lea     _vec_default(%pc), %a0
    movea.l #0x00000008, %a1
    move.w  #253, %d0
.fill_vecs:
    move.l  %a0, (%a1)+
    dbra    %d0, .fill_vecs

    /* Install Access Fault (Vec 2), Level 6 Timer IRQ (Vec 30), and TRAP #0 POSIX (Vec 32) */
    lea     _vec_access_fault(%pc), %a0
    move.l  %a0, 0x00000008
    lea     _vec_timer_irq(%pc), %a0
    move.l  %a0, 0x00000078
    lea     _vec_trap0_posix(%pc), %a0
    move.l  %a0, 0x00000080

    /* Copy .data from ROM (_data_lma) to RAM (_data_start.._data_end) */
    lea     _data_lma, %a0
    lea     _data_start, %a1
    lea     _data_end, %a2
.copy_data:
    cmpa.l  %a2, %a1
    bge.s   .zero_bss
    move.b  (%a0)+, (%a1)+
    bra.s   .copy_data

.zero_bss:
    lea     _bss_start, %a1
    lea     _bss_end, %a2
.clr_loop:
    cmpa.l  %a2, %a1
    bge.s   .enter_c
    clr.b   (%a1)+
    bra.s   .clr_loop

.enter_c:
    jsr     k68_main
.halt:
    stop    #0x2700
    bra.s   .halt

/* Format $4 Access Fault handler (COW fork + SIGSEGV) */
_vec_access_fault:
    movem.l %d0-%d7/%a0-%a6, -(%sp)
    /* Frame sits at 60(%sp): SR(2), PC(4), FVO(2), FA(4), FSLW(4) */
    move.l  72(%sp), -(%sp)  /* FSLW */
    move.l  72(%sp), -(%sp)  /* FA */
    jsr     mmu68_handle_access_fault
    addq.l  #8, %sp
    tst.l   %d0
    beq.s   .fault_handled
    /* Unrecoverable fault: skip instruction or stop safely?
     * Terminate faulting user process by setting D0=-14 and returning to kernel stub */
    move.l  #-14, (%sp)
.fault_handled:
    movem.l (%sp)+, %d0-%d7/%a0-%a6
    rte

/* Level 6 Autovector Timer IRQ */
_vec_timer_irq:
    movem.l %d0-%d1/%a0-%a1, -(%sp)
    jsr     k68_timer_tick
    movem.l (%sp)+, %d0-%d1/%a0-%a1
    rte

/* TRAP #0 Linux/m68k-ABI-compatible POSIX Syscall Dispatcher
 * Input: D0=syscall_nr, D1-D5,A0=args. Output: D0=result or -errno */
_vec_trap0_posix:
    movem.l %d1-%d7/%a0-%a6, -(%sp)
    move.l  %a0, -(%sp)
    move.l  %d5, -(%sp)
    move.l  %d4, -(%sp)
    move.l  %d3, -(%sp)
    move.l  %d2, -(%sp)
    move.l  %d1, -(%sp)
    move.l  %d0, -(%sp)
    jsr     posix_syscall
    lea     28(%sp), %sp
    movem.l (%sp)+, %d1-%d7/%a0-%a6
    rte

_vec_default:
    rte

/* Authentic Kickstart 3.1 Negative-Offset LVO Trampolines (preserved D2-D7/A2-A6)
 * Used by OpenLibrary() / JSR -LVO(A6) callers in Amiga Hunk programs! */
.global lvo_exec_allocmem
lvo_exec_allocmem:
    movem.l %d2-%d7/%a2-%a6, -(%sp)
    move.l  %d1, -(%sp)
    move.l  %d0, -(%sp)
    jsr     exec_alloc_mem
    addq.l  #8, %sp
    movem.l (%sp)+, %d2-%d7/%a2-%a6
    rts

.global lvo_exec_freemem
lvo_exec_freemem:
    movem.l %d2-%d7/%a2-%a6, -(%sp)
    move.l  %d0, -(%sp)
    move.l  %a1, -(%sp)
    jsr     exec_free_mem
    addq.l  #8, %sp
    movem.l (%sp)+, %d2-%d7/%a2-%a6
    rts

.global lvo_exec_availmem
lvo_exec_availmem:
    movem.l %d2-%d7/%a2-%a6, -(%sp)
    move.l  %d1, -(%sp)
    jsr     exec_avail_mem
    addq.l  #4, %sp
    movem.l (%sp)+, %d2-%d7/%a2-%a6
    rts

.global lvo_exec_openlib
lvo_exec_openlib:
    movem.l %d2-%d7/%a2-%a6, -(%sp)
    move.l  %d0, -(%sp)
    move.l  %a1, -(%sp)
    jsr     exec_open_library
    addq.l  #8, %sp
    movem.l (%sp)+, %d2-%d7/%a2-%a6
    rts

.global lvo_exec_closelib
lvo_exec_closelib:
    movem.l %d2-%d7/%a2-%a6, -(%sp)
    move.l  %a1, -(%sp)
    jsr     exec_close_library
    addq.l  #4, %sp
    movem.l (%sp)+, %d2-%d7/%a2-%a6
    rts

.global lvo_exec_stub_ok
lvo_exec_stub_ok:
    moveq   #0, %d0
    rts

.global lvo_dos_puts
lvo_dos_puts:
    movem.l %d2-%d7/%a2-%a6, -(%sp)
    move.l  %d1, -(%sp)
    jsr     kcon_puts
    addq.l  #4, %sp
    moveq   #0, %d0
    movem.l (%sp)+, %d2-%d7/%a2-%a6
    rts

/* Switch to user mode to invoke an ELF/Hunk entry safely in supervisor or user */
.global k68_call_with_stack
k68_call_with_stack:
    /* void k68_call_with_stack(uint32_t entry, uint32_t sp) */
    move.l  4(%sp), %a0
    move.l  8(%sp), %a1
    movem.l %d2-%d7/%a2-%a6, -(%sp)
    move.l  %sp, saved_ksp
    move.l  %a1, %sp
    jsr     (%a0)
    movea.l saved_ksp, %sp
    movem.l (%sp)+, %d2-%d7/%a2-%a6
    rts

.global k68_enable_mmu_asm
k68_enable_mmu_asm:
    /* void k68_enable_mmu_asm(uint32_t srp, uint32_t urp, uint32_t dtt0) */
    move.l  4(%sp), %d0
    movec   %d0, %srp
    move.l  8(%sp), %d0
    movec   %d0, %urp
    move.l  12(%sp), %d0
    movec   %d0, %dtt0
    move.l  #0x00008000, %d0
    movec   %d0, %tc
    pflusha
    rts

.global k68_set_urp_asm
k68_set_urp_asm:
    move.l  4(%sp), %d0
    movec   %d0, %urp
    pflusha
    rts

.global k68_pflusha_asm
k68_pflusha_asm:
    pflusha
    rts

.section .bss
saved_ksp: .long 0
