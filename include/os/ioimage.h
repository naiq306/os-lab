#ifndef __INCLUDE_IOIMAGE_H
#define __INCLUDE_IOIMAGE_H

#include <type.h>

void img_read_bytes(void *dst, uint32_t img_offset, uint32_t size);
void img_write_bytes(const void *src, uint32_t img_offset, uint32_t size);

#endif