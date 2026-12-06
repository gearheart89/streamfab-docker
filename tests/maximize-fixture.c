/* Check that a maximized window fits above the recovery panel. */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <stdio.h>

static unsigned ticks;
static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_TIMER) {
        RECT r = {0};
        if (++ticks == 5) ShowWindow(window, SW_MAXIMIZE);
        /* Model an application applying its own full-screen geometry after
         * the controller's first asynchronous maximize adjustment. */
        if (ticks == 7) SetWindowPos(window, NULL, 0, 0,
                                     GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN),
                                     SWP_NOZORDER | SWP_NOACTIVATE);
        if (ticks == 12) {
            FILE *result = _wfopen(L"Z:\\tmp\\streamfab-maximize-result.txt", L"w");
            int width = GetSystemMetrics(SM_CXSCREEN), height = GetSystemMetrics(SM_CYSCREEN);
            BOOL ok = GetWindowRect(window, &r) && IsZoomed(window) &&
                      r.left == 0 && r.top == 0 && r.right == width && r.bottom == height - 48;
            if (result) { fprintf(result, "%s zoomed=%d rect=%ld,%ld,%ld,%ld screen=%d,%d\n",
                                  ok ? "PASS" : "FAIL", IsZoomed(window),
                                  r.left, r.top, r.right, r.bottom, width, height); fclose(result); }
            DestroyWindow(window);
        }
        return 0;
    }
    if (message == WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcW(window, message, wparam, lparam);
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, LPWSTR command, int show)
{
    WNDCLASSW cls = {0};
    MSG message;
    HWND window;
    (void)previous; (void)command; (void)show;
    SetProcessDPIAware();
    cls.hInstance = instance;
    cls.lpfnWndProc = window_proc;
    cls.lpszClassName = L"Qt6QWindowIcon";
    if (!RegisterClassW(&cls)) return 1;
    window = CreateWindowExW(0, cls.lpszClassName, L"Maximize test",
                             0x960a0000u, 100, 100, 700, 500,
                             NULL, NULL, instance, NULL);
    if (!window) return 2;
    ShowWindow(window, SW_SHOW);
    SetTimer(window, 1, 1000, NULL);
    while (GetMessageW(&message, NULL, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return 0;
}
