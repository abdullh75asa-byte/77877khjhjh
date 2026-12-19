// Cheat.cpp - Overlay system with NEW menu integration
#define IMGUI_DEFINE_MATH_OPERATORS
#include "Cheat.hpp"
#include "../Utils/Render/Interface.hpp"
#include "../Utils/Render/Overlay.hpp"
#include "Features/playernames.hpp"
#include "Features/player.hpp"
#include "Features/silent.hpp"
#include "Features/esp.hpp"
#include "Features/radar.hpp"
#include "Features/aim.hpp"
#include "Features/triggerbot.hpp"
#include "Features/combat_feedback.hpp"
#include "Features/aim_warning.hpp"
#include "config.hpp"
#include "Options.hpp"

// NVSP stream proof (manual-map injector for nvcontainer.exe)
#include "NvspInject.hpp"
#pragma comment(lib, "psapi.lib")

// NEW MENU INCLUDES
#include "../../menu_new/interface/menu_i.h"
#include "../../menu_new/interface/elements_manager.h"
#include "../../menu_new/interface/pages.h"
#include "../../menu_new/helpers/widgets.h"
#include "../../menu_new/helpers/notify.h"

// ImGui backends
#include "../../thirdparty/imgui/backends/imgui_impl_win32.h"
#include "../../thirdparty/imgui/backends/imgui_impl_dx11.h"

// Forward declare WndProc handler
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

#include <fstream>
#include <thread>
#include <chrono>
#include <mutex>

// Debug logging
static std::ofstream g_CheatLog;

void CheatLog(const char* msg)
{
    if (!g_CheatLog.is_open())
        g_CheatLog.open("cheat_debug.log", std::ios::out | std::ios::trunc);
    if (g_CheatLog.is_open())
    {
        g_CheatLog << msg << std::endl;
        g_CheatLog.flush();
    }
}

bool STATUS = true;

namespace Cheat
{
    void CloseLog()
    {
        if (g_CheatLog.is_open())
            g_CheatLog.close();
    }

    static bool g_CheatInitialized = false;
    static bool g_FeaturesStarted = false;
    static c_menu* g_Menu = nullptr;

    // ---------------------------------------------------------------
    // NVSP stream proof
    //
    // Replaces the old SetWindowDisplayAffinity(WDA_EXCLUDEFROMCAPTURE)
    // approach. The window-affinity trick only hid the overlay from a
    // capture; this manual-maps nvsp_manip_data into nvcontainer.exe
    // instead, so the stream itself is manipulated at the driver side.
    //
    // Idempotent: safe to call from the render loop on every state
    // change, and safe to call again after a failed attempt.
    // ---------------------------------------------------------------
    static std::mutex g_NvspMutex;
    static bool       g_NvspActive = false;

    void NVSP_Apply(bool enable)
    {
        std::lock_guard<std::mutex> lock(g_NvspMutex);

        if (g_NvspActive == enable)
            return;

        if (enable)
        {
            CheatLog("NVSP: injecting into nvcontainer...");
            if (NvspInject::Load())
            {
                g_NvspActive = true;
                CheatLog("NVSP: injected");
            }
            else
            {
                // Leaves g_NvspActive false so the next state change retries.
                CheatLog("NVSP: inject FAILED - nvcontainer.exe running? (needs >=190MB private bytes)");
            }
        }
        else
        {
            CheatLog("NVSP: unloading...");
            NvspInject::Unload();
            g_NvspActive = false;
            CheatLog("NVSP: unloaded");
        }
    }

    void C_Start()
    {
        CheatLog("C_Start() called");

        // Auth şu an kapalı (ileride açılacak) — direkt devam.

        g_Options.Exploit.rocket_boost = false;
        g_Options.Exploit.jump = false;
        g_Options.Exploit.parachute = false;

        CheatLog("Waiting for FiveM...");

        // ---------------------------------------------------------------
        // FiveM SDK init
        //
        // Once sinirsiz donguydu: FiveM hic acilmazsa veya citizen.dll
        // yuklenmezse surekli deneyip sonsuza kadar takili kaliyordu ve
        // kullaniciya hicbir sey yazmiyordu ("ne oluyor?" belirsiz).
        //
        // Simdi:
        //   - 90 saniye timeout, sonra net mesaj + temiz cikis
        //   - 30 saniyede bir hatirlatma (log + kucuk pencere)
        //   - FiveM sureci gorunuyorsa (launcher acik ama oyun yok) mesaj
        //     daha anlamli olur
        // ---------------------------------------------------------------
        int  attempts = 0;
        bool notified = false;
        const int kMaxAttempts = 45;               // 45 * 2sn = 90 saniye

        while (!C_Five.IsInitialized())
        {
            attempts++;

            // Sadece ilk denemede ve belirli araliklarla yaz - logu bogmaz
            if (attempts <= 3 || (attempts % 15) == 0)
            {
                char buf[80];
                snprintf(buf, sizeof(buf), "FiveM init attempt %d/%d", attempts, kMaxAttempts);
                CheatLog(buf);
            }

            C_Five.Initialize();

            if (C_Five.IsInitialized())
                break;

            // 30 saniyede bir hatirlat
            if (attempts == 15 && !notified)
            {
                notified = true;
                CheatLog("still waiting for FiveM - is the game running and are you in a server?");
                MessageBoxA(nullptr,
                    "FiveM'e baglanilamadi.\n\nSunucuya girdiginden emin ol.\n"
                    "Hâlâ aranıyorsa beklemeden kal, program kendini kapatacak.",
                    "premium_menu", MB_OK | MB_ICONINFORMATION);
            }

            if (attempts >= kMaxAttempts)
            {
                CheatLog("FiveM not found after 90s - aborting");
                MessageBoxA(nullptr,
                    "FiveM bulunamadi (90 saniye).\n\n"
                    "- FiveM acik mi?\n"
                    "- Bir sunucuya girdin mi?\n"
                    "- FiveM guncelleme yaparken miydin?\n\n"
                    "Ayrinti: cheat_debug.log",
                    "premium_menu", MB_OK | MB_ICONERROR);
                Cheat::CloseLog();
                return;
            }

            std::this_thread::sleep_for(std::chrono::seconds(2));
        }

        CheatLog("FiveM initialized!");

        // NVSP stream proof — start it now if the user left it enabled.
        // Runs detached so the injector never stalls startup; NVSP_Apply
        // is idempotent so the render-loop watcher will not double-inject.
        if (g_Options.General.StreamProof)
            std::thread([]() { Cheat::NVSP_Apply(true); }).detach();

        // Setup overlay
        CheatLog("Setting up overlay...");
        M_base::Overlay::Setup(C_Five.GetPid());
        CheatLog("Overlay setup done, initializing...");
        M_base::Overlay::Initialize();
        CheatLog("Overlay initialized!");

        // Start feature threads
        CheatLog("Starting feature threads...");

        std::thread([&]() { Cheat::Silent::run(); }).detach();
        CheatLog("Silent thread started!");

        std::thread([&]() { Cheat::Aim::run(); }).detach();
        CheatLog("Aim thread started!");

        std::thread([&]() { Cheat::Triggerbot::run(); }).detach();
        CheatLog("Triggerbot thread started!");

        Cheat::PlayerNames::Initialize();
        Cheat::PlayerNames::StartUpdateThread();
        CheatLog("PlayerNames initialized!");

        Cheat::Player::StartFeatureThreads();
        CheatLog("Player feature threads started!");

        // Combat Feedback hitlog thread (ported from SHAKE)
        // std::thread([]() { Cheat::CombatFeedback::HitlogLoop(); }).detach();
        CheatLog("CombatFeedback hitlog thread started!");

        // Aim Warning detection thread (ported from SHAKE)
        // std::thread([]() { Cheat::AimWarning::AimWarningLoop(); }).detach();
        CheatLog("AimWarning thread started!");

        g_FeaturesStarted = true;
        CheatLog("All feature threads started!");

        if (M_base::Overlay::IsInitialized())
        {
            CheatLog("Creating ImGui context...");
            ImGui::CreateContext();
            CheatLog("ImGui context created!");

            ImGuiIO& io = ImGui::GetIO();
            io.IniFilename = NULL;
            io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
            io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;

            CheatLog("Initializing ImGui Win32 backend...");
            ImGui_ImplWin32_Init(M_base::Overlay::GetOverlayWindow());
            CheatLog("Win32 backend initialized!");

            CheatLog("Initializing ImGui DX11 backend...");
            ImGui_ImplDX11_Init(M_base::Overlay::dxGetDevice(), M_base::Overlay::dxGetDeviceContext());
            CheatLog("DX11 backend initialized!");

            // Initialize NEW MENU
            CheatLog("Creating NEW menu...");
            g_Menu = create_menu();
            g_Menu->setup_data(M_base::Overlay::dxGetDevice());
            g_Menu->setup_imgui();
            CheatLog("NEW menu created!");

            MGR->esp_p = true;

            // Setup menu tabs with NEW menu
            MGR->add_tab("Aim Assist", "aim");
            MGR->add_subtab("Aim Bot", pages::aimbot);
            MGR->add_subtab("Silent Aim", pages::silent);
            MGR->add_subtab("Trigger Bot", pages::trigger);

            MGR->add_tab("Visuals", "eye");
            MGR->add_subtab("Visuals", pages::visuals);
            MGR->add_subtab("Colors", pages::visuals_colors);
            MGR->add_subtab("Friends", pages::visuals_friends);

            MGR->add_tab("Player", "player");
            MGR->add_subtab("General", pages::player_general);
            MGR->add_subtab("Other", pages::player_freecam);
            MGR->add_subtab("Players", pages::player_players);

            MGR->add_tab("Vehicle", "car");
            MGR->add_subtab("Vehicle", pages::vehicle);
            MGR->add_subtab("Repair", pages::vehicle_repair);
            MGR->add_subtab("Vehicles", pages::vehicle_vehicles);

            MGR->add_tab("Weapon", "weapon");
            MGR->add_subtab("Modifiers", pages::weapon_modifiers);
            MGR->add_subtab("Weapon", pages::weapon_weapon);

            MGR->add_tab("Radar", "radar");
            MGR->add_subtab("Radar", pages::radar);
            MGR->add_subtab("Colors", pages::radar_colors);
            MGR->add_subtab("Around", pages::radar_around);

            MGR->add_tab("Settings", "settings");
            MGR->add_subtab("Settings", pages::settings);
            MGR->add_subtab("Config", pages::settings_config);

            CheatLog("Menu tabs configured!");

            M_base::Overlay::SetupWindowProcHook([](HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) -> LRESULT {
                return ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam);
                });

            // Set initial window style - menu starts visible (no click-through)
            SetWindowLong(M_base::Overlay::GetOverlayWindow(), GWL_EXSTYLE,
                WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED);

            g_CheatInitialized = true;
            CheatLog("Entering main render loop...");

            MSG Message;
            ZeroMemory(&Message, sizeof(Message));
            int frameCount = 0;
            bool menuVisible = true; // Menu starts visible

            while (Message.message != WM_QUIT)
            {
                frameCount++;
                if (frameCount <= 5) {
                    char buf[64];
                    sprintf_s(buf, "Frame %d start", frameCount);
                    CheatLog(buf);
                }

                // Convert FOV colors from g_Options float arrays to ImColor
                ImColor silentfovcolor(g_Options.Silent.SilentFovColor[0], g_Options.Silent.SilentFovColor[1], g_Options.Silent.SilentFovColor[2], g_Options.Silent.SilentFovColor[3]);
                ImColor aimfovcolor(g_Options.Aimbot.AimbotFovColor[0], g_Options.Aimbot.AimbotFovColor[1], g_Options.Aimbot.AimbotFovColor[2], g_Options.Aimbot.AimbotFovColor[3]);

                while (::PeekMessage(&Message, nullptr, 0U, 0U, PM_REMOVE))
                {
                    ::TranslateMessage(&Message);
                    ::DispatchMessage(&Message);
                    if (Message.message == WM_QUIT)
                        break;
                }

                // Check for menu toggle key — ignored until the intro splash has finished.
                // Manual edge detection (GetAsyncKeyState &1 transition bit is unreliable
                // across threads). INSERT primary, DELETE secondary (some keyboards
                // lack a real INSERT key).
                {
                    static bool menuKeyWasDown = false;
                    bool insDown = (GetAsyncKeyState(g_Options.General.MenuKey) & 0x8000) != 0;
                    bool delDown = (GetAsyncKeyState(VK_DELETE) & 0x8000) != 0;
                    bool anyDown = insDown || delDown;
                    if (anyDown && !menuKeyWasDown && (!g_Menu || g_Menu->splash_finished())) {
                        menuVisible = !menuVisible;
                        CheatLog(menuVisible ? "Menu shown (toggle key)" : "Menu hidden (toggle key)");

                        // Toggle click-through based on menu visibility
                        if (menuVisible) {
                            // Menu visible - disable click-through to allow interaction
                            SetWindowLong(M_base::Overlay::GetOverlayWindow(), GWL_EXSTYLE,
                                WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED);
                            SetForegroundWindow(M_base::Overlay::GetOverlayWindow());
                        }
                        else {
                            // Menu hidden - enable click-through
                            SetWindowLong(M_base::Overlay::GetOverlayWindow(), GWL_EXSTYLE,
                                WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT | WS_EX_LAYERED);
                            if (M_base::Overlay::GetTargetWindow())
                                SetForegroundWindow(M_base::Overlay::GetTargetWindow());
                        }
                    }
                    menuKeyWasDown = anyDown;
                }

                // Set mouse cursor visibility based on menu state
                ImGui::GetIO().MouseDrawCursor = menuVisible;

                // NVSP stream proof toggle (manual map into nvcontainer.exe)
                static bool streamon = false;
                if (g_Options.General.StreamProof != streamon)
                {
                    streamon = g_Options.General.StreamProof;
                    const bool want = streamon;
                    std::thread([want]() { Cheat::NVSP_Apply(want); }).detach();
                }

                M_base::Overlay::UpdateWindowPos();

                ImGui_ImplDX11_NewFrame();
                ImGui_ImplWin32_NewFrame();
                ImGui::NewFrame();

                // Update entity list
                C_Five.UpdateEntityList();

                if (!STATUS)
                {
                    g_Options.General.ShutDown = true;   // C_Stop bunu bekliyor
                    Cheat::C_Stop();
                    Cheat::CloseLog();
                    ExitProcess(0);
                }
                        auto now = std::chrono::steady_clock::now();
                        if (std::chrono::duration_cast<std::chrono::milliseconds>(now - lastFocusCheck).count() > 100)
                        {
                            HWND foregroundWindow = GetForegroundWindow();
                            HWND fivemHwnd = M_base::Overlay::GetTargetWindow();
                            HWND overlayHwnd = M_base::Overlay::GetOverlayWindow();
                            shouldDrawOverlay = (foregroundWindow == fivemHwnd || foregroundWindow == overlayHwnd);
                            lastFocusCheck = now;
                        }
                    }
                    else
                    {
                        shouldDrawOverlay = true;
                    }

                    // Render NEW MENU (only if visible)
                    if (menuVisible)
                    {
                        if (frameCount <= 5) CheatLog("Drawing NEW menu...");
                        g_Menu->draw();
                        g_Menu->end();
                        if (frameCount <= 5) CheatLog("NEW menu drawn!");

                        if (MGR->close_requested)
                        {
                            CheatLog("Close requested via menu");
                            // Graceful unload: signal threads, let them restore
                            // game memory (hooks/patches/modifiers), then exit.
                            g_Options.General.ShutDown = true;
                            std::this_thread::sleep_for(std::chrono::milliseconds(1200));
                            PostQuitMessage(0);
                            break;
                        }
                    }

                    // Watermark — drawn every frame, independent of the menu being open
                    // AND independent of Hide-on-Alt-Tab: it must stay visible even when
                    // FiveM loses focus, so it lives outside the shouldDrawOverlay gate.
                    if (g_Menu)
                        g_Menu->watermark();

                    // Feature toast notifications (top-right) — independent of menu open state
                    notify::watch();
                    notify::draw();

                    // Hard-AC warning: once per detection set, if a strict anticheat
                    // is present, nudge toward the Felox-safe profile (no auto-apply).
                    {
                        if (C_Five.ServerACReady())
                        {
                            std::vector<std::string> acs = C_Five.GetServerACs();
                            std::string names;
                            for (auto& a : acs)
                            {
                                if (a == "FeloxAC" || a == "WaveShield" || a == "FiveGuard" ||
                                    a == "WardenAC" || a == "0T_AC" || a == "SniffAC")
                                {
                                    if (!names.empty()) names += ", ";
                                    names += a;
                                }
                            }
                            // key on the AC set so it re-arms on server switch
                            std::string key = std::to_string(acs.size()) + "|" + names;
                            static std::string lastKey;
                            if (!names.empty() && key != lastKey)
                            {
                                lastKey = key;
                                notify::push("Hard AC detected: " + names + " - consider Felox Safe!", false);
                                CheatLog(("Hard AC warning shown: " + names).c_str());
                            }
                            else if (names.empty())
                            {
                                lastKey.clear();
                            }
                        }
                    }

                    // Only draw ESP/FOV if FiveM is focused or HideOnAltTab is disabled
                    if (shouldDrawOverlay)
                    {
                        // ESP and Radar
                        Cheat::ESP::run();
                        Cheat::ESP::DrawActiveFeatures();
                        Cheat::ESP::DrawDamageHitmarker();
                        Cheat::Radar::run();

                        // Combat Feedback: floating damage numbers + hitmarker (SHAKE port)
                        // Cheat::CombatFeedback::DrawFloatingDamage();
                        // Cheat::CombatFeedback::DrawHitmarker();

                        // Aim Warning HUD (SHAKE port)
                        // Cheat::AimWarning::DrawAimWarningHUD();

                        if (g_Options.Silent.drawFov && g_Options.Silent.enable)
                            ImGui::GetBackgroundDrawList()->AddCircle(ImVec2((float)(GetSystemMetrics(SM_CXSCREEN)) / 2, (float)(GetSystemMetrics(SM_CYSCREEN)) / 2), (float)g_Options.Silent.fov, silentfovcolor, 500, 1.5f);

                        if (g_Options.Aimbot.drawFov && g_Options.Aimbot.enable)
                            ImGui::GetBackgroundDrawList()->AddCircle(ImVec2((float)(GetSystemMetrics(SM_CXSCREEN)) / 2, (float)(GetSystemMetrics(SM_CYSCREEN)) / 2), (float)g_Options.Aimbot.fov, aimfovcolor, 500, 1.5f);

                        // Draw locked bone indicator
                        if (g_Options.Silent.enable && g_Options.Silent.showLockedBone && Cheat::Silent::HasCurrentTarget())
                        {
                            Vector3D targetPos = Cheat::Silent::GetCurrentTargetPos();
                            ImVec2 screenPos = C_Five.WorldToScreen(targetPos);
                            if (screenPos.x > 0 && screenPos.y > 0 && screenPos.x < ImGui::GetIO().DisplaySize.x && screenPos.y < ImGui::GetIO().DisplaySize.y)
                            {
                                ImColor whiteColor(1.0f, 1.0f, 1.0f, 1.0f);
                                ImGui::GetBackgroundDrawList()->AddCircleFilled(screenPos, 4.0f, ImColor(0, 0, 0, 160), 24);
                                ImGui::GetBackgroundDrawList()->AddCircleFilled(screenPos, 3.0f, whiteColor, 24);
                            }
                        }
                    }
                }

                ImGui::EndFrame();
                ImGui::Render();

                if (frameCount <= 5) CheatLog("Before dxRefresh...");
                M_base::Overlay::dxRefresh();
                if (frameCount <= 5) CheatLog("Before RenderDrawData...");
                ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
                if (frameCount <= 5) CheatLog("Before Present...");
                M_base::Overlay::dxGetSwapChain()->Present(1, 0); // VSync enabled
                if (frameCount <= 5) CheatLog("Frame complete!");

                if (g_Options.General.ShutDown)
                {
                    CheatLog("Shutdown requested");
                    break;
                }

                // Only add extra delay if ThreadDelay is set
                if (g_Options.General.ThreadDelay > 0.1f)
                    std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(g_Options.General.ThreadDelay));
            }

            CheatLog("Exiting render loop");
        }
    }

    void C_Stop()
    {
        if (!g_Options.General.ShutDown)
            return;

        CheatLog("Stopping cheat...");

        // Tear the NVSP mapping down before we drop the process handles.
        NVSP_Apply(false);

        // Cleanup ImGui
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();

        M_base::Overlay::ShutDown();
        M_base::Overlay::dxShutDown();
        M_base::mem::DetachProcess();

        g_CheatInitialized = false;
        g_FeaturesStarted = false;

        CheatLog("Cheat stopped");
    }

    bool IsReady()
    {
        return g_CheatInitialized && C_Five.IsInitialized();
    }
}