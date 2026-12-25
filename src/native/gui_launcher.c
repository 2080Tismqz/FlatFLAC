/* FlatFLAC 1.3.0 Zero-Console Native Windows GUI Launcher
 * - Dynamically searches local bundled python & ancestor .venv/venv directories (any depth)
 * - Embeds new FlatFLAC 1.3.0 icon via flatflac_gui.rc (PE Subsystem = WINDOWS_GUI, zero console flash)
 * - Captures startup stderr for 1.5s and shows a clear error dialog if launch fails (never vanishes silently!)
 */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <wchar.h>

static int file_exists_w(const wchar_t *p) {
    DWORD a = GetFileAttributesW(p);
    return (a != INVALID_FILE_ATTRIBUTES) && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static int parent_dir_w(wchar_t *path) {
    wchar_t *sl = wcsrchr(path, L'\\');
    wchar_t *sl2 = wcsrchr(path, L'/');
    if (sl2 && (!sl || sl2 > sl)) sl = sl2;
    if (!sl || sl == path) return 0;
    if (sl == path + 2 && path[1] == L':') return 0; /* drive root like C:\ */
    *sl = 0;
    return 1;
}

static void find_pythonw(const wchar_t *start_dir, wchar_t *out, size_t cap) {
    wchar_t cand[2048];
    /* 1) Local embedded python beside exe */
    swprintf(cand, 2048, L"%ls\\python\\pythonw.exe", start_dir);
    if (file_exists_w(cand)) { wcsncpy(out, cand, cap - 1); out[cap - 1] = 0; return; }

    /* 2) Walk up ancestor directories (up to 12 levels) looking for .venv or venv */
    wchar_t cur[2048];
    wcsncpy(cur, start_dir, 2047); cur[2047] = 0;
    for (int depth = 0; depth < 12; depth++) {
        swprintf(cand, 2048, L"%ls\\.venv\\Scripts\\pythonw.exe", cur);
        if (file_exists_w(cand)) { wcsncpy(out, cand, cap - 1); out[cap - 1] = 0; return; }
        swprintf(cand, 2048, L"%ls\\venv\\Scripts\\pythonw.exe", cur);
        if (file_exists_w(cand)) { wcsncpy(out, cand, cap - 1); out[cap - 1] = 0; return; }
        if (!parent_dir_w(cur)) break;
    }

    /* 3) System PATH fallback */
    wcsncpy(out, L"pythonw.exe", cap - 1);
    out[cap - 1] = 0;
}

static void find_gui_script(const wchar_t *start_dir, wchar_t *out, size_t cap) {
    wchar_t cur[2048], cand[2048];
    wcsncpy(cur, start_dir, 2047); cur[2047] = 0;
    for (int depth = 0; depth < 6; depth++) {
        swprintf(cand, 2048, L"%ls\\flatflac_gui.py", cur);
        if (file_exists_w(cand)) { wcsncpy(out, cand, cap - 1); out[cap - 1] = 0; return; }
        if (!parent_dir_w(cur)) break;
    }
    out[0] = 0;
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR lpCmdLine, int nCmdShow) {
    (void)hInst; (void)hPrev; (void)nCmdShow;
    wchar_t exe[2048], dir[2048], script[2048], pyw[2048];
    GetModuleFileNameW(NULL, exe, 2048);
    wcsncpy(dir, exe, 2047); dir[2047] = 0;
    parent_dir_w(dir);

    find_gui_script(dir, script, 2048);
    if (!script[0]) {
        MessageBoxW(NULL, L"Cannot find flatflac_gui.py beside FlatFLAC-GUI.exe.", L"FlatFLAC 1.3.0", MB_ICONERROR);
        return 2;
    }

    find_pythonw(dir, pyw, 2048);

    wchar_t cmd[4096];
    if (lpCmdLine && lpCmdLine[0]) {
        swprintf(cmd, 4096, L"\"%ls\" \"%ls\" %ls", pyw, script, lpCmdLine);
    } else {
        swprintf(cmd, 4096, L"\"%ls\" \"%ls\"", pyw, script);
    }

    /* Capture stderr in case python fails immediately (e.g. missing PyQt6) */
    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = NULL;
    sa.bInheritHandle = TRUE;
    HANDLE err_rd = NULL, err_wr = NULL;
    CreatePipe(&err_rd, &err_wr, &sa, 0);
    if (err_rd) SetHandleInformation(err_rd, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    ZeroMemory(&pi, sizeof(pi));
    si.cb = sizeof(si);
    if (err_wr) {
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdError = err_wr;
        si.hStdOutput = err_wr;
        si.hStdInput = INVALID_HANDLE_VALUE;
    }

    BOOL ok = CreateProcessW(NULL, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, dir, &si, &pi);
    if (err_wr) CloseHandle(err_wr);
    if (!ok) {
        if (err_rd) CloseHandle(err_rd);
        wchar_t msg[2560];
        swprintf(msg, 2560, L"Failed to launch Python runtime:\n%ls\n\nPlease install Python 3 + PyQt6 (pip install PyQt6).", pyw);
        MessageBoxW(NULL, msg, L"FlatFLAC 1.3.0", MB_ICONERROR);
        return 3;
    }

    /* Monitor first 1500 ms: if GUI launches normally, exit launcher cleanly right away! */
    DWORD wait_rc = WaitForSingleObject(pi.hProcess, 1500);
    if (wait_rc == WAIT_OBJECT_0) {
        DWORD exit_code = 0;
        GetExitCodeProcess(pi.hProcess, &exit_code);
        if (exit_code != 0) {
            char err_u8[2048];
            DWORD got = 0;
            if (err_rd) ReadFile(err_rd, err_u8, sizeof(err_u8) - 1, &got, NULL);
            err_u8[got] = 0;
            wchar_t err_w[2048], msg[3072];
            MultiByteToWideChar(CP_UTF8, 0, err_u8, -1, err_w, 2048);
            swprintf(msg, 3072,
                L"FlatFLAC GUI exited with code %lu.\nPython: %ls\n\n%ls\n\nTip: pip install PyQt6",
                (unsigned long)exit_code, pyw, err_w[0] ? err_w : L"(no stderr output)");
            MessageBoxW(NULL, msg, L"FlatFLAC 1.3.0", MB_ICONERROR);
        }
    }

    if (err_rd) CloseHandle(err_rd);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}
