/* Guarded click on a dynamically recognized version 6 menu glyph. */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include "storage-v6-common.h"

static int run(int argc, WCHAR **argv)
{
    HWND window, hit; DWORD pid = 0, hit_pid = 0; WCHAR cls[128]; RECT frame, target; POINT point;
    if (argc != 7) return 2;
    window = (HWND)(ULONG_PTR)wcstoull(argv[1], NULL, 0);
    target.left = wcstol(argv[2], NULL, 10); target.top = wcstol(argv[3], NULL, 10);
    target.right = wcstol(argv[4], NULL, 10); target.bottom = wcstol(argv[5], NULL, 10);
    if (canceled() || !IsWindow(window) || !IsWindowVisible(window) || !IsWindowEnabled(window) ||
        GetWindow(window, GW_OWNER) || !expected_process(window, &pid) ||
        !GetClassNameW(window, cls, 128) || wcsncmp(cls, L"Qt", 2) || !wcsstr(cls, L"QWindowIcon") ||
        !GetWindowRect(window, &frame)) return 3;
    if (target.left < frame.right - 220 || target.right > frame.right || target.top < frame.top ||
        target.bottom > frame.top + 64 || target.right <= target.left || target.bottom <= target.top) return 4;
    point.x = (target.left + target.right) / 2; point.y = (target.top + target.bottom) / 2;
    hit = WindowFromPoint(point);
    if (hit) GetWindowThreadProcessId(hit, &hit_pid);
    if (!hit || hit_pid != pid || GetAncestor(hit, GA_ROOT) != window || !IsWindowEnabled(hit) ||
        !ScreenToClient(hit, &point) || canceled()) return 5;
    return PostMessageW(hit, WM_MOUSEMOVE, 0, MAKELPARAM(point.x, point.y)) &&
           PostMessageW(hit, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(point.x, point.y)) &&
           PostMessageW(hit, WM_LBUTTONUP, 0, MAKELPARAM(point.x, point.y)) ? 0 : 6;
}

int wmain(int argc, WCHAR **argv)
{
    FILE *out; int result = run(argc, argv);
    if (argc != 7) return result;
    out = _wfopen(argv[6], L"w");
    if (out) { fprintf(out, "result=%d\n", result); fclose(out); }
    return result;
}
