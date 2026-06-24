#include <kernel.h>
#include <string.h>

int main(void)
{
    char *io = (char *)SHARED_IO_BASE;
    int val = atoi(io);
    val += 10;
    itoa(val, io);
    bios_putstr("[add10] output: ");
    bios_putstr(io);
    bios_putstr(NEWLINE);
    return 0;
}
