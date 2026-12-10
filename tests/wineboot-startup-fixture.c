#include <windows.h>
int wmain(void) {
    HANDLE file = CreateFileW(L"Z:\\tmp\\streamfab-wineboot-startup-marker", GENERIC_WRITE,
                              FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return 1;
    CloseHandle(file);
    return 0;
}
