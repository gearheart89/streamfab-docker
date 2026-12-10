/* Read-only popup geometry watcher for the isolated version 6 OCR experiment. */
#define COBJMACROS
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include "storage-v6-common.h"

static HWND found;
static unsigned matches;
static BOOL CALLBACK find_popup(HWND window, LPARAM unused)
{
    WCHAR cls[128]; DWORD pid = 0;
    (void)unused;
    if (!IsWindowVisible(window) || !IsWindowEnabled(window) || !GetClassNameW(window, cls, 128) ||
        wcsncmp(cls, L"Qt", 2) || !wcsstr(cls, L"QWindowPopup")) return TRUE;
    if (expected_process(window, &pid)) { found = window; matches++; }
    return TRUE;
}
int wmain(int argc, WCHAR **argv)
{
    ULONGLONG until; RECT r; FILE *out;
    if (argc != 2) return 2;
    until = GetTickCount64() + 120000;
    do {
        found = NULL; matches = 0; EnumWindows(find_popup, 0);
        if (matches == 1) break;
        if (matches > 1) return 3;
        Sleep(100);
    } while (GetTickCount64() < until);
    if (!found || !GetWindowRect(found, &r)) return 4;
    out = _wfopen(argv[1], L"w");
    if (!out) return 5;
    fwprintf(out, L"%ld %ld %ld %ld\n", r.left, r.top, r.right, r.bottom);
    fclose(out); return 0;
}
