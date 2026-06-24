#include <os/ioremap.h>
#include <os/mm.h>
#include <pgtable.h>
#include <type.h>

// maybe you can map it to IO_ADDR_START ?
static uintptr_t io_base = IO_ADDR_START;

static void map_va_pa(uintptr_t va, uintptr_t pa) {
    va &= VA_MASK;
    uintptr_t vpn2 = (va >> (NORMAL_PAGE_SHIFT + 2 * PPN_BITS)) & (NUM_PTE_ENTRY - 1);
    uintptr_t vpn1 = (va >> (NORMAL_PAGE_SHIFT + PPN_BITS)) & (NUM_PTE_ENTRY - 1);
    uintptr_t vpn0 = (va >> NORMAL_PAGE_SHIFT) & (NUM_PTE_ENTRY - 1);

    PTE *l0 = (PTE *)pa2kva(PGDIR_PA);
    if (get_attribute(l0[vpn2], _PAGE_PRESENT) == 0) {
        ptr_t page = allocPage(1);
        clear_pgdir(page);
        set_pfn(&l0[vpn2], kva2pa(page) >> NORMAL_PAGE_SHIFT);
        set_attribute(&l0[vpn2], _PAGE_PRESENT);
    }

    PTE *l1 = (PTE *)pa2kva(get_pa(l0[vpn2]));
    if (get_attribute(l1[vpn1], _PAGE_PRESENT) == 0) {
        ptr_t page = allocPage(1);
        clear_pgdir(page);
        set_pfn(&l1[vpn1], kva2pa(page) >> NORMAL_PAGE_SHIFT);
        set_attribute(&l1[vpn1], _PAGE_PRESENT);
    }

    PTE *l2 = (PTE *)pa2kva(get_pa(l1[vpn1]));
    set_pfn(&l2[vpn0], pa >> NORMAL_PAGE_SHIFT);
    set_attribute(&l2[vpn0], _PAGE_PRESENT | _PAGE_READ | _PAGE_WRITE
                                    | _PAGE_ACCESSED | _PAGE_DIRTY);
}

void *ioremap(unsigned long phys_addr, unsigned long size)
{
    // TODO: [p5-task1] map one specific physical region to virtual address
    if (size == 0)
        return NULL;
    uintptr_t pa_start = ROUNDDOWN(phys_addr, PAGE_SIZE);
    uintptr_t offset = phys_addr - pa_start;
    uintptr_t bytes = ROUND(size + offset, PAGE_SIZE);

    uintptr_t va_start = io_base;
    io_base += bytes;

    for (uintptr_t i = 0; i < bytes; i += PAGE_SIZE) {
        map_va_pa(va_start + i, pa_start + i);
        local_flush_tlb_page(va_start + i);
    }

    return (void *)(va_start + offset);
}

void iounmap(void *io_addr)
{
    // TODO: [p5-task1] a very naive iounmap() is OK
    // maybe no one would call this function?
    (void)io_addr;
}
