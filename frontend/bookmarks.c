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
 * Bookmarks menu on the core hotlist; folders become submenus.
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "utils/errors.h"
#include "utils/log.h"
#include "utils/nsurl.h"
#include "desktop/hotlist.h"
#include "netsurf/browser_window.h"

#include "os9/os9.h"

#define BOOKMARKS_FILE "NetSurf Bookmarks"
#define SUB_FIRST 140
#define SUB_LAST 235
#define MAX_DEPTH 16

enum { BM_ADD = 1, BM_REMOVE, BM_FIXED = 3 };

struct entry {
	short menu, item;
	nsurl *url;
};

static struct entry *entries;
static int n_entries, cap_entries;
static short next_sub = SUB_FIRST;
static MenuRef stack[MAX_DEPTH];
static int depth;
static bool ready;

static void menu_title(const char *utf8, Str255 out)
{
	size_t n = strlen(utf8);
	char *mr = malloc(n + 1);

	out[0] = 0;
	if (mr != NULL) {
		n = os9_utf8_to_macroman(utf8, n, mr, NULL);
		if (n > 60) {
			n = 60;
			mr[59] = (char)0xC9;	/* ellipsis */
		}
		memcpy(out + 1, mr, n);
		out[0] = (unsigned char)n;
		free(mr);
	}
	if (out[0] == 0) {
		out[0] = 1;
		out[1] = '-';
	}
}

/* AppendMenu parses metacharacters; set the text afterwards */
static short append_item(MenuRef m, const char *utf8)
{
	Str255 s;
	short item;

	AppendMenu(m, "\px");
	item = CountMenuItems(m);
	menu_title(utf8, s);
	SetMenuItemText(m, item, s);
	return item;
}

static nserror enter_cb(void *ctx, const char *title)
{
	MenuRef sub;
	short item;

	(void)ctx;
	if (depth + 1 >= MAX_DEPTH || next_sub > SUB_LAST)
		return NSERROR_OK;
	sub = NewMenu(next_sub, "\pfolder");
	if (sub == NULL)
		return NSERROR_NOMEM;
	item = append_item(stack[depth], title);
	InsertMenu(sub, -1);
	SetMenuItemHierarchicalID(stack[depth], item, next_sub);
	next_sub++;
	stack[++depth] = sub;
	return NSERROR_OK;
}

static nserror leave_cb(void *ctx)
{
	(void)ctx;
	if (depth > 0)
		depth--;
	return NSERROR_OK;
}

static nserror address_cb(void *ctx, nsurl *url, const char *title)
{
	struct entry *e;

	(void)ctx;
	if (n_entries == cap_entries) {
		int cap = cap_entries ? cap_entries * 2 : 64;
		e = realloc(entries, cap * sizeof(*e));
		if (e == NULL)
			return NSERROR_NOMEM;
		entries = e;
		cap_entries = cap;
	}
	e = &entries[n_entries++];
	e->menu = GetMenuID(stack[depth]);
	e->item = append_item(stack[depth],
		title != NULL && *title ? title : nsurl_access(url));
	e->url = nsurl_ref(url);
	return NSERROR_OK;
}

static void rebuild(void)
{
	MenuRef m = GetMenuHandle(OS9_MENU_BOOKMARKS);
	short id;
	int i;

	if (m == NULL)
		return;
	for (i = 0; i < n_entries; i++)
		nsurl_unref(entries[i].url);
	n_entries = 0;
	for (id = SUB_FIRST; id < next_sub; id++) {
		MenuRef sub = GetMenuHandle(id);
		if (sub != NULL) {
			DeleteMenu(id);
			DisposeMenu(sub);
		}
	}
	next_sub = SUB_FIRST;
	while (CountMenuItems(m) >= BM_FIXED)
		DeleteMenuItem(m, BM_FIXED);
	AppendMenu(m, "\p(-");

	stack[0] = m;
	depth = 0;
	hotlist_iterate(NULL, enter_cb, address_cb, leave_cb);
}

void os9_bookmarks_init(void)
{
	MenuRef m = NewMenu(OS9_MENU_BOOKMARKS, "\pBookmarks");

	if (m == NULL)
		return;
	AppendMenu(m, "\pAdd Bookmark/D;Remove Bookmark");
	InsertMenu(m, 0);
	if (hotlist_init(BOOKMARKS_FILE, BOOKMARKS_FILE) != NSERROR_OK) {
		NSLOG(netsurf, WARNING, "bookmarks: hotlist_init failed");
		DisableMenuItem(m, 0);
		return;
	}
	ready = true;
	rebuild();
}

void os9_bookmarks_fini(void)
{
	if (ready)
		hotlist_fini();
	ready = false;
}

/* Enable Add or Remove for the page in the front window */
void os9_bookmarks_adjust(struct browser_window *bw)
{
	MenuRef m = GetMenuHandle(OS9_MENU_BOOKMARKS);
	bool have = false, page = false;

	if (m == NULL || !ready)
		return;
	if (bw != NULL && browser_window_has_content(bw)) {
		page = true;
		have = hotlist_has_url(browser_window_access_url(bw));
	}
	if (page && !have)
		EnableMenuItem(m, BM_ADD);
	else
		DisableMenuItem(m, BM_ADD);
	if (have)
		EnableMenuItem(m, BM_REMOVE);
	else
		DisableMenuItem(m, BM_REMOVE);
}

/* Returns true if the menu selection was a bookmarks command */
bool os9_bookmarks_command(short menu, short item,
		struct browser_window *bw, nsurl **open)
{
	int i;

	*open = NULL;
	if (!ready)
		return false;
	if (menu == OS9_MENU_BOOKMARKS && item == BM_ADD) {
		if (bw != NULL && hotlist_add_url(
				browser_window_access_url(bw)) == NSERROR_OK)
			rebuild();
		return true;
	}
	if (menu == OS9_MENU_BOOKMARKS && item == BM_REMOVE) {
		if (bw != NULL) {
			hotlist_remove_url(browser_window_access_url(bw));
			rebuild();
		}
		return true;
	}
	for (i = 0; i < n_entries; i++) {
		if (entries[i].menu == menu && entries[i].item == item) {
			*open = nsurl_ref(entries[i].url);
			return true;
		}
	}
	return menu == OS9_MENU_BOOKMARKS ||
		(menu >= SUB_FIRST && menu <= SUB_LAST);
}
