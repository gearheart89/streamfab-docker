/* Experimental isolated version 6 prompt driver. Never writes application data. */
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

typedef struct {
    IUIAutomationCondition *condition;
    const WCHAR *label;
    RECT rect;
    unsigned count, nodes;
    unsigned offer_count, question_count, update_count;
    BOOL updater;
    BOOL incomplete;
    ULONGLONG deadline;
} Search;

static void scan(Search *s, IUIAutomationElement *element, unsigned depth)
{
    IUIAutomationElementArray *children = NULL;
    CONTROLTYPEID type = 0;
    BSTR name = NULL;
    int count = 0, i;
    if (s->incomplete || depth > 24 || ++s->nodes > 1024 || GetTickCount64() >= s->deadline) {
        s->incomplete = TRUE; return;
    }
    if (FAILED(IUIAutomationElement_get_CurrentControlType(element, &type))) { s->incomplete = TRUE; return; }
    if (type == 50000 || (s->updater && type == 50020)) {
        if (FAILED(IUIAutomationElement_get_CurrentName(element, &name))) { s->incomplete = TRUE; return; }
        if (type == 50000 && name && !_wcsicmp(name, s->label)) {
            s->count++;
            if (FAILED(IUIAutomationElement_get_CurrentBoundingRectangle(element, &s->rect))) s->incomplete = TRUE;
        }
        if (s->updater && name) {
            if (type == 50020 && !_wcsicmp(name, L"New versions of product(s) detected.")) s->offer_count++;
            if (type == 50020 && !_wcsicmp(name, L"Would you like to update now?")) s->question_count++;
            if (type == 50000 && !_wcsicmp(name, L"Update Now")) s->update_count++;
        }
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
        scan(s, child, depth + 1);
        IUIAutomationElement_Release(child);
    }
    IUIAutomationElementArray_Release(children);
}

#include "storage-v6-common.h"

static int run(const WCHAR *action, HWND window, Search *s)
{
    DWORD pid = 0, owner_pid = 0, hit_pid = 0; HWND owner, hit; WCHAR cls[128], title[128];
    RECT bounds; POINT point; HRESULT hr; BOOL click;
    IUIAutomation *automation = NULL; IUIAutomationElement *root = NULL;
    BOOL updater = !_wcsicmp(action, L"cancel-updater") || !_wcsicmp(action, L"probe-updater");
    s->updater = updater;
    click = !_wcsicmp(action, L"try") || !_wcsicmp(action, L"start") || !_wcsicmp(action, L"cancel-updater");
    if (!_wcsicmp(action, L"try") || !_wcsicmp(action, L"probe-try")) s->label = L"Try";
    else if (!_wcsicmp(action, L"start") || !_wcsicmp(action, L"probe-start")) s->label = L"Start";
    else if (updater) s->label = L"Cancel";
    else return 2;
    if (!IsWindow(window) || !IsWindowVisible(window) || !IsWindowEnabled(window) ||
        !(updater ? expected_updater(window, &pid) : expected_process(window, &pid)) || !GetClassNameW(window, cls, 128) ||
        wcsncmp(cls, L"Qt", 2) || !wcsstr(cls, L"QWindow")) return 3;
    owner = GetWindow(window, GW_OWNER);
    if (updater) {
        if (owner || !GetWindowTextW(window, title, 128) || wcscmp(title, L"LiveUpdate")) return 4;
    } else if (!_wcsicmp(s->label, L"Try")) {
        if (owner || !wcsstr(cls, L"QWindowIcon")) return 4;
    } else {
        if (!owner || !expected_process(owner, &owner_pid) || owner_pid != pid || IsWindowVisible(owner)) return 4;
    }
    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr)) return 5;
    hr = CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&automation);
    if (SUCCEEDED(hr)) hr = IUIAutomation_ElementFromHandle(automation, window, &root);
    if (SUCCEEDED(hr)) hr = IUIAutomation_CreateTrueCondition(automation, &s->condition);
    if (SUCCEEDED(hr) && root && s->condition) { s->deadline = GetTickCount64() + 40000; scan(s, root, 0); }
    else s->incomplete = TRUE;
    if (s->condition) IUIAutomationCondition_Release(s->condition);
    if (root) IUIAutomationElement_Release(root);
    if (automation) IUIAutomation_Release(automation);
    CoUninitialize();
    if (s->incomplete) return 6;
    if (updater && (s->offer_count != 1 || s->question_count != 1 || s->update_count != 1)) return 21;
    if (!s->count) return 20;
    if (s->count != 1 || s->rect.right <= s->rect.left || s->rect.bottom <= s->rect.top) return 21;
    if (!click) return 0;
    point.x = (s->rect.left + s->rect.right) / 2; point.y = (s->rect.top + s->rect.bottom) / 2;
    if (canceled() || !IsWindowVisible(window) || !IsWindowEnabled(window) ||
        !GetWindowRect(window, &bounds) || !PtInRect(&bounds, point)) return 7;
    hit = WindowFromPoint(point);
    if (hit) GetWindowThreadProcessId(hit, &hit_pid);
    /* The updater can appear behind StreamFab's tutorial after Start.  Raise
       only the fully identified update offer, then repeat the hit test before
       sending any input.  Never raise an unrecognized or incomplete dialog. */
    if (updater && (!hit || hit_pid != pid || GetAncestor(hit, GA_ROOT) != window)) {
        if (canceled() || !IsWindowVisible(window) || !IsWindowEnabled(window) ||
            !SetWindowPos(window, HWND_TOP, 0, 0, 0, 0,
                          SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE)) return 8;
        if (canceled() || !expected_updater(window, &owner_pid) || owner_pid != pid ||
            !IsWindowVisible(window) || !IsWindowEnabled(window) ||
            !GetWindowRect(window, &bounds) || !PtInRect(&bounds, point)) return 7;
        hit = WindowFromPoint(point);
        hit_pid = 0;
        if (hit) GetWindowThreadProcessId(hit, &hit_pid);
    }
    if (!hit || hit_pid != pid || GetAncestor(hit, GA_ROOT) != window || !IsWindowEnabled(hit) ||
        !ScreenToClient(hit, &point) || canceled()) return 8;
    return PostMessageW(hit, WM_MOUSEMOVE, 0, MAKELPARAM(point.x, point.y)) &&
           PostMessageW(hit, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(point.x, point.y)) &&
           PostMessageW(hit, WM_LBUTTONUP, 0, MAKELPARAM(point.x, point.y)) ? 0 : 9;
}

int wmain(int argc, WCHAR **argv)
{
    Search search = {0}; FILE *out; int result;
    if (argc != 4) return 2;
    result = run(argv[1], (HWND)(ULONG_PTR)wcstoull(argv[2], NULL, 0), &search);
    out = _wfopen(argv[3], L"w");
    if (out) { fprintf(out, "result=%d matches=%u nodes=%u incomplete=%d\n", result, search.count, search.nodes, search.incomplete); fclose(out); }
    return result;
}
