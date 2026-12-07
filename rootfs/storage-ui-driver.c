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
    IUIAutomationElement *account, *parent;
    IUIAutomationElement *trial, *trial_parent;
    IUIAutomationElement *unauthorized, *unauthorized_parent, *start, *start_parent;
    HWND trial_window, license_window;
    HWND app;
    DWORD pid;
} NavigationCache;

static void navigation_clear(NavigationCache *c)
{
    if (c->account) IUIAutomationElement_Release(c->account);
    if (c->parent) IUIAutomationElement_Release(c->parent);
    if (c->trial) IUIAutomationElement_Release(c->trial);
    if (c->trial_parent) IUIAutomationElement_Release(c->trial_parent);
    if (c->unauthorized) IUIAutomationElement_Release(c->unauthorized);
    if (c->unauthorized_parent) IUIAutomationElement_Release(c->unauthorized_parent);
    if (c->start) IUIAutomationElement_Release(c->start);
    if (c->start_parent) IUIAutomationElement_Release(c->start_parent);
    c->account = c->parent = NULL;
    c->trial = c->trial_parent = NULL;
    c->unauthorized = c->unauthorized_parent = c->start = c->start_parent = NULL;
    c->trial_window = c->license_window = NULL;
}

typedef struct {
    HWND app;
    DWORD pid;
    IUIAutomation *uia;
    IUIAutomationCondition *condition;
    ULONGLONG deadline;
    unsigned nodes, counts[6], license_count, news_count, other_windows;
    BOOL incomplete, popup_only;
    HWND current_window;
    IUIAutomationElement *stack[25], *account, *account_parent;
    IUIAutomationElement *trial, *trial_parent;
    IUIAutomationElement *unauthorized, *unauthorized_parent, *start, *start_parent;
    HWND trial_window, license_window;
} StateSearch;

typedef struct {
    unsigned unauthorized, start;
    IUIAutomationElement *unauthorized_element, *unauthorized_parent, *start_element, *start_parent;
} LicenseWindow;

static void state_tree(StateSearch *s, IUIAutomationElement *element, unsigned depth, LicenseWindow *license)
{
    CONTROLTYPEID type = 0; BSTR name = NULL; IUIAutomationElementArray *children = NULL;
    int count = 0, i;
    if (depth > 24 || s->nodes >= 1024 || GetTickCount64() >= s->deadline) {
        s->incomplete = TRUE; return;
    }
    s->nodes++;
    s->stack[depth] = element;
    if (FAILED(IUIAutomationElement_get_CurrentControlType(element, &type))) { s->incomplete = TRUE; return; }
    if (type == 50000 || type == 50004 || type == 50013 || type == 50020) {
        if (FAILED(IUIAutomationElement_get_CurrentName(element, &name))) { s->incomplete = TRUE; return; }
        if (name) {
            if (type == 50000 && !_wcsicmp(name, L"Start Free Trial")) {
                s->counts[0]++;
                if (s->counts[0] == 1 && depth > 0) {
                    s->trial = element; IUIAutomationElement_AddRef(element);
                    s->trial_parent = s->stack[depth - 1]; IUIAutomationElement_AddRef(s->trial_parent);
                    s->trial_window = s->current_window;
                }
            }
            else if (type == 50004 && !_wcsicmp(name, L"Temp Directory")) s->counts[1]++;
            else if (type == 50013 && !_wcsicmp(name, L"Downloads and storage")) s->counts[2]++;
            else if (type == 50000 && !_wcsicmp(name, L"Settings")) s->counts[3]++;
            else if (type == 50020 && !_wcsicmp(name, L"My Account")) {
                s->counts[4]++;
                if (s->counts[4] == 1 && s->current_window == s->app && depth > 0) {
                    s->account = element; IUIAutomationElement_AddRef(element);
                    s->account_parent = s->stack[depth - 1]; IUIAutomationElement_AddRef(s->account_parent);
                }
            }
            else if (license && type == 50020 && !_wcsicmp(name, L"Unauthorized")) {
                license->unauthorized++;
                if (license->unauthorized == 1 && depth) {
                    license->unauthorized_element = element; IUIAutomationElement_AddRef(element);
                    license->unauthorized_parent = s->stack[depth - 1]; IUIAutomationElement_AddRef(license->unauthorized_parent);
                }
            } else if (license && type == 50000 && !_wcsicmp(name, L"Start StreamFab")) {
                license->start++;
                if (license->start == 1 && depth) {
                    license->start_element = element; IUIAutomationElement_AddRef(element);
                    license->start_parent = s->stack[depth - 1]; IUIAutomationElement_AddRef(license->start_parent);
                }
            }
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
        s->current_window = window;
        state_tree(s, element, 0, GetWindow(window, GW_OWNER) == s->app ? &license : NULL);
        IUIAutomationElement_Release(element);
        if (license.unauthorized && license.start) {
            if (license.unauthorized != 1 || license.start != 1) s->incomplete = TRUE;
            else {
                s->license_count++;
                if (s->license_count == 1) {
                    s->license_window = window;
                    s->unauthorized = license.unauthorized_element; license.unauthorized_element = NULL;
                    s->unauthorized_parent = license.unauthorized_parent; license.unauthorized_parent = NULL;
                    s->start = license.start_element; license.start_element = NULL;
                    s->start_parent = license.start_parent; license.start_parent = NULL;
                }
            }
        }
        if (license.unauthorized_element) IUIAutomationElement_Release(license.unauthorized_element);
        if (license.unauthorized_parent) IUIAutomationElement_Release(license.unauthorized_parent);
        if (license.start_element) IUIAutomationElement_Release(license.start_element);
        if (license.start_parent) IUIAutomationElement_Release(license.start_parent);
    } else s->incomplete = TRUE;
    return TRUE;
}

static int read_state(HWND app, NavigationCache *nav)
{
    StateSearch s = {0}; HRESULT hr; unsigned i;
    discovered_state = 0;
    if (nav) navigation_clear(nav);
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
    if (nav && s.counts[4] == 1 && s.account && s.account_parent) {
        nav->account = s.account; nav->parent = s.account_parent;
        nav->app = app; nav->pid = s.pid;
        s.account = s.account_parent = NULL;
    }
    if (nav && s.counts[0] == 1 && s.trial && s.trial_parent) {
        nav->trial = s.trial; nav->trial_parent = s.trial_parent; nav->trial_window = s.trial_window;
        nav->app = app; nav->pid = s.pid; s.trial = s.trial_parent = NULL;
    }
    if (nav && s.license_count == 1 && s.unauthorized && s.unauthorized_parent && s.start && s.start_parent) {
        nav->unauthorized = s.unauthorized; nav->unauthorized_parent = s.unauthorized_parent;
        nav->start = s.start; nav->start_parent = s.start_parent; nav->license_window = s.license_window;
        nav->app = app; nav->pid = s.pid;
        s.unauthorized = s.unauthorized_parent = s.start = s.start_parent = NULL;
    }
    hr = 0;
done:
    if (s.account) IUIAutomationElement_Release(s.account);
    if (s.account_parent) IUIAutomationElement_Release(s.account_parent);
    if (s.trial) IUIAutomationElement_Release(s.trial);
    if (s.trial_parent) IUIAutomationElement_Release(s.trial_parent);
    if (s.unauthorized) IUIAutomationElement_Release(s.unauthorized);
    if (s.unauthorized_parent) IUIAutomationElement_Release(s.unauthorized_parent);
    if (s.start) IUIAutomationElement_Release(s.start);
    if (s.start_parent) IUIAutomationElement_Release(s.start_parent);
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

/* Observed StreamFab 7 Settings navigation path. The path is only a hint:
 * failure, ambiguity, invalid geometry or an obstructed target always goes
 * through the original full-window search before any input is sent. */
static BOOL fast_storage_control(Search *s)
{
    static const int path[] = {0, 1, 0, 0, 2};
    IUIAutomationElement *element = NULL; HRESULT hr;
    unsigned i; DWORD pid = 0, hit_pid = 0; RECT bounds; POINT point; HWND hit;
    if (!IsWindowVisible(s->app) || !IsWindowEnabled(s->app)) return FALSE;
    hr = IUIAutomation_ElementFromHandle(s->uia, s->app, &element);
    for (i = 0; SUCCEEDED(hr) && element && i < sizeof(path) / sizeof(path[0]); i++) {
        IUIAutomationElementArray *children = NULL; IUIAutomationElement *child = NULL;
        int count = 0;
        hr = IUIAutomationElement_FindAll(element, TreeScope_Children, s->condition, &children);
        if (SUCCEEDED(hr) && children) hr = IUIAutomationElementArray_get_Length(children, &count);
        if (SUCCEEDED(hr) && children && path[i] < count)
            hr = IUIAutomationElementArray_GetElement(children, path[i], &child);
        else if (SUCCEEDED(hr)) hr = E_FAIL;
        if (children) IUIAutomationElementArray_Release(children);
        IUIAutomationElement_Release(element); element = child;
    }
    if (FAILED(hr) || !element) return FALSE;
    search_tree(s, s->app, element, 0);
    IUIAutomationElement_Release(element);
    if (s->incomplete || s->matches != 1 || s->rect.right <= s->rect.left ||
        s->rect.bottom <= s->rect.top || !GetWindowRect(s->app, &bounds)) return FALSE;
    point.x = (s->rect.left + s->rect.right) / 2;
    point.y = (s->rect.top + s->rect.bottom) / 2;
    if (!PtInRect(&bounds, point)) return FALSE;
    GetWindowThreadProcessId(s->app, &pid);
    hit = WindowFromPoint(point);
    if (hit) GetWindowThreadProcessId(hit, &hit_pid);
    return hit && pid && hit_pid == pid && GetAncestor(hit, GA_ROOT) == s->app && IsWindowEnabled(hit);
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

static int file_major_version(const WCHAR *path)
{
    DWORD ignored = 0, size;
    void *data; VS_FIXEDFILEINFO *info = NULL; UINT info_size = 0;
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

static int app_major_version(HWND app)
{
    DWORD pid = 0, length = 32768; WCHAR path[32768]; HANDLE process;
    GetWindowThreadProcessId(app, &pid);
    if (!pid || !(process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid))) return 31;
    if (!QueryFullProcessImageNameW(process, 0, path, &length)) { CloseHandle(process); return 31; }
    CloseHandle(process);
    return file_major_version(path);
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

/* Storage-page session: retain only references discovered by one bounded,
 * unique full-page walk. Save is deliberately excluded: it is transient and
 * outside the folder section, and remains on the fresh-search path. */
typedef struct {
    HWND app;
    DWORD pid;
    IUIAutomation *uia;
    IUIAutomationCondition *all;
    IUIAutomationElement *fields[3];
    IUIAutomationElement *buttons[128];
    IUIAutomationElement *stack[25], *chains[3][25], *section, *checkbox_section;
    IUIAutomationElement *save_section;
    unsigned save_count;
    unsigned chain_len[3];
    unsigned count[3], button_count, nodes;
    ULONGLONG deadline;
    BOOL incomplete, capture_chains;
} StorageCache;

static const WCHAR *cache_labels[] = {
    L"Temp Directory", L"Download Directory",
    L"Open the folder automatically after the download finished"
};
static const CONTROLTYPEID cache_types[] = {50004, 50004, 50002};
static unsigned cache_reason;

static int cache_miss(unsigned reason)
{
    cache_reason = reason;
    return 50;
}

static void cache_clear(StorageCache *c)
{
    unsigned i, j;
    if (c->section) IUIAutomationElement_Release(c->section);
    if (c->checkbox_section) IUIAutomationElement_Release(c->checkbox_section);
    if (c->save_section) IUIAutomationElement_Release(c->save_section);
    c->section = NULL;
    c->checkbox_section = NULL;
    c->save_section = NULL;
    c->save_count = 0;
    for (i = 0; i < 3; ++i) {
        for (j = 0; j < c->chain_len[i]; ++j) IUIAutomationElement_Release(c->chains[i][j]);
        c->chain_len[i] = 0;
    }
    for (i = 0; i < 3; ++i) {
        if (c->fields[i]) IUIAutomationElement_Release(c->fields[i]);
        c->fields[i] = NULL; c->count[i] = 0;
    }
    for (i = 0; i < c->button_count; ++i)
        IUIAutomationElement_Release(c->buttons[i]);
    c->button_count = c->nodes = 0;
    c->incomplete = FALSE;
}

static void cache_walk(StorageCache *c, IUIAutomationElement *element, unsigned depth)
{
    CONTROLTYPEID type = 0;
    IUIAutomationElementArray *children = NULL;
    BSTR name = NULL;
    int n = 0, j;
    unsigned i;
    if (c->incomplete) return;
    if (depth > 24 || c->nodes >= 1024 || GetTickCount64() >= c->deadline) {
        c->incomplete = TRUE; return;
    }
    ++c->nodes;
    c->stack[depth] = element;
    if (FAILED(IUIAutomationElement_get_CurrentControlType(element, &type))) {
        c->incomplete = TRUE; return;
    }
    if (type == 50000 && !c->capture_chains) {
        if (c->button_count >= 128) { c->incomplete = TRUE; return; }
        IUIAutomationElement_AddRef(element);
        c->buttons[c->button_count++] = element;
    }
    if (type == 50000 && c->capture_chains) {
        if (FAILED(IUIAutomationElement_get_CurrentName(element, &name))) { c->incomplete = TRUE; return; }
        if (name && !_wcsicmp(name, L"Save changes")) {
            c->save_count++;
            if (c->save_count == 1 && depth > 0) {
                c->save_section = c->stack[depth - 1];
                IUIAutomationElement_AddRef(c->save_section);
            }
        }
        SysFreeString(name); name = NULL;
    }
    if (type == 50004 || type == 50002) {
        if (FAILED(IUIAutomationElement_get_CurrentName(element, &name))) {
            c->incomplete = TRUE; return;
        }
        for (i = 0; i < 3; ++i) if (type == cache_types[i] && name && !_wcsicmp(name, cache_labels[i])) {
            if (++c->count[i] == 1) {
                IUIAutomationElement_AddRef(element);
                c->fields[i] = element;
                if (c->capture_chains) {
                    unsigned k;
                    c->chain_len[i] = depth + 1;
                    for (k = 0; k <= depth; ++k) {
                        c->chains[i][k] = c->stack[k];
                        IUIAutomationElement_AddRef(c->stack[k]);
                    }
                }
            }
        }
        SysFreeString(name);
    }
    if (FAILED(IUIAutomationElement_FindAll(element, TreeScope_Children, c->all, &children))) {
        c->incomplete = TRUE; return;
    }
    if (!children) return;
    if (FAILED(IUIAutomationElementArray_get_Length(children, &n))) c->incomplete = TRUE;
    for (j = 0; j < n && !c->incomplete; ++j) {
        IUIAutomationElement *child = NULL;
        if (FAILED(IUIAutomationElementArray_GetElement(children, j, &child)) || !child) {
            c->incomplete = TRUE; break;
        }
        cache_walk(c, child, depth + 1);
        IUIAutomationElement_Release(child);
    }
    IUIAutomationElementArray_Release(children);
}

static int cache_rebuild(StorageCache *c)
{
    IUIAutomationElement *root = NULL;
    HRESULT hr;
    unsigned i, shared = 0;
    cache_clear(c);
    if (!IsWindow(c->app) || !IsWindowVisible(c->app)) return 3;
    if (!IsWindowEnabled(c->app)) return 20;
    hr = IUIAutomation_ElementFromHandle(c->uia, c->app, &root);
    if (FAILED(hr) || !root) return 6;
    c->deadline = GetTickCount64() + 40000;
    c->capture_chains = TRUE;
    cache_walk(c, root, 0);
    c->capture_chains = FALSE;
    IUIAutomationElement_Release(root);
    if (c->incomplete) return 6;
    for (i = 0; i < 3; ++i) if (c->count[i] > 1) return 21;
    if (c->save_count > 1) return 21;
    if (c->count[0] == 1 && c->count[1] == 1) {
        for (i = 0; i < c->chain_len[0] && i < c->chain_len[1]; ++i) {
            if (c->chains[0][i] != c->chains[1][i]) break;
            shared = i + 1;
        }
        if (shared) {
            c->section = c->chains[0][shared - 1];
            IUIAutomationElement_AddRef(c->section);
        }
    }
    if (c->count[2] == 1 && c->chain_len[2] >= 2) {
        c->checkbox_section = c->chains[2][c->chain_len[2] - 2];
        IUIAutomationElement_AddRef(c->checkbox_section);
    }
    return 0;
}

/* Return 50 only before any input if a retained reference needs a rebuild. */
static int cache_action(StorageCache *c, const WCHAR *command)
{
    StorageCache scoped = {0};
    BOOL probe = FALSE, box;
    unsigned index, i, adjacent = 0;
    CONTROLTYPEID type = 0;
    BSTR name = NULL;
    RECT field, refreshed, target = {0}, bounds;
    DWORD pid = 0, hit_pid = 0;
    POINT point;
    HWND hit;
    cache_reason = 0;
    if (!wcsncmp(command, L"probe-", 6)) { probe = TRUE; command += 6; }
    if (!wcscmp(command, L"temp")) index = 0;
    else if (!wcscmp(command, L"output")) index = 1;
    else if (!wcscmp(command, L"disable-folder")) index = 2;
    else return 2;
    box = index == 2;
    GetWindowThreadProcessId(c->app, &pid);
    if (!pid || pid != c->pid || !IsWindowVisible(c->app) || !IsWindowEnabled(c->app)) return cache_miss(1);
    if (c->count[index] == 0 || !c->fields[index]) return cache_miss(2);
    if (c->count[index] != 1) return 21;
    if (FAILED(IUIAutomationElement_get_CurrentControlType(c->fields[index], &type)) ||
        type != cache_types[index] ||
        FAILED(IUIAutomationElement_get_CurrentName(c->fields[index], &name))) {
        SysFreeString(name); return cache_miss(3);
    }
    if (!name || _wcsicmp(name, cache_labels[index])) { SysFreeString(name); return cache_miss(3); }
    SysFreeString(name);
    if (FAILED(IUIAutomationElement_get_CurrentBoundingRectangle(c->fields[index], &field)) ||
        field.right <= field.left || field.bottom <= field.top) return cache_miss(4);
    if (!c->section) return cache_miss(13);
    /* Wine does not implement ElementFromPoint or CompareElements. Before a
     * click, rewalk the retained, bounded folder section and independently
     * identify both fields and the unique adjacent picker button. */
    scoped.app = c->app; scoped.pid = c->pid; scoped.uia = c->uia; scoped.all = c->all;
    scoped.deadline = GetTickCount64() + 40000;
    cache_walk(&scoped, c->section, 0);
    if (scoped.incomplete || scoped.count[0] != 1 || scoped.count[1] != 1) {
        cache_clear(&scoped); return cache_miss(14);
    }
    if (box) {
        StorageCache checkbox = {0};
        cache_clear(&scoped);
        if (!c->checkbox_section) return cache_miss(16);
        checkbox.app = c->app; checkbox.pid = c->pid; checkbox.uia = c->uia; checkbox.all = c->all;
        checkbox.deadline = GetTickCount64() + 40000;
        cache_walk(&checkbox, c->checkbox_section, 0);
        if (checkbox.incomplete || checkbox.count[2] != 1 ||
            FAILED(IUIAutomationElement_get_CurrentBoundingRectangle(checkbox.fields[2], &refreshed)) ||
            !EqualRect(&field, &refreshed)) {
            cache_clear(&checkbox); return cache_miss(17);
        }
        target = refreshed;
        cache_clear(&checkbox);
    } else {
        if (FAILED(IUIAutomationElement_get_CurrentBoundingRectangle(scoped.fields[index], &refreshed)) ||
            !EqualRect(&field, &refreshed)) {
            cache_clear(&scoped); return cache_miss(14);
        }
        for (i = 0; i < scoped.button_count; ++i) {
            RECT candidate;
            if (FAILED(IUIAutomationElement_get_CurrentBoundingRectangle(scoped.buttons[i], &candidate))) {
                cache_clear(&scoped); return cache_miss(5);
            }
            if (abs(candidate.left - field.right) <= 3 && abs(candidate.top - field.top) <= 3 &&
                abs(candidate.bottom - field.bottom) <= 3 && candidate.right > candidate.left) {
                target = candidate; ++adjacent;
            }
        }
        cache_clear(&scoped);
        if (adjacent != 1) return cache_miss(6);
    }
    if (!GetWindowRect(c->app, &bounds)) return cache_miss(7);
    point.x = box ? target.left + 8 : (target.left + target.right) / 2;
    point.y = (target.top + target.bottom) / 2;
    if (!PtInRect(&bounds, point)) return cache_miss(7);
    hit = WindowFromPoint(point);
    if (hit) GetWindowThreadProcessId(hit, &hit_pid);
    if (!hit || hit_pid != pid || GetAncestor(hit, GA_ROOT) != c->app || !IsWindowEnabled(hit)) return cache_miss(9);
    if (FAILED(IUIAutomationElement_get_CurrentBoundingRectangle(c->fields[index], &refreshed)) ||
        !EqualRect(&field, &refreshed)) return cache_miss(15);
    if (probe) return 0;
    if (!ScreenToClient(hit, &point)) return cache_miss(11);
    if (setup_canceled()) return 30;
    if (!PostMessageW(hit, WM_MOUSEMOVE, 0, MAKELPARAM(point.x, point.y)) ||
        !PostMessageW(hit, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(point.x, point.y)) ||
        !PostMessageW(hit, WM_LBUTTONUP, 0, MAKELPARAM(point.x, point.y))) return 9;
    return 0;
}

/* Save is transient: discover its section only with a unique full-page scan,
 * then revalidate the storage page and re-search the retained section. */
static int cached_save(StorageCache *c, BOOL probe)
{
    StorageCache page = {0}; Search s = {0};
    DWORD pid = 0, hit_pid = 0; HWND hit; POINT point; RECT bounds;
    GetWindowThreadProcessId(c->app, &pid);
    if (!pid || pid != c->pid || !IsWindowVisible(c->app) || !IsWindowEnabled(c->app) ||
        !c->section || !c->save_section) return cache_miss(30);
    page.app = c->app; page.pid = c->pid; page.uia = c->uia; page.all = c->all;
    page.deadline = GetTickCount64() + 40000;
    cache_walk(&page, c->section, 0);
    if (page.incomplete || page.count[0] != 1 || page.count[1] != 1) {
        cache_clear(&page); return cache_miss(31);
    }
    cache_clear(&page);
    s.label = L"Save changes"; s.type = 50000; s.app = c->app;
    s.uia = c->uia; s.condition = c->all; s.deadline = GetTickCount64() + 40000;
    search_tree(&s, c->app, c->save_section, 0);
    if (s.incomplete || s.matches > 1) return cache_miss(32);
    if (!s.matches) return probe ? 20 : cache_miss(33);
    if (s.rect.right <= s.rect.left || s.rect.bottom <= s.rect.top ||
        !GetWindowRect(c->app, &bounds)) return cache_miss(34);
    point.x = (s.rect.left + s.rect.right) / 2;
    point.y = (s.rect.top + s.rect.bottom) / 2;
    if (!PtInRect(&bounds, point)) return cache_miss(34);
    hit = WindowFromPoint(point);
    if (hit) GetWindowThreadProcessId(hit, &hit_pid);
    if (!hit || hit_pid != pid || GetAncestor(hit, GA_ROOT) != c->app || !IsWindowEnabled(hit)) return cache_miss(35);
    if (probe) return 0;
    if (!ScreenToClient(hit, &point)) return cache_miss(36);
    if (setup_canceled()) return 30;
    if (!PostMessageW(hit, WM_MOUSEMOVE, 0, MAKELPARAM(point.x, point.y)) ||
        !PostMessageW(hit, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(point.x, point.y)) ||
        !PostMessageW(hit, WM_LBUTTONUP, 0, MAKELPARAM(point.x, point.y))) return 9;
    return 0;
}

/* Account is retained only from a complete unique state scan. Rewalk its
 * parent and check the live rectangle and window before sending input. */
static int cached_account(StorageCache *c, NavigationCache *nav, BOOL probe)
{
    Search s = {0}; DWORD pid = 0, hit_pid = 0; RECT original, refreshed, bounds;
    CONTROLTYPEID type = 0; BSTR name = NULL; HWND hit; POINT point;
    GetWindowThreadProcessId(c->app, &pid);
    if (!pid || pid != c->pid || pid != nav->pid || nav->app != c->app ||
        !IsWindowVisible(c->app) || !IsWindowEnabled(c->app) || !nav->account || !nav->parent)
        return cache_miss(40);
    if (FAILED(IUIAutomationElement_get_CurrentControlType(nav->account, &type)) || type != 50020 ||
        FAILED(IUIAutomationElement_get_CurrentName(nav->account, &name))) {
        SysFreeString(name); return cache_miss(41);
    }
    if (!name || _wcsicmp(name, L"My Account")) { SysFreeString(name); return cache_miss(41); }
    SysFreeString(name);
    if (FAILED(IUIAutomationElement_get_CurrentBoundingRectangle(nav->account, &original)) ||
        original.right <= original.left || original.bottom <= original.top) return cache_miss(42);
    s.label = L"My Account"; s.type = 50020; s.app = c->app; s.uia = c->uia;
    s.condition = c->all; s.deadline = GetTickCount64() + 40000;
    search_tree(&s, c->app, nav->parent, 0);
    if (s.incomplete || s.matches != 1 || !EqualRect(&s.rect, &original) ||
        FAILED(IUIAutomationElement_get_CurrentBoundingRectangle(nav->account, &refreshed)) ||
        !EqualRect(&original, &refreshed) || !GetWindowRect(c->app, &bounds)) return cache_miss(43);
    point.x = (original.left + original.right) / 2; point.y = (original.top + original.bottom) / 2;
    if (!PtInRect(&bounds, point)) return cache_miss(44);
    hit = WindowFromPoint(point);
    if (hit) GetWindowThreadProcessId(hit, &hit_pid);
    if (!hit || hit_pid != pid || GetAncestor(hit, GA_ROOT) != c->app || !IsWindowEnabled(hit)) return cache_miss(45);
    if (probe) return 0;
    if (!ScreenToClient(hit, &point)) return cache_miss(46);
    if (setup_canceled()) return 30;
    if (!PostMessageW(hit, WM_MOUSEMOVE, 0, MAKELPARAM(point.x, point.y)) ||
        !PostMessageW(hit, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(point.x, point.y)) ||
        !PostMessageW(hit, WM_LBUTTONUP, 0, MAKELPARAM(point.x, point.y))) return 9;
    return 0;
}

static BOOL validate_prompt_element(StorageCache *c, HWND window, IUIAutomationElement *element,
                                    IUIAutomationElement *parent, const WCHAR *label,
                                    CONTROLTYPEID wanted_type, RECT *rect)
{
    Search s = {0}; CONTROLTYPEID type = 0; BSTR name = NULL; RECT refreshed;
    if (!element || !parent || FAILED(IUIAutomationElement_get_CurrentControlType(element, &type)) ||
        type != wanted_type || FAILED(IUIAutomationElement_get_CurrentName(element, &name))) {
        SysFreeString(name); return FALSE;
    }
    if (!name || _wcsicmp(name, label)) { SysFreeString(name); return FALSE; }
    SysFreeString(name);
    if (FAILED(IUIAutomationElement_get_CurrentBoundingRectangle(element, rect)) ||
        rect->right <= rect->left || rect->bottom <= rect->top) return FALSE;
    s.label = label; s.type = wanted_type; s.app = c->app; s.uia = c->uia;
    s.condition = c->all; s.deadline = GetTickCount64() + 40000;
    search_tree(&s, window, parent, 0);
    return !s.incomplete && s.matches == 1 && EqualRect(&s.rect, rect) &&
           SUCCEEDED(IUIAutomationElement_get_CurrentBoundingRectangle(element, &refreshed)) &&
           EqualRect(rect, &refreshed);
}

static int cached_prompt(StorageCache *c, NavigationCache *nav, BOOL license)
{
    HWND window = license ? nav->license_window : nav->trial_window, hit;
    DWORD pid = 0, window_pid = 0, hit_pid = 0; WCHAR cls[128]; RECT first, second, bounds; POINT point;
    GetWindowThreadProcessId(c->app, &pid);
    if (window) GetWindowThreadProcessId(window, &window_pid);
    if (!pid || pid != c->pid || pid != nav->pid || nav->app != c->app || window_pid != pid ||
        !window || !IsWindowVisible(window) || !IsWindowEnabled(window) ||
        !GetClassNameW(window, cls, 128) || wcsncmp(cls, L"Qt", 2) || !wcsstr(cls, L"QWindow"))
        return cache_miss(60);
    if (license) {
        if (GetWindow(window, GW_OWNER) != c->app ||
            !validate_prompt_element(c, window, nav->unauthorized, nav->unauthorized_parent, L"Unauthorized", 50020, &first) ||
            !validate_prompt_element(c, window, nav->start, nav->start_parent, L"Start StreamFab", 50000, &second))
            return cache_miss(61);
        if (setup_canceled()) return 30;
        return PostMessageW(window, WM_CLOSE, 0, 0) ? 0 : 9;
    }
    if (!validate_prompt_element(c, window, nav->trial, nav->trial_parent, L"Start Free Trial", 50000, &first) ||
        !GetWindowRect(window, &bounds)) return cache_miss(62);
    point.x = (first.left + first.right) / 2; point.y = (first.top + first.bottom) / 2;
    if (!PtInRect(&bounds, point)) return cache_miss(63);
    hit = WindowFromPoint(point);
    if (hit) GetWindowThreadProcessId(hit, &hit_pid);
    if (!hit || hit_pid != pid || GetAncestor(hit, GA_ROOT) != window || !IsWindowEnabled(hit)) return cache_miss(64);
    if (!ScreenToClient(hit, &point)) return cache_miss(65);
    if (setup_canceled()) return 30;
    if (!PostMessageW(hit, WM_MOUSEMOVE, 0, MAKELPARAM(point.x, point.y)) ||
        !PostMessageW(hit, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(point.x, point.y)) ||
        !PostMessageW(hit, WM_LBUTTONUP, 0, MAKELPARAM(point.x, point.y))) return 9;
    return 0;
}

static int storage_session(HWND app, const WCHAR *dir)
{
    StorageCache c = {0}; NavigationCache nav = {0}; WCHAR req[32768], quit[32768], ready[32768], response[32768], temporary[32768];
    unsigned id = 0, last = 0; WCHAR command[64]; FILE *f; HRESULT hr;
    if (_snwprintf(req, 32768, L"%ls\\request", dir) < 0 ||
        _snwprintf(quit, 32768, L"%ls\\quit", dir) < 0 ||
        _snwprintf(ready, 32768, L"%ls\\ready", dir) < 0) return 2;
    c.app = app; GetWindowThreadProcessId(app, &c.pid);
    if (!c.pid || FAILED(CoInitializeEx(NULL, COINIT_MULTITHREADED))) return 4;
    hr = CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&c.uia);
    if (SUCCEEDED(hr)) hr = IUIAutomation_CreateTrueCondition(c.uia, &c.all);
    if (FAILED(hr) || !c.uia || !c.all) { hr = 5; goto done; }
    f = _wfopen(ready, L"w");
    if (!f) { hr = 5; goto done; }
    fputs("ready\n", f);
    if (fclose(f)) { hr = 5; goto done; }
    while (!setup_canceled() && GetFileAttributesW(quit) == INVALID_FILE_ATTRIBUTES) {
        int result, rebuilt = 0;
        f = _wfopen(req, L"r");
        if (!f) { Sleep(100); continue; }
        id = 0; command[0] = 0;
        if (fwscanf(f, L"%u %63ls", &id, command) != 2) id = 0;
        fclose(f);
        if (!id || id <= last) { Sleep(100); continue; }
        last = id;
        if (!wcscmp(command, L"state")) {
            result = read_state(app, &nav);
            goto respond;
        }
        if (!wcscmp(command, L"account") || !wcscmp(command, L"probe-account")) {
            result = cached_account(&c, &nav, !wcscmp(command, L"probe-account"));
            goto respond;
        }
        if (!wcscmp(command, L"trial") || !wcscmp(command, L"license")) {
            result = cached_prompt(&c, &nav, !wcscmp(command, L"license"));
            goto respond;
        }
        if (!wcscmp(command, L"prime-save")) {
            result = cache_rebuild(&c); rebuilt = 1;
            if (!result) result = c.save_count ? cached_save(&c, TRUE) : 20;
            goto respond;
        }
        if (!wcscmp(command, L"save") || !wcscmp(command, L"probe-save")) {
            BOOL probe = !wcscmp(command, L"probe-save");
            result = cached_save(&c, probe);
            if (result == 50 && !c.save_section && !probe) {
                result = cache_rebuild(&c); rebuilt = 1;
                if (!result) result = c.save_count ? cached_save(&c, FALSE) : 20;
            }
            goto respond;
        }
        result = cache_action(&c, command);
        if (result == 50) {
            result = cache_rebuild(&c); rebuilt = 1;
            if (!result) {
                result = cache_action(&c, command);
                if (result == 50) {
                    unsigned index = wcsstr(command, L"temp") ? 0 :
                                     (wcsstr(command, L"output") ? 1 : 2);
                    if (!c.count[index]) result = 20;
                }
            }
        }
respond:
        if (_snwprintf(response, 32768, L"%ls\\response-%u", dir, id) < 0 ||
            _snwprintf(temporary, 32768, L"%ls\\response-%u.tmp", dir, id) < 0) break;
        f = _wfopen(temporary, L"w");
        if (!f) break;
        fprintf(f, "result=%d rebuilt=%d nodes=%u reason=%u state=%u clean=%d\n", result, rebuilt, c.nodes, cache_reason, !wcscmp(command, L"state") ? discovered_state : 0,
                !wcscmp(command, L"probe-temp") && rebuilt && result == 0 ? (c.save_count == 0 ? 1 : 0) : -1);
        if (fclose(f) || !MoveFileExW(temporary, response, MOVEFILE_REPLACE_EXISTING)) break;
    }
    hr = 0;
done:
    navigation_clear(&nav);
    cache_clear(&c);
    if (c.all) IUIAutomationCondition_Release(c.all);
    if (c.uia) IUIAutomation_Release(c.uia);
    CoUninitialize();
    return (int)hr;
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
    if (!wcscmp(action, L"file-version")) return file_major_version(argv[2]);
    s.app = (HWND)(ULONG_PTR)wcstoull(argv[2], NULL, 0);
    if (!IsWindow(s.app) || !GetClassNameW(s.app, app_class, 128) ||
        wcsncmp(app_class, L"Qt", 2) || !wcsstr(app_class, L"QWindowIcon")) return 3;
    if (!wcscmp(action, L"state")) return read_state(s.app, NULL);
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
    if (!wcscmp(action, L"storage") && fast_storage_control(&s)) {
        discovered_count = 1; /* report the selected search path */
    } else {
        /* Discard every partial result before the original full search. */
        s.matches = s.nodes = s.button_count = 0;
        s.incomplete = FALSE; s.window = NULL;
        s.deadline = GetTickCount64() + 40000;
        EnumWindows(find_control, (LPARAM)&s);
    }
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
        !IsWindowEnabled(hit) || !ScreenToClient(hit, &point)) { hr = 8; goto done; }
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
    int result;
    FILE *out;
    if (argc == 4 && !wcscmp(argv[1], L"session"))
        return storage_session((HWND)(ULONG_PTR)wcstoull(argv[2], NULL, 0), argv[3]);
    result = run(argc, argv);
    if (argc != 4) return result;
    out = _wfopen(argv[3], L"w");
    if (out) { fprintf(out, "result=%d hwnd=%p count=%u major=%u state=%u\n", result, (void *)discovered_app, discovered_count, discovered_major, discovered_state); fclose(out); }
    return result;
}
