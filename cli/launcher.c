#define UNICODE
#include <windows.h>
#include <wchar.h>
int wmain(int argc,wchar_t** argv){
 wchar_t app[32768],cmd[32768];
 DWORD n=GetModuleFileNameW(NULL,app,32768);
 if(!n || n>=32740) return 4;
 wcscpy(wcsrchr(app,L'\\')+1,L"runtime\\python.exe");
 wchar_t *p=GetCommandLineW();
 if(*p==L'"'){p=wcschr(p+1,L'"');if(!p)return 4;p++;}
 else while(*p && *p!=L' ' && *p!=L'\t')p++;
 if(swprintf(cmd,32768,L"\"%ls\" -B -X utf8 -m flatflac %ls",app,p)<0)return 4;
 STARTUPINFOW si={.cb=sizeof(si)}; PROCESS_INFORMATION pi;
 if(!CreateProcessW(app,cmd,NULL,NULL,TRUE,0,NULL,NULL,&si,&pi))return 4;
 WaitForSingleObject(pi.hProcess,INFINITE);
 DWORD code=4;GetExitCodeProcess(pi.hProcess,&code);
 CloseHandle(pi.hThread);CloseHandle(pi.hProcess);return code;
}
