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
 * Text measurement with QuickDraw.
 *
 * The core runs at 96 dpi, so one CSS pixel is one screen pixel;
 * font sizes in points are scaled by 4/3 for TextSize().
 */

#include <stdlib.h>
#include <string.h>

#include "utils/errors.h"
#include "utils/utils.h"
#include "netsurf/layout.h"
#include "netsurf/plot_style.h"

#include "os9/os9.h"

static GWorldPtr measure_world;

static short font_num(const char *name)
{
	Str255 p;
	short num = 0;
	size_t n = strlen(name);

	if (n > 255)
		n = 255;
	p[0] = (unsigned char)n;
	memcpy(p + 1, name, n);
	GetFNum(p, &num);
	return num;
}

/**
 * Select the QuickDraw font, size and face for a NetSurf font style
 * in the current port.
 */
void os9_font_set(const struct plot_font_style *fstyle)
{
	static short sans, serif, mono, cursive, fantasy;
	short font, size;
	Style face = normal;

	if (sans == 0) {
		sans = font_num("Helvetica");
		if (sans == 0)
			sans = font_num("Geneva");
		serif = font_num("Times");
		mono = font_num("Courier");
		if (mono == 0)
			mono = font_num("Monaco");
		cursive = font_num("Apple Chancery");
		if (cursive == 0)
			cursive = serif;
		fantasy = sans;
	}

	switch (fstyle->family) {
	case PLOT_FONT_FAMILY_SERIF: font = serif; break;
	case PLOT_FONT_FAMILY_MONOSPACE: font = mono; break;
	case PLOT_FONT_FAMILY_CURSIVE: font = cursive; break;
	case PLOT_FONT_FAMILY_FANTASY: font = fantasy; break;
	default: font = sans; break;
	}

	/* points to pixels at the 96 dpi the core is set to */
	size = (short)((fstyle->size * 4 / 3 + PLOT_STYLE_SCALE / 2) /
			PLOT_STYLE_SCALE);
	if (size < 1)
		size = 1;
	if (fstyle->weight >= 600)
		face |= bold;
	if (fstyle->flags & (FONTF_ITALIC | FONTF_OBLIQUE))
		face |= italic;

	TextFont(font);
	TextSize(size);
	TextFace(face);
	TextMode(srcOr);
}

/* Convert to Mac Roman and measure every character boundary.
 * On success *mr, *offsets and *locs are malloc'd. */
static nserror measure(const struct plot_font_style *fstyle,
		const char *string, size_t length,
		size_t *count, size_t **offsets, short **locs)
{
	CGrafPtr old_port;
	GDHandle old_dev;
	char *mr;
	size_t n;

	if (measure_world == NULL) {
		Rect r = { 0, 0, 1, 1 };
		if (NewGWorld(&measure_world, 32, &r, NULL, NULL, 0) != noErr)
			return NSERROR_NOMEM;
	}

	mr = malloc(length + 1);
	*offsets = malloc((length + 1) * sizeof(size_t));
	*locs = malloc((length + 1) * sizeof(short));
	if (mr == NULL || *offsets == NULL || *locs == NULL) {
		free(mr);
		free(*offsets);
		free(*locs);
		return NSERROR_NOMEM;
	}
	n = os9_utf8_to_macroman(string, length, mr, *offsets);
	if (n > 32000)
		n = 32000;

	GetGWorld(&old_port, &old_dev);
	SetGWorld(measure_world, NULL);
	os9_font_set(fstyle);
	MeasureText((short)n, mr, *locs);
	SetGWorld(old_port, old_dev);

	free(mr);
	*count = n;
	return NSERROR_OK;
}

static nserror os9_font_width(const struct plot_font_style *fstyle,
		const char *string, size_t length, int *width)
{
	size_t n, *offsets;
	short *locs;
	nserror err;

	*width = 0;
	if (length == 0)
		return NSERROR_OK;
	err = measure(fstyle, string, length, &n, &offsets, &locs);
	if (err != NSERROR_OK)
		return err;
	*width = locs[n];
	free(offsets);
	free(locs);
	return NSERROR_OK;
}

static nserror os9_font_position(const struct plot_font_style *fstyle,
		const char *string, size_t length, int x,
		size_t *char_offset, int *actual_x)
{
	size_t n, i, *offsets;
	short *locs;
	nserror err;

	*char_offset = 0;
	*actual_x = 0;
	if (length == 0)
		return NSERROR_OK;
	err = measure(fstyle, string, length, &n, &offsets, &locs);
	if (err != NSERROR_OK)
		return err;

	for (i = 0; i < n; i++) {
		/* nearest boundary: past the midpoint of character i? */
		if (x < (locs[i] + locs[i + 1]) / 2)
			break;
	}
	*char_offset = offsets[i];
	*actual_x = locs[i];
	free(offsets);
	free(locs);
	return NSERROR_OK;
}

static nserror os9_font_split(const struct plot_font_style *fstyle,
		const char *string, size_t length, int x,
		size_t *char_offset, int *actual_x)
{
	size_t n, i, *offsets;
	size_t split = 0;
	short *locs;
	nserror err;

	*char_offset = length;
	*actual_x = 0;
	if (length == 0)
		return NSERROR_OK;
	err = measure(fstyle, string, length, &n, &offsets, &locs);
	if (err != NSERROR_OK)
		return err;

	/* last space at or before x, else the first space after it */
	for (i = 0; i < n; i++) {
		if (string[offsets[i]] != ' ')
			continue;
		if (locs[i] <= x || split == 0) {
			split = i;
			if (locs[i] > x)
				break;
		} else {
			break;
		}
	}

	if (split == 0) {
		*char_offset = length;
		*actual_x = locs[n];
	} else {
		*char_offset = offsets[split];
		*actual_x = locs[split];
	}
	free(offsets);
	free(locs);
	return NSERROR_OK;
}

static struct gui_layout_table layout_table = {
	.width = os9_font_width,
	.position = os9_font_position,
	.split = os9_font_split,
};

struct gui_layout_table *os9_layout_table = &layout_table;
