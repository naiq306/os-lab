#ifndef __VM_H__
#define __VM_H__

#include <stdint.h>

typedef struct {
    uint64_t page_faults;
    uint64_t swap_in;
    uint64_t swap_out;
} vm_stats_t;

#endif
