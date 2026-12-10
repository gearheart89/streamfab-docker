/* Standalone folder-picker comparison; writes only a result report. */
#define COBJMACROS
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <stdio.h>

int wmain(int argc, WCHAR **argv)
{
    IFileOpenDialog *dialog = NULL;
    IShellItem *initial = NULL, *selected = NULL;
    FILEOPENDIALOGOPTIONS options;
    PWSTR path = NULL;
    HRESULT hr;
    FILE *out;
    if (argc != 1 && argc != 2) return 2;
    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (FAILED(hr)) return 3;
    hr = CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER,
                          &IID_IFileOpenDialog, (void **)&dialog);
    if (SUCCEEDED(hr)) hr = IFileOpenDialog_GetOptions(dialog, &options);
    if (SUCCEEDED(hr)) hr = IFileOpenDialog_SetOptions(dialog, options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    if (SUCCEEDED(hr)) hr = IFileOpenDialog_SetTitle(dialog, L"Folder picker fixture");
    if (SUCCEEDED(hr) && SUCCEEDED(SHCreateItemFromParsingName(argc == 1 ? L"C:\\Windows" : L"D:\\Downloads", NULL, &IID_IShellItem, (void **)&initial)))
        IFileOpenDialog_SetFolder(dialog, initial);
    if (SUCCEEDED(hr)) hr = IFileOpenDialog_Show(dialog, NULL);
    if (SUCCEEDED(hr)) hr = IFileOpenDialog_GetResult(dialog, &selected);
    if (SUCCEEDED(hr)) hr = IShellItem_GetDisplayName(selected, SIGDN_FILESYSPATH, &path);
    out = argc == 2 ? _wfopen(argv[1], L"w") : NULL;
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
