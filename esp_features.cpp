// ===========================================================================
//  ESP - aktif ozellik karti (aktif tuatamalar + suruklenebilir panel)
//
//  esp.cpp icinden ayrildi: 349 satirlik, tamamen bagimsiz bir cizim blogu.
//  run() icindeki hicbir lokal degiskene dokunmuyor.
// ===========================================================================
#include "esp_common.hpp"

namespace Cheat
{
    void ESP::DrawActiveFeatures()
    {
        ImDrawList* drawList = ImGui::GetBackgroundDrawList();
        if (!drawList)
            return;

        // snapshot the view-projection once for all cached WorldToScreenC() calls below
        C_Five.CacheW2S();

        ImVec2 displaySize = ImGui::GetIO().DisplaySize;
        
        // ---- Active features card (draggable while the menu is open; shows keybinds) ----
        ImColor shadowColor(0.0f, 0.0f, 0.0f, 0.5f);   // reused by the Freecam / StreamProof labels below
        if (g_Options.General.ShowActiveFeatures)
        {
            struct FRow { const char* name; int key; };
            std::vector<FRow> rows;
            auto add = [&](bool on, const char* name, int key) { if (on) rows.push_back({ name, key }); };
            add(g_Options.Aimbot.enable,        "Aimbot",         g_Options.Aimbot.key);
            add(g_Options.Silent.enable,        "Silent Aim",     g_Options.Silent.key);
            add(g_Options.Silent.Magic,         "Magic Bullet",   g_Options.Silent.Magic_key);
            add(g_Options.Triggerbot.enable,    "Triggerbot",     g_Options.Triggerbot.key);
            add(g_Options.ESP.enable,           "ESP",            0);
            add(g_Options.Radar.enable,         "Radar",          0);
            add(g_Options.Player.God,           "Godmode",        g_Options.Player.GodKey);
            add(g_Options.Player.SemiGod,       "Semi-God",       g_Options.Player.SemiGodKey);
            add(g_Options.Player.Passive,       "Immortality",    g_Options.Player.PassiveKey);
            add(g_Options.Player.noclip,        "Noclip",         g_Options.Player.NoclipKey);
            add(g_Options.Player.Freecam,       "Freecam",        g_Options.Player.FreecamKey);
            add(g_Options.Player.Nocollision,   "No Collision",   0);
            add(g_Options.Player.NoFallDamage,  "No Fall Damage", 0);
            add(g_Options.Player.PSpeed,        "Player Speed",   0);
            add(g_Options.Exploit.StrafeMacro,  "Strafe Macro",   g_Options.Exploit.StrafeMacroBind);
            add(g_Options.Player.NoRecoil,      "No Recoil",      0);
            add(g_Options.Player.NoSpread,      "No Spread",      0);
            add(g_Options.Player.NoReload,      "No Reload",      0);
            add(g_Options.Player.RangeModify,   "Range Mod",      0);
            add(g_Options.Player.DamageBoost,   "Damage Boost",   0);
            add(g_Options.Player.InfiniteAmmo,  "Infinite Ammo",  0);
            add(g_Options.Player.VehicleGod,    "Veh Godmode",    0);
            add(g_Options.Exploit.stealcar,     "Steal Car",      0);
            add(g_Options.Player.Absorption,    "Absorption",     0);

            if (!rows.empty())
            {
                ImFont* uf = f::medium14 ? f::medium14 : ImGui::GetFont();
                ImFont* sf = f::medium12 ? f::medium12 : ImGui::GetFont();
                const float FS = 12.5f, KFS = 11.f;
                const float rowH = 19.f, padX = 11.f, headerH = 23.f, padY = 6.f;

                float maxNameW = 0.f, maxKeyW = 0.f;
                for (auto& r : rows)
                {
                    maxNameW = ImMax(maxNameW, uf->CalcTextSizeA(FS, FLT_MAX, -1.f, r.name, 0, NULL).x);
                    if (r.key > 0) { std::string kn = VkName(r.key); maxKeyW = ImMax(maxKeyW, sf->CalcTextSizeA(KFS, FLT_MAX, -1.f, kn.c_str(), 0, NULL).x + 12.f); }
                }
                float panelW = padX * 2.f + maxNameW + (maxKeyW > 0.f ? 16.f + maxKeyW : 0.f);
                if (panelW < 148.f) panelW = 148.f;
                float panelH = headerH + padY * 2.f + (float)rows.size() * rowH;

                static float px = -1.f, py = -1.f;      // default: middle-right of the screen (set once)
                if (px < 0.f) { px = displaySize.x - panelW - 18.f; py = (displaySize.y - panelH) * 0.5f; }
                static bool dragging = false;
                bool menuOpen = interfaceObject.GetMenuOpen();
                ImGuiIO& io = ImGui::GetIO();
                ImVec2 mp = io.MousePos;
                bool over = (mp.x >= px && mp.x <= px + panelW && mp.y >= py && mp.y <= py + panelH);
                if (menuOpen && over && io.MouseDown[0] && !dragging) dragging = true;
                if (!io.MouseDown[0]) dragging = false;
                if (dragging && menuOpen) { px += io.MouseDelta.x; py += io.MouseDelta.y; }
                px = ImClamp(px, 0.f, displaySize.x - panelW);
                py = ImClamp(py, 0.f, displaySize.y - panelH);

                ImVec2 p0(px, py), p1(px + panelW, py + panelH);
                const float rnd = 8.f;
                // palette matched to the Players-Around panel
                ImColor cardBg(c::bg.Value.x, c::bg.Value.y, c::bg.Value.z, 0.96f);
                ImColor stripe(1.f, 1.f, 1.f, 0.03f);
                ImColor border   = c::white12;
                ImColor titleCol = c::white72;
                ImColor accent   = c::primary;
                ImColor accentDim(accent.Value.x, accent.Value.y, accent.Value.z, 0.14f);

                drawList->AddShadowRect(p0, p1, ImColor(0.f, 0.f, 0.f, 0.55f), 30.f, ImVec2(0.f, 5.f), 0, rnd);
                drawList->AddRectFilled(p0, p1, cardBg, rnd);
                drawList->AddRectFilled(p0, ImVec2(p1.x, py + headerH), stripe, rnd, ImDrawFlags_RoundCornersTop);
                drawList->AddLine(ImVec2(p0.x + rnd, py + 1.f), ImVec2(p1.x - rnd, py + 1.f), ImColor(1.f, 1.f, 1.f, 0.06f), 1.f);
                drawList->AddLine(ImVec2(p0.x, py + headerH), ImVec2(p1.x, py + headerH), border, 1.f);
                drawList->AddRect(p0, p1, border, rnd, 0, 1.4f);
                drawList->AddRectFilled(p0, ImVec2(px + 3.f, py + headerH), accent, rnd, ImDrawFlags_RoundCornersLeft);

                drawList->AddText(sf, 11.f, ImVec2(px + padX, py + (headerH - 11.f) * 0.5f - 1.f), titleCol, "ACTIVE");
                {
                    std::string cs = std::to_string((int)rows.size());
                    ImVec2 css = sf->CalcTextSizeA(11.f, FLT_MAX, -1.f, cs.c_str(), 0, NULL);
                    float bw = css.x + 12.f, bh = 15.f;
                    ImVec2 bpos(p1.x - 9.f - bw, py + (headerH - bh) * 0.5f);
                    drawList->AddRectFilled(bpos, ImVec2(bpos.x + bw, bpos.y + bh), accentDim, bh * 0.5f);
                    drawList->AddText(sf, 11.f, ImVec2(bpos.x + (bw - css.x) * 0.5f, bpos.y + (bh - css.y) * 0.5f), accent, cs.c_str());
                }

                float ry = py + headerH + padY;
                for (auto& r : rows)
                {
                    drawList->AddText(uf, FS, ImVec2(px + padX, ry + (rowH - FS) * 0.5f - 1.f), ImColor(255, 255, 255, 255), r.name);
                    if (r.key > 0)
                    {
                        std::string kn = VkName(r.key);
                        ImVec2 ks = sf->CalcTextSizeA(KFS, FLT_MAX, -1.f, kn.c_str(), 0, NULL);
                        ImVec2 k1(p1.x - padX, ry + rowH - 3.5f), k0(k1.x - ks.x - 10.f, ry + 3.5f);
                        drawList->AddRectFilled(k0, k1, accentDim, 4.f);
                        drawList->AddText(sf, KFS, ImVec2(k0.x + 5.f, ry + (rowH - ks.y) * 0.5f - 0.5f), accent, kn.c_str());
                    }
                    ry += rowH;
                }
            }
        }
        
        // Freecam - crosshair'in altÃƒÆ’Ã¢â‚¬ÂÃƒâ€šÃ‚Â±nda kÃƒÆ’Ã†â€™Ãƒâ€šÃ‚Â¼ÃƒÆ’Ã†â€™Ãƒâ€šÃ‚Â§ÃƒÆ’Ã†â€™Ãƒâ€šÃ‚Â¼k yazÃƒÆ’Ã¢â‚¬ÂÃƒâ€šÃ‚Â±
        if (g_Options.Player.Freecam) {
            ImVec2 center(displaySize.x * 0.5f, displaySize.y * 0.5f);
            const char* freecamText = "Freecam";
            ImVec2 textSize = ImGui::CalcTextSize(freecamText);
            ImVec2 textPos(center.x - textSize.x * 0.5f, center.y + 25.0f);
            
            ImColor whiteColor(1.0f, 1.0f, 1.0f, 1.0f); // Beyaz
            drawList->AddText(ImVec2(textPos.x + 1, textPos.y + 1), shadowColor, freecamText);
            drawList->AddText(textPos, whiteColor, freecamText);
        }
        
        // StreamProof - saÃƒÆ’Ã¢â‚¬ÂÃƒâ€¦Ã‚Â¸ alt kÃƒÆ’Ã†â€™Ãƒâ€šÃ‚Â¶ÃƒÆ’Ã¢â‚¬Â¦Ãƒâ€¦Ã‚Â¸e
        if (g_Options.General.StreamProof) {
            const char* streamText = "StreamProof";
            ImVec2 textSize = ImGui::CalcTextSize(streamText);
            ImVec2 textPos(displaySize.x - textSize.x - 15.0f, displaySize.y - textSize.y - 30.0f);
            
            ImColor streamColor(1.0f, 1.0f, 1.0f, 0.85f); // Beyaz, az saydam
            drawList->AddText(ImVec2(textPos.x + 1, textPos.y + 1), shadowColor, streamText);
            drawList->AddText(textPos, streamColor, streamText);
        }

        // ---- Custom crosshair ----
        if (g_Options.Crosshair.enable)
        {
            const ImVec2 cc(displaySize.x * 0.5f, displaySize.y * 0.5f);
            ImColor xcol(g_Options.Crosshair.color[0], g_Options.Crosshair.color[1], g_Options.Crosshair.color[2], g_Options.Crosshair.color[3]);
            const float sz = g_Options.Crosshair.size, th = g_Options.Crosshair.thickness, gp = g_Options.Crosshair.gap;
            const int st = g_Options.Crosshair.style;
            if (st == 0 || st == 1) {
                drawList->AddLine(ImVec2(cc.x - gp - sz, cc.y), ImVec2(cc.x - gp, cc.y), xcol, th);
                drawList->AddLine(ImVec2(cc.x + gp, cc.y), ImVec2(cc.x + gp + sz, cc.y), xcol, th);
                drawList->AddLine(ImVec2(cc.x, cc.y - gp - sz), ImVec2(cc.x, cc.y - gp), xcol, th);
                drawList->AddLine(ImVec2(cc.x, cc.y + gp), ImVec2(cc.x, cc.y + gp + sz), xcol, th);
            }
            if (st == 1 || st == 2) drawList->AddCircleFilled(cc, th, xcol);
            if (st == 3) drawList->AddCircle(cc, sz, xcol, 32, th);
            // ---- New styles ported from SHAKE ----
            if (st == 4) { // X-Cross
                float d = sz * 0.707f; // cos(45)
                drawList->AddLine(ImVec2(cc.x - d, cc.y - d), ImVec2(cc.x - gp*0.707f, cc.y - gp*0.707f), xcol, th);
                drawList->AddLine(ImVec2(cc.x + d, cc.y - d), ImVec2(cc.x + gp*0.707f, cc.y - gp*0.707f), xcol, th);
                drawList->AddLine(ImVec2(cc.x - d, cc.y + d), ImVec2(cc.x - gp*0.707f, cc.y + gp*0.707f), xcol, th);
                drawList->AddLine(ImVec2(cc.x + d, cc.y + d), ImVec2(cc.x + gp*0.707f, cc.y + gp*0.707f), xcol, th);
            }
            if (st == 5) { // Dual Circle
                drawList->AddCircle(cc, sz, xcol, 32, th);
                drawList->AddCircle(cc, sz * 0.5f, xcol, 24, th * 0.7f);
                drawList->AddCircleFilled(cc, th * 0.8f, xcol);
            }
            if (st == 6) { // Spoke Wheel
                const int spokes = 8;
                for (int i = 0; i < spokes; i++) {
                    float angle = (float)i * (3.14159f * 2.0f / spokes);
                    float ca = cosf(angle), sa = sinf(angle);
                    drawList->AddLine(ImVec2(cc.x + ca * gp, cc.y + sa * gp),
                                      ImVec2(cc.x + ca * sz, cc.y + sa * sz), xcol, th);
                }
                drawList->AddCircle(cc, sz, xcol, 32, th * 0.5f);
            }
            if (st == 7) { // Diamond
                drawList->AddLine(ImVec2(cc.x, cc.y - sz), ImVec2(cc.x + sz, cc.y), xcol, th);
                drawList->AddLine(ImVec2(cc.x + sz, cc.y), ImVec2(cc.x, cc.y + sz), xcol, th);
                drawList->AddLine(ImVec2(cc.x, cc.y + sz), ImVec2(cc.x - sz, cc.y), xcol, th);
                drawList->AddLine(ImVec2(cc.x - sz, cc.y), ImVec2(cc.x, cc.y - sz), xcol, th);
                drawList->AddCircleFilled(cc, th, xcol);
            }
            if (st == 8) { // Saw Tooth
                const int teeth = 12;
                for (int i = 0; i < teeth; i++) {
                    float a1 = (float)i * (3.14159f * 2.0f / teeth);
                    float a2 = (float)(i + 1) * (3.14159f * 2.0f / teeth);
                    float amid = (a1 + a2) * 0.5f;
                    float r1 = sz * 0.6f, r2 = sz;
                    drawList->AddLine(ImVec2(cc.x + cosf(a1) * r1, cc.y + sinf(a1) * r1),
                                      ImVec2(cc.x + cosf(amid) * r2, cc.y + sinf(amid) * r2), xcol, th);
                    drawList->AddLine(ImVec2(cc.x + cosf(amid) * r2, cc.y + sinf(amid) * r2),
                                      ImVec2(cc.x + cosf(a2) * r1, cc.y + sinf(a2) * r1), xcol, th);
                }
            }
            if (st == 9) { // Spiderweb
                const int rings = 3, spokes = 8;
                for (int r = 1; r <= rings; r++) {
                    float radius = sz * ((float)r / rings);
                    drawList->AddCircle(cc, radius, xcol, 32, th * 0.4f);
                }
                for (int i = 0; i < spokes; i++) {
                    float angle = (float)i * (3.14159f * 2.0f / spokes);
                    drawList->AddLine(cc, ImVec2(cc.x + cosf(angle) * sz, cc.y + sinf(angle) * sz), xcol, th * 0.4f);
                }
                drawList->AddCircleFilled(cc, th, xcol);
            }
        }

        // ---- Vehicle ESP (clean stacked layout ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â‚¬Å¡Ã‚Â¬ÃƒÂ¢Ã¢â€šÂ¬Ã‚Â same font as player ESP) ----
        //   Name
        // ----------   health bar
        //   [24m]
        if (g_Options.ESP.VehicleESP)
        {
            ImFont* vFont = f::medium14 ? f::medium14 : ImGui::GetFont();
            const float V_FS = 13.f;
            const bool wantName = g_Options.ESP.VehicleName;
            const bool wantDist = g_Options.ESP.VehicleDistance;
            const bool wantHP   = g_Options.ESP.VehicleHealthBar;
            const int  vmax     = g_Options.ESP.VehicleMaxDistance;
            ImColor vcol(g_Options.ESP.VehicleColor[0], g_Options.ESP.VehicleColor[1], g_Options.ESP.VehicleColor[2], g_Options.ESP.VehicleColor[3]);

            // Snapshot only what we need, holding the lock for microseconds (cached
            // projection = pure math, no game reads), then draw fully unlocked so we
            // never stall behind the vehicle-list rebuild thread. This is what keeps
            // the framerate up with many vehicles on screen.
            struct VDraw { ImVec2 sp; float health; int dist; std::string name; };
            static std::vector<VDraw> vsnap;
            vsnap.clear();
            try {
                std::lock_guard<std::mutex> lock(C_Five.GetLockLists2());
                auto& vl = C_Five.GetVehicleList();
                vsnap.reserve(vl.size());
                for (auto& veh : vl)
                {
                    if (!veh.Vehicle) continue;
                    if (veh.Distance < 0 || veh.Distance > vmax) continue;
                    ImVec2 sp = C_Five.WorldToScreenC(veh.Cordinates);
                    if (sp.x <= 0.f || sp.y <= 0.f) continue;
                    VDraw d; d.sp = sp; d.health = veh.Health; d.dist = veh.Distance;
                    if (wantName) d.name = veh.Name;
                    vsnap.push_back(std::move(d));
                }
            } catch (...) {}

            for (auto& d : vsnap)
            {
                // health-bar width scales down with distance
                float barW = 3000.f / (float)(d.dist + 1);
                if (barW < 34.f) barW = 34.f; else if (barW > 110.f) barW = 110.f;
                const float barTh = 3.5f, barR = barTh * 0.5f;
                const float barLeft = d.sp.x - barW * 0.5f, barRight = d.sp.x + barW * 0.5f, barY = d.sp.y;

                // health bar (middle)
                if (wantHP) {
                    float hp = d.health; if (hp < 0.f) hp = 0.f; else if (hp > 1000.f) hp = 1000.f;
                    float frac = hp / 1000.f;
                    ImVec2 bg0(barLeft, barY - barR), bg1(barRight, barY + barR);
                    drawList->AddRectFilled(bg0, bg1, ImColor(0, 0, 0, 150), barR);
                    drawList->AddRect(bg0 - ImVec2(0.5f, 0.5f), bg1 + ImVec2(0.5f, 0.5f), ImColor(0, 0, 0, 180), barR, 0, 1.f);
                    ImColor hcol(1.f - frac, 0.35f + 0.55f * frac, 0.20f, 1.f);   // red -> green
                    drawList->AddRectFilled(bg0, ImVec2(barLeft + barW * frac, barY + barR), hcol, barR);
                }

                // name (top, centered)
                if (wantName && !d.name.empty()) {
                    ImVec2 ts = vFont->CalcTextSizeA(V_FS, FLT_MAX, -1.f, d.name.c_str(), 0, NULL);
                    ImVec2 tp(d.sp.x - ts.x * 0.5f, barY - barR - ts.y - 3.f);
                    drawList->AddText(vFont, V_FS, tp + ImVec2(1, 1), ImColor(0, 0, 0, 160), d.name.c_str());
                    drawList->AddText(vFont, V_FS, tp, vcol, d.name.c_str());
                }

                // distance (bottom, centered)
                if (wantDist) {
                    char db[24]; snprintf(db, sizeof db, "[%dm]", d.dist);
                    ImVec2 ts = vFont->CalcTextSizeA(V_FS, FLT_MAX, -1.f, db, 0, NULL);
                    ImVec2 tp(d.sp.x - ts.x * 0.5f, barY + barR + 3.f);
                    drawList->AddText(vFont, V_FS, tp + ImVec2(1, 1), ImColor(0, 0, 0, 160), db);
                    drawList->AddText(vFont, V_FS, tp, vcol, db);
                }
            }
        }

        // ---- Aiming At You alert ----
        if (g_Options.ESP.AimingAtYou)
        {
            auto lp = C_Five.GetLocalPlayerInfo();
            if (lp.Ped)
            {
                Vector3D myPos = lp.WorldPos;
                bool anyAim = false;
                try {
                    std::lock_guard<std::mutex> lock(C_Five.GetLockLists());
                    for (auto& ent : C_Five.GetEntitiyList())
                    {
                        if (ent.StaticInfo.bIsLocalPlayer) continue;
                        CPed* ped = ent.StaticInfo.Ped;
                        if (!ped) continue;
                        if (!ped->HasConfigFlag(CPED_CONFIG_FLAG_IsAimingGun)) continue;
                        Vector3D pp = ent.Cordinates;
                        Vector3D fwd = M_base::mem::Read<Vector3D>((uintptr_t)ped + 0x70);
                        Vector3D to = { myPos.x - pp.x, myPos.y - pp.y, myPos.z - pp.z };
                        float tl = sqrtf(to.x * to.x + to.y * to.y + to.z * to.z);
                        float fl = sqrtf(fwd.x * fwd.x + fwd.y * fwd.y + fwd.z * fwd.z);
                        if (tl < 0.01f || fl < 0.01f) continue;
                        float dot = (to.x * fwd.x + to.y * fwd.y + to.z * fwd.z) / (tl * fl);
                        if (dot > 0.90f) { anyAim = true; break; }
                    }
                } catch (...) {}
                if (anyAim)
                {
                    ImColor acol(g_Options.ESP.AimingAtYouColor[0], g_Options.ESP.AimingAtYouColor[1], g_Options.ESP.AimingAtYouColor[2], g_Options.ESP.AimingAtYouColor[3]);
                    const char* txt = "! AIMING AT YOU !";
                    ImVec2 ts = ImGui::CalcTextSize(txt);
                    ImVec2 tp(displaySize.x * 0.5f - ts.x * 0.5f, displaySize.y * 0.20f);
                    drawList->AddText(tp + ImVec2(1, 1), ImColor(0, 0, 0, 180), txt);
                    drawList->AddText(tp, acol, txt);
                }
            }
        }

        // ---- Ghost Peek marker: shows where you'll teleport back to ----
        if (g_Options.Player.GhostPeekEnabled && g_Options.Player.HasGhostPeekPosition)
        {
            ImVec2 sp = C_Five.WorldToScreen(g_Options.Player.GhostPeekPosition);
            if (sp.x > 0.f && sp.y > 0.f)
            {
                ImColor mcol(0.3f, 1.0f, 0.5f, 1.0f);
                drawList->AddLine(ImVec2(sp.x, sp.y), ImVec2(sp.x, sp.y - 24.f), mcol, 2.f);
                drawList->AddCircleFilled(sp, 4.f, mcol);
                drawList->AddCircle(sp, 8.f, ImColor(0, 0, 0, 160), 16, 3.f);
                drawList->AddCircle(sp, 8.f, mcol, 16, 1.5f);
                const char* gt = "Ghost Peek";
                ImVec2 gts = ImGui::CalcTextSize(gt);
                ImVec2 gtp(sp.x - gts.x * 0.5f, sp.y - 40.f);
                drawList->AddText(gtp + ImVec2(1, 1), ImColor(0, 0, 0, 160), gt);
                drawList->AddText(gtp, mcol, gt);
            }
        }
    }

}
