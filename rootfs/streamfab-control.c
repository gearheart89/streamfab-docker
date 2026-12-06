/* Container desktop controls. Never terminate or suspend application processes. */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define COBJMACROS
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <tlhelp32.h>
#include <shellapi.h>
#include <shlobj.h>
#include <stdio.h>
#include <wchar.h>
#include "recovery-policy.h"

#define CONTROL_CLASS L"StreamFabContainerRecoveryBar"
#define CONTROL_MESSAGE (WM_APP + 1)
#define RECOVER_EVENT (WM_APP + 3)
#define CMD_SHOW 101
#define CMD_RECOVER 102
#define CMD_TRAY_ON 103
#define CMD_TRAY_OFF 104
#define CMD_RESIZE 105
#define MAX_WINDOWS 128

typedef struct {
    HWND windows[MAX_WINDOWS], main;
    unsigned count;
    int app, companions, updater;
} Snapshot;
static HWND bar;
static WCHAR app_path[32768], app_directory[32768];
static ULONGLONG last_updater, last_launch, status_until;
static HWND maximized_once;
static DWORD maximized_pid;
static BOOL maximize_new = TRUE, show_tray, ending;
static BOOL embed_tray = TRUE;
static HWND saved_tray;
static LONG_PTR saved_tray_style;
static LONG_PTR saved_tray_extended;
static RECT saved_tray_rect;
static HMODULE tray_style_module;
static HHOOK tray_style_hook;
static DWORD tray_style_thread;
static HANDLE singleton;
static HWINEVENTHOOK move_hook;
static int main_score;
static BOOL window_rect(HWND window, RECT *r);
static HWND pending_restore;
static BOOL pending_center;
static void start_promotion_guard(void)
{
    const WCHAR *executable = L"Z:\\opt\\streamfab\\StreamFabPromotionGuard.exe";
    WCHAR command[33024], option[16];
    STARTUPINFOW startup = {.cb = sizeof(startup)};
    PROCESS_INFORMATION process;
    if (GetEnvironmentVariableW(L"STREAMFAB_AUTO_CLOSE_PROMOTIONS", option, ARRAYSIZE(option)) &&
        !_wcsicmp(option, L"false")) return;
    if (GetFileAttributesW(executable) == INVALID_FILE_ATTRIBUTES) return;
    if (_snwprintf(command, ARRAYSIZE(command), L"\"%ls\" \"%ls\"", executable, app_path) < 0) return;
    if (CreateProcessW(executable, command, NULL, NULL, FALSE, CREATE_NO_WINDOW,
                       NULL, NULL, &startup, &process)) {
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
}
static BOOL panel_alive(void)
{
    WIN32_FILE_ATTRIBUTE_DATA data;
    FILETIME now;
    ULARGE_INTEGER present, written;
    if (!GetFileAttributesExW(L"Z:\\tmp\\streamfab-recovery-panel.ready", GetFileExInfoStandard, &data)) return FALSE;
    GetSystemTimeAsFileTime(&now);
    present.LowPart = now.dwLowDateTime; present.HighPart = now.dwHighDateTime;
    written.LowPart = data.ftLastWriteTime.dwLowDateTime; written.HighPart = data.ftLastWriteTime.dwHighDateTime;
    return present.QuadPart >= written.QuadPart && present.QuadPart - written.QuadPart < 150000000;
}
static void write_status(const WCHAR *message)
{
    char text[1024];
    DWORD written;
    int length = WideCharToMultiByte(CP_UTF8, 0, message, -1, text, sizeof(text), NULL, NULL);
    HANDLE file;
    if (!length) return;
    file = CreateFileW(L"Z:\\tmp\\streamfab-recovery-status.tmp", GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, CREATE_ALWAYS, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return;
    WriteFile(file, text, (DWORD)length - 1, &written, NULL); CloseHandle(file);
    MoveFileExW(L"Z:\\tmp\\streamfab-recovery-status.tmp", L"Z:\\tmp\\streamfab-recovery-status", MOVEFILE_REPLACE_EXISTING);
}
static void heartbeat(void)
{
    HANDLE file = CreateFileW(L"Z:\\tmp\\streamfab-controller.ready", GENERIC_WRITE,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, CREATE_ALWAYS, 0, NULL);
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
}

static void status(const WCHAR *message)
{
    WCHAR old[256];
    GetWindowTextW(bar, old, ARRAYSIZE(old));
    if (wcscmp(old, message)) { SetWindowTextW(bar, message); write_status(message); }
    status_until = GetTickCount64() + 6000;
}

static BOOL same_name(const WCHAR *a, const WCHAR *b) { return !_wcsicmp(a, b); }
static const WCHAR *basename_of(const WCHAR *path)
{
    const WCHAR *p = wcsrchr(path, L'\\');
    return p ? p + 1 : path;
}
static BOOL process_path(DWORD pid, WCHAR *path, DWORD length)
{
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    BOOL result = FALSE;
    if (process) {
        result = QueryFullProcessImageNameW(process, 0, path, &length);
        CloseHandle(process);
    }
    return result;
}
static BOOL app_window(HWND window)
{
    DWORD pid;
    WCHAR path[32768];
    GetWindowThreadProcessId(window, &pid);
    if (!process_path(pid, path, ARRAYSIZE(path))) return FALSE;
    return same_name(path, app_path) ||
        (!_wcsnicmp(path, app_directory, wcslen(app_directory)) &&
         same_name(basename_of(path), L"StreamUpdate.exe"));
}
static SFRect from_rect(RECT r) { SFRect a = {r.left, r.top, r.right, r.bottom}; return a; }
static RECT to_rect(SFRect a) { RECT r = {a.left, a.top, a.right, a.bottom}; return r; }
static RECT work_area(void)
{
    RECT area, screen = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    MONITORINFO monitor = {.cbSize = sizeof(monitor)};
    if (!GetMonitorInfoW(MonitorFromWindow(GetDesktopWindow(), MONITOR_DEFAULTTOPRIMARY), &monitor) ||
        !IntersectRect(&area, &screen, &monitor.rcWork)) area = screen;
    if (panel_alive() && area.bottom > 288) area.bottom -= 48;
    return area;
}
static BOOL main_frame(HWND window)
{
    WCHAR name[128];
    GetClassNameW(window, name, ARRAYSIZE(name));
    return sf_main_frame((uint32_t)GetWindowLongPtrW(window, GWL_STYLE),
                         GetWindow(window, GW_OWNER) != NULL,
                         !wcsncmp(name, L"Qt", 2) && wcsstr(name, L"QWindowIcon") != NULL);
}
static BOOL CALLBACK collect_window(HWND window, LPARAM parameter)
{
    Snapshot *s = (Snapshot *)parameter;
    RECT r;
    LONG_PTR extended = GetWindowLongPtrW(window, GWL_EXSTYLE);
    int score;
    if ((extended & WS_EX_TOOLWINDOW) || !app_window(window) || !window_rect(window, &r)) return TRUE;
    if (!sf_recoverable_geometry(r.right - r.left, r.bottom - r.top, main_frame(window))) return TRUE;
    if (!main_frame(window) && !IsWindowVisible(window) && !IsIconic(window)) return TRUE;
    if (s->count < MAX_WINDOWS) s->windows[s->count++] = window;
    /* Ignore hidden CEF/message windows; prefer the resizable app frame. */
    score = GetWindow(window, GW_OWNER) ? 0 : 10;
    if (main_frame(window)) score += 200;
    if (IsWindowVisible(window)) score += 5;
    if (score > main_score) { s->main = window; main_score = score; }
    return TRUE;
}
static Snapshot snapshot(void)
{
    Snapshot s = {0};
    PROCESSENTRY32W entry = {.dwSize = sizeof(entry)};
    HANDLE processes = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (processes == INVALID_HANDLE_VALUE) {
        s.companions = 1; /* Fail closed: an unknown process state must not launch duplicates. */
    } else {
        if (Process32FirstW(processes, &entry)) do {
            WCHAR path[32768], lower[32768];
            BOOL have_path, in_directory;
            if (same_name(entry.szExeFile, basename_of(app_path))) s.app = 1;
            if (same_name(entry.szExeFile, L"StreamUpdate.exe") || same_name(entry.szExeFile, L"Copy.exe"))
                s.updater = 1;
            have_path = process_path(entry.th32ProcessID, path, ARRAYSIZE(path));
            in_directory = have_path && !_wcsnicmp(path, app_directory, wcslen(app_directory));
            if (in_directory && same_name(entry.szExeFile, L"QCef.exe")) s.companions = 1;
            if (have_path) {
                lstrcpynW(lower, path, ARRAYSIZE(lower));
                CharLowerBuffW(lower, (DWORD)wcslen(lower));
                if (wcsstr(lower, L"\\update\\") ||
                    (!_wcsnicmp(entry.szExeFile, L"streamfab_", 10) &&
                     !same_name(entry.szExeFile, basename_of(app_path)))) s.updater = 1;
            }
        } while (Process32NextW(processes, &entry));
        CloseHandle(processes);
    }
    if (s.updater) last_updater = GetTickCount64();
    main_score = -1;
    EnumWindows(collect_window, (LPARAM)&s);
    return s;
}
static BOOL window_rect(HWND window, RECT *r)
{
    if (IsIconic(window)) {
        WINDOWPLACEMENT placement = {.length = sizeof(placement)};
        MONITORINFO monitor = {.cbSize = sizeof(monitor)};
        if (!GetWindowPlacement(window, &placement)) return FALSE;
        *r = placement.rcNormalPosition;
        if (!(GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) &&
            GetMonitorInfoW(MonitorFromRect(r, MONITOR_DEFAULTTONEAREST), &monitor))
            OffsetRect(r, monitor.rcWork.left - monitor.rcMonitor.left, monitor.rcWork.top - monitor.rcMonitor.top);
        return TRUE;
    }
    return GetWindowRect(window, r);
}
static void fit_window(HWND window, BOOL center, BOOL restore)
{
    RECT r, area = work_area();
    BOOL resizable = main_frame(window) || (GetWindowLongPtrW(window, GWL_STYLE) & WS_THICKFRAME) != 0;
    if (!window_rect(window, &r)) return;
    r = to_rect(sf_fit(from_rect(r), from_rect(area), center, resizable));
    if (restore && IsIconic(window)) ShowWindowAsync(window, SW_RESTORE);
    /* Qt's frameless window ignores Wine's rcNormalPosition updates. Move the
       actual restored HWND; never rely on saved placement as an input action. */
    SetWindowPos(window, NULL, r.left, r.top, r.right - r.left, r.bottom - r.top,
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
}
static void foreground(HWND main)
{
    HWND active = main, popup;
    unsigned depth = 0;
    while (depth++ < 8 && (popup = GetLastActivePopup(active)) != active && popup && IsWindowVisible(popup))
        active = popup;
    SetForegroundWindow(active);
}
static BOOL CALLBACK restore_tray(HWND window, LPARAM parameter)
{
    HWND main = (HWND)parameter;
    DWORD pid, main_pid;
    WCHAR name[128];
    GetWindowThreadProcessId(window, &pid);
    GetWindowThreadProcessId(main, &main_pid);
    GetClassNameW(window, name, ARRAYSIZE(name));
    /* Qt 6's registered tray callback: source qwindowssystemtrayicon.cpp.
       This class is created specifically for each Qt tray icon. */
    if (pid == main_pid && !wcsncmp(name, L"Qt6", 3) &&
        wcsstr(name, L"TrayIconMessageWindowClass")) {
        PostMessageW(window, WM_APP + 101, 0, MAKELPARAM(NIN_KEYSELECT, 0));
        return FALSE;
    }
    return TRUE;
}
static void show_existing(Snapshot *s, BOOL recover)
{
    HWND main = s->main;
    RECT r, area = work_area();
    unsigned i;
    if (!main) { status(L"StreamFab is starting or busy. Please wait."); return; }
    if (IsIconic(main) || (recover && IsZoomed(main))) {
        /* Restore first: Wine's minimized placement may be only a 160x31 icon. */
        pending_restore = main; pending_center = recover;
        PostMessageW(main, WM_SYSCOMMAND, SC_RESTORE, 0);
        ShowWindowAsync(main, SW_RESTORE);
        status(L"Restoring StreamFab...");
        return;
    }
    /* A visible startup/license window takes precedence over a hidden main frame. */
    if (!IsWindowVisible(main) && !IsIconic(main)) {
        for (i = 0; i < s->count; ++i)
            if (s->windows[i] != main && IsWindowVisible(s->windows[i])) {
                main = s->windows[i]; break;
            }
        if (!IsWindowVisible(main) && main_frame(main) && !EnumWindows(restore_tray, (LPARAM)main)) {
            pending_restore = main; pending_center = recover;
            status(L"Restoring StreamFab from its tray...");
            return;
        }
    }
    if (recover) {
        maximized_once = main;
        GetWindowThreadProcessId(main, &maximized_pid);
        fit_window(main, TRUE, TRUE);
    } else {
        if (window_rect(main, &r) && !sf_title_usable(from_rect(r), from_rect(area)))
            fit_window(main, TRUE, TRUE);
        else if (IsIconic(main)) ShowWindowAsync(main, SW_RESTORE);
        else if (!IsWindowVisible(main)) ShowWindowAsync(main, SW_SHOW);
    }
    for (i = 0; i < s->count; ++i) {
        HWND w = s->windows[i];
        if (w == main || !IsWindowVisible(w)) continue;
        if (window_rect(w, &r) && (recover || !sf_title_usable(from_rect(r), from_rect(area))))
            fit_window(w, recover, IsIconic(w));
    }
    foreground(main);
    status(recover ? L"Windows recovered. Work and sign-in are retained." : L"StreamFab shown.");
}
static void launch_or_show(BOOL recover)
{
    Snapshot s = snapshot();
    ULONGLONG now = GetTickCount64();
    enum SFLaunch decision;
    if (s.main) { show_existing(&s, recover); return; }
    if (recover) { status(L"No StreamFab window to recover. Use Start / Show to launch it."); return; }
    decision = sf_launch_policy(s.app, s.companions, s.updater,
                               last_updater && now - last_updater < 30000,
                               last_launch && now - last_launch < 30000);
    if (decision == SF_EXISTING || decision == SF_STARTING) {
        status(L"StreamFab is starting or closing. Please wait."); return;
    }
    if (decision == SF_UPDATING) { status(L"Update in progress or just finishing. Try Start / Show shortly."); return; }
    {
        WCHAR command[32768], option[16];
        STARTUPINFOW start = {.cb = sizeof(start)};
        PROCESS_INFORMATION process;
        lstrcpynW(command, L"\"", ARRAYSIZE(command));
        lstrcatW(command, app_path);
        lstrcatW(command, L"\"");
        if (!GetEnvironmentVariableW(L"STREAMFAB_SOFTWARE_RENDERING", option, ARRAYSIZE(option)) || same_name(option, L"1"))
            lstrcatW(command, L" --disable-gpu --disable-gpu-compositing --disable-direct-composition");
        if (GetEnvironmentVariableW(L"STREAMFAB_DISABLE_D3D11_WARP", option, ARRAYSIZE(option)) && same_name(option, L"1"))
            lstrcatW(command, L" --disable-gpu-rasterization --disable-d3d11-warp");
        if (CreateProcessW(app_path, command, NULL, NULL, FALSE, 0, NULL, app_directory, &start, &process)) {
            last_launch = now;
            CloseHandle(process.hThread); CloseHandle(process.hProcess);
            status(L"Starting StreamFab...");
        } else status(L"Could not start StreamFab. Check the container log.");
    }
}
typedef struct { HWND parent; LONG right, bottom; unsigned count; } TrayExtent;
static void tray_background(HWND window, BOOL enabled)
{
    DWORD thread = GetWindowThreadProcessId(window, NULL);
    if (enabled && (!tray_style_hook || tray_style_thread != thread)) {
        HOOKPROC hook;
        if (tray_style_hook) UnhookWindowsHookEx(tray_style_hook);
        if (!tray_style_module) tray_style_module = LoadLibraryW(L"Z:\\opt\\streamfab\\StreamFabTrayStyle-v2.dll");
        hook = tray_style_module ? (HOOKPROC)GetProcAddress(tray_style_module, "StreamFabTrayStyleHook") : NULL;
        tray_style_hook = hook ? SetWindowsHookExW(WH_CALLWNDPROC, hook, tray_style_module, thread) : NULL;
        tray_style_thread = thread;
    }
    if (tray_style_hook) {
        DWORD_PTR result;
        SendMessageTimeoutW(window, RegisterWindowMessageW(L"StreamFabContainerTrayStyle"), enabled, 0,
                            SMTO_ABORTIFHUNG | SMTO_BLOCK, 250, &result);
    }
}
typedef struct { BOOL docked; LONG x; } TrayPositions;
static BOOL CALLBACK center_tray_icon(HWND child, LPARAM parameter)
{
    TrayPositions *positions = (TrayPositions *)parameter;
    WCHAR name[80];
    RECT rect;
    HWND parent = GetParent(child);
    GetClassNameW(child, name, ARRAYSIZE(name));
    if (wcscmp(name, L"__wine_tray_icon") || !(GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE) ||
        !GetWindowRect(child, &rect)) return TRUE;
    {
        LONG y = positions->docked ? (48 - (rect.bottom - rect.top)) / 2 : 0;
        POINT target = {positions->x, y};
        ClientToScreen(parent, &target);
        if (rect.left != target.x || rect.top != target.y) SetWindowPos(child, NULL, positions->x, y, 0, 0,
                                        SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
        positions->x += rect.right - rect.left;
    }
    return TRUE;
}
static BOOL CALLBACK tray_extent(HWND child, LPARAM parameter)
{
    TrayExtent *extent = (TrayExtent *)parameter;
    WCHAR name[80];
    RECT rect;
    GetClassNameW(child, name, ARRAYSIZE(name));
    if (wcscmp(name, L"__wine_tray_icon") || !(GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE)) return TRUE;
    if (GetWindowRect(child, &rect)) {
        extent->right += rect.right - rect.left;
        if (rect.bottom - rect.top > extent->bottom) extent->bottom = rect.bottom - rect.top;
        extent->count++;
    }
    return TRUE;
}
static void tray_layout(LONG width)
{
    FILE *file = _wfopen(L"Z:\\tmp\\streamfab-tray-layout.tmp", L"w");
    if (!file) return;
    fprintf(file, "%d %d %ld\n", GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), width);
    fclose(file);
    MoveFileExW(L"Z:\\tmp\\streamfab-tray-layout.tmp", L"Z:\\tmp\\streamfab-tray-layout", MOVEFILE_REPLACE_EXISTING);
}
static void undock_tray(void)
{
    if (saved_tray && IsWindow(saved_tray)) {
        TrayPositions positions = {FALSE, 0};
        tray_background(saved_tray, FALSE);
        EnumChildWindows(saved_tray, center_tray_icon, (LPARAM)&positions);
        SetWindowLongPtrW(saved_tray, GWL_STYLE, saved_tray_style);
        SetWindowLongPtrW(saved_tray, GWL_EXSTYLE, saved_tray_extended);
        SetWindowPos(saved_tray, NULL, saved_tray_rect.left, saved_tray_rect.top,
                     saved_tray_rect.right - saved_tray_rect.left,
                     saved_tray_rect.bottom - saved_tray_rect.top,
                     SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    }
    saved_tray = NULL;
    tray_layout(0);
}
static BOOL tray_panel_matches(void)
{
    int width, height;
    FILE *file = _wfopen(L"Z:\\tmp\\streamfab-recovery-panel.ready", L"r");
    BOOL matches = FALSE;
    if (file) {
        matches = fscanf(file, "%d %d", &width, &height) == 2 &&
            width == GetSystemMetrics(SM_CXSCREEN) && height == GetSystemMetrics(SM_CYSCREEN);
        fclose(file);
    }
    return matches;
}
static BOOL CALLBACK tray_window(HWND window, LPARAM unused)
{
    WCHAR name[80], path[32768];
    DWORD pid;
    (void)unused;
    GetClassNameW(window, name, ARRAYSIZE(name));
    if (wcscmp(name, L"Shell_TrayWnd")) return TRUE;
    GetWindowThreadProcessId(window, &pid);
    if (process_path(pid, path, ARRAYSIZE(path)) && same_name(basename_of(path), L"explorer.exe")) {
        if (embed_tray && !show_tray && panel_alive() && tray_panel_matches() && !ending) {
            TrayExtent extent = {.parent = window};
            LONG width, height = GetSystemMetrics(SM_CYSCREEN);
            RECT rect, wanted;
            EnumChildWindows(window, tray_extent, (LPARAM)&extent);
            /* No icons after normal Exit is healthy, not a reason to relaunch. */
            if (!extent.count) {
                if (IsWindowVisible(window)) ShowWindowAsync(window, SW_HIDE);
                tray_layout(0);
                return TRUE;
            }
            width = extent.right + 8;
            if (width < 28) width = 28;
            if (width > GetSystemMetrics(SM_CXSCREEN) / 3 || extent.bottom > 48) {
                undock_tray();
                ShowWindowAsync(window, SW_SHOWNOACTIVATE);
                return TRUE;
            }
            if (saved_tray != window) {
                undock_tray();
                saved_tray = window;
                saved_tray_style = GetWindowLongPtrW(window, GWL_STYLE);
                saved_tray_extended = GetWindowLongPtrW(window, GWL_EXSTYLE);
                GetWindowRect(window, &saved_tray_rect);
                SetWindowLongPtrW(window, GWL_STYLE, (saved_tray_style & ~(WS_CAPTION | WS_SYSMENU | WS_THICKFRAME)) | WS_CLIPCHILDREN);
                SetWindowLongPtrW(window, GWL_EXSTYLE, saved_tray_extended & ~(WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE | WS_EX_STATICEDGE));
                SetWindowPos(window, NULL, 0, 0, 0, 0,
                             SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            }
            SetRect(&wanted, GetSystemMetrics(SM_CXSCREEN) - width, height - 48,
                    GetSystemMetrics(SM_CXSCREEN), height);
            if (!GetWindowRect(window, &rect) || !EqualRect(&rect, &wanted))
                SetWindowPos(window, HWND_TOP, wanted.left, wanted.top, width, 48,
                             SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
            if (!IsWindowVisible(window)) ShowWindowAsync(window, SW_SHOWNOACTIVATE);
            tray_background(window, TRUE);
            {
                TrayPositions positions = {TRUE, 0};
                EnumChildWindows(window, center_tray_icon, (LPARAM)&positions);
            }
            tray_layout(width);
            return TRUE;
        }
        if (saved_tray) undock_tray();
        BOOL visible = show_tray || !panel_alive() || (embed_tray && !tray_panel_matches());
        if (visible && !IsWindowVisible(window)) ShowWindowAsync(window, SW_SHOWNOACTIVATE);
        if (visible) SetWindowPos(window, HWND_TOP, 0, 0, 0, 0,
                                  SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
        if (!visible && IsWindowVisible(window)) ShowWindowAsync(window, SW_HIDE);
    }
    return TRUE;
}
static BOOL CALLBACK keep_popup_above_bar(HWND window, LPARAM unused)
{
    WCHAR name[128];
    RECT rect, area = work_area();
    (void)unused;
    if (!panel_alive() || !IsWindowVisible(window) || !app_window(window)) return TRUE;
    GetClassNameW(window, name, ARRAYSIZE(name));
    if (wcsncmp(name, L"Qt", 2) || !wcsstr(name, L"QWindowPopup")) return TRUE;
    if (GetWindowRect(window, &rect) && rect.bottom > area.bottom &&
        rect.bottom - rect.top <= area.bottom - area.top)
        SetWindowPos(window, NULL, rect.left, area.bottom - (rect.bottom - rect.top), 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    return TRUE;
}

static BOOL CALLBACK close_promotional_window(HWND window, LPARAM unused)
{
    WCHAR title[256];
    (void)unused;
    if (!IsWindowVisible(window) || window == bar) return TRUE;
    GetWindowTextW(window, title, ARRAYSIZE(title));
    /* The vendor's promotional surface has a stable top-level title. Keep
     * this deliberately narrow so updater, license, and error dialogs remain
     * usable. */
    if (wcsstr(title, L"StreamFab News") != NULL)
        PostMessageW(window, WM_CLOSE, 0, 0);
    return TRUE;
}
static void auto_recover(BOOL layout_changed)
{
    static HWND adjusted_maximized;
    static DWORD adjusted_pid;
    static RECT adjusted_area;
    static BOOL was_zoomed;
    static unsigned maximize_fit_attempts;
    Snapshot s = snapshot();
    RECT area = work_area(), r;
    unsigned i;
    DWORD pid;
    if (ending) return;
    if (pending_restore && !IsWindow(pending_restore)) pending_restore = NULL;
    if (pending_restore && IsWindow(pending_restore) && !IsIconic(pending_restore) &&
        (!pending_center || !IsZoomed(pending_restore)) && IsWindowVisible(pending_restore)) {
        BOOL center = pending_center;
        pending_restore = NULL;
        show_existing(&s, center);
    }
    for (i = 0; i < s.count; ++i) {
        HWND w = s.windows[i];
        if (!IsWindowVisible(w) || IsIconic(w)) continue;
        if (window_rect(w, &r) && !sf_intersects(from_rect(r), from_rect(area))) fit_window(w, TRUE, FALSE);
    }
    if (s.main && IsWindowVisible(s.main) && !IsIconic(s.main) && IsWindowEnabled(s.main) && main_frame(s.main)) {
        GetWindowThreadProcessId(s.main, &pid);
        if (maximized_once != s.main || maximized_pid != pid) {
            maximized_once = s.main; maximized_pid = pid;
            if (maximize_new) fit_window(s.main, TRUE, TRUE);
        }
    }
    if (s.main && IsZoomed(s.main) && !pending_restore) {
        GetWindowThreadProcessId(s.main, &pid);
        /* Qt can complete its own maximize after our asynchronous first move.
         * Retry a bounded number of times if it remains outside the work area;
         * never continually fight a window that refuses the requested size. */
        if (!was_zoomed || adjusted_maximized != s.main || adjusted_pid != pid ||
            layout_changed || !EqualRect(&adjusted_area, &area)) {
            adjusted_maximized = s.main;
            adjusted_pid = pid;
            adjusted_area = area;
            maximize_fit_attempts = 0;
        }
        if (maximize_fit_attempts < 5 && GetWindowRect(s.main, &r) && !EqualRect(&r, &area)) {
            SetWindowPos(s.main, NULL, area.left, area.top,
                         area.right - area.left, area.bottom - area.top,
                         SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
            ++maximize_fit_attempts;
        }
        was_zoomed = TRUE;
    } else {
        was_zoomed = FALSE;
        adjusted_maximized = NULL;
    }
    if (GetTickCount64() > status_until) {
        status(s.updater ? L"Updater active. Window recovery remains available." :
               L"Show: Ctrl+Alt+S     Recover: Ctrl+Alt+Home");
    }
    heartbeat();
    /* A stale/missing Linux panel heartbeat restores the classic tray as a fallback. */
    EnumWindows(tray_window, 0);
    EnumWindows(keep_popup_above_bar, 0);
}
static void CALLBACK moved(HWINEVENTHOOK hook, DWORD event, HWND window,
                           LONG object, LONG child, DWORD thread, DWORD time)
{
    (void)hook; (void)event; (void)object; (void)child; (void)thread; (void)time;
    if (window && app_window(window)) PostMessageW(bar, RECOVER_EVENT, 0, (LPARAM)window);
}
static BOOL make_shortcut(const WCHAR *directory, const WCHAR *name, const WCHAR *arguments,
                          const WCHAR *target, const WCHAR *icon)
{
    IShellLinkW *link;
    IPersistFile *file;
    WCHAR path[MAX_PATH];
    HRESULT hr = CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&link);
    if (FAILED(hr)) return FALSE;
    IShellLinkW_SetPath(link, target);
    IShellLinkW_SetArguments(link, arguments);
    IShellLinkW_SetIconLocation(link, icon, 0);
    IShellLinkW_SetDescription(link, L"Restore or recover StreamFab without restarting active work.");
    hr = IShellLinkW_QueryInterface(link, &IID_IPersistFile, (void **)&file);
    if (SUCCEEDED(hr)) {
        _snwprintf(path, ARRAYSIZE(path), L"%ls\\%ls.lnk", directory, name);
        hr = IPersistFile_Save(file, path, TRUE);
        IPersistFile_Release(file);
    }
    IShellLinkW_Release(link);
    return SUCCEEDED(hr);
}

/* StreamFab's installer/updater may add a new vendor shortcut whenever the
 * install directory changes.  Keep one stable recovery shortcut instead of
 * leaving stale and new links side by side.  We back up the first vendor link
 * for diagnostics, then remove only links whose names begin with StreamFab;
 * the two container-managed links are recreated below with the current path.
 */
static void normalize_vendor_shortcuts(const WCHAR *desktop, const WCHAR *appdata)
{
    WCHAR pattern[MAX_PATH], path[MAX_PATH], backup[MAX_PATH];
    WIN32_FIND_DATAW data;
    HANDLE find;
    BOOL backed_up = FALSE;
    _snwprintf(pattern, ARRAYSIZE(pattern), L"%ls\\StreamFab*.lnk", desktop);
    _snwprintf(backup, ARRAYSIZE(backup), L"%ls\\StreamFabContainerRecovery\\original-shortcuts", appdata);
    CreateDirectoryW(backup, NULL);
    lstrcatW(backup, L"\\vendor-shortcut.lnk");
    find = FindFirstFileW(pattern, &data);
    if (find == INVALID_HANDLE_VALUE) return;
    do {
        if (!wcscmp(data.cFileName, L"Start - Show StreamFab.lnk") ||
            !wcscmp(data.cFileName, L"Recover Windows.lnk")) continue;
        _snwprintf(path, ARRAYSIZE(path), L"%ls\\%ls", desktop, data.cFileName);
        if (!backed_up && CopyFileW(path, backup, TRUE)) backed_up = TRUE;
        DeleteFileW(path);
    } while (FindNextFileW(find, &data));
    FindClose(find);
}
static void install_shortcuts(void)
{
    WCHAR desktop[MAX_PATH], programs[MAX_PATH], self[MAX_PATH], arguments[32768];
    WCHAR original[MAX_PATH], backup[MAX_PATH], appdata[MAX_PATH];
    BOOL saved;
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (FAILED(hr)) return;
    GetModuleFileNameW(NULL, self, ARRAYSIZE(self));
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY | CSIDL_FLAG_CREATE, NULL, 0, desktop))) {
        if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_APPDATA | CSIDL_FLAG_CREATE, NULL, 0, appdata)))
            normalize_vendor_shortcuts(desktop, appdata);
        _snwprintf(arguments, ARRAYSIZE(arguments), L"--show --app \"%ls\"", app_path);
        saved = make_shortcut(desktop, L"Start - Show StreamFab", arguments, self, app_path);
        _snwprintf(arguments, ARRAYSIZE(arguments), L"--recover --app \"%ls\"", app_path);
        saved = make_shortcut(desktop, L"Recover Windows", arguments, self, L"C:\\windows\\system32\\shell32.dll") && saved;
        if (saved && SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_APPDATA | CSIDL_FLAG_CREATE, NULL, 0, appdata))) {
            _snwprintf(backup, ARRAYSIZE(backup), L"%ls\\StreamFabContainerRecovery", appdata);
            CreateDirectoryW(backup, NULL);
            lstrcatW(backup, L"\\original-shortcuts"); CreateDirectoryW(backup, NULL);
            lstrcatW(backup, L"\\StreamFab (x64).lnk");
            _snwprintf(original, ARRAYSIZE(original), L"%ls\\StreamFab (x64).lnk", desktop);
            if (CopyFileW(original, backup, TRUE) || GetLastError() == ERROR_FILE_EXISTS)
                DeleteFileW(original);
        }
    }
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_PROGRAMS | CSIDL_FLAG_CREATE, NULL, 0, programs))) {
        lstrcatW(programs, L"\\StreamFab Recovery"); CreateDirectoryW(programs, NULL);
        _snwprintf(arguments, ARRAYSIZE(arguments), L"--show --app \"%ls\"", app_path);
        make_shortcut(programs, L"Start - Show StreamFab", arguments, self, app_path);
        _snwprintf(arguments, ARRAYSIZE(arguments), L"--recover --app \"%ls\"", app_path);
        make_shortcut(programs, L"Recover Windows", arguments, self, L"C:\\windows\\system32\\shell32.dll");
    }
    CoUninitialize();
}
static BOOL CALLBACK diagnose_window(HWND window, LPARAM parameter)
{
    FILE *report = (FILE *)parameter;
    RECT r = {0};
    WINDOWPLACEMENT p = {.length = sizeof(p)};
    WCHAR name[128];
    GetClassNameW(window, name, ARRAYSIZE(name));
    if (!app_window(window) && wcscmp(name, CONTROL_CLASS) && wcscmp(name, L"Shell_TrayWnd")) return TRUE;
    GetWindowRect(window, &r); GetWindowPlacement(window, &p);
    if (!wcscmp(name, L"Shell_TrayWnd")) {
        TrayExtent extent = {.parent = window};
        EnumChildWindows(window, tray_extent, (LPARAM)&extent);
        fprintf(report, "tray count=%u extent=%ld,%ld panel=%d matches=%d styled=%d\n",
                extent.count, extent.right, extent.bottom, panel_alive(), tray_panel_matches(),
                GetPropW(window, L"StreamFabTrayStylePreviousProc") != NULL);
    }
    fprintf(report, "raw hwnd=%p class=%ls frame=%d visible=%d iconic=%d style=%08lx ex=%08lx rect=%ld,%ld,%ld,%ld normal=%ld,%ld,%ld,%ld show=%u\n",
            (void *)window, name, main_frame(window), IsWindowVisible(window), IsIconic(window),
            (unsigned long)GetWindowLongPtrW(window, GWL_STYLE), (unsigned long)GetWindowLongPtrW(window, GWL_EXSTYLE),
            r.left,r.top,r.right,r.bottom,p.rcNormalPosition.left,p.rcNormalPosition.top,
            p.rcNormalPosition.right,p.rcNormalPosition.bottom,p.showCmd);
    return TRUE;
}
static void control_action(WPARAM command, LPARAM data)
{
    if (command == CMD_TRAY_ON || command == CMD_TRAY_OFF) {
        show_tray = command == CMD_TRAY_ON;
        EnumWindows(tray_window, 0);
        status(show_tray ? L"Floating tray shown." : (embed_tray ? L"Native tray docked in the bottom bar." : L"Classic tray hidden."));
    } else if (command == CMD_RESIZE) {
        DWORD width = LOWORD(data), height = HIWORD(data);
        DEVMODEW mode = {.dmSize = sizeof(mode), .dmFields = DM_PELSWIDTH | DM_PELSHEIGHT};
        if (width < 320 || height < 240 || width > 8192 || height > 8192) return;
        if ((DWORD)GetSystemMetrics(SM_CXSCREEN) == width && (DWORD)GetSystemMetrics(SM_CYSCREEN) == height) return;
        mode.dmPelsWidth = width; mode.dmPelsHeight = height;
        if (ChangeDisplaySettingsExW(NULL, &mode, NULL, 0, NULL) != DISP_CHANGE_SUCCESSFUL) {
            DEVMODEW candidate = {.dmSize = sizeof(candidate)}, best = {.dmSize = sizeof(best)};
            ULONGLONG best_area = 0;
            DWORD index = 0;
            while (EnumDisplaySettingsExW(NULL, index++, &candidate, 0)) {
                ULONGLONG area = (ULONGLONG)candidate.dmPelsWidth * candidate.dmPelsHeight;
                if (candidate.dmPelsWidth <= width && candidate.dmPelsHeight <= height && area > best_area) {
                    best = candidate; best_area = area;
                }
            }
            if (!best_area || ChangeDisplaySettingsExW(NULL, &best, NULL, 0, NULL) != DISP_CHANGE_SUCCESSFUL)
                status(L"Could not resize the desktop. Window recovery is still available.");
            else auto_recover(TRUE);
        } else auto_recover(TRUE);
    } else launch_or_show(command == CMD_RECOVER);
}
static LRESULT CALLBACK bar_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    switch (message) {
    case CONTROL_MESSAGE: control_action(wparam, lparam); return 0;
    case WM_HOTKEY: launch_or_show(wparam == CMD_RECOVER); return 0;
    case WM_TIMER:
        EnumWindows(close_promotional_window, 0);
        auto_recover(FALSE);
        /* An in-app update can create a fresh vendor .lnk while this helper
         * remains resident. Reconcile it without restarting StreamFab. */
        install_shortcuts();
        return 0;
    case WM_DISPLAYCHANGE: auto_recover(TRUE); return 0;
    case RECOVER_EVENT: {
        HWND moved_window = (HWND)lparam;
        RECT r, area = work_area();
        if (IsWindowVisible(moved_window) && window_rect(moved_window, &r) &&
            !sf_intersects(from_rect(r), from_rect(area))) fit_window(moved_window, TRUE, FALSE);
        return 0;
    }
    case WM_QUERYENDSESSION: ending = TRUE; return TRUE;
    case WM_ENDSESSION: if (wparam) DestroyWindow(window); return 0;
    case WM_CLOSE: DestroyWindow(window); return 0;
    case WM_DESTROY: {
        ending = TRUE;
        undock_tray();
        if (tray_style_hook) { UnhookWindowsHookEx(tray_style_hook); tray_style_hook = NULL; }
        KillTimer(window, 1);
        UnregisterHotKey(window, CMD_SHOW); UnregisterHotKey(window, CMD_RECOVER);
        if (move_hook) UnhookWinEvent(move_hook);
        DeleteFileW(L"Z:\\tmp\\streamfab-controller.ready");
        show_tray = TRUE; EnumWindows(tray_window, 0);
        PostQuitMessage(0); return 0;
    }
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, LPWSTR line, int show)
{
    WCHAR option[16];
    WCHAR **arguments;
    int count, i, command = CMD_SHOW;
    LPARAM command_data = 0;
    HWND existing;
    const WCHAR *report_path = NULL;
    BOOL quit = FALSE, watch_only = FALSE;
    WNDCLASSW cls = {.lpfnWndProc = bar_proc, .hInstance = instance,
                    .hCursor = NULL, .hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1), .lpszClassName = CONTROL_CLASS};
    MSG message;
    (void)previous; (void)line; (void)show;
    SetProcessDPIAware();
    lstrcpynW(app_path, L"C:\\Program Files\\DVDFab\\StreamFab\\StreamFab64.exe", ARRAYSIZE(app_path));
    arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    for (i = 1; arguments && i < count; ++i) {
        if (same_name(arguments[i], L"--recover")) command = CMD_RECOVER;
        else if (same_name(arguments[i], L"--watch")) watch_only = TRUE;
        else if (same_name(arguments[i], L"--tray-on")) command = CMD_TRAY_ON;
        else if (same_name(arguments[i], L"--tray-off")) command = CMD_TRAY_OFF;
        else if (same_name(arguments[i], L"--resize") && i + 2 < count) {
            WCHAR *end_w, *end_h;
            long width = wcstol(arguments[i + 1], &end_w, 10), height = wcstol(arguments[i + 2], &end_h, 10);
            if (*end_w || *end_h || width < 320 || height < 240 || width > 8192 || height > 8192) return 2;
            command = CMD_RESIZE; command_data = MAKELPARAM(width, height); i += 2;
        }
        else if (same_name(arguments[i], L"--quit")) quit = TRUE;
        else if (same_name(arguments[i], L"--app") && i + 1 < count)
            lstrcpynW(app_path, arguments[++i], ARRAYSIZE(app_path));
        else if (same_name(arguments[i], L"--inspect") && i + 1 < count)
            report_path = arguments[++i];
    }
    if (wcslen(app_path) > 30000 || !wcsrchr(app_path, L'\\')) return 2;
    lstrcpynW(app_directory, app_path, ARRAYSIZE(app_directory));
    *(wcsrchr(app_directory, L'\\') + 1) = 0;
    if (report_path) {
        Snapshot s = snapshot();
        FILE *report = _wfopen(report_path, L"w");
        if (report) {
            unsigned n;
            RECT area = work_area();
            fprintf(report, "screen=%d,%d work=%ld,%ld,%ld,%ld\n", GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN),
                    area.left,area.top,area.right,area.bottom);
            fprintf(report, "app=%d companions=%d updater=%d windows=%u\n", s.app, s.companions, s.updater, s.count);
            for (n = 0; n < s.count; ++n) {
                RECT r;
                WCHAR name[128];
                HWND w = s.windows[n];
                window_rect(w, &r); GetClassNameW(w, name, ARRAYSIZE(name));
                fprintf(report, "hwnd=%p main=%d class=%ls visible=%d minimized=%d enabled=%d owner=%p style=%08lx rect=%ld,%ld,%ld,%ld\n",
                        (void *)w, w == s.main, name, IsWindowVisible(w), IsIconic(w), IsWindowEnabled(w),
                        (void *)GetWindow(w, GW_OWNER), (unsigned long)GetWindowLongPtrW(w, GWL_STYLE),
                        r.left, r.top, r.right, r.bottom);
            }
            EnumWindows(diagnose_window, (LPARAM)report);
            fclose(report);
        }
        if (arguments) LocalFree(arguments);
        return report ? 0 : 7;
    }
    if (arguments) LocalFree(arguments);
    if (GetEnvironmentVariableW(L"STREAMFAB_MAXIMIZE", option, ARRAYSIZE(option))) maximize_new = same_name(option, L"1");
    if (GetEnvironmentVariableW(L"STREAMFAB_EMBED_TRAY", option, ARRAYSIZE(option))) embed_tray = same_name(option, L"1");
    /* During first-install automation, do not move the main window just to
     * start tray monitoring: controls are being identified and clicked. */
    if (watch_only) maximize_new = FALSE;
    existing = FindWindowW(CONTROL_CLASS, NULL);
    if (quit) { if (existing) PostMessageW(existing, WM_CLOSE, 0, 0); return 0; }
    if (existing) { if (!watch_only) PostMessageW(existing, CONTROL_MESSAGE, command, command_data); return 0; }
    singleton = CreateMutexW(NULL, TRUE, L"Local\\StreamFabContainerRecovery");
    if (!singleton) return 3;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        for (i = 0; i < 20 && !(existing = FindWindowW(CONTROL_CLASS, NULL)); ++i) Sleep(100);
        if (existing && !watch_only) PostMessageW(existing, CONTROL_MESSAGE, command, command_data);
        CloseHandle(singleton); return existing ? 0 : 4;
    }
    cls.hCursor = LoadCursorW(NULL, IDC_ARROW);
    if (!RegisterClassW(&cls)) return 5;
    bar = CreateWindowExW(WS_EX_TOOLWINDOW, CONTROL_CLASS, L"StreamFab recovery", WS_POPUP,
                          0, 0, 1, 1, NULL, NULL, instance, NULL);
    if (!bar) return 6;
    start_promotion_guard();
    RegisterHotKey(bar, CMD_SHOW, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'S');
    RegisterHotKey(bar, CMD_RECOVER, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_HOME);
    move_hook = SetWinEventHook(EVENT_SYSTEM_MOVESIZEEND, EVENT_SYSTEM_MOVESIZEEND, NULL,
                               moved, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    install_shortcuts();
    SetTimer(bar, 1, 1000, NULL);
    if (!watch_only) control_action(command, command_data);
    while (GetMessageW(&message, NULL, 0, 0) > 0) {
        TranslateMessage(&message); DispatchMessageW(&message);
    }
    ReleaseMutex(singleton); CloseHandle(singleton);
    return 0;
}
