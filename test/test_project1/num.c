#include <kernel.h>
#include <string.h>

int main(void)
{
    char *io = (char *)SHARED_IO_BASE;
    int val = 7;
    itoa(val, io);
    bios_putstr("[num] output: ");
    bios_putstr(io);
    bios_putstr(NEWLINE);
    return 0;
}
