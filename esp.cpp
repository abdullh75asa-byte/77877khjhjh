// ===========================================================================
//  ESP - oyuncu cizimi
//
//  Bu dosya bir zamanlar 652 satirdi ve run() icinde 6 farkli sorumluluk
//  yavru oluyordu (kutu, iskelet, can/zirh bari, metin yerlesimi, dost
//  tusu, kare basligi). Simdi:
//
//    buildFrame()      -> kare basina ortak veriler
//    buildPedView()    -> tek ped'in ekran koordinatlari
//    drawAdvancedBox() -> Full / Corner / 3D kutu
//    drawSimpleBox()   -> eski ince kutu + dolgu
//    drawSkeleton()    -> iskelet
//    drawBars()        -> can + zirh
//    drawTexts()       -> isim / silah / mesafe / ID / snapline
//    run()             -> yalnizca bunlari sirayla cagirir
//
//  Yeni bir ESP parcasi = yeni fonksiyon + run() icinde tek cagri satiri.
// ===========================================================================
#include "esp_common.hpp"

namespace Cheat
{
    namespace ESP
    {
        void DrawLineOutline(ImVec2 from, ImVec2 to, ImColor color, float thickness)
        {
            ImDrawList* dl = ImGui::GetBackgroundDrawList();
            if (dl) dl->AddLine(from, to, color, thickness);
        }

        // =====================================================================
        //  Kare basligi: secenekler, renkler, ekran olculeri
        // =====================================================================
        static void buildFrame(EspFrame& F)
        {
            F.screenW = ImGui::GetIO().DisplaySize.x;
            F.screenH = ImGui::GetIO().DisplaySize.y;
            F.screenCenter  = ImVec2(F.screenW * 0.5f, F.screenH * 0.5f);
            F.bottomCenter = ImVec2(F.screenW * 0.5f, F.screenH);

            F.box = g_Options.ESP.Box;
            F.skeleton = g_Options.ESP.Skeleton;
            F.name = g_Options.ESP.Name;
            F.weapon = g_Options.ESP.WeaponName;
            F.distanceesp = g_Options.ESP.DistanceESP;
            F.health = g_Options.ESP.HealthBar;
            F.armor = g_Options.ESP.ArmorBar;
            F.line = g_Options.ESP.SnapLines;
            F.headCircle = g_Options.ESP.HeadCircle;
            F.showFriends = g_Options.ESP.ShowFriends;
            F.visibleCheck = g_Options.ESP.visible;
            F.advancedBox = g_Options.ESP.DrawBox.Enabled;
            F.offscreen = g_Options.ESP.OffscreenESP;
            F.offscreenPulse = g_Options.ESP.OffscreenESPPulse;
            F.offscreenRange = g_Options.ESP.OffscreenESPRange;

            F.maxDistance = g_Options.ESP.MaxDistance;
            F.textMaxDist = (float)g_Options.ESP.TextMaxDistance;
            F.lockedNetId = Cheat::Silent::GetLockedNetId();
            F.arrowRadius = g_Options.ESP.ArrowRadius;
            F.headCircleRadius = g_Options.ESP.HeadCircleRadius;
            F.boxWidthMul = 1.2f;

            F.boxColor        = ImColor(g_Options.ESP.BoxColor[0], g_Options.ESP.BoxColor[1], g_Options.ESP.BoxColor[2], g_Options.ESP.BoxColor[3]);
            F.skelColor       = ImColor(g_Options.ESP.SkeletonColor[0], g_Options.ESP.SkeletonColor[1], g_Options.ESP.SkeletonColor[2], g_Options.ESP.SkeletonColor[3]);
            F.distColor       = ImColor(g_Options.ESP.DistanceColor[0], g_Options.ESP.DistanceColor[1], g_Options.ESP.DistanceColor[2], g_Options.ESP.DistanceColor[3]);
            F.lineColor       = ImColor(g_Options.ESP.SnaplinesColor[0], g_Options.ESP.SnaplinesColor[1], g_Options.ESP.SnaplinesColor[2], g_Options.ESP.SnaplinesColor[3]);
            F.weaponColor     = ImColor(g_Options.ESP.WeaponNameColor[0], g_Options.ESP.WeaponNameColor[1], g_Options.ESP.WeaponNameColor[2], g_Options.ESP.WeaponNameColor[3]);
            F.nameColor       = ImColor(g_Options.ESP.NameColor[0], g_Options.ESP.NameColor[1], g_Options.ESP.NameColor[2], g_Options.ESP.NameColor[3]);
            F.healthColor     = ImColor(g_Options.ESP.HealthBarColor[0], g_Options.ESP.HealthBarColor[1], g_Options.ESP.HealthBarColor[2], g_Options.ESP.HealthBarColor[3]);
            F.armorColor      = ImColor(g_Options.ESP.ArmorBarColor[0], g_Options.ESP.ArmorBarColor[1], g_Options.ESP.ArmorBarColor[2], g_Options.ESP.ArmorBarColor[3]);
            F.arrowColor      = ImColor(g_Options.ESP.ArrowColor[0], g_Options.ESP.ArrowColor[1], g_Options.ESP.ArrowColor[2], g_Options.ESP.ArrowColor[3]);
            F.invisibleColor  = ImColor(g_Options.ESP.InvisibleColor[0], g_Options.ESP.InvisibleColor[1], g_Options.ESP.InvisibleColor[2], g_Options.ESP.InvisibleColor[3]);
            F.friendColor     = ImColor(g_Options.ESP.FriendColor[0], g_Options.ESP.FriendColor[1], g_Options.ESP.FriendColor[2], g_Options.ESP.FriendColor[3]);
            F.headCircleColor = ImColor(g_Options.ESP.HeadCircleColor[0], g_Options.ESP.HeadCircleColor[1], g_Options.ESP.HeadCircleColor[2], g_Options.ESP.HeadCircleColor[3]);
            F.lockedColor     = ImColor(g_Options.ESP.LockedColor[0], g_Options.ESP.LockedColor[1], g_Options.ESP.LockedColor[2], g_Options.ESP.LockedColor[3]);
            F.offscreenColor = ImColor(g_Options.ESP.OffscreenESPColor[0], g_Options.ESP.OffscreenESPColor[1], g_Options.ESP.OffscreenESPColor[2], g_Options.ESP.OffscreenESPColor[3]);
        }

        // =====================================================================
        //  Tek ped'in ekran koordinatlari + kutu dikdortgeni
        // =====================================================================
        static bool buildPedView(Entity& Current, const EspFrame& F, EspPedView& V)
        {
            V.distance = Current.Distance;
            if (V.distance > F.maxDistance)
                return false;

            // Metin sadece bu mesafenin altinda; uzaktakiler sadece kutu.
            V.drawText = (F.textMaxDist <= 0.f) || (V.distance <= F.textMaxDist);
            V.visible = Current.Visible;
            V.isFriend = Current.IsFriend;
            V.isLocked = (F.lockedNetId > 0 && Current.StaticInfo.NetId == F.lockedNetId);

            // Dunya konumunu KARE BASINA yeniden projeksiyon et.
            // Entity listesinde hesaplanan ekran koordinatlari saniyede birkac
            // kez guncelleniyordu; kamera ise her kare donuyor -> aradaki surede
            // kutular ekranda donuyordu. WorldToScreenC per-frame onbellek
            // matrisini kullandigi icin ekstra bellek okumasi yok.
            V.pedPos = C_Five.WorldToScreenC(Current.Cordinates);
            if (V.pedPos.x <= 0 || V.pedPos.y <= 0) return false;

            V.head = C_Five.WorldToScreenC(Current.HeadVEC);
            if (V.head.x <= 0 || V.head.y <= 0 || V.head.x > F.screenW || V.head.y > F.screenH) return false;

            const ImVec2 leftFoot  = C_Five.WorldToScreenC(Current.LeftFootVEC);
            if (leftFoot.x <= 0 || leftFoot.y <= 0) return false;
            const ImVec2 rightFoot = C_Five.WorldToScreenC(Current.RightFootVEC);
            if (rightFoot.x <= 0 || rightFoot.y <= 0) return false;

            V.height = (leftFoot.y > rightFoot.y ? leftFoot.y : rightFoot.y) - V.head.y;
            V.width = V.height / 1.8f;
            V.pedCenterY = V.head.y + V.height * 0.5f;
            V.height *= 1.2f;
            V.newWidth = V.width * F.boxWidthMul;

            V.boxLeft   = V.pedPos.x - V.newWidth * 0.5f;
            V.boxRight  = V.pedPos.x + V.newWidth * 0.5f;
            V.boxTop    = V.pedCenterY - V.height * 0.5f;
            V.boxBottom = V.pedCenterY + V.height * 0.5f;
            V.boxCX     = V.pedPos.x;
            return true;
        }

        // =====================================================================
        //  Gelişmis kutu: Full / Corner / 3D
        // =====================================================================
        static void drawAdvancedBox(Entity& Current, const EspFrame& F, EspPedView& V)
        {
            if (!F.advancedBox) return;
            ImDrawList* dl = F.drawList;

            ImColor color(g_Options.ESP.DrawBox.Color[0], g_Options.ESP.DrawBox.Color[1], g_Options.ESP.DrawBox.Color[2], g_Options.ESP.DrawBox.Color[3]);
            if (Current.IsFriend)                     color = F.friendColor;
            else if (!V.visible && F.visibleCheck)   color = F.invisibleColor;
            if (V.isLocked)                           color = F.lockedColor;

            const float halfW = (V.newWidth * 0.5f) * g_Options.ESP.DrawBox.Size;
            const float pTop = V.pedCenterY - V.height * 0.5f;
            const float pBottom = V.pedCenterY + V.height * 0.5f;
            const int boxType = g_Options.ESP.DrawBox.SelectedType;

            auto gradient = [&]() {
                if (!g_Options.ESP.DrawBox.GradientEnabled) return;
                ImColor topC, botC;
                const float intensity = g_Options.ESP.DrawBox.GradientIntensity;
                if (g_Options.ESP.DrawBox.UseCustomGradient) {
                    topC = ImColor(g_Options.ESP.DrawBox.BoxGradientTopColor[0], g_Options.ESP.DrawBox.BoxGradientTopColor[1],
                                   g_Options.ESP.DrawBox.BoxGradientTopColor[2], g_Options.ESP.DrawBox.BoxGradientTopColor[3] * intensity);
                    botC = ImColor(g_Options.ESP.DrawBox.BoxGradientBottomColor[0], g_Options.ESP.DrawBox.BoxGradientBottomColor[1],
                                   g_Options.ESP.DrawBox.BoxGradientBottomColor[2], g_Options.ESP.DrawBox.BoxGradientBottomColor[3] * intensity);
                } else {
                    topC = ImColor(color.Value.x * 0.6f, color.Value.y * 0.6f, color.Value.z * 0.6f, 0.25f * intensity);
                    botC = ImColor(color.Value.x * 0.1f, color.Value.y * 0.1f, color.Value.z * 0.1f, 0.35f * intensity);
                }
                dl->AddRectFilledMultiColor(
                    ImVec2(V.pedPos.x - halfW + 1, pTop + 1), ImVec2(V.pedPos.x + halfW - 1, pBottom - 1),
                    ImGui::ColorConvertFloat4ToU32(topC), ImGui::ColorConvertFloat4ToU32(topC),
                    ImGui::ColorConvertFloat4ToU32(botC), ImGui::ColorConvertFloat4ToU32(botC));
            };

            if (boxType == 0) {                                   // Full Box
                gradient();
                dl->AddRect(ImVec2(V.pedPos.x - halfW, pTop), ImVec2(V.pedPos.x + halfW, pBottom), color, 0.f, 0, 1.f);
            }
            else if (boxType == 1) {                              // Corner Box
                gradient();
                const float s = V.height * 0.25f;
                const float l = V.pedPos.x - halfW, r = V.pedPos.x + halfW;
                dl->AddLine(ImVec2(l, pTop), ImVec2(l + s, pTop), color, 1.f);
                dl->AddLine(ImVec2(r - s, pTop), ImVec2(r, pTop), color, 1.f);
                dl->AddLine(ImVec2(l, pTop), ImVec2(l, pTop + s), color, 1.f);
                dl->AddLine(ImVec2(r, pTop), ImVec2(r, pTop + s), color, 1.f);
                dl->AddLine(ImVec2(l, pBottom - s), ImVec2(l, pBottom), color, 1.f);
                dl->AddLine(ImVec2(r - s, pBottom), ImVec2(r, pBottom), color, 1.f);
                dl->AddLine(ImVec2(l, pBottom), ImVec2(l + s, pBottom), color, 1.f);
                dl->AddLine(ImVec2(r - s, pBottom), ImVec2(r, pBottom), color, 1.f);
            }
            else if (boxType == 2) {                              // 3D Box
                const float depth = 10.0f;
                const ImColor dark(color.Value.x * 0.5f, color.Value.y * 0.5f, color.Value.z * 0.5f, color.Value.w);
                const float l = V.pedPos.x - halfW, r = V.pedPos.x + halfW;
                const float t = V.head.y, b = pBottom;
                dl->AddRect(ImVec2(l + depth, t - depth), ImVec2(r + depth, b - depth), ImColor(0.f, 0.f, 0.f, 0.3f), 0.f, 0, 1.5f);
                dl->AddLine(ImVec2(l, t), ImVec2(l + depth, t - depth), dark, 1.5f);
                dl->AddLine(ImVec2(r, t), ImVec2(r + depth, t - depth), dark, 1.5f);
                dl->AddLine(ImVec2(l, b), ImVec2(l + depth, b - depth), dark, 1.5f);
                dl->AddLine(ImVec2(r, b), ImVec2(r + depth, b - depth), dark, 1.5f);
                dl->AddRect(ImVec2(l, t), ImVec2(r, b), color, 0.f, 0, 2.0f);
            }
        }

        // =====================================================================
        //  Eski ince kutu + yari saydam dolgu + bas halkasi
        // =====================================================================
        static void drawSimpleBox(Entity& Current, const EspFrame& F, EspPedView& V)
        {
            ImDrawList* dl = F.drawList;

            if (F.box)
            {
                ImColor bxcol = F.boxColor;
                if (!V.visible && F.visibleCheck)   bxcol = F.invisibleColor;
                else if (Current.IsFriend)         bxcol = F.friendColor;
                if (V.isLocked)                    bxcol = F.lockedColor;

                const ImVec2 rMin(V.boxLeft, V.boxTop), rMax(V.boxRight, V.boxBottom);
                const ImColor shadow(0.f, 0.f, 0.f, 0.5f);

                if (!g_Options.ESP.BoxDashed)
                {
                    dl->AddRect(rMin - ImVec2(1, 1), rMax + ImVec2(1, 1), shadow, 0.f, 0, 1.f);
                    dl->AddRect(rMin, rMax, bxcol, 0.f, 0, 1.f);
                }
                else
                {
                    const float L = (rMax.x - rMin.x) * 0.22f;   // yatay/ve dikey esit
                    const ImVec2 tl = rMin, tr(rMax.x, rMin.y), bl(rMin.x, rMax.y), br = rMax;
                    auto corners = [&](ImColor col, ImVec2 o) {
                        dl->AddLine(tl + o, ImVec2(tl.x + L, tl.y) + o, col, 1.f); dl->AddLine(tl + o, ImVec2(tl.x, tl.y + L) + o, col, 1.f);
                        dl->AddLine(tr + o, ImVec2(tr.x - L, tr.y) + o, col, 1.f); dl->AddLine(tr + o, ImVec2(tr.x, tr.y + L) + o, col, 1.f);
                        dl->AddLine(bl + o, ImVec2(bl.x + L, bl.y) + o, col, 1.f); dl->AddLine(bl + o, ImVec2(bl.x, bl.y - L) + o, col, 1.f);
                        dl->AddLine(br + o, ImVec2(br.x - L, br.y) + o, col, 1.f); dl->AddLine(br + o, ImVec2(br.x, br.y - L) + o, col, 1.f);
                    };
                    corners(shadow, ImVec2(1.f, 1.f));
                    corners(bxcol, ImVec2(0.f, 0.f));
                }
            }

            // chams benzeri dolgu
            if (g_Options.ESP.FilledBox)
            {
                ImColor fill(g_Options.ESP.FilledBoxColor[0], g_Options.ESP.FilledBoxColor[1],
                             g_Options.ESP.FilledBoxColor[2], g_Options.ESP.FilledBoxColor[3]);
                if (V.isLocked) fill = ImColor(g_Options.ESP.LockedColor[0], g_Options.ESP.LockedColor[1],
                                               g_Options.ESP.LockedColor[2], g_Options.ESP.FilledBoxColor[3]);
                dl->AddRectFilled(ImVec2(V.boxLeft, V.boxTop), ImVec2(V.boxRight, V.boxBottom), fill, 0.f);
            }

            // bas halkasi
            if (F.headCircle)
            {
                float hr = (V.boxBottom - V.boxTop) * 0.075f;
                if (hr < 3.f) hr = 3.f; else if (hr > 16.f) hr = 16.f;
                ImColor c = V.isLocked ? F.lockedColor
                        : (Current.IsFriend ? F.friendColor : F.headCircleColor);
                dl->AddCircle(V.head, hr, c, 32, 1.8f);
            }
        }

        // =====================================================================
        //  İskelet
        // =====================================================================
        static void drawSkeleton(Entity& Current, const EspFrame& F, EspPedView& V)
        {
            if (!F.skeleton || !Current.HasPrevBones) return;
            ImDrawList* dl = F.drawList;

            ImColor lineColor = F.skelColor;
            if (!V.visible && F.visibleCheck)   lineColor = F.invisibleColor;
            else if (Current.IsFriend)         lineColor = F.friendColor;
            if (V.isLocked)                    lineColor = F.lockedColor;

            const Vector3D& head = Current.HeadVEC;
            const Vector3D& neck = Current.NeckVEC;
            const Vector3D& chest = Current.ChestVEC;
            const Vector3D& pelvis = Current.PelvisVEC;

            if (head.x == 0.f && head.y == 0.f && head.z == 0.f) return;
            if (neck.x == 0.f && neck.y == 0.f && neck.z == 0.f) return;
            if (pelvis.x == 0.f && pelvis.y == 0.f && pelvis.z == 0.f) return;

            auto bone = [&](const Vector3D& from, const Vector3D& to) {
                if (from.x == 0.f && from.y == 0.f) return;
                if (to.x == 0.f && to.y == 0.f) return;
                ImVec2 a = C_Five.WorldToScreenC(from), b = C_Five.WorldToScreenC(to);
                if (a.x < 1 || a.y < 1 || b.x < 1 || b.y < 1) return;
                if (a.x > F.screenW - 1 || a.y > F.screenH - 1) return;
                if (b.x > F.screenW - 1 || b.y > F.screenH - 1) return;
                const float dx = a.x - b.x, dy = a.y - b.y;
                if (dx * dx + dy * dy > 250000.0f) return;   // bozuk cizgi
                dl->AddLine(a, b, lineColor, 1.2f);
            };

            bone(head, neck); bone(neck, chest); bone(chest, pelvis);
            // omuzlar kasaya degil BOYNA baglanir
            bone(neck, Current.L_UpperArmVEC); bone(Current.L_UpperArmVEC, Current.L_ForearmVEC); bone(Current.L_ForearmVEC, Current.L_HandVEC);
            bone(neck, Current.R_UpperArmVEC); bone(Current.R_UpperArmVEC, Current.R_ForearmVEC); bone(Current.R_ForearmVEC, Current.R_HandVEC);
            bone(pelvis, Current.L_ThighVEC); bone(Current.L_ThighVEC, Current.L_CalfVEC); bone(Current.L_CalfVEC, Current.LeftFootVEC);
            bone(pelvis, Current.R_ThighVEC); bone(Current.R_ThighVEC, Current.R_CalfVEC); bone(Current.R_CalfVEC, Current.RightFootVEC);
        }

        // =====================================================================
        //  Can + zırh barları (0=Alt, 1=Sol, 2=Sağ)
        // =====================================================================
        // =====================================================================
        //  Can + zırh barları
        //
        //  baropt (0=Sade, 1=İnce, 2=Kalın) ve *Barp (dolgu arka plan açık)
        //  daha once Options.hpp'de TANIMLIYDı ama HICBIR YERDE OKUNMUYORDU
        //  - yani ayar menude olsa bile cizim degismiyordu.
        // =====================================================================
        struct BarStyle
        {
            float thickness;
            float gap;
            float radius;
            bool fillBackground;
            ImColor background;
        };

        static BarStyle getBarStyle(int opt, bool filled, const float* color2)
        {
            BarStyle s{};
            switch (opt)
            {
            case 1:  s.thickness = 2.0f; s.gap = 3.0f; s.radius = 0.f;   break;  // ince
            case 2:  s.thickness = 5.0f; s.gap = 5.0f; s.radius = 2.5f; break;  // kalın
            default: s.thickness = 3.0f; s.gap = 4.0f; s.radius = 1.5f; break;  // varsayılan
            }
            s.fillBackground = filled;
            s.background = ImColor(0.f, 0.f, 0.f, 0.55f);
            if (filled && color2)
                s.background = ImColor(color2[0], color2[1], color2[2], color2[3]);
            return s;
        }

        static void drawBar(const EspFrame& F, EspPedView& V, float frac, int position,
            const ImColor& color, float maxWidth, const BarStyle& S)
        {
            const float TH = S.thickness, GAP = S.gap, R = S.radius;
            ImVec2 pos, size, bgPos, bgSize;

            if (position == 1) {                                  // Sol (dikey)
                const float h = V.height * frac;
                const float x = V.boxLeft - GAP - TH - V.padding[1].x;
                bgPos = ImVec2(x, V.boxTop); bgSize = ImVec2(TH, V.height);
                pos = ImVec2(x, V.boxBottom - h); size = ImVec2(TH, h);
                V.padding[1].x += TH + 2;
            }
            else if (position == 2) {                             // Sağ (dikey)
                const float h = V.height * frac;
                const float x = V.boxRight + GAP + V.padding[3].x;
                bgPos = ImVec2(x, V.boxTop); bgSize = ImVec2(TH, V.height);
                pos = ImVec2(x, V.boxBottom - h); size = ImVec2(TH, h);
                V.padding[3].x += TH + 2;
            }
            else {                                                // Alt (yatay)
                const float w = maxWidth * frac;
                const float y = V.boxBottom + GAP + V.padding[2].y;
                bgPos = ImVec2(V.boxLeft, y); bgSize = ImVec2(maxWidth, TH);
                pos = ImVec2(V.boxLeft, y); size = ImVec2(w, TH);
                V.padding[2].y += TH + 2;
            }

            // Arka plan
            if (S.fillBackground)
                F.drawList->AddRectFilled(bgPos, bgPos + bgSize, S.background, R);
            else
                F.drawList->AddRectFilled(bgPos, bgPos + bgSize, ImColor(0, 0, 0, 140), R);

            // İnce kenar çizgisi — sadece dolgu modunda
            if (S.fillBackground)
                F.drawList->AddRect(bgPos - ImVec2(0.5f, 0.5f), bgPos + bgSize + ImVec2(0.5f, 0.5f),
                                    ImColor(0.f, 0.f, 0.f, 0.75f), R, 0, 1.f);

            // Dolgu
            F.drawList->AddRectFilled(pos, pos + size, color, R);
        }

        static void drawBars(Entity& Current, const EspFrame& F, EspPedView& V)
        {
            if (F.health)
            {
                // Gercek max can: sunucu 200 tabanliysa sabit 100 yanlis olurdu.
                float maxH = (float)Current.MaxHealth;
                if (maxH < 1.f || maxH > 5000.f) maxH = F.maxHealth;
                float hp = Current.Health;
                if (hp < 0.f) hp = 0.f;
                if (hp > maxH) hp = maxH;
                const float frac = (maxH > 0.01f) ? (hp / maxH) : 0.f;

                int pos = g_Options.ESP.HealthBarPosition;
                if (pos < 0 || pos > 2) pos = 2;
                const BarStyle style = getBarStyle(g_Options.ESP.baropt,
                    g_Options.ESP.HealthBarp, g_Options.ESP.HealthBarColor2);
                drawBar(F, V, frac, pos, V.isLocked ? F.lockedColor : F.healthColor, V.newWidth, style);
            }

            if (F.armor)
            {
                float ar = Current.Armor;
                if (ar < 0.f) ar = 0.f;
                if (ar > F.maxArmor) ar = F.maxArmor;
                const float frac = (F.maxArmor > 0.01f) ? (ar / F.maxArmor) : 0.f;

                int pos = g_Options.ESP.ArmorBarPosition;
                if (pos < 0 || pos > 2) pos = 2;
                const BarStyle style = getBarStyle(g_Options.ESP.baropt,
                    g_Options.ESP.ArmorBarp, g_Options.ESP.ArmorBarColor2);
                drawBar(F, V, frac, pos, V.isLocked ? F.lockedColor : F.armorColor, V.newWidth, style);
            }
        }

        // =====================================================================
        //  İsim / silah / mesafe / ID / snapline
        // =====================================================================
        // =====================================================================
        //  Ekran dışı oyuncular için kenar oku
        //
        //  ESP'de kanıtlanmış bir sorun: oyuncu ekranın dışındayken HİÇBİR ŞEY
        //  görünmüyor. Arkandan yaklaşan biri çıkardığında fark edemiyorsun.
        //  Kenar oku, oyuncunun ekranın hangi kenarında ve ne kadar uzakta
        //  olduğunu gösterir.
        //
        //  Önceden tanımlıydı (OffscreenESP, OffscreenESPRange, OffscreenESPPulse)
        //  ama hiçbir yerde okunmuyordu.
        // =====================================================================
        static void drawOffscreenMarker(Entity& Current, const EspFrame& F)
        {
            if (!F.offscreen) return;
            if (F.offscreenRange > 0.f && Current.Distance > F.offscreenRange) return;

            // Kameraya gore konumu: ileri/geri ayrimi icin kamera matrisinden
            // z ekseni kullanilir. WorldToScreen geri dondurmedigi icin
            // ekran sınırları disinda kalan her sey icin yeterli.
            const ImVec2 p = C_Five.WorldToScreenC(Current.Cordinates);

            const bool onScreen = (p.x > 0 && p.y > 0 && p.x < F.screenW && p.y < F.screenH);
            if (onScreen)
            {
                // Ekranin disinda DEGILSE, sadece tamamen arkadaysa ok ciz
                // (onune gormek gereksiz ok birakmamak icin).
                return;
            }

            // Merkeze gore yon
            float dx = p.x - F.screenCenter.x;
            float dy = p.y - F.screenCenter.y;

            // Projeksiyon oncesi kenar gecerse de p (0,0) gibi donmus olabilir.
            // Bu durumda ekrana zorunlu olarak cikar: merkeze gore yon KULLANILMAZ,
            // bunun yerine oyuncununun gercek yonu hesaplanir.
            const Vector3D camPos = C_Five.GetLocalPlayerInfo().WorldPos;
            const Vector3D delta = Current.Cordinates - camPos;
            if (delta.x == 0.f && delta.z == 0.f) return;

            // 2B duzlemdeki yon (dunyadan, kamera kacinca daha dogru)
            dx = delta.x;
            dy = -delta.z;   // GTA'da -Z ileri yon

            const float len = sqrtf(dx * dx + dy * dy);
            if (len < 0.001f) return;
            dx /= len;
            dy /= len;

            // Ekran kenarina kadar en kisa mesafe
            const float pad = 34.0f;   // kenar boslugu
            const float maxX = F.screenCenter.x - pad;
            const float maxY = F.screenCenter.y - pad;
            if (maxX <= 1.f || maxY <= 1.f) return;

            const float scale = (fabsf(dx) > 0.0001f) ? (maxX / fabsf(dx)) : FLT_MAX;
            const float scaleY = (fabsf(dy) > 0.0001f) ? (maxY / fabsf(dy)) : FLT_MAX;
            const float t = (scale < scaleY) ? scale : scaleY;

            const ImVec2 edge(F.screenCenter.x + dx * t, F.screenCenter.y + dy * t);

            // Nabiz efekti (0.55 - 1.0 arasi salinim)
            float alpha = F.offscreenColor.Value.w;
            if (F.offscreenPulse)
            {
                const float wave = (sinf((float)ImGui::GetTime() * 4.0f) * 0.5f) + 0.5f;   // 0..1
                alpha *= 0.55f + wave * 0.45f;
            }

            const ImVec4 cv = F.offscreenColor.Value;
            const ImColor col(cv.x, cv.y, cv.z, alpha);

            // Ok ucu kenara bakiyor, iki kanat geriye
            const float ang = atan2f(dy, dx);
            const float size = 9.0f;
            const float spread = 2.6f;

            const ImVec2 tip(edge.x, edge.y);
            const ImVec2 w1(edge.x - cosf(ang + spread) * size, edge.y - sinf(ang + spread) * size);
            const ImVec2 w2(edge.x - cosf(ang - spread) * size, edge.y - sinf(ang - spread) * size);

            // Golge + dolgu
            F.drawList->AddTriangleFilled(tip + ImVec2(1, 1), w1 + ImVec2(1, 1), w2 + ImVec2(1, 1), ImColor(0.f, 0.f, 0.f, 0.45f));
            F.drawList->AddTriangleFilled(tip, w1, w2, col);

            // Mesafe etiketi okun altinda
            {
                char buf[16];
                snprintf(buf, sizeof(buf), "%dm", (int)Current.Distance);
                ImVec2 sz = F.font->CalcTextSizeA(F.fontSize, FLT_MAX, -1.f, buf, 0, NULL);
                const ImVec2 at(edge.x - sz.x * 0.5f, edge.y + 8.0f);
                F.drawList->AddText(F.font, F.fontSize, at + ImVec2(1, 1), ImColor(0.f, 0.f, 0.f, 0.5f), buf);
                F.drawList->AddText(F.font, F.fontSize, at, col, buf);
            }
        }

        static void drawTexts(Entity& Current, const EspFrame& F, EspPedView& V)
        {
            ImDrawList* dl = F.drawList;

            auto shadowed = [&](ImVec2 at, ImVec2 sz, const ImColor& c, const char* txt) {
                dl->AddText(F.font, F.fontSize, at + ImVec2(1, 1), ImColor(0.f, 0.f, 0.f, 0.5f), txt);
                dl->AddText(F.font, F.fontSize, at, c, txt);
            };
            auto tint = [&](const ImColor& base) -> ImColor {
                if (V.isLocked) return F.lockedColor;
                if (Current.IsFriend) return F.friendColor;
                return base;
            };

            if (!V.drawText) return;

            // ---- İsim ----
            if (F.name)
            {
                // İsim onbellegi entity listesinden SONRA dolarsa calisma aninda
                // cozmek gerekir; liste anindaki kopya, sonra Unknown.
                std::string name = PlayerNames::GetPlayerNameById(Current.StaticInfo.NetId);
                if (name.empty() || name == "Unknown")
                    name = Current.StaticInfo.Name;
                if (name.empty())
                    name = xorstr_("Unknown");

                ImVec2 sz = F.font->CalcTextSizeA(F.fontSize, FLT_MAX, -1.f, name.c_str(), 0, NULL);
                shadowed(textSlot(V, g_Options.ESP.NamePosition, sz), sz, tint(F.nameColor), name.c_str());

                // FRIEND etiketi ayni slottan ustune yiginir
                if (Current.IsFriend && F.showFriends)
                {
                    std::string tag = xorstr_("[FRIEND]");
                    ImVec2 tsz = F.font->CalcTextSizeA(F.fontSize, FLT_MAX, -1.f, tag.c_str(), 0, NULL);
                    shadowed(textSlot(V, g_Options.ESP.NamePosition, tsz), tsz, F.friendColor, tag.c_str());
                }
            }

            // ---- Silah ----
            if (F.weapon)
            {
                CWeaponManager* wm = Current.StaticInfo.Ped ? Current.StaticInfo.Ped->GetWeaponManager() : nullptr;
                CWeaponInfo* wi = wm ? wm->GetWeaponInfo() : nullptr;
                if (wi)
                {
                    std::string wname = wi->GetWeaponName();
                    if (!wname.empty())
                    {
                        ImVec2 sz = F.font->CalcTextSizeA(F.fontSize, FLT_MAX, -1.f, wname.c_str(), 0, NULL);
                        shadowed(textSlot(V, g_Options.ESP.WeaponPosition, sz), sz, tint(F.weaponColor), wname.c_str());
                    }
                }
            }

            // ---- Mesafe ----
            if (F.distanceesp && !Current.StaticInfo.bIsLocalPlayer)
            {
                std::string txt = "[" + std::to_string((int)V.distance) + xorstr_("m") + "]";
                ImVec2 sz = F.font->CalcTextSizeA(F.fontSize, FLT_MAX, -1.f, txt.c_str(), 0, NULL);
                shadowed(textSlot(V, g_Options.ESP.DistancePosition, sz), sz, tint(F.distColor), txt.c_str());
            }

            // ---- Sunucu / network ID ----
            if (g_Options.ESP.ShowID && !Current.StaticInfo.bIsLocalPlayer && Current.StaticInfo.NetId > 0)
            {
                std::string txt = "#" + std::to_string(Current.StaticInfo.NetId);
                ImVec2 sz = F.font->CalcTextSizeA(F.fontSize, FLT_MAX, -1.f, txt.c_str(), 0, NULL);
                ImColor idc(g_Options.ESP.IDColor[0], g_Options.ESP.IDColor[1], g_Options.ESP.IDColor[2], g_Options.ESP.IDColor[3]);
                shadowed(textSlot(V, g_Options.ESP.IDPosition, sz), sz, tint(idc), txt.c_str());
            }

            // ---- Ekranin altindan ped'e cizgi ----
            if (F.line && !Current.StaticInfo.bIsLocalPlayer)
                dl->AddLine(F.bottomCenter, V.pedPos, V.isLocked ? F.lockedColor : F.lineColor);
        }

        // =====================================================================
        //  run() — artik yalnizca siralama ve cagri
        // =====================================================================
        void run()
        {
            if (!g_Options.ESP.enable)
                return;
            if (!C_Five.GetLocalPlayerInfo().Ped)
                return;

            EspFrame F;
            F.drawList = ImGui::GetBackgroundDrawList();
            if (!F.drawList)
                return;

            // Kemik basina matris okumasin diye onbellek bir kez al.
            C_Five.CacheW2S();

            // ESP metni icin o BOGDE bake edilmis font; ImGui scale = 1.0
            // oldugu icin metin keskin cizilir.
            f::pickEspFont(g_Options.ESP.TextSize, F.font, F.fontSize);
            if (!F.font)
            {
                F.font = f::medium14 ? f::medium14 : ImGui::GetFont();
                F.fontSize = 14.f;
            }
            if (F.fontSize < 1.f)
                F.fontSize = 12.f;

            buildFrame(F);

            if (g_Options.Player.godtest)
            {
                const float scale = 1.35f;
                ImVec2 sz = ImGui::CalcTextSize(xorstr_("GODMODE ON"));
                sz.x *= scale; sz.y *= scale;
                const float px = (ImGui::GetIO().DisplaySize.x - sz.x) * 0.5f;
                const float py = 25.0f;
                F.drawList->AddRectFilled(ImVec2(px - 15.0f, py - 8.0f), ImVec2(px + sz.x + 15.0f, py + sz.y + 8.0f),
                                          ImColor(0, 0, 0, 180), 5.0f);
            }

            std::lock_guard<std::mutex> lock(C_Five.GetLockLists());
            std::vector<Entity>& peds = C_Five.GetEntitiyList();

            // ---- Dost tusu: nişan alani en yakin oyuncuyu ekle/cikar ----
            {
                static bool friendKeyWasDown = false;
                const bool down = g_Options.ESP.FriendAddMode && g_Options.ESP.FriendAddKey != 0
                              && (GetAsyncKeyState(g_Options.ESP.FriendAddKey) & 0x8000);

                if (down && !friendKeyWasDown)
                {
                    Entity* best = nullptr;
                    float bestD = FLT_MAX;
                    for (Entity& e : peds)
                    {
                        if (e.StaticInfo.bIsLocalPlayer) continue;
                        ImVec2 h = C_Five.WorldToScreenC(e.HeadVEC);
                        if (h.x <= 0 || h.y <= 0) continue;
                        const float dx = h.x - F.screenCenter.x, dy = h.y - F.screenCenter.y;
                        const float d = dx * dx + dy * dy;         // karsilastirma icin sqrt yok
                        if (d < bestD && d < 40000.f)             // 200^2
                        {
                            bestD = d;
                            best = &e;
                        }
                    }
                    if (best)
                    {
                        if (best->IsFriend)
                        {
                            C_Five.FriendList.erase(best->StaticInfo.Ped);
                            C_Five.NetIdFriendList.erase(best->StaticInfo.NetId);
                            best->IsFriend = false;
                        }
                        else
                        {
                            C_Five.FriendList[best->StaticInfo.Ped] = true;
                            C_Five.NetIdFriendList[best->StaticInfo.NetId] = true;
                            best->IsFriend = true;
                        }
                    }
                }
                friendKeyWasDown = down;
            }

            // ---- Her ped icin ciz ----
            for (Entity& cur : peds)
            {
                if (cur.StaticInfo.bIsLocalPlayer)
                    continue;

                EspPedView V;
                if (!buildPedView(cur, F, V))
                {
                    // buildPedView ekran disinda olanlarda false doner.
                    // Ok gostergesi yine de cizilmeli - oyuncu gorunmese de
                    // hangi yerde oldugu bilinmeli.
                    if (cur.Distance <= F.maxDistance)
                        drawOffscreenMarker(cur, F);
                    continue;
                }

                drawAdvancedBox(cur, F, V);
                drawSimpleBox(cur, F, V);
                drawSkeleton(cur, F, V);
                drawBars(cur, F, V);
                drawTexts(cur, F, V);
            }
        }

        void Render()
        {
            run();
            DrawVehicles();
            DrawActiveFeatures();
            DrawDamageHitmarker();
        }
    }
}