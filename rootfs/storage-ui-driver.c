/* First-install control discovery. Actions are restricted to StreamFab's own
 * process and uniquely identified accessibility controls. */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define COBJMACROS
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <windows.h>
#include <initguid.h>
#include <uiautomation.h>
#include <oleauto.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include "recovery-policy.h"

static HWND discovered_app;
static unsigned discovered_count;
static unsigned discovered_major;
static unsigned discovered_state;

enum {
    STATE_TRIAL = 1, STATE_LICENSE = 2, STATE_NEWS = 4, STATE_TEMP = 8,
    STATE_STORAGE = 16, STATE_SETTINGS = 32, STATE_ACCOUNT = 64, STATE_READY = 128
};

typedef struct {
    HWND app;
    DWORD pid;
    IUIAutomation *uia;
    IUIAutomationCondition *condition;
    ULONGLONG deadline;
    unsigned nodes, counts[6], license_count, news_count, other_windows;
    BOOL incomplete, popup_only;
} StateSearch;

typedef struct { unsigned unauthorized, start; } LicenseWindow;

static void state_tree(StateSearch *s, IUIAutomationElement *element, unsigned depth, LicenseWindow *license)
{
    CONTROLTYPEID type = 0; BSTR name = NULL; IUIAutomationElementArray *children = NULL;
    int count = 0, i;
    if (depth > 24 || s->nodes >= 1024 || GetTickCount64() >= s->deadline) {
        s->incomplete = TRUE; return;
    }
    s->nodes++;
    if (FAILED(IUIAutomationElement_get_CurrentControlType(element, &type))) { s->incomplete = TRUE; return; }
    if (type == 50000 || type == 50004 || type == 50013 || type == 50020) {
        if (FAILED(IUIAutomationElement_get_CurrentName(element, &name))) { s->incomplete = TRUE; return; }
        if (name) {
            if (type == 50000 && !_wcsicmp(name, L"Start Free Trial")) s->counts[0]++;
            else if (type == 50004 && !_wcsicmp(name, L"Temp Directory")) s->counts[1]++;
            else if (type == 50013 && !_wcsicmp(name, L"Downloads and storage")) s->counts[2]++;
            else if (type == 50000 && !_wcsicmp(name, L"Settings")) s->counts[3]++;
            else if (type == 50020 && !_wcsicmp(name, L"My Account")) s->counts[4]++;
            else if (license && type == 50020 && !_wcsicmp(name, L"Unauthorized")) license->unauthorized++;
            else if (license && type == 50000 && !_wcsicmp(name, L"Start StreamFab")) license->start++;
        }
        SysFreeString(name);
    }
    if (FAILED(IUIAutomationElement_FindAll(element, TreeScope_Children, s->condition, &children))) {
        s->incomplete = TRUE; return;
    }
    if (!children) return;
    if (FAILED(IUIAutomationElementArray_get_Length(children, &count))) s->incomplete = TRUE;
    else for (i = 0; i < count && !s->incomplete; i++) {
        IUIAutomationElement *child = NULL;
        if (FAILED(IUIAutomationElementArray_GetElement(children, i, &child)) || !child) { s->incomplete = TRUE; break; }
        state_tree(s, child, depth + 1, license);
        IUIAutomationElement_Release(child);
    }
    IUIAutomationElementArray_Release(children);
}

static BOOL CALLBACK collect_state(HWND window, LPARAM param)
{
    StateSearch *s = (StateSearch *)param;
    DWORD pid = 0; WCHAR cls[128], title[256]; IUIAutomationElement *element = NULL;
    LicenseWindow license = {0};
    if (s->incomplete || !IsWindowVisible(window)) return TRUE;
    GetWindowThreadProcessId(window, &pid);
    if (pid != s->pid || !GetClassNameW(window, cls, 128) ||
        wcsncmp(cls, L"Qt", 2) || !wcsstr(cls, L"QWindow")) return TRUE;
    if (GetWindowTextW(window, title, 256) && !wcscmp(title, L"StreamFab News")) {
        s->news_count++;
        return TRUE; /* Its page does not affect setup control selection. */
    }
    if (s->popup_only && !wcsstr(cls, L"QWindowPopup")) {
        if (window != s->app) s->other_windows++;
        return TRUE;
    }
    if (SUCCEEDED(IUIAutomation_ElementFromHandle(s->uia, window, &element)) && element) {
        state_tree(s, element, 0, GetWindow(window, GW_OWNER) == s->app ? &license : NULL);
        IUIAutomationElement_Release(element);
        if (license.unauthorized && license.start) {
            if (license.unauthorized != 1 || license.start != 1) s->incomplete = TRUE;
            else s->license_count++;
        }
    } else s->incomplete = TRUE;
    return TRUE;
}

static int read_state(HWND app)
{
    StateSearch s = {0}; HRESULT hr; unsigned i;
    s.app = app; GetWindowThreadProcessId(app, &s.pid);
    if (!s.pid || FAILED(CoInitializeEx(NULL, COINIT_MULTITHREADED))) return 4;
    hr = CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER,
                          &IID_IUIAutomation, (void **)&s.uia);
    if (SUCCEEDED(hr)) hr = IUIAutomation_CreateTrueCondition(s.uia, &s.condition);
    if (FAILED(hr) || !s.uia || !s.condition) { hr = 5; goto done; }
    s.deadline = GetTickCount64() + 40000;
    if (IsWindowVisible(app) && IsWindowEnabled(app)) {
        /* The account menu is a separate popup. Find it without traversing
         * the much larger home page when Settings is already exposed. */
        s.popup_only = TRUE;
        EnumWindows(collect_state, (LPARAM)&s);
        if (s.incomplete || s.news_count > 1 || s.counts[3] > 1) { hr = 6; goto done; }
        if (s.news_count || (s.counts[3] && !s.other_windows)) {
            discovered_state = STATE_READY | (s.news_count ? STATE_NEWS : 0) |
                               (s.counts[3] ? STATE_SETTINGS : 0);
            hr = 0;
            goto done;
        }
        s.popup_only = FALSE;
        s.nodes = 0;
        s.deadline = GetTickCount64() + 40000;
    }
    EnumWindows(collect_state, (LPARAM)&s);
    if (s.incomplete || s.license_count > 1 || s.news_count > 1) { hr = 6; goto done; }
    for (i = 0; i < 5; i++) if (s.counts[i] > 1) { hr = 21; goto done; }
    if (s.counts[0]) discovered_state |= STATE_TRIAL;
    if (s.license_count) discovered_state |= STATE_LICENSE;
    if (s.news_count) discovered_state |= STATE_NEWS;
    if (s.counts[1]) discovered_state |= STATE_TEMP;
    if (s.counts[2]) discovered_state |= STATE_STORAGE;
    if (s.counts[3]) discovered_state |= STATE_SETTINGS;
    if (s.counts[4]) discovered_state |= STATE_ACCOUNT;
    if (IsWindowVisible(app) && IsWindowEnabled(app)) discovered_state |= STATE_READY;
    hr = 0;
done:
    if (s.condition) IUIAutomationCondition_Release(s.condition);
    if (s.uia) IUIAutomation_Release(s.uia);
    CoUninitialize();
    return (int)hr;
}

/* The coordinator supplies a private boot-session cancellation path. */
static BOOL setup_canceled(void)
{
    WCHAR path[32768];
    DWORD length = GetEnvironmentVariableW(L"STREAMFAB_SETUP_CANCEL", path, 32768);
    if (!length || length >= 32768) return TRUE;
    return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

static BOOL CALLBACK find_app_window(HWND window, LPARAM unused)
{
    WCHAR cls[128], path[32768]; DWORD pid = 0, length = 32768; HANDLE process;
    (void)unused;
    if (!GetClassNameW(window, cls, 128) ||
        !sf_main_frame((unsigned)GetWindowLongPtrW(window, GWL_STYLE),
                       GetWindow(window, GW_OWNER) != NULL,
                       !wcsncmp(cls, L"Qt", 2) && wcsstr(cls, L"QWindowIcon") != NULL)) return TRUE;
    GetWindowThreadProcessId(window, &pid);
    if (!pid || !(process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid))) return TRUE;
    if (QueryFullProcessImageNameW(process, 0, path, &length) &&
        (!_wcsicmp(path, L"C:\\Program Files\\DVDFab\\StreamFab\\StreamFab64.exe") ||
         !_wcsicmp(path, L"C:\\Program Files\\StreamFab\\StreamFab64.exe"))) {
        discovered_app = window;
        discovered_count++;
    }
    CloseHandle(process);
    return TRUE;
}

typedef struct {
    const WCHAR *label;
    CONTROLTYPEID type;
    HWND app;
    BOOL require_owner;
    unsigned scope; /* 0: any Qt window, 1: main, 2: popup */
    BOOL license_mode;
    HWND license_button_window;
    unsigned license_buttons;
    HWND window;
    RECT rect;
    RECT buttons[128];
    HWND button_windows[128];
    unsigned button_count;
    unsigned matches, nodes;
    BOOL incomplete;
    ULONGLONG deadline;
    IUIAutomation *uia;
    IUIAutomationCondition *condition;
} Search;

static void search_tree(Search *s, HWND window, IUIAutomationElement *element, unsigned depth)
{
    BSTR name = NULL;
    CONTROLTYPEID type = 0;
    IUIAutomationElementArray *children = NULL;
    int count = 0, i;
    if (depth > 24 || s->nodes >= 1024 || GetTickCount64() >= s->deadline) {
        s->incomplete = TRUE;
        return;
    }
    s->nodes++;
    if (FAILED(IUIAutomationElement_get_CurrentControlType(element, &type))) {
        s->incomplete = TRUE;
        return;
    }
    if (type == 50000) {
        RECT button;
        if (s->button_count >= 128 || FAILED(IUIAutomationElement_get_CurrentBoundingRectangle(element, &button))) {
            s->incomplete = TRUE;
        } else {
            s->buttons[s->button_count] = button;
            s->button_windows[s->button_count++] = window;
        }
        if (s->license_mode) {
            BSTR button_name = NULL;
            if (FAILED(IUIAutomationElement_get_CurrentName(element, &button_name))) s->incomplete = TRUE;
            else if (button_name && !_wcsicmp(button_name, L"Start StreamFab")) {
                s->license_button_window = window;
                s->license_buttons++;
            }
            SysFreeString(button_name);
        }
    }
    if (type == s->type) {
        if (FAILED(IUIAutomationElement_get_CurrentName(element, &name))) s->incomplete = TRUE;
        else if (name && !_wcsicmp(name, s->label)) {
            RECT r;
            if (FAILED(IUIAutomationElement_get_CurrentBoundingRectangle(element, &r))) s->incomplete = TRUE;
            else { s->rect = r; s->window = window; s->matches++; }
        }
    }
    SysFreeString(name);
    if (s->incomplete) return;
    if (FAILED(IUIAutomationElement_FindAll(element, TreeScope_Children, s->condition, &children))) {
        s->incomplete = TRUE;
        return;
    }
    if (!children) return;
    if (FAILED(IUIAutomationElementArray_get_Length(children, &count))) s->incomplete = TRUE;
    else for (i = 0; i < count && !s->incomplete; ++i) {
        IUIAutomationElement *child = NULL;
        if (FAILED(IUIAutomationElementArray_GetElement(children, i, &child)) || !child) {
            s->incomplete = TRUE;
            break;
        }
        search_tree(s, window, child, depth + 1);
        IUIAutomationElement_Release(child);
    }
    IUIAutomationElementArray_Release(children);
}

static BOOL CALLBACK find_control(HWND window, LPARAM param)
{
    Search *s = (Search *)param;
    DWORD app_pid = 0, window_pid = 0;
    WCHAR cls[128];
    IUIAutomationElement *element = NULL;
    if (s->incomplete || !IsWindowVisible(window) ||
        (s->require_owner && GetWindow(window, GW_OWNER) != s->app)) return TRUE;
    GetWindowThreadProcessId(s->app, &app_pid);
    GetWindowThreadProcessId(window, &window_pid);
    if (!app_pid || app_pid != window_pid || !GetClassNameW(window, cls, 128) ||
        wcsncmp(cls, L"Qt", 2) || !wcsstr(cls, L"QWindow")) return TRUE;
    if ((s->scope == 1 && window != s->app) ||
        (s->scope == 2 && !wcsstr(cls, L"QWindowPopup"))) return TRUE;
    if (SUCCEEDED(IUIAutomation_ElementFromHandle(s->uia, window, &element)) && element) {
        search_tree(s, window, element, 0);
        IUIAutomationElement_Release(element);
    } else s->incomplete = TRUE;
    return TRUE;
}

static BOOL selector(const WCHAR *arg, const WCHAR **label, CONTROLTYPEID *type, BOOL *box)
{
    *box = FALSE;
    if (!wcscmp(arg, L"account")) { *label = L"My Account"; *type = 50020; }
    else if (!wcscmp(arg, L"settings")) { *label = L"Settings"; *type = 50000; }
    else if (!wcscmp(arg, L"storage")) { *label = L"Downloads and storage"; *type = 50013; }
    else if (!wcscmp(arg, L"temp")) { *label = L"Temp Directory"; *type = 50004; }
    else if (!wcscmp(arg, L"output")) { *label = L"Download Directory"; *type = 50004; }
    else if (!wcscmp(arg, L"disable-folder")) {
        *label = L"Open the folder automatically after the download finished"; *type = 50002; *box = TRUE;
    } else if (!wcscmp(arg, L"save")) { *label = L"Save changes"; *type = 50000; }
    else if (!wcscmp(arg, L"trial")) { *label = L"Start Free Trial"; *type = 50000; }
    else return FALSE;
    return TRUE;
}

typedef struct { HWND app, picker; DWORD pid; unsigned count; } PickerSearch;
static BOOL CALLBACK find_picker(HWND window, LPARAM param)
{
    PickerSearch *s = (PickerSearch *)param;
    WCHAR cls[64]; DWORD pid = 0;
    if (!IsWindowVisible(window) || GetWindow(window, GW_OWNER) != s->app) return TRUE;
    GetWindowThreadProcessId(window, &pid);
    if (pid == s->pid && GetClassNameW(window, cls, 64) && !wcscmp(cls, L"#32770")) {
        s->picker = window;
        s->count++;
    }
    return TRUE;
}

static int select_picker(HWND app, const WCHAR *path)
{
    PickerSearch s = {0}; HWND edit, button; DWORD_PTR result; WCHAR cls[32], value[128]; DWORD attrs;
    attrs = GetFileAttributesW(path);
    if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY)) return 11;
    s.app = app; GetWindowThreadProcessId(app, &s.pid);
    if (!s.pid) return 3;
    EnumWindows(find_picker, (LPARAM)&s);
    if (s.count != 1) return 12;
    edit = GetDlgItem(s.picker, 1152); button = GetDlgItem(s.picker, IDOK);
    if (!edit || !button || !IsWindowVisible(edit) || !IsWindowEnabled(edit) ||
        !IsWindowVisible(button) || !IsWindowEnabled(button)) return 13;
    if (!GetClassNameW(edit, cls, 32) || wcscmp(cls, L"Edit") ||
        !GetClassNameW(button, cls, 32) || wcscmp(cls, L"Button")) return 14;
    if (setup_canceled()) return 30;
    if (!SendMessageTimeoutW(edit, WM_SETTEXT, 0, (LPARAM)path, SMTO_ABORTIFHUNG, 3000, &result) || !result) return 15;
    if (!SendMessageTimeoutW(edit, WM_GETTEXT, 128, (LPARAM)value, SMTO_ABORTIFHUNG, 3000, &result) || wcscmp(value, path)) return 16;
    if (setup_canceled()) return 30;
    if (!PostMessageW(button, BM_CLICK, 0, 0)) return 17;
    return 0;
}

static int app_major_version(HWND app)
{
    DWORD pid = 0, length = 32768, ignored = 0, size; WCHAR path[32768];
    HANDLE process; void *data; VS_FIXEDFILEINFO *info = NULL; UINT info_size = 0;
    GetWindowThreadProcessId(app, &pid);
    if (!pid || !(process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid))) return 31;
    if (!QueryFullProcessImageNameW(process, 0, path, &length)) { CloseHandle(process); return 31; }
    CloseHandle(process);
    size = GetFileVersionInfoSizeW(path, &ignored);
    if (!size || size > 16 * 1024 * 1024 || !(data = malloc(size))) return 31;
    if (!GetFileVersionInfoW(path, 0, size, data) ||
        !VerQueryValueW(data, L"\\", (void **)&info, &info_size) ||
        !info || info_size < sizeof(*info) || info->dwSignature != 0xfeef04bd) {
        free(data); return 31;
    }
    discovered_major = HIWORD(info->dwFileVersionMS);
    free(data);
    return discovered_major ? 0 : 31;
}

typedef struct { DWORD pid; HWND window; unsigned count; } NewsSearch;
static BOOL CALLBACK find_news(HWND window, LPARAM param)
{
    NewsSearch *s = (NewsSearch *)param; DWORD pid = 0; WCHAR title[256], cls[128];
    if (!IsWindowVisible(window)) return TRUE;
    GetWindowThreadProcessId(window, &pid);
    if (pid == s->pid && GetClassNameW(window, cls, 128) && !wcsncmp(cls, L"Qt", 2) &&
        GetWindowTextW(window, title, 256) && !wcscmp(title, L"StreamFab News")) {
        s->window = window; s->count++;
    }
    return TRUE;
}

/* The result describes only whether a message was queued. The caller must
 * independently wait for and verify the expected UI or saved-state change. */
static int run(int argc, WCHAR **argv)
{
    Search s = {0}; BOOL box; HRESULT hr; WCHAR app_class[128]; DWORD pid = 0, hit_pid = 0;
    HWND hit; POINT point; RECT bounds; unsigned i, adjacent = 0; BOOL probe = FALSE;
    const WCHAR *action;
    if (argc != 4) return 2;
    action = argv[1];
    if (!wcsncmp(action, L"probe-", 6)) { probe = TRUE; action += 6; }
    if (!wcscmp(action, L"find-app")) {
        EnumWindows(find_app_window, 0);
        return discovered_count == 1 ? 0 : 24;
    }
    s.app = (HWND)(ULONG_PTR)wcstoull(argv[2], NULL, 0);
    if (!IsWindow(s.app) || !GetClassNameW(s.app, app_class, 128) ||
        wcsncmp(app_class, L"Qt", 2) || !wcsstr(app_class, L"QWindowIcon")) return 3;
    if (!wcscmp(action, L"state")) return read_state(s.app);
    if (probe && !wcscmp(action, L"ready"))
        return IsWindowVisible(s.app) && IsWindowEnabled(s.app) ? 0 : 20;
    if (!wcscmp(action, L"version")) return app_major_version(s.app);
    if (!wcscmp(action, L"picker")) {
        PickerSearch picker = {0};
        picker.app = s.app; GetWindowThreadProcessId(s.app, &picker.pid);
        EnumWindows(find_picker, (LPARAM)&picker);
        return picker.count == 1 ? 0 : (picker.count == 0 ? 20 : 21);
    }
    if (!probe && !wcscmp(action, L"select-temp")) return select_picker(s.app, L"E:\\StreamFab");
    if (!probe && !wcscmp(action, L"select-output")) return select_picker(s.app, L"D:\\Downloads");
    if (!wcscmp(action, L"news")) {
        NewsSearch news = {0};
        GetWindowThreadProcessId(s.app, &news.pid);
        EnumWindows(find_news, (LPARAM)&news);
        if (!news.count) return 20; /* Optional window is absent. */
        if (news.count != 1) return 21;
        if (probe) return 0;
        if (setup_canceled()) return 30;
        return PostMessageW(news.window, WM_CLOSE, 0, 0) ? 0 : 9;
    }
    /* News is a separate nonmodal window and may appear after the startup
     * state scan. Never click through it; let the coordinator close it first. */
    if (!probe && wcscmp(action, L"trial") && wcscmp(action, L"license")) {
        NewsSearch news = {0};
        GetWindowThreadProcessId(s.app, &news.pid);
        EnumWindows(find_news, (LPARAM)&news);
        if (news.count > 1) return 21;
        if (news.count == 1) return 32; /* No input has been sent. */
    }
    if (!wcscmp(action, L"license")) { s.label = L"Unauthorized"; s.type = 50020; s.require_owner = TRUE; s.license_mode = TRUE; box = FALSE; }
    else
    if (!selector(action, &s.label, &s.type, &box)) return 2;
    if (!wcscmp(action, L"settings")) s.scope = 2;
    else if (!wcscmp(action, L"account") || !wcscmp(action, L"storage") ||
             !wcscmp(action, L"temp") || !wcscmp(action, L"output") ||
             !wcscmp(action, L"disable-folder") || !wcscmp(action, L"save")) s.scope = 1;
    GetWindowThreadProcessId(s.app, &pid);
    if (!pid || FAILED(CoInitializeEx(NULL, COINIT_MULTITHREADED))) return 4;
    hr = CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER,
                          &IID_IUIAutomation, (void **)&s.uia);
    if (SUCCEEDED(hr)) hr = IUIAutomation_CreateTrueCondition(s.uia, &s.condition);
    if (FAILED(hr) || !s.uia || !s.condition) { hr = 5; goto done; }
    s.deadline = GetTickCount64() + 40000;
    EnumWindows(find_control, (LPARAM)&s);
    if (s.incomplete) { hr = 6; goto done; }
    if (s.matches == 0) { hr = 20; goto done; }
    if (s.matches != 1 || !IsWindowVisible(s.window)) { hr = 21; goto done; }
    if (!wcscmp(action, L"license")) {
        HWND dialog = s.window;
        if (s.license_buttons != 1 || s.license_button_window != dialog || !IsWindowVisible(dialog) ||
            GetWindow(dialog, GW_OWNER) != s.app) { hr = 23; goto done; }
        if (probe) { hr = 0; goto done; }
        if (setup_canceled()) { hr = 30; goto done; }
        hr = PostMessageW(dialog, WM_CLOSE, 0, 0) ? 0 : 9;
        goto done;
    }
    if (!wcscmp(action, L"temp") || !wcscmp(action, L"output")) {
        RECT field = s.rect;
        for (i = 0; i < s.button_count; i++) {
            RECT candidate = s.buttons[i];
            if (s.button_windows[i] == s.window && abs(candidate.left - field.right) <= 3 &&
                abs(candidate.top - field.top) <= 3 && abs(candidate.bottom - field.bottom) <= 3 &&
                candidate.right > candidate.left) { s.rect = candidate; adjacent++; }
        }
        if (adjacent != 1) { hr = 10; goto done; }
    }
    if (probe) { hr = 0; goto done; }
    point.x = box ? s.rect.left + 8 : (s.rect.left + s.rect.right) / 2;
    point.y = (s.rect.top + s.rect.bottom) / 2;
    if (!GetWindowRect(s.window, &bounds) || !PtInRect(&bounds, point)) { hr = 7; goto done; }
    hit = WindowFromPoint(point);
    if (hit) GetWindowThreadProcessId(hit, &hit_pid);
    if (!hit || hit_pid != pid || GetAncestor(hit, GA_ROOT) != s.window ||
        !IsWindowEnabled(hit) || !ScreenToClient(hit, &point)) {
        NewsSearch news = {0};
        news.pid = pid;
        EnumWindows(find_news, (LPARAM)&news);
        hr = news.count == 1 ? 32 : (news.count > 1 ? 21 : 8);
        goto done;
    }
    if (setup_canceled()) { hr = 30; goto done; }
    if (!PostMessageW(hit, WM_MOUSEMOVE, 0, MAKELPARAM(point.x, point.y)) ||
        !PostMessageW(hit, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(point.x, point.y)) ||
        !PostMessageW(hit, WM_LBUTTONUP, 0, MAKELPARAM(point.x, point.y))) { hr = 9; goto done; }
    hr = 0;
done:
    if (s.condition) IUIAutomationCondition_Release(s.condition);
    if (s.uia) IUIAutomation_Release(s.uia);
    CoUninitialize();
    return (int)hr;
}

int wmain(int argc, WCHAR **argv)
{
    int result = run(argc, argv);
    FILE *out;
    if (argc != 4) return result;
    out = _wfopen(argv[3], L"w");
    if (out) { fprintf(out, "result=%d hwnd=%p count=%u major=%u state=%u\n", result, (void *)discovered_app, discovered_count, discovered_major, discovered_state); fclose(out); }
    return result;
}
