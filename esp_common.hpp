// ===========================================================================
//  Ortak baslik - ESP moduleri arasinda paylasilan include'lar.
//
//  Bu dosya tek bir sey icindir: her ESP cpp'si ayni include listesini
//  tekrarlamak zorunda kalmasin. onceki halinde esp.cpp 1083 satirdi ve
//  icinde 4 farkli sorumluluk vardi:
//
//    esp.cpp         -> yardimcilar + run() + Render()    (600 satirlik run)
//    esp_features.cpp-> DrawActiveFeatures()               (aktif ozellik karti)
//    esp_hitmarker.cpp -> DrawDamageHitmarker()            (hasar isareti)
//
//  Yeni bir ESP parcasi eklerken bu basligi include etmen yeterli.
// ===========================================================================
#pragma once

// ImVec2 aritmetigi (+ / -) icin gerekli. Bu baslik TUM ESP dosyalarini
// (esp.cpp, esp_features.cpp, esp_hitmarker.cpp, esp_vehicle.cpp) besler,
// define imgui.h'den once gelmek zorunda.
#define IMGUI_DEFINE_MATH_OPERATORS
#include <imgui.h>

#include <vector>
#include <string>
#include <mutex>

#include "esp.hpp"
#include <cmath>
#include <algorithm>

#include "../FivemSDK/Fivem.hpp"
#include <Main/FivemSDK/GTADefines.hpp>
#include "../Options.hpp"
#include "silent.hpp"
#include "playernames.hpp"

#include "../../../menu_new/defs/fonts.h"   // clean menu font for ESP name/weapon/distance
#include "../../../menu_new/defs/colors.h"  // c:: accent palette for the active-features card
#include <Utils/Render/Interface.hpp>       // menu-open state (drag only while the menu is open)

// ===========================================================================
//  ESP çizim bağlamı
//
//  run() fonksiyonu 600+ satırdı ve her şey (seçenekler, renkler, ekran
//  ölçüleri, metin yerleşimi) tek bir fonksiyonun içinde saklıydı. Her yeni
//  özellik eklemek o blokları düzenlemeyi gerektiriyordu.
//
//  Şimdi:
//    EspFrame   → kare başına hesaplanan ortak veriler (renkler, ölçüler)
//    EspPedView → tek ped için ekran koordinatları + kutu dikdörtgeni
//    textSlot()  → 6 slotlu metin yerleştirme (isim/silah/mesafe/ID)
//
//  Yeni özellik = yeni fonksiyon + çağrı satırı. Mevcut kod risklenmez.
// ===========================================================================

namespace Cheat { namespace ESP {

	struct EspFrame
	{
		ImDrawList* drawList = nullptr;
		ImFont*     font     = nullptr;
		float       fontSize = 12.f;

		// ekran
		float screenW = 0.f, screenH = 0.f;
		ImVec2 screenCenter{ 0.f, 0.f };
		ImVec2 bottomCenter{ 0.f, 0.f };

		// menzil
		int   maxDistance   = 1000;
		float textMaxDist   = 0.f;   // 0 = kisitlama yok
		const float maxHealth = 100.f;
		const float maxArmor = 100.f;

		// secenekler
		bool box = false, skeleton = false, name = false, weapon = false;
		bool distanceesp = false, health = false, armor = false, line = false;
		bool headCircle = false, showFriends = false, visibleCheck = false;
		bool advancedBox = false;

		// renkler (onceden hesaplanmis)
		ImColor boxColor, skelColor, distColor, lineColor, weaponColor, nameColor;
		ImColor healthColor, armorColor, arrowColor, invisibleColor, friendColor;
		ImColor headCircleColor, lockedColor;

		// kilit durumu (silent aim hedefi)
		int lockedNetId = -1;

		// ekran disi gosterge (kanitta tanimliydi, hic okunmuyordu)
		bool offscreen = false;
		bool offscreenPulse = false;
		float offscreenRange = 300.f;
		ImColor offscreenColor;

		// yerlesim sabitleri
		float arrowRadius = 0.f;
		float headCircleRadius = 0.f;
		float boxWidthMul = 1.2f;
	};

	// Tek ped'in ekran koordinatlari. run() icindeki 20+ lokal degisken
	// bunun uzerine tasindi; boylece her cizim fonksiyonu ayni veriye bakar.
	struct EspPedView
	{
		ImVec2 pedPos{ 0.f, 0.f };
		ImVec2 head{ 0.f, 0.f };

		float height = 0.f;
		float width  = 0.f;
		float newWidth = 0.f;

		float boxLeft = 0.f, boxRight = 0.f, boxTop = 0.f, boxBottom = 0.f;
		float boxCX = 0.f, pedCenterY = 0.f;

		bool     visible = false;
		bool     isFriend = false;
		bool     isLocked = false;
		bool     drawText = false;
		float    distance = 0.f;

		// barlar icin slot birikimi (sol/sag/alt)
		ImVec2   padding[4] = { {0,0},{0,0},{0,0},{0,0} };

		// metin slotlari icin yigin (0=ust,1=sol,2=sag,3=alt-sol,4=alt-sag,5=alt)
		float    slotStack[6] = { 0,0,0,0,0,0 };
	};

	// Metni 6 slottan birine yerlestirir (menu onizlemesiyle birebir ayni).
	// slot: 0=ust, 1=sol-ust, 2=sag-ust, 3=sol-alt, 4=sag-alt, 5=alt
	inline ImVec2 textSlot(EspPedView& v, int slot, ImVec2 size)
	{
		if (slot < 0 || slot > 5) slot = 0;
		ImVec2 p; int ha, va;
		switch (slot)
		{
		case 1: p = ImVec2(v.boxLeft  - 6.f - v.padding[1].x, v.boxTop + 2.f);    ha = -1; va = +1; break;
		case 2: p = ImVec2(v.boxRight + 6.f + v.padding[3].x, v.boxTop + 2.f);    ha = +1; va = +1; break;
		case 3: p = ImVec2(v.boxLeft  - 6.f - v.padding[1].x, v.boxBottom - 2.f); ha = -1; va = -1; break;
		case 4: p = ImVec2(v.boxRight + 6.f + v.padding[3].x, v.boxBottom - 2.f); ha = +1; va = -1; break;
		case 5: p = ImVec2(v.boxCX, v.boxBottom + 4.f + v.padding[2].y);          ha =  0; va = +1; break;
		default: p = ImVec2(v.boxCX, v.boxTop - 4.f);                           ha =  0; va = -1; slot = 0; break;
		}
		const float x = (ha < 0) ? p.x - size.x : (ha > 0 ? p.x : p.x - size.x * 0.5f);
		const float baseY = (va < 0) ? p.y - size.y : (va > 0 ? p.y : p.y - size.y * 0.5f);
		const float y = baseY + ((va < 0) ? -v.slotStack[slot] : v.slotStack[slot]);
		v.slotStack[slot] += size.y + 2.f;
		return ImVec2(x, y);
	}

}}

#define IMGUI_DEFINE_MATH_OPERATORS


extern M_base::Interface interfaceObject;

namespace Cheat
{
	// Kisa, insan-okunur tus etiketi (aktif ozellik karti icin).
	//
	// Buraya tasindi: once run() icinde `static` olarak duruyordu, ama
	// DrawActiveFeatures() de kullanıyordu - yani run()'in icinde durmasi
	// yanlis yerdi. Saf bir yardimci oldugu icin header'da inline duruyor.
	inline std::string VkName(int vk)
	{
		switch (vk)
		{
			case VK_LBUTTON: return "M1"; case VK_RBUTTON: return "M2"; case VK_MBUTTON: return "M3";
			case VK_XBUTTON1: return "M4"; case VK_XBUTTON2: return "M5";
			case VK_LSHIFT: case VK_SHIFT: return "Shift"; case VK_RSHIFT: return "RShift";
			case VK_LCONTROL: case VK_CONTROL: return "Ctrl"; case VK_RCONTROL: return "RCtrl";
			case VK_LMENU: case VK_MENU: return "Alt"; case VK_RMENU: return "RAlt";
			case VK_SPACE: return "Space"; case VK_TAB: return "Tab"; case VK_RETURN: return "Enter";
			case VK_CAPITAL: return "Caps"; case VK_ESCAPE: return "Esc";
			case VK_UP: return "Up"; case VK_DOWN: return "Down"; case VK_LEFT: return "Left"; case VK_RIGHT: return "Right";
		}
		if (vk >= '0' && vk <= '9') return std::string(1, (char)vk);
		if (vk >= 'A' && vk <= 'Z') return std::string(1, (char)vk);
		if (vk >= VK_F1 && vk <= VK_F12) return "F" + std::to_string(vk - VK_F1 + 1);
		if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return "Num" + std::to_string(vk - VK_NUMPAD0);
		return "Key";
	}
}
