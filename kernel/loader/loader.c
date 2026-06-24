#include <os/task.h>
#include <os/string.h>
#include <os/kernel.h>
#include <os/ioimage.h>
#include <type.h>
#include <os/mm.h>
#include <printk.h>
#include <assert.h>

#define NEWLINE "\n\r"


static uintptr_t max(uintptr_t a, uintptr_t b) {
    return a > b ? a : b;
}

static uintptr_t min(uintptr_t a, uintptr_t b) {
    return a < b ? a : b;
}

uintptr_t load_task_img(int taskid, uintptr_t pgdir)
{
    if (taskid < 0 || taskid >= TASK_MAXNUM) {
        printk("[loader] Error: invalid task id" NEWLINE);
        return 0;
    }
    task_info_t *ti = &tasks[taskid];
    if (ti->size == 0) {
        printk("[loader] Error: empty task slot" NEWLINE);
        return 0;
    }

    printl("[loader] Loading task ");
    printl(ti->name);
    printl(" ... ");

    // img_read_bytes((void *)entry, (uint32_t)offset, (uint32_t)size);

    uintptr_t seg_start = ti->vaddr;
    uintptr_t seg_end = seg_start + ti->memsz;
    uintptr_t file_end = seg_start + ti->size;
    
    uintptr_t page_base = ROUNDDOWN(seg_start, PAGE_SIZE);
    for (; page_base < seg_end; page_base += PAGE_SIZE) {
        uintptr_t page_kva = alloc_page_helper(page_base, pgdir);
        if (page_kva == 0) {
            printk("[loader] OOM while mapping 0x%lx\n", page_base);
            return 0;
        }

        uintptr_t content_start = max(page_base, seg_start);
        uintptr_t content_end = min(page_base + PAGE_SIZE, seg_end);
        size_t content_bytes = content_end - content_start;

        size_t page_offset = content_start - page_base;
        uint8_t *dst = (uint8_t *)(page_kva + page_offset);

        size_t img_offset = content_start - seg_start;

        size_t img_bytes = 0;
        if (content_start < file_end) {
            img_bytes = min(file_end, content_end) - content_start;
            img_read_bytes(dst, ti->offset + img_offset, (uint32_t)img_bytes);
        }

        if (content_bytes > img_bytes) {
            memset(dst + img_bytes, 0, content_bytes - img_bytes);
        }
    }

    printl("success" NEWLINE);
    return ti->entry_point;
}

uintptr_t load_task_img_name(const char *taskname, uintptr_t pgdir)
{
    if (!taskname) return 0;
    int taskid = -1;
    for (int i = 0; i < TASK_MAXNUM; ++i) {
        if (tasks[i].size == 0)
            continue;
        if (strcmp(tasks[i].name, taskname) == 0) {
            taskid = i;
            break;
        }
    }
    if (taskid < 0) {
        printk("[loader] Error: task not found by name" NEWLINE);
        return 0;
    }
    return load_task_img(taskid, pgdir);
}