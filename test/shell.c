/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * *  * * * * * * * * * * *
 *            Copyright (C) 2018 Institute of Computing Technology, CAS
 *               Author : Han Shukai (email : hanshukai@ict.ac.cn)
 * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * *  * * * * * * * * * * *
 *                  The shell acts as a task running in user mode.
 *       The main function is to make system calls through the user's output.
 * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * *  * * * * * * * * * * *
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy of this
 * software and associated documentation files (the "Software"), to deal in the Software
 * without restriction, including without limitation the rights to use, copy, modify,
 * merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit
 * persons to whom the Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * *  * * * * * * * * * * */

#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <string.h>
#include <ctype.h>
#include <stdlib.h>

#define SHELL_BEGIN 30
#define COMMAND_MAXLEN 100

static char *cmd_argv[16];
static int cmd_argc = 0;

static void init_shell() {
    sys_move_cursor(0, SHELL_BEGIN);
    printf("------------------- COMMAND -------------------\n");
}

static int run() {
    int ret = 0;
    if (cmd_argc == 0) return 0;

    // for (int i = 0; i < cmd_argc; i++) {
    //     printf("%s\n", cmd_argv[i]);
    // }

    if (strcmp(cmd_argv[0], "exec") == 0) {
        int wait = 1;
        if (cmd_argc > 1 && strcmp(cmd_argv[cmd_argc - 1], "&") == 0) {
            wait = 0;
            cmd_argc--;
            cmd_argv[cmd_argc] = NULL;
        }
        if (cmd_argc > 1) {
            pid_t pid = sys_exec(cmd_argv[1], cmd_argc - 1, &cmd_argv[1]);
            if (pid == -1) {
                return -1;
            }
            printf("Executing %s (pid = %d)\n", cmd_argv[1], pid);
            if (wait) {
                printf("Waiting ...\n");
                ret = sys_waitpid(pid);
            }
        } else {
            printf("exec: missing operand <name>\n");
        }
    } else if (strcmp(cmd_argv[0], "kill") == 0) {
        if (cmd_argc > 1) {
            int pid = atoi(cmd_argv[1]);
            ret = sys_kill(pid);
            printf("Killed process(pid = %d)\n", pid);
        } else {
            printf("kill: missing operand <pid>\n");
        }
    } else if (strcmp(cmd_argv[0], "ps") == 0) {
        sys_ps();
    } else if (strcmp(cmd_argv[0], "clear") == 0) {
        sys_clear();
        init_shell();
    } else if (strcmp(cmd_argv[0], "mkfs") == 0) {
        ret = sys_mkfs();
    } else if (strcmp(cmd_argv[0], "statfs") == 0) {
        ret = sys_statfs();
    } else if (strcmp(cmd_argv[0], "cd") == 0) {
        if (cmd_argc > 1) {
            ret = sys_cd(cmd_argv[1]);
        } else {
            printf("cd: missing operand <dir>\n");
        }
    } else if (strcmp(cmd_argv[0], "mkdir") == 0) {
        if (cmd_argc > 1) {
            ret = sys_mkdir(cmd_argv[1]);
        } else {
            printf("mkdir: missing operand <dir>\n");
        }
    } else if (strcmp(cmd_argv[0], "rmdir") == 0) {
        if (cmd_argc > 1) {
            ret = sys_rmdir(cmd_argv[1]);
        } else {
            printf("rmdir: missing operand <dir>\n");
        }
    } else if (strcmp(cmd_argv[0], "ls") == 0) {
        int option = 0;
        char *path = NULL;
        for (int i = 1; i < cmd_argc; ++i) {
            if (cmd_argv[i][0] == '-') {
                for (char *p = cmd_argv[i] + 1; *p; ++p) {
                    if (*p == 'l') option |= LS_OPT_LONG;
                    else if (*p == 'a') option |= LS_OPT_ALL;
                }
            } else {
                path = cmd_argv[i];
            }
        }
        ret = sys_ls(path, option);
    } else if (strcmp(cmd_argv[0], "touch") == 0) {
        if (cmd_argc > 1) {
            int fd = sys_open(cmd_argv[1], O_RDWR);
            if (fd >= 0) sys_close(fd);
            else ret = fd;
        } else {
            printf("touch: missing operand <file>\n");
        }
    } else if (strcmp(cmd_argv[0], "cat") == 0) {
        if (cmd_argc > 1) {
            int fd = sys_open(cmd_argv[1], O_RDONLY);
            if (fd < 0) {
                ret = fd;
            } else {
                char buf[128];
                int n;
                while ((n = sys_read(fd, buf, sizeof(buf))) > 0) {
                    for (int i = 0; i < n; ++i) putchar(buf[i]);
                }
                sys_close(fd);
            }
        } else {
            printf("cat: missing operand <file>\n");
        }
    } else if (strcmp(cmd_argv[0], "rm") == 0) {
        if (cmd_argc > 1) {
            ret = sys_rm(cmd_argv[1]);
        } else {
            printf("rm: missing operand <file>\n");
        }
    } else if (strcmp(cmd_argv[0], "ln") == 0) {
        if (cmd_argc > 2) {
            ret = sys_ln(cmd_argv[1], cmd_argv[2]);
        } else {
            printf("ln: missing operand <src> <dst>\n");
        }
    } else if (strcmp(cmd_argv[0], "pwd") == 0) {
        ret = sys_pwd();
    } else {
        printf("%s: unknown command\n", cmd_argv[0]);
    }
    if (ret < 0) {
        printf("%s: failed (err=%d)\n", cmd_argv[0], ret);
    }
    return ret;
}

static void parse(char *command) {
    char *p = command;
    cmd_argc = 0;

    // Strip trailing newline
    int len = strlen(command);
    while (len > 0 && isspace(command[len-1])) {
        command[--len] = '\0';
    }

    while (*p) {
        while (*p && isspace(*p)) p++;
        if (*p == '\0') break;
        cmd_argv[cmd_argc++] = p;
        while (*p && !isspace(*p)) p++;
        if (*p) {
            *p = '\0';
            p++;
        }
    }
    cmd_argv[cmd_argc] = NULL;
}

int main(void)
{
    init_shell();

    static char command[COMMAND_MAXLEN];

    while (1)
    {
        printf("> root@UCAS_OS: ");
        // TODO [P3-task1]: call syscall to read UART port
        gets(command, COMMAND_MAXLEN);
        
        // TODO [P3-task1]: parse input
        // note: backspace maybe 8('\b') or 127(delete)
        // printf("%s\n", command);
        parse(command);

        // TODO [P3-task1]: ps, exec, kill, clear    
        run();

        /************************************************************/
        // TODO [P6-task1]: mkfs, statfs, cd, mkdir, rmdir, ls

        // TODO [P6-task2]: touch, cat, ln, ls -l, rm
        /************************************************************/
    }

    return 0;
}
