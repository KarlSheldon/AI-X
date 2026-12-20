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
.extern mmu68_handle_fault_trap
.extern posix_syscall
.extern posix_syscall_trap
.extern g_last_user_rc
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

/* Format $4 Access Fault handler (COW fork, stack growth, demand-zero, SIGSEGV) */
_vec_access_fault:
    /* If fault happened in supervisor mode (SR bit 13 set), handle safely in place */
    btst    #5, (%sp)
    bne.s   .sup_fault
    sub.l   #80, %sp
    movem.l %d0-%d7/%a0-%a6, (%sp)
    move.l  %usp, %a0
    move.l  %a0, 60(%sp)               /* usp */
    move.w  80(%sp), 64(%sp)           /* sr */
    move.w  86(%sp), 66(%sp)           /* fvo */
    move.l  82(%sp), 68(%sp)           /* pc */
    move.l  88(%sp), 72(%sp)           /* fa */
    move.l  92(%sp), 76(%sp)           /* fslw */
    move.l  %sp, -(%sp)
    jsr     mmu68_handle_fault_trap
    addq.l  #4, %sp
    movea.l %d0, %a0
    bra     _restore_tf_and_rte
.sup_fault:
    movem.l %d0-%d7/%a0-%a6, -(%sp)
    move.l  72(%sp), -(%sp)            /* FSLW */
    move.l  72(%sp), -(%sp)            /* FA */
    jsr     mmu68_handle_access_fault
    addq.l  #8, %sp
    tst.l   %d0
    beq.s   .sup_ok
    movem.l (%sp)+, %d0-%d7/%a0-%a6
.sup_halt:
    stop    #0x2700
    bra.s   .sup_halt
.sup_ok:
    movem.l (%sp)+, %d0-%d7/%a0-%a6
    rte

/* Level 6 Autovector Timer IRQ */
_vec_timer_irq:
    movem.l %d0-%d1/%a0-%a1, -(%sp)
    jsr     k68_timer_tick
    movem.l (%sp)+, %d0-%d1/%a0-%a1
    rte

/* TRAP #0 Linux/m68k-ABI-compatible POSIX Syscall Dispatcher */
_vec_trap0_posix:
    btst    #5, (%sp)
    bne.s   .sup_trap0
    sub.l   #80, %sp
    movem.l %d0-%d7/%a0-%a6, (%sp)
    move.l  %usp, %a0
    move.l  %a0, 60(%sp)               /* usp */
    move.w  80(%sp), 64(%sp)           /* sr */
    move.w  86(%sp), 66(%sp)           /* fvo */
    move.l  82(%sp), 68(%sp)           /* pc */
    clr.l   72(%sp)                    /* fa */
    clr.l   76(%sp)                    /* fslw */
    move.l  %sp, -(%sp)
    jsr     posix_syscall_trap
    addq.l  #4, %sp
    movea.l %d0, %a0
    bra     _restore_tf_and_rte
.sup_trap0:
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

_restore_tf_and_rte:
    move.l  %a0, %d0
    beq.s   _return_to_shell_asm
    /* Copy trapframe to static scratch so switching SSP cannot overlap source */
    lea     _tf_scratch, %a1
    moveq   #19, %d0
.copy_tf:
    move.l  (%a0)+, (%a1)+
    dbra    %d0, .copy_tf
    lea     _tf_scratch, %a1
    /* Dedicated kernel stack for user-mode exceptions (separate from shell stack at 0x002F0000) */
    lea     0x002D8000, %sp
    clr.w   -(%sp)                     /* Format $0, vector offset 0 */
    move.l  68(%a1), -(%sp)            /* PC */
    move.w  64(%a1), -(%sp)            /* SR */
    move.l  60(%a1), %a0
    move.l  %a0, %usp                  /* USP */
    sub.l   #60, %sp
    movea.l %sp, %a0
    moveq   #14, %d0
.copy_regs:
    move.l  (%a1)+, (%a0)+
    dbra    %d0, .copy_regs
    movem.l (%sp)+, %d0-%d7/%a0-%a6
    rte

_return_to_shell_asm:
    movea.l saved_shell_ksp, %sp
    movem.l (%sp)+, %d2-%d7/%a2-%a6
    move.l  g_last_user_rc, %d0
    rts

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

.global k68_enter_user_mode
k68_enter_user_mode:
    /* int k68_enter_user_mode(trapframe_t *tf) */
    move.l  4(%sp), %a0
    movem.l %d2-%d7/%a2-%a6, -(%sp)
    move.l  %sp, saved_shell_ksp
    bra     _restore_tf_and_rte

.global k68_save_fpu
k68_save_fpu:
    movea.l 4(%sp), %a0
    fmovem.x %fp0-%fp7, (%a0)
    fmovem.l %fpcr/%fpsr/%fpiar, 96(%a0)
    rts

.global k68_restore_fpu
k68_restore_fpu:
    movea.l 4(%sp), %a0
    fmovem.x (%a0), %fp0-%fp7
    fmovem.l 96(%a0), %fpcr/%fpsr/%fpiar
    rts

.global k68_pflusha_asm
k68_pflusha_asm:
    pflusha
    rts

.section .bss
.align 4
saved_ksp:       .long 0
saved_shell_ksp: .long 0
_tf_scratch:     .space 80

.section .note.GNU-stack,"",@progbits
