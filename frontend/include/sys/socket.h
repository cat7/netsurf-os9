/* Socket types for Mac OS 9; networking itself uses Open Transport */
#ifndef NETSURF_OS9_SYS_SOCKET_H
#define NETSURF_OS9_SYS_SOCKET_H

#include <stdint.h>
#include <sys/types.h>

typedef uint32_t socklen_t;
typedef uint8_t sa_family_t;

#define AF_UNSPEC 0
#define AF_INET 2
#define AF_INET6 30

#define SOCK_STREAM 1
#define SOCK_DGRAM 2

int socket(int domain, int type, int protocol);

struct sockaddr {
	uint8_t sa_len;
	sa_family_t sa_family;
	char sa_data[14];
};

#endif
