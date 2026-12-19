#pragma once

#include <thread>
#include <imgui.h>
#include <backends/imgui_impl_dx11.h>
#include <backends/imgui_impl_win32.h>

#include "FivemSDK/Fivem.hpp"
#include "Features/esp.hpp"
#include "Features/silent.hpp"
#include "Features/aim.hpp"
#include "Features/player.hpp"
#include "Features/radar.hpp"
#include "Options.hpp"

#ifdef INJECTED_MODE
#include "../Injector/InjectedMode.hpp"
#endif

namespace Cheat
{
    void C_Start();
    void C_Stop();
    bool IsReady();
    void CloseLog();   // close cheat_debug.log so it can be wiped on unload

#ifdef INJECTED_MODE
    // نقطة دخول الـ payload — تُنفَّذ داخل خيط مستقل من DllMain
    void BootInjected();
#endif
}

#ifdef INJECTED_MODE
// تعريفه في Injector/PayloadEntry.cpp — إعلان واحد فقط لتفادي تضارب التوقيع
extern "C" __declspec(dllexport) BOOL WINAPI DllMain(HMODULE hinst, DWORD reason, LPVOID reserved);
#endif