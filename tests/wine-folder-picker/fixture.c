/* Standalone folder-picker comparison; writes only a result report. */
#define COBJMACROS
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <stdio.h>
#include <wchar.h>

int wmain(int argc, WCHAR **argv)
{
    IFileOpenDialog *dialog = NULL;
    IShellItem *initial = NULL, *selected = NULL;
    FILEOPENDIALOGOPTIONS options;
    PWSTR path = NULL;
    HRESULT hr;
    FILE *out;
    HMODULE experimental = NULL;
    WCHAR initial_path[32768], mode[32];
    DWORD initial_len, mode_len;
    if (argc < 1 || argc > 3) return 2;
    if (argc == 3) {
        WCHAR dll_path[32768]; WCHAR *name;
        HMODULE module;
        if (!GetModuleFileNameW(NULL, dll_path, 32768) || !(name = wcsrchr(dll_path, L'\\'))) return 5;
        if ((size_t)(name + 1 - dll_path) + 14 >= 32768) return 5;
        wcscpy(name + 1, L"comdlg32.dll");
        module = LoadLibraryW(dll_path);
        if (!module) {
            FILE *ready = _wfopen(argv[2], L"w");
            if (ready) { fwprintf(ready, L"load_error=%lu\n", (unsigned long)GetLastError()); fclose(ready); }
            return 5;
        }
        experimental = module;
    }
    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (FAILED(hr)) return 3;
    if (experimental) {
        typedef HRESULT (WINAPI *GetClassObject)(REFCLSID, REFIID, void **);
        GetClassObject get_class = (GetClassObject)GetProcAddress(experimental, "DllGetClassObject");
        IClassFactory *factory = NULL;
        hr = get_class ? get_class(&CLSID_FileOpenDialog, &IID_IClassFactory, (void **)&factory) : E_NOINTERFACE;
        if (SUCCEEDED(hr)) hr = IClassFactory_CreateInstance(factory, NULL, &IID_IFileOpenDialog, (void **)&dialog);
        if (factory) IClassFactory_Release(factory);
    } else {
        hr = CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER,
                              &IID_IFileOpenDialog, (void **)&dialog);
    }
    if (SUCCEEDED(hr)) hr = IFileOpenDialog_GetOptions(dialog, &options);
    mode_len = GetEnvironmentVariableW(L"FOLDER_FIXTURE_MODE", mode, 32);
    if (SUCCEEDED(hr)) hr = IFileOpenDialog_SetOptions(dialog, options | FOS_FORCEFILESYSTEM |
        ((mode_len && !lstrcmpW(mode, L"file")) ? 0 : FOS_PICKFOLDERS));
    if (SUCCEEDED(hr)) hr = IFileOpenDialog_SetTitle(dialog, L"Folder picker fixture");
    if (argc == 3) {
        WCHAR module_path[32768] = L"";
        HMODULE module = NULL;
        if (dialog) GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            (LPCWSTR)(ULONG_PTR)dialog->lpVtbl->Show, &module);
        FILE *ready = _wfopen(argv[2], L"w");
        if (module) GetModuleFileNameW(module, module_path, 32768);
        if (ready) { fwprintf(ready, L"setup_hr=0x%08lx module=%ls\n", (unsigned long)hr, module_path); fclose(ready); }
    }
    initial_len = GetEnvironmentVariableW(L"FOLDER_FIXTURE_INITIAL", initial_path, 32768);
    if (!initial_len || initial_len >= 32768) lstrcpyW(initial_path, argc == 1 ? L"C:\\Windows" : L"D:\\Downloads");
    if (SUCCEEDED(hr) && SUCCEEDED(SHCreateItemFromParsingName(initial_path, NULL, &IID_IShellItem, (void **)&initial)))
        IFileOpenDialog_SetFolder(dialog, initial);
    if (SUCCEEDED(hr)) hr = IFileOpenDialog_Show(dialog, NULL);
    if (SUCCEEDED(hr)) hr = IFileOpenDialog_GetResult(dialog, &selected);
    if (SUCCEEDED(hr)) hr = IShellItem_GetDisplayName(selected, SIGDN_FILESYSPATH, &path);
    out = argc >= 2 ? _wfopen(argv[1], L"w") : _wfopen(L"C:\\CODEX\\Streamfab to Docker\\diagnostics\\wine-folder-experiment\\windows-root-result.txt", L"w");
    if (out) {
        fwprintf(out, L"hr=0x%08lx path=%ls\n", (unsigned long)hr, path ? path : L"<none>");
        fclose(out);
    }
    CoTaskMemFree(path);
    if (selected) IShellItem_Release(selected);
    if (initial) IShellItem_Release(initial);
    if (dialog) IFileOpenDialog_Release(dialog);
    CoUninitialize();
    return (argc == 1 || out) ? 0 : 4;
}
