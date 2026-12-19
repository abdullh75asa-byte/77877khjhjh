// نقطة دخول الـ payload — إعداد DLL فقط (Release-DLL / INJECTED_MODE)
// الموقع: Injector/PayloadEntry.cpp
//   Cheat.hpp و Options.hpp في Main/  ->  ../Main/...
#include <windows.h>
#include <cstdint>

#ifndef INJECTED_MODE
#define INJECTED_MODE 1
#endif

#include "InjectedMode.hpp"
#include "../Main/Cheat.hpp"
#include "../Main/Options.hpp"

// ---- أوفستات PEB/LDR محلية (الـ payload لا يشارك الهيدرات) ----
#define OFF_PEB_DEBUG   0x02
#define OFF_PEB_LDR     0x18
#define OFF_LDR_INLOAD  0x10
#define OFF_E_INLOAD    0x00
#define OFF_E_INMEM     0x10
#define OFF_E_ININIT    0x20
#define OFF_E_BASE      0x30
#define OFF_E_LOADCNT   0x6C
#define OFF_E_HASH      0x70

static uint64_t g_base = 0;

static inline void* Rd(void* p) { return *(void**)p; }
static inline void  Wr(void* p, void* v) { *(void**)p = v; }

static void UnlinkOne(uint8_t* e, uint32_t off)
{
    uint8_t* s = e + off;
    uint8_t* f = (uint8_t*)Rd(s);
    uint8_t* b = (uint8_t*)Rd(s + 8);
    if (!f || !b) return;
    Wr(b, f);
    Wr(f + 8, b);
    Wr(s, s);
    Wr(s + 8, s);
}

// فك ارتباط موديولنا من PEB + تصفير BeingDebugged
static void SelfConceal()
{
    uint8_t* teb = (uint8_t*)__readgsqword(0x30);
    uint8_t* peb = (uint8_t*)Rd(teb + teb::Peb);
    if (!peb) return;

    peb[OFF_PEB_DEBUG] = 0;

    uint8_t* ldr = (uint8_t*)Rd(peb + OFF_PEB_LDR);
    if (!ldr) return;

    uint8_t* head = ldr + OFF_LDR_INLOAD;
    uint8_t* cur = (uint8_t*)Rd(head);

    for (int i = 0; i < 512 && cur && cur != head; i++) {
        if ((uint64_t)Rd(cur + OFF_E_BASE) == g_base) {
            UnlinkOne(cur, OFF_E_INLOAD);
            UnlinkOne(cur, OFF_E_INMEM);
            UnlinkOne(cur, OFF_E_ININIT);
            UnlinkOne(cur, OFF_E_HASH);
            *(uint16_t*)(cur + OFF_E_LOADCNT) = 0;
            return;
        }
        cur = (uint8_t*)Rd(cur);
    }
}

static void HideCurrentThread()
{
    auto setInfo = (int64_t(NTAPI*)(HANDLE, uint32_t, void*, size_t))
        GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtSetInformationThread");
    if (setInfo) setInfo(GetCurrentThread(), 0x11 /*HideFromDebugger*/, nullptr, 0);
}

namespace Cheat
{
    void BootInjected()
    {
        C_Start();                    // AttachProces -> GetCurrentProcess, GetGTAPID -> self

        // C_Start عادة ينتهي بـ ExitProcess داخل INJECTED_MODE؛ هذا احتياط
        g_Options.General.ShutDown = true;
        C_Stop();
        CloseLog();
        ExitProcess(0);
    }
}

static DWORD WINAPI BootThread(LPVOID)
{
    HideCurrentThread();
    Cheat::BootInjected();
    return 0;
}

extern "C" __declspec(dllexport) BOOL WINAPI DllMain(HMODULE hinst, DWORD reason, LPVOID)
{
    if (reason != DLL_PROCESS_ATTACH) return TRUE;

    g_base = (uint64_t)hinst;
    DisableThreadLibraryCalls(hinst);

    // الهيدر ممسوح مسبقاً من الـ injector — لا نقرأ PE header هنا
    SelfConceal();
    HideCurrentThread();

    HANDLE t = CreateThread(nullptr, 0, BootThread, nullptr, 0, nullptr);
    if (t) CloseHandle(t);

    return TRUE;
}