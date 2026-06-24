#ifndef __OS_MAILBOX_H__
#define __OS_MAILBOX_H__

#include <os/lock.h>
#include <os/list.h>
#include <type.h>

#define MBOX_MAXNUM 16

extern mailbox_t mailboxes[MBOX_MAXNUM];

int  do_mbox_open(char *name);
void do_mbox_close(int mbox_idx);
int  do_mbox_send(int mbox_idx, void *msg, int msg_length);
int  do_mbox_recv(int mbox_idx, void *msg, int msg_length);

#endif
