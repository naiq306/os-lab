#ifndef __INCLUDE_TASK_H__
#define __INCLUDE_TASK_H__

#include <type.h>

#define TASK_MEM_BASE    0x52000000
#define TASK_MAXNUM      16
#define TASK_SIZE        0x10000


#define SECTOR_SIZE 512
#define NBYTES2SEC(nbytes) (((nbytes) / SECTOR_SIZE) + ((nbytes) % SECTOR_SIZE != 0))

/* TODO: [p1-task4] implement your own task_info_t! */
typedef struct {
    char name[32];          // task name (null-terminated)
    uint32_t size;          // size of task image in file
    uint32_t offset;        // byte offset in image where this task starts
    uint64_t entry_point;   // entry point (ELF e_entry)
    uint16_t id;            // task id
    uint64_t vaddr;         // virtual address
    uint64_t memsz;         // memory size
} task_info_t;

extern task_info_t tasks[TASK_MAXNUM];

#endif