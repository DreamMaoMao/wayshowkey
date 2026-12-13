/*
 * Portions of this file are based on wlroots; MIT licensed. Its purpose is
 * to run a child process as root for opening evdev devices.
 *
 * NOTICE: Most of this code runs as root.
 */
#ifdef __FreeBSD__
#define __BSD_VISIBLE 1
#endif

#include "devmgr.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

enum message_type {
	MESSAGE_OPEN,
	MESSAGE_END,
};

struct message {
	enum message_type type;
	char path[PATH_MAX];
};

static ssize_t receive_message(int socket_fd, int *received_fd, void *buffer,
							   size_t buffer_size) {
	char control[CMSG_SPACE(sizeof(*received_fd))] = {0};
	struct iovec iovec = {.iov_base = buffer, .iov_len = buffer_size};
	struct msghdr message = {0};

	if (buffer) {
		message.msg_iov = &iovec;
		message.msg_iovlen = 1;
	}
	if (received_fd) {
		message.msg_control = control;
		message.msg_controllen = sizeof(control);
	}

	ssize_t result;
	do {
		result = recvmsg(socket_fd, &message, MSG_CMSG_CLOEXEC);
	} while (result < 0 && errno == EINTR);

	if (received_fd) {
		struct cmsghdr *header = CMSG_FIRSTHDR(&message);
		if (header)
			memcpy(received_fd, CMSG_DATA(header), sizeof(*received_fd));
		else
			*received_fd = -1;
	}
	return result;
}

static void send_message(int socket_fd, int fd, void *buffer,
						 size_t buffer_size) {
	char control[CMSG_SPACE(sizeof(fd))] = {0};
	struct iovec iovec = {.iov_base = buffer, .iov_len = buffer_size};
	struct msghdr message = {0};

	if (buffer) {
		message.msg_iov = &iovec;
		message.msg_iovlen = 1;
	}
	if (fd >= 0) {
		message.msg_control = control;
		message.msg_controllen = sizeof(control);
		struct cmsghdr *header = CMSG_FIRSTHDR(&message);
		*header = (struct cmsghdr){
			.cmsg_level = SOL_SOCKET,
			.cmsg_type = SCM_RIGHTS,
			.cmsg_len = CMSG_LEN(sizeof(fd)),
		};
		memcpy(CMSG_DATA(header), &fd, sizeof(fd));
	}

	ssize_t result;
	do {
		result = sendmsg(socket_fd, &message, 0);
	} while (result < 0 && errno == EINTR);
}

static void run_manager(int socket_fd, const char *devpath) {
	struct message message;
	int received_fd = -1;
	bool running = true;

	while (running && receive_message(socket_fd, &received_fd, &message,
									  sizeof(message)) > 0) {
		switch (message.type) {
		case MESSAGE_OPEN: {
			errno = 0;
			if (strstr(message.path, devpath) != message.path)
				exit(1);
			int fd = open(message.path,
						  O_RDONLY | O_CLOEXEC | O_NOCTTY | O_NONBLOCK);
			int result = errno;
			send_message(socket_fd, result ? -1 : fd, &result, sizeof(result));
			if (fd >= 0)
				close(fd);
			break;
		}
		case MESSAGE_END:
			running = false;
			send_message(socket_fd, -1, NULL, 0);
			break;
		}
	}
	exit(0);
}

int devmgr_start(int *fd, pid_t *pid, const char *devpath) {
	if (geteuid() != 0) {
		fprintf(stderr, "wayshowkey needs to be setuid to read input events\n");
		return 1;
	}

	int sockets[2];
	if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sockets) < 0) {
		fprintf(stderr, "devmgr: socketpair: %s\n", strerror(errno));
		return -1;
	}

	pid_t child = fork();
	if (child < 0) {
		fprintf(stderr, "devmgr: fork: %s\n", strerror(errno));
		close(sockets[0]);
		close(sockets[1]);
		return 1;
	} else if (child == 0) {
		close(sockets[0]);
		run_manager(sockets[1], devpath);
	}

	close(sockets[1]);
	*fd = sockets[0];
	*pid = child;

	if (setgid(getgid()) != 0) {
		fprintf(stderr, "devmgr: setgid: %s\n", strerror(errno));
		return 1;
	}
	if (setuid(getuid()) != 0) {
		fprintf(stderr, "devmgr: setuid: %s\n", strerror(errno));
		return 1;
	}
	if (setuid(0) != -1) {
		fprintf(stderr, "devmgr: failed to drop root\n");
		return 1;
	}
	return 0;
}

int devmgr_open(int socket_fd, const char *path) {
	struct message message = {.type = MESSAGE_OPEN};
	snprintf(message.path, sizeof(message.path), "%s", path);

	send_message(socket_fd, -1, &message, sizeof(message));

	int fd;
	int error;
	int result;
	int retry = 0;
	do {
		result = receive_message(socket_fd, &fd, &error, sizeof(error));
	} while (result == 0 && retry++ < 3);
	return error ? -error : fd;
}

void devmgr_finish(int socket_fd, pid_t pid) {
	struct message message = {.type = MESSAGE_END};
	send_message(socket_fd, -1, &message, sizeof(message));
	receive_message(socket_fd, NULL, NULL, 0);
	waitpid(pid, NULL, 0);
	close(socket_fd);
}
