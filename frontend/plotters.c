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
 * Plotters: draw into the current QuickDraw port.
 *
 * Coordinates arrive in port coordinates; the window sets the port,
 * origin and outer clip before calling into the core.
 */

#include <stdlib.h>
#include <math.h>

#include "utils/errors.h"
#include "netsurf/plotters.h"
#include "netsurf/plot_style.h"

#include "os9/os9.h"
#include "os9/bitmap.h"

/* Outer clip (window content area), set by the window before redraw */
Rect os9_plot_outer_clip;

static void set_colour(colour c, bool fore)
{
	RGBColor rgb;

	rgb.red = (unsigned short)((c & 0xFF) * 0x101);
	rgb.green = (unsigned short)(((c >> 8) & 0xFF) * 0x101);
	rgb.blue = (unsigned short)(((c >> 16) & 0xFF) * 0x101);
	if (fore)
		RGBForeColor(&rgb);
	else
		RGBBackColor(&rgb);
}

static void set_pen(const plot_style_t *style)
{
	short w = (short)plot_style_fixed_to_int(style->stroke_width);

	if (w < 1)
		w = 1;
	PenNormal();
	PenSize(w, w);
	set_colour(style->stroke_colour, true);
}

static nserror plot_clip(const struct redraw_context *ctx,
		const struct rect *clip)
{
	Rect r;

	(void)ctx;
	SetRect(&r, clip->x0, clip->y0, clip->x1, clip->y1);
	SectRect(&r, &os9_plot_outer_clip, &r);
	ClipRect(&r);
	return NSERROR_OK;
}

static nserror plot_arc(const struct redraw_context *ctx,
		const plot_style_t *style, int x, int y, int radius,
		int angle1, int angle2)
{
	Rect r;
	short start, extent;

	(void)ctx;
	SetRect(&r, x - radius, y - radius, x + radius, y + radius);
	/* NetSurf: degrees anticlockwise from 3 o'clock;
	 * QuickDraw: degrees clockwise from 12 o'clock */
	start = (short)(90 - angle2);
	extent = (short)(angle2 - angle1);
	if (extent < 0)
		extent += 360;
	set_pen(style);
	FrameArc(&r, start, extent);
	return NSERROR_OK;
}

static nserror plot_disc(const struct redraw_context *ctx,
		const plot_style_t *style, int x, int y, int radius)
{
	Rect r;

	(void)ctx;
	SetRect(&r, x - radius, y - radius, x + radius, y + radius);
	if (style->fill_type != PLOT_OP_TYPE_NONE) {
		set_colour(style->fill_colour, true);
		PaintOval(&r);
	}
	if (style->stroke_type != PLOT_OP_TYPE_NONE) {
		set_pen(style);
		FrameOval(&r);
	}
	return NSERROR_OK;
}

static nserror plot_line(const struct redraw_context *ctx,
		const plot_style_t *style, const struct rect *line)
{
	short w;

	(void)ctx;
	set_pen(style);
	/* QuickDraw's pen hangs below and right of the line */
	w = (short)plot_style_fixed_to_int(style->stroke_width) / 2;
	MoveTo(line->x0 - w, line->y0 - w);
	LineTo(line->x1 - w, line->y1 - w);
	return NSERROR_OK;
}

static nserror plot_rectangle(const struct redraw_context *ctx,
		const plot_style_t *style, const struct rect *rect)
{
	Rect r;

	(void)ctx;
	SetRect(&r, rect->x0, rect->y0, rect->x1, rect->y1);
	if (style->fill_type != PLOT_OP_TYPE_NONE) {
		set_colour(style->fill_colour, true);
		PaintRect(&r);
	}
	if (style->stroke_type != PLOT_OP_TYPE_NONE) {
		set_pen(style);
		FrameRect(&r);
	}
	return NSERROR_OK;
}

static nserror plot_polygon(const struct redraw_context *ctx,
		const plot_style_t *style, const int *p, unsigned int n)
{
	PolyHandle poly;
	unsigned int i;

	(void)ctx;
	if (n < 2)
		return NSERROR_OK;
	poly = OpenPoly();
	MoveTo(p[0], p[1]);
	for (i = 1; i < n; i++)
		LineTo(p[i * 2], p[i * 2 + 1]);
	LineTo(p[0], p[1]);
	ClosePoly();
	if (style->fill_type != PLOT_OP_TYPE_NONE) {
		set_colour(style->fill_colour, true);
		PaintPoly(poly);
	}
	if (style->stroke_type != PLOT_OP_TYPE_NONE) {
		set_pen(style);
		FramePoly(poly);
	}
	KillPoly(poly);
	return NSERROR_OK;
}

static void path_point(const float t[6], float x, float y, short *ox, short *oy)
{
	*ox = (short)lroundf(t[0] * x + t[2] * y + t[4]);
	*oy = (short)lroundf(t[1] * x + t[3] * y + t[5]);
}

static nserror plot_path(const struct redraw_context *ctx,
		const plot_style_t *style, const float *p, unsigned int n,
		const float transform[6])
{
	PolyHandle poly;
	unsigned int i = 0;
	float cx = 0, cy = 0, sx = 0, sy = 0;
	short px, py;
	bool open = false;

	(void)ctx;
	poly = OpenPoly();
	while (i < n) {
		switch ((int)p[i]) {
		case PLOTTER_PATH_MOVE:
			cx = sx = p[i + 1];
			cy = sy = p[i + 2];
			path_point(transform, cx, cy, &px, &py);
			MoveTo(px, py);
			open = true;
			i += 3;
			break;
		case PLOTTER_PATH_LINE:
			cx = p[i + 1];
			cy = p[i + 2];
			path_point(transform, cx, cy, &px, &py);
			LineTo(px, py);
			i += 3;
			break;
		case PLOTTER_PATH_BEZIER: {
			int s;
			for (s = 1; s <= 8; s++) {
				float t = s / 8.0f, u = 1 - t;
				float bx = u*u*u*cx + 3*u*u*t*p[i+1] +
					3*u*t*t*p[i+3] + t*t*t*p[i+5];
				float by = u*u*u*cy + 3*u*u*t*p[i+2] +
					3*u*t*t*p[i+4] + t*t*t*p[i+6];
				path_point(transform, bx, by, &px, &py);
				LineTo(px, py);
			}
			cx = p[i + 5];
			cy = p[i + 6];
			i += 7;
			break;
		}
		case PLOTTER_PATH_CLOSE:
			if (open) {
				path_point(transform, sx, sy, &px, &py);
				LineTo(px, py);
			}
			i += 1;
			break;
		default:
			i = n;
			break;
		}
	}
	ClosePoly();
	if (style->fill_type != PLOT_OP_TYPE_NONE && style->fill_colour != NS_TRANSPARENT) {
		set_colour(style->fill_colour, true);
		PaintPoly(poly);
	}
	if (style->stroke_type != PLOT_OP_TYPE_NONE && style->stroke_colour != NS_TRANSPARENT) {
		set_pen(style);
		FramePoly(poly);
	}
	KillPoly(poly);
	return NSERROR_OK;
}

/* Blend a translucent bitmap into the current 32-bit port, scaling to dst
 * (nearest neighbour). Returns false if the port is not 32-bit. */
static bool blend_bitmap(struct bitmap *b, const Rect *dst)
{
	CGrafPtr port;
	GDHandle dev;
	PixMapHandle pm;
	RgnHandle clip_rgn;
	Rect clip, bounds, r;
	unsigned char *base, *d;
	const unsigned char *s, *srow;
	long rowbytes;
	int dw = dst->right - dst->left, dh = dst->bottom - dst->top;
	int x, y, sx, sy, a, i;

	GetGWorld(&port, &dev);
	pm = GetPortPixMap(port);
	if (GetPixDepth(pm) != 32)
		return false;

	clip_rgn = NewRgn();
	GetPortClipRegion(port, clip_rgn);
	GetRegionBounds(clip_rgn, &clip);
	DisposeRgn(clip_rgn);
	GetPixBounds(pm, &bounds);
	SectRect(dst, &clip, &r);
	SectRect(&r, &bounds, &r);
	if (EmptyRect(&r))
		return true;

	base = (unsigned char *)GetPixBaseAddr(pm);
	rowbytes = GetPixRowBytes(pm);
	for (y = r.top; y < r.bottom; y++) {
		sy = (int)((long)(y - dst->top) * b->height / dh);
		srow = b->pixels + (size_t)sy * b->rowstride;
		d = base + (long)(y - bounds.top) * rowbytes +
			(long)(r.left - bounds.left) * 4;
		for (x = r.left; x < r.right; x++, d += 4) {
			sx = (int)((long)(x - dst->left) * b->width / dw);
			s = srow + sx * 4;
			a = s[0];
			if (a == 0)
				continue;
			if (a == 255) {
				d[1] = s[1];
				d[2] = s[2];
				d[3] = s[3];
				continue;
			}
			for (i = 1; i < 4; i++)
				d[i] = (unsigned char)((s[i] * a +
					d[i] * (255 - a) + 127) / 255);
		}
	}
	return true;
}

static void draw_bitmap(struct bitmap *b, const Rect *dst)
{
	CGrafPtr port;
	GDHandle dev;
	RGBColor black = { 0, 0, 0 }, white = { 0xFFFF, 0xFFFF, 0xFFFF };
	Rect src;

	if (dst->right <= dst->left || dst->bottom <= dst->top)
		return;
	if (!b->opaque && blend_bitmap(b, dst))
		return;
	GetGWorld(&port, &dev);
	RGBForeColor(&black);
	RGBBackColor(&white);
	SetRect(&src, 0, 0, b->width, b->height);
	CopyBits(GetPortBitMapForCopyBits(b->world),
		GetPortBitMapForCopyBits(port),
		&src, dst, srcCopy, NULL);
}

static nserror plot_bitmap(const struct redraw_context *ctx,
		struct bitmap *bitmap, int x, int y, int width, int height,
		colour bg, bitmap_flags_t flags)
{
	Rect dst, clip;
	RgnHandle cr;
	int x0, y0, x1, y1, tx, ty;

	(void)ctx;
	(void)bg;
	if (width <= 0 || height <= 0)
		return NSERROR_OK;

	if (!(flags & (BITMAPF_REPEAT_X | BITMAPF_REPEAT_Y))) {
		SetRect(&dst, x, y, x + width, y + height);
		draw_bitmap(bitmap, &dst);
		return NSERROR_OK;
	}

	/* tile within the current clip */
	cr = NewRgn();
	GetClip(cr);
	GetRegionBounds(cr, &clip);
	DisposeRgn(cr);
	x0 = x; x1 = x + width;
	y0 = y; y1 = y + height;
	if (flags & BITMAPF_REPEAT_X) {
		while (x0 > clip.left) x0 -= width;
		while (x0 + width <= clip.left) x0 += width;
		x1 = clip.right;
	}
	if (flags & BITMAPF_REPEAT_Y) {
		while (y0 > clip.top) y0 -= height;
		while (y0 + height <= clip.top) y0 += height;
		y1 = clip.bottom;
	}
	for (ty = y0; ty < y1; ty += height) {
		for (tx = x0; tx < x1; tx += width) {
			SetRect(&dst, tx, ty, tx + width, ty + height);
			draw_bitmap(bitmap, &dst);
		}
	}
	return NSERROR_OK;
}

static nserror plot_text(const struct redraw_context *ctx,
		const struct plot_font_style *fstyle, int x, int y,
		const char *text, size_t length)
{
	char *mr;
	size_t n;

	(void)ctx;
	mr = malloc(length + 1);
	if (mr == NULL)
		return NSERROR_NOMEM;
	n = os9_utf8_to_macroman(text, length, mr, NULL);
	os9_font_set(fstyle);
	set_colour(fstyle->foreground, true);
	MoveTo(x, y);
	DrawText(mr, 0, (short)(n > 32000 ? 32000 : n));
	free(mr);
	return NSERROR_OK;
}

const struct plotter_table os9_plotters = {
	.clip = plot_clip,
	.arc = plot_arc,
	.disc = plot_disc,
	.line = plot_line,
	.rectangle = plot_rectangle,
	.polygon = plot_polygon,
	.path = plot_path,
	.bitmap = plot_bitmap,
	.text = plot_text,
	.option_knockout = true,
};
