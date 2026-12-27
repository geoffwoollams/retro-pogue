/* Loaded into the program (LD_PRELOAD): no more than ROOM MB of memory in one piece can have a program in it. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <stdlib.h>
#include <sys/mman.h>

static int refused(size_t size, int protection)
{
	const char *room = getenv("ROOM");
	if (!room || !(protection & PROT_EXEC) || size <= (size_t)atoi(room) << 20) return 0;
	errno = ENOMEM;
	return 1;
}

void *mmap(void *at, size_t size, int protection, int flags, int file, off_t from)
{
	static void *(*real)(void *, size_t, int, int, int, off_t);
	if (!real) real = (void *(*)(void *, size_t, int, int, int, off_t))dlsym(RTLD_NEXT, "mmap");
	return refused(size, protection) ? MAP_FAILED : real(at, size, protection, flags, file, from);
}

void *mmap64(void *at, size_t size, int protection, int flags, int file, off_t from)
{
	return mmap(at, size, protection, flags, file, from);
}

int mprotect(void *at, size_t size, int protection)
{
	static int (*real)(void *, size_t, int);
	if (!real) real = (int (*)(void *, size_t, int))dlsym(RTLD_NEXT, "mprotect");
	return refused(size, protection) ? -1 : real(at, size, protection);
}
