#pragma once
#include <imgui.h>

namespace f
{
    inline ImFont* sbold16 = nullptr;
    inline ImFont* medium14 = nullptr;
    inline ImFont* medium12 = nullptr;

    inline ImFont* tab_icons = nullptr; // Font Awesome glyphs for the top-bar tabs

    inline ImFont* icons80 = nullptr;
    inline ImFont* icons60 = nullptr;
    inline ImFont* icons30 = nullptr;
    inline ImFont* icons20 = nullptr;
    inline ImFont* icons13 = nullptr;
    inline ImFont* icons12 = nullptr;
    inline ImFont* icons10 = nullptr;

    // ESP metin fontlari. Her biri tam olarak o boyutta bake edildi, cizerken
    // de ayni deger gecildigi icin ImGui scale = 1.0 -> keskin, bulanik degil.
    // (Eskiden tek font 20px'e bake edilip 0.5 carpanla kucultuluyordu.)
    inline ImFont* esp10 = nullptr;
    inline ImFont* esp11 = nullptr;
    inline ImFont* esp12 = nullptr;
    inline ImFont* esp13 = nullptr;
    inline ImFont* esp14 = nullptr;

    // Istenen piksel boyutuna en yakin bake edilmis ESP fontunu secer.
    // donen ilk deger ImFont*, ikincisi o fontun bake boyutu (cizimde bu
    // deger gecilmeli ki scale 1.0 olsun).
    inline void pickEspFont(float px, ImFont*& outFont, float& outSize)
    {
        struct E { ImFont* f; float s; };
        const E table[] = {
            { esp10, 10.f }, { esp11, 11.f }, { esp12, 12.f },
            { esp13, 13.f }, { esp14, 14.f },
        };
        const float want = (px >= 6.f && px <= 14.f) ? px : 12.f;
        int best = -1;
        float bestD = 1e9f;
        for (int i = 0; i < (int)(sizeof(table) / sizeof(table[0])); i++) {
            if (!table[i].f) continue;
            const float d = table[i].s - want;
            const float ad = d < 0.f ? -d : d;
            if (ad < bestD) { bestD = ad; best = i; }
        }
        if (best < 0) {                        // atlas hazir degilse guvenli geri donus
            outFont = medium14 ? medium14 : ImGui::GetFont();
            outSize = want;
            return;
        }
        outFont = table[best].f;
        outSize = table[best].s;               // bake boyutu -> scale 1.0
    }
}
