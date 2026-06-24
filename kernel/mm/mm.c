#include <os/mm.h>
#include <os/string.h>
#include <os/irq.h>
#include <os/kernel.h>
#include <printk.h>
#include <csr.h>
#include <assert.h>

typedef struct free_page_node {
    struct free_page_node *next;
} free_page_node_t;

// NOTE: A/C-core
static ptr_t kernMemCurr = FREEMEM_KERNEL;
static free_page_node_t *free_page_list = NULL;

static const uintptr_t phys_mem_limit_max = FREEMEM_KERNEL + ((uintptr_t)MEM_SIZE << 20);
static uintptr_t phys_mem_limit = FREEMEM_KERNEL + ((uintptr_t)MEM_SIZE << 20);
static vm_stats_t vm_stats = {0};

typedef struct swap_queue_node {
    struct swap_queue_node *prev;
    struct swap_queue_node *next;
    PTE *pte;
    uintptr_t kva;
    uintptr_t va;
    uintptr_t pgdir;
} swap_queue_node_t;

static swap_queue_node_t swap_nodes[SWAP_MAX_PAGES];
static swap_queue_node_t *swap_free_nodes = NULL;
static swap_queue_node_t *swap_queue_head = NULL;
static swap_queue_node_t *swap_queue_tail = NULL;
static uint8_t swap_slot_bitmap[SWAP_MAX_PAGES];
static bool swap_initialized = false;
static bool swap_in_progress = false;
static PTE *current_swap_in_pte = NULL;

static void swap_lazy_init(void)
{
    if (swap_initialized) {
        return;
    }

    for (size_t i = 0; i < SWAP_MAX_PAGES; ++i) {
        swap_nodes[i].prev = NULL;
        swap_nodes[i].next = swap_free_nodes;
        swap_free_nodes = &swap_nodes[i];
        swap_slot_bitmap[i] = 0;
    }

    swap_queue_head = NULL;
    swap_queue_tail = NULL;
    swap_initialized = true;
}

static swap_queue_node_t *swap_node_alloc(void)
{
    swap_lazy_init();
    if (swap_free_nodes == NULL) {
        return NULL;
    }

    swap_queue_node_t *node = swap_free_nodes;
    swap_free_nodes = node->next;
    node->prev = NULL;
    node->next = NULL;
    return node;
}

static void swap_node_free(swap_queue_node_t *node)
{
    if (node == NULL) {
        return;
    }
    node->prev = NULL;
    node->next = swap_free_nodes;
    swap_free_nodes = node;
}

static void swap_queue_push(swap_queue_node_t *node)
{
    if (node == NULL) {
        return;
    }

    node->prev = swap_queue_tail;
    node->next = NULL;

    if (swap_queue_tail != NULL) {
        swap_queue_tail->next = node;
    } else {
        swap_queue_head = node;
    }
    swap_queue_tail = node;
}

static void swap_queue_remove(swap_queue_node_t *node)
{
    if (node == NULL) {
        return;
    }

    if (node->prev != NULL) {
        node->prev->next = node->next;
    } else {
        swap_queue_head = node->next;
    }

    if (node->next != NULL) {
        node->next->prev = node->prev;
    } else {
        swap_queue_tail = node->prev;
    }

    node->prev = NULL;
    node->next = NULL;
}

static swap_queue_node_t *swap_find_node(PTE *pte)
{
    for (swap_queue_node_t *node = swap_queue_head; node != NULL; node = node->next) {
        if (node->pte == pte) {
            return node;
        }
    }
    return NULL;
}

static void swap_detach_node(PTE *pte)
{
    swap_queue_node_t *node = swap_find_node(pte);
    if (node != NULL) {
        swap_queue_remove(node);
        swap_node_free(node);
    }
}

static int swap_slot_alloc(void)
{
    swap_lazy_init();
    for (size_t i = 0; i < SWAP_MAX_PAGES; ++i) {
        if (swap_slot_bitmap[i] == 0) {
            swap_slot_bitmap[i] = 1;
            return (int)i;
        }
    }
    return -1;
}

static void swap_slot_free(uint32_t idx)
{
    if (idx >= SWAP_MAX_PAGES) {
        return;
    }
    swap_slot_bitmap[idx] = 0;
}

static inline uint32_t swap_index_to_sector(uint32_t idx)
{
    return SWAP_START_SEC + idx * SWAP_SECTORS_PER_PAGE;
}

static void swap_enqueue_page(uintptr_t pgdir, uintptr_t va, PTE *pte, uintptr_t kva)
{
    swap_queue_node_t *node = swap_node_alloc();
    if (node == NULL) {
        printk("[swap] queue exhausted, cannot track va=0x%lx\n", va);
        return;
    }

    node->pgdir = pgdir;
    node->va = va;
    node->pte = pte;
    node->kva = kva;
    swap_queue_push(node);
}

static bool swap_out(void);
static bool swap_in(uintptr_t pgdir, uintptr_t va, PTE *pte);
static void swap_release_slot(PTE entry);
static void swap_remove_nodes_by_pgdir(uintptr_t pgdir);

ptr_t allocPage(int numPage)
{
    if (numPage <= 0) {
        return 0;
    }

    if (numPage == 1) {
        while (1) {
            if (free_page_list != NULL) {
                free_page_node_t **prev = &free_page_list;
                while (*prev != NULL) {
                    ptr_t candidate = (ptr_t)(*prev);
                    if (candidate + PAGE_SIZE <= phys_mem_limit) {
                        free_page_node_t *node = *prev;
                        *prev = node->next;
                        return (ptr_t)node;
                    }
                    prev = &(*prev)->next;
                }
            }

            ptr_t ret = ROUND(kernMemCurr, PAGE_SIZE);
            if (ret + PAGE_SIZE <= phys_mem_limit) {
                kernMemCurr = ret + PAGE_SIZE;
                return ret;
            }

            if (!swap_out()) {
                return 0;
            }
        }
    }

    ptr_t ret = ROUND(kernMemCurr, PAGE_SIZE);
    ptr_t next = ret + (ptr_t)numPage * PAGE_SIZE;
    if (next > phys_mem_limit) {
        return 0;
    }
    kernMemCurr = next;
    return ret;
}

// NOTE: Only need for S-core to alloc 2MB large page
#ifdef S_CORE
static ptr_t largePageMemCurr = LARGE_PAGE_FREEMEM;
ptr_t allocLargePage(int numPage)
{
    // align LARGE_PAGE_SIZE
    ptr_t ret = ROUND(largePageMemCurr, LARGE_PAGE_SIZE);
    largePageMemCurr = ret + numPage * LARGE_PAGE_SIZE;
    return ret;    
}
#endif

void freePage(ptr_t baseAddr)
{
    if (baseAddr == 0) {
        return;
    }

    free_page_node_t *node = (free_page_node_t *)baseAddr;
    node->next = free_page_list;
    free_page_list = node;
}

void *kmalloc(size_t size)
{
    if (size == 0) {
        return NULL;
    }

    size_t pages = (size + PAGE_SIZE - 1) / PAGE_SIZE;
    return (void *)allocPage((int)pages);
}

void set_max_memory(size_t bytes)
{
    if (bytes == 0) {
        phys_mem_limit = phys_mem_limit_max;
        return;
    }

    size_t aligned = ROUND(bytes, PAGE_SIZE);
    uintptr_t candidate = FREEMEM_KERNEL + aligned;
    if (candidate > phys_mem_limit_max) {
        candidate = phys_mem_limit_max;
    }
    
    // if (candidate < kernMemCurr) {
    //     printk("[mm] set_max_memory: requested 0x%lx but in-use reaches 0x%lx; clamped.\n",
    //            candidate, kernMemCurr);
    //     candidate = kernMemCurr;
    // }
    uintptr_t minimum = FREEMEM_KERNEL + PAGE_SIZE;
    if (candidate < minimum) {
        candidate = minimum;
    }
    phys_mem_limit = candidate;
}

uintptr_t get_max_memory(void)
{
    if (phys_mem_limit <= FREEMEM_KERNEL) {
        return 0;
    }
    return phys_mem_limit - FREEMEM_KERNEL;
}

static bool swap_out(void)
{
    swap_lazy_init();

    swap_queue_node_t *victim = swap_queue_head;
    while (victim != NULL) {
        PTE *pte = victim->pte;
        if (pte == NULL || get_attribute(*pte, _PAGE_PRESENT) == 0) {
            swap_queue_node_t *stale = victim;
            victim = victim->next;
            swap_queue_remove(stale);
            swap_node_free(stale);
            continue;
        }
        if (swap_in_progress && pte == current_swap_in_pte) {
            victim = victim->next;
            continue;
        }
        break;
    }

    if (victim == NULL) {
        return false;
    }

    int slot = swap_slot_alloc();
    if (slot < 0) {
        printk("[swap] no free swap slot for va=0x%lx\n", victim->va);
        return false;
    }

    uintptr_t pa = kva2pa(victim->kva);
    uint32_t sector = swap_index_to_sector((uint32_t)slot);
    if (bios_sd_write((unsigned long)pa, SWAP_SECTORS_PER_PAGE, sector) != 0) {
        printk("[swap] write failed for va=0x%lx slot=%d\n", victim->va, slot);
        swap_slot_free((uint32_t)slot);
        return false;
    }

    pte_encode_swap(victim->pte, (uint32_t)slot);
    local_flush_tlb_all();

    uintptr_t freed_kva = victim->kva;
    swap_queue_remove(victim);
    swap_node_free(victim);

    freePage(freed_kva);
    vm_stats.swap_out++;
    return true;
}

static bool swap_in(uintptr_t pgdir, uintptr_t va, PTE *pte)
{
    if (!pte_is_swapped(*pte)) {
        return true;
    }

    uint32_t index = pte_decode_swap(*pte);
    
    swap_in_progress = true;
    current_swap_in_pte = pte;
    
    ptr_t page_kva = allocPage(1);
    
    swap_in_progress = false;
    current_swap_in_pte = NULL;
    
    if (page_kva == 0) {
        printk("[swap] alloc page failed while swapping in va=0x%lx\n", va);
        return false;
    }

    uintptr_t pa = kva2pa(page_kva);
    uint32_t sector = swap_index_to_sector(index);
    if (bios_sd_read((unsigned long)pa, SWAP_SECTORS_PER_PAGE, sector) != 0) {
        printk("[swap] read failed for va=0x%lx slot=%u\n", va, index);
        freePage(page_kva);
        return false;
    }

    swap_slot_free(index);

    set_pfn(pte, pa >> NORMAL_PAGE_SHIFT);
    *pte &= ~_PAGE_SWAP;
    set_attribute(pte, _PAGE_PRESENT);
    local_flush_tlb_all();

    swap_enqueue_page(pgdir, va, pte, page_kva);
    vm_stats.swap_in++;
    return true;
}

static void swap_release_slot(PTE entry)
{
    if (!pte_is_swapped(entry)) {
        return;
    }
    uint32_t index = pte_decode_swap(entry);
    swap_slot_free(index);
}

static void swap_remove_nodes_by_pgdir(uintptr_t pgdir)
{
    swap_lazy_init();
    swap_queue_node_t *node = swap_queue_head;
    while (node != NULL) {
        swap_queue_node_t *next = node->next;
        if (node->pgdir == pgdir) {
            swap_queue_remove(node);
            swap_node_free(node);
        }
        node = next;
    }
}


/* this is used for mapping kernel virtual address into user page table */
void share_pgtable(uintptr_t dest_pgdir, uintptr_t src_pgdir)
{
    clear_pgdir(dest_pgdir);

    PTE *dst = (PTE *)dest_pgdir;
    PTE *src = (PTE *)src_pgdir;

    size_t kernel_begin = NUM_PTE_ENTRY / 2;
    for (size_t i = kernel_begin; i < NUM_PTE_ENTRY; ++i) {
        dst[i] = src[i];
    }
}

/* allocate physical page for `va`, mapping it into `pgdir`,
   return the kernel virtual address for the page
   */
uintptr_t alloc_page_helper(uintptr_t va, uintptr_t pgdir)
{
    uintptr_t vpn2 = (va >> (NORMAL_PAGE_SHIFT + 2 * PPN_BITS)) & (NUM_PTE_ENTRY - 1);
    uintptr_t vpn1 = (va >> (NORMAL_PAGE_SHIFT + PPN_BITS)) & (NUM_PTE_ENTRY - 1);
    uintptr_t vpn0 = (va >> NORMAL_PAGE_SHIFT) & (NUM_PTE_ENTRY - 1);

    PTE *pgdir_kva = (PTE *)pgdir;

    if (get_attribute(pgdir_kva[vpn2], _PAGE_PRESENT) == 0) {
        uintptr_t new_pmd = allocPage(1);
        if (new_pmd == 0) {
            return 0;
        }
        clear_pgdir(new_pmd);
        pgdir_kva[vpn2] = 0;
        set_pfn(&pgdir_kva[vpn2], kva2pa(new_pmd) >> NORMAL_PAGE_SHIFT);
        set_attribute(&pgdir_kva[vpn2], _PAGE_PRESENT);
    }

    PTE *pmd = (PTE *)pa2kva(get_pa(pgdir_kva[vpn2]));

    if (get_attribute(pmd[vpn1], _PAGE_PRESENT) == 0) {
        uintptr_t new_pt = allocPage(1);
        if (new_pt == 0) {
            return 0;
        }
        clear_pgdir(new_pt);
        pmd[vpn1] = 0;
        set_pfn(&pmd[vpn1], kva2pa(new_pt) >> NORMAL_PAGE_SHIFT);
        set_attribute(&pmd[vpn1], _PAGE_PRESENT);
    }

    PTE *pte_page = (PTE *)pa2kva(get_pa(pmd[vpn1]));

    if (get_attribute(pte_page[vpn0], _PAGE_PRESENT) != 0) {
        return pa2kva(get_pa(pte_page[vpn0]));
    }
    
    if (pte_is_swapped(pte_page[vpn0])) {
        return 0;  // 返回 0 表示需要 swap_in，不是真正的 OOM
    }

    uintptr_t page_kva = allocPage(1);
    if (page_kva == 0) {
        return 0;
    }
    uintptr_t page_pa = kva2pa(page_kva);

    memset((void *)page_kva, 0, PAGE_SIZE);

    pte_page[vpn0] = 0;
    set_pfn(&pte_page[vpn0], page_pa >> NORMAL_PAGE_SHIFT);
    set_attribute(&pte_page[vpn0], _PAGE_PRESENT | _PAGE_READ | _PAGE_WRITE |
                                   _PAGE_EXEC | _PAGE_USER | _PAGE_ACCESSED |
                                   _PAGE_DIRTY);

    if ((va & KERNEL_VA_TAG) != KERNEL_VA_TAG) {
        swap_enqueue_page(pgdir, va, &pte_page[vpn0], page_kva);
    }

    return page_kva;
}

static inline bool check_va(uintptr_t va)
{
    // check if va is within user addr space
    if ((va & KERNEL_VA_TAG) == KERNEL_VA_TAG)
        return false;
    
    // check if va matches Sv39 addr format (bits 39-63 == bit 38)
    uint64_t sign = (va >> 38) & 1ull;
    uint64_t upper = va >> 39;
    if (upper != (sign ? ((1ull << 25) - 1) : 0ull))
        return false;

    // check if va is within addr space that can be allocated
    // if (va >= USER_STACK_ADDR)
    //     return false;

    return true;
}

static PTE *walk_leaf_pte(uintptr_t pgdir, uintptr_t va)
{
    uintptr_t vpn2 = (va >> (NORMAL_PAGE_SHIFT + 2 * PPN_BITS)) & (NUM_PTE_ENTRY - 1);
    uintptr_t vpn1 = (va >> (NORMAL_PAGE_SHIFT + PPN_BITS)) & (NUM_PTE_ENTRY - 1);
    uintptr_t vpn0 = (va >> NORMAL_PAGE_SHIFT) & (NUM_PTE_ENTRY - 1);

    PTE *l0 = (PTE *)pgdir;
    if (get_attribute(l0[vpn2], _PAGE_PRESENT) == 0) {
        return NULL;
    }

    PTE *l1 = (PTE *)pa2kva(get_pa(l0[vpn2]));
    if (get_attribute(l1[vpn1], _PAGE_PRESENT) == 0) {
        return NULL;
    }

    PTE *l2 = (PTE *)pa2kva(get_pa(l1[vpn1]));
    return &l2[vpn0];
}

void handle_page_fault(regs_context_t *regs, uintptr_t badva, uintptr_t scause)
{
    // printl("handle page fault\n");
    pcb_t *current = current_running;
    if (!current || current->pgdir == 0 ||
        current->pgdir == (uintptr_t)(PGDIR_PA | KERNEL_VA_TAG)) {
        handle_other(regs, badva, scause);
        return;
    }

    if ((regs->sstatus & SR_SPP) != 0) {
        handle_other(regs, badva, scause);
        return;
    }

    if (!check_va(badva)) {
        printk("pagefault: badva=0x%lx scause=%lu\n", badva, scause);
        printk("Terminating (pid=%d)\n", current_running ? current_running->pid : -1);
        do_exit();
        return;
    }

    vm_stats.page_faults++;
    uintptr_t va = ROUNDDOWN(badva, PAGE_SIZE);

    PTE *pte = walk_leaf_pte(current->pgdir, va);
    
    // 页表项不存在（页表还没建立）
    if (pte == NULL) {
        uintptr_t kva = alloc_page_helper(va, current->pgdir);
        if (kva == 0) {
            // 重新获取 pte 检查
            pte = walk_leaf_pte(current->pgdir, va);
            if (pte != NULL && pte_is_swapped(*pte)) {
                if (!swap_in(current->pgdir, va, pte)) {
                    handle_other(regs, badva, scause);
                    return;
                }
            } else {
                handle_other(regs, badva, scause);
                return;
            }
        }
        pte = walk_leaf_pte(current->pgdir, va);
        if (pte == NULL) {
            handle_other(regs, badva, scause);
            return;
        }
    }

    // 页表项存在但页面不在内存中
    if (get_attribute(*pte, _PAGE_PRESENT) == 0) {
        if (pte_is_swapped(*pte)) {
            // 页面被换出到 swap 空间，需要换入
            if (!swap_in(current->pgdir, va, pte)) {
                handle_other(regs, badva, scause);
                return;
            }
        } else {
            // PTE 存在但既没有 PRESENT 也没有 SWAP 标记
            // 这是一个新的页面请求，分配物理页
            uintptr_t kva = alloc_page_helper(va, current->pgdir);
            if (kva == 0) {
                handle_other(regs, badva, scause);
                return;
            }
        }
    }

    if (get_attribute(*pte, _PAGE_PRESENT) == 0) {
        handle_other(regs, badva, scause);
        return;
    }

    uint64_t pte_val = *pte;
    pte_val &= ~_PAGE_FLAGS_MASK;

    uint64_t perms = _PAGE_PRESENT | _PAGE_USER | _PAGE_ACCESSED | _PAGE_DIRTY;

    switch (scause) {
    case EXCC_INST_PAGE_FAULT:
        perms |= _PAGE_READ | _PAGE_EXEC;
        break;
    case EXCC_LOAD_PAGE_FAULT:
        perms |= _PAGE_READ | _PAGE_WRITE;
        break;
    case EXCC_STORE_PAGE_FAULT:
        perms |= _PAGE_READ | _PAGE_WRITE;
        break;
    default:
        handle_other(regs, badva, scause);
        return;
    }

    pte_val |= perms;
    *pte = pte_val;

    local_flush_tlb_page(va);
}

void mm_swap_detach_pte(PTE *pte)
{
    swap_detach_node(pte);
}

void mm_swap_release_slot(PTE entry)
{
    swap_release_slot(entry);
}

void mm_swap_remove_pgdir(uintptr_t pgdir)
{
    swap_remove_nodes_by_pgdir(pgdir);
}


uint64_t get_vm_stat(int field)
{
    printl("vm_stat: pf=%lu, in=%lu, out=%lu\n",
        vm_stats.page_faults, vm_stats.swap_in, vm_stats.swap_out);
    switch (field) {
    case 0:
        return vm_stats.page_faults;
    case 1:
        return vm_stats.swap_in;
    case 2:
        return vm_stats.swap_out;
    default:
        return (uint64_t)-1;
    }
}

uintptr_t shm_page_get(int key)
{
    // TODO [P4-task4] shm_page_get:
    return 0;
}

void shm_page_dt(uintptr_t addr)
{
    // TODO [P4-task4] shm_page_dt:
    (void)addr;
}
