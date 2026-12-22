/* Directory reading for Mac OS 9 (File Manager), replacing newlib's */
#ifndef NETSURF_OS9_DIRENT_H
#define NETSURF_OS9_DIRENT_H

#include <sys/types.h>

struct dirent {
	long d_ino;
	unsigned char d_type;
	char d_name[256];
};

#define DT_UNKNOWN 0
#define DT_DIR 4
#define DT_REG 8

typedef struct os9_dir DIR;

DIR *opendir(const char *path);
struct dirent *readdir(DIR *dir);
void rewinddir(DIR *dir);
int closedir(DIR *dir);

#endif
