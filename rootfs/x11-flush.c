/*
 * Submit Xlib requests promptly for Wine drawing threads that do not pump
 * messages. Unlike XSynchronize, XFlush does not wait for a server round trip.
 * This library affects only processes that explicitly preload it.
 * Public Xlib ABI: Display is opaque; no Xlib internals are accessed.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>

typedef struct _XDisplay Display;
typedef int (*AfterFunction)(Display *);
typedef Display *(*OpenFunction)(const char *);
typedef int (*FlushFunction)(Display *);
typedef AfterFunction (*SetAfterFunction)(Display *, AfterFunction);

static OpenFunction real_open;
static FlushFunction real_flush;
static SetAfterFunction real_set_after;
static pthread_once_t initialized = PTHREAD_ONCE_INIT;
static _Thread_local int flushing;

static void initialize(void)
{
    void *xlib;
    real_open = (OpenFunction)dlsym(RTLD_NEXT, "XOpenDisplay");
    real_flush = (FlushFunction)dlsym(RTLD_NEXT, "XFlush");
    real_set_after = (SetAfterFunction)dlsym(RTLD_NEXT, "XSetAfterFunction");
    if (!real_open || !real_flush || !real_set_after) {
        /* Wine can load its X11 driver in a local dynamic-loader scope. */
        xlib = dlopen("libX11.so.6", RTLD_NOW | RTLD_LOCAL);
        if (xlib) {
            real_open = (OpenFunction)dlsym(xlib, "XOpenDisplay");
            real_flush = (FlushFunction)dlsym(xlib, "XFlush");
            real_set_after = (SetAfterFunction)dlsym(xlib, "XSetAfterFunction");
        }
    }
}

static int flush_requests(Display *display)
{
    if (!flushing) {
        flushing = 1;
        real_flush(display);
        flushing = 0;
    }
    return 0;
}

Display *XOpenDisplay(const char *name)
{
    Display *display;
    AfterFunction previous;
    pthread_once(&initialized, initialize);
    if (!real_open || !real_flush || !real_set_after) {
        fputs("streamfab-x11-flush: missing Xlib entry point\n", stderr);
        return NULL;
    }
    display = real_open(name);
    if (!display)
        return NULL;
    previous = real_set_after(display, flush_requests);
    if (previous) {
        /* Preserve an existing handler, including explicit synchronous mode. */
        real_set_after(display, previous);
    } else {
        fputs("streamfab-x11-flush: enabled\n", stderr);
    }
    return display;
}
