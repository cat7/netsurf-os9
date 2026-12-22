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
 * Mac OS 9 frontend internal interfaces.
 */

#ifndef NETSURF_OS9_OS9_H
#define NETSURF_OS9_OS9_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* MacTypes.h declares true and false as enumerators before C23 */
#undef true
#undef false
#include <Carbon.h>
#define true 1
#define false 0

#include "utils/errors.h"
#include "netsurf/mouse.h"

struct browser_window;
struct plot_font_style;

extern struct gui_misc_table *os9_misc_table;
extern struct gui_window_table *os9_window_table;
extern struct gui_fetch_table *os9_fetch_table;
extern struct gui_bitmap_table *os9_bitmap_table;
extern struct gui_layout_table *os9_layout_table;
extern struct gui_utf8_table *os9_utf8_table;
extern struct gui_clipboard_table *os9_clipboard_table;
extern struct gui_download_table *os9_download_table;
struct nsurl;
nserror os9_launch_url(struct nsurl *url);
void os9_ic_stop(void);
void os9_dispatch_event(EventRecord *ev);

/* corewindow.c: a scrolling window the core draws into */
struct os9_corewindow;
struct redraw_context;
struct rect;
struct os9_corewindow_ops {
	void (*redraw)(struct os9_corewindow *cw, int x, int y,
		struct rect *clip, const struct redraw_context *ctx);
	void (*mouse)(struct os9_corewindow *cw, browser_mouse_state state,
		int x, int y);
	bool (*key)(struct os9_corewindow *cw, uint32_t key);
	void (*close)(struct os9_corewindow *cw);
};
extern struct core_window_table *os9_core_window_table;
struct os9_corewindow *os9_corewindow_create(const char *title,
		short width, short height,
		const struct os9_corewindow_ops *ops, void *pw);
void os9_corewindow_destroy(struct os9_corewindow *cw);
struct os9_corewindow *os9_corewindow_from_ref(WindowRef w);
void *os9_corewindow_pw(struct os9_corewindow *cw);
void os9_corewindow_select(struct os9_corewindow *cw);
void os9_corewindow_update(struct os9_corewindow *cw);
void os9_corewindow_click(struct os9_corewindow *cw, EventRecord *ev);
void os9_corewindow_key(struct os9_corewindow *cw, EventRecord *ev);
void os9_corewindow_resized(struct os9_corewindow *cw);
void os9_corewindow_activate(struct os9_corewindow *cw, bool on);
void os9_corewindow_close(struct os9_corewindow *cw);
uint32_t os9_key_to_ns(EventRecord *ev);

#define OS9_MENU_BOOKMARKS 132
void os9_bookmarks_init(void);
void os9_bookmarks_fini(void);
void os9_bookmarks_adjust(struct browser_window *bw);
bool os9_bookmarks_command(short menu, short item,
		struct browser_window *bw, struct nsurl **open);
extern const struct plotter_table os9_plotters;

/* schedule.c */
nserror os9_schedule(int t, void (*callback)(void *p), void *p);
int os9_schedule_run(void);	/* ticks until the next callback, or -1 */

/* window.c */
struct gui_window;
struct gui_window *os9_window_from_ref(WindowRef w);
void os9_window_update(struct gui_window *gw);
void os9_window_click(struct gui_window *gw, EventRecord *ev);
void os9_window_key(struct gui_window *gw, EventRecord *ev);
void os9_window_resized(struct gui_window *gw);
void os9_window_activate(struct gui_window *gw, bool active);
void os9_window_close(struct gui_window *gw);
void os9_window_open_location(struct gui_window *gw);
struct gui_window *os9_window_front(void);
void os9_window_mouse_track(void);
struct browser_window *os9_window_bw(struct gui_window *gw);
enum os9_edit { OS9_EDIT_CUT, OS9_EDIT_COPY, OS9_EDIT_PASTE, OS9_EDIT_CLEAR,
	OS9_EDIT_SELECT_ALL };
void os9_window_edit(struct gui_window *gw, enum os9_edit op);
void os9_window_status(struct gui_window *gw, const char *text);

/* macroman.c: UTF-8 <-> Mac Roman. offsets[i] is the UTF-8 byte offset
 * of Mac Roman character i (offsets[n] == utf8 length). */
size_t os9_utf8_to_macroman(const char *s, size_t len, char *out,
		size_t *offsets);
size_t os9_macroman_to_utf8(const char *s, size_t len, char *out);
unsigned long os9_macroman_to_unicode(unsigned char c);

/* http.c */
nserror os9_http_register(void);
void os9_http_finalise(void);
void OSTLS_StirEntropy(const void *data, unsigned long len);

/* layout.c */
void os9_font_set(const struct plot_font_style *fstyle);

extern bool os9_quit;

#endif
