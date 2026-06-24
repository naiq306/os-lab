#include <sys/syscall.h>
#include <printk.h>

long (*syscall[NUM_SYSCALLS])();

void handle_syscall(regs_context_t *regs, uint64_t interrupt, uint64_t scause)
{
    /* TODO: [p2-task3] handle syscall exception */
    /**
     * HINT: call syscall function like syscall[fn](arg0, arg1, arg2),
     * and pay attention to the return value and sepc
     */
    long code = regs->regs[REG_A7];
    long arg0 = regs->regs[REG_A0];
    long arg1 = regs->regs[REG_A1];
    long arg2 = regs->regs[REG_A2];
    long arg3 = regs->regs[REG_A3];
    long arg4 = regs->regs[REG_A4];

    // printl("syscall[code=%d](%d, %d, %d, %d, %d)\n", code, arg0, arg1, arg2, arg3, arg4);
    
    long (*syscall_fn)(long, long, long, long, long) = syscall[code];

    long ret = syscall_fn(arg0, arg1, arg2, arg3, arg4);

    regs->regs[REG_A0] = ret;
    regs->sepc += 4;
}
