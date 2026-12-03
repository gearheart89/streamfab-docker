#include <assert.h>
#include <stdio.h>
#include "../rootfs/recovery-policy.h"

int main(void)
{
    SFRect screen = {0, 0, 1600, 850};
    SFRect cases[] = {
        {-4000, 200, -2800, 900}, {1700, 200, 2900, 900},
        {100, -2000, 1300, -1300}, {100, 1300, 1300, 2000},
        {1598, 10, 2798, 710}, {-1198, 10, 2, 710},
        {100, -699, 1300, 1}, {100, 849, 1300, 1549},
        {0, 0, 4000, 3000}, {100, 100, 1100, 700}
    };
    unsigned i;
    assert(sf_main_frame(0x960a0000u, 0, 1)); /* Actual visible StreamFab frame. */
    assert(sf_main_frame(0xb60a0000u, 0, 1)); /* Same frame, minimized. */
    assert(!sf_main_frame(0x86cf0000u, 0, 1)); /* Observed hidden Qt helper. */
    assert(!sf_main_frame(0x96080000u, 0, 1)); /* Startup/license dialog. */
    assert(!sf_main_frame(0x960a0000u, 1, 1));
    assert(!sf_main_frame(0x960a0000u, 0, 0));
    assert(sf_recoverable_geometry(160, 31, 1)); /* Wine's observed minimized icon rectangle. */
    assert(!sf_recoverable_geometry(160, 31, 0));
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        SFRect fit = sf_fit(cases[i], screen, 1, 1);
        assert(fit.left >= screen.left && fit.top >= screen.top);
        assert(fit.right <= screen.right && fit.bottom <= screen.bottom);
        assert(sf_title_usable(fit, screen));
    }
    assert(!sf_title_usable(cases[4], screen));
    assert(!sf_title_usable(cases[5], screen));
    assert(!sf_title_usable(cases[6], screen));
    assert(!sf_title_usable(cases[7], screen));
    assert(!sf_intersects(cases[0], screen));
    assert(sf_intersects(cases[4], screen));
    {
        SFRect other_monitor = {-1920, -120, 0, 920};
        SFRect fit = sf_fit(cases[1], other_monitor, 1, 1);
        assert(fit.left >= -1920 && fit.right <= 0 && fit.top >= -120 && fit.bottom <= 920);
    }
    {
        SFRect tiny = {0, 0, 80, 50};
        SFRect fit = sf_fit(cases[8], tiny, 1, 1);
        assert(fit.left >= 0 && fit.top >= 0 && fit.right <= 80 && fit.bottom <= 50);
    }
    {
        SFRect fit = sf_fit(cases[8], screen, 1, 0);
        assert(fit.right - fit.left == 4000); /* Fixed-size dialogs keep their size. */
        assert(fit.top >= 0 && sf_title_usable(fit, screen));
    }
    assert(sf_launch_policy(1, 1, 1, 1, 1) == SF_EXISTING);
    assert(sf_launch_policy(0, 0, 1, 0, 0) == SF_UPDATING);
    assert(sf_launch_policy(0, 0, 0, 1, 0) == SF_UPDATING);
    assert(sf_launch_policy(0, 1, 0, 0, 0) == SF_STARTING);
    assert(sf_launch_policy(0, 0, 0, 0, 1) == SF_STARTING);
    assert(sf_launch_policy(0, 0, 0, 0, 0) == SF_LAUNCH);
    puts("Recovery geometry and launch/update guards passed");
    return 0;
}
