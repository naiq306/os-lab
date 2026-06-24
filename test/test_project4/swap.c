#include <stdint.h>
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <vm.h>

#define PAGE_SIZE       4096
#define USER_STACK_ADDR 0xf00010000
#define BASE_ADDR       USER_STACK_ADDR + PAGE_SIZE
#define PAGE_NUM        (20 + 4)

volatile uint32_t touch_page(int page_idx) {
    volatile uint32_t* addr = (void*)(BASE_ADDR + page_idx * PAGE_SIZE);
    *addr = 1;
    return *addr;
}

int test_sequence[] = {1, 2, 3, 4, 1, 2, 5, 1, 2, 3, 4, 5};

int main(int argc, char** argv) {
    int page_num = PAGE_NUM;
    if (argc > 1) {
        page_num = atoi(argv[1]);
    }
    // sys_set_max_memory(PAGE_SIZE * 64);
    sys_set_max_memory(PAGE_SIZE * page_num);
    printf("set max memory to %ld B.\n", PAGE_SIZE * page_num);
    vm_stats_t stats_prev = sys_get_vm_stats();
    for (int i = 0; i < 4; i++) {
        touch_page(i + 10);
    }

    printf("warmup...                 \n");
    int n_warmup = 1, n_test = 3;
    int total = sizeof(test_sequence) / sizeof(test_sequence[0]);
    uint64_t sum_ticks = 0;
    uint64_t total_faults = 0;
    uint64_t total_swap_in = 0;
    uint64_t total_swap_out = 0;
    stats_prev = sys_get_vm_stats();
    for (int i = 0; i < n_warmup; i++) {
        for (int j = 0; j < total; j++) {
            touch_page(test_sequence[j]);
        }
    }
    stats_prev = sys_get_vm_stats();

    printf("test...    format: [page] ticks (pf, in, out).\n");
    for (int t = 0; t < n_test; t++) {
        printf("round %d\n", t);
        for (int i = 0; i < total; i++) {
            printf("[%d] ", test_sequence[i]);
            uint64_t ticks = sys_get_tick();
            touch_page(test_sequence[i]);
            ticks = sys_get_tick() - ticks;
            sum_ticks += ticks;
            vm_stats_t stats_cur = sys_get_vm_stats();
            uint64_t delta_fault = stats_cur.page_faults - stats_prev.page_faults;
            uint64_t delta_in = stats_cur.swap_in - stats_prev.swap_in;
            uint64_t delta_out = stats_cur.swap_out - stats_prev.swap_out;
            total_faults += delta_fault;
            total_swap_in += delta_in;
            total_swap_out += delta_out;

            printf("%ld (%lu, %lu, %lu).  ", ticks, delta_fault, delta_in, delta_out);
            stats_prev = stats_cur;
            if ((i + 1) % 3 == 0) printf("\n");
        }
    }

    printf("page faults: %lu\n", total_faults);
    printf("swap in/out: %lu/%lu\n", total_swap_in, total_swap_out);
    printf("cputime: %lu ticks\n", sum_ticks);
    return 0;
}