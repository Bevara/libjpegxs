/*
 *  libc functions SVT-JPEG-XS's logger and allocator tracking use
 *  (Source/Lib/Common/Codec/SvtLog.c, Threads/SvtMalloc.c) that neither
 *  solver exports. A side module runs on one thread and is never unloaded,
 *  so, since a module whose imports cannot all be resolved fails to load or
 *  fails on the first call:
 *   - atexit: the handlers would only close the log file; not registered;
 *   - flockfile / funlockfile: nothing to lock;
 *   - pthread_once: a flag, set before the routine runs.
 */
#include <pthread.h>
#include <stdio.h>

int atexit(void (*fn)(void))
{
	(void)fn;
	return 0;
}

void flockfile(FILE *f)
{
	(void)f;
}

void funlockfile(FILE *f)
{
	(void)f;
}

int pthread_once(pthread_once_t *once, void (*fn)(void))
{
	if (*once == PTHREAD_ONCE_INIT) {
		*once = PTHREAD_ONCE_INIT + 1;
		fn();
	}
	return 0;
}
