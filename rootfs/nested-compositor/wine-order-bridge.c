/* Experimental Wine XID ordering bridge; writes only on changes. */
#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
static ULONG_PTR ids[1024];
static HWND windows[1024];
static int count, overflow;
static BOOL CALLBACK collect(HWND hwnd, LPARAM context) {
    HANDLE xid;
    (void)context;
    if (!IsWindowVisible(hwnd)) return TRUE;
    xid=GetPropW(hwnd,L"__wine_x11_whole_window");
    if (!xid) return TRUE;
    if (count == 1024) { overflow=1; return FALSE; }
    ids[count]=(ULONG_PTR)xid;
    windows[count++]=hwnd;
    return TRUE;
}
int wmain(void) {
    WCHAR dir[MAX_PATH], temp[MAX_PATH], dest[MAX_PATH], alive[MAX_PATH];
    ULONG_PTR previous[1024]; int previous_count=-1, redraw_pending=0;
    ULONGLONG last_write=0;
    DWORD n=GetEnvironmentVariableW(L"STREAMFAB_ORDER_DIR",dir,MAX_PATH);
    if (!n || n>=MAX_PATH-32) return 2;
    if (swprintf(temp,MAX_PATH,L"%ls\\order.next",dir)<0 ||
        swprintf(dest,MAX_PATH,L"%ls\\order.txt",dir)<0 ||
        swprintf(alive,MAX_PATH,L"%ls\\alive",dir)<0) return 2;
    for (;;) {
        if (GetFileAttributesW(alive)==INVALID_FILE_ATTRIBUTES) return 0;
        count=0; overflow=0; EnumWindows(collect,0);
        int changed = count!=previous_count || memcmp(ids,previous,count*sizeof(*ids))!=0;
        if (!overflow && (changed ||
                          GetTickCount64()-last_write >= 1000)) {
            FILE *f=_wfopen(temp,L"wb");
            if (f) {
                int ok=1;
                for (int i=0;i<count;i++) if (fprintf(f,"%llu\n",(unsigned long long)ids[i])<0) ok=0;
                if (fclose(f)!=0) ok=0;
                if (ok && MoveFileExW(temp,dest,MOVEFILE_REPLACE_EXISTING)) {
                    memcpy(previous,ids,count*sizeof(*ids)); previous_count=count;
                    last_write=GetTickCount64();
                    if (changed) redraw_pending=2;
                }
            }
        }
        if (!overflow && !changed && redraw_pending && --redraw_pending==0)
            for (int i=0;i<count;i++)
                RedrawWindow(windows[i],NULL,NULL,RDW_INVALIDATE|RDW_ALLCHILDREN);
        Sleep(100);
    }
}

