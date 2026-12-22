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
 * Browser windows: Appearance toolbar, scroll bars and an offscreen
 * GWorld the core draws into.
 */

#include <stdlib.h>
#include <string.h>

#include "utils/errors.h"
#include "utils/log.h"
#include "utils/nsurl.h"
#include "utils/messages.h"
#include "netsurf/browser_window.h"
#include "netsurf/window.h"
#include "netsurf/plotters.h"
#include "netsurf/keypress.h"
#include "netsurf/mouse.h"
#include "netsurf/form.h"
#include "desktop/browser_history.h"
#include "desktop/searchweb.h"

#include "os9/os9.h"

#define TOOLBAR_H 34
#define SCROLL_W 15
#define DRAG_SLOP 4
#define SELECT_MENU_ID 200

extern Rect os9_plot_outer_clip;

struct gui_window {
	struct gui_window *next;
	struct browser_window *bw;
	WindowRef win;
	ControlRef back, forward, reload, url;
	ControlRef vscroll, hscroll;
	GWorldPtr off;			/* content backing store */
	int sx, sy;			/* scroll offset */
	int caret_x, caret_y, caret_h;	/* content coords; caret_h 0 = none */
	bool loading;
	bool url_focus;
	Str255 status;			/* Mac Roman */
};

static struct gui_window *window_list;
static ControlActionUPP scroll_action_upp;
static UInt32 last_click_time;
static Point last_click_where;
static int click_count;

struct gui_window *os9_window_from_ref(WindowRef w)
{
	struct gui_window *gw;

	for (gw = window_list; gw != NULL; gw = gw->next)
		if (gw->win == w)
			return gw;
	return NULL;
}

/* Frontmost browser window, skipping bookmark and other core windows */
struct gui_window *os9_window_front(void)
{
	WindowRef w;
	struct gui_window *gw;

	for (w = FrontWindow(); w != NULL; w = GetNextWindow(w))
		if ((gw = os9_window_from_ref(w)) != NULL)
			return gw;
	return NULL;
}

struct browser_window *os9_window_bw(struct gui_window *gw)
{
	return gw->bw;
}

/* Screen to window-local coordinates (the port origin is never moved) */
static void global_to_local(struct gui_window *gw, Point *p)
{
	Rect r;

	GetWindowBounds(gw->win, kWindowContentRgn, &r);
	p->h -= r.left;
	p->v -= r.top;
}

/* Mouse position in window-local coordinates */
static void mouse_local(struct gui_window *gw, Point *p)
{
	GetGlobalMouse(p);
	global_to_local(gw, p);
}

/* Content area in window-local coordinates */
static void content_rect(struct gui_window *gw, Rect *r)
{
	Rect pr;

	GetPortBounds(GetWindowPort(gw->win), &pr);
	SetRect(r, pr.left, pr.top + TOOLBAR_H,
		pr.right - SCROLL_W + 1, pr.bottom - SCROLL_W + 1);
}

static void set_pstr(Str255 out, const char *utf8)
{
	size_t n = strlen(utf8);
	char *mr = malloc(n + 1);

	if (mr == NULL) {
		out[0] = 0;
		return;
	}
	n = os9_utf8_to_macroman(utf8, n, mr, NULL);
	if (n > 255)
		n = 255;
	memcpy(out + 1, mr, n);
	out[0] = (unsigned char)n;
	free(mr);
}

/* Width of the status placard left of the horizontal scroll bar */
static short status_width(struct gui_window *gw)
{
	Rect pr;

	GetPortBounds(GetWindowPort(gw->win), &pr);
	return (short)((pr.right - pr.left) * 2 / 5);
}

static void status_rect(struct gui_window *gw, Rect *r)
{
	Rect pr;

	GetPortBounds(GetWindowPort(gw->win), &pr);
	SetRect(r, pr.left - 1, pr.bottom - SCROLL_W, status_width(gw) + 1,
		pr.bottom + 1);
}

static void draw_status(struct gui_window *gw)
{
	ThemeDrawState state = IsWindowHilited(gw->win) ?
		kThemeStateActive : kThemeStateInactive;
	Rect r, clip;
	RgnHandle old_clip = NewRgn();
	status_rect(gw, &r);
	DrawThemePlacard(&r, state);
	GetClip(old_clip);
	clip = r;
	InsetRect(&clip, 4, 1);
	ClipRect(&clip);
	TextFont(kFontIDGeneva);
	TextSize(9);
	TextFace(normal);
	TextMode(srcOr);
	MoveTo(clip.left, r.bottom - 5);
	DrawString(gw->status);
	SetClip(old_clip);
	DisposeRgn(old_clip);
	TextFont(0);
	TextSize(0);
}

static void layout_controls(struct gui_window *gw)
{
	Rect pr;

	GetPortBounds(GetWindowPort(gw->win), &pr);
	MoveControl(gw->vscroll, pr.right - SCROLL_W, pr.top + TOOLBAR_H - 1);
	SizeControl(gw->vscroll, SCROLL_W + 1,
		pr.bottom - pr.top - TOOLBAR_H - SCROLL_W + 3);
	MoveControl(gw->hscroll, status_width(gw), pr.bottom - SCROLL_W);
	SizeControl(gw->hscroll, pr.right - status_width(gw) - SCROLL_W + 1,
		SCROLL_W + 1);
	SizeControl(gw->url, pr.right - pr.left - 206 - 10, 16);
}

static void update_extent(struct gui_window *gw)
{
	Rect cr;
	int w = 0, h = 0, vw, vh, mx, my;

	content_rect(gw, &cr);
	vw = cr.right - cr.left;
	vh = cr.bottom - cr.top;
	if (browser_window_has_content(gw->bw))
		browser_window_get_extents(gw->bw, true, &w, &h);
	mx = w > vw ? w - vw : 0;
	my = h > vh ? h - vh : 0;
	if (gw->sx > mx)
		gw->sx = mx;
	if (gw->sy > my)
		gw->sy = my;
	SetControl32BitMaximum(gw->hscroll, mx);
	SetControl32BitMaximum(gw->vscroll, my);
	SetControl32BitValue(gw->hscroll, gw->sx);
	SetControl32BitValue(gw->vscroll, gw->sy);
	SetControlViewSize(gw->hscroll, vw);
	SetControlViewSize(gw->vscroll, vh);
}

static void update_buttons(struct gui_window *gw)
{
	Str255 s;

	if (browser_window_back_available(gw->bw))
		ActivateControl(gw->back);
	else
		DeactivateControl(gw->back);
	if (browser_window_forward_available(gw->bw))
		ActivateControl(gw->forward);
	else
		DeactivateControl(gw->forward);
	set_pstr(s, gw->loading ? "Stop" : "Reload");
	SetControlTitle(gw->reload, s);
}

/* Scroll to (x, y), moving the bits already on screen. */
static void scroll_to(struct gui_window *gw, int x, int y)
{
	Rect cr;
	int dx, dy;
	GrafPtr old;

	if (x < 0)
		x = 0;
	if (y < 0)
		y = 0;
	if (x > GetControl32BitMaximum(gw->hscroll))
		x = GetControl32BitMaximum(gw->hscroll);
	if (y > GetControl32BitMaximum(gw->vscroll))
		y = GetControl32BitMaximum(gw->vscroll);
	dx = gw->sx - x;
	dy = gw->sy - y;
	if (dx == 0 && dy == 0)
		return;
	gw->sx = x;
	gw->sy = y;
	SetControl32BitValue(gw->hscroll, x);
	SetControl32BitValue(gw->vscroll, y);

	GetPort(&old);
	SetPortWindowPort(gw->win);
	content_rect(gw, &cr);
	if (abs(dx) < cr.right - cr.left && abs(dy) < cr.bottom - cr.top) {
		/* moves only the bits inside cr; the rest is repainted */
		RgnHandle exposed = NewRgn();
		ScrollRect(&cr, (short)dx, (short)dy, exposed);
		InvalWindowRgn(gw->win, exposed);
		DisposeRgn(exposed);
	} else {
		InvalWindowRect(gw->win, &cr);
	}
	SetPort(old);
	os9_window_update(gw);
}

static pascal void scroll_action(ControlRef c, ControlPartCode part)
{
	struct gui_window *gw = os9_window_from_ref(GetControlOwner(c));
	SInt32 v, page;

	if (gw == NULL || part == kControlNoPart)
		return;
	v = GetControl32BitValue(c);
	page = GetControlViewSize(c) - 32;
	if (page < 16)
		page = 16;
	switch (part) {
	case kControlUpButtonPart: v -= 32; break;
	case kControlDownButtonPart: v += 32; break;
	case kControlPageUpPart: v -= page; break;
	case kControlPageDownPart: v += page; break;
	default: break;	/* thumb: value already set */
	}
	if (c == gw->vscroll)
		scroll_to(gw, gw->sx, (int)v);
	else
		scroll_to(gw, (int)v, gw->sy);
}

/* Draw rect r (window-local, inside the content area) through the
 * offscreen buffer. */
static void redraw_rect(struct gui_window *gw, const Rect *r)
{
	struct redraw_context ctx = {
		.interactive = true,
		.background_images = true,
		.plot = &os9_plotters,
	};
	CGrafPtr old_port;
	GDHandle old_dev;
	PixMapHandle pm;
	struct rect clip;
	Rect cr, gr, src, dst;
	RGBColor black = { 0, 0, 0 }, white = { 0xFFFF, 0xFFFF, 0xFFFF };

	content_rect(gw, &cr);
	OffsetRect(&cr, -cr.left, -cr.top);
	if (gw->off == NULL) {
		if (NewGWorld(&gw->off, 32, &cr, NULL, NULL, 0) != noErr)
			gw->off = NULL;
	} else {
		GetPortBounds(gw->off, &gr);
		if (gr.right != cr.right || gr.bottom != cr.bottom)
			UpdateGWorld(&gw->off, 32, &cr, NULL, NULL, 0);
	}
	if (gw->off == NULL)
		return;

	content_rect(gw, &cr);
	dst = *r;
	SectRect(&dst, &cr, &dst);
	if (EmptyRect(&dst))
		return;
	src = dst;
	OffsetRect(&src, -cr.left, -cr.top);

	GetGWorld(&old_port, &old_dev);
	pm = GetGWorldPixMap(gw->off);
	LockPixels(pm);
	SetGWorld(gw->off, NULL);

	ClipRect(&src);
	RGBBackColor(&white);
	EraseRect(&src);
	os9_plot_outer_clip = src;
	clip.x0 = src.left;
	clip.y0 = src.top;
	clip.x1 = src.right;
	clip.y1 = src.bottom;
	browser_window_redraw(gw->bw, -gw->sx, -gw->sy, &clip, &ctx);

	if (gw->caret_h > 0) {
		Rect c;
		SetRect(&c, gw->caret_x - gw->sx, gw->caret_y - gw->sy,
			gw->caret_x - gw->sx + 1,
			gw->caret_y - gw->sy + gw->caret_h);
		ClipRect(&src);
		RGBForeColor(&black);
		PaintRect(&c);
	}

	GetPortBounds(gw->off, &gr);
	ClipRect(&gr);
	SetGWorld(old_port, old_dev);

	RGBForeColor(&black);
	RGBBackColor(&white);
	CopyBits(GetPortBitMapForCopyBits(gw->off),
		GetPortBitMapForCopyBits(GetWindowPort(gw->win)),
		&src, &dst, srcCopy, NULL);
	UnlockPixels(pm);
}

/* Draw the toolbar background and controls. */
static void draw_chrome(struct gui_window *gw)
{
	Rect pr, tb;

	GetPortBounds(GetWindowPort(gw->win), &pr);
	SetRect(&tb, pr.left - 1, pr.top - 1, pr.right + 1, pr.top + TOOLBAR_H);
	DrawThemeWindowHeader(&tb, IsWindowHilited(gw->win) ?
		kThemeStateActive : kThemeStateInactive);
	DrawControls(gw->win);
	DrawGrowIcon(gw->win);
	draw_status(gw);
}

void os9_window_update(struct gui_window *gw)
{
	GrafPtr old;
	RgnHandle rgn;
	Rect r;

	GetPort(&old);
	SetPortWindowPort(gw->win);
	BeginUpdate(gw->win);
	rgn = NewRgn();
	GetPortVisibleRegion(GetWindowPort(gw->win), rgn);
	GetRegionBounds(rgn, &r);
	DisposeRgn(rgn);
	draw_chrome(gw);
	if (browser_window_redraw_ready(gw->bw))
		redraw_rect(gw, &r);
	else {
		Rect cr;
		content_rect(gw, &cr);
		EraseRect(&cr);
	}
	EndUpdate(gw->win);
	SetPort(old);
}

static void invalidate_content(struct gui_window *gw, const struct rect *rect)
{
	GrafPtr old;
	Rect cr, r;

	content_rect(gw, &cr);
	if (rect == NULL) {
		r = cr;
	} else {
		SetRect(&r, cr.left + rect->x0 - gw->sx, cr.top + rect->y0 - gw->sy,
			cr.left + rect->x1 - gw->sx, cr.top + rect->y1 - gw->sy);
		SectRect(&r, &cr, &r);
		if (EmptyRect(&r))
			return;
	}
	GetPort(&old);
	SetPortWindowPort(gw->win);
	InvalWindowRect(gw->win, &r);
	SetPort(old);
}

static void navigate_url_field(struct gui_window *gw)
{
	char text[1024], utf8[3072];
	Size len = 0;
	nsurl *url;

	GetControlData(gw->url, kControlEditTextPart, kControlEditTextTextTag,
		sizeof(text) - 1, text, &len);
	if (len <= 0)
		return;
	len = os9_macroman_to_utf8(text, len, utf8);
	utf8[len] = '\0';
	if (search_web_omni(utf8, SEARCH_WEB_OMNI_NONE, &url) != NSERROR_OK)
		return;
	browser_window_navigate(gw->bw, url, NULL, BW_NAVIGATE_HISTORY,
		NULL, NULL, NULL);
	nsurl_unref(url);
	ClearKeyboardFocus(gw->win);
	gw->url_focus = false;
}

static void toolbar_hit(struct gui_window *gw, ControlRef c)
{
	if (c == gw->back)
		browser_window_history_back(gw->bw, false);
	else if (c == gw->forward)
		browser_window_history_forward(gw->bw, false);
	else if (c == gw->reload) {
		if (gw->loading)
			browser_window_stop(gw->bw);
		else
			browser_window_reload(gw->bw, false);
	}
}

static browser_mouse_state modifiers_to_mouse(EventModifiers m)
{
	browser_mouse_state s = 0;

	if (m & shiftKey)
		s |= BROWSER_MOUSE_MOD_1;
	if (m & cmdKey)
		s |= BROWSER_MOUSE_MOD_2;
	if (m & optionKey)
		s |= BROWSER_MOUSE_MOD_3;
	return s;
}

static void content_click(struct gui_window *gw, EventRecord *ev, Point local)
{
	Rect cr;
	Point p = local, start = local;
	browser_mouse_state mods = modifiers_to_mouse(ev->modifiers);
	browser_mouse_state extra = 0;
	bool dragging = false;
	int x, y;

	if (gw->url_focus) {
		ClearKeyboardFocus(gw->win);
		gw->url_focus = false;
	}

	content_rect(gw, &cr);
	if (ev->when - last_click_time <= GetDblTime() &&
	    abs(ev->where.h - last_click_where.h) < DRAG_SLOP &&
	    abs(ev->where.v - last_click_where.v) < DRAG_SLOP)
		click_count++;
	else
		click_count = 1;
	last_click_time = ev->when;
	last_click_where = ev->where;
	if (click_count == 2)
		extra = BROWSER_MOUSE_DOUBLE_CLICK;
	else if (click_count >= 3)
		extra = BROWSER_MOUSE_TRIPLE_CLICK;

	x = local.h - cr.left + gw->sx;
	y = local.v - cr.top + gw->sy;
	browser_window_mouse_click(gw->bw, BROWSER_MOUSE_PRESS_1 | mods, x, y);

	while (StillDown()) {
		mouse_local(gw, &p);
		if (!dragging && (abs(p.h - start.h) > DRAG_SLOP ||
				abs(p.v - start.v) > DRAG_SLOP)) {
			dragging = true;
			browser_window_mouse_click(gw->bw,
				BROWSER_MOUSE_DRAG_1 | mods, x, y);
		}
		if (dragging) {
			x = p.h - cr.left + gw->sx;
			y = p.v - cr.top + gw->sy;
			browser_window_mouse_track(gw->bw, BROWSER_MOUSE_DRAG_ON |
				BROWSER_MOUSE_HOLDING_1 | mods, x, y);
			os9_window_update(gw);
		}
	}

	x = p.h - cr.left + gw->sx;
	y = p.v - cr.top + gw->sy;
	if (dragging)
		browser_window_mouse_track(gw->bw, mods, x, y);
	else
		browser_window_mouse_click(gw->bw,
			BROWSER_MOUSE_CLICK_1 | mods | extra, x, y);
}

void os9_window_click(struct gui_window *gw, EventRecord *ev)
{
	GrafPtr old;
	Point local = ev->where;
	ControlRef c;
	ControlPartCode part;
	Rect cr;

	GetPort(&old);
	SetPortWindowPort(gw->win);
	global_to_local(gw, &local);
	content_rect(gw, &cr);

	c = FindControlUnderMouse(local, gw->win, &part);
	NSLOG(netsurf, INFO, "click %d,%d content %d,%d-%d,%d control %s part %d",
		local.h, local.v, cr.left, cr.top, cr.right, cr.bottom,
		c == NULL ? "none" : c == gw->url ? "url" :
		c == gw->back ? "back" : c == gw->forward ? "forward" :
		c == gw->reload ? "reload" : "scroll", part);
	if (PtInRect(local, &cr)) {
		content_click(gw, ev, local);
	} else if (c != NULL) {
		if (c == gw->url) {
			SetKeyboardFocus(gw->win, gw->url, kControlEditTextPart);
			gw->url_focus = true;
			HandleControlClick(c, local, ev->modifiers, NULL);
		} else if (c == gw->vscroll || c == gw->hscroll) {
			HandleControlClick(c, local, ev->modifiers,
				scroll_action_upp);
		} else if (HandleControlClick(c, local, ev->modifiers, NULL)
				!= kControlNoPart) {
			toolbar_hit(gw, c);
		}
	}
	SetPort(old);
}

uint32_t os9_key_to_ns(EventRecord *ev)
{
	unsigned char ch = (unsigned char)(ev->message & charCodeMask);
	unsigned char code = (unsigned char)((ev->message & keyCodeMask) >> 8);
	bool shift = (ev->modifiers & shiftKey) != 0;

	switch (ch) {
	case 0x1C: return NS_KEY_LEFT;
	case 0x1D: return NS_KEY_RIGHT;
	case 0x1E: return NS_KEY_UP;
	case 0x1F: return NS_KEY_DOWN;
	case 0x08: return NS_KEY_DELETE_LEFT;
	case 0x7F: return NS_KEY_DELETE_RIGHT;
	case 0x03: return NS_KEY_CR;		/* Enter */
	case 0x0D: return NS_KEY_CR;
	case 0x09: return shift ? NS_KEY_SHIFT_TAB : NS_KEY_TAB;
	case 0x01: return NS_KEY_TEXT_START;	/* Home */
	case 0x04: return NS_KEY_TEXT_END;	/* End */
	case 0x0B: return NS_KEY_PAGE_UP;
	case 0x0C: return NS_KEY_PAGE_DOWN;
	case 0x1B: return code == 0x47 ? 0 : NS_KEY_ESCAPE;	/* not Clear */
	}
	if (ch < 0x20)
		return 0;
	return (uint32_t)os9_macroman_to_unicode(ch);
}

void os9_window_key(struct gui_window *gw, EventRecord *ev)
{
	unsigned char ch = (unsigned char)(ev->message & charCodeMask);
	unsigned char code = (unsigned char)((ev->message & keyCodeMask) >> 8);
	uint32_t key;
	Rect cr;
	int page;

	if (gw->url_focus) {
		if (ch == 0x0D || ch == 0x03)
			navigate_url_field(gw);
		else
			HandleControlKey(gw->url, code, ch, ev->modifiers);
		return;
	}

	key = os9_key_to_ns(ev);
	if (key != 0 && browser_window_key_press(gw->bw, key))
		return;

	content_rect(gw, &cr);
	page = cr.bottom - cr.top - 32;
	switch (key) {
	case NS_KEY_UP: scroll_to(gw, gw->sx, gw->sy - 32); break;
	case NS_KEY_DOWN: scroll_to(gw, gw->sx, gw->sy + 32); break;
	case NS_KEY_LEFT: scroll_to(gw, gw->sx - 32, gw->sy); break;
	case NS_KEY_RIGHT: scroll_to(gw, gw->sx + 32, gw->sy); break;
	case NS_KEY_PAGE_UP: scroll_to(gw, gw->sx, gw->sy - page); break;
	case NS_KEY_PAGE_DOWN: scroll_to(gw, gw->sx, gw->sy + page); break;
	case NS_KEY_TEXT_START: scroll_to(gw, 0, 0); break;
	case NS_KEY_TEXT_END: scroll_to(gw, 0, 0x7FFFFFF); break;
	case ' ': scroll_to(gw, gw->sx, gw->sy +
			((ev->modifiers & shiftKey) ? -page : page)); break;
	}
}

/* Edit menu: the address field when it has the focus, else the page */
void os9_window_edit(struct gui_window *gw, enum os9_edit op)
{
	static const uint32_t page_keys[] = {
		[OS9_EDIT_CUT] = NS_KEY_CUT_SELECTION,
		[OS9_EDIT_COPY] = NS_KEY_COPY_SELECTION,
		[OS9_EDIT_PASTE] = NS_KEY_PASTE,
		[OS9_EDIT_CLEAR] = NS_KEY_DELETE_LEFT,
		[OS9_EDIT_SELECT_ALL] = NS_KEY_SELECT_ALL,
	};
	TEHandle te = NULL;
	Size len;
	GrafPtr old;

	if (!gw->url_focus ||
	    GetControlData(gw->url, kControlEditTextPart,
			kControlEditTextTEHandleTag, sizeof(te), &te,
			&len) != noErr || te == NULL) {
		browser_window_key_press(gw->bw, page_keys[op]);
		return;
	}

	GetPort(&old);
	SetPortWindowPort(gw->win);
	switch (op) {
	case OS9_EDIT_CUT:
		TECut(te);
		TEToScrap();
		break;
	case OS9_EDIT_COPY:
		TECopy(te);
		TEToScrap();
		break;
	case OS9_EDIT_PASTE:
		TEFromScrap();
		TEPaste(te);
		break;
	case OS9_EDIT_CLEAR:
		TEDelete(te);
		break;
	case OS9_EDIT_SELECT_ALL:
		TESetSelect(0, 32767, te);
		break;
	}
	Draw1Control(gw->url);
	SetPort(old);
}

void os9_window_resized(struct gui_window *gw)
{
	GrafPtr old;
	Rect pr;

	GetPort(&old);
	SetPortWindowPort(gw->win);
	layout_controls(gw);
	GetPortBounds(GetWindowPort(gw->win), &pr);
	InvalWindowRect(gw->win, &pr);
	SetPort(old);
	browser_window_schedule_reformat(gw->bw);
	update_extent(gw);
}

void os9_window_activate(struct gui_window *gw, bool active)
{
	ControlRef root;
	Rect tb;

	if (GetRootControl(gw->win, &root) == noErr) {
		if (active)
			ActivateControl(root);
		else
			DeactivateControl(root);
	}
	if (active)
		update_buttons(gw);
	SetRect(&tb, -1, -1, 0x7FFF, TOOLBAR_H);
	InvalWindowRect(gw->win, &tb);
	status_rect(gw, &tb);
	InvalWindowRect(gw->win, &tb);
}

void os9_window_close(struct gui_window *gw)
{
	browser_window_destroy(gw->bw);
}

void os9_window_open_location(struct gui_window *gw)
{
	SelectWindow(gw->win);
	SetKeyboardFocus(gw->win, gw->url, kControlEditTextPart);
	gw->url_focus = true;
	SetControlData(gw->url, kControlEditTextPart,
		kControlEditTextSelectionTag, sizeof(ControlEditTextSelectionRec),
		&(ControlEditTextSelectionRec){ 0, 32767 });
	Draw1Control(gw->url);
}

void os9_window_mouse_track(void)
{
	struct gui_window *gw = os9_window_front();
	GrafPtr old;
	Point p;
	Rect cr;

	if (gw == NULL)
		return;
	GetPort(&old);
	SetPortWindowPort(gw->win);
	mouse_local(gw, &p);
	content_rect(gw, &cr);
	if (PtInRect(p, &cr))
		browser_window_mouse_track(gw->bw, 0,
			p.h - cr.left + gw->sx, p.v - cr.top + gw->sy);
	else
		SetThemeCursor(kThemeArrowCursor);
	SetPort(old);
}

/* core interface */

static struct gui_window *gui_window_create(struct browser_window *bw,
		struct gui_window *existing, gui_window_create_flags flags)
{
	static int cascade;
	struct gui_window *gw;
	ControlRef root;
	Rect bounds, r;
	BitMap screen;
	Str255 s;

	(void)existing;
	(void)flags;
	gw = calloc(1, sizeof(*gw));
	if (gw == NULL)
		return NULL;
	gw->bw = bw;

	if (scroll_action_upp == NULL)
		scroll_action_upp = NewControlActionUPP(scroll_action);

	GetQDGlobalsScreenBits(&screen);
	bounds = screen.bounds;
	bounds.top += GetMBarHeight() + 24 + cascade * 20;
	bounds.left += 8 + cascade * 20;
	bounds.right -= 8;
	bounds.bottom -= 8;
	if (bounds.right - bounds.left > 1024)
		bounds.right = bounds.left + 1024;
	cascade = (cascade + 1) % 6;

	if (CreateNewWindow(kDocumentWindowClass,
			kWindowStandardDocumentAttributes, &bounds,
			&gw->win) != noErr) {
		free(gw);
		return NULL;
	}
	SetPortWindowPort(gw->win);
	CreateRootControl(gw->win, &root);

	SetRect(&r, 8, 7, 62, 27);
	set_pstr(s, "Back");
	gw->back = NewControl(gw->win, &r, s, true, 0, 0, 1,
		kControlPushButtonProc, 0);
	SetRect(&r, 70, 7, 134, 27);
	set_pstr(s, "Forward");
	gw->forward = NewControl(gw->win, &r, s, true, 0, 0, 1,
		kControlPushButtonProc, 0);
	SetRect(&r, 142, 7, 200, 27);
	set_pstr(s, "Reload");
	gw->reload = NewControl(gw->win, &r, s, true, 0, 0, 1,
		kControlPushButtonProc, 0);
	SetRect(&r, 214, 9, 600, 25);
	gw->url = NewControl(gw->win, &r, "\p", true, 0, 0, 0,
		kControlEditTextProc, 0);
	SetRect(&r, 0, 0, 16, 16);
	gw->vscroll = NewControl(gw->win, &r, "\p", true, 0, 0, 0,
		kControlScrollBarLiveProc, 0);
	gw->hscroll = NewControl(gw->win, &r, "\p", true, 0, 0, 0,
		kControlScrollBarLiveProc, 0);
	layout_controls(gw);
	update_buttons(gw);
	update_extent(gw);

	gw->next = window_list;
	window_list = gw;
	ShowWindow(gw->win);
	SelectWindow(gw->win);
	return gw;
}

static void gui_window_destroy(struct gui_window *gw)
{
	struct gui_window **pg;

	for (pg = &window_list; *pg != NULL; pg = &(*pg)->next) {
		if (*pg == gw) {
			*pg = gw->next;
			break;
		}
	}
	if (gw->off != NULL)
		DisposeGWorld(gw->off);
	DisposeWindow(gw->win);
	free(gw);
}

static nserror gui_window_invalidate(struct gui_window *gw,
		const struct rect *rect)
{
	invalidate_content(gw, rect);
	return NSERROR_OK;
}

static bool gui_window_get_scroll(struct gui_window *gw, int *sx, int *sy)
{
	*sx = gw->sx;
	*sy = gw->sy;
	return true;
}

static nserror gui_window_set_scroll(struct gui_window *gw,
		const struct rect *rect)
{
	update_extent(gw);
	scroll_to(gw, rect->x0, rect->y0);
	return NSERROR_OK;
}

static nserror gui_window_get_dimensions(struct gui_window *gw,
		int *width, int *height)
{
	Rect cr;

	content_rect(gw, &cr);
	*width = cr.right - cr.left;
	*height = cr.bottom - cr.top;
	return NSERROR_OK;
}

static nserror gui_window_event(struct gui_window *gw,
		enum gui_window_event event)
{
	switch (event) {
	case GW_EVENT_UPDATE_EXTENT:
		update_extent(gw);
		break;
	case GW_EVENT_REMOVE_CARET:
		if (gw->caret_h > 0) {
			struct rect r = { gw->caret_x, gw->caret_y,
				gw->caret_x + 1, gw->caret_y + gw->caret_h };
			gw->caret_h = 0;
			invalidate_content(gw, &r);
		}
		break;
	case GW_EVENT_START_THROBBER:
		gw->loading = true;
		update_buttons(gw);
		break;
	case GW_EVENT_STOP_THROBBER:
		gw->loading = false;
		update_buttons(gw);
		break;
	case GW_EVENT_NEW_CONTENT:
		gw->sx = gw->sy = 0;
		update_extent(gw);
		update_buttons(gw);
		invalidate_content(gw, NULL);
		break;
	default:
		break;
	}
	return NSERROR_OK;
}

static void gui_window_set_title(struct gui_window *gw, const char *title)
{
	Str255 s;

	set_pstr(s, title);
	SetWTitle(gw->win, s);
}

static nserror gui_window_set_url(struct gui_window *gw, nsurl *url)
{
	const char *u = nsurl_access(url);
	size_t n = strlen(u);
	char *mr = malloc(n + 1);

	if (mr == NULL)
		return NSERROR_NOMEM;
	n = os9_utf8_to_macroman(u, n, mr, NULL);
	SetControlData(gw->url, kControlEditTextPart, kControlEditTextTextTag,
		(Size)n, mr);
	free(mr);
	if (!gw->url_focus) {
		GrafPtr old;
		GetPort(&old);
		SetPortWindowPort(gw->win);
		Draw1Control(gw->url);
		SetPort(old);
	}
	return NSERROR_OK;
}

static void gui_window_set_pointer(struct gui_window *gw,
		enum gui_pointer_shape shape)
{
	(void)gw;
	switch (shape) {
	case GUI_POINTER_POINT:
		SetThemeCursor(kThemePointingHandCursor);
		break;
	case GUI_POINTER_CARET:
		SetThemeCursor(kThemeIBeamCursor);
		break;
	case GUI_POINTER_WAIT:
	case GUI_POINTER_PROGRESS:
		SetThemeCursor(kThemeWatchCursor);
		break;
	case GUI_POINTER_CROSS:
		SetThemeCursor(kThemeCrossCursor);
		break;
	case GUI_POINTER_MOVE:
		SetThemeCursor(kThemeOpenHandCursor);
		break;
	default:
		SetThemeCursor(kThemeArrowCursor);
		break;
	}
}

static void gui_window_place_caret(struct gui_window *gw, int x, int y,
		int height, const struct rect *clip)
{
	struct rect r;

	(void)clip;
	gui_window_event(gw, GW_EVENT_REMOVE_CARET);
	gw->caret_x = x;
	gw->caret_y = y;
	gw->caret_h = height;
	r.x0 = x;
	r.y0 = y;
	r.x1 = x + 1;
	r.y1 = y + height;
	invalidate_content(gw, &r);
}

static void gui_window_set_status(struct gui_window *gw, const char *text)
{
	GrafPtr old;
	Str255 s;

	set_pstr(s, text != NULL ? text : "");
	if (memcmp(s, gw->status, s[0] + 1) == 0)
		return;
	memcpy(gw->status, s, s[0] + 1);
	GetPort(&old);
	SetPortWindowPort(gw->win);
	draw_status(gw);
	SetPort(old);
}

void os9_window_status(struct gui_window *gw, const char *text)
{
	gui_window_set_status(gw, text);
}

/* Pop up the options of a <select> at the mouse */
static void gui_window_select_menu(struct gui_window *gw,
		struct form_control *control)
{
	struct form_option *opt;
	MenuRef menu;
	Str255 s;
	Point where;
	short item = 0, checked = 1, count = 0;
	long choice;

	(void)gw;
	menu = NewMenu(SELECT_MENU_ID, "\p");
	if (menu == NULL)
		return;
	while ((opt = form_select_get_option(control, count)) != NULL &&
			count < 500) {
		set_pstr(s, opt->text != NULL ? opt->text : "");
		if (s[0] == 0) {
			s[0] = 1;
			s[1] = ' ';
		}
		/* add a placeholder, then set the text: no metacharacters */
		AppendMenu(menu, "\px");
		SetMenuItemText(menu, (short)(count + 1), s);
		if (opt->selected) {
			CheckMenuItem(menu, (short)(count + 1), true);
			if (item == 0)
				checked = (short)(count + 1);
			item = 1;
		}
		count++;
	}
	if (count == 0) {
		DisposeMenu(menu);
		return;
	}
	InsertMenu(menu, -1);
	GetGlobalMouse(&where);
	choice = PopUpMenuSelect(menu, where.v, where.h, checked);
	DeleteMenu(SELECT_MENU_ID);
	DisposeMenu(menu);
	if (HiWord(choice) != 0 && LoWord(choice) > 0)
		form_select_process_selection(control, LoWord(choice) - 1);
}

static struct gui_window_table window_table = {
	.create = gui_window_create,
	.destroy = gui_window_destroy,
	.invalidate = gui_window_invalidate,
	.get_scroll = gui_window_get_scroll,
	.set_scroll = gui_window_set_scroll,
	.get_dimensions = gui_window_get_dimensions,
	.event = gui_window_event,
	.set_title = gui_window_set_title,
	.set_url = gui_window_set_url,
	.set_pointer = gui_window_set_pointer,
	.set_status = gui_window_set_status,
	.create_form_select_menu = gui_window_select_menu,
	.place_caret = gui_window_place_caret,
};

struct gui_window_table *os9_window_table = &window_table;
