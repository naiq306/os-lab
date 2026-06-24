#include <asm.h>
#include <csr.h>

ENTRY(setup_exception)

  /* TODO: [p2-task3] save exception_handler_entry into STVEC */
  la t0, exception_handler_entry
  csrw CSR_STVEC, t0

  csrw CSR_SIP, zero

  /* TODO: [p2-task4] enable interrupts globally */
  j enable_interrupt

ENDPROC(setup_exception)
