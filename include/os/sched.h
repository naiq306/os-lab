/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * *  * * * * * * * * * * *
 *            Copyright (C) 2018 Institute of Computing Technology, CAS
 *               Author : Han Shukai (email : hanshukai@ict.ac.cn)
 * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * *  * * * * * * * * * * *
 *        Process scheduling related content, such as: scheduler, process blocking,
 *                 process wakeup, process creation, process kill, etc.
 * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * *  * * * * * * * * * * *
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * *  * * * * * * * * * * */

#ifndef INCLUDE_SCHEDULER_H_
#define INCLUDE_SCHEDULER_H_

#include <type.h>
#include <os/list.h>
#include <os/lock.h>
#include <os/smp.h>

#define NUM_MAX_TASK 16

#define REG_NUM 32
#define REG_RA 1
#define REG_SP 2
#define REG_TP 4
#define REG_A0 10
#define REG_A1 11
#define REG_A2 12
#define REG_A3 13
#define REG_A4 14
#define REG_A5 15
#define REG_A6 16
#define REG_A7 17

#define REG_SAVED_NUM 14
#define REG_SAVED_RA 0
#define REG_SAVED_SP 1

/* used to save register infomation */
typedef struct regs_context
{
    /* Saved main processor registers.*/
    reg_t regs[REG_NUM];

    /* Saved special registers. */
    reg_t sstatus;
    reg_t sepc;
    reg_t sbadaddr;
    reg_t scause;
} regs_context_t;

/* used to save register infomation in switch_to */
typedef struct switchto_context
{
    /* Callee saved registers.*/
    reg_t regs[REG_SAVED_NUM];
} switchto_context_t;

typedef enum {
    TASK_EXITED = 0,
    TASK_BLOCKED,
    TASK_RUNNING,
    TASK_READY,
} task_status_t;

/* Process Control Block */
typedef struct pcb
{
    /* register context */
    // NOTE: this order must be preserved, which is defined in regs.h!!
    reg_t kernel_sp;
    reg_t user_sp;
    ptr_t kernel_stack_base;
    ptr_t user_stack_base;

    /* previous, next pointer */
    list_node_t list_node;
    list_head_t wait_list;

    /* process id */
    pid_t pid;

    /* page directory (root pgtable) kva */
    uintptr_t pgdir;

    /* CPU hart id and mask */
    uint64_t cpu_id;
    uint64_t cpu_mask;

    /* BLOCK | READY | RUNNING */
    task_status_t status;

    /* cursor position */
    int cursor_x;
    int cursor_y;

    /* time(seconds) to wake up sleeping PCB */
    uint64_t wakeup_time;

    /* scheduling metrics (for dynamic fair scheduling) */
    /* workload reported by user (remaining distance to next milestone) */
    uint32_t workload;
    /* weight derived from workload, >= 1 */
    uint32_t weight;
    /* stride value = BIG_STRIDE / weight */
    uint32_t stride;
    /* pass value for stride scheduling (lower runs sooner) */
    uint64_t pass;

    /* barrier flags: has reached checkpoint/end in current round */
    uint32_t finished_round;

    /* task name */
    char name[32];

    /* locks */
    size_t lock_num;
    mutex_lock_t *mlocks[LOCK_NUM];

    /* working directory inode */
    uint32_t cwd_ino;

} pcb_t;

/* ready queue to run */
extern list_head_t ready_queue;

/* sleep queue to be blocked in */
extern list_head_t sleep_queue;

/* per-hart current running task PCB */
extern pcb_t *current_running_array[NR_CPUS];
#define current_running (current_running_array[get_current_cpu_id()])
extern pid_t process_id;

extern pcb_t pcb[NUM_MAX_TASK];
extern pcb_t pid0_pcb;
extern pcb_t s_pid0_pcb;
extern const ptr_t pid0_stack[NR_CPUS];

pcb_t *node_to_pcb(list_node_t *node);

extern void switch_to(pcb_t *prev, pcb_t *next);
void do_scheduler(void);
void do_sleep(uint32_t);
void do_set_sche_workload(uint32_t workload);

void do_block(list_node_t *, list_head_t *queue);
void do_unblock(list_node_t *);

/************************************************************/
/* TODO [P3-TASK1] exec exit kill waitpid ps*/
#ifdef S_CORE
extern pid_t do_exec(int id, int argc, uint64_t arg0, uint64_t arg1, uint64_t arg2);
#else
extern pid_t do_exec(char *name, int argc, char *argv[]);
#endif
extern void do_exit(void);
extern int do_kill(pid_t pid);
extern int do_waitpid(pid_t pid);
extern void do_process_show();
extern pid_t do_getpid();
/************************************************************/

#endif
