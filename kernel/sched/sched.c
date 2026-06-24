#include <os/list.h>
#include <os/lock.h>
#include <os/sched.h>
#include <os/time.h>
#include <os/mm.h>
#include <screen.h>
#include <printk.h>
#include <assert.h>
#include <util.h>
#include <os/net.h>
#include <os/fs.h>

pcb_t pcb[NUM_MAX_TASK];
const ptr_t pid0_stack[NR_CPUS] = {
    INIT_KERNEL_STACK + PAGE_SIZE,
    INIT_KERNEL_STACK + PAGE_SIZE + (64 * 1024) /* second hart stack offset */
};
pcb_t pid0_pcb = {
    .pid = 0,
    .kernel_sp = (ptr_t)pid0_stack[0],
    .user_sp = (ptr_t)pid0_stack[0],
    .pgdir = (uintptr_t)(PGDIR_PA | KERNEL_VA_TAG),
    .cpu_id = 0,
    .workload = 0,
    .weight = 1,
    .stride = 0,
    .pass = 0,
    .finished_round = 0,
    .cwd_ino = ROOT_INO,
};

pcb_t s_pid0_pcb = {
    .pid = 0,
    .kernel_sp = (ptr_t)pid0_stack[1],
    .user_sp = (ptr_t)pid0_stack[1],
    .pgdir = (uintptr_t)(PGDIR_PA | KERNEL_VA_TAG),
    .cpu_id = 1,
    .workload = 0,
    .weight = 1,
    .stride = 0,
    .pass = 0,
    .finished_round = 0,
    .cwd_ino = ROOT_INO,
};

pcb_t *current_running_array[NR_CPUS];

LIST_HEAD(ready_queue);
LIST_HEAD(sleep_queue);

pcb_t *node_to_pcb(list_node_t *node) {
    return container_of(node, pcb_t, list_node);
}

void do_scheduler(void)
{
    // TODO: [p2-task3] Check sleep queue to wake up PCBs
    check_sleeping();
    check_recv_block();

    /************************************************************/
    // TODO: [p5-task3] Check send/recv queue to unblock PCBs
    /************************************************************/

    // TODO: [p2-task1] Modify the current_running pointer.
    pcb_t *prev_proc = current_running;
    pcb_t *next_proc = (cpu_id == 0) ? &pid0_pcb : &s_pid0_pcb;

    if (prev_proc->pid != 0 && prev_proc->status == TASK_RUNNING) {
        prev_proc->status = TASK_READY;
        // advance its pass by its stride to reflect consumed slice
        prev_proc->pass += prev_proc->stride;
        list_push_back(&ready_queue, &prev_proc->list_node);
    }

    // Pick task with minimal pass (stride scheduling). Traverse ready_queue.
    if (!list_is_empty(&ready_queue)) {
        list_node_t *min_node = NULL;
        uint64_t min_pass = (uint64_t)-1;
        for (list_node_t *node = ready_queue.next; node != &ready_queue; node = node->next) {
            pcb_t *p = node_to_pcb(node);
            if (p->pass < min_pass) {
                min_pass = p->pass;
                min_node = node;
            }
        }
        // detach selected node
        list_del_node(min_node);
        next_proc = node_to_pcb(min_node);
    }

    next_proc->status = TASK_RUNNING;
    next_proc->cpu_id = cpu_id;

    // TODO: [p2-task1] switch_to current_running
    
    if (prev_proc != next_proc) {
        uintptr_t pgdir_pa = kva2pa(next_proc->pgdir);
        set_satp(SATP_MODE_SV39, 0, pgdir_pa >> NORMAL_PAGE_SHIFT);
        local_flush_tlb_all();
    }
    current_running = next_proc;
    switch_to(prev_proc, next_proc);

    // move_cursor should be done AFTER current_running has been switched,
    // because this function modifies current_running->cursor_*
    screen_move_cursor(current_running->cursor_x, current_running->cursor_y);
}

void do_sleep(uint32_t sleep_time)
{
    // TODO: [p2-task3] sleep(seconds)
    // NOTE: you can assume: 1 second = 1 `timebase` ticks
    // 1. block the current_running
    do_block(&current_running->list_node, &sleep_queue);
    // 2. set the wake up time for the blocked task
    current_running->wakeup_time = get_timer() + sleep_time;
    // 3. reschedule because the current_running is blocked.
    do_scheduler();
}

void do_block(list_node_t *pcb_node, list_head_t *queue)
{
    // TODO: [p2-task2] block the pcb task into the block queue
    pcb_t *p = node_to_pcb(pcb_node);
    if (p->status == TASK_READY || p->status == TASK_BLOCKED) {
        list_del_node(pcb_node);
    }
    p->status = TASK_BLOCKED;
    list_push_back(queue, pcb_node);
}

void do_unblock(list_node_t *pcb_node)
{
    // TODO: [p2-task2] unblock the `pcb` from the block queue
    list_del_node(pcb_node);
    node_to_pcb(pcb_node)->status = TASK_READY;
    list_push_back(&ready_queue, pcb_node);
}

// Scheduler parameters
#define BIG_STRIDE 60000ULL
#define MIN_WEIGHT 2u
#define MAX_WEIGHT 8u

// Global barrier states
static bool wait_sync = 0;

static bool all_finished(void) {
    if ((current_running == &pid0_pcb || current_running == &s_pid0_pcb) || !current_running->finished_round)
        return false;
    
    for (list_node_t *node = ready_queue.next; node != &ready_queue; node = node->next) {
        if (!node_to_pcb(node)->finished_round)
            return false;
    }
    return true;
}

static void clear_finished(void) {
    if (current_running != &pid0_pcb && current_running != &s_pid0_pcb)
        current_running->finished_round = 0;

    for (list_node_t *node = ready_queue.next; node != &ready_queue; node = node->next) {
        pcb_t *pcb = node_to_pcb(node);
        pcb->finished_round = 0;
    }
}

static void update_pcb_finished(pcb_t *pcb) {
    if (!pcb->finished_round) {
        if (pcb->workload == 0) {
            pcb->finished_round = 1;
            wait_sync = 1;
        }
    } else if (wait_sync && all_finished()) {
        wait_sync = 0;
        clear_finished();
    }
}

static inline uint32_t effective_workload(pcb_t *pcb) {
    return (pcb->finished_round && wait_sync) ? 0 : pcb->workload;
}

// Dynamically set workload, recompute weight and stride.

static void update_pcb_stride(pcb_t *pcb) {
    uint32_t workload = effective_workload(pcb);
    uint32_t max = workload;
    uint32_t min = workload;
    for (list_node_t *pnode = ready_queue.next; pnode != &ready_queue; pnode = pnode->next) {
        pcb_t *p = node_to_pcb(pnode);
        uint32_t w = effective_workload(p);
        if (w < min) min = w;
        if (w > max) max = w;
    }
    uint32_t span = (max > min) ? (max - min) : 1; // in case there is no pcb in ready_queue

    // map workload in [mn, mx] to weight in [MIN_WEIGHT, MAX_WEIGHT]
    uint32_t weight = MIN_WEIGHT + (uint64_t)(workload - min) * (MAX_WEIGHT - MIN_WEIGHT) / span;
    if (weight < MIN_WEIGHT) weight = MIN_WEIGHT;

    pcb->weight = weight;
    pcb->stride = (weight) ? (uint32_t)(BIG_STRIDE / weight) : BIG_STRIDE;
}

void do_set_sche_workload(uint32_t workload)
{
    // Update current task's state and apply finished wait-sync policy
    current_running->workload = workload;
    update_pcb_finished(current_running);
    update_pcb_stride(current_running);
}
