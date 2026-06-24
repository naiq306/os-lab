#include <common.h>
#include <asm.h>
#include <asm/unistd.h>
#include <os/loader.h>
#include <os/irq.h>
#include <os/sched.h>
#include <os/lock.h>
#include <os/kernel.h>
#include <os/task.h>
#include <os/string.h>
#include <os/mm.h>
#include <os/time.h>
#include <os/ioremap.h>
#include <sys/syscall.h>
#include <screen.h>
#include <e1000.h>
#include <printk.h>
#include <os/ioimage.h>
#include <type.h>
#include <csr.h>
#include <os/smp.h>
#include <os/net.h>
#include <plic.h>
#include <os/fs.h>

#define VERSION_BUF 50
#define NEWLINE "\n\r"
#define COMMANDS "Commands: list | run <name> | batch list | batch add <line> | batch write <line> | batch run | q" NEWLINE

char buf[VERSION_BUF];

// Task info array
task_info_t tasks[TASK_MAXNUM];
static int tasknum = 0;
static unsigned long batch_offset = 0;
static unsigned int  batch_size   = 0;

static void bios_sd_read_chunked(uintptr_t kva, uint32_t sectors, uint32_t start)
{
    while (sectors) {
        uint32_t chunk = sectors > 64 ? 64 : sectors;
        bios_sd_read((unsigned long)kva2pa(kva), chunk, start);
        kva += (uintptr_t)chunk * SECTOR_SIZE;
        start += chunk;
        sectors -= chunk;
    }
}

static void init_jmptab(void)
{
    volatile long (*(*jmptab))() = (volatile long (*(*))())KERNEL_JMPTAB_BASE;

    jmptab[CONSOLE_PUTSTR]  = (volatile long (*)())port_write;
    jmptab[CONSOLE_PUTCHAR] = (volatile long (*)())port_write_ch;
    jmptab[CONSOLE_GETCHAR] = (volatile long (*)())port_read_ch;
    jmptab[SD_READ]         = (volatile long (*)())sd_read;
    jmptab[SD_WRITE]        = (volatile long (*)())sd_write;
    jmptab[QEMU_LOGGING]    = (volatile long (*)())qemu_logging;
    jmptab[SET_TIMER]       = (volatile long (*)())set_timer;
    jmptab[READ_FDT]        = (volatile long (*)())read_fdt;
    jmptab[MOVE_CURSOR]     = (volatile long (*)())screen_move_cursor;
    jmptab[PRINT]           = (volatile long (*)())printk;
    jmptab[YIELD]           = (volatile long (*)())do_scheduler;
    jmptab[MUTEX_INIT]      = (volatile long (*)())do_mutex_lock_init;
    jmptab[MUTEX_ACQ]       = (volatile long (*)())do_mutex_lock_acquire;
    jmptab[MUTEX_RELEASE]   = (volatile long (*)())do_mutex_lock_release;

    // TODO: [p2-task1] (S-core) initialize system call table.

}

static void init_task_info(void)
{
    // TODO: [p1-task4] Init 'tasks' array via reading app-info sector
    // NOTE: You need to get some related arguments from bootblock first

    tasknum = *(volatile short *)BB_TASK_NUM_LOC;
    unsigned long taskinfo_offset = *(volatile unsigned long *)BB_TASKINFO_LOC;
    batch_offset = *(volatile unsigned long *)BB_BATCH_OFFS_LOC;
    batch_size   = *(volatile unsigned int  *)BB_BATCH_SIZE_LOC;
    if (tasknum > TASK_MAXNUM) tasknum = TASK_MAXNUM;

    uint32_t bytes = (uint32_t)(tasknum * sizeof(task_info_t));
    uint8_t *pdst = (uint8_t *)tasks;

    uint32_t cur_off = (uint32_t)taskinfo_offset;
    uint32_t cur_sector = cur_off / SECTOR_SIZE;
    uint32_t first_remain  = cur_off % SECTOR_SIZE;
    static uint8_t tmpbuf[SECTOR_SIZE];

    if (first_remain != 0) {
        bios_sd_read_chunked((uintptr_t)tmpbuf, 1, cur_sector);
        uint32_t read_size = SECTOR_SIZE - first_remain;
        if (read_size > bytes) read_size = bytes;
        memcpy(pdst, tmpbuf + first_remain, read_size);
        pdst += read_size; bytes -= read_size; cur_off += read_size; cur_sector++;
    }

    uint32_t full_secs = bytes / SECTOR_SIZE;
    if (full_secs) {
        bios_sd_read_chunked((uintptr_t)pdst, full_secs, cur_sector);
        uint32_t read_size = full_secs * SECTOR_SIZE;
        pdst += read_size; bytes -= read_size; cur_off += read_size; cur_sector += full_secs;
    }

    if (bytes) {
        bios_sd_read_chunked((uintptr_t)tmpbuf, 1, cur_sector);
        memcpy(pdst, tmpbuf, bytes);
    }

    // for (int i = 0; i < tasknum; i++) {
    //     printk("Task #%d: %s\n", i, tasks[i].name);
    // }
    // latency(5);
}

static void init_pcb(void)
{
    for (int i = 0; i < NUM_MAX_TASK; ++i) {
        pcb[i] = (pcb_t){0};
        pcb[i].status = TASK_EXITED;
        pcb[i].wait_list.next = &pcb[i].wait_list;
        pcb[i].wait_list.prev = &pcb[i].wait_list;
        pcb[i].list_node.next = &pcb[i].list_node;
        pcb[i].list_node.prev = &pcb[i].list_node;
    }

    current_running_array[0] = &pid0_pcb;
    current_running_array[1] = &s_pid0_pcb;
    strcpy(pid0_pcb.name, "init");
    pid0_pcb.wait_list.next = &pid0_pcb.wait_list;
    pid0_pcb.wait_list.prev = &pid0_pcb.wait_list;
    pid0_pcb.status = TASK_RUNNING;
    pid0_pcb.pgdir = (uintptr_t)(PGDIR_PA | KERNEL_VA_TAG);

    s_pid0_pcb.wait_list.next = &s_pid0_pcb.wait_list;
    s_pid0_pcb.wait_list.prev = &s_pid0_pcb.wait_list;
    s_pid0_pcb.status = TASK_READY;
    s_pid0_pcb.pgdir = (uintptr_t)(PGDIR_PA | KERNEL_VA_TAG);
}

static void init_syscall(void)
{
    // TODO: [p2-task3] initialize system call table.
    syscall[SYSCALL_SLEEP]          = (long (*)())do_sleep;
    syscall[SYSCALL_YIELD]          = (long (*)())do_scheduler;
    syscall[SYSCALL_READCH]         = (long (*)())screen_getchar;
    syscall[SYSCALL_WRITE]          = (long (*)())screen_write;
    syscall[SYSCALL_CURSOR]         = (long (*)())screen_move_cursor;
    syscall[SYSCALL_REFLUSH]        = (long (*)())screen_reflush;
    syscall[SYSCALL_CLEAR]          = (long (*)())screen_clear;
    syscall[SYSCALL_GET_TIMEBASE]   = (long (*)())get_time_base;
    syscall[SYSCALL_GET_TICK]       = (long (*)())get_ticks;
    // lock syscalls
    syscall[SYSCALL_LOCK_INIT]      = (long (*)())do_mutex_lock_init;
    syscall[SYSCALL_LOCK_ACQ]       = (long (*)())do_mutex_lock_acquire;
    syscall[SYSCALL_LOCK_RELEASE]   = (long (*)())do_mutex_lock_release;
    syscall[SYSCALL_SET_WORKLOAD]   = (long (*)())do_set_sche_workload;
    // process syscalls
    syscall[SYSCALL_EXEC]           = (long (*)())do_exec;
    syscall[SYSCALL_EXIT]           = (long (*)())do_exit;
    syscall[SYSCALL_KILL]           = (long (*)())do_kill;
    syscall[SYSCALL_WAITPID]        = (long (*)())do_waitpid;
    syscall[SYSCALL_PS]             = (long (*)())do_process_show;
    syscall[SYSCALL_GETPID]         = (long (*)())do_getpid;
    // barrier syscalls
    syscall[SYSCALL_BARR_INIT]      = (long (*)())do_barrier_init;
    syscall[SYSCALL_BARR_WAIT]      = (long (*)())do_barrier_wait;
    syscall[SYSCALL_BARR_DESTROY]   = (long (*)())do_barrier_destroy;
    // condition variable syscalls
    syscall[SYSCALL_COND_INIT]      = (long (*)())do_condition_init;
    syscall[SYSCALL_COND_WAIT]      = (long (*)())do_condition_wait;
    syscall[SYSCALL_COND_SIGNAL]    = (long (*)())do_condition_signal;
    syscall[SYSCALL_COND_BROADCAST] = (long (*)())do_condition_broadcast;
    syscall[SYSCALL_COND_DESTROY]   = (long (*)())do_condition_destroy;
    // mailbox syscalls
    syscall[SYSCALL_MBOX_OPEN]      = (long (*)())do_mbox_open;
    syscall[SYSCALL_MBOX_CLOSE]     = (long (*)())do_mbox_close;
    syscall[SYSCALL_MBOX_SEND]      = (long (*)())do_mbox_send;
    syscall[SYSCALL_MBOX_RECV]      = (long (*)())do_mbox_recv;
    // memory syscalls
    syscall[SYSCALL_GET_VM_STATS]   = (long (*)())get_vm_stat;
    syscall[SYSCALL_SET_MAX_MEMORY] = (long (*)())set_max_memory;
    // net syscalls
    syscall[SYSCALL_NET_SEND]       = (long (*)())do_net_send;
    syscall[SYSCALL_NET_RECV]       = (long (*)())do_net_recv;
    syscall[SYSCALL_NET_RECV_STREAM] = (long (*)())do_net_recv_stream;
    // file system syscalls
    syscall[SYSCALL_FS_MKFS]        = (long (*)())do_mkfs;
    syscall[SYSCALL_FS_STATFS]      = (long (*)())do_statfs;
    syscall[SYSCALL_FS_CD]          = (long (*)())do_cd;
    syscall[SYSCALL_FS_MKDIR]       = (long (*)())do_mkdir;
    syscall[SYSCALL_FS_RMDIR]       = (long (*)())do_rmdir;
    syscall[SYSCALL_FS_LS]          = (long (*)())do_ls;
    syscall[SYSCALL_FS_PWD]         = (long (*)())do_pwd;
    syscall[SYSCALL_FS_OPEN]        = (long (*)())do_open;
    syscall[SYSCALL_FS_READ]        = (long (*)())do_read;
    syscall[SYSCALL_FS_WRITE]       = (long (*)())do_write;
    syscall[SYSCALL_FS_CLOSE]       = (long (*)())do_close;
    syscall[SYSCALL_FS_LN]          = (long (*)())do_ln;
    syscall[SYSCALL_FS_RM]          = (long (*)())do_rm;
    syscall[SYSCALL_FS_LSEEK]       = (long (*)())do_lseek;
}
/************************************************************/

/*
 * Once a CPU core calls this function,
 * it will stop executing!
 */
static void kernel_brake(void)
{
    disable_interrupt();
    unlock_kernel();
    while (1)
        __asm__ volatile("wfi");
}

int main(void)
{    
    if (get_current_cpu_id() == 0) {
        current_running_array[0] = &pid0_pcb;

        // Init jump table provided by kernel and bios(ΦωΦ)
        init_jmptab();

        // Init symmetric multiprocessing (QAQ)
        smp_init();
        lock_kernel();
        cpu_id = get_current_cpu_id();
        printk("> [SMP] hart %ld initialized.\n", cpu_id);

        // Init task information (〃'▽'〃)
        init_task_info();

        // Init Process Control Blocks |•'-'•) ✧
        init_pcb();
        printk("> [INIT] PCB initialization succeeded.\n");

        // Read Flatten Device Tree (｡•ᴗ-)_
        // time_base = bios_read_fdt(TIMEBASE);
        // e1000 = (volatile uint8_t *)bios_read_fdt(ETHERNET_ADDR);
        // uint64_t plic_addr = bios_read_fdt(PLIC_ADDR);
        // uint32_t nr_irqs = (uint32_t)bios_read_fdt(NR_IRQS);
        // printk("> [INIT] e1000: %lx, plic_addr: %lx, nr_irqs: %lx.\n", e1000, plic_addr, nr_irqs);

        // IOremap
        // plic_addr = (uintptr_t)ioremap((uint64_t)plic_addr, 0x4000 * NORMAL_PAGE_SIZE);
        // e1000 = (uint8_t *)ioremap((uint64_t)e1000, 8 * NORMAL_PAGE_SIZE);
        // printk("> [INIT] IOremap initialization succeeded.\n");

        // Init lock mechanism o(´^｀)o
        init_locks();
        printk("> [INIT] Lock mechanism initialization succeeded.\n");
        // Init barriers and conditions
        init_barriers();
        init_conditions();

        // Init mailbox IPC
        init_mbox();

        // Init interrupt (^_^)
        init_exception();
        printk("> [INIT] Interrupt processing initialization succeeded.\n");

        // TODO: [p5-task4] Init plic
        // plic_init(plic_addr, nr_irqs);
        // printk("> [INIT] PLIC initialized successfully. addr = 0x%lx, nr_irqs=0x%x\n", plic_addr, nr_irqs);

        // Init network device
        // e1000_init();
        // printk("> [INIT] E1000 device initialized successfully.\n");

        // Init system call table (0_0)
        init_syscall();
        printk("> [INIT] System call initialized successfully.\n");

        // Init screen (QAQ)
        init_screen();
        printk("> [INIT] SCREEN initialization succeeded.\n");

        // do_exec("shell", 0, NULL);

        unlock_kernel();
        wakeup_other_hart();
        lock_kernel();
    } else {
        lock_kernel();
        setup_exception();
        cpu_id = 1;
        current_running->status = TASK_RUNNING;
        current_running->cursor_x = 0;
        current_running->cursor_y = 5;
    }
    

    /*
     * Just start kernel with VM and print this string
     * in the first part of task 1 of project 4.
     * NOTE: if you use SMP, then every CPU core should call
     *  `kernel_brake()` to stop executing!
     */
    printk("> [INIT] CPU #%u has entered kernel with VM!\n", cpu_id);
    // TODO: [p4-task1 cont.] remove the brake and continue to start user processes.
    // kernel_brake();

    if (cpu_id == 0) {
        if (do_exec("shell", 0, NULL) == 0) {
            printk("> [INIT] Failed to launch shell.\n");
        }
    }

    // TODO: [p2-task4] Setup timer interrupt and enable all interrupt globally
    // NOTE: The function of sstatus.sie is different from sie's
    bios_set_timer(get_ticks() + TIMER_INTERVAL);

    printk("> [INIT] CPU %u init succeeded.\n", cpu_id);

    unlock_kernel();

    // Infinite while loop, where CPU stays in a low-power state (QAQQQQQQQQQQQ)
    while (1)
    {
        // If you do non-preemptive scheduling, it's used to surrender control
        // do_scheduler();

        // If you do preemptive scheduling, they're used to enable CSR_SIE and wfi
        enable_preempt();
        asm volatile("wfi");
    }

    return 0;
}
