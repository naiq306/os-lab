#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

#define BUF_SIZE (512 * 1024)

static uint8_t recv_buf[BUF_SIZE];

int main(int argc, char *argv[])
{
    int print_y = 1;
    sys_move_cursor(0, print_y);
    printf("[RECV3] waiting for stream...\n");

    int nbytes = 0;
    int ret = sys_net_recv_stream(recv_buf, &nbytes);

    sys_move_cursor(0, print_y + 1);
    printf("[RECV3] ret=%d bytes=%d\n", ret, nbytes);

    // Dump first few bytes for sanity
    int dump = nbytes < 64 ? nbytes : 64;
    for (int i = 0; i < dump; ++i) {
        if (i % 16 == 0) {
            printf("\n%04x: ", i);
        }
        printf("%02x ", recv_buf[i]);
    }
    printf("\n");

    return 0;
}
