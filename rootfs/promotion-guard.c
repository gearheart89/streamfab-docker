/* Isolated UI Automation worker. Only owned StreamFab modal dialogs with
 * multiple high-confidence promotion indicators are candidates for closing. */
#define COBJMACROS
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <initguid.h>
#include <uiautomation.h>
#include <oleauto.h>
#include <stdio.h>
#include <wchar.h>
#include "promotion-policy.h"

#define CONTROL_CLASS L"StreamFabContainerRecoveryBar"
#define MAX_NODES 256
#define MAX_DEPTH 8

typedef struct {
    IUIAutomationCondition *condition;
    SFPromotionEvidence evidence;
    unsigned visited;
    BOOL complete;
} Scan;

static WCHAR app_path[32768];
static IUIAutomation *automation;
static IUIAutomationCondition *condition;
static BOOL dry_run;
static FILE *report;
static BOOL cache_enabled = TRUE;
typedef struct { HWND window, owner; DWORD pid; BOOL scanned; } SeenDialog;
static SeenDialog seen[64];

static SeenDialog *dialog_entry(HWND window, DWORD pid, HWND owner)
{
    SeenDialog *slot = NULL;
    unsigned i;
    for (i = 0; i < sizeof(seen) / sizeof(seen[0]); ++i) {
        if (seen[i].window == window && seen[i].pid == pid && seen[i].owner == owner) return &seen[i];
        if (!slot && !seen[i].window) slot = &seen[i];
    }
    /* Do not evict a still-open dialog: if full, fail open and skip it. */
    if (!slot) return NULL;
    slot->window = window; slot->pid = pid; slot->owner = owner; slot->scanned = FALSE;
    return slot;
}

static void forget_closed_dialogs(void)
{
    unsigned i;
    for (i = 0; i < sizeof(seen) / sizeof(seen[0]); ++i) {
        DWORD pid = 0;
        if (!seen[i].window) continue;
        if (IsWindow(seen[i].window)) GetWindowThreadProcessId(seen[i].window, &pid);
        if (!pid || pid != seen[i].pid || !IsWindowVisible(seen[i].window) ||
            GetWindow(seen[i].window, GW_OWNER) != seen[i].owner) {
            seen[i].window = NULL; seen[i].owner = NULL; seen[i].pid = 0; seen[i].scanned = FALSE;
        }
    }
}

static void scan_element(Scan *scan, IUIAutomationElement *element, unsigned depth)
{
    BSTR name = NULL;
    CONTROLTYPEID type = 0;
    IUIAutomationElementArray *children = NULL;
    HRESULT hr;
    int count = 0, i;
    if (depth > MAX_DEPTH || ++scan->visited > MAX_NODES) { scan->complete = FALSE; return; }
    hr = IUIAutomationElement_get_CurrentControlType(element, &type);
    if (FAILED(hr)) { scan->complete = FALSE; return; }
    if (type == 50000 || type == 50020) {
        hr = IUIAutomationElement_get_CurrentName(element, &name);
        if (FAILED(hr)) { scan->complete = FALSE; return; }
        if (name) sf_promotion_observe(&scan->evidence, type == 50000, name);
        SysFreeString(name);
    }
    hr = IUIAutomationElement_FindAll(element, TreeScope_Children, scan->condition, &children);
    if (FAILED(hr)) { scan->complete = FALSE; return; }
    if (!children) return;
    hr = IUIAutomationElementArray_get_Length(children, &count);
    if (FAILED(hr) || count < 0 || count > MAX_NODES) scan->complete = FALSE;
    else for (i = 0; i < count && scan->complete; ++i) {
        IUIAutomationElement *child = NULL;
        hr = IUIAutomationElementArray_GetElement(children, i, &child);
        if (FAILED(hr) || !child) { scan->complete = FALSE; break; }
        scan_element(scan, child, depth + 1);
        IUIAutomationElement_Release(child);
    }
    IUIAutomationElementArray_Release(children);
}

static BOOL valid_dialog(HWND window, DWORD *pid_out, HWND *owner_out)
{
    DWORD pid = 0, owner_pid = 0, size = (DWORD)(sizeof(app_path) / sizeof(app_path[0]));
    WCHAR path[32768];
    HANDLE process;
    HWND owner = GetWindow(window, GW_OWNER);
    BOOL match;
    if (!owner || !IsWindowVisible(window) || !IsWindowVisible(owner) || IsWindowEnabled(owner)) return FALSE;
    GetWindowThreadProcessId(window, &pid);
    GetWindowThreadProcessId(owner, &owner_pid);
    if (!pid || pid != owner_pid) return FALSE;
    process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return FALSE;
    match = QueryFullProcessImageNameW(process, 0, path, &size) && !_wcsicmp(path, app_path);
    CloseHandle(process);
    if (match) { *pid_out = pid; *owner_out = owner; }
    return match;
}

static BOOL CALLBACK examine(HWND window, LPARAM unused)
{
    DWORD pid, verify_pid;
    HWND owner, verify_owner;
    IUIAutomationElement *element = NULL;
    Scan scan = {.condition = condition, .complete = TRUE};
    SeenDialog *entry = NULL;
    ULONGLONG scan_started;
    (void)unused;
    if (!valid_dialog(window, &pid, &owner)) {
        if (report) fprintf(report, "scope_match=0\n");
        return TRUE;
    }
    if (cache_enabled) {
        entry = dialog_entry(window, pid, owner);
        if (!entry || entry->scanned) {
            if (report) fprintf(report, "scope_match=1 cached=1\n");
            return TRUE;
        }
        /* Even an incomplete or failed attempt counts as this dialog's scan. */
        entry->scanned = TRUE;
    }
    scan_started = GetTickCount64();
    if (FAILED(IUIAutomation_ElementFromHandle(automation, window, &element)) || !element) {
        if (report) fprintf(report, "scope_match=1 uia_unavailable=1\n");
        return TRUE;
    }
    scan_element(&scan, element, 0);
    IUIAutomationElement_Release(element);
    if (report) fprintf(report, "scope_match=1 complete=%d nodes=%u promotion=%d install=%d close=%d marketing=%d scan_ms=%llu\n",
                        scan.complete, scan.visited, sf_promotion_match(&scan.evidence),
                        scan.evidence.install_offer, scan.evidence.close_action, scan.evidence.marketing,
                        (unsigned long long)(GetTickCount64() - scan_started));
    if (!scan.complete || !sf_promotion_match(&scan.evidence)) return TRUE;
    if (!valid_dialog(window, &verify_pid, &verify_owner) || pid != verify_pid || owner != verify_owner) return TRUE;
    if (dry_run) fprintf(stderr, "Promotion guard: offer identified (dry run); dialog left open.\n");
    else {
        BOOL posted = PostMessageW(window, WM_CLOSE, 0, 0);
        if (report) {
            fprintf(report, "close_requested=%d\n", posted);
            if (posted) {
                Sleep(1000);
                fprintf(report, "still_visible=%d\n", IsWindow(window) && IsWindowVisible(window));
            }
        }
        if (posted) fprintf(stderr, "Promotion guard: requested closure of an identified installation offer.\n");
    }
    return TRUE;
}

int wmain(int argc, wchar_t **argv)
{
    unsigned absent = 0;
    HRESULT hr;
    HANDLE singleton = NULL;
    BOOL check = argc == 4 && (!_wcsicmp(argv[2], L"--check") || !_wcsicmp(argv[2], L"--close-test"));
    BOOL close_test = check && !_wcsicmp(argv[2], L"--close-test");
    BOOL benchmark = argc == 3 && !_wcsicmp(argv[2], L"--benchmark");
    if (argc < 2 || (argc > 3 && !check)) return 2;
    if (wcslen(argv[1]) >= sizeof(app_path) / sizeof(app_path[0])) return 2;
    wcscpy(app_path, argv[1]);
    dry_run = (check && !close_test) || benchmark || (argc == 3 && !_wcsicmp(argv[2], L"--dry-run"));
    cache_enabled = !check;
    if (argc == 3 && !dry_run) return 2;
    if (!check && !benchmark) {
        singleton = CreateMutexW(NULL, FALSE, L"Local\\StreamFabPromotionGuard");
        if (!singleton) return 3;
        if (GetLastError() == ERROR_ALREADY_EXISTS) { CloseHandle(singleton); return 0; }
    }
    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr)) { if (singleton) CloseHandle(singleton); return 3; }
    hr = CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&automation);
    if (SUCCEEDED(hr)) hr = IUIAutomation_CreateTrueCondition(automation, &condition);
    if (FAILED(hr) || !condition) {
        if (automation) IUIAutomation_Release(automation);
        CoUninitialize();
        if (singleton) CloseHandle(singleton);
        return 4;
    }
    if (check) {
        report = fopen(close_test ? "Z:\\tmp\\promotion-guard-close-test.txt" :
                                  "Z:\\tmp\\promotion-guard-check.txt", "w");
        if (report) {
            examine((HWND)(ULONG_PTR)wcstoul(argv[3], NULL, 0), 0);
            fprintf(report, "probe-complete\n");
            fclose(report);
        }
    } else if (benchmark) {
        FILETIME create, exit_time, kernel_before = {0}, user_before = {0}, kernel_after = {0}, user_after = {0};
        ULARGE_INTEGER kb, ub, ka, ua;
        ULONGLONG start = GetTickCount64();
        BOOL before_ok, after_ok;
        unsigned i;
        report = fopen("Z:\\tmp\\promotion-guard-benchmark-once.txt", "w");
        before_ok = GetProcessTimes(GetCurrentProcess(), &create, &exit_time, &kernel_before, &user_before);
        for (i = 0; i < 12; ++i) { forget_closed_dialogs(); EnumWindows(examine, 0); Sleep(3000); }
        after_ok = GetProcessTimes(GetCurrentProcess(), &create, &exit_time, &kernel_after, &user_after);
        kb.LowPart = kernel_before.dwLowDateTime; kb.HighPart = kernel_before.dwHighDateTime;
        ub.LowPart = user_before.dwLowDateTime; ub.HighPart = user_before.dwHighDateTime;
        ka.LowPart = kernel_after.dwLowDateTime; ka.HighPart = kernel_after.dwHighDateTime;
        ua.LowPart = user_after.dwLowDateTime; ua.HighPart = user_after.dwHighDateTime;
        if (report) {
            fprintf(report, "rounds=%u elapsed_ms=%llu", i, (unsigned long long)(GetTickCount64() - start));
            if (before_ok && after_ok)
                fprintf(report, " worker_cpu_ms=%llu", (unsigned long long)((ka.QuadPart - kb.QuadPart + ua.QuadPart - ub.QuadPart) / 10000));
            fprintf(report, "\nprobe-complete\n");
            fclose(report);
        }
    } else {
        for (;;) {
            if (FindWindowW(CONTROL_CLASS, NULL)) absent = 0;
            else if (++absent >= 20) break;
            forget_closed_dialogs();
            EnumWindows(examine, 0);
            Sleep(3000);
        }
    }
    IUIAutomationCondition_Release(condition);
    IUIAutomation_Release(automation);
    CoUninitialize();
    if (singleton) CloseHandle(singleton);
    return 0;
}
