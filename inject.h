#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <wchar.h>

static DWORD neptune_find_target_pid(const wchar_t** outName) {
    static const wchar_t* kTargets[] = {
        L"craftrise-x64.exe",
        L"craftrise.exe",
        L"javaw.exe"
    };

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;

    PROCESSENTRY32W pe;
    pe.dwSize = sizeof(pe);
    DWORD foundPid = 0;
    int bestRank = 999;

    if (Process32FirstW(snap, &pe)) {
        do {
            for (int i = 0; i < 3; ++i) {
                if (_wcsicmp(pe.szExeFile, kTargets[i]) == 0 && i < bestRank) {
                    foundPid = pe.th32ProcessID;
                    bestRank = i;
                    if (outName) *outName = kTargets[i];
                    break;
                }
            }
        } while (Process32NextW(snap, &pe));
    }

    CloseHandle(snap);
    return foundPid;
}

static int neptune_inject_dll(DWORD pid, const wchar_t* dllPath, wchar_t* errBuf, size_t errCap) {
    wchar_t fullPath[MAX_PATH];
    DWORD n = GetFullPathNameW(dllPath, MAX_PATH, fullPath, NULL);
    if (n == 0 || n >= MAX_PATH) {
        _snwprintf(errBuf, errCap, L"DLL yolu gecersiz veya cok uzun.");
        return 0;
    }

    DWORD attrs = GetFileAttributesW(fullPath);
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY)) {
        _snwprintf(errBuf, errCap, L"DLL dosyasi bulunamadi:\n%ls", fullPath);
        return 0;
    }

    HANDLE hProc = OpenProcess(
        PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ,
        FALSE,
        pid
    );
    if (!hProc) {
        _snwprintf(errBuf, errCap, L"Oyuna erisilemedi (Hata: %lu).\nYonetici olarak calistirmayi deneyin.", (unsigned long)GetLastError());
        return 0;
    }

    size_t bytesLen = (wcslen(fullPath) + 1) * sizeof(wchar_t);
    LPVOID remoteMem = VirtualAllocEx(hProc, NULL, bytesLen, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remoteMem) {
        _snwprintf(errBuf, errCap, L"Bellek ayrilamadi (Hata: %lu).", (unsigned long)GetLastError());
        CloseHandle(hProc);
        return 0;
    }

    if (!WriteProcessMemory(hProc, remoteMem, fullPath, bytesLen, NULL)) {
        _snwprintf(errBuf, errCap, L"Bellege yazilamadi (Hata: %lu).", (unsigned long)GetLastError());
        VirtualFreeEx(hProc, remoteMem, 0, MEM_RELEASE);
        CloseHandle(hProc);
        return 0;
    }

    HMODULE hK32 = GetModuleHandleW(L"kernel32.dll");
    LPTHREAD_START_ROUTINE loadLibW = (LPTHREAD_START_ROUTINE)(hK32 ? GetProcAddress(hK32, "LoadLibraryW") : NULL);
    if (!loadLibW) {
        _snwprintf(errBuf, errCap, L"LoadLibraryW adresi alinamadi.");
        VirtualFreeEx(hProc, remoteMem, 0, MEM_RELEASE);
        CloseHandle(hProc);
        return 0;
    }

    HANDLE hThread = CreateRemoteThread(hProc, NULL, 0, loadLibW, remoteMem, 0, NULL);
    if (!hThread) {
        _snwprintf(errBuf, errCap, L"Enjeksiyon basarisiz (Hata: %lu).", (unsigned long)GetLastError());
        VirtualFreeEx(hProc, remoteMem, 0, MEM_RELEASE);
        CloseHandle(hProc);
        return 0;
    }

    DWORD waitRes = WaitForSingleObject(hThread, 8000);
    DWORD exitCode = 0;
    GetExitCodeThread(hThread, &exitCode);

    CloseHandle(hThread);
    VirtualFreeEx(hProc, remoteMem, 0, MEM_RELEASE);
    CloseHandle(hProc);

    if (waitRes == WAIT_TIMEOUT) {
        _snwprintf(errBuf, errCap, L"DLL yukleme zaman asimina ugradi.");
        return 0;
    }
    if (exitCode == 0) {
        _snwprintf(errBuf, errCap, L"DLL yuklenemedi (LoadLibraryW 0 dondurdu).\n64-bit uyumlu oldugundan emin olun.");
        return 0;
    }
    return 1;
}
