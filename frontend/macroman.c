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
 * Conversion between UTF-8 and Mac Roman, for QuickDraw text.
 */

#include <stdint.h>
#include <stddef.h>

#include "os9/os9.h"

/* Unicode code points of Mac Roman 0x80-0xFF */
static const uint16_t macroman_hi[128] = {
	0x00C4, 0x00C5, 0x00C7, 0x00C9, 0x00D1, 0x00D6, 0x00DC, 0x00E1,
	0x00E0, 0x00E2, 0x00E4, 0x00E3, 0x00E5, 0x00E7, 0x00E9, 0x00E8,
	0x00EA, 0x00EB, 0x00ED, 0x00EC, 0x00EE, 0x00EF, 0x00F1, 0x00F3,
	0x00F2, 0x00F4, 0x00F6, 0x00F5, 0x00FA, 0x00F9, 0x00FB, 0x00FC,
	0x2020, 0x00B0, 0x00A2, 0x00A3, 0x00A7, 0x2022, 0x00B6, 0x00DF,
	0x00AE, 0x00A9, 0x2122, 0x00B4, 0x00A8, 0x2260, 0x00C6, 0x00D8,
	0x221E, 0x00B1, 0x2264, 0x2265, 0x00A5, 0x00B5, 0x2202, 0x2211,
	0x220F, 0x03C0, 0x222B, 0x00AA, 0x00BA, 0x03A9, 0x00E6, 0x00F8,
	0x00BF, 0x00A1, 0x00AC, 0x221A, 0x0192, 0x2248, 0x2206, 0x00AB,
	0x00BB, 0x2026, 0x00A0, 0x00C0, 0x00C3, 0x00D5, 0x0152, 0x0153,
	0x2013, 0x2014, 0x201C, 0x201D, 0x2018, 0x2019, 0x00F7, 0x25CA,
	0x00FF, 0x0178, 0x2044, 0x20AC, 0x2039, 0x203A, 0xFB01, 0xFB02,
	0x2021, 0x00B7, 0x201A, 0x201E, 0x2030, 0x00C2, 0x00CA, 0x00C1,
	0x00CB, 0x00C8, 0x00CD, 0x00CE, 0x00CF, 0x00CC, 0x00D3, 0x00D4,
	0xF8FF, 0x00D2, 0x00DA, 0x00DB, 0x00D9, 0x0131, 0x02C6, 0x02DC,
	0x00AF, 0x02D8, 0x02D9, 0x02DA, 0x00B8, 0x02DD, 0x02DB, 0x02C7
};

static unsigned char unicode_to_macroman(uint32_t c)
{
	int i;

	if (c < 0x80)
		return (unsigned char)c;
	for (i = 0; i < 128; i++)
		if (macroman_hi[i] == c)
			return (unsigned char)(0x80 + i);
	switch (c) {
	case 0x2010: case 0x2011: case 0x2012: case 0x2212:
		return '-';
	case 0x2002: case 0x2003: case 0x2009: case 0x200A: case 0x202F:
		return ' ';
	case 0x200B: case 0x200C: case 0x200D: case 0xFEFF: case 0x00AD:
		return 0;	/* invisible: dropped */
	}
	return '?';
}

/* Decode one UTF-8 sequence; returns its length (at least 1). */
static size_t utf8_decode(const unsigned char *s, size_t len, uint32_t *c)
{
	size_t n, i;

	if (s[0] < 0x80) { *c = s[0]; return 1; }
	if ((s[0] & 0xE0) == 0xC0) { *c = s[0] & 0x1F; n = 2; }
	else if ((s[0] & 0xF0) == 0xE0) { *c = s[0] & 0x0F; n = 3; }
	else if ((s[0] & 0xF8) == 0xF0) { *c = s[0] & 0x07; n = 4; }
	else { *c = 0xFFFD; return 1; }
	if (n > len) { *c = 0xFFFD; return len; }
	for (i = 1; i < n; i++) {
		if ((s[i] & 0xC0) != 0x80) { *c = 0xFFFD; return i; }
		*c = (*c << 6) | (s[i] & 0x3F);
	}
	return n;
}

size_t os9_utf8_to_macroman(const char *s, size_t len, char *out,
		size_t *offsets)
{
	const unsigned char *u = (const unsigned char *)s;
	size_t i = 0, n = 0, l;
	uint32_t c;
	unsigned char m;

	while (i < len) {
		l = utf8_decode(u + i, len - i, &c);
		m = unicode_to_macroman(c);
		if (m != 0 || c == 0) {
			if (offsets != NULL)
				offsets[n] = i;
			out[n++] = (char)m;
		}
		i += l;
	}
	if (offsets != NULL)
		offsets[n] = len;
	return n;
}

size_t os9_macroman_to_utf8(const char *s, size_t len, char *out)
{
	const unsigned char *m = (const unsigned char *)s;
	size_t i, n = 0;
	uint32_t c;

	for (i = 0; i < len; i++) {
		c = m[i] < 0x80 ? m[i] : macroman_hi[m[i] - 0x80];
		if (c < 0x80) {
			out[n++] = (char)c;
		} else if (c < 0x800) {
			out[n++] = (char)(0xC0 | (c >> 6));
			out[n++] = (char)(0x80 | (c & 0x3F));
		} else {
			out[n++] = (char)(0xE0 | (c >> 12));
			out[n++] = (char)(0x80 | ((c >> 6) & 0x3F));
			out[n++] = (char)(0x80 | (c & 0x3F));
		}
	}
	return n;
}

unsigned long os9_macroman_to_unicode(unsigned char c)
{
	return c < 0x80 ? c : macroman_hi[c - 0x80];
}
