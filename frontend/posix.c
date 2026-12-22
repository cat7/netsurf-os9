/*
 * Copyright 2026 cat7
 *
 * This file is part of NetSurf, http://www.netsurf-browser.org/
 *
 * NetSurf is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; version 2 of the License.
 *
 * NetSurf is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

/** \file
 * POSIX calls missing from Retro68's C library: opendir/readdir/closedir
 * and mkdir on the File Manager (HFS paths), and socket().
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/socket.h>
#include <sys/stat.h>

#include "os9/os9.h"

struct os9_dir {
	short vref;
	long dirid;
	short index;
	struct dirent ent;
};

DIR *opendir(const char *path)
{
	struct os9_dir *d;
	CInfoPBRec pb;
	FSSpec spec;
	Str255 name;
	size_t n = strlen(path);

	if (n > 255) {
		errno = ENAMETOOLONG;
		return NULL;
	}
	name[0] = (unsigned char)n;
	memcpy(name + 1, path, n);
	if (FSMakeFSSpec(0, 0, name, &spec) != noErr) {
		errno = ENOENT;
		return NULL;
	}

	memset(&pb, 0, sizeof(pb));
	pb.dirInfo.ioNamePtr = spec.name;
	pb.dirInfo.ioVRefNum = spec.vRefNum;
	pb.dirInfo.ioDrDirID = spec.parID;
	if (PBGetCatInfoSync(&pb) != noErr) {
		errno = ENOENT;
		return NULL;
	}
	if ((pb.dirInfo.ioFlAttrib & ioDirMask) == 0) {
		errno = ENOTDIR;
		return NULL;
	}

	d = calloc(1, sizeof(*d));
	if (d == NULL) {
		errno = ENOMEM;
		return NULL;
	}
	d->vref = spec.vRefNum;
	d->dirid = pb.dirInfo.ioDrDirID;
	d->index = 1;
	return d;
}

struct dirent *readdir(DIR *d)
{
	CInfoPBRec pb;
	Str255 name;

	memset(&pb, 0, sizeof(pb));
	name[0] = 0;
	pb.hFileInfo.ioNamePtr = name;
	pb.hFileInfo.ioVRefNum = d->vref;
	pb.hFileInfo.ioDirID = d->dirid;
	pb.hFileInfo.ioFDirIndex = d->index;
	if (PBGetCatInfoSync(&pb) != noErr)
		return NULL;
	d->index++;

	memcpy(d->ent.d_name, name + 1, name[0]);
	d->ent.d_name[name[0]] = '\0';
	d->ent.d_ino = pb.hFileInfo.ioDirID;
	d->ent.d_type = (pb.hFileInfo.ioFlAttrib & ioDirMask) ? DT_DIR : DT_REG;
	return &d->ent;
}

void rewinddir(DIR *d)
{
	d->index = 1;
}

int closedir(DIR *d)
{
	free(d);
	return 0;
}

/* No BSD sockets; networking uses Open Transport */
int socket(int domain, int type, int protocol)
{
	(void)domain;
	(void)type;
	(void)protocol;
	errno = EAFNOSUPPORT;
	return -1;
}

int mkdir(const char *path, mode_t mode)
{
	FSSpec spec;
	Str255 name;
	long dirid;
	size_t n = strlen(path);
	OSErr err;

	(void)mode;
	if (n > 255) {
		errno = ENAMETOOLONG;
		return -1;
	}
	name[0] = (unsigned char)n;
	memcpy(name + 1, path, n);
	err = FSMakeFSSpec(0, 0, name, &spec);
	if (err == noErr) {
		errno = EEXIST;
		return -1;
	}
	if (err != fnfErr || FSpDirCreate(&spec, smSystemScript, &dirid) != noErr) {
		errno = ENOENT;
		return -1;
	}
	return 0;
}
