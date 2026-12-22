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
 * Scheduled callbacks, timed with TickCount (1/60 s).
 */

#include <stdlib.h>

#include "utils/errors.h"
#include "netsurf/misc.h"

#include "os9/os9.h"

struct sched_entry {
	struct sched_entry *next;
	UInt32 due;			/* TickCount at which to run */
	void (*callback)(void *p);
	void *p;
};

static struct sched_entry *sched_list;

static void schedule_remove(void (*callback)(void *p), void *p)
{
	struct sched_entry **pe = &sched_list, *e;

	while ((e = *pe) != NULL) {
		if (e->callback == callback && e->p == p) {
			*pe = e->next;
			free(e);
		} else {
			pe = &e->next;
		}
	}
}

/**
 * Schedule a callback after t milliseconds; t < 0 removes it.
 */
nserror os9_schedule(int t, void (*callback)(void *p), void *p)
{
	struct sched_entry *e;

	schedule_remove(callback, p);
	if (t < 0)
		return NSERROR_OK;

	e = malloc(sizeof(*e));
	if (e == NULL)
		return NSERROR_NOMEM;
	e->due = TickCount() + (UInt32)((t * 60 + 999) / 1000);
	e->callback = callback;
	e->p = p;
	e->next = sched_list;
	sched_list = e;
	return NSERROR_OK;
}

/**
 * Run every callback that is due.
 *
 * \return ticks until the next pending callback, or -1 if none
 */
int os9_schedule_run(void)
{
	struct sched_entry **pe, *e;
	UInt32 now;
	int wait = -1;
	bool ran;

	do {
		ran = false;
		now = TickCount();
		for (pe = &sched_list; (e = *pe) != NULL; pe = &e->next) {
			if ((SInt32)(e->due - now) <= 0) {
				void (*cb)(void *) = e->callback;
				void *p = e->p;
				*pe = e->next;
				free(e);
				cb(p);
				ran = true;
				break;	/* list may have changed */
			}
		}
	} while (ran);

	now = TickCount();
	for (e = sched_list; e != NULL; e = e->next) {
		int d = (int)(SInt32)(e->due - now);
		if (d < 0)
			d = 0;
		if (wait < 0 || d < wait)
			wait = d;
	}
	return wait;
}
