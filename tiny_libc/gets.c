#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

char *gets(char *buf, size_t n) {
    if (!buf || n == 0)
        return buf;

    size_t i = 0;
    while (i + 1 < n) {
        int ch = sys_getchar();
        if (ch < 0)
            continue;
        if (ch == '\r')
            ch = '\n';
        if (ch == '\b' || ch == 127) {
            if (i > 0)
                i--;
            continue;
        }
        if (ch == '\n')
            break;
        buf[i++] = (char)ch;
    }
    buf[i] = '\0';
    return buf;
}