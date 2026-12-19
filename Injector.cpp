#include <windows.h>
#include <TlHelp32.h>
#include <cwchar>
#include <cwctype>
#include "Nt.hpp"
#include "NtOffsets.hpp"
#include "Pe.hpp"
#include "Conceal.hpp"
#include "Mapper.hpp"
#include "Hijack.hpp"
#include "Self.hpp"

static DWORD FindGtaProcess()
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;

    PROCESSENTRY32W pe{}; pe.dwSize = sizeof(pe);
    DWORD pid = 0;

    if (Process32FirstW(snap, &pe)) {
        do {
            WCHAR low[MAX_PATH]{};
            for (int i = 0; i < MAX_PATH && pe.szExeFile[i]; i++)
                low[i] = (WCHAR)towlower(pe.szExeFile[i]);
            if (!wcsstr(low, L"fivem_b")) continue;
            if (!wcsstr(low, L"_gtaprocess.exe")) continue;
            pid = pe.th32ProcessID;
            break;
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return pid;
}

int wmain(int argc, wchar_t** argv)
{
    if (argc < 2) { wprintf(L"usage: injector <payload.dll>\n"); return 1; }

    self::ClearBeingDebugged();

    DWORD pid = FindGtaProcess();
    if (!pid) { wprintf(L"GTAProcess not found\n"); return 2; }

    void* hp = self::OpenMinimal(pid);
    if (!hp) { wprintf(L"open failed (run as admin)\n"); return 3; }

    map_result mr{};
    if (!mapper::MapFromFile(hp, argv[1], mr)) {
        wprintf(L"map failed\n");
        self::CloseRemote(hp);
        return 4;
    }

    if (!hijack::CallEntry(hp, pid, mr.entry, mr.base)) {
        wprintf(L"entry call failed\n");
        self::CloseRemote(hp);
        return 5;
    }

    wprintf(L"injected at 0x%llX\n", mr.base);
    self::CloseRemote(hp);
    return 0;
}