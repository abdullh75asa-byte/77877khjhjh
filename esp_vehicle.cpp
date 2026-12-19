// ===========================================================================
//  Vehicle ESP - arac kutulari, isim, mesafe, can bari
//
//  onceki durum: menude "Enable Vehicle ESP" karti vardi, g_Options.ESP.VehicleESP
//  tanimliydi ama HICBIR KOD okumuyordu. Arac listesi (VehicleList) zaten
//  Fivem.cpp icinde dolduruluyor - Coordinates, Distance, Health, Driver,
//  Name hepsi hazir. Eksik olan sadece cizim tarafiydi.
//
//  kaynak: ghjgfcj/Cheat/Features/Visuals/VehicleESP.cpp (ozellik seti referansi)
//  buradaki fark: o proje her aracin konumunu her karede yeniden okuyordu
//  (GetCoordinate). Bizde okuma zaten vardi; sadece cache'i ciziyoruz, yani
//  ESP acmak ekstra bellek okumasi getirmiyor.
// ===========================================================================
#include "esp_common.hpp"

namespace Cheat
{
    void ESP::DrawVehicles()
    {
        if (!g_Options.ESP.VehicleESP)
            return;

        ImDrawList* drawList = ImGui::GetBackgroundDrawList();
        if (!drawList)
            return;

        // Ayni projection'i oyuncu ESP ile paylas (run() zaten CacheW2S cagirdi;
        // yine de burada da guvence aliyoruz, bu fonksiyon tek basina cagrilabilir).
        C_Five.CacheW2S();

        ImFont* espFont = ImGui::GetFont();
        const float ESP_FS = g_Options.ESP.TextSize;
        if (ESP_FS < 1.f)
            return;

        const ImColor boxColor(g_Options.ESP.VehicleColor[0], g_Options.ESP.VehicleColor[1],
                               g_Options.ESP.VehicleColor[2], g_Options.ESP.VehicleColor[3]);

        const int maxDist = g_Options.ESP.VehicleMaxDistance;
        const bool wantBox     = g_Options.ESP.VehicleBox;
        const bool wantName    = g_Options.ESP.VehicleName;
        const bool wantDist    = g_Options.ESP.VehicleDistance;
        const bool wantHpBar   = g_Options.ESP.VehicleHealthBar;

        if (!wantBox && !wantName && !wantDist && !wantHpBar)
            return;

        std::lock_guard<std::mutex> lock(C_Five.GetLockLists());
        std::vector<VehicleInfo>& vehicles = C_Five.GetVehicleList();

        for (const auto& Current : vehicles)
        {
            CVehicle* veh = Current.Vehicle;
            if (!veh)
                continue;

            // Pointer dogrulama: okunamayan bir adresi WorldToScreen'e vermek
            // oyunu cokertirdi.
            const uint64_t addr = (uint64_t)veh;
            if (addr < 0x1000 || addr > 0x7FFFFFFFFFFF)
                continue;

            // Cordinates daha once UpdateEntities icinde okundu; tekrar okumuyoruz.
            const Vector3D pos = Current.Cordinates;

            if (maxDist > 0 && Current.Distance > maxDist)
                continue;

            const ImVec2 sp = C_Five.WorldToScreenC(pos);
            if (!C_Five.IsOnScreen(sp))
                continue;

            // Aracin gorunur boyutu: 2.2m bir aracin ~1.8m genisligi.
            // Sabit piksel yerine mesafeyle orantili boyut, uzaktakiler kucuk.
            const float dist = (float)Current.Distance;
            const float scale = 90.0f / (dist + 60.0f);
            float w = 46.0f * scale;
            float h = 26.0f * scale;
            if (w < 3.f) w = 3.f;
            if (h < 3.f) h = 3.f;

            const ImVec2 tl(sp.x - w * 0.5f, sp.y - h * 0.5f);
            const ImVec2 br(sp.x + w * 0.5f, sp.y + h * 0.5f);

            // Surucu olan araclar daha parlak, bos olanlar soluk.
            const float alpha = Current.Driver ? 1.0f : 0.55f;
            const ImColor c(g_Options.ESP.VehicleColor[0] * alpha,
                            g_Options.ESP.VehicleColor[1] * alpha,
                            g_Options.ESP.VehicleColor[2] * alpha,
                            g_Options.ESP.VehicleColor[3]);

            if (wantBox)
            {
                drawList->AddRect(tl, br, ImColor(0.f, 0.f, 0.f, 0.55f * alpha), 0.f, 0, 2.f);
                drawList->AddRect(tl, br, c, 0.f, 0, 1.f);
            }

            // Can bari: aracin solunda dikey, 0-1000 araci saglik araligi.
            if (wantHpBar)
            {
                float hp = Current.Health;
                if (hp < 0.f)   hp = 0.f;
                if (hp > 1000.f) hp = 1000.f;
                const float frac = hp / 1000.0f;

                const float barW = 3.0f * scale;
                const float barH = h * 1.2f;
                const ImVec2 bt(sp.x - w * 0.5f - barW * 2.2f, sp.y - barH * 0.5f);
                const ImVec2 bb(sp.x - w * 0.5f - barW * 1.2f, sp.y + barH * 0.5f);

                drawList->AddRectFilled(bt, bb, ImColor(0.f, 0.f, 0.f, 180.f));

                const float fillH = barH * frac;
                if (fillH > 0.5f)
                {
                    drawList->AddRectFilled(
                        ImVec2(bt.x, bb.y - fillH),
                        ImVec2(bb.x, bb.y),
                        ImColor(1.f - frac, frac, 0.2f, 0.95f));
                }
            }

            if (!wantName && !wantDist)
                continue;

            // Metin: isim ustte, mesafe altinda.
            float offsetY = tl.y - 4.0f;

            if (wantName)
            {
                const std::string& nm = Current.Name;
                if (!nm.empty())
                {
                    ImVec2 sz = espFont->CalcTextSizeA(ESP_FS, FLT_MAX, -1.f, nm.c_str(), 0, NULL);
                    const ImVec2 at(sp.x - sz.x * 0.5f, offsetY);
                    drawList->AddText(espFont, ESP_FS, at + ImVec2(1.f, 1.f),
                                      ImColor(0.f, 0.f, 0.f, 0.6f * alpha), nm.c_str());
                    drawList->AddText(espFont, ESP_FS, at, c, nm.c_str());
                    offsetY -= sz.y + 1.0f;
                }
            }

            if (wantDist)
            {
                char buf[24];
                snprintf(buf, sizeof(buf), "%dm", Current.Distance);
                ImVec2 sz = espFont->CalcTextSizeA(ESP_FS, FLT_MAX, -1.f, buf, 0, NULL);
                const ImVec2 at(sp.x - sz.x * 0.5f, br.y + 3.0f);
                drawList->AddText(espFont, ESP_FS, at + ImVec2(1.f, 1.f),
                                  ImColor(0.f, 0.f, 0.f, 0.6f * alpha), buf);
                drawList->AddText(espFont, ESP_FS, at, c, buf);
            }
        }
    }
}