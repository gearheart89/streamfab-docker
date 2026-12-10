/* Experimental guarded click on a recognized version 6 menu popup. */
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

typedef struct { HWND window; RECT expected; DWORD pid; unsigned count; } PopupSearch;
static BOOL CALLBACK find_popup(HWND window, LPARAM parameter)
{
    PopupSearch *s = (PopupSearch *)parameter;
    WCHAR cls[128]; DWORD pid = 0; RECT rect;
    if (!IsWindowVisible(window) || !IsWindowEnabled(window) ||
        !GetClassNameW(window, cls, 128) || wcsncmp(cls, L"Qt", 2) || !wcsstr(cls, L"QWindowPopup") ||
        !expected_process(window, &pid) || !GetWindowRect(window, &rect) || !EqualRect(&rect, &s->expected)) return TRUE;
    s->window = window; s->pid = pid; s->count++;
    return TRUE;
}

static HWND observed_hit, observed_popup;
static int run(int argc, WCHAR **argv)
{
    PopupSearch s = {0}; HWND hit; DWORD hit_pid = 0; POINT point;
    if (argc != 8) return 2;
    s.expected.left = wcstol(argv[1], NULL, 10); s.expected.top = wcstol(argv[2], NULL, 10);
    s.expected.right = wcstol(argv[3], NULL, 10); s.expected.bottom = wcstol(argv[4], NULL, 10);
    point.x = wcstol(argv[5], NULL, 10); point.y = wcstol(argv[6], NULL, 10);
    if (canceled() || !PtInRect(&s.expected, point)) return 3;
    EnumWindows(find_popup, (LPARAM)&s);
    if (s.count != 1) return 4;
    observed_popup = s.window;
    hit = WindowFromPoint(point);
    observed_hit = hit;
    if (hit) GetWindowThreadProcessId(hit, &hit_pid);
    if (!hit) return 51;
    if (hit_pid != s.pid) return 52;
    if (GetAncestor(hit, GA_ROOT) != s.window) return 53;
    if (!IsWindowEnabled(hit)) return 54;
    if (!ScreenToClient(hit, &point)) return 55;
    if (canceled()) return 56;
    if (!IsWindowVisible(s.window) || !IsWindowEnabled(s.window) || canceled()) return 57;
    return PostMessageW(hit, WM_MOUSEMOVE, 0, MAKELPARAM(point.x, point.y)) &&
           PostMessageW(hit, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(point.x, point.y)) &&
           PostMessageW(hit, WM_LBUTTONUP, 0, MAKELPARAM(point.x, point.y)) ? 0 : 6;

}


int wmain(int argc, WCHAR **argv)
{
    FILE *in, *out; WCHAR arg[6][32], *args[8]; int result = 2;
    if (argc != 4) return 2;
    out = _wfopen(argv[3], L"w"); if (!out) return 7; fputs("ready\n", out); fclose(out);
    for (int i = 0; i < 1800; i++) {
        if ((in = _wfopen(argv[1], L"r")) != NULL) {
            int n = fwscanf(in, L"%31ls %31ls %31ls %31ls %31ls %31ls", arg[0], arg[1], arg[2], arg[3], arg[4], arg[5]);
            fclose(in);
            if (n == 6) {
                args[0] = argv[0]; for (int j = 0; j < 6; j++) args[j+1] = arg[j]; args[7] = argv[2];
                result = run(8, args); break;
            }
        }
        Sleep(100);
    }
    out = _wfopen(argv[2], L"w");
    if (out) {
        HWND windows[3] = { observed_popup, observed_hit, observed_hit ? GetAncestor(observed_hit, GA_ROOT) : NULL };
        const char *labels[3] = { "popup", "hit", "hit_root" };
        fprintf(out, "result=%d\n", result);
        for (int i = 0; i < 3; i++) {
            WCHAR cls[128] = L""; RECT r = {0}; DWORD pid = 0; HWND w = windows[i];
            if (w) { GetClassNameW(w, cls, 128); GetWindowRect(w, &r); GetWindowThreadProcessId(w, &pid); }
            fprintf(out, "%s hwnd=%p pid=%lu class=%ls rect=%ld,%ld,%ld,%ld visible=%d enabled=%d owner=%p parent=%p\n", labels[i], (void *)w, (unsigned long)pid, cls, (long)r.left, (long)r.top, (long)r.right, (long)r.bottom, w ? IsWindowVisible(w) : 0, w ? IsWindowEnabled(w) : 0, (void *)(w ? GetWindow(w, GW_OWNER) : NULL), (void *)(w ? GetParent(w) : NULL));
        }
        fclose(out);
    }
    return result;
}
