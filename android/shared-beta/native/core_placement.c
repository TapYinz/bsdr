// SPDX-License-Identifier: GPL-3.0-or-later
// Opt-in Linux benchmark module. Does not change scheduling class or priority.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static pthread_once_t once = PTHREAD_ONCE_INIT;
static int split;
static cpu_set_t ui, work;
static int (*next_create)(pthread_t*, const pthread_attr_t*, void* (*)(void*), void*);

static void fail(const char* message) {
    dprintf(STDERR_FILENO, "BSDR core placement: %s (errno=%d)\n", message, errno);
    _exit(125);
}
static void apply(const cpu_set_t* mask) {
    cpu_set_t actual;
    if (sched_setaffinity(0, sizeof(*mask), mask) ||
        sched_getaffinity(0, sizeof(actual), &actual) || !CPU_EQUAL(mask, &actual))
        fail("requested CPU mask could not be applied");
}
static int is_worker(void) {
    char args[4096];
    int fd = open("/proc/self/cmdline", O_RDONLY | O_CLOEXEC);
    if (fd < 0) fail("cannot identify process role");
    ssize_t n = read(fd, args, sizeof(args));
    close(fd);
    if (n <= 0 || n == sizeof(args)) fail("cannot read process arguments");
    for (ssize_t i = 0; i < n;) {
        size_t len = strnlen(args+i, (size_t)(n-i));
        if (len == strlen("--multi-worker") && !memcmp(args+i, "--multi-worker", len)) return 1;
        i += (ssize_t)len + 1;
    }
    return 0;
}
static void init(void) {
    void* symbol = dlsym(RTLD_NEXT, "pthread_create");
    if (!symbol) fail("pthread_create unavailable");
    memcpy(&next_create, &symbol, sizeof(next_create));
    const char* mode = getenv("BSDR_CORE_PLACEMENT");
    if (mode && strcmp(mode, "auto") && strcmp(mode, "split")) fail("mode must be auto or split");
    split = mode && !strcmp(mode, "split");
    if (!split) return;
    // Children spawned from the UI inherit its smaller mask. Preserve the
    // original allowed set in their environment before narrowing the parent.
    uint64_t allowed = 0;
    const char* inherited = getenv("BSDR_PLACEMENT_ALLOWED");
    if (inherited) {
        char* end;
        allowed = strtoull(inherited, &end, 16);
        if (!*inherited || *end) fail("invalid inherited allowed mask");
    } else {
        cpu_set_t initial;
        if (sched_getaffinity(0, sizeof(initial), &initial)) fail("cannot read initial CPU mask");
        for (int i = 0; i < 64; ++i) if (CPU_ISSET(i, &initial)) allowed |= UINT64_C(1) << i;
        char saved[32];
        snprintf(saved, sizeof(saved), "%llx", (unsigned long long)allowed);
        if (setenv("BSDR_PLACEMENT_ALLOWED", saved, 1)) fail("cannot save initial CPU mask");
    }
    CPU_ZERO(&ui); CPU_ZERO(&work);
    for (int i = 0; i < 8; ++i) if (allowed & (UINT64_C(1) << i)) CPU_SET(i, i < 4 ? &ui : &work);
    if (!CPU_COUNT(&ui) || !CPU_COUNT(&work)) fail("both CPU clusters must be allowed");
    apply(is_worker() ? &work : &ui);
}
__attribute__((constructor)) static void initialize(void) { pthread_once(&once, init); }
struct Start { void* (*fn)(void*); void* arg; };
static void* start(void* opaque) {
    struct Start value = *(struct Start*)opaque;
    free(opaque);
    if (split) apply(&work);
    return value.fn(value.arg);
}
int pthread_create(pthread_t* thread, const pthread_attr_t* attr, void* (*fn)(void*), void* arg) {
    pthread_once(&once, init);
    struct Start* context = malloc(sizeof(*context));
    if (!context) return ENOMEM;
    *context = (struct Start){fn, arg};
    int error = next_create(thread, attr, start, context);
    if (error) free(context);
    return error;
}
