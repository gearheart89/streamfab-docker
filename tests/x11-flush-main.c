#include <assert.h>
#include <stddef.h>
typedef struct _XDisplay Display;
extern Display *XOpenDisplay(const char *);
extern void check_new(Display *);
extern void check_existing(Display *);
int main(void)
{
    check_new(XOpenDisplay("new"));
    check_existing(XOpenDisplay("existing"));
    assert(XOpenDisplay("failure") == NULL);
    return 0;
}
