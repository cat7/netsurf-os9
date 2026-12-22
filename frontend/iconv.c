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
 * iconv implemented with the Text Encoding Converter.
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "utils/log.h"
#include "os9/os9.h"
#include <iconv.h>

struct os9_iconv {
	TECObjectRef tec;	/* NULL: same encoding, copy */
};

/* IANA name to Pascal string, without any //TRANSLIT or //IGNORE suffix */
static void name_pstr(const char *name, Str255 out)
{
	size_t n = 0;

	while (name[n] != '\0' && name[n] != '/' && n < 255) {
		out[n + 1] = (unsigned char)name[n];
		n++;
	}
	out[0] = (unsigned char)n;
}

iconv_t iconv_open(const char *tocode, const char *fromcode)
{
	struct os9_iconv *cd;
	TextEncoding to, from;
	Str255 tn, fn;

	name_pstr(tocode, tn);
	name_pstr(fromcode, fn);
	if (TECGetTextEncodingFromInternetName(&to, tn) != noErr ||
	    TECGetTextEncodingFromInternetName(&from, fn) != noErr) {
		NSLOG(netsurf, INFO, "unknown encoding %s or %s", fromcode, tocode);
		errno = EINVAL;
		return (iconv_t)-1;
	}
	cd = malloc(sizeof(*cd));
	if (cd == NULL) {
		errno = ENOMEM;
		return (iconv_t)-1;
	}
	cd->tec = NULL;
	if (to == from)
		return cd;	/* TEC has no identity converter */
	if (TECCreateConverter(&cd->tec, from, to) != noErr) {
		NSLOG(netsurf, INFO, "no converter %s -> %s", fromcode, tocode);
		free(cd);
		errno = EINVAL;
		return (iconv_t)-1;
	}
	return cd;
}

size_t iconv(iconv_t vcd, char **inbuf, size_t *inbytesleft,
		char **outbuf, size_t *outbytesleft)
{
	struct os9_iconv *cd = vcd;
	ByteCount in_read = 0, out_len = 0;
	OSStatus err;

	if (cd == NULL || cd == (iconv_t)-1) {
		errno = EBADF;
		return (size_t)-1;
	}

	if (cd->tec == NULL) {
		size_t n;

		if (inbuf == NULL || *inbuf == NULL)
			return 0;
		n = *inbytesleft < *outbytesleft ? *inbytesleft : *outbytesleft;
		memcpy(*outbuf, *inbuf, n);
		*inbuf += n;
		*inbytesleft -= n;
		*outbuf += n;
		*outbytesleft -= n;
		if (*inbytesleft != 0) {
			errno = E2BIG;
			return (size_t)-1;
		}
		return 0;
	}

	if (inbuf == NULL || *inbuf == NULL) {
		/* reset, flushing any pending output */
		if (outbuf != NULL && *outbuf != NULL) {
			TECFlushText(cd->tec, (TextPtr)*outbuf,
					*outbytesleft, &out_len);
			*outbuf += out_len;
			*outbytesleft -= out_len;
		}
		return 0;
	}

	err = TECConvertText(cd->tec, (ConstTextPtr)*inbuf, *inbytesleft,
			&in_read, (TextPtr)*outbuf, *outbytesleft, &out_len);
	*inbuf += in_read;
	*inbytesleft -= in_read;
	*outbuf += out_len;
	*outbytesleft -= out_len;

	if (err == noErr || err == kTECUsedFallbacksStatus) {
		if (*inbytesleft == 0) {
			TECFlushText(cd->tec, (TextPtr)*outbuf,
					*outbytesleft, &out_len);
			*outbuf += out_len;
			*outbytesleft -= out_len;
		}
		return 0;
	}
	if (err == kTECOutputBufferFullStatus)
		errno = E2BIG;
	else if (err == kTECPartialCharErr)
		errno = EINVAL;
	else
		errno = EILSEQ;
	return (size_t)-1;
}

int iconv_close(iconv_t vcd)
{
	struct os9_iconv *cd = vcd;

	if (cd == NULL || cd == (iconv_t)-1)
		return -1;
	if (cd->tec != NULL)
		TECDisposeConverter(cd->tec);
	free(cd);
	return 0;
}
