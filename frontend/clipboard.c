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
 * Clipboard on the Carbon Scrap Manager ('TEXT', Mac Roman).
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

#include "utils/errors.h"
#include "netsurf/clipboard.h"

#include "os9/os9.h"

static void clipboard_get(char **buffer, size_t *length)
{
	ScrapRef scrap;
	Size size = 0;
	char *mr;

	*buffer = NULL;
	*length = 0;
	if (GetCurrentScrap(&scrap) != noErr ||
	    GetScrapFlavorSize(scrap, kScrapFlavorTypeText, &size) != noErr ||
	    size <= 0)
		return;
	mr = malloc((size_t)size);
	if (mr == NULL)
		return;
	if (GetScrapFlavorData(scrap, kScrapFlavorTypeText, &size, mr) ==
			noErr) {
		*buffer = malloc((size_t)size * 3 + 1);
		if (*buffer != NULL) {
			size_t i, n = os9_macroman_to_utf8(mr, (size_t)size,
					*buffer);
			/* Mac line ends */
			for (i = 0; i < n; i++)
				if ((*buffer)[i] == '\r')
					(*buffer)[i] = '\n';
			(*buffer)[n] = '\0';
			*length = n;
		}
	}
	free(mr);
}

static void clipboard_set(const char *buffer, size_t length,
		nsclipboard_styles styles[], int n_styles)
{
	ScrapRef scrap;
	char *mr;
	size_t i, n;

	(void)styles;
	(void)n_styles;
	if (buffer == NULL)
		return;
	mr = malloc(length + 1);
	if (mr == NULL)
		return;
	n = os9_utf8_to_macroman(buffer, length, mr, NULL);
	for (i = 0; i < n; i++)
		if (mr[i] == '\n')
			mr[i] = '\r';
	if (ClearCurrentScrap() == noErr && GetCurrentScrap(&scrap) == noErr)
		PutScrapFlavor(scrap, kScrapFlavorTypeText,
			kScrapFlavorMaskNone, (Size)n, mr);
	free(mr);
}

static struct gui_clipboard_table clipboard_table = {
	.get = clipboard_get,
	.set = clipboard_set,
};

struct gui_clipboard_table *os9_clipboard_table = &clipboard_table;
