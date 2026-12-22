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
 * Fetch support: file types and the resources built into the application.
 */

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>

#include "utils/errors.h"
#include "netsurf/fetch.h"

#include "os9/os9.h"

struct os9_resource {
	const char *name;
	const uint8_t *data;
	size_t len;
};
extern const struct os9_resource os9_resources[];

static const char *os9_filetype(const char *path)
{
	static const struct { const char *ext, *type; } types[] = {
		{ "html", "text/html" }, { "htm", "text/html" },
		{ "css", "text/css" }, { "txt", "text/plain" },
		{ "gif", "image/gif" }, { "png", "image/png" },
		{ "jpg", "image/jpeg" }, { "jpeg", "image/jpeg" },
		{ "bmp", "image/bmp" }, { "ico", "image/x-icon" },
		{ "svg", "image/svg+xml" }, { "webp", "image/webp" },
		{ NULL, NULL }
	};
	const char *ext = strrchr(path, '.');
	int i;

	if (ext != NULL) {
		ext++;
		for (i = 0; types[i].ext != NULL; i++)
			if (strcasecmp(ext, types[i].ext) == 0)
				return types[i].type;
	}
	return "text/plain";
}

static nserror os9_get_resource_data(const char *path, const uint8_t **data,
		size_t *data_len)
{
	int i;

	for (i = 0; os9_resources[i].name != NULL; i++) {
		if (strcmp(os9_resources[i].name, path) == 0) {
			*data = os9_resources[i].data;
			*data_len = os9_resources[i].len;
			return NSERROR_OK;
		}
	}
	return NSERROR_NOT_FOUND;
}

static nserror os9_release_resource_data(const uint8_t *data)
{
	(void)data;
	return NSERROR_OK;
}

static struct gui_fetch_table fetch_table = {
	.filetype = os9_filetype,
	.get_resource_data = os9_get_resource_data,
	.release_resource_data = os9_release_resource_data,
};

struct gui_fetch_table *os9_fetch_table = &fetch_table;
