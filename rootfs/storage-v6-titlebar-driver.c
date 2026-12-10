/* Read-only bounded scan of the main window's title bar. */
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

static FILE *out;
static RECT main_rect;
static unsigned nodes, buttons;
static BOOL incomplete;
static ULONGLONG deadline;

static void scan(IUIAutomationCondition *condition, IUIAutomationElement *element, unsigned depth)
{
    RECT rect = {0}; CONTROLTYPEID type = 0; IUIAutomationElementArray *children = NULL;
    int count = 0, i;
    if (incomplete || depth > 24 || ++nodes > 1024 || GetTickCount64() >= deadline) { incomplete = TRUE; return; }
    if (FAILED(IUIAutomationElement_get_CurrentBoundingRectangle(element, &rect)) ||
        FAILED(IUIAutomationElement_get_CurrentControlType(element, &type))) { incomplete = TRUE; return; }
    /* Empty rectangles are not evidence that a whole subtree is offscreen. */
    if (depth && rect.right > rect.left && rect.bottom > rect.top &&
        (rect.top >= main_rect.top + 64 || rect.bottom <= main_rect.top ||
         rect.right <= main_rect.right - 220 || rect.left >= main_rect.right)) return;
    if (type == 50000 && rect.right > rect.left && rect.bottom > rect.top &&
        rect.left >= main_rect.right - 220 && rect.right <= main_rect.right &&
        rect.top >= main_rect.top && rect.bottom <= main_rect.top + 64) {
        BSTR name = NULL;
        if (FAILED(IUIAutomationElement_get_CurrentName(element, &name))) { incomplete = TRUE; return; }
        fwprintf(out, L"button=%u depth=%u name_empty=%d rect=%ld,%ld,%ld,%ld\n", ++buttons, depth,
                 !name || !*name, rect.left, rect.top, rect.right, rect.bottom);
        SysFreeString(name);
    }
    if (FAILED(IUIAutomationElement_FindAll(element, TreeScope_Children, condition, &children))) { incomplete = TRUE; return; }
    if (!children) return;
    if (FAILED(IUIAutomationElementArray_get_Length(children, &count))) incomplete = TRUE;
    for (i = 0; i < count && !incomplete; i++) {
        IUIAutomationElement *child = NULL;
        if (FAILED(IUIAutomationElementArray_GetElement(children, i, &child)) || !child) { incomplete = TRUE; break; }
        scan(condition, child, depth + 1);
        IUIAutomationElement_Release(child);
    }
    IUIAutomationElementArray_Release(children);
}

int wmain(int argc, WCHAR **argv)
{
    HWND window; DWORD pid = 0; WCHAR cls[128]; IUIAutomation *uia = NULL; IUIAutomationElement *root = NULL;
    IUIAutomationCondition *condition = NULL; HRESULT hr;
    if (argc != 3) return 2;
    window = (HWND)(ULONG_PTR)wcstoull(argv[1], NULL, 0);
    out = _wfopen(argv[2], L"w, ccs=UTF-8");
    if (!out) return 3;
    if (!IsWindow(window) || !IsWindowVisible(window) || !IsWindowEnabled(window) ||
        GetWindow(window, GW_OWNER) || !expected_process(window, &pid) ||
        !GetClassNameW(window, cls, 128) || wcsncmp(cls, L"Qt", 2) || !wcsstr(cls, L"QWindowIcon") ||
        !GetWindowRect(window, &main_rect)) { fclose(out); return 4; }
    fwprintf(out, L"main_rect=%ld,%ld,%ld,%ld\n", main_rect.left, main_rect.top, main_rect.right, main_rect.bottom);
    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr)) { fclose(out); return 5; }
    hr = CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&uia);
    if (SUCCEEDED(hr)) hr = IUIAutomation_ElementFromHandle(uia, window, &root);
    if (SUCCEEDED(hr)) hr = IUIAutomation_CreateTrueCondition(uia, &condition);
    if (SUCCEEDED(hr) && root && condition) { deadline = GetTickCount64() + 40000; scan(condition, root, 0); }
    else incomplete = TRUE;
    if (condition) IUIAutomationCondition_Release(condition);
    if (root) IUIAutomationElement_Release(root);
    if (uia) IUIAutomation_Release(uia);
    CoUninitialize();
    fwprintf(out, L"nodes=%u buttons=%u incomplete=%d\nprobe-complete\n", nodes, buttons, incomplete);
    fclose(out); return 0;
}
