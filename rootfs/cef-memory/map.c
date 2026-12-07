/* Experimental CEF section sharing with fail-closed file identity checks. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

static void *(*next_mmap)(void *, size_t, int, int, int, off_t);
static pthread_once_t once = PTHREAD_ONCE_INIT;
static void resolve(void) { next_mmap = dlsym(RTLD_NEXT, "mmap"); }

static int matches(const struct stat *s, const unsigned long long *v)
{
    return (unsigned long long)s->st_dev == v[0] &&
           (unsigned long long)s->st_ino == v[1] &&
           (unsigned long long)s->st_size == v[2] &&
           (unsigned long long)s->st_mtim.tv_sec * 1000000000ULL + s->st_mtim.tv_nsec == v[3] &&
           (unsigned long long)s->st_ctim.tv_sec * 1000000000ULL + s->st_ctim.tv_nsec == v[4];
}

void *mmap(void *addr, size_t length, int prot, int flags, int fd, off_t offset)
{
    const char *id = getenv("STREAMFAB_CEF_IDENTITY");
    const char *source = getenv("STREAMFAB_CEF_SOURCE");
    const char *cache = getenv("STREAMFAB_CEF_CACHE");
    unsigned long long v[12];
    struct stat actual, expected, cached;
    int cachefd;
    void *result;
    pthread_once(&once, resolve);
    if (!next_mmap) return MAP_FAILED;
    if (!id || !source || !cache ||
        !(flags & MAP_FIXED) || !(flags & MAP_PRIVATE) ||
        sscanf(id, "%llu:%llu:%llu:%llu:%llu:%llu:%llu:%llu:%llu:%llu:%llu:%llu",
               &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7], &v[8], &v[9], &v[10], &v[11]) != 12 ||
        offset < 0 || (unsigned long long)offset != v[10] || length != v[11] ||
        fstat(fd, &actual) || lstat(source, &expected) || !S_ISREG(expected.st_mode) ||
        !matches(&actual, v) || !matches(&expected, v))
        return next_mmap(addr, length, prot, flags, fd, offset);
    cachefd = open(cache, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (cachefd < 0) return next_mmap(addr, length, prot, flags, fd, offset);
    if (fstat(cachefd, &cached) || !S_ISREG(cached.st_mode) || cached.st_uid != geteuid() ||
        (cached.st_mode & 077) || !matches(&cached, v + 5)) {
        close(cachefd);
        return next_mmap(addr, length, prot, flags, fd, offset);
    }
    result = next_mmap(addr, length, prot, flags, cachefd, 0);
    close(cachefd);
    if (result == MAP_FAILED) return next_mmap(addr, length, prot, flags, fd, offset);
    return result;
}
