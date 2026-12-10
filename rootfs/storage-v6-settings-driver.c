/* Isolated diagnostic for the version 6 settings dialog. */
#define COBJMACROS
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
#include <initguid.h>
#include <uiautomation.h>
#include <oleauto.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include "storage-v6-common.h"

typedef struct {
    IUIAutomationCondition *condition;
    RECT temp, output, checkbox, ok, cancel;
    RECT fields[32], buttons[64];
    unsigned temp_count, output_count, checkbox_count, ok_count, cancel_count, field_count, button_count, nodes;
    BOOL incomplete;
    ULONGLONG deadline;
} SettingsSearch;

typedef struct { HWND settings, picker; DWORD pid; unsigned count; } PickerSearch;

static BOOL CALLBACK find_picker(HWND window, LPARAM parameter)
{
    PickerSearch *s = (PickerSearch *)parameter;
    WCHAR cls[64]; DWORD pid = 0;
    if (!IsWindowVisible(window) || GetWindow(window, GW_OWNER) != s->settings) return TRUE;
    GetWindowThreadProcessId(window, &pid);
    if (pid == s->pid && GetClassNameW(window, cls, 64) && !wcscmp(cls, L"#32770")) {
        s->picker = window; s->count++;
    }
    return TRUE;
}

static int picker_action(const WCHAR *action, HWND settings)
{
    PickerSearch s = {0}; HWND owner, edit, button; DWORD owner_pid = 0, attrs; DWORD_PTR result;
    WCHAR cls[128], title[128], value[128]; const WCHAR *path;
    if (!IsWindow(settings) || !IsWindowVisible(settings) || !expected_process(settings, &s.pid) ||
        !GetClassNameW(settings, cls, 128) || wcsncmp(cls, L"Qt", 2) || !wcsstr(cls, L"QWindowIcon") ||
        !GetWindowTextW(settings, title, 128) || wcscmp(title, L"Settings")) return 3;
    owner = GetWindow(settings, GW_OWNER);
    if (!owner || !expected_process(owner, &owner_pid) || owner_pid != s.pid) return 4;
    s.settings = settings;
    EnumWindows(find_picker, (LPARAM)&s);
    if (s.count != 1) return s.count ? 21 : 20;
    if (!_wcsicmp(action, L"probe-picker")) return 0;
    if (!_wcsicmp(action, L"select-temp")) path = L"E:\\StreamFab";
    else if (!_wcsicmp(action, L"select-output")) path = L"D:\\Downloads";
    else return 2;
    attrs = GetFileAttributesW(path);
    if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY)) return 11;
    edit = GetDlgItem(s.picker, 1152); button = GetDlgItem(s.picker, IDOK);
    if (!edit || !button || !IsWindowVisible(edit) || !IsWindowEnabled(edit) ||
        !IsWindowVisible(button) || !IsWindowEnabled(button)) return 13;
    if (!GetClassNameW(edit, cls, 128) || wcscmp(cls, L"Edit") ||
        !GetClassNameW(button, cls, 128) || wcscmp(cls, L"Button")) return 14;
    if (canceled()) return 30;
    if (!SendMessageTimeoutW(edit, WM_SETTEXT, 0, (LPARAM)path, SMTO_ABORTIFHUNG, 3000, &result) || !result) return 15;
    if (!SendMessageTimeoutW(edit, WM_GETTEXT, 128, (LPARAM)value, SMTO_ABORTIFHUNG, 3000, &result) || wcscmp(value, path)) return 16;
    if (canceled()) return 30;
    return PostMessageW(button, BM_CLICK, 0, 0) ? 0 : 17;
}

static void settings_scan(SettingsSearch *s, IUIAutomationElement *element, unsigned depth)
{
    IUIAutomationElementArray *children = NULL;
    CONTROLTYPEID type = 0; BSTR name = NULL; RECT rect = {0}; int count = 0, i;
    if (s->incomplete || depth > 24 || ++s->nodes > 1024 || GetTickCount64() >= s->deadline) {
        s->incomplete = TRUE; return;
    }
    if (FAILED(IUIAutomationElement_get_CurrentControlType(element, &type))) { s->incomplete = TRUE; return; }
    if (type == 50000 || type == 50002 || type == 50004 || type == 50020) {
        if (FAILED(IUIAutomationElement_get_CurrentName(element, &name)) ||
            FAILED(IUIAutomationElement_get_CurrentBoundingRectangle(element, &rect))) {
            SysFreeString(name); s->incomplete = TRUE; return;
        }
        if (type == 50020 && name && !_wcsicmp(name, L"Temp Directory")) { s->temp = rect; s->temp_count++; }
        else if (type == 50020 && name && !_wcsicmp(name, L"Output Directory")) { s->output = rect; s->output_count++; }
        else if (type == 50002 && name && !_wcsicmp(name, L"Open the folder automatically after the download finished")) {
            s->checkbox = rect; s->checkbox_count++;
        } else if (type == 50000 && name && !_wcsicmp(name, L"OK")) { s->ok = rect; s->ok_count++; }
        else if (type == 50000 && name && !_wcsicmp(name, L"Cancel")) { s->cancel = rect; s->cancel_count++; }
        if (type == 50004 && s->field_count < 32) s->fields[s->field_count++] = rect;
        if (type == 50000 && (!name || !*name) && s->button_count < 64) s->buttons[s->button_count++] = rect;
        if ((type == 50004 && s->field_count == 32) || (type == 50000 && s->button_count == 64)) s->incomplete = TRUE;
        SysFreeString(name);
    }
    if (FAILED(IUIAutomationElement_FindAll(element, TreeScope_Children, s->condition, &children))) {
        s->incomplete = TRUE; return;
    }
    if (!children) return;
    if (FAILED(IUIAutomationElementArray_get_Length(children, &count))) s->incomplete = TRUE;
    for (i = 0; i < count && !s->incomplete; i++) {
        IUIAutomationElement *child = NULL;
        if (FAILED(IUIAutomationElementArray_GetElement(children, i, &child)) || !child) { s->incomplete = TRUE; break; }
        settings_scan(s, child, depth + 1);
        IUIAutomationElement_Release(child);
    }
    IUIAutomationElementArray_Release(children);
}

static unsigned directory_button(SettingsSearch *s, RECT label, RECT *result)
{
    unsigned i, j, count = 0;
    for (i = 0; i < s->field_count; i++) {
        RECT f = s->fields[i];
        if (abs(f.left - label.left) > 8 || f.top < label.bottom || f.top - label.bottom > 40) continue;
        for (j = 0; j < s->button_count; j++) {
            RECT b = s->buttons[j];
            if (abs(b.left - f.right) > 4 || b.right <= b.left || b.top < f.top || b.bottom > f.bottom) continue;
            *result = b; count++;
        }
    }
    return count;
}

static int run_settings(const WCHAR *action, HWND window, SettingsSearch *s)
{
    DWORD pid = 0, owner_pid = 0, hit_pid = 0; HWND owner, hit; WCHAR cls[128], title[128];
    IUIAutomation *automation = NULL; IUIAutomationElement *root = NULL; HRESULT hr;
    RECT target = {0}, bounds; POINT point; BOOL click = FALSE; unsigned count = 0;
    if (!_wcsicmp(action, L"probe-picker") || !_wcsicmp(action, L"select-temp") ||
        !_wcsicmp(action, L"select-output")) return picker_action(action, window);
    if (!IsWindow(window) || !IsWindowVisible(window) || !IsWindowEnabled(window) ||
        !expected_process(window, &pid) || !GetClassNameW(window, cls, 128) ||
        wcsncmp(cls, L"Qt", 2) || !wcsstr(cls, L"QWindowIcon") ||
        !GetWindowTextW(window, title, 128) || wcscmp(title, L"Settings")) return 3;
    owner = GetWindow(window, GW_OWNER);
    if (!owner || !expected_process(owner, &owner_pid) || owner_pid != pid) return 4;
    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr)) return 5;
    hr = CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&automation);
    if (SUCCEEDED(hr)) hr = IUIAutomation_ElementFromHandle(automation, window, &root);
    if (SUCCEEDED(hr)) hr = IUIAutomation_CreateTrueCondition(automation, &s->condition);
    if (SUCCEEDED(hr) && root && s->condition) { s->deadline = GetTickCount64() + 40000; settings_scan(s, root, 0); }
    else s->incomplete = TRUE;
    if (s->condition) IUIAutomationCondition_Release(s->condition);
    if (root) IUIAutomationElement_Release(root);
    if (automation) IUIAutomation_Release(automation);
    CoUninitialize();
    if (s->incomplete) return 6;
    if (s->temp_count != 1 || s->output_count != 1 || s->checkbox_count != 1 || s->ok_count != 1 || s->cancel_count != 1) return 21;
    if (!_wcsicmp(action, L"probe-temp") || !_wcsicmp(action, L"temp")) count = directory_button(s, s->temp, &target);
    else if (!_wcsicmp(action, L"probe-output") || !_wcsicmp(action, L"output")) count = directory_button(s, s->output, &target);
    else if (!_wcsicmp(action, L"probe-checkbox") || !_wcsicmp(action, L"checkbox")) { target = s->checkbox; count = 1; }
    else if (!_wcsicmp(action, L"probe-ok") || !_wcsicmp(action, L"ok")) { target = s->ok; count = 1; }
    else if (!_wcsicmp(action, L"probe-cancel") || !_wcsicmp(action, L"cancel")) { target = s->cancel; count = 1; }
    else return 2;
    if (count != 1 || target.right <= target.left || target.bottom <= target.top) return 22;
    click = wcsncmp(action, L"probe-", 6) != 0;
    if (!click) return 0;
    point.x = !_wcsicmp(action, L"checkbox") ? target.left + 8 : (target.left + target.right) / 2;
    point.y = (target.top + target.bottom) / 2;
    if (canceled() || !IsWindowVisible(window) || !IsWindowEnabled(window) ||
        !GetWindowRect(window, &bounds) || !PtInRect(&bounds, point)) return 7;
    hit = WindowFromPoint(point);
    if (hit) GetWindowThreadProcessId(hit, &hit_pid);
    if (!hit || hit_pid != pid || GetAncestor(hit, GA_ROOT) != window || !IsWindowEnabled(hit) ||
        !ScreenToClient(hit, &point) || canceled()) return 8;
    return PostMessageW(hit, WM_MOUSEMOVE, 0, MAKELPARAM(point.x, point.y)) &&
           PostMessageW(hit, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(point.x, point.y)) &&
           PostMessageW(hit, WM_LBUTTONUP, 0, MAKELPARAM(point.x, point.y)) ? 0 : 9;
}

int wmain(int argc, WCHAR **argv)
{
    SettingsSearch search = {0}; FILE *out; int result;
    if (argc != 4) return 2;
    result = run_settings(argv[1], (HWND)(ULONG_PTR)wcstoull(argv[2], NULL, 0), &search);
    out = _wfopen(argv[3], L"w");
    if (out) {
        fprintf(out, "result=%d nodes=%u temp=%u output=%u checkbox=%u ok=%u fields=%u buttons=%u incomplete=%d\n",
                result, search.nodes, search.temp_count, search.output_count, search.checkbox_count,
                search.ok_count, search.field_count, search.button_count, search.incomplete);
        fclose(out);
    }
    return result;
}
