#include <type.h>
#include <os/kernel.h>
#include <os/string.h>
#include <pgtable.h>

#define SECTOR_SIZE 512

static void sd_read_chunks(uintptr_t kva, uint32_t sectors, uint32_t lba)
{
    while (sectors) {
        uint32_t chunk = sectors > 64 ? 64 : sectors;
        bios_sd_read((unsigned long)kva2pa(kva), chunk, lba);
        kva += (uintptr_t)chunk * SECTOR_SIZE;
        lba += chunk;
        sectors -= chunk;
    }
}

static void sd_write_chunks(uintptr_t kva, uint32_t sectors, uint32_t lba)
{
    while (sectors) {
        uint32_t chunk = sectors > 64 ? 64 : sectors;
        bios_sd_write((unsigned long)kva2pa(kva), chunk, lba);
        kva += (uintptr_t)chunk * SECTOR_SIZE;
        lba += chunk;
        sectors -= chunk;
    }
}

void img_read_bytes(void *dst, uint32_t img_offset, uint32_t size)
{
    if (size == 0) return;
    uint8_t *pdst = (uint8_t *)dst;
    uint8_t tmp[SECTOR_SIZE];
    uint32_t cur = img_offset;
    uint32_t first = cur / SECTOR_SIZE;
    uint32_t intra = cur % SECTOR_SIZE;
    if (intra) {
        bios_sd_read((unsigned long)kva2pa((uintptr_t)tmp), 1, first);
        uint32_t take = SECTOR_SIZE - intra; if (take > size) take = size;
        memcpy(pdst, tmp + intra, take);
        pdst += take; size -= take; cur += take; first++;
    }
    uint32_t full = size / SECTOR_SIZE;
    if (full) {
        sd_read_chunks((uintptr_t)pdst, full, first);
        uint32_t moved = full * SECTOR_SIZE;
        pdst += moved; size -= moved; cur += moved; first += full;
    }
    if (size) {
        bios_sd_read((unsigned long)kva2pa((uintptr_t)tmp), 1, first);
        memcpy(pdst, tmp, size);
    }
}

void img_write_bytes(const void *src, uint32_t img_offset, uint32_t size)
{
    if (size == 0) return;
    const uint8_t *psrc = (const uint8_t *)src;
    uint8_t tmp[SECTOR_SIZE];
    uint32_t cur = img_offset;
    uint32_t first = cur / SECTOR_SIZE;
    uint32_t intra = cur % SECTOR_SIZE;
    if (intra) {
        bios_sd_read((unsigned long)kva2pa((uintptr_t)tmp), 1, first);
        uint32_t take = SECTOR_SIZE - intra; if (take > size) take = size;
        memcpy(tmp + intra, psrc, take);
        bios_sd_write((unsigned long)kva2pa((uintptr_t)tmp), 1, first);
        psrc += take; size -= take; cur += take; first++;
    }
    uint32_t full = size / SECTOR_SIZE;
    if (full) {
        sd_write_chunks((uintptr_t)psrc, full, first);
        uint32_t moved = full * SECTOR_SIZE;
        psrc += moved; size -= moved; cur += moved; first += full;
    }
    if (size) {
        bios_sd_read((unsigned long)kva2pa((uintptr_t)tmp), 1, first);
        memcpy(tmp, psrc, size);
        bios_sd_write((unsigned long)kva2pa((uintptr_t)tmp), 1, first);
    }
}
