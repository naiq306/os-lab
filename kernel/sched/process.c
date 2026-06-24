#include <os/list.h>
#include <os/sched.h>
#include <os/loader.h>
#include <os/mm.h>
#include <os/string.h>
#include <os/task.h>
#include <os/irq.h>
#include <csr.h>
#include <printk.h>
#include <util.h>
#include <os/lock.h>
#include <os/fs.h>

extern void ret_from_exception();

static inline bool is_kernel_pgdir(uintptr_t pgdir)
{
    return pgdir == (uintptr_t)(PGDIR_PA | KERNEL_VA_TAG);
}

static void release_user_memory(pcb_t *p)
{
    if (!p->pgdir || is_kernel_pgdir(p->pgdir)) {
        return;
    }

    PTE *pgdir = (PTE *)p->pgdir;
    size_t user_limit = NUM_PTE_ENTRY / 2;

    for (size_t i = 0; i < user_limit; ++i) {
        if (!get_attribute(pgdir[i], _PAGE_PRESENT)) {
            continue;
        }
        uintptr_t pmd_pa = get_pa(pgdir[i]);
        printl("[proc] releasing pgdir[%d] = 0x%x, pmd_pa = 0x%x\n", i, pgdir[i], pmd_pa);
        PTE *pmd = (PTE *)pa2kva(pmd_pa);

        for (size_t j = 0; j < NUM_PTE_ENTRY; ++j) {
            if (!get_attribute(pmd[j], _PAGE_PRESENT)) {
                continue;
            }
            uintptr_t pte_pa = get_pa(pmd[j]);
            printl("[proc] releasing pmd[%d] = 0x%x, pte_pa = 0x%x\n", j, pmd[j], pte_pa);
            PTE *pte = (PTE *)pa2kva(pte_pa);

            for (size_t k = 0; k < NUM_PTE_ENTRY; ++k) {
                PTE entry = pte[k];
                if (get_attribute(entry, _PAGE_PRESENT)) {
                    uintptr_t leaf_pa = get_pa(entry);
                    printl("[proc] releasing pte[%d] = 0x%x, leaf_pa = 0x%x\n", k, entry, leaf_pa);
                    mm_swap_detach_pte(&pte[k]);
                    freePage(pa2kva(leaf_pa));
                    pte[k] = 0;
                } else if (pte_is_swapped(entry)) {
                    mm_swap_release_slot(entry);
                    pte[k] = 0;
                }
            }

            freePage(pa2kva(pte_pa));
            pmd[j] = 0;
        }

        freePage(pa2kva(pmd_pa));
        pgdir[i] = 0;
    }

    mm_swap_remove_pgdir(p->pgdir);
    freePage(p->pgdir);
    p->pgdir = 0;
}

void init_pcb_stack(
    ptr_t kernel_stack, uintptr_t user_stack_top_va,
    uintptr_t user_stack_base_va, uintptr_t user_stack_base_kva,
    uintptr_t entry_point, pcb_t *pcb, int argc, char *argv[])
{
    regs_context_t *pt_regs =
        (regs_context_t *)(kernel_stack - sizeof(regs_context_t));
    
    // Initialize registers
    for (int i = 0; i < REG_NUM; i++) {
        pt_regs->regs[i] = 0;
    }
    
    pt_regs->regs[REG_RA] = (reg_t)entry_point;
    pt_regs->regs[REG_SP] = (reg_t)user_stack_top_va;
    pt_regs->regs[REG_TP] = (reg_t)pcb;
    pt_regs->sepc = (reg_t)entry_point;
    pt_regs->sstatus = 0;
    pt_regs->sstatus &= ~SR_SPP;
    pt_regs->sstatus |= SR_SPIE;
    pt_regs->sstatus |= SR_SUM;

    // Handle arguments
    // a0 = argc
    // a1 = argv (pointer to array of pointers on user stack)
    
    // We need to copy argv strings and array to user stack.
    // Since we are in kernel and share address space, we can write directly to user_stack.
    // Layout:
    // High Address
    // [ Strings ]
    // [ argv array ]
    // [ alignment ]
    // Low Address <- user_sp
    
    uintptr_t current_sp = user_stack_top_va;
    
    if (argc > 0) {
        current_sp -= (argc + 1) * sizeof(uintptr_t);
        uintptr_t argv_va = current_sp;
        uintptr_t argv_kva = user_stack_base_kva + (argv_va - user_stack_base_va);
        uintptr_t *argv_base = (uintptr_t *)argv_kva;

        for (int k = 0; k < argc; k++) {
            int len = strlen(argv[k]) + 1;
            current_sp -= len;
            uintptr_t arg_va = current_sp;
            uintptr_t arg_kva = user_stack_base_kva + (arg_va - user_stack_base_va);
            memcpy((uint8_t *)arg_kva, (uint8_t *)argv[k], len);
            argv_base[k] = arg_va;
        }
        argv_base[argc] = 0;
        
        current_sp = ROUNDDOWN(current_sp, 128);
        
        pt_regs->regs[REG_A0] = (reg_t)argc;
        pt_regs->regs[REG_A1] = (reg_t)argv_va;
        pt_regs->regs[REG_SP] = (reg_t)current_sp;
    } else {
        pt_regs->regs[REG_A0] = 0;
        pt_regs->regs[REG_A1] = 0;
    }

    switchto_context_t *pt_switchto =
        (switchto_context_t *)((ptr_t)pt_regs - sizeof(switchto_context_t));
    for (int i = 0; i < REG_SAVED_NUM; i++) {
        pt_switchto->regs[i] = 0;
    }
    pt_switchto->regs[REG_SAVED_RA] = (reg_t)ret_from_exception;
    pt_switchto->regs[REG_SAVED_SP] = (reg_t)pt_regs;
    pcb->kernel_sp = (reg_t)pt_switchto;
    pcb->user_sp = (reg_t)current_sp;
    pcb->user_stack_base = user_stack_base_kva;
}

pid_t do_exec(char *name, int argc, char *argv[])
{
    if (!name) {
        return -1;
    }

    int taskid = -1;
    for (int t = 0; t < TASK_MAXNUM; t++) {
        if (tasks[t].size == 0) {
            continue;
        }
        if (strcmp(tasks[t].name, name) == 0) {
            taskid = t;
            break;
        }
    }
    if (taskid < 0) {
        printk("Task '%s' not found!\n", name);
        return -1;
    }

    int slot = -1;
    for (int i = 0; i < NUM_MAX_TASK; i++) {
        if (pcb[i].status == TASK_EXITED) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        printk("No more PCB!\n");
        return -1;
    }

    pcb_t *p = &pcb[slot];
    task_info_t *ti = &tasks[taskid];

    if (p->kernel_stack_base == 0) {
        p->kernel_stack_base = allocPage(1);
    }

    uintptr_t pgdir_kva = allocPage(1);
    clear_pgdir(pgdir_kva);
    share_pgtable(pgdir_kva, (uintptr_t)(PGDIR_PA | KERNEL_VA_TAG));

    uintptr_t entry_point = load_task_img(taskid, pgdir_kva);
    if (entry_point == 0) {
        printk("Task '%s' not found! No entry point.\n", name);
        freePage(pgdir_kva);
        return -1;
    }

    uintptr_t user_stack_base_va = USER_STACK_ADDR - PAGE_SIZE;
    uintptr_t user_stack_base_kva = alloc_page_helper(user_stack_base_va, pgdir_kva);
    if (user_stack_base_kva == 0) {
        printk("[process] OOM while allocating user stack for %s\n", ti->name);
        freePage(pgdir_kva);
        return -1;
    }
    uintptr_t user_stack_top_va = USER_STACK_ADDR;

    p->pid = slot + 1;
    p->status = TASK_READY;
    p->cursor_x = 0;
    p->cursor_y = 0;
    p->wakeup_time = 0;
    p->workload = 0;
    p->finished_round = 0;
    p->weight = 1;
    p->stride = 0;
    p->pass = 0;
    p->lock_num = 0;
    p->cwd_ino = (current_running && current_running->pid != 0) ? current_running->cwd_ino : ROOT_INO;
    p->pgdir = pgdir_kva;
    strcpy(p->name, name);

    p->wait_list.next = &p->wait_list;
    p->wait_list.prev = &p->wait_list;

    ptr_t kernel_sp = p->kernel_stack_base + PAGE_SIZE;
    init_pcb_stack(kernel_sp, user_stack_top_va, user_stack_base_va,
                   user_stack_base_kva, entry_point, p, argc, argv);

    list_push_back(&ready_queue, &p->list_node);

    printl("[process] Initialized task %s (pid=%d, entry=0x%lx).\n",
           ti->name, p->pid, entry_point);

    return p->pid;
}

void do_exit(void)
{
    do_kill(current_running->pid);
}

int do_kill(pid_t pid)
{
    pcb_t *p = NULL;
    if (pid == 0) return 0; // Can't kill pid 0 (idle)? Or pid 0 is invalid.

    for (int i = 0; i < NUM_MAX_TASK; i++) {
        if (pcb[i].pid == pid) {
            p = &pcb[i];
            break;
        }
    }

    if (!p || p->status == TASK_EXITED) {
        return 0; // Not found or already exited
    }

    // Remove from ready/specific block queues
    if (p->status == TASK_READY || p->status == TASK_BLOCKED) {
        list_del_node(&p->list_node);
    }

    // Release and cleanup any mutex resources the process holds or waits for
    do_mutex_release_by_pcb(p);

    bool killing_current = (p == current_running);
    if (killing_current && !is_kernel_pgdir(p->pgdir)) {
        set_satp(SATP_MODE_SV39, 0, PGDIR_PA >> NORMAL_PAGE_SHIFT);
        local_flush_tlb_all();
    }

    release_user_memory(p);
    p->user_sp = 0;
    p->user_stack_base = 0;

    p->status = TASK_EXITED;
    p->pid = 0;
    p->name[0] = '\0';
    p->pgdir = is_kernel_pgdir(p->pgdir) ? p->pgdir : 0;
    p->lock_num = 0;
    p->cpu_id = 0;
    p->cpu_mask = 0;
    p->cursor_x = 0;
    p->cursor_y = 0;
    p->wakeup_time = 0;
    p->workload = 0;
    p->finished_round = 0;
    p->weight = 0;
    p->stride = 0;
    p->pass = 0;
    p->kernel_sp = 0;
    p->user_sp = 0;
    p->cwd_ino = ROOT_INO;

    // Wake up waiting processes
    while (!list_is_empty(&p->wait_list)) {
        list_node_t *node = p->wait_list.next;
        do_unblock(node);
    }
    p->wait_list.next = &p->wait_list;
    p->wait_list.prev = &p->wait_list;
    p->list_node.next = &p->list_node;
    p->list_node.prev = &p->list_node;

    if (killing_current) {
        do_scheduler();
    }

    return 1;
}

int do_waitpid(pid_t pid)
{
    pcb_t *p = NULL;
    for (int i = 0; i < NUM_MAX_TASK; i++) {
        if (pcb[i].pid == pid) {
            p = &pcb[i];
            break;
        }
    }

    if (!p) return 0;
    if (p->status == TASK_EXITED) return 0;

    // Block current process
    current_running->status = TASK_BLOCKED;
    list_push_back(&p->wait_list, &current_running->list_node);
    do_scheduler();
    
    return 1;
}

void do_process_show()
{
    printk("[PROCESS TABLE]\n");
    for (int i = 0; i < NUM_MAX_TASK; i++) {
        if (pcb[i].pid != 0 && pcb[i].status != TASK_EXITED) {
            char *status_str;
            switch (pcb[i].status) {
                case TASK_BLOCKED: status_str = "BLOCKED"; break;
                case TASK_RUNNING: status_str = "RUNNING"; break;
                case TASK_READY:   status_str = " READY "; break;
                case TASK_EXITED:  status_str = " EXITED"; break;
                default:           status_str = "UNKNOWN"; break;
            }
            printk("[%d] PID: %d  STATUS: %s  MASK: 0x%x  NAME: %s  CPU: %u\n",
                   i, pcb[i].pid, status_str, pcb[i].cpu_mask, pcb[i].name, pcb[i].cpu_id);
        }
    }
}

pid_t do_getpid()
{
    return current_running->pid;
}
