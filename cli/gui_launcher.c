#include <windows.h>
#include <wchar.h>
int WINAPI wWinMain(HINSTANCE h, HINSTANCE prev, LPWSTR args, int show) {
    static wchar_t exe[32768],cmd[32768],root[32768];
    DWORD n=GetModuleFileNameW(NULL,root,32768);
    if(!n || n>=32700) return 4;
    *wcsrchr(root,L'\\')=0;
    if(swprintf(exe,32768,L"%ls\\runtime\\pythonw.exe",root)<0 ||
       swprintf(cmd,32768,L"\"%ls\" -B -X utf8 \"%ls\\FlatFLAC-GUI.pyw\" %ls",exe,root,args)<0) return 4;
    STARTUPINFOW si={.cb=sizeof(si)};
    PROCESS_INFORMATION pi;
    if(!CreateProcessW(exe,cmd,NULL,NULL,FALSE,CREATE_NO_WINDOW,NULL,NULL,&si,&pi)){
        MessageBoxW(NULL,L"Please extract the complete ZIP before launching FlatFLAC.",L"FlatFLAC",MB_OK|MB_ICONERROR);
        return 4;
    }
    CloseHandle(pi.hThread);CloseHandle(pi.hProcess);return 0;
}
