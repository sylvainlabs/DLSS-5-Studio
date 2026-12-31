// SPDX-License-Identifier: GPL-3.0-only
// Loads the limiter that lies next to this program into one game: <pid>. One per word size, since
// a 64-bit program cannot do it for a 32-bit game. Exit code 0: loaded.
#include <windows.h>
#include <cstdlib>
#include <cwchar>
int wmain(int argc, wchar_t** argv) {
    const DWORD pid = argc == 2 ? wcstoul(argv[1], nullptr, 10) : 0; if (!pid) return 2;
    wchar_t path[MAX_PATH]{}; if (!GetModuleFileNameW(nullptr, path, MAX_PATH)) return 3;
    wchar_t* dot = wcsrchr(path, L'.'); if (!dot) return 3; wcscpy_s(dot, MAX_PATH - (dot - path), L".dll");
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) return 3;
    const HANDLE process = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ, FALSE, pid);
    if (!process) return GetLastError() == ERROR_ACCESS_DENIED ? 5 : 4;
    BOOL mine = FALSE, theirs = FALSE; IsWow64Process(GetCurrentProcess(), &mine); IsWow64Process(process, &theirs);
    int code = 6;
    if (mine == theirs) {
        const SIZE_T bytes = (wcslen(path) + 1) * sizeof(wchar_t);
        if (void* const text = VirtualAllocEx(process, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)) {
            code = 7;
            if (WriteProcessMemory(process, text, path, bytes, nullptr)) {
                const auto load = reinterpret_cast<LPTHREAD_START_ROUTINE>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW"));
                if (const HANDLE thread = CreateRemoteThread(process, nullptr, 0, load, text, 0, nullptr)) {
                    DWORD result = 0; code = 8;
                    if (WaitForSingleObject(thread, 8000) == WAIT_OBJECT_0) { GetExitCodeThread(thread, &result); code = result ? 0 : 9; VirtualFreeEx(process, text, 0, MEM_RELEASE); }
                    CloseHandle(thread);
                }
            }
        }
    }
    CloseHandle(process); return code;
}
