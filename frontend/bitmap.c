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
 * Bitmaps: 32-bit A8R8G8B8 buffers wrapped in a GWorld for CopyBits.
 * A bitmap with transparency also gets an 8-bit grey mask for
 * CopyDeepMask (black = source, white = destination).
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "utils/errors.h"
#include "netsurf/bitmap.h"

#include "os9/os9.h"
#include "os9/bitmap.h"

static void *bitmap_create(int width, int height, enum gui_bitmap_flags flags)
{
	struct bitmap *b;
	Rect r;

	b = calloc(1, sizeof(*b));
	if (b == NULL)
		return NULL;
	b->width = width;
	b->height = height;
	b->rowstride = (size_t)width * 4;
	b->opaque = (flags & BITMAP_OPAQUE) != 0;
	b->pixels = (flags & BITMAP_CLEAR) ?
		calloc(1, b->rowstride * height) :
		malloc(b->rowstride * height);
	if (b->pixels == NULL) {
		free(b);
		return NULL;
	}
	SetRect(&r, 0, 0, width, height);
	if (NewGWorldFromPtr(&b->world, k32ARGBPixelFormat, &r, NULL, NULL,
			0, (Ptr)b->pixels, (long)b->rowstride) != noErr) {
		free(b->pixels);
		free(b);
		return NULL;
	}
	return b;
}

static void bitmap_destroy(void *vb)
{
	struct bitmap *b = vb;

	if (b == NULL)
		return;
	if (b->mask != NULL)
		DisposeGWorld(b->mask);
	DisposeGWorld(b->world);
	free(b->pixels);
	free(b);
}

static void bitmap_set_opaque(void *vb, bool opaque)
{
	((struct bitmap *)vb)->opaque = opaque;
}

static bool bitmap_get_opaque(void *vb)
{
	return ((struct bitmap *)vb)->opaque;
}

static unsigned char *bitmap_get_buffer(void *vb)
{
	return ((struct bitmap *)vb)->pixels;
}

static size_t bitmap_get_rowstride(void *vb)
{
	return ((struct bitmap *)vb)->rowstride;
}

static int bitmap_get_width(void *vb)
{
	return ((struct bitmap *)vb)->width;
}

static int bitmap_get_height(void *vb)
{
	return ((struct bitmap *)vb)->height;
}

/* Rebuild the alpha mask after the pixels changed. */
static void bitmap_modified(void *vb)
{
	struct bitmap *b = vb;
	PixMapHandle pm;
	unsigned char *mrow, *src;
	long mstride;
	int x, y;
	bool any = false;

	if (b->opaque) {
		if (b->mask != NULL) {
			DisposeGWorld(b->mask);
			b->mask = NULL;
		}
		return;
	}

	for (y = 0; y < b->height && !any; y++) {
		src = b->pixels + y * b->rowstride;
		for (x = 0; x < b->width; x++)
			if (src[x * 4] != 0xFF) { any = true; break; }
	}
	if (!any) {
		b->opaque = true;
		bitmap_modified(b);
		return;
	}

	if (b->mask == NULL) {
		Rect r;
		SetRect(&r, 0, 0, b->width, b->height);
		/* depth 40: 8-bit greyscale */
		if (NewGWorld(&b->mask, 40, &r, NULL, NULL, 0) != noErr) {
			b->mask = NULL;
			return;
		}
	}
	pm = GetGWorldPixMap(b->mask);
	LockPixels(pm);
	mrow = (unsigned char *)GetPixBaseAddr(pm);
	mstride = GetPixRowBytes(pm);
	for (y = 0; y < b->height; y++) {
		src = b->pixels + y * b->rowstride;
		for (x = 0; x < b->width; x++)
			mrow[x] = (unsigned char)(0xFF - src[x * 4]);
		mrow += mstride;
	}
	UnlockPixels(pm);
}

static nserror bitmap_render(struct bitmap *bitmap, struct hlcache_handle *content)
{
	(void)bitmap;
	(void)content;
	return NSERROR_NOT_IMPLEMENTED;
}

static struct gui_bitmap_table bitmap_table = {
	.create = bitmap_create,
	.destroy = bitmap_destroy,
	.set_opaque = bitmap_set_opaque,
	.get_opaque = bitmap_get_opaque,
	.get_buffer = bitmap_get_buffer,
	.get_rowstride = bitmap_get_rowstride,
	.get_width = bitmap_get_width,
	.get_height = bitmap_get_height,
	.modified = bitmap_modified,
	.render = bitmap_render,
};

struct gui_bitmap_table *os9_bitmap_table = &bitmap_table;
