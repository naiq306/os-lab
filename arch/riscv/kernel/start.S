/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (C) 2012 Regents of the University of California
 */

#include <asm.h>
#include <csr.h>

/* maybe you need another stack for booting? */
.equ boot_stack_top_base, 0x51000000

.section ".bootkernel_entry","ax"
ENTRY(_boot)
  /*
   * this is the entrypoint of the kernel. 
   * Don't clear BSS here
   */

  /* Mask all interrupts */
  csrw CSR_SIE, zero
  csrw CSR_SIP, zero

  la sp, boot_stack_top_base

  csrr a0, CSR_MHARTID
  mv   t0, a0
  li   t1, 4096
  mul  t0, t0, t1
  li   sp, boot_stack_top_base
  add  sp, sp, t0

  // this will never return
  call boot_kernel


loop:
  wfi
  j loop

END(_boot)
