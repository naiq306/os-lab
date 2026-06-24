/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (C) 2012 Regents of the University of California
 */

#include <asm.h>
#include <csr.h>

#define KERNEL_STACK		0xffffffc050500000

.section ".entry_function","ax"
ENTRY(_start)
  /* Mask all interrupts */
  csrw CSR_SIE, zero
  csrw CSR_SIP, zero
  addi a0, a0, 0

  li  t0, SR_SUM
  csrs CSR_SSTATUS, t0

  /* TODO: [p1-task2] setup C environment */
  
  csrr t0, CSR_MHARTID
  li   t1, (1024 * 1024)
  mul  t0, t0, t1
  li   sp, KERNEL_STACK
  add  sp, sp, t0

  csrr t0, CSR_MHARTID
  bnez t0, s_start

  /* TODO: [p1-task2] clear BSS for flat non-ELF images */
  la  s0, __bss_start
  la  s1, __BSS_END__
  bge s0, s1, end_loop
bss_init_loop:
  sw  zero, 0(s0)
  addi s0, s0, 4
  blt s0, s1, bss_init_loop

end_loop:
  la  tp, pid0_pcb
  j main

s_start:
  la  tp, s_pid0_pcb
  call main

loop:
  wfi
  j loop

END(_start)
