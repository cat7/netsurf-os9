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
 * Downloads: Navigation Services save dialog, File Manager writes,
 * file type and creator from Internet Config. Other URL schemes go to
 * the Internet Config helper.
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "utils/errors.h"
#include "utils/log.h"
#include "utils/nsurl.h"
#include "netsurf/download.h"
#include "desktop/download.h"

#include "os9/os9.h"

#include <Navigation.h>
#include <InternetConfig.h>

struct gui_download_window {
	download_context *ctx;
	FSSpec spec;
	short ref;
	unsigned long long written;
};

static ICInstance ic;
static bool ic_ok;

static bool ic_start(void)
{
	if (!ic_ok)
		ic_ok = ICStart(&ic, 'NSos') == noErr;
	return ic_ok;
}

void os9_ic_stop(void)
{
	if (ic_ok)
		ICStop(ic);
	ic_ok = false;
}

/* Mac Roman file name, at most 31 characters, no colons */
static void file_name(const char *utf8, Str255 out)
{
	size_t n = strlen(utf8), i;
	char *mr = malloc(n + 1);

	out[0] = 0;
	if (mr == NULL)
		return;
	n = os9_utf8_to_macroman(utf8, n, mr, NULL);
	if (n > 31) {
		/* keep the extension */
		const char *dot = memchr(mr + n - 6, '.', 6);
		size_t ext = dot != NULL ? (size_t)(mr + n - dot) : 0;
		memmove(mr + 31 - ext, mr + n - ext, ext);
		n = 31;
	}
	for (i = 0; i < n; i++)
		out[i + 1] = mr[i] == ':' ? '-' : mr[i];
	out[0] = (unsigned char)n;
	if (n == 0) {
		memcpy(out + 1, "download", 8);
		out[0] = 8;
	}
	free(mr);
}

/* Used when Internet Config has no mapping for the extension */
static const struct {
	const char *ext;
	OSType type, creator;
} known[] = {
	{ ".sit", 'SIT!', 'SITx' }, { ".sitx", 'SITX', 'SITx' },
	{ ".hqx", 'TEXT', 'SITx' }, { ".bin", 'BINA', 'SITx' },
	{ ".cpt", 'PACT', 'SITx' }, { ".sea", 'APPL', '\?\?\?\?' },
	{ ".zip", 'ZIP ', 'SITx' }, { ".gz", 'Gzip', 'SITx' },
	{ ".tar", 'TARF', 'SITx' }, { ".img", 'rohd', 'ddsk' },
	{ ".dsk", 'dImg', 'dCpy' }, { ".smi", 'APPL', 'oneb' },
	{ ".iso", 'rodh', 'ddsk' }, { ".toast", 'CDr3', 'TOAS' },
	{ ".txt", 'TEXT', 'ttxt' }, { ".pdf", 'PDF ', 'CARO' },
	{ ".gif", 'GIFf', 'ogle' }, { ".jpg", 'JPEG', 'ogle' },
	{ ".jpeg", 'JPEG', 'ogle' }, { ".png", 'PNGf', 'ogle' },
	{ ".html", 'TEXT', 'NSos' }, { ".htm", 'TEXT', 'NSos' },
	{ ".mp3", 'MPG3', 'TVOD' }, { ".mov", 'MooV', 'TVOD' },
};

static bool ext_is(ConstStr255Param name, const char *ext)
{
	size_t n = strlen(ext), i;

	if (name[0] < n)
		return false;
	for (i = 0; i < n; i++) {
		char c = (char)name[name[0] - n + 1 + i];
		if (c >= 'A' && c <= 'Z')
			c += 'a' - 'A';
		if (c != ext[i])
			return false;
	}
	return true;
}

static void file_type(ConstStr255Param name, const char *mime,
		OSType *type, OSType *creator)
{
	ICMapEntry entry;
	OSStatus err = -1;
	size_t i;

	*type = 'BINA';
	*creator = '\?\?\?\?';
	if (ic_start())
		err = ICMapFilename(ic, name, &entry);
	if (err == noErr && entry.fileType != 0) {
		*type = entry.fileType;
		*creator = entry.fileCreator;
	} else {
		for (i = 0; i < sizeof(known) / sizeof(known[0]); i++) {
			if (ext_is(name, known[i].ext)) {
				*type = known[i].type;
				*creator = known[i].creator;
				break;
			}
		}
		if (i == sizeof(known) / sizeof(known[0]) && mime != NULL &&
		    strncmp(mime, "text/", 5) == 0) {
			*type = 'TEXT';
			*creator = 'ttxt';
		}
	}
	NSLOG(netsurf, INFO, "download: %.*s mime %s ic %d -> %.4s/%.4s",
		name[0], (const char *)name + 1, mime ? mime : "-", (int)err,
		(const char *)type, (const char *)creator);
}

/* Keep windows drawn behind the dialog */
static pascal void nav_event(NavEventCallbackMessage msg,
		NavCBRecPtr params, void *ud)
{
	(void)ud;
	if (msg == kNavCBEvent &&
	    params->eventData.eventDataParms.event->what == updateEvt)
		os9_dispatch_event(params->eventData.eventDataParms.event);
}

static struct gui_download_window *download_create(download_context *ctx,
		struct gui_window *parent)
{
	struct gui_download_window *dw;
	NavDialogOptions opts;
	NavReplyRecord reply;
	NavEventUPP upp;
	OSType type, creator;
	AEKeyword key;
	DescType got;
	Size size;
	OSErr err;

	(void)parent;
	dw = calloc(1, sizeof(*dw));
	if (dw == NULL)
		return NULL;
	dw->ctx = ctx;

	NavGetDefaultDialogOptions(&opts);
	file_name(download_context_get_filename(ctx), opts.savedFileName);
	opts.dialogOptionFlags |= kNavNoTypePopup;
	opts.dialogOptionFlags &= ~kNavAllowStationery;
	file_type(opts.savedFileName, download_context_get_mime_type(ctx),
		&type, &creator);

	upp = NewNavEventUPP(nav_event);
	err = NavPutFile(NULL, &reply, &opts, upp, type, creator, NULL);
	DisposeNavEventUPP(upp);
	if (err != noErr || !reply.validRecord) {
		if (err == noErr)
			NavDisposeReply(&reply);
		free(dw);
		return NULL;
	}

	err = AEGetNthPtr(&reply.selection, 1, typeFSS, &key, &got,
		&dw->spec, sizeof(dw->spec), &size);
	if (err == noErr) {
		/* the name may have changed in the dialog */
		file_type(dw->spec.name, download_context_get_mime_type(ctx),
			&type, &creator);
		if (reply.replacing)
			FSpDelete(&dw->spec);
		err = FSpCreate(&dw->spec, creator, type, reply.keyScript);
		if (err == noErr)
			err = FSpOpenDF(&dw->spec, fsRdWrPerm, &dw->ref);
		if (err == noErr)
			NavCompleteSave(&reply, kNavTranslateInPlace);
	}
	NavDisposeReply(&reply);
	if (err != noErr) {
		NSLOG(netsurf, WARNING, "download: save failed %d", err);
		free(dw);
		return NULL;
	}
	return dw;
}

static nserror download_data(struct gui_download_window *dw,
		const char *data, unsigned int size)
{
	long n = size;

	if (FSWrite(dw->ref, &n, data) != noErr || n != (long)size)
		return NSERROR_SAVE_FAILED;
	dw->written += size;
	return NSERROR_OK;
}

static void download_error(struct gui_download_window *dw, const char *msg)
{
	NSLOG(netsurf, WARNING, "download: %s", msg != NULL ? msg : "error");
	FSClose(dw->ref);
	FSpDelete(&dw->spec);
	free(dw);
}

static void download_done(struct gui_download_window *dw)
{
	FSClose(dw->ref);
	NSLOG(netsurf, INFO, "download: %llu bytes", dw->written);
	free(dw);
}

static struct gui_download_table download_table = {
	.create = download_create,
	.data = download_data,
	.error = download_error,
	.done = download_done,
};

struct gui_download_table *os9_download_table = &download_table;

/* mailto:, news:, ftp: and other schemes NetSurf cannot fetch */
nserror os9_launch_url(struct nsurl *url)
{
	const char *s = nsurl_access(url);
	long start = 0, end = (long)strlen(s);
	OSStatus err = -1;

	if (ic_start())
		err = ICLaunchURL(ic, "\p", (Ptr)s, end, &start, &end);
	if (err != noErr) {
		NSLOG(netsurf, WARNING, "launch %s failed %d", s, (int)err);
		return NSERROR_NO_FETCH_HANDLER;
	}
	return NSERROR_OK;
}
