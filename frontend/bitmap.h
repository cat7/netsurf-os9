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

#ifndef NETSURF_OS9_BITMAP_H
#define NETSURF_OS9_BITMAP_H

struct bitmap {
	int width, height;
	size_t rowstride;
	bool opaque;
	unsigned char *pixels;	/* A8R8G8B8, not premultiplied */
	GWorldPtr world;	/* wraps pixels */
	GWorldPtr mask;		/* 8-bit grey alpha mask, or NULL */
};

#endif
