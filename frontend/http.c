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
 * http and https fetcher on Open Transport, with TLS from macTLS.
 *
 * One connection per fetch ("Connection: close"). The response is
 * parsed incrementally: status line, headers, then a body delimited
 * by Content-Length, chunked encoding or connection close, inflated
 * when the server used gzip or deflate.
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <zlib.h>

#include <libwapcaplet/libwapcaplet.h>

#include "utils/errors.h"
#include "utils/log.h"
#include "utils/messages.h"
#include "utils/nsoption.h"
#include "utils/nsurl.h"
#include "utils/useragent.h"
#include "utils/http/response-codes.h"
#include "content/fetch.h"
#include "content/fetchers.h"
#include "content/urldb.h"

#include "os9/os9.h"

#ifndef __RETRO68__
#define __RETRO68__ 1	/* selects the Mac OS paths in macTLS */
#endif
#include "macTLS/ostls_async.h"

void OSTLS_LoadSeed(void);
void OSTLS_SaveSeed(void);

#define IDLE_TIMEOUT_TICKS (60 * 60)
#define POLL_BUDGET 65536		/* bytes per fetch per poll */
#define READ_CHUNK 4096

OTClientContextPtr g_ostls_ot_context = NULL;

enum http_state {
	HS_CONNECTING,		/* until the request is written */
	HS_STATUS,		/* reading the status line */
	HS_HEADERS,
	HS_BODY,
	HS_DONE
};

enum chunk_state {
	CS_SIZE,		/* reading a chunk-size line */
	CS_DATA,
	CS_DATA_END,		/* CRLF after chunk data */
	CS_TRAILER,		/* trailer lines until an empty one */
	CS_DONE
};

struct http_fetch {
	struct http_fetch *next;
	struct fetch *fetch_handle;
	nsurl *url;
	bool https;
	bool only_2xx;
	bool post;
	bool aborted;
	bool locked;
	bool started;
	OSErr start_err;		/* macTLS error from New/Start */
	int last_state;			/* last logged OSTLSState */

	char host[256];
	unsigned short port;
	char *request;
	size_t request_len, request_sent;
	OSTLSConnection *conn;
	UInt32 last_activity;

	enum http_state state;
	char line[8192];		/* current status or header line */
	size_t line_len;
	long code;
	char *location;
	char *realm;
	bool chunked;
	bool no_body;
	long content_length;		/* -1: unknown */
	long body_received;
	enum chunk_state cstate;
	unsigned long chunk_left;

	bool inflating;
	bool inflate_raw_tried;
	bool inflate_started;
	z_stream z;
};

static struct http_fetch *fetch_list;

/* Growable string for building the request */
struct buf {
	char *data;
	size_t len, cap;
	bool failed;
};

static void buf_add(struct buf *b, const void *data, size_t len)
{
	if (b->failed)
		return;
	if (b->len + len + 1 > b->cap) {
		size_t cap = (b->cap + len + 1) * 2;
		char *n = realloc(b->data, cap);
		if (n == NULL) {
			b->failed = true;
			return;
		}
		b->data = n;
		b->cap = cap;
	}
	memcpy(b->data + b->len, data, len);
	b->len += len;
	b->data[b->len] = '\0';
}

static void buf_str(struct buf *b, const char *s)
{
	buf_add(b, s, strlen(s));
}

static void buf_line(struct buf *b, const char *name, const char *value)
{
	buf_str(b, name);
	buf_str(b, ": ");
	buf_str(b, value);
	buf_str(b, "\r\n");
}

/* Append the contents of a local file to b */
static void buf_file(struct buf *b, const char *path)
{
	char chunk[4096];
	size_t n;
	FILE *f = fopen(path, "rb");

	if (f == NULL)
		return;
	while ((n = fread(chunk, 1, sizeof(chunk), f)) > 0)
		buf_add(b, chunk, n);
	fclose(f);
}

static void build_multipart(struct buf *body, const char *boundary,
		const struct fetch_multipart_data *md)
{
	for (; md != NULL; md = md->next) {
		buf_str(body, "--");
		buf_str(body, boundary);
		buf_str(body, "\r\nContent-Disposition: form-data; name=\"");
		buf_str(body, md->name);
		buf_str(body, "\"");
		if (md->file) {
			buf_str(body, "; filename=\"");
			buf_str(body, md->value);
			buf_str(body, "\"\r\nContent-Type: application/octet-stream\r\n\r\n");
			if (md->rawfile != NULL)
				buf_file(body, md->rawfile);
		} else {
			buf_str(body, "\r\n\r\n");
			buf_str(body, md->value);
		}
		buf_str(body, "\r\n");
	}
	buf_str(body, "--");
	buf_str(body, boundary);
	buf_str(body, "--\r\n");
}

static bool build_request(struct http_fetch *f, const char *post_urlenc,
		const struct fetch_multipart_data *post_multipart,
		const char **headers)
{
	struct buf req = { 0 }, body = { 0 };
	char *target = NULL, *cookie, tmp[300];
	const char *lang = nsoption_charp(accept_language);
	char boundary[48];
	size_t len;
	int i;

	if (nsurl_get(f->url, NSURL_PATH | NSURL_QUERY, &target, &len) !=
			NSERROR_OK)
		return false;

	buf_str(&req, f->post ? "POST " : "GET ");
	buf_str(&req, target[0] != '\0' ? target : "/");
	buf_str(&req, " HTTP/1.1\r\n");
	free(target);

	if ((f->https && f->port != 443) || (!f->https && f->port != 80))
		snprintf(tmp, sizeof(tmp), "%s:%u", f->host, f->port);
	else
		snprintf(tmp, sizeof(tmp), "%s", f->host);
	buf_line(&req, "Host", tmp);
	buf_line(&req, "User-Agent", user_agent_string());
	buf_line(&req, "Accept", "*/*");
	buf_line(&req, "Accept-Encoding", "gzip, deflate");
	snprintf(tmp, sizeof(tmp), "%s, *;q=0.1",
		(lang != NULL && lang[0] != '\0') ? lang : "en");
	buf_line(&req, "Accept-Language", tmp);
	buf_line(&req, "Connection", "close");

	cookie = urldb_get_cookie(f->url, true);
	if (cookie != NULL) {
		buf_line(&req, "Cookie", cookie);
		free(cookie);
	}

	for (i = 0; headers != NULL && headers[i] != NULL; i++) {
		buf_str(&req, headers[i]);
		buf_str(&req, "\r\n");
	}

	if (post_urlenc != NULL) {
		buf_line(&req, "Content-Type",
			"application/x-www-form-urlencoded");
		buf_str(&body, post_urlenc);
	} else if (post_multipart != NULL) {
		snprintf(boundary, sizeof(boundary),
			"----NetSurfOS9%08lx%08lx",
			(unsigned long)TickCount(), (unsigned long)(uintptr_t)f);
		snprintf(tmp, sizeof(tmp), "multipart/form-data; boundary=%s",
			boundary);
		buf_line(&req, "Content-Type", tmp);
		build_multipart(&body, boundary, post_multipart);
	}
	if (f->post) {
		snprintf(tmp, sizeof(tmp), "%lu", (unsigned long)body.len);
		buf_line(&req, "Content-Length", tmp);
	}
	buf_str(&req, "\r\n");
	if (body.len > 0)
		buf_add(&req, body.data, body.len);
	free(body.data);

	if (req.failed) {
		free(req.data);
		return false;
	}
	f->request = req.data;
	f->request_len = req.len;
	return true;
}

/* core interface */

static bool http_initialise(lwc_string *scheme)
{
	(void)scheme;
	return true;
}

static void http_finalise(lwc_string *scheme)
{
	(void)scheme;
}

static bool http_acceptable(const nsurl *url)
{
	(void)url;
	return true;
}

static void *http_setup(struct fetch *parent_fetch, nsurl *url,
		bool only_2xx, bool downgrade_tls, const char *post_urlenc,
		const struct fetch_multipart_data *post_multipart,
		const char **headers)
{
	struct http_fetch *f;
	lwc_string *scheme, *host, *port;

	(void)downgrade_tls;
	f = calloc(1, sizeof(*f));
	if (f == NULL)
		return NULL;
	f->fetch_handle = parent_fetch;
	f->url = nsurl_ref(url);
	f->only_2xx = only_2xx;
	f->post = (post_urlenc != NULL || post_multipart != NULL);
	f->content_length = -1;

	scheme = nsurl_get_component(url, NSURL_SCHEME);
	f->https = (scheme != NULL && lwc_string_length(scheme) == 5);
	if (scheme != NULL)
		lwc_string_unref(scheme);
	f->port = f->https ? 443 : 80;

	host = nsurl_get_component(url, NSURL_HOST);
	if (host == NULL || lwc_string_length(host) >= sizeof(f->host)) {
		if (host != NULL)
			lwc_string_unref(host);
		nsurl_unref(f->url);
		free(f);
		return NULL;
	}
	memcpy(f->host, lwc_string_data(host), lwc_string_length(host));
	f->host[lwc_string_length(host)] = '\0';
	lwc_string_unref(host);

	port = nsurl_get_component(url, NSURL_PORT);
	if (port != NULL) {
		f->port = (unsigned short)atoi(lwc_string_data(port));
		lwc_string_unref(port);
	}

	if (!build_request(f, post_urlenc, post_multipart, headers)) {
		nsurl_unref(f->url);
		free(f);
		return NULL;
	}
	return f;
}

static bool http_start(void *vf)
{
	struct http_fetch *f = vf;
	OSTLSConfig cfg;

	if (g_ostls_ot_context == NULL)
		f->start_err = kOSTLSAsync_OTConfigFail;

	memset(&cfg, 0, sizeof(cfg));
	cfg.host = f->host;
	cfg.server_name = f->host;
	cfg.port = f->port;
	cfg.plain = !f->https;
	cfg.user_refcon = f;
	/* a failure is reported by the first poll; returning false would
	 * make the core retry the fetch for ever */
	if (f->start_err == noErr)
		f->start_err = OSTLS_New(&f->conn, &cfg);
	if (f->start_err == noErr)
		f->start_err = OSTLS_Start(f->conn);
	if (f->start_err != noErr)
		NSLOG(netsurf, INFO, "%s: macTLS start failed: %d",
			nsurl_access(f->url), f->start_err);
	f->started = true;
	f->last_activity = TickCount();
	f->next = fetch_list;
	fetch_list = f;
	return true;
}

static void http_abort(void *vf)
{
	((struct http_fetch *)vf)->aborted = true;
}

static void http_free(void *vf)
{
	struct http_fetch *f = vf;
	struct http_fetch **pf;

	for (pf = &fetch_list; *pf != NULL; pf = &(*pf)->next) {
		if (*pf == f) {
			*pf = f->next;
			break;
		}
	}
	if (f->conn != NULL)
		OSTLS_Dispose(f->conn);
	if (f->inflate_started)
		inflateEnd(&f->z);
	nsurl_unref(f->url);
	free(f->request);
	free(f->location);
	free(f->realm);
	free(f);
}

/* Callbacks may abort the fetch; check f->aborted after each one. */
static void send_msg(struct http_fetch *f, fetch_msg *msg)
{
	f->locked = true;
	fetch_send_callback(msg, f->fetch_handle);
	f->locked = false;
}

static void send_error(struct http_fetch *f, const char *error)
{
	fetch_msg msg;

	msg.type = FETCH_ERROR;
	msg.data.error = error;
	send_msg(f, &msg);
	f->state = HS_DONE;
}

static void send_data(struct http_fetch *f, const uint8_t *data, size_t len)
{
	fetch_msg msg;

	if (len == 0 || f->aborted)
		return;
	msg.type = FETCH_DATA;
	msg.data.header_or_data.buf = data;
	msg.data.header_or_data.len = len;
	send_msg(f, &msg);
}

/* Deliver body bytes, inflating when the content is compressed. */
static void deliver_body(struct http_fetch *f, const uint8_t *data, size_t len)
{
	uint8_t out[8192];
	int ret;

	if (!f->inflating) {
		send_data(f, data, len);
		return;
	}

	f->z.next_in = (Bytef *)data;
	f->z.avail_in = (uInt)len;
	while (f->z.avail_in > 0 && !f->aborted) {
		f->z.next_out = out;
		f->z.avail_out = sizeof(out);
		ret = inflate(&f->z, Z_NO_FLUSH);
		if (ret == Z_DATA_ERROR && !f->inflate_raw_tried &&
				f->z.total_out == 0) {
			/* "deflate" sent without the zlib wrapper */
			f->inflate_raw_tried = true;
			inflateEnd(&f->z);
			memset(&f->z, 0, sizeof(f->z));
			inflateInit2(&f->z, -15);
			f->z.next_in = (Bytef *)data;
			f->z.avail_in = (uInt)len;
			continue;
		}
		send_data(f, out, sizeof(out) - f->z.avail_out);
		if (ret == Z_STREAM_END || (ret != Z_OK && ret != Z_BUF_ERROR))
			break;
	}
}

/* Returns true if the fetch is finished by these headers. */
static bool process_headers(struct http_fetch *f)
{
	fetch_msg msg;

	if (f->code == HTTP_RESPONSE_NOT_MODIFIED && !f->post) {
		msg.type = FETCH_NOTMODIFIED;
		send_msg(f, &msg);
		return true;
	}
	if (HTTP_RESPONSE_IS_3XX(f->code) && f->location != NULL) {
		msg.type = FETCH_REDIRECT;
		msg.data.redirect = f->location;
		send_msg(f, &msg);
		return true;
	}
	if (f->code == HTTP_RESPONSE_UNAUTHORIZED) {
		msg.type = FETCH_AUTH;
		msg.data.auth.realm = f->realm;
		send_msg(f, &msg);
		return true;
	}
	if (f->only_2xx && !HTTP_RESPONSE_IS_2XX(f->code)) {
		send_error(f, messages_get("Not2xx"));
		return true;
	}
	return f->aborted;
}

static void header_line(struct http_fetch *f, char *line, size_t len)
{
	fetch_msg msg;
	char *v;

	/* the core expects the line with its CRLF */
	msg.type = FETCH_HEADER;
	msg.data.header_or_data.buf = (const uint8_t *)line;
	msg.data.header_or_data.len = len + 2;
	line[len] = '\r';
	line[len + 1] = '\n';
	send_msg(f, &msg);
	line[len] = '\0';

	v = strchr(line, ':');
	if (v == NULL)
		return;
	*v++ = '\0';
	while (*v == ' ' || *v == '\t')
		v++;

	if (strcasecmp(line, "Location") == 0) {
		free(f->location);
		f->location = strdup(v);
	} else if (strcasecmp(line, "Content-Length") == 0) {
		f->content_length = atol(v);
	} else if (strcasecmp(line, "Transfer-Encoding") == 0) {
		if (strstr(v, "chunked") != NULL || strstr(v, "Chunked") != NULL)
			f->chunked = true;
	} else if (strcasecmp(line, "Content-Encoding") == 0) {
		if (strcasecmp(v, "gzip") == 0 || strcasecmp(v, "x-gzip") == 0 ||
				strcasecmp(v, "deflate") == 0) {
			memset(&f->z, 0, sizeof(f->z));
			if (inflateInit2(&f->z, 15 + 32) == Z_OK) {
				f->inflating = true;
				f->inflate_started = true;
			}
		}
	} else if (strcasecmp(line, "WWW-Authenticate") == 0) {
		char *r = strstr(v, "realm=\"");
		if (r != NULL) {
			char *e;
			r += 7;
			e = strchr(r, '"');
			if (e != NULL) {
				free(f->realm);
				f->realm = strndup(r, (size_t)(e - r));
			}
		}
	} else if (strcasecmp(line, "Set-Cookie") == 0) {
		fetch_set_cookie(f->fetch_handle, v);
	}
}

/* A complete status or header line is in f->line. */
static void handle_line(struct http_fetch *f)
{
	size_t len = f->line_len;

	f->line_len = 0;
	if (len > 0 && f->line[len - 1] == '\r')
		len--;
	f->line[len] = '\0';

	if (f->state == HS_STATUS) {
		const char *p = strchr(f->line, ' ');
		if (strncmp(f->line, "HTTP/", 5) != 0 || p == NULL) {
			send_error(f, "Invalid response from server");
			return;
		}
		f->code = strtol(p + 1, NULL, 10);
		NSLOG(netsurf, INFO, "%s: HTTP %ld", nsurl_access(f->url),
			f->code);
		if (f->code >= 200)
			fetch_set_http_code(f->fetch_handle, f->code);
		f->state = HS_HEADERS;
		return;
	}

	if (len > 0) {
		header_line(f, f->line, len);
		return;
	}

	/* end of headers */
	if (f->code >= 100 && f->code < 200) {
		f->state = HS_STATUS;	/* interim response */
		return;
	}
	if (process_headers(f)) {
		f->state = HS_DONE;
		return;
	}
	f->no_body = (f->code == 204 || f->code == 304);
	f->state = HS_BODY;
	f->cstate = CS_SIZE;
}

static bool body_complete(struct http_fetch *f)
{
	if (f->no_body)
		return true;
	if (f->chunked)
		return f->cstate == CS_DONE;
	return f->content_length >= 0 &&
		f->body_received >= f->content_length;
}

/* Feed received bytes through the response parser. */
static void consume(struct http_fetch *f, const uint8_t *data, size_t len)
{
	size_t i = 0, n;

	while (i < len && !f->aborted && f->state != HS_DONE) {
		if (f->state == HS_STATUS || f->state == HS_HEADERS ||
		    (f->state == HS_BODY && f->chunked &&
		     (f->cstate == CS_SIZE || f->cstate == CS_DATA_END ||
		      f->cstate == CS_TRAILER))) {
			/* line oriented */
			uint8_t c = data[i++];
			if (f->line_len < sizeof(f->line) - 3)
				f->line[f->line_len++] = (char)c;
			if (c != '\n')
				continue;
			f->line_len--;	/* drop LF */
			if (f->state != HS_BODY) {
				handle_line(f);
				continue;
			}
			if (f->line_len > 0 && f->line[f->line_len - 1] == '\r')
				f->line_len--;
			f->line[f->line_len] = '\0';
			if (f->cstate == CS_SIZE) {
				f->chunk_left = strtoul(f->line, NULL, 16);
				f->cstate = f->chunk_left > 0 ? CS_DATA : CS_TRAILER;
			} else if (f->cstate == CS_DATA_END) {
				f->cstate = CS_SIZE;
			} else if (f->line_len == 0) {
				f->cstate = CS_DONE;
			}
			f->line_len = 0;
			continue;
		}

		/* body data */
		n = len - i;
		if (f->chunked) {
			if (n > f->chunk_left)
				n = f->chunk_left;
			f->chunk_left -= n;
			if (f->chunk_left == 0)
				f->cstate = CS_DATA_END;
		} else if (f->content_length >= 0 &&
				(long)n > f->content_length - f->body_received) {
			n = (size_t)(f->content_length - f->body_received);
		}
		f->body_received += (long)n;
		if (!f->no_body)
			deliver_body(f, data + i, n);
		i += n;
		if (body_complete(f))
			break;
	}
}

static void finish(struct http_fetch *f)
{
	fetch_msg msg;

	if (f->aborted || f->state == HS_DONE)
		return;
	if (f->state == HS_BODY) {
		msg.type = FETCH_FINISHED;
		send_msg(f, &msg);
		f->state = HS_DONE;
	} else {
		send_error(f, "The server closed the connection without "
			"sending a response.");
	}
}

static void connection_failed(struct http_fetch *f)
{
	OSTLSDiagnostics d;
	char text[160];

	OSTLS_GetDiagnostics(f->conn, &d);
	NSLOG(netsurf, INFO, "%s: macTLS err %d OT %ld TLS %d state %d",
		nsurl_access(f->url), d.os_err, (long)d.ot_err, d.br_err,
		d.state);

	if (f->state == HS_BODY && !f->chunked && f->content_length < 0) {
		finish(f);	/* body delimited by the connection */
		return;
	}
	if (d.br_err >= 32 && d.br_err < 64)
		snprintf(text, sizeof(text), "The certificate of %s could not "
			"be verified (TLS error %d).", f->host, d.br_err);
	else if (d.br_err != 0)
		snprintf(text, sizeof(text), "Secure connection to %s failed "
			"(TLS error %d).", f->host, d.br_err);
	else if (d.os_err == kOSTLSAsync_ConnectTimeout)
		snprintf(text, sizeof(text), "%s did not respond.", f->host);
	else if (f->state == HS_CONNECTING)
		snprintf(text, sizeof(text), "Could not connect to %s "
			"(error %d/%ld).", f->host, d.os_err, (long)d.ot_err);
	else
		snprintf(text, sizeof(text), "The connection to %s was lost.",
			f->host);
	send_error(f, text);
}

/* Advance one fetch. Returns true when it has ended. */
static bool http_step(struct http_fetch *f)
{
	uint8_t data[READ_CHUNK];
	UInt32 got, written;
	OSTLSEvent ev;
	OSTLSState st;
	size_t budget = POLL_BUDGET;
	bool progress = true;

	if (f->start_err != noErr && !f->aborted && f->state != HS_DONE) {
		char text[160];
		if (f->start_err == kOSTLSAsync_ClockBefore2000)
			snprintf(text, sizeof(text), "The clock of this Mac is "
				"wrong; set the date to connect to %s.", f->host);
		else
			snprintf(text, sizeof(text), "Could not open a network "
				"connection to %s (error %d).", f->host,
				f->start_err);
		send_error(f, text);
	}

	while (progress && budget > 0 && !f->aborted && f->state != HS_DONE) {
		progress = false;
		OSTLS_Pump(f->conn, 16, &ev);
		st = OSTLS_GetState(f->conn);
		if ((int)st != f->last_state) {
			NSLOG(netsurf, INFO, "%s: connection state %d",
				nsurl_access(f->url), (int)st);
			f->last_state = (int)st;
		}

		if (st == kOSTLSStateOpen && f->request_sent < f->request_len) {
			OSTLS_Write(f->conn, f->request + f->request_sent,
				(UInt32)(f->request_len - f->request_sent),
				&written);
			if (written > 0) {
				f->request_sent += written;
				progress = true;
			}
			if (f->request_sent == f->request_len)
				f->state = HS_STATUS;
		}

		while (budget > 0 && !f->aborted && f->state != HS_DONE &&
				OSTLS_Read(f->conn, data, sizeof(data), &got) ==
				noErr && got > 0) {
			f->last_activity = TickCount();
			consume(f, data, got);
			budget = budget > got ? budget - got : 0;
			progress = true;
			if (f->state == HS_BODY && body_complete(f))
				finish(f);
		}

		if (f->aborted || f->state == HS_DONE)
			break;
		if (st == kOSTLSStateFailed) {
			connection_failed(f);
			break;
		}
		if (st == kOSTLSStateClosed && !progress) {
			finish(f);
			break;
		}
		if (progress)
			f->last_activity = TickCount();
	}

	if (!f->aborted && f->state != HS_DONE &&
			TickCount() - f->last_activity > IDLE_TIMEOUT_TICKS)
		send_error(f, "The server stopped responding.");

	return f->aborted || f->state == HS_DONE;
}

static void http_poll(lwc_string *scheme)
{
	struct http_fetch *f, *next;

	(void)scheme;
	for (f = fetch_list; f != NULL; f = next) {
		next = f->next;
		if (f->locked)
			continue;
		if (http_step(f)) {
			if (f->conn != NULL) {
				OSTLS_Dispose(f->conn);
				f->conn = NULL;
			}
			fetch_remove_from_queues(f->fetch_handle);
			fetch_free(f->fetch_handle);	/* calls http_free */
			next = fetch_list;	/* list may have changed */
		}
	}
}

static const struct fetcher_operation_table http_ops = {
	.initialise = http_initialise,
	.acceptable = http_acceptable,
	.setup = http_setup,
	.start = http_start,
	.abort = http_abort,
	.free = http_free,
	.poll = http_poll,
	.finalise = http_finalise,
};

nserror os9_http_register(void)
{
	static OTClientContextPtr ot_context;
	lwc_string *scheme;
	nserror err;

	if (InitOpenTransportInContext(kInitOTForApplicationMask,
			&ot_context) != noErr) {
		NSLOG(netsurf, INFO, "Open Transport is not available");
		return NSERROR_INIT_FAILED;
	}
	g_ostls_ot_context = ot_context;
	OSTLS_LoadSeed();
	NSLOG(netsurf, INFO, "Open Transport ready");

	if (lwc_intern_string("http", 4, &scheme) != lwc_error_ok)
		return NSERROR_NOMEM;
	err = fetcher_add(scheme, &http_ops);
	if (err != NSERROR_OK)
		return err;
	if (lwc_intern_string("https", 5, &scheme) != lwc_error_ok)
		return NSERROR_NOMEM;
	return fetcher_add(scheme, &http_ops);
}

void os9_http_finalise(void)
{
	OSTLS_SaveSeed();
	if (g_ostls_ot_context != NULL)
		CloseOpenTransportInContext(g_ostls_ot_context);
}
