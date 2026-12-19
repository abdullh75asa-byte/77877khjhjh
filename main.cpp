// Dear ImGui: standalone example application for DirectX 11
// Overlay launcher - ADMIN ZORUNLU (FiveM yuksek butunlukte calisir)

#define IMGUI_DEFINE_MATH_OPERATORS
#include "cheat/Main/Cheat.hpp"
#include <thread>
#include <chrono>
#include <string>

#include <Windows.h>
#include <shellapi.h>

#pragma comment(lib, "shellapi.lib")
#pragma comment(lib, "advapi32.lib")

namespace
{
    // FiveM'in oyun sureci (FiveM_bXXXX_GTAProcess.exe) high integrity
    // seviyesinde acilir. Yonetici degilsek OpenProcess(PROCESS_VM_READ)
    // reddedilir, butun Read<> cagrilari 0 doner ve HICBIR ozellik
    // calismaz - ustelik hata da vermez. Once kendimizi yukseltiyoruz.
    bool IsElevated()
    {
        HANDLE hToken = nullptr;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hToken))
            return false;

        TOKEN_ELEVATION elev = {};
        DWORD cb = sizeof(elev);
        const bool ok =
            GetTokenInformation(hToken, TokenElevation, &elev, sizeof(elev), &cb) != 0
            && elev.TokenIsElevated != 0;

        CloseHandle(hToken);
        return ok;
    }

    bool RelaunchElevated()
    {
        char self[MAX_PATH] = {};
        if (!GetModuleFileNameA(nullptr, self, MAX_PATH))
            return false;

        SHELLEXECUTEINFOA sei = { sizeof(sei) };
        sei.fMask = SEE_MASK_NOCLOSEPROCESS;
        sei.lpVerb = "runas";
        sei.lpFile = self;
        sei.nShow = SW_SHOWNORMAL;

        if (!ShellExecuteExA(&sei))
            return false;

        if (sei.hProcess)
            CloseHandle(sei.hProcess);

        return true;
    }
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow)
{
    // ---------------------------------------------------------------------
    // 1) YONETICI KONTROLU
    // Yonetici degilsek yukseltilmis kopyayi baslatip cikiyoruz.
    // Bu kontrol mutex'ten ONCE: aksi halde yonetici olmayan kopya,
    // calisan yonetici kopyayi "zaten calisiyor" sanip kapanirdi.
    // ---------------------------------------------------------------------
    if (!IsElevated())
    {
        if (!RelaunchElevated())
        {
            MessageBoxA(nullptr,
                "Yonetici olarak yeniden baslatilamadi.\n\n"
                "UAC penceresinde 'Evet' sec ya da exe'ye sag tik > "
                "'Yonetici olarak calistir'.",
                "premium_menu", MB_OK | MB_ICONERROR);
        }
        return 0;
    }

    // ---------------------------------------------------------------------
    // 2) TEK ORNEK KORUMASI
    // ---------------------------------------------------------------------
    HANDLE hSingle = CreateMutexA(nullptr, TRUE, "Global\\premium_menu_single_instance");
    const bool alreadyRunning = (GetLastError() == ERROR_ALREADY_EXISTS);
    if (alreadyRunning)
    {
        MessageBoxA(nullptr,
            "premium_menu zaten calisiyor.\n\nBirden fazla kopya acmak FPS'i "
            "boler ve bellek okumasini katlar.",
            "premium_menu", MB_OK | MB_ICONINFORMATION);
        return 0;
    }

    // ---------------------------------------------------------------------
    // 3) CALISMA DIZINI = EXE KLASORU
    // ---------------------------------------------------------------------
    {
        char exePath[MAX_PATH] = {};
        if (GetModuleFileNameA(nullptr, exePath, MAX_PATH) > 0)
        {
            std::string dir(exePath);
            const size_t slash = dir.find_last_of("\\/");
            if (slash != std::string::npos)
                dir.resize(slash);
            if (!dir.empty())
                SetCurrentDirectoryA(dir.c_str());
        }
    }

    HWND consoleWindow = GetConsoleWindow();
    if (consoleWindow != NULL)
        ShowWindow(consoleWindow, SW_HIDE);

    Cheat::CloseLog();

    // ---------------------------------------------------------------------
    // 4) CHEAT SISTEMINI ARKA PLAN IS PARCACIGINDA BASLAT
    // ---------------------------------------------------------------------
    std::thread cheatThread([&]() {
        Cheat::C_Start();
        });
    cheatThread.detach();

    while (!g_Options.General.ShutDown)
        std::this_thread::sleep_for(std::chrono::milliseconds(100));

    if (hSingle)
    {
        ReleaseMutex(hSingle);
        CloseHandle(hSingle);
    }

    return 0;
}