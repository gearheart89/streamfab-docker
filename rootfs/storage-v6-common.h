#ifndef STREAMFAB_V6_COMMON_H
#define STREAMFAB_V6_COMMON_H

static BOOL expected_process(HWND window, DWORD *pid)
{
    WCHAR path[32768]; DWORD length = 32768, ignored = 0, size; HANDLE process; void *data;
    VS_FIXEDFILEINFO *info = NULL; UINT info_size = 0; BOOL ok = FALSE;
    GetWindowThreadProcessId(window, pid);
    if (!*pid || !(process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, *pid))) return FALSE;
    if (!QueryFullProcessImageNameW(process, 0, path, &length)) { CloseHandle(process); return FALSE; }
    CloseHandle(process);
    if (_wcsicmp(path, L"C:\\Program Files\\DVDFab\\StreamFab\\StreamFab64.exe") &&
        _wcsicmp(path, L"C:\\Program Files\\StreamFab\\StreamFab64.exe")) return FALSE;
    size = GetFileVersionInfoSizeW(path, &ignored);
    if (!size || size > 16 * 1024 * 1024 || !(data = malloc(size))) return FALSE;
    if (GetFileVersionInfoW(path, 0, size, data) &&
        VerQueryValueW(data, L"\\", (void **)&info, &info_size) && info &&
        info_size >= sizeof(*info) && info->dwSignature == 0xfeef04bd && HIWORD(info->dwFileVersionMS) == 6)
        ok = TRUE;
    free(data); return ok;
}

static inline BOOL canceled(void)
{
    WCHAR path[32768]; DWORD size = GetEnvironmentVariableW(L"STREAMFAB_SETUP_CANCEL", path, 32768);
    return !size || size >= 32768 || GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

static inline BOOL expected_updater(HWND window, DWORD *pid)
{
    WCHAR path[32768]; DWORD length = 32768; HANDLE process; BOOL ok;
    GetWindowThreadProcessId(window, pid);
    if (!*pid || !(process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, *pid))) return FALSE;
    ok = QueryFullProcessImageNameW(process, 0, path, &length) &&
        (!_wcsicmp(path, L"C:\\Program Files\\DVDFab\\StreamFab\\StreamUpdate.exe") ||
         !_wcsicmp(path, L"C:\\Program Files\\StreamFab\\StreamUpdate.exe"));
    CloseHandle(process);
    return ok;
}

#endif
