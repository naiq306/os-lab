#include <os/lock.h>
#include <os/sched.h>
#include <os/list.h>
#include <atomic.h>
#include <os/string.h>
#include <os/sched.h>
#include <printk.h>

mutex_lock_t mlocks[LOCK_NUM];
barrier_t barriers[BARRIER_NUM];
condition_t conditions[CONDITION_NUM];
mailbox_t mboxs[MBOX_NUM];

spin_lock_t kernel_big_lock;

void init_locks(void)
{
    /* TODO: [p2-task2] initialize mlocks */
    for (int i = 0; i < LOCK_NUM; i++) {
        mlocks[i] = (mutex_lock_t){
            .block_queue = {&mlocks[i].block_queue, &mlocks[i].block_queue},
            .lock.status = UNLOCKED,
            .key = -1,
        };
    }
}

void spin_lock_init(spin_lock_t *lock)
{
    /* TODO: [p2-task2] initialize spin lock */
    lock->status = UNLOCKED;
}

int spin_lock_try_acquire(spin_lock_t *lock)
{
    /* TODO: [p2-task2] try to acquire spin lock */
    return atomic_swap(LOCKED, (ptr_t)&lock->status) == UNLOCKED;
}

void spin_lock_acquire(spin_lock_t *lock)
{
    /* TODO: [p2-task2] acquire spin lock */
    while (!spin_lock_try_acquire(lock)) {
        ;
    }
}

void spin_lock_release(spin_lock_t *lock)
{
    /* TODO: [p2-task2] release spin lock */
    lock->status = UNLOCKED;
}

int do_mutex_lock_init(int key)
{
    /* TODO: [p2-task2] initialize mutex lock */
    for (int i = 0; i < LOCK_NUM; i++) {
        if (mlocks[i].key == key)
            return i;
    }
    for (int i = 0; i < LOCK_NUM; i++) {
        if (mlocks[i].key == -1) {
            mlocks[i].key = key;
            mlocks[i].lock.status = UNLOCKED;
            mlocks[i].block_queue.next = &mlocks[i].block_queue;
            mlocks[i].block_queue.prev = &mlocks[i].block_queue;
            return i;
        }
    }
    return -1;
}

void do_mutex_lock_acquire(int mlock_idx)
{
    /* TODO: [p2-task2] acquire mutex lock */
    mutex_lock_t *mlock = &mlocks[mlock_idx];
    while (mlock->lock.status == LOCKED) {
        do_block(&current_running->list_node, &mlock->block_queue);
        do_scheduler();
    }
    mlock->lock.status = LOCKED;
    current_running->mlocks[current_running->lock_num++] = mlock;
}

static void do_mutex_lock_release_core(int mlock_idx)
{
    /* TODO: [p2-task2] release mutex lock */
    mutex_lock_t *mlock = &mlocks[mlock_idx];
    if (!list_is_empty(&mlock->block_queue)) {
        do_unblock(mlock->block_queue.next);
    }
    mlock->lock.status = UNLOCKED;
    size_t lock_num = current_running->lock_num;
    for (int i = 0; i < lock_num; i++) {
        if (current_running->mlocks[i] == mlock) {
            size_t last = lock_num - 1;
            current_running->mlocks[i] = current_running->mlocks[last];
            current_running->mlocks[last] = NULL;
            current_running->lock_num = last;
            break;
        }
    }
}

void do_mutex_lock_release(int mlock_idx)
{
    /* TODO: [p2-task2] release mutex lock */
    do_mutex_lock_release_core(mlock_idx);
    do_scheduler();
}

void do_mutex_release_by_pcb(pcb_t *p)
{
    if (!p) return;

    /* Release locks currently held by p */
    for (int i = 0; i < p->lock_num; i++) {
        mutex_lock_t *mlock = p->mlocks[i];
        if (!mlock) continue;
        if (!list_is_empty(&mlock->block_queue)) {
            do_unblock(mlock->block_queue.next);
        }
        mlock->lock.status = UNLOCKED;
    }
    for (int i = 0; i < p->lock_num; i++) {
        p->mlocks[i] = NULL;
    }
    p->lock_num = 0;

    for (int i = 0; i < LOCK_NUM; i++) {
        list_head_t *q = &mlocks[i].block_queue;
        for (list_node_t *node = q->next; node != q; ) {
            list_node_t *next = node->next;
            if (node == &p->list_node) {
                list_del_node(node);
                break;
            }
            node = next;
        }
    }
}


void init_barriers(void)
{
    for (int i = 0; i < BARRIER_NUM; i++) {
        barriers[i] = (barrier_t){
            .key = -1,
            .goal = 0,
            .count = 0,
            .wait_queue = {
                &barriers[i].wait_queue,
                &barriers[i].wait_queue
            }
        };
    }
}

int do_barrier_init(int key, int goal)
{
    for (int i = 0; i < BARRIER_NUM; i++) {
        if (barriers[i].key == key)
            return i;
    }
    for (int i = 0; i < BARRIER_NUM; i++) {
        if (barriers[i].key == -1) {
            barriers[i].key = key;
            barriers[i].goal = goal;
            barriers[i].count = 0;
            return i;
        }
    }
    return -1;
}

void do_barrier_wait(int bar_idx)
{
    barrier_t *bar = &barriers[bar_idx];
    bar->count++;
    if (bar->count < bar->goal) {
        do_block(&current_running->list_node, &bar->wait_queue);
        do_scheduler();
    } else {
        while (!list_is_empty(&bar->wait_queue))
            do_unblock(bar->wait_queue.next);
        bar->count = 0;
    }
}

void do_barrier_destroy(int bar_idx)
{
    barrier_t *bar = &barriers[bar_idx];
    while (!list_is_empty(&bar->wait_queue))
        do_unblock(bar->wait_queue.next);
    bar->key = -1;
    bar->goal = 0;
    bar->count = 0;
}

void init_conditions(void)
{
    for (int i = 0; i < CONDITION_NUM; i++) {
        conditions[i] = (condition_t){
            .key = -1,
            .wait_queue = {
                &conditions[i].wait_queue,
                &conditions[i].wait_queue
            }
        };
    }
}

void init_mbox()
{
    for (int i = 0; i < MBOX_NUM; i++) {
        mboxs[i].in_use = 0;
        mboxs[i].refcnt = 0;
        mboxs[i].head = 0;
        mboxs[i].tail = 0;
        mboxs[i].size = 0;
        mboxs[i].mutex_idx = do_mutex_lock_init(1000 + i);
        mboxs[i].cond_not_empty = do_condition_init(2000 + i);
        mboxs[i].cond_not_full = do_condition_init(3000 + i);
    }
}

static int mbox_find_by_name(const char *name)
{
    for (int i = 0; i < MBOX_NUM; i++) {
        if (mboxs[i].in_use && !strcmp(mboxs[i].name, name))
            return i;
    }
    return -1;
}

int do_mbox_open(char *name)
{
    int idx = mbox_find_by_name(name);
    if (idx >= 0) {
        mboxs[idx].refcnt++;
        return idx;
    }
    for (int i = 0; i < MBOX_NUM; i++) {
        if (!mboxs[i].in_use) {
            memset(mboxs[i].name, 0, sizeof(mboxs[i].name));
            strncpy(mboxs[i].name, name, sizeof(mboxs[i].name)-1);
            mboxs[i].in_use = 1;
            mboxs[i].refcnt = 1;
            mboxs[i].head = mboxs[i].tail = mboxs[i].size = 0;
            return i;
        }
    }
    return -1;
}

void do_mbox_close(int mbox_idx)
{
    if (mbox_idx < 0 || mbox_idx >= MBOX_NUM) return;
    mailbox_t *m = &mboxs[mbox_idx];
    if (!m->in_use) return;
    if (m->refcnt > 0) m->refcnt--;
    if (m->refcnt == 0) {
        m->in_use = 0;
        m->name[0] = '\0';
        m->head = m->tail = m->size = 0;
    }
}

static int mbox_space_left(mailbox_t *m)
{
    return MAX_MBOX_LENGTH - m->size;
}

int do_mbox_send(int mbox_idx, void *msg, int msg_length)
{
    if (mbox_idx < 0 || mbox_idx >= MBOX_NUM || msg_length < 0) return -1;
    mailbox_t *m = &mboxs[mbox_idx];
    if (!m->in_use) return -1;
    int mutex = m->mutex_idx;
    int cond_ne = m->cond_not_empty;
    int cond_nf = m->cond_not_full;
    int blocked = 0;

    do_mutex_lock_acquire(mutex);
    if (msg_length > MAX_MBOX_LENGTH) {
        do_mutex_lock_release(mutex);
        return -1;
    }
    while (mbox_space_left(m) < msg_length) {
        do_condition_wait(cond_nf, mutex);
        blocked++;
    }
    for (int i = 0; i < msg_length; i++) {
        m->buf[m->tail] = ((char *)msg)[i];
        m->tail = (m->tail + 1) % MAX_MBOX_LENGTH;
        m->size++;
    }
    do_condition_broadcast(cond_ne);
    do_mutex_lock_release(mutex);
    return blocked;
}

int do_mbox_recv(int mbox_idx, void *msg, int msg_length)
{
    if (mbox_idx < 0 || mbox_idx >= MBOX_NUM || msg_length < 0) return -1;
    mailbox_t *m = &mboxs[mbox_idx];
    if (!m->in_use) return -1;
    int mutex = m->mutex_idx;
    int cond_nf = m->cond_not_full;
    int cond_ne = m->cond_not_empty;
    int blocked = 0;

    do_mutex_lock_acquire(mutex);
    while (m->size < msg_length) {
        do_condition_wait(cond_ne, mutex);
        blocked++;
    }
    int cap = MAX_MBOX_LENGTH;
    for (int i = 0; i < msg_length; i++) {
        ((char *)msg)[i] = m->buf[m->head];
        m->head = (m->head + 1) % cap;
        m->size--;
    }
    do_condition_broadcast(cond_nf);
    do_mutex_lock_release(mutex);
    return blocked;
}

int do_condition_init(int key)
{
    for (int i = 0; i < CONDITION_NUM; i++) {
        if (conditions[i].key == key)
            return i;
    }
    for (int i = 0; i < CONDITION_NUM; i++) {
        if (conditions[i].key == -1) {
            conditions[i].key = key;
            return i;
        }
    }
    return -1;
}

void do_condition_wait(int cond_idx, int mutex_idx)
{
    condition_t *cond = &conditions[cond_idx];
    /* release the mutex before waiting */
    do_mutex_lock_release_core(mutex_idx);
    do_block(&current_running->list_node, &cond->wait_queue);
    do_scheduler();
    /* re-acquire after being signaled */
    do_mutex_lock_acquire(mutex_idx);
}

void do_condition_signal(int cond_idx)
{
    condition_t *cond = &conditions[cond_idx];
    if (!list_is_empty(&cond->wait_queue))
        do_unblock(cond->wait_queue.next);
}

void do_condition_broadcast(int cond_idx)
{
    condition_t *cond = &conditions[cond_idx];
    while (!list_is_empty(&cond->wait_queue))
        do_unblock(cond->wait_queue.next);
}

void do_condition_destroy(int cond_idx)
{
    condition_t *cond = &conditions[cond_idx];
    while (!list_is_empty(&cond->wait_queue))
        do_unblock(cond->wait_queue.next);
    cond->key = -1;
}