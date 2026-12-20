#include "inject.h"
#include "ipc.h"
#include "payload.h"
#include <bcrypt.h>

static int nm_sha256(const void* data, int len, unsigned char out[32]) {
    BCRYPT_ALG_HANDLE alg = NULL;
    BCRYPT_HASH_HANDLE h = NULL;
    int ok = BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, NULL, 0) == 0
          && BCryptCreateHash(alg, &h, NULL, 0, NULL, 0, 0) == 0
          && BCryptHashData(h, (PUCHAR)data, (ULONG)len, 0) == 0
          && BCryptFinishHash(h, out, 32, 0) == 0;
    if (h) BCryptDestroyHash(h);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

static int nm_dll_authentic(const unsigned char* dll, size_t len) {
    unsigned char got[32];
    if (len > 0x7fffffffULL || !nm_sha256(dll, (int)len, got)) return 0;
    unsigned int diff = 0;
    for (int i = 0; i < 32; ++i) {
        unsigned char want = (unsigned char)(NEPTUNE_EMBEDDED_DLL_HASH[i]
                              ^ (unsigned char)(0x5Cu ^ (unsigned char)(((i * 0x6Du) + 0x2Bu) & 0xFFu)));
        diff |= (unsigned int)(got[i] ^ want);
    }
    return diff == 0;
}

static int nm_write_embedded_dll(wchar_t* outPath, size_t cap, wchar_t* errBuf, size_t errCap) {
    wchar_t baseDir[MAX_PATH];
    DWORD len = GetEnvironmentVariableW(L"LOCALAPPDATA", baseDir, MAX_PATH);
    if (len == 0 || len >= MAX_PATH - 64) {
        len = GetTempPathW(MAX_PATH - 64, baseDir);
        if (len == 0) {
            _snwprintf(errBuf, errCap, L"Gecici klasor alinamadi.");
            return 0;
        }
    }

    wchar_t folder[MAX_PATH];
    _snwprintf(folder, MAX_PATH, L"%ls\\NeptuneMapper", baseDir);
    CreateDirectoryW(folder, NULL);

    _snwprintf(outPath, cap, L"%ls\\NeptuneMapper_%lu.dll", folder, (unsigned long)GetTickCount());
    HANDLE hFile = CreateFileW(outPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE) {
        _snwprintf(errBuf, errCap, L"Gomulu mapper DLL yazilamadi (Hata: %lu).", (unsigned long)GetLastError());
        return 0;
    }

    unsigned char* buf = (unsigned char*)HeapAlloc(GetProcessHeap(), 0, NEPTUNE_EMBEDDED_DLL_SIZE);
    if (!buf) {
        CloseHandle(hFile);
        _snwprintf(errBuf, errCap, L"Bellek yetersiz.");
        return 0;
    }

    unsigned char ksBlock[32], seed[36];
    for (int k = 0; k < 32; ++k) seed[k] = NEPTUNE_EMBEDDED_DLL_KEY[k];
    for (size_t i = 0; i < NEPTUNE_EMBEDDED_DLL_SIZE; ++i) {
        if ((i & 31u) == 0u) {
            unsigned int ctr = (unsigned int)(i >> 5);
            seed[32] = (unsigned char)(ctr & 0xFFu);
            seed[33] = (unsigned char)((ctr >> 8) & 0xFFu);
            seed[34] = (unsigned char)((ctr >> 16) & 0xFFu);
            seed[35] = (unsigned char)((ctr >> 24) & 0xFFu);
            if (!nm_sha256(seed, 36, ksBlock)) {
                SecureZeroMemory(buf, NEPTUNE_EMBEDDED_DLL_SIZE);
                HeapFree(GetProcessHeap(), 0, buf);
                CloseHandle(hFile);
                DeleteFileW(outPath);
                _snwprintf(errBuf, errCap, L"Sifre cozme hatasi.");
                return 0;
            }
        }
        buf[i] = (unsigned char)(NEPTUNE_EMBEDDED_DLL[i] ^ ksBlock[i & 31u]);
    }
    SecureZeroMemory(seed, sizeof(seed));
    SecureZeroMemory(ksBlock, sizeof(ksBlock));

    if (!nm_dll_authentic(buf, NEPTUNE_EMBEDDED_DLL_SIZE) || buf[0] != 'M' || buf[1] != 'Z') {
        SecureZeroMemory(buf, NEPTUNE_EMBEDDED_DLL_SIZE);
        HeapFree(GetProcessHeap(), 0, buf);
        CloseHandle(hFile);
        DeleteFileW(outPath);
        _snwprintf(errBuf, errCap, L"Gomulu mapper DLL butunlugu dogrulanamadi.");
        return 0;
    }

    DWORD written = 0;
    BOOL ok = WriteFile(hFile, buf, (DWORD)NEPTUNE_EMBEDDED_DLL_SIZE, &written, NULL);
    SecureZeroMemory(buf, NEPTUNE_EMBEDDED_DLL_SIZE);
    HeapFree(GetProcessHeap(), 0, buf);
    CloseHandle(hFile);

    if (!ok || written != (DWORD)NEPTUNE_EMBEDDED_DLL_SIZE) {
        DeleteFileW(outPath);
        _snwprintf(errBuf, errCap, L"Mapper DLL diske yazilamadi (Hata: %lu).", (unsigned long)GetLastError());
        return 0;
    }
    return 1;
}

static void nm_enable_console_utf8(void) {
    SetConsoleOutputCP(65001);
    SetConsoleCP(65001);
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (hOut != INVALID_HANDLE_VALUE && GetConsoleMode(hOut, &mode)) {
        SetConsoleMode(hOut, mode | 0x0004u);
    }
}

static void nm_print_banner(void) {
    printf("\033[96mNeptuneMapper\033[0m\n\n");
}

static void nm_get_default_outdir(wchar_t* outDir, size_t cap) {
    wchar_t exePath[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, exePath, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        wchar_t* slash = wcsrchr(exePath, L'\\');
        if (slash) {
            *slash = L'\0';
            _snwprintf(outDir, cap, L"%ls\\CraftRiseMappings", exePath);
            return;
        }
    }
    _snwprintf(outDir, cap, L"C:\\NeptuneNew\\NeptuneMapper");
}

int wmain(int argc, wchar_t** argv) {
    int autoMode = 0;
    int waitGame = 0;
    wchar_t customOut[MAX_PATH] = {0};
    for (int i = 1; i < argc; ++i) {
        if (_wcsicmp(argv[i], L"--auto") == 0) autoMode = 1;
        else if (_wcsicmp(argv[i], L"--wait") == 0) waitGame = 1;
        else if (_wcsicmp(argv[i], L"--out") == 0 && i + 1 < argc) {
            _snwprintf(customOut, MAX_PATH, L"%ls", argv[++i]);
        }
    }

    nm_enable_console_utf8();
    SetConsoleTitleW(L"NeptuneMapper");
    nm_print_banner();

    wchar_t outDir[MAX_PATH];
    if (customOut[0]) _snwprintf(outDir, MAX_PATH, L"%ls", customOut);
    else nm_get_default_outdir(outDir, MAX_PATH);
    CreateDirectoryW(outDir, NULL);

    const wchar_t* procName = L"";
    DWORD pid = neptune_find_target_pid(&procName);
    if (pid == 0 && waitGame) {
        printf("\033[93m[~] CraftRise bekleniyor (craftrise-x64.exe / craftrise.exe / javaw.exe)...\033[0m\n");
        while (pid == 0) {
            Sleep(500);
            pid = neptune_find_target_pid(&procName);
        }
    }
    if (pid == 0) {
        printf("\033[91m[!] Hedef oyun bulunamadi (craftrise-x64.exe / craftrise.exe / javaw.exe).\033[0m\n");
        printf("    Once CraftRise'i acip oyuna / lobiye girin, ardindan NeptuneMapper.exe'yi calistirin.\n\n");
        if (!autoMode) {
            printf("Cikmak icin Enter'a basin...");
            getchar();
        }
        return 1;
    }

    printf("\033[92m[+] Hedef bulundu:\033[0m %ls (PID: %lu)\n", procName, (unsigned long)pid);
    printf("\033[92m[+] Cikti klasoru :\033[0m %ls\n\n", outDir);

    wchar_t mapName[96];
    _snwprintf(mapName, 96, L"Local\\NeptuneMapperIPC_%lu", (unsigned long)pid);
    HANDLE hMap = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(NeptuneMapperIPC), mapName);
    if (!hMap) {
        printf("\033[91m[!] Paylasilan bellek olusturulamadi (Hata: %lu).\033[0m\n", (unsigned long)GetLastError());
        if (!autoMode) { printf("Enter'a basin..."); getchar(); }
        return 1;
    }

    NeptuneMapperIPC* ipc = (NeptuneMapperIPC*)MapViewOfFile(hMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(NeptuneMapperIPC));
    if (!ipc) {
        CloseHandle(hMap);
        printf("\033[91m[!] Bellek eslenemedi.\033[0m\n");
        if (!autoMode) { printf("Enter'a basin..."); getchar(); }
        return 1;
    }
    ZeroMemory(ipc, sizeof(*ipc));
    ipc->magic = NM_IPC_MAGIC;
    ipc->version = NM_IPC_VERSION;
    ipc->state = NM_STATE_INIT;
    _snwprintf(ipc->outDir, MAX_PATH, L"%ls", outDir);
    snprintf(ipc->stepText, sizeof(ipc->stepText), "Mapper DLL enjekte ediliyor...");

    wchar_t dllPath[MAX_PATH] = {0};
    wchar_t errBuf[512] = {0};
    if (!nm_write_embedded_dll(dllPath, MAX_PATH, errBuf, 512)) {
        printf("\033[91m[!] Hata: %ls\033[0m\n", errBuf);
        UnmapViewOfFile(ipc);
        CloseHandle(hMap);
        if (!autoMode) { printf("Enter'a basin..."); getchar(); }
        return 1;
    }

    if (!neptune_inject_dll(pid, dllPath, errBuf, 512)) {
        printf("\033[91m[!] Enjeksiyon hatasi: %ls\033[0m\n", errBuf);
        DeleteFileW(dllPath);
        UnmapViewOfFile(ipc);
        CloseHandle(hMap);
        if (!autoMode) { printf("Enter'a basin..."); getchar(); }
        return 1;
    }

    DWORD start = GetTickCount();
    LONG lastPct = -1;
    char lastStep[128] = "";
    while ((DWORD)(GetTickCount() - start) < 45000u) {
        LONG st = ipc->state;
        LONG p = ipc->pct;
        if (p != lastPct || strcmp(ipc->stepText, lastStep) != 0) {
            lastPct = p;
            snprintf(lastStep, sizeof(lastStep), "%s", ipc->stepText);
            printf("\r\033[K\033[96m[%3ld%%]\033[0m %s", (long)p, lastStep);
            fflush(stdout);
        }
        if (st == NM_STATE_DONE || st == NM_STATE_ERROR) break;
        Sleep(60);
    }
    printf("\n\n");

    for (int r = 0; r < 20; ++r) {
        if (DeleteFileW(dllPath)) break;
        Sleep(50);
    }

    if (ipc->state == NM_STATE_DONE) {
        printf("\033[92m[OK] Mapping basariyla tamamlandi!\033[0m\n\n");
        printf("  Toplam Sinif    : %d (craftrise: %d | crsecond: %d | mc: %d)\n",
               ipc->totalClasses, ipc->craftriseClasses, ipc->crsecondClasses, ipc->mcClasses);
        printf("  Toplam Alan/Met : %d alan | %d metod | %d SRG girdisi | %d Block ID\n\n",
               ipc->totalFields, ipc->totalMethods, ipc->srgEntries, ipc->resolvedBlocks);

        printf("\033[93mEslemeler:\033[0m\n");
        printf("  Root Singleton  : %-32s\n", ipc->clsRoot[0] ? ipc->clsRoot : "-");
        printf("  Minecraft       : %-32s  thePlayer=%s  theWorld=%s\n",
               ipc->clsMc[0] ? ipc->clsMc : "-",
               ipc->fdMcPlayer[0] ? ipc->fdMcPlayer : "-",
               ipc->fdMcWorld[0] ? ipc->fdMcWorld : "-");
        printf("  EntityPlayerSP  : %-32s  pos=%s  yaw=%s  inv=%s\n",
               ipc->clsPlayer[0] ? ipc->clsPlayer : "-",
               ipc->fdPlPosX[0] ? ipc->fdPlPosX : "-",
               ipc->fdPlYaw[0] ? ipc->fdPlYaw : "-",
               ipc->fdPlInv[0] ? ipc->fdPlInv : "-");
        printf("  WorldClient     : %-32s  playerEntities=%s\n",
               ipc->clsWorld[0] ? ipc->clsWorld : "-",
               ipc->fdWorldPlayers[0] ? ipc->fdWorldPlayers : "-");
        printf("  Timer           : %-32s  field=%s  timerSpeed=%s  tps=%s\n",
               ipc->clsTimer[0] ? ipc->clsTimer : "-",
               ipc->fdMcTimer[0] ? ipc->fdMcTimer : "-",
               ipc->fdTimerSpeed[0] ? ipc->fdTimerSpeed : "-",
               ipc->fdTimerTps[0] ? ipc->fdTimerTps : "-");
        if (ipc->clsTimerBox[0] || ipc->timerNote[0]) {
            printf("  Timer Notu      : %s (%s)\n", ipc->clsTimerBox[0] ? ipc->clsTimerBox : "-", ipc->timerNote);
        }
        printf("  InventoryPlayer : %-32s  ItemStack=%s  Item=%s\n",
               ipc->clsInv[0] ? ipc->clsInv : "-",
               ipc->clsItemStack[0] ? ipc->clsItemStack : "-",
               ipc->clsItem[0] ? ipc->clsItem : "-");
        printf("  Block / Chunk   : Block=%-26s  Chunk=%-22s  EBS=%s\n",
               ipc->clsBlock[0] ? ipc->clsBlock : "-",
               ipc->clsChunk[0] ? ipc->clsChunk : "-",
               ipc->clsEbs[0] ? ipc->clsEbs : "-");
        printf("  AABB / Net      : AABB=%-27s  NetHandler=%-20s  rcd=%s\n\n",
               ipc->clsAabb[0] ? ipc->clsAabb : "-",
               ipc->clsNetHandler[0] ? ipc->clsNetHandler : "-",
               ipc->fdMcRcd[0] ? ipc->fdMcRcd : "-");

        printf("\033[96mCiktilar:\033[0m\n");
        printf("  1. %ls\\craftrise_mappings.srg\n", outDir);
        printf("  2. %ls\\craftrise_mappings.json\n", outDir);
        printf("  3. %ls\\craftrise_report.txt\n\n", outDir);
    } else if (ipc->state == NM_STATE_ERROR) {
        printf("\033[91m[!] Mapping hatasi: %s\033[0m\n\n", ipc->errText[0] ? ipc->errText : "Bilinmeyen hata");
    } else {
        printf("\033[91m[!] Zaman asimi: Oyun icindeki mapper yanit vermedi (state=%ld).\033[0m\n\n", (long)ipc->state);
    }

    int exitRc = (ipc->state == NM_STATE_DONE) ? 0 : 1;
    UnmapViewOfFile(ipc);
    CloseHandle(hMap);
    if (!autoMode) {
        printf("Kapatmak icin Enter'a basin...");
        getchar();
    }
    return exitRc;
}
