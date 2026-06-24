#include <asm.h>

.section ".entry_function","ax"
ENTRY(_start)
    /* [p1-task3] setup C runtime environment for the user program */
    la  t0, __bss_start
    la  t1, __BSS_END__

bss_init_loop:
    bge t0, t1, bss_init_done
    sw  zero, 0(t0)
    addi t0, t0, 4
    j   bss_init_loop

bss_init_done:
    # addi sp, sp, -8
    # sd  ra, 0(sp)

    /* [p1-task3] enter main function */
    jal   main

    /* [p1-task3] finish task and return to the kernel, replace this in p3-task2! */
    # ld  ra, 0(sp)
    # addi sp, sp, 8
    # jr  ra

    /************************************************************/
    /* TODO: [P3] call sys_exit */
    /************************************************************/
    call sys_exit

// while(1) loop, unreachable here
loop:
    wfi
    j loop

END(_start)
