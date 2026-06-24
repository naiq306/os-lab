#ifndef __INCLUDE_LOADER_H__
#define __INCLUDE_LOADER_H__

#include <type.h>

uintptr_t load_task_img(int taskid, uintptr_t pgdir);
uintptr_t load_task_img_name(const char *taskname, uintptr_t pgdir);

#endif