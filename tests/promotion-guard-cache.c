/* Exercise the guard's real per-dialog cache without opening any windows. */
#define wmain promotion_guard_entry
#include "../rootfs/promotion-guard.c"
#undef wmain
#include <assert.h>

int main(void)
{
    HWND window = (HWND)(ULONG_PTR)1, owner = (HWND)(ULONG_PTR)2;
    SeenDialog *first = dialog_entry(window, 123, owner);
    unsigned i;
    assert(first && !first->scanned);
    first->scanned = TRUE;
    assert(dialog_entry(window, 123, owner) == first);
    assert(dialog_entry(window, 123, owner)->scanned);
    assert(dialog_entry(window, 124, owner) != first);
    forget_closed_dialogs();
    assert(!first->window);
    first = dialog_entry(window, 123, owner);
    assert(first && !first->scanned);
    for (i = 0; i < sizeof(seen) / sizeof(seen[0]); ++i) {
        seen[i].window = (HWND)(ULONG_PTR)(i + 1);
        seen[i].owner = owner; seen[i].pid = 123; seen[i].scanned = TRUE;
    }
    assert(!dialog_entry((HWND)(ULONG_PTR)0x200, 999, owner));
    return 0;
}
