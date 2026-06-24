#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define CHUNK 4096
#define FILE_SIZE_MB 128
#define FILE_SIZE_BYTES ((FILE_SIZE_MB * 1024 * 1024))
#define LAST_OFFSET (FILE_SIZE_BYTES - CHUNK)

static char wbuf[CHUNK];
static char rbuf[CHUNK];

static int check_pattern(const char *buf, char v, int len)
{
    for (int i = 0; i < len; i++) {
        if (buf[i] != v) return 0;
    }
    return 1;
}

static int check_zero(const char *buf, int len)
{
    for (int i = 0; i < len; i++) {
        if (buf[i] != 0) return 0;
    }
    return 1;
}

int main(void)
{
    int fd = sys_open("big128.bin", O_RDWR);
    if (fd < 0) {
        printf("open big128.bin failed\n");
        return -1;
    }

    memset(wbuf, 'A', CHUNK);
    if (sys_write(fd, wbuf, CHUNK) != CHUNK) {
        printf("write first block failed\n");
        sys_close(fd);
        return -1;
    }

    // jump to the last block (creates a hole)
    if (sys_lseek(fd, LAST_OFFSET, SEEK_SET) < 0) {
        printf("lseek to tail failed\n");
        sys_close(fd);
        return -1;
    }

    memset(wbuf, 'Z', CHUNK);
    if (sys_write(fd, wbuf, CHUNK) != CHUNK) {
        printf("write tail block failed\n");
        sys_close(fd);
        return -1;
    }

    // verify head
    if (sys_lseek(fd, 0, SEEK_SET) < 0) {
        printf("rewind failed\n");
        sys_close(fd);
        return -1;
    }
    if (sys_read(fd, rbuf, CHUNK) != CHUNK || !check_pattern(rbuf, 'A', CHUNK)) {
        printf("head block mismatch\n");
        sys_close(fd);
        return -1;
    }

    // verify hole is zeroed
    if (sys_lseek(fd, FILE_SIZE_BYTES / 2, SEEK_SET) < 0) {
        printf("lseek to middle failed\n");
        sys_close(fd);
        return -1;
    }
    if (sys_read(fd, rbuf, CHUNK) != CHUNK || !check_zero(rbuf, CHUNK)) {
        printf("middle hole not zero\n");
        sys_close(fd);
        return -1;
    }

    // verify tail
    if (sys_lseek(fd, LAST_OFFSET, SEEK_SET) < 0) {
        printf("lseek to tail verify failed\n");
        sys_close(fd);
        return -1;
    }
    if (sys_read(fd, rbuf, CHUNK) != CHUNK || !check_pattern(rbuf, 'Z', CHUNK)) {
        printf("tail block mismatch\n");
        sys_close(fd);
        return -1;
    }

    printf("sparse_big success: wrote head/tail around %d MB file with holes\n", FILE_SIZE_MB);
    sys_close(fd);
    return 0;
}
