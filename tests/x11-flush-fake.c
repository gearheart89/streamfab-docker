/* Xlib stand-in: verify the preload callback without a display or GUI. */
#include <assert.h>
#include <stddef.h>
#include <string.h>

typedef struct _XDisplay Display;
typedef int (*AfterFunction)(Display *);
struct _XDisplay { AfterFunction after; int flushes; };
static struct _XDisplay fresh, existing;
static int previous_calls;
static int previous(Display *display) { (void)display; previous_calls++; return 0; }

Display *XOpenDisplay(const char *name)
{
    if (!strcmp(name, "failure")) return NULL;
    if (!strcmp(name, "existing")) {
        existing.after = previous;
        return &existing;
    }
    fresh.after = NULL;
    fresh.flushes = 0;
    return &fresh;
}
AfterFunction XSetAfterFunction(Display *display, AfterFunction after)
{
    AfterFunction old = display->after;
    display->after = after;
    return old;
}
int XFlush(Display *display)
{
    display->flushes++;
    /* Deliberately invoke it recursively to verify the recursion guard. */
    if (display->after) display->after(display);
    return 0;
}
void check_new(Display *display)
{
    assert(display->after);
    display->after(display);
    assert(display->flushes == 1);
}
void check_existing(Display *display)
{
    assert(display->after == previous);
    display->after(display);
    assert(previous_calls == 1);
    assert(display->flushes == 0);
}
