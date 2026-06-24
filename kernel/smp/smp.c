#include <atomic.h>
#include <os/sched.h>
#include <os/smp.h>
#include <os/lock.h>
#include <os/kernel.h>
#include <printk.h>

extern void send_ipi(const unsigned long *hart_mask);

/* Big kernel lock defined in locking */
extern spin_lock_t kernel_big_lock;
uint64_t cpu_id;

void smp_init()
{
    spin_lock_init(&kernel_big_lock);
}

void wakeup_other_hart()
{
    unsigned long mask = 0;
    for (int i = 1; i < NR_CPUS; i++) mask |= (1UL << i);
    if (mask)
        send_ipi(&mask);
}

void lock_kernel()
{
    spin_lock_acquire(&kernel_big_lock);
}

void unlock_kernel()
{
    spin_lock_release(&kernel_big_lock);
}
