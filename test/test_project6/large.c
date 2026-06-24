#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define CHUNK_SIZE 4096
#define BLOCKS     6  // 6*4KB = 24KB, covering all direct blocks

static char wbuf[CHUNK_SIZE];
static char rbuf[CHUNK_SIZE];

int main(void)
{
    int fd = sys_open("big.bin", O_RDWR);
    if (fd < 0) {
        printf("open big.bin failed\n");
        return -1;
    }

    // write BLOCKS full chunks with varying pattern per block
    for (int b = 0; b < BLOCKS; b++) {
        for (int i = 0; i < CHUNK_SIZE; i++) {
            wbuf[i] = (char)(b + i);
        }
        int wr = sys_write(fd, wbuf, CHUNK_SIZE);
        if (wr != CHUNK_SIZE) {
            printf("write block %d failed, wrote %d\n", b, wr);
            sys_close(fd);
            return -1;
        }
    }

    // rewind and verify content
    sys_lseek(fd, 0, SEEK_SET);
    for (int b = 0; b < BLOCKS; b++) {
        int rd = sys_read(fd, rbuf, CHUNK_SIZE);
        if (rd != CHUNK_SIZE) {
            printf("read block %d failed, read %d\n", b, rd);
            sys_close(fd);
            return -1;
        }
        for (int i = 0; i < CHUNK_SIZE; i++) {
            char expected = (char)(b + i);
            if (rbuf[i] != expected) {
                printf("mismatch at block %d offset %d: got %d expected %d\n",
                       b, i, (int)rbuf[i], (int)expected);
                sys_close(fd);
                return -1;
            }
        }
    }

    printf("large_rw success: %d bytes verified\n", BLOCKS * CHUNK_SIZE);
    sys_close(fd);
    return 0;
}
