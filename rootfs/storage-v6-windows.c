/* Enumerate version 6 application and updater windows without sending input. */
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

static FILE *report;
static BOOL CALLBACK visit(HWND window, LPARAM unused)
{
    DWORD pid = 0; WCHAR cls[128], title[128] = L""; RECT rect;
    const char *kind;
    (void)unused;
    if (!IsWindowVisible(window) || !GetClassNameW(window, cls, 128) ||
        wcsncmp(cls, L"Qt", 2) || !wcsstr(cls, L"QWindow") || !GetWindowRect(window, &rect)) return TRUE;
    if (expected_process(window, &pid)) kind = "app";
    else if (expected_updater(window, &pid)) kind = "updater";
    else return TRUE;
    GetWindowTextW(window, title, 128);
    fprintf(report, "window=%p kind=%s pid=%lu enabled=%d owner=%p settings=%d rect=%ld,%ld,%ld,%ld\n",
            (void *)window, kind, (unsigned long)pid, IsWindowEnabled(window),
            (void *)GetWindow(window, GW_OWNER), !wcscmp(title, L"Settings"),
            (long)rect.left, (long)rect.top, (long)rect.right, (long)rect.bottom);
    return TRUE;
}

int wmain(int argc, WCHAR **argv)
{
    if (argc != 2 || !(report = _wfopen(argv[1], L"w"))) return 2;
    if (!EnumWindows(visit, 0)) { fclose(report); return 3; }
    fputs("complete\n", report);
    return fclose(report) ? 4 : 0;
}
