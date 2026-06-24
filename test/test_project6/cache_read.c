#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <string.h>

#define KB 1024
#define MB (1024 * KB)
#define CHUNK 4096
#define FILE_SIZE (2 * MB)
#define DATA_FILE "/bench_read.bin"
#define VM_FILE "/proc/sys/vm"
static int write_text(const char *path, const char *text)
{
    int fd = sys_open((char *)path, O_RDWR);
    if (fd < 0) return fd;
    int len = (int)strlen(text);
    int ret = sys_write(fd, (char *)text, len);
    sys_close(fd);
    return ret == len ? 0 : -1;
}

static void set_io_delay_ms(int ms)
{
    char buf[128];
    // Remove delay, keep policy
    snprintf(buf, sizeof(buf), "page_cache_policy = write back\nwrite_back_freq = 30\nio_delay_ms = %d\n", ms);
    write_text(VM_FILE, buf);
}

static void drop_caches(void)
{
    // Toggle policy to writethrough to force sync, then drop
    char buf[128];
    // 1. Sync: Policy -> writethrough
    snprintf(buf, sizeof(buf), "page_cache_policy = write through\n");
    write_text(VM_FILE, buf);
    
    // 2. Drop: drop_caches = 1 (delay = 0)
    snprintf(buf, sizeof(buf), "drop_caches = 1\nio_delay_ms = 0\npage_cache_policy = write back\n");
    write_text(VM_FILE, buf);
}

static int fill_test_file(void)
{
    static char buf[CHUNK];
    for (int i = 0; i < CHUNK; ++i) buf[i] = (char)(i & 0xFF);

    sys_rm(DATA_FILE);
    int fd = sys_open(DATA_FILE, O_RDWR);
    if (fd < 0) {
        printf("[read-cache] open failed %d\n", fd);
        return fd;
    }

    int written = 0;
    while (written < FILE_SIZE) {
        int w = sys_write(fd, buf, CHUNK);
        if (w <= 0) { printf("[read-cache] write failed %d\n", w); sys_close(fd); return -1; }
        written += w;
    }
    sys_close(fd);
    return 0;
}

static uint64_t read_once(void)
{
    static char buf[CHUNK];
    int fd = sys_open(DATA_FILE, O_RDONLY);
    if (fd < 0) {
        printf("[read-cache] open(read) failed %d\n", fd);
        return 0;
    }

    uint64_t t0 = sys_get_tick();
    int r;
    int total = 0;
    do {
        r = sys_read(fd, buf, CHUNK);
        if (r > 0) total += r;
    } while (r > 0);
    uint64_t t1 = sys_get_tick();
    sys_close(fd);
    printf("[read-cache] read %d bytes in total", total);
    return t1 - t0;
}

int main(void)
{
    // ensure a clean filesystem
    sys_mkfs();
    
    // simulated delay
    set_io_delay_ms(0);

    printf("[read-cache] preparing %d KB file...\n", FILE_SIZE / KB);
    if (fill_test_file() < 0) {
        printf("[read-cache] prepare failed\n");
        return -1;
    }

    // Drop caches to ensure first pass is actually cold
    drop_caches();

    printf("[read-cache] first pass (expected cold):\n");
    uint64_t t1 = read_once();
    printf("    time = %lu ticks\n", t1);

    printf("[read-cache] second pass (cached):\n");
    uint64_t t2 = read_once();
    printf("    time = %lu ticks\n", t2);

    printf("[read-cache] test complete\n");
    return 0;
}
