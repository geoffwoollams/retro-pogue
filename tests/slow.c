/* Loaded into the program (LD_PRELOAD): the disk isn't done with what is written to a save until the file SLOW_UNTIL is there, and doesn't
 * open files that have SLOW_GAME in their names. With SLOW_FROM only once that file is there. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

static void slow(const char *path, const char *name)
{
	const char *until = getenv("SLOW_UNTIL"), *from = getenv("SLOW_FROM");
	if (!until || !name || !path || !strstr(path, name) || (from && access(from, F_OK)))
		return;
	/* (a minute at most) */
	for (int i = 0; i < 1200 && access(until, F_OK); ++i)
	{
		struct timespec time = {0, 50000000};
		nanosleep(&time, NULL);
	}
}

int fsync(int file)
{
	char link[32], path[4096];
	snprintf(link, sizeof link, "/proc/self/fd/%d", file);
	const ssize_t size = readlink(link, path, sizeof path - 1);
	path[size > 0 ? size : 0] = 0;
	slow(path, "/game.sav");
	return (int)syscall(SYS_fsync, file);
}

static int opened(const char *path, int flags, mode_t mode)
{
	slow(path, getenv("SLOW_GAME"));
	return openat(AT_FDCWD, path, flags, mode);
}
#define OPEN(NAME) \
	int NAME(const char *path, int flags, ...) \
	{ \
		va_list more; \
		va_start(more, flags); \
		const mode_t mode = flags & (O_CREAT | __O_TMPFILE) ? va_arg(more, mode_t) : 0; \
		va_end(more); \
		return opened(path, flags, mode); \
	}
OPEN(open)
OPEN(open64)
