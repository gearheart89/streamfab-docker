#ifndef STREAMFAB_RECOVERY_POLICY_H
#define STREAMFAB_RECOVERY_POLICY_H
#include <stdint.h>

typedef struct { long left, top, right, bottom; } SFRect;
enum SFLaunch { SF_EXISTING, SF_UPDATING, SF_STARTING, SF_LAUNCH };

/* StreamFab's frameless Qt frame has a system menu and minimize support,
 * unlike its license dialog and hidden Qt helper windows. */
static inline int sf_main_frame(uint32_t style, int owned, int qt_window)
{
    return qt_window && !owned && (style & 0x00080000u) && (style & 0x00020000u) && !(style & 0x00c00000u);
}
static inline int sf_recoverable_geometry(long width, long height, int main)
{
    /* Wine can report the minimized icon rectangle as rcNormalPosition. */
    return main || (width >= 160 && height >= 80);
}

static inline enum SFLaunch sf_launch_policy(int app, int companions, int updater,
                                             int updater_recent, int launch_recent)
{
    if (app) return SF_EXISTING;
    if (updater || updater_recent) return SF_UPDATING;
    if (companions || launch_recent) return SF_STARTING;
    return SF_LAUNCH;
}

static inline long sf_min(long a, long b) { return a < b ? a : b; }
static inline long sf_max(long a, long b) { return a > b ? a : b; }
static inline int sf_intersects(SFRect a, SFRect b)
{
    return a.left < b.right && a.right > b.left && a.top < b.bottom && a.bottom > b.top;
}
static inline int sf_title_usable(SFRect a, SFRect b)
{
    long width = sf_min(a.right, b.right) - sf_max(a.left, b.left);
    long height = sf_min(a.top + 24, b.bottom) - sf_max(a.top, b.top);
    return width >= sf_min(120, a.right - a.left) && height >= 20;
}
static inline SFRect sf_fit(SFRect a, SFRect b, int center, int resize)
{
    long margin = b.right - b.left > 64 && b.bottom - b.top > 64 ? 12 : 0;
    long width = sf_max(1, a.right - a.left), height = sf_max(1, a.bottom - a.top);
    long available_width = sf_max(1, b.right - b.left - 2 * margin);
    long available_height = sf_max(1, b.bottom - b.top - 2 * margin);
    if (resize) {
        width = sf_min(width, available_width);
        height = sf_min(height, available_height);
    }
    if (center) {
        a.left = b.left + sf_max(margin, (b.right - b.left - width) / 2);
        a.top = b.top + sf_max(margin, (b.bottom - b.top - height) / 2);
    } else {
        a.left = sf_max(b.left + margin, sf_min(a.left, b.right - margin - width));
        a.top = sf_max(b.top + margin, sf_min(a.top, b.bottom - margin - height));
    }
    a.right = a.left + width;
    a.bottom = a.top + height;
    return a;
}
#endif
