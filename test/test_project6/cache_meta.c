#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <string.h>

#define MAX_FILES 700
#define NAME_BUF 64
#define DIR_PATH "/bench_meta"
#define VM_FILE "/proc/sys/vm"

static void make_name(int idx, char *out)
{
    sprintf(out, DIR_PATH "/f%04d", idx);
}

static int prepare_dir(void)
{
    if (sys_mkdir(DIR_PATH) < 0) {
        printf("[meta-cache] mkdir %s failed\n", DIR_PATH);
        return -1;
    }

    static char name[NAME_BUF];
    for (int i = 0; i < MAX_FILES; ++i) {
        make_name(i, name);
        int fd = sys_open(name, O_RDWR);
        if (fd < 0) {
            printf("[meta-cache] open %s failed %d at %d\n", name, fd, i);
            return -1;
        }
        sys_close(fd);
        if ((i + 1) % 100 == 0) {
            printf("[meta-cache] created %d files...\n", i + 1);
        }
    }
    return 0;
}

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
    snprintf(buf, sizeof(buf), "page_cache_policy = write back\nwrite_back_freq = 30\nio_delay_ms = %d\n", ms);
    write_text(VM_FILE, buf);
}

static uint64_t time_ls_path(const char *path)
{
    uint64_t t0 = sys_get_tick();
    sys_ls((char *)path, LS_OPT_LONG);
    uint64_t t1 = sys_get_tick();
    return t1 - t0;
}

int main(void)
{
    // ensure a clean filesystem
    sys_mkfs();
    
    // simulated delay
    set_io_delay_ms(0);
    
    printf("[meta-cache] creating %d empty files under %s...\n", MAX_FILES, DIR_PATH);
    if (prepare_dir() < 0) {
        printf("[meta-cache] prepare dir failed\n");
        return -1;
    }

    // Directory ls timings
    uint64_t t_dir1 = time_ls_path(DIR_PATH);
    uint64_t t_dir2 = time_ls_path(DIR_PATH);
    sys_clear();
    printf("[meta-cache] ls -l dir first=%lu ticks, second=%lu ticks\n", t_dir1, t_dir2);

    // Random file attribute lookup timings
    static char name[NAME_BUF];
    make_name(456, name);
    uint64_t t_file1 = time_ls_path(name);
    uint64_t t_file2 = time_ls_path(name);
    printf("[meta-cache] ls -l single file first=%lu ticks, second=%lu ticks (%s)\n", t_file1, t_file2, name);

    printf("[meta-cache] test complete");
    return 0;
}
