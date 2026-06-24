#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <string.h>

#define KB 1024
#define MB (1024 * KB)
#define CHUNK 4096
#define FILE_SIZE (2 * MB)
#define TARGET_FILE "/bench_write.bin"
#define VM_FILE "/proc/sys/vm"

static int write_text(const char *path, const char *text)
{
    int fd = sys_open((char *)path, O_RDWR);
    if (fd < 0) {
        printf("[write-policy] open %s failed %d\n", path, fd);
        return fd;
    }
    int len = (int)strlen(text);
    int ret = sys_write(fd, (char *)text, len);
    sys_close(fd);
    return ret == len ? 0 : -1;
}

static int set_policy(const char *policy)
{
    if (strcmp(policy, "writeback") == 0)
        return write_text(VM_FILE, "page_cache_policy = write back\nwrite_back_freq = 30\nio_delay_ms = 3\n");
    else
        return write_text(VM_FILE, "page_cache_policy = write through\nwrite_back_freq = 30\nio_delay_ms = 3\n");
}

static uint64_t do_write_file(void)
{
    static char buf[CHUNK];
    for (int i = 0; i < CHUNK; ++i) buf[i] = (char)(i & 0xFF);

    sys_rm(TARGET_FILE);
    int fd = sys_open(TARGET_FILE, O_RDWR);
    if (fd < 0) {
        printf("[write-policy] open %s failed %d\n", TARGET_FILE, fd);
        return 0;
    }

    uint64_t t0 = (uint64_t)sys_get_tick();
    int written = 0;
    while (written < FILE_SIZE) {
        int w = sys_write(fd, buf, CHUNK);
        if (w <= 0) {
            printf("[write-policy] write failed %d\n", fd);
            sys_close(fd);
            return 0;
        }
        written += w;
    }
    uint64_t t1 = (uint64_t)sys_get_tick();
    sys_close(fd);
    printf("[write-policy] wrote %d bytes (ticks=%lu)\n", written, (unsigned long)(t1 - t0));
    return t1 - t0;
}

static void benchmark_policy(const char *name)
{
    if (set_policy(name) < 0) {
        printf("[write-policy] set policy failed\n");
        return;
    }
    printf("[write-policy] switching to %s\n", name);
    uint64_t t = do_write_file();
    printf("[write-policy] %s write %d KB took %lu ticks\n", name, FILE_SIZE / KB, t);
}

int main(void)
{
    sys_mkfs();
    printf("[write-policy] benchmarking writeback vs writethrough\n");
    benchmark_policy("writeback");
    benchmark_policy("writethrough");
    printf("[write-policy] test complete");
    return 0;
}
