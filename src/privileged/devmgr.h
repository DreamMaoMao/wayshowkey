#ifndef WAYSHOWKEY_DEVMGR_H
#define WAYSHOWKEY_DEVMGR_H

#include <sys/types.h>

int devmgr_start(int *fd, pid_t *pid, const char *devpath);
int devmgr_open(int socket_fd, const char *path);
void devmgr_finish(int socket_fd, pid_t pid);

#endif
