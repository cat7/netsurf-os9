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
 * Generic core window: a scrolling document window the core draws into
 * (bookmarks, later history and cookies).
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "utils/errors.h"
#include "netsurf/types.h"
#include "netsurf/mouse.h"
#include "netsurf/keypress.h"
#include "netsurf/plotters.h"
#include "netsurf/core_window.h"

#include "os9/os9.h"
extern Rect os9_plot_outer_clip;

#define SCROLL_W 15
#define LINE 16
#define DRAG_SLOP 4

struct os9_corewindow {
	WindowRef win;
	ControlRef vscroll, hscroll;
	GWorldPtr off;
	int sx, sy, ext_w, ext_h;
	const struct os9_corewindow_ops *ops;
	void *pw;
	struct os9_corewindow *next;
};

static struct os9_corewindow *cw_list;
static ControlActionUPP action_upp;

struct os9_corewindow *os9_corewindow_from_ref(WindowRef w)
{
	struct os9_corewindow *cw;

	for (cw = cw_list; cw != NULL; cw = cw->next)
		if (cw->win == w)
			return cw;
	return NULL;
}

void *os9_corewindow_pw(struct os9_corewindow *cw)
{
	return cw->pw;
}

static void content_rect(struct os9_corewindow *cw, Rect *r)
{
	Rect pr;

	GetPortBounds(GetWindowPort(cw->win), &pr);
	SetRect(r, pr.left, pr.top, pr.right - SCROLL_W + 1,
		pr.bottom - SCROLL_W + 1);
}

static void layout(struct os9_corewindow *cw)
{
	Rect pr, cr;
	int max;

	GetPortBounds(GetWindowPort(cw->win), &pr);
	content_rect(cw, &cr);
	MoveControl(cw->vscroll, pr.right - SCROLL_W, pr.top - 1);
	SizeControl(cw->vscroll, SCROLL_W + 1,
		pr.bottom - pr.top - SCROLL_W + 2);
	MoveControl(cw->hscroll, pr.left - 1, pr.bottom - SCROLL_W);
	SizeControl(cw->hscroll, pr.right - pr.left - SCROLL_W + 2,
		SCROLL_W + 1);

	max = cw->ext_h - (cr.bottom - cr.top);
	if (max < 0)
		max = 0;
	if (cw->sy > max)
		cw->sy = max;
	SetControl32BitMaximum(cw->vscroll, max);
	SetControl32BitValue(cw->vscroll, cw->sy);
	SetControlViewSize(cw->vscroll, cr.bottom - cr.top);
	max = cw->ext_w - (cr.right - cr.left);
	if (max < 0)
		max = 0;
	if (cw->sx > max)
		cw->sx = max;
	SetControl32BitMaximum(cw->hscroll, max);
	SetControl32BitValue(cw->hscroll, cw->sx);
	SetControlViewSize(cw->hscroll, cr.right - cr.left);
}

static void inval(struct os9_corewindow *cw, const Rect *r)
{
	GrafPtr old;

	GetPort(&old);
	SetPortWindowPort(cw->win);
	InvalWindowRect(cw->win, r);
	SetPort(old);
}

static void scroll_to(struct os9_corewindow *cw, int x, int y)
{
	Rect cr;

	if (x > GetControl32BitMaximum(cw->hscroll))
		x = GetControl32BitMaximum(cw->hscroll);
	if (y > GetControl32BitMaximum(cw->vscroll))
		y = GetControl32BitMaximum(cw->vscroll);
	if (x < 0)
		x = 0;
	if (y < 0)
		y = 0;
	if (x == cw->sx && y == cw->sy)
		return;
	cw->sx = x;
	cw->sy = y;
	SetControl32BitValue(cw->hscroll, x);
	SetControl32BitValue(cw->vscroll, y);
	content_rect(cw, &cr);
	inval(cw, &cr);
	os9_corewindow_update(cw);
}

static pascal void action(ControlRef c, ControlPartCode part)
{
	struct os9_corewindow *cw = os9_corewindow_from_ref(GetControlOwner(c));
	SInt32 v, page;

	if (cw == NULL || part == kControlNoPart)
		return;
	v = GetControl32BitValue(c);
	page = GetControlViewSize(c) - LINE;
	if (page < LINE)
		page = LINE;
	switch (part) {
	case kControlUpButtonPart: v -= LINE; break;
	case kControlDownButtonPart: v += LINE; break;
	case kControlPageUpPart: v -= page; break;
	case kControlPageDownPart: v += page; break;
	default: break;
	}
	if (c == cw->vscroll)
		scroll_to(cw, cw->sx, (int)v);
	else
		scroll_to(cw, (int)v, cw->sy);
}

/* core_window_table */

static nserror cw_invalidate(struct core_window *ccw, const struct rect *r)
{
	struct os9_corewindow *cw = (struct os9_corewindow *)ccw;
	Rect cr, wr;

	content_rect(cw, &cr);
	if (r == NULL) {
		wr = cr;
	} else {
		long x0 = r->x0 - cw->sx, y0 = r->y0 - cw->sy;
		long x1 = r->x1 - cw->sx, y1 = r->y1 - cw->sy;
		if (x1 <= cr.left || y1 <= cr.top || x0 >= cr.right ||
		    y0 >= cr.bottom)
			return NSERROR_OK;
		SetRect(&wr, x0 < cr.left ? cr.left : (short)x0,
			y0 < cr.top ? cr.top : (short)y0,
			x1 > cr.right ? cr.right : (short)x1,
			y1 > cr.bottom ? cr.bottom : (short)y1);
	}
	inval(cw, &wr);
	return NSERROR_OK;
}

static nserror cw_set_extent(struct core_window *ccw, int w, int h)
{
	struct os9_corewindow *cw = (struct os9_corewindow *)ccw;

	if (w >= 0)
		cw->ext_w = w;
	if (h >= 0)
		cw->ext_h = h;
	layout(cw);
	return NSERROR_OK;
}

static nserror cw_set_scroll(struct core_window *ccw, int x, int y)
{
	scroll_to((struct os9_corewindow *)ccw, x, y);
	return NSERROR_OK;
}

static nserror cw_get_scroll(const struct core_window *ccw, int *x, int *y)
{
	const struct os9_corewindow *cw = (const struct os9_corewindow *)ccw;

	*x = cw->sx;
	*y = cw->sy;
	return NSERROR_OK;
}

static nserror cw_get_dimensions(const struct core_window *ccw,
		int *w, int *h)
{
	Rect cr;

	content_rect((struct os9_corewindow *)ccw, &cr);
	*w = cr.right - cr.left;
	*h = cr.bottom - cr.top;
	return NSERROR_OK;
}

static nserror cw_drag_status(struct core_window *ccw,
		core_window_drag_status ds)
{
	(void)ccw;
	(void)ds;
	return NSERROR_OK;
}

static struct core_window_table cw_table = {
	.invalidate = cw_invalidate,
	.set_extent = cw_set_extent,
	.set_scroll = cw_set_scroll,
	.get_scroll = cw_get_scroll,
	.get_dimensions = cw_get_dimensions,
	.drag_status = cw_drag_status,
};

struct core_window_table *os9_core_window_table = &cw_table;

/* window handling */

struct os9_corewindow *os9_corewindow_create(const char *title,
		short width, short height,
		const struct os9_corewindow_ops *ops, void *pw)
{
	struct os9_corewindow *cw = calloc(1, sizeof(*cw));
	BitMap screen;
	Rect bounds, r;
	ControlRef root;
	Str255 s;
	size_t n;

	if (cw == NULL)
		return NULL;
	GetQDGlobalsScreenBits(&screen);
	SetRect(&bounds, 0, 0, width, height);
	OffsetRect(&bounds, screen.bounds.right - width - 16,
		GetMBarHeight() + 40);
	if (CreateNewWindow(kDocumentWindowClass,
			kWindowStandardDocumentAttributes, &bounds,
			&cw->win) != noErr) {
		free(cw);
		return NULL;
	}
	n = strlen(title);
	if (n > 255)
		n = 255;
	s[0] = (unsigned char)n;
	memcpy(s + 1, title, n);
	SetWTitle(cw->win, s);
	SetPortWindowPort(cw->win);
	CreateRootControl(cw->win, &root);
	if (action_upp == NULL)
		action_upp = NewControlActionUPP(action);
	SetRect(&r, 0, 0, 16, 16);
	cw->vscroll = NewControl(cw->win, &r, "\p", true, 0, 0, 0,
		kControlScrollBarLiveProc, 0);
	cw->hscroll = NewControl(cw->win, &r, "\p", true, 0, 0, 0,
		kControlScrollBarLiveProc, 0);
	cw->ops = ops;
	cw->pw = pw;
	layout(cw);
	cw->next = cw_list;
	cw_list = cw;
	ShowWindow(cw->win);
	SelectWindow(cw->win);
	return cw;
}

void os9_corewindow_destroy(struct os9_corewindow *cw)
{
	struct os9_corewindow **p;

	for (p = &cw_list; *p != NULL; p = &(*p)->next) {
		if (*p == cw) {
			*p = cw->next;
			break;
		}
	}
	if (cw->off != NULL)
		DisposeGWorld(cw->off);
	DisposeWindow(cw->win);
	free(cw);
}

void os9_corewindow_select(struct os9_corewindow *cw)
{
	SelectWindow(cw->win);
}

void os9_corewindow_update(struct os9_corewindow *cw)
{
	struct redraw_context ctx = {
		.interactive = true,
		.background_images = true,
		.plot = &os9_plotters,
	};
	CGrafPtr old_port;
	GDHandle old_dev;
	PixMapHandle pm;
	RgnHandle vis = NewRgn();
	struct rect clip;
	Rect cr, gr, src, dst;
	RGBColor black = { 0, 0, 0 }, white = { 0xFFFF, 0xFFFF, 0xFFFF };

	GetPort((GrafPtr *)&old_port);
	SetPortWindowPort(cw->win);
	BeginUpdate(cw->win);
	GetPortVisibleRegion(GetWindowPort(cw->win), vis);
	GetRegionBounds(vis, &dst);
	DisposeRgn(vis);
	DrawControls(cw->win);
	DrawGrowIcon(cw->win);

	content_rect(cw, &cr);
	SectRect(&dst, &cr, &dst);
	gr = cr;
	OffsetRect(&gr, -cr.left, -cr.top);
	if (cw->off == NULL) {
		if (NewGWorld(&cw->off, 32, &gr, NULL, NULL, 0) != noErr)
			cw->off = NULL;
	} else {
		Rect ob;
		GetPortBounds(cw->off, &ob);
		if (ob.right != gr.right || ob.bottom != gr.bottom)
			UpdateGWorld(&cw->off, 32, &gr, NULL, NULL, 0);
	}
	if (cw->off == NULL || EmptyRect(&dst)) {
		EndUpdate(cw->win);
		SetPort((GrafPtr)old_port);
		return;
	}
	src = dst;
	OffsetRect(&src, -cr.left, -cr.top);

	GetGWorld(&old_port, &old_dev);
	pm = GetGWorldPixMap(cw->off);
	LockPixels(pm);
	SetGWorld(cw->off, NULL);
	ClipRect(&src);
	RGBBackColor(&white);
	EraseRect(&src);
	os9_plot_outer_clip = src;
	clip.x0 = src.left + cw->sx;
	clip.y0 = src.top + cw->sy;
	clip.x1 = src.right + cw->sx;
	clip.y1 = src.bottom + cw->sy;
	cw->ops->redraw(cw, -cw->sx, -cw->sy, &clip, &ctx);
	GetPortBounds(cw->off, &gr);
	ClipRect(&gr);
	SetGWorld(old_port, old_dev);

	SetPortWindowPort(cw->win);
	RGBForeColor(&black);
	RGBBackColor(&white);
	CopyBits(GetPortBitMapForCopyBits(cw->off),
		GetPortBitMapForCopyBits(GetWindowPort(cw->win)),
		&src, &dst, srcCopy, NULL);
	UnlockPixels(pm);
	EndUpdate(cw->win);
	SetPort((GrafPtr)old_port);
}

static void mouse_local(struct os9_corewindow *cw, Point *p)
{
	Rect wb;

	GetGlobalMouse(p);
	GetWindowBounds(cw->win, kWindowContentRgn, &wb);
	p->h -= wb.left;
	p->v -= wb.top;
}

static browser_mouse_state mods_of(EventModifiers m)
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

void os9_corewindow_click(struct os9_corewindow *cw, EventRecord *ev)
{
	static UInt32 last_when;
	static Point last_where;
	GrafPtr old;
	Point p, start;
	Rect cr, wb;
	ControlRef c;
	ControlPartCode part;
	browser_mouse_state mods = mods_of(ev->modifiers), extra = 0;
	bool dragging = false;
	int x, y;

	GetPort(&old);
	SetPortWindowPort(cw->win);
	GetWindowBounds(cw->win, kWindowContentRgn, &wb);
	p = ev->where;
	p.h -= wb.left;
	p.v -= wb.top;
	start = p;
	content_rect(cw, &cr);

	if (!PtInRect(p, &cr)) {
		c = FindControlUnderMouse(p, cw->win, &part);
		if (c == cw->vscroll || c == cw->hscroll)
			HandleControlClick(c, p, ev->modifiers, action_upp);
		SetPort(old);
		return;
	}

	if (ev->when - last_when <= GetDblTime() &&
	    abs(ev->where.h - last_where.h) < DRAG_SLOP &&
	    abs(ev->where.v - last_where.v) < DRAG_SLOP)
		extra = BROWSER_MOUSE_DOUBLE_CLICK;
	last_when = ev->when;
	last_where = ev->where;

	x = p.h - cr.left + cw->sx;
	y = p.v - cr.top + cw->sy;
	cw->ops->mouse(cw, BROWSER_MOUSE_PRESS_1 | mods, x, y);
	os9_corewindow_update(cw);
	while (StillDown()) {
		mouse_local(cw, &p);
		if (!dragging && (abs(p.h - start.h) > DRAG_SLOP ||
				abs(p.v - start.v) > DRAG_SLOP)) {
			dragging = true;
			cw->ops->mouse(cw, BROWSER_MOUSE_DRAG_1 | mods, x, y);
		}
		if (dragging) {
			cw->ops->mouse(cw, BROWSER_MOUSE_DRAG_ON |
				BROWSER_MOUSE_HOLDING_1 | mods,
				p.h - cr.left + cw->sx, p.v - cr.top + cw->sy);
			os9_corewindow_update(cw);
		}
	}
	x = p.h - cr.left + cw->sx;
	y = p.v - cr.top + cw->sy;
	if (dragging)
		cw->ops->mouse(cw, mods, x, y);
	else
		cw->ops->mouse(cw, BROWSER_MOUSE_CLICK_1 | mods | extra, x, y);
	os9_corewindow_update(cw);
	SetPort(old);
}

void os9_corewindow_key(struct os9_corewindow *cw, EventRecord *ev)
{
	uint32_t key = os9_key_to_ns(ev);
	Rect cr;
	int page;

	if (key == 0)
		return;
	if (cw->ops->key(cw, key)) {
		os9_corewindow_update(cw);
		return;
	}
	content_rect(cw, &cr);
	page = cr.bottom - cr.top - LINE;
	switch (key) {
	case NS_KEY_UP: scroll_to(cw, cw->sx, cw->sy - LINE); break;
	case NS_KEY_DOWN: scroll_to(cw, cw->sx, cw->sy + LINE); break;
	case NS_KEY_PAGE_UP: scroll_to(cw, cw->sx, cw->sy - page); break;
	case NS_KEY_PAGE_DOWN: scroll_to(cw, cw->sx, cw->sy + page); break;
	case NS_KEY_TEXT_START: scroll_to(cw, 0, 0); break;
	case NS_KEY_TEXT_END: scroll_to(cw, 0, 0x7FFFFFF); break;
	}
}

void os9_corewindow_resized(struct os9_corewindow *cw)
{
	Rect pr;

	layout(cw);
	GetPortBounds(GetWindowPort(cw->win), &pr);
	inval(cw, &pr);
}

void os9_corewindow_activate(struct os9_corewindow *cw, bool on)
{
	if (on) {
		ActivateControl(cw->vscroll);
		ActivateControl(cw->hscroll);
	} else {
		DeactivateControl(cw->vscroll);
		DeactivateControl(cw->hscroll);
	}
	DrawGrowIcon(cw->win);
}

void os9_corewindow_close(struct os9_corewindow *cw)
{
	cw->ops->close(cw);
}
