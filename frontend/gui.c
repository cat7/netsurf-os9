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
 * Mac OS 9 frontend: start-up, menus, Apple events and the event loop.
 */

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "utils/errors.h"
#include "utils/log.h"
#include "utils/messages.h"
#include "utils/nsoption.h"
#include "utils/nsurl.h"
#include "netsurf/netsurf.h"
#include "netsurf/misc.h"
#include "netsurf/browser.h"
#include "netsurf/browser_window.h"
#include "netsurf/window.h"
#include "netsurf/fetch.h"
#include "netsurf/bitmap.h"
#include "netsurf/layout.h"
#include "netsurf/utf8.h"
#include "netsurf/keypress.h"
#include "desktop/searchweb.h"
#include "desktop/search.h"
#include "netsurf/search.h"
#include "desktop/browser_history.h"

#include "os9/os9.h"

enum {
	MENU_APPLE = 128,
	MENU_FILE,
	MENU_EDIT,
	MENU_GO
};

enum { APPLE_ABOUT = 1 };
enum { FILE_NEW = 1, FILE_OPEN_LOCATION, FILE_CLOSE = 4, FILE_QUIT = 6 };
enum { EDIT_UNDO = 1, EDIT_CUT = 3, EDIT_COPY, EDIT_PASTE, EDIT_CLEAR,
	EDIT_SELECT_ALL = 8, EDIT_FIND = 10, EDIT_FIND_AGAIN };
enum { GO_BACK = 1, GO_FORWARD, GO_RELOAD = 4, GO_STOP, GO_HOME = 7 };

bool os9_quit;


static void gui_quit(void)
{
	os9_ic_stop();
}

static struct gui_misc_table misc_table = {
	.schedule = os9_schedule,
	.quit = gui_quit,
	.launch_url = os9_launch_url,
};

struct gui_misc_table *os9_misc_table = &misc_table;

static nserror utf8_to_local(const char *string, size_t len, char **result)
{
	char *out = malloc(len + 1);

	if (out == NULL)
		return NSERROR_NOMEM;
	len = os9_utf8_to_macroman(string, len, out, NULL);
	out[len] = '\0';
	*result = out;
	return NSERROR_OK;
}

static nserror local_to_utf8(const char *string, size_t len, char **result)
{
	char *out = malloc(len * 3 + 1);

	if (out == NULL)
		return NSERROR_NOMEM;
	len = os9_macroman_to_utf8(string, len, out);
	out[len] = '\0';
	*result = out;
	return NSERROR_OK;
}

static struct gui_utf8_table utf8_table = {
	.utf8_to_local = utf8_to_local,
	.local_to_utf8 = local_to_utf8,
};

struct gui_utf8_table *os9_utf8_table = &utf8_table;

static nserror new_window(const char *url_text)
{
	nsurl *url;
	nserror err;

	err = nsurl_create(url_text, &url);
	if (err != NSERROR_OK)
		return err;
	err = browser_window_create(BW_CREATE_HISTORY, url, NULL, NULL, NULL);
	nsurl_unref(url);
	return err;
}

static void setup_menus(void)
{
	MenuRef m;

	m = NewMenu(MENU_APPLE, "\p\024");
	AppendMenu(m, "\pAbout NetSurf\311");
	InsertMenu(m, 0);

	m = NewMenu(MENU_FILE, "\pFile");
	AppendMenu(m, "\pNew Window/N;Open Location\311/L;(-;Close Window/W;(-;Quit/Q");
	InsertMenu(m, 0);

	m = NewMenu(MENU_EDIT, "\pEdit");
	AppendMenu(m, "\p(Undo/Z;(-;Cut/X;Copy/C;Paste/V;Clear;(-;Select All/A;(-;Find\311/F;Find Again/G");
	InsertMenu(m, 0);

	m = NewMenu(MENU_GO, "\pGo");
	AppendMenu(m, "\pBack/[;Forward/];(-;Reload/R;Stop/.;(-;Home");
	InsertMenu(m, 0);

	DrawMenuBar();
}

static void about_box(void)
{
	AlertStdAlertParamRec p;
	SInt16 item;

	memset(&p, 0, sizeof(p));
	p.movable = true;
	p.defaultText = (ConstStringPtr)kAlertDefaultOKText;
	p.defaultButton = kAlertStdAlertOKButton;
	p.position = kWindowDefaultPosition;
	StandardAlert(kAlertNoteAlert, "\pNetSurf for Mac OS 9",
		"\pBuilt on the upstream NetSurf engine. "
		"NetSurf is free software, licensed under the GNU GPL v2.",
		&p, &item);
}

enum { FIND_OK = 1, FIND_CANCEL, FIND_LABEL, FIND_TEXT, FIND_CASE };
static Str255 find_text;
static bool find_case;

static pascal Boolean find_filter(DialogRef d, EventRecord *ev, short *item)
{
	ModalFilterUPP std;
	Boolean done = false;

	if (ev->what == updateEvt &&
	    (WindowRef)ev->message != GetDialogWindow(d)) {
		os9_dispatch_event(ev);
		return false;
	}
	if (GetStdFilterProc(&std) == noErr)
		done = InvokeModalFilterUPP(d, ev, item, std);
	return done;
}

static void search_status(bool found, void *p)
{
	NSLOG(netsurf, INFO, "find: %s", found ? "found" : "not found");
	if (p != NULL)
		os9_window_status(p, found ? "Found" : "Not found");
}

static void search_nop(bool active, void *p)
{
	(void)active;
	(void)p;
}

static void search_recent(const char *string, void *p)
{
	(void)string;
	(void)p;
}

static struct gui_search_table search_table = {
	.status = search_status,
	.hourglass = search_nop,
	.add_recent = search_recent,
	.forward_state = search_nop,
	.back_state = search_nop,
};

static void find_run(struct gui_window *gw, struct browser_window *bw)
{
	char utf8[256 * 3 + 1];
	size_t n;

	if (find_text[0] == 0)
		return;
	n = os9_macroman_to_utf8((const char *)find_text + 1, find_text[0],
		utf8);
	utf8[n] = '\0';
	NSLOG(netsurf, INFO, "find: '%s' case %d", utf8, find_case);
	browser_window_search(bw, gw, SEARCH_FLAG_FORWARDS |
		SEARCH_FLAG_SHOWALL |
		(find_case ? SEARCH_FLAG_CASE_SENSITIVE : 0), utf8);
}

static void find_dialog(struct gui_window *gw, struct browser_window *bw)
{
	DialogRef d = GetNewDialog(128, NULL, (WindowRef)-1);
	ModalFilterUPP filter;
	ControlRef c;
	Handle h;
	Rect box;
	short item = 0, kind;

	if (d == NULL)
		return;
	SetDialogDefaultItem(d, FIND_OK);
	SetDialogCancelItem(d, FIND_CANCEL);
	GetDialogItem(d, FIND_TEXT, &kind, &h, &box);
	SetDialogItemText(h, find_text);
	SelectDialogItemText(d, FIND_TEXT, 0, 32767);
	GetDialogItemAsControl(d, FIND_CASE, &c);
	SetControlValue(c, find_case);
	ShowWindow(GetDialogWindow(d));
	filter = NewModalFilterUPP(find_filter);
	while (item != FIND_OK && item != FIND_CANCEL) {
		ModalDialog(filter, &item);
		if (item == FIND_CASE) {
			GetDialogItemAsControl(d, FIND_CASE, &c);
			SetControlValue(c, !GetControlValue(c));
		}
	}
	DisposeModalFilterUPP(filter);
	if (item == FIND_OK) {
		GetDialogItem(d, FIND_TEXT, &kind, &h, &box);
		GetDialogItemText(h, find_text);
		GetDialogItemAsControl(d, FIND_CASE, &c);
		find_case = GetControlValue(c) != 0;
	}
	DisposeDialog(d);
	if (item == FIND_OK)
		find_run(gw, bw);
}

static void adjust_menus(void)
{
	struct gui_window *gw = os9_window_front();

	os9_bookmarks_adjust(gw != NULL ? os9_window_bw(gw) : NULL);
}

static void menu_command(long mc)
{
	short menu = HiWord(mc), item = LoWord(mc);
	struct gui_window *gw = os9_window_front();
	struct browser_window *bw = gw != NULL ? os9_window_bw(gw) : NULL;
	nsurl *open;

	if (menu != 0 && os9_bookmarks_command(menu, item, bw, &open)) {
		if (open != NULL) {
			if (bw != NULL)
				browser_window_navigate(bw, open, NULL,
					BW_NAVIGATE_HISTORY, NULL, NULL, NULL);
			else
				browser_window_create(BW_CREATE_HISTORY, open,
					NULL, NULL, NULL);
			nsurl_unref(open);
		}
		HiliteMenu(0);
		return;
	}

	switch (menu) {
	case MENU_APPLE:
		if (item == APPLE_ABOUT)
			about_box();
		break;
	case MENU_FILE:
		switch (item) {
		case FILE_NEW:
			new_window(nsoption_charp(homepage_url));
			break;
		case FILE_OPEN_LOCATION:
			if (gw == NULL) {
				new_window("about:blank");
				gw = os9_window_front();
			}
			if (gw != NULL)
				os9_window_open_location(gw);
			break;
		case FILE_CLOSE:
			if (os9_corewindow_from_ref(FrontWindow()) != NULL)
				os9_corewindow_close(
					os9_corewindow_from_ref(FrontWindow()));
			else if (gw != NULL)
				os9_window_close(gw);
			break;
		case FILE_QUIT:
			os9_quit = true;
			break;
		}
		break;
	case MENU_EDIT:
		if (gw == NULL)
			break;
		switch (item) {
		case EDIT_COPY:
			os9_window_edit(gw, OS9_EDIT_COPY);
			break;
		case EDIT_CUT:
			os9_window_edit(gw, OS9_EDIT_CUT);
			break;
		case EDIT_PASTE:
			os9_window_edit(gw, OS9_EDIT_PASTE);
			break;
		case EDIT_CLEAR:
			os9_window_edit(gw, OS9_EDIT_CLEAR);
			break;
		case EDIT_SELECT_ALL:
			os9_window_edit(gw, OS9_EDIT_SELECT_ALL);
			break;
		case EDIT_FIND:
			if (bw != NULL)
				find_dialog(gw, bw);
			break;
		case EDIT_FIND_AGAIN:
			if (bw != NULL)
				find_run(gw, bw);
			break;
		}
		break;
	case MENU_GO:
		if (bw == NULL)
			break;
		switch (item) {
		case GO_BACK:
			browser_window_history_back(bw, false);
			break;
		case GO_FORWARD:
			browser_window_history_forward(bw, false);
			break;
		case GO_RELOAD:
			browser_window_reload(bw, false);
			break;
		case GO_STOP:
			browser_window_stop(bw);
			break;
		case GO_HOME: {
			nsurl *url;
			if (nsurl_create(nsoption_charp(homepage_url), &url) ==
					NSERROR_OK) {
				browser_window_navigate(bw, url, NULL,
					BW_NAVIGATE_HISTORY, NULL, NULL, NULL);
				nsurl_unref(url);
			}
			break;
		}
		}
		break;
	}
	HiliteMenu(0);
}

static void handle_mouse_down(EventRecord *ev)
{
	WindowRef w;
	WindowPartCode part = FindWindow(ev->where, &w);
	struct gui_window *gw = os9_window_from_ref(w);
	struct os9_corewindow *cw = os9_corewindow_from_ref(w);
	BitMap screen;
	Rect limits;

	switch (part) {
	case inMenuBar:
		adjust_menus();
		menu_command(MenuSelect(ev->where));
		break;
	case inDrag:
		GetQDGlobalsScreenBits(&screen);
		DragWindow(w, ev->where, &screen.bounds);
		break;
	case inGoAway:
		if (gw != NULL && TrackGoAway(w, ev->where))
			os9_window_close(gw);
		else if (cw != NULL && TrackGoAway(w, ev->where))
			os9_corewindow_close(cw);
		break;
	case inGrow:
		SetRect(&limits, 320, 200, 0x7FFF, 0x7FFF);
		if (cw != NULL)
			SetRect(&limits, 160, 120, 0x7FFF, 0x7FFF);
		if ((gw != NULL || cw != NULL) &&
		    ResizeWindow(w, ev->where, &limits, NULL)) {
			if (gw != NULL)
				os9_window_resized(gw);
			else
				os9_corewindow_resized(cw);
		}
		break;
	case inZoomIn:
	case inZoomOut:
		if (gw != NULL && TrackBox(w, ev->where, part)) {
			Point ideal = { 0x7FFF, 1024 };
			ZoomWindowIdeal(w, part, &ideal);
			os9_window_resized(gw);
		}
		break;
	case inContent:
		if (w != FrontWindow())
			SelectWindow(w);
		else if (gw != NULL)
			os9_window_click(gw, ev);
		else if (cw != NULL)
			os9_corewindow_click(cw, ev);
		break;
	}
}

static void handle_event(EventRecord *ev);

void os9_dispatch_event(EventRecord *ev)
{
	handle_event(ev);
}

static void handle_event(EventRecord *ev)
{
	struct gui_window *gw;

	if (ev->what != nullEvent)
		OSTLS_StirEntropy(ev, sizeof(*ev));

	switch (ev->what) {
	case mouseDown:
		handle_mouse_down(ev);
		break;
	case keyDown:
	case autoKey:
		if (ev->modifiers & cmdKey) {
			if (ev->what == keyDown) {
				adjust_menus();
				menu_command(MenuEvent(ev));
			}
		} else if (os9_corewindow_from_ref(FrontWindow()) != NULL) {
			os9_corewindow_key(
				os9_corewindow_from_ref(FrontWindow()), ev);
		} else if ((gw = os9_window_front()) != NULL) {
			os9_window_key(gw, ev);
		}
		break;
	case updateEvt:
		gw = os9_window_from_ref((WindowRef)ev->message);
		if (gw != NULL)
			os9_window_update(gw);
		else if (os9_corewindow_from_ref((WindowRef)ev->message))
			os9_corewindow_update(os9_corewindow_from_ref(
				(WindowRef)ev->message));
		break;
	case activateEvt:
		gw = os9_window_from_ref((WindowRef)ev->message);
		if (gw != NULL)
			os9_window_activate(gw,
				(ev->modifiers & activeFlag) != 0);
		else if (os9_corewindow_from_ref((WindowRef)ev->message))
			os9_corewindow_activate(os9_corewindow_from_ref(
				(WindowRef)ev->message),
				(ev->modifiers & activeFlag) != 0);
		break;
	case kHighLevelEvent:
		AEProcessAppleEvent(ev);
		break;
	case nullEvent:
		gw = os9_window_front();
		if (gw != NULL)
			IdleControls(GetWindowFromPort(
				GetWindowPort(FrontWindow())));
		os9_window_mouse_track();
		break;
	}
}

static pascal OSErr ae_quit(const AppleEvent *ae, AppleEvent *reply, long ref)
{
	(void)ae; (void)reply; (void)ref;
	os9_quit = true;
	return noErr;
}

static pascal OSErr ae_open_app(const AppleEvent *ae, AppleEvent *reply,
		long ref)
{
	(void)ae; (void)reply; (void)ref;
	return noErr;
}

static pascal OSErr ae_get_url(const AppleEvent *ae, AppleEvent *reply,
		long ref)
{
	char text[2048], utf8[6144];
	DescType type;
	Size len = 0;

	(void)reply; (void)ref;
	if (AEGetParamPtr(ae, keyDirectObject, typeChar, &type, text,
			sizeof(text) - 1, &len) != noErr)
		return errAEDescNotFound;
	if (len > (Size)sizeof(text) - 1)
		len = sizeof(text) - 1;
	len = os9_macroman_to_utf8(text, len, utf8);
	utf8[len] = '\0';
	new_window(utf8);
	return noErr;
}

static void setup_apple_events(void)
{
	AEInstallEventHandler(kCoreEventClass, kAEQuitApplication,
		NewAEEventHandlerUPP(ae_quit), 0, false);
	AEInstallEventHandler(kCoreEventClass, kAEOpenApplication,
		NewAEEventHandlerUPP(ae_open_app), 0, false);
	AEInstallEventHandler('GURL', 'GURL',
		NewAEEventHandlerUPP(ae_get_url), 0, false);
}

static nserror set_defaults(struct nsoption_s *defaults)
{
	nsoption_setnull_charp(homepage_url, strdup(NETSURF_HOMEPAGE));
	return NSERROR_OK;
}

/* Load the Messages file built into the application */
static nserror load_messages(void)
{
	const uint8_t *data;
	size_t len;
	nserror err;

	err = os9_fetch_table->get_resource_data("Messages", &data, &len);
	if (err != NSERROR_OK)
		return err;
	return messages_add_from_inline(data, len);
}

int main(int argc, char **argv)
{
	struct netsurf_table table = {
		.misc = os9_misc_table,
		.window = os9_window_table,
		.fetch = os9_fetch_table,
		.bitmap = os9_bitmap_table,
		.layout = os9_layout_table,
		.utf8 = os9_utf8_table,
		.clipboard = os9_clipboard_table,
		.download = os9_download_table,
		.search = &search_table,
		.corewindow = os9_core_window_table,
	};
	char *log_argv[] = { "NetSurf", "-V", "NetSurf Log", NULL };
	int log_argc = 3;
	EventRecord ev;
	UInt32 last_flush;
	nserror err;
	int wait;

	(void)argc;
	(void)argv;

	InitCursor();
	setup_menus();
	setup_apple_events();

	err = netsurf_register(&table);
	if (err != NSERROR_OK)
		return 1;
	nslog_init(NULL, &log_argc, log_argv);

	err = nsoption_init(set_defaults, &nsoptions, &nsoptions_default);
	if (err != NSERROR_OK)
		return 1;
	load_messages();

	err = netsurf_init(NULL);
	if (err != NSERROR_OK) {
		NSLOG(netsurf, INFO, "netsurf_init failed: %d", err);
		return 1;
	}
	browser_set_dpi(96);
	/* 32-bit GWorld byte order, straight alpha */
	bitmap_set_format(&(bitmap_fmt_t) {
		.layout = BITMAP_LAYOUT_A8R8G8B8,
		.pma = false,
	});
	search_web_init(NULL);
	os9_http_register();
	os9_bookmarks_init();
	DrawMenuBar();

	new_window(nsoption_charp(homepage_url));

	last_flush = TickCount();
	while (!os9_quit) {
		wait = os9_schedule_run();
		if (wait < 0 || wait > 6)
			wait = 6;
		if (WaitNextEvent(everyEvent, &ev, (UInt32)wait, NULL))
			handle_event(&ev);
		else
			handle_event(&ev);	/* null event */
		/* keep the log file current on disk */
		if (TickCount() - last_flush > 60) {
			fflush(NULL);
			last_flush = TickCount();
		}
	}

	os9_bookmarks_fini();
	netsurf_exit();
	os9_http_finalise();
	nslog_finalise();
	return 0;
}
