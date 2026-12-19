// ===========================================================================
//  ESP - hasar isareti (vurdugunda ekranda beliren hitmarker)
//
//  esp.cpp icinden ayrildi: 88 satirlik, bagimsiz cizim blogu.
//  Ic durum (prevHp / dmgNetId / dmgTime) fonksiyona ozel statikler.
// ===========================================================================
#include "esp_common.hpp"

namespace Cheat
{
    // Floating damage number over the last player we hit + a crosshair hit-marker X.
    // Damage is attributed heuristically: an enemy losing health while we hold fire = our hit.
    void ESP::DrawDamageHitmarker()
    {
        const bool showDmg = g_Options.ESP.ShowDamage;
        const bool hitMark = g_Options.ESP.HitMarker;
        if (!showDmg && !hitMark) return;

        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        if (!dl) return;

        double now = ImGui::GetTime();
        static std::unordered_map<int, float> prevHp;
        static int    dmgNetId = -1;
        static float  dmgAmount = 0.f;
        static double dmgTime = -10.0;
        static double hitTime = -10.0;

        ImVec2 headForNet(0.f, 0.f); bool haveHead = false;
        {
            std::lock_guard<std::mutex> lock(C_Five.GetLockLists());
            for (auto& e : C_Five.GetEntitiyList())
            {
                if (e.StaticInfo.bIsLocalPlayer) continue;
                int nid = e.StaticInfo.NetId;
                float h = e.Health;
                auto it = prevHp.find(nid);
                if (it != prevHp.end())
                {
                    float delta = it->second - h;              // positive = took damage (same 0-100 HP the health bar uses)
                    if (delta >= 1.f && h >= 0.f)
                    {
                        if (dmgNetId == nid && now - dmgTime < 1.0) dmgAmount += delta;  // accumulate a burst
                        else { dmgNetId = nid; dmgAmount = delta; }
                        dmgTime = now;
                        hitTime = now;
                    }
                    it->second = h;
                }
                else prevHp[nid] = h;

                if (nid == dmgNetId) { headForNet = e.HeadPos; haveHead = (headForNet.x > 0.f && headForNet.y > 0.f); }
            }
        }

        // ---- single damage popup above the target's head ----
        if (showDmg && dmgNetId >= 0)
        {
            double age = now - dmgTime;
            const double LIFE = 1.4;
            if (age < LIFE && haveHead)
            {
                float A = (float)(1.0 - age / LIFE);
                float rise = (float)age * 22.f;
                ImFont* fnt = f::sbold16 ? f::sbold16 : ImGui::GetFont();   // semibold = slightly bold
                std::string buf = "-" + std::to_string((int)(dmgAmount + 0.5f));
                int szMul = g_Options.ESP.ShowDamageSize; if (szMul < 1) szMul = 1; else if (szMul > 10) szMul = 10;
                const float fs = 22.f * (float)szMul;   // 1 = current size ... 10 = 10x
                ImVec2 ts = fnt->CalcTextSizeA(fs, FLT_MAX, -1.f, buf.c_str(), 0, NULL); (void)ts;
                // next to the head (to the right), floating up as it fades
                ImVec2 tp(headForNet.x + 14.f, headForNet.y - fs * 0.5f - rise);
                dl->AddText(fnt, fs, ImVec2(tp.x + 1.f, tp.y + 1.f), ImColor(0.f, 0.f, 0.f, 0.6f * A), buf.c_str());
                dl->AddText(fnt, fs, tp, ImColor(1.f, 0.28f, 0.28f, A), buf.c_str());
            }
        }

        // ---- crosshair hit-marker X ----
        if (hitMark)
        {
            double age = now - hitTime;
            const double LIFE = 0.35;
            if (age < LIFE)
            {
                float A = (float)(1.0 - age / LIFE);
                ImVec2 cc(ImGui::GetIO().DisplaySize.x * 0.5f, ImGui::GetIO().DisplaySize.y * 0.5f);
                const float gap = 5.f, len = 8.f, th = 2.f;
                ImColor xc(1.f, 1.f, 1.f, A), xs(0.f, 0.f, 0.f, 0.5f * A);
                const ImVec2 dirs[4] = { ImVec2(-1, -1), ImVec2(1, -1), ImVec2(-1, 1), ImVec2(1, 1) };
                for (auto& d : dirs)
                {
                    ImVec2 a0(cc.x + d.x * gap, cc.y + d.y * gap);
                    ImVec2 a1(cc.x + d.x * (gap + len), cc.y + d.y * (gap + len));
                    dl->AddLine(ImVec2(a0.x + 1.f, a0.y + 1.f), ImVec2(a1.x + 1.f, a1.y + 1.f), xs, th);
                    dl->AddLine(a0, a1, xc, th);
                }
            }
        }

        if (prevHp.size() > 512) prevHp.clear();   // keep the tracking map bounded
    }
}
