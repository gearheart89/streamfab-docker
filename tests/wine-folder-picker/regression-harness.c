#define COBJMACROS
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <stdio.h>
#include <wchar.h>

static int posted, file_ok;
static HRESULT WINAPI qi(IFileDialogEvents *iface, REFIID id, void **out) {
    if (IsEqualIID(id, &IID_IUnknown) || IsEqualIID(id, &IID_IFileDialogEvents)) { *out=iface; return S_OK; }
    *out=NULL; return E_NOINTERFACE;
}
static ULONG WINAPI addref(IFileDialogEvents *iface) { return 2; }
static ULONG WINAPI release(IFileDialogEvents *iface) { return 1; }
static HRESULT WINAPI fileok(IFileDialogEvents *iface, IFileDialog *dlg) { ++file_ok; return S_OK; }
static HRESULT WINAPI changing(IFileDialogEvents *iface, IFileDialog *dlg, IShellItem *item) { return S_OK; }
static void CALLBACK cancel_timer(HWND hwnd, UINT msg, UINT_PTR id, DWORD tick) { KillTimer(hwnd,id); PostMessageW(hwnd, WM_COMMAND, IDCANCEL, 0); }
static HRESULT WINAPI changed(IFileDialogEvents *iface, IFileDialog *dlg) {
    IOleWindow *ole; HWND hwnd; HRESULT hr;
    if (posted) return S_OK;
    posted=1;
    hr=IFileDialog_QueryInterface(dlg,&IID_IOleWindow,(void **)&ole);
    if (FAILED(hr)) return S_OK;
    hr=IOleWindow_GetWindow(ole,&hwnd); IOleWindow_Release(ole);
    if (FAILED(hr) || !hwnd) return S_OK;
    IFileDialog_SetFileName(dlg,L"");
    if (!SetTimer(hwnd, 0x9351, 10000, cancel_timer)) PostMessageW(hwnd,WM_COMMAND,IDCANCEL,0);
    else PostMessageW(hwnd, WM_COMMAND, IDOK, 0);
    return S_OK;
}
static HRESULT WINAPI selection(IFileDialogEvents *iface,IFileDialog *dlg) { return S_OK; }
static HRESULT WINAPI sharing(IFileDialogEvents *iface,IFileDialog *dlg,IShellItem *item,FDE_SHAREVIOLATION_RESPONSE *response) { return S_OK; }
static HRESULT WINAPI typechange(IFileDialogEvents *iface,IFileDialog *dlg) { return S_OK; }
static HRESULT WINAPI overwrite(IFileDialogEvents *iface,IFileDialog *dlg,IShellItem *item,FDE_OVERWRITE_RESPONSE *response) { return S_OK; }
static IFileDialogEventsVtbl vtbl={qi,addref,release,fileok,changing,changed,selection,sharing,typechange,overwrite};
static IFileDialogEvents events={&vtbl};
int wmain(int argc, WCHAR **argv) {
    IFileDialog *dlg=NULL; IClassFactory *factory=NULL; IShellItem *folder=NULL,*result=NULL;
    HRESULT hr=E_FAIL, show=E_FAIL; HMODULE module=NULL; DWORD cookie=0; WCHAR exe[MAX_PATH],*slash,*path=NULL;
    typedef HRESULT (WINAPI *getclass_fn)(REFCLSID, REFIID, void **); getclass_fn getclass;
    FILE *out; int advised=0;
    const WCHAR *target=argc==1 ? L"C:\\" : argv[1];
    const WCHAR *output=argc==1 ? L"C:\\CODEX\\Streamfab to Docker\\diagnostics\\wine-folder-experiment\\native-automated-result.txt" : argv[2];
    if(argc!=1 && argc!=3) return 2;
    if (argc==3) {
        if (!GetModuleFileNameW(NULL,exe,MAX_PATH) || !(slash=wcsrchr(exe,L'\\'))) return 3;
        wcscpy(slash+1,L"comdlg32.dll"); module=LoadLibraryW(exe); if(!module) return 4;
    }
    if(FAILED(CoInitializeEx(NULL,COINIT_APARTMENTTHREADED))) return 5;
    if (module) {
        getclass=(getclass_fn)GetProcAddress(module,"DllGetClassObject");
        hr=getclass ? getclass(&CLSID_FileOpenDialog,&IID_IClassFactory,(void **)&factory) : E_NOINTERFACE;
        if(SUCCEEDED(hr)) hr=IClassFactory_CreateInstance(factory,NULL,&IID_IFileDialog,(void **)&dlg);
    } else hr=CoCreateInstance(&CLSID_FileOpenDialog,NULL,CLSCTX_INPROC_SERVER,&IID_IFileDialog,(void **)&dlg);
    if(factory) IClassFactory_Release(factory);
    if(SUCCEEDED(hr)) Sleep(5000); /* Allow the test driver to verify the mapped DLL. */
    if(SUCCEEDED(hr)) hr=IFileDialog_SetOptions(dlg,FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_NOCHANGEDIR);
    if(SUCCEEDED(hr)) hr=SHCreateItemFromParsingName(target,NULL,&IID_IShellItem,(void **)&folder);
    if(SUCCEEDED(hr)) hr=IFileDialog_SetFolder(dlg,folder);
    if(SUCCEEDED(hr)) { hr=IFileDialog_Advise(dlg,&events,&cookie); advised=SUCCEEDED(hr); }
    if(SUCCEEDED(hr)) show=IFileDialog_Show(dlg,NULL);
    if(SUCCEEDED(show) && SUCCEEDED(IFileDialog_GetResult(dlg,&result))) IShellItem_GetDisplayName(result,SIGDN_FILESYSPATH,&path);
    out=_wfopen(output,L"w");
    if(out) { fwprintf(out,L"setup=0x%08lx show=0x%08lx posted=%d file_ok=%d path=%ls\n",(unsigned long)hr,(unsigned long)show,posted,file_ok,path?path:L"<none>"); fclose(out); }
    CoTaskMemFree(path); if(result) IShellItem_Release(result); if(advised) IFileDialog_Unadvise(dlg,cookie);
    if(folder) IShellItem_Release(folder); if(dlg) IFileDialog_Release(dlg); CoUninitialize();
    return out ? 0 : 6;
}
