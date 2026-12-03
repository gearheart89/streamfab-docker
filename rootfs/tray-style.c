/* Paint only the real Wine tray's backgrounds; keep its native icon/input code. */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <wchar.h>

#define PREVIOUS_PROC L"StreamFabTrayStylePreviousProc"
static HMODULE module;

static LRESULT CALLBACK background_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
    WNDPROC previous = (WNDPROC)GetPropW(window, PREVIOUS_PROC);
    if (message == WM_PAINT) {
        WCHAR name[80];
        GetClassNameW(window, name, ARRAYSIZE(name));
        if (!wcscmp(name, L"Shell_TrayWnd")) {
            PAINTSTRUCT paint;
            RECT rect;
            HBRUSH brush = CreateSolidBrush(RGB(240, 242, 245));
            HDC dc = BeginPaint(window, &paint);
            GetClientRect(window, &rect);
            FillRect(dc, &rect, brush);
            EndPaint(window, &paint);
            DeleteObject(brush);
            return 0;
        }
    }
    if (message == WM_ERASEBKGND) {
        RECT rect;
        HBRUSH brush = CreateSolidBrush(RGB(240, 242, 245));
        GetClientRect(window, &rect);
        FillRect((HDC)wp, &rect, brush);
        DeleteObject(brush);
        return 1;
    }
    if (message == WM_NCDESTROY) {
        RemovePropW(window, PREVIOUS_PROC);
        if (previous) SetWindowLongPtrW(window, GWLP_WNDPROC, (LONG_PTR)previous);
    }
    return previous ? CallWindowProcW(previous, window, message, wp, lp) : DefWindowProcW(window, message, wp, lp);
}

static void style_window(HWND window, BOOL enabled)
{
    WNDPROC previous = (WNDPROC)GetPropW(window, PREVIOUS_PROC);
    if (enabled && !previous) {
        previous = (WNDPROC)GetWindowLongPtrW(window, GWLP_WNDPROC);
        if (!previous || !SetPropW(window, PREVIOUS_PROC, (HANDLE)previous)) return;
        SetWindowLongPtrW(window, GWLP_WNDPROC, (LONG_PTR)background_proc);
        InvalidateRect(window, NULL, TRUE);
    } else if (!enabled && previous) {
        SetWindowLongPtrW(window, GWLP_WNDPROC, (LONG_PTR)previous);
        RemovePropW(window, PREVIOUS_PROC);
        InvalidateRect(window, NULL, TRUE);
    }
}
static BOOL CALLBACK style_child(HWND child, LPARAM enabled)
{
    WCHAR name[80];
    GetClassNameW(child, name, ARRAYSIZE(name));
    if (!wcscmp(name, L"__wine_tray_icon")) style_window(child, (BOOL)enabled);
    return TRUE;
}

__declspec(dllexport) LRESULT CALLBACK StreamFabTrayStyleHook(int code, WPARAM wp, LPARAM lp)
{
    if (code >= 0) {
        CWPSTRUCT *message = (CWPSTRUCT *)lp;
        if (message->message == RegisterWindowMessageW(L"StreamFabContainerTrayStyle")) {
            WCHAR name[80];
            GetClassNameW(message->hwnd, name, ARRAYSIZE(name));
            if (!wcscmp(name, L"Shell_TrayWnd")) {
                HMODULE pinned;
                /* Subclass callbacks must stay valid even if the controller exits. */
                GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                                   (LPCWSTR)module, &pinned);
                style_window(message->hwnd, message->wParam != 0);
                EnumChildWindows(message->hwnd, style_child, message->wParam != 0);
            }
        }
    }
    return CallNextHookEx(NULL, code, wp, lp);
}
BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) { module = instance; DisableThreadLibraryCalls(instance); }
    return TRUE;
}
