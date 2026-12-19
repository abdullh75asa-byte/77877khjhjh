// =====================================================================
//  debug_hud.cpp  —  تشخيص سلسلة قراءة الذاكرة
//
//  كل فحص مستقل: يقرأ الكلوبال، يتحقق أن المؤشر heap، ثم يتحقق أن
//  الـ vtable داخل حدود صورة الموديول. لا يعتمد على أي كاش داخلي،
//  ولذلك يكشف المؤشرات «غير الصفرية» لكن الخاطئة.
// =====================================================================

#include "debug_hud.hpp"

#include <windows.h>
#include <psapi.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <mutex>
#include <algorithm>

#include "imgui.h"
#include "../Cheat/Cheat.hpp"
#include "../Options.hpp"

#pragma comment(lib, "psapi.lib")

// معرّفة في Cheat.cpp (global scope) — نفس أسلوب Fivem.cpp
void CheatLog(const char* msg);

namespace Cheat
{
	namespace Diag
	{
		static bool  g_Show = false;
		static bool  g_KeyWas = false;
		static bool  g_CopyWas = false;
		static DWORD g_LastLog = 0;

		static bool HeapPtr(uint64_t p)
		{
			return p > 0x10000 && p < 0x0000700000000000ULL;
		}

		static bool VtableOk(uint64_t obj, uint64_t base, uint32_t size)
		{
			if (!obj || !base || !size) return false;
			const uint64_t vt = M_base::mem::Read<uint64_t>(obj);
			return vt >= base && vt < base + size;
		}

		static uint32_t ModuleSizeOf(uint64_t base)
		{
			if (!base) return 0;
			const HANDLE h = M_base::mem::GetAttachedHandle();
			if (!h) return 0;

			HMODULE mods[1024]; DWORD need = 0;
			if (!EnumProcessModules(h, mods, sizeof(mods), &need)) return 0;

			const int cnt = (int)(need / sizeof(HMODULE));
			for (int i = 0; i < cnt; ++i)
			{
				MODULEINFO mi{};
				if (!GetModuleInformation(h, mods[i], &mi, sizeof(mi))) continue;
				if ((uint64_t)mi.lpBaseOfDll == base) return (uint32_t)mi.SizeOfImage;
			}
			return 0;
		}

		struct Report
		{
			uint64_t modBase = 0;  uint32_t modSize = 0;
			int  build = 0;        int  gameBuild = 0;
			bool buildFound = false;

			uint64_t worldGlobal = 0, world = 0, localPed = 0;
			uint64_t replayGlobal = 0, replay = 0, pedIface = 0, pedList = 0;
			uint64_t viewGlobal = 0, view = 0, camGlobal = 0, cam = 0;
			uint64_t bullet = 0, blip = 0;

			bool worldOk = false, replayOk = false, viewOk = false, camOk = false;
			int  matrixNonZero = 0, matrixNaN = 0;
			int  pedSlots = 0, pedNonNull = 0, pedVtableOk = 0;
			int  entityCount = 0, vehicleCount = 0;
			bool localInList = false;
			ImVec2 localScreen{ 0.f, 0.f };
			int  score = 0, total = 0;
		};

		static void Collect(Report& r)
		{
			r.modBase = C_Five.GetModuleBase();
			r.build = C_Five.buildNumber;
			r.gameBuild = (int)C_Five.GameBuild;
			r.buildFound = C_Five.IsInitialized();
			r.modSize = ModuleSizeOf(r.modBase);

			r.worldGlobal = C_Five.World;   r.replayGlobal = C_Five.ReplayInterface;
			r.viewGlobal = C_Five.ViewPort; r.camGlobal = C_Five.Camera;
			r.bullet = C_Five.HandleBullet; r.blip = C_Five.BlipList;

			// World: global -> world -> local ped -> vtable
			if (r.worldGlobal) r.world = M_base::mem::Read<uint64_t>(r.worldGlobal);
			if (HeapPtr(r.world)) r.localPed = M_base::mem::Read<uint64_t>(r.world + 0x8);
			r.worldOk = VtableOk(r.localPed, r.modBase, r.modSize);

			// Replay: global -> replay -> ped iface -> ped list -> slot vtable
			if (r.replayGlobal) r.replay = M_base::mem::Read<uint64_t>(r.replayGlobal);
			if (HeapPtr(r.replay)) r.pedIface = M_base::mem::Read<uint64_t>(r.replay + 0x18);
			if (HeapPtr(r.pedIface)) r.pedList = M_base::mem::Read<uint64_t>(r.pedIface + 0x100);
			if (HeapPtr(r.pedList))
			{
				for (int i = 0; i < 16; ++i)
				{
					++r.pedSlots;
					const uint64_t ped = M_base::mem::Read<uint64_t>(r.pedList + (uint64_t)i * 0x10);
					if (!HeapPtr(ped)) continue;
					++r.pedNonNull;
					if (VtableOk(ped, r.modBase, r.modSize)) ++r.pedVtableOk;
				}
			}
			r.replayOk = r.pedVtableOk > 0;

			// ViewPort + مصفوفة الكاميرا @ +0x24C
			if (r.viewGlobal) r.view = M_base::mem::Read<uint64_t>(r.viewGlobal);
			if (HeapPtr(r.view))
			{
				for (int i = 0; i < 16; ++i)
				{
					const float f = M_base::mem::Read<float>(r.view + 0x24C + (uint64_t)i * 4);
					if (f != f) ++r.matrixNaN;
					else if (fabsf(f) > 1e-6f) ++r.matrixNonZero;
				}
			}
			r.viewOk = HeapPtr(r.view) && r.matrixNonZero >= 8 && r.matrixNaN == 0;

			if (r.camGlobal) r.cam = M_base::mem::Read<uint64_t>(r.camGlobal);
			r.camOk = HeapPtr(r.cam);

			{
				std::lock_guard<std::mutex> lk(C_Five.GetLockLists());
				auto& list = C_Five.GetEntitiyList();
				r.entityCount = (int)list.size();
				for (auto& e : list)
					if (e.StaticInfo.bIsLocalPlayer) { r.localInList = true; break; }
			}
			r.vehicleCount = (int)C_Five.GetVehicleList().size();

			auto lp = C_Five.GetLocalPlayerInfo();
			if (lp.Ped) r.localScreen = C_Five.WorldToScreen(lp.WorldPos);

			auto chk = [&](bool ok) { ++r.total; if (ok) ++r.score; };
			chk(r.buildFound); chk(r.worldOk); chk(r.replayOk);
			chk(r.viewOk); chk(r.camOk); chk(r.entityCount > 0); chk(r.localInList);
		}

		static std::string Verdict(const Report& r)
		{
			if (!r.buildFound)      return "BUILD NOT FOUND (FiveM / ini?)";
			if (!r.worldOk)         return "WORLD INVALID -> offsets wrong for this build";
			if (!r.replayOk)        return "REPLAYINTERFACE INVALID -> no ped list";
			if (!r.viewOk)          return "VIEWPORT / MATRIX INVALID -> ESP cannot project";
			if (!r.camOk)           return "CAMERA INVALID -> aimbot has no camera";
			if (r.entityCount == 0) return "ENTITY LIST EMPTY -> nothing to draw";
			if (!r.localInList)     return "LOCAL PLAYER NOT FOUND";
			return "";
		}

		void DumpNow()
		{
			Report r; Collect(r);
			char b[352];

			snprintf(b, sizeof(b), "[DIAG] build=%d gameBuild=%d modBase=%llX size=%u score=%d/%d",
				r.build, r.gameBuild, (unsigned long long)r.modBase, r.modSize, r.score, r.total);
			CheatLog(b);
			snprintf(b, sizeof(b), "[DIAG] World=+0x%X world=%llX local=%llX ok=%d",
				(unsigned)(r.worldGlobal ? r.worldGlobal - r.modBase : 0),
				(unsigned long long)r.world, (unsigned long long)r.localPed, (int)r.worldOk);
			CheatLog(b);
			snprintf(b, sizeof(b), "[DIAG] Replay=+0x%X iface=%llX list=%llX slots=%d nonNull=%d vtOk=%d",
				(unsigned)(r.replayGlobal ? r.replayGlobal - r.modBase : 0),
				(unsigned long long)r.pedIface, (unsigned long long)r.pedList,
				r.pedSlots, r.pedNonNull, r.pedVtableOk);
			CheatLog(b);
			snprintf(b, sizeof(b), "[DIAG] ViewPort=+0x%X view=%llX matNZ=%d matNaN=%d cam=+0x%X camOk=%d",
				(unsigned)(r.viewGlobal ? r.viewGlobal - r.modBase : 0), (unsigned long long)r.view,
				r.matrixNonZero, r.matrixNaN,
				(unsigned)(r.camGlobal ? r.camGlobal - r.modBase : 0), (int)r.camOk);
			CheatLog(b);
			snprintf(b, sizeof(b), "[DIAG] entities=%d vehicles=%d local=%d w2s=%.1f,%.1f",
				r.entityCount, r.vehicleCount, (int)r.localInList, r.localScreen.x, r.localScreen.y);
			CheatLog(b);

			const std::string v = Verdict(r);
			if (!v.empty()) CheatLog(("[DIAG] VERDICT: " + v).c_str());
		}

		static void CopyToClipboard(const Report& r)
		{
			char b[1024];
			snprintf(b, sizeof(b),
				"build=%d gameBuild=%d modBase=%llX size=%u score=%d/%d\r\n"
				"World=+0x%X world=%llX local=%llX ok=%d\r\n"
				"Replay=+0x%X iface=%llX list=%llX slots=%d nonNull=%d vtOk=%d\r\n"
				"ViewPort=+0x%X view=%llX matNZ=%d matNaN=%d camOk=%d\r\n"
				"entities=%d vehicles=%d local=%d w2s=%.1f,%.1f\r\n"
				"VERDICT: %s\r\n",
				r.build, r.gameBuild, (unsigned long long)r.modBase, r.modSize, r.score, r.total,
				(unsigned)(r.worldGlobal ? r.worldGlobal - r.modBase : 0),
				(unsigned long long)r.world, (unsigned long long)r.localPed, (int)r.worldOk,
				(unsigned)(r.replayGlobal ? r.replayGlobal - r.modBase : 0),
				(unsigned long long)r.pedIface, (unsigned long long)r.pedList,
				r.pedSlots, r.pedNonNull, r.pedVtableOk,
				(unsigned)(r.viewGlobal ? r.viewGlobal - r.modBase : 0), (unsigned long long)r.view,
				r.matrixNonZero, r.matrixNaN, (int)r.camOk,
				r.entityCount, r.vehicleCount, (int)r.localInList,
				r.localScreen.x, r.localScreen.y, Verdict(r).c_str());

			if (!OpenClipboard(nullptr)) return;
			EmptyClipboard();
			const size_t n = strlen(b) + 1;
			HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, n);
			if (h) { memcpy(GlobalLock(h), b, n); GlobalUnlock(h); SetClipboardData(CF_TEXT, h); }
			CloseClipboard();
		}

		void Draw()
		{
			const bool k = (GetAsyncKeyState(VK_F9) & 0x8000) != 0;
			if (k && !g_KeyWas) g_Show = !g_Show;
			g_KeyWas = k;

			const bool c = (GetAsyncKeyState(VK_F8) & 0x8000) != 0;
			if (c && !g_CopyWas) { Report tmp; Collect(tmp); CopyToClipboard(tmp); }
			g_CopyWas = c;

			Report r; Collect(r);

			ImDrawList* dl = ImGui::GetBackgroundDrawList();
			const ImVec2 ds = ImGui::GetIO().DisplaySize;

			const std::string verdict = Verdict(r);
			if (!verdict.empty())
			{
				const ImVec2 ts = ImGui::CalcTextSize(verdict.c_str());
				const ImVec2 p((ds.x - ts.x) * 0.5f, 8.f);
				dl->AddRectFilled(ImVec2(p.x - 10, p.y - 4), ImVec2(p.x + ts.x + 10, p.y + ts.y + 4),
					IM_COL32(130, 0, 0, 225), 4.f);
				dl->AddText(p, IM_COL32(255, 220, 220, 255), verdict.c_str());
			}

			if (!g_Show)
			{
				dl->AddText(ImVec2(18.f, 60.f), IM_COL32(150, 150, 165, 200), "DIAG [F9]");
				return;
			}

			const DWORD now = GetTickCount();
			if (now - g_LastLog > 5000) { g_LastLog = now; DumpNow(); }

			struct Line { std::string t; ImU32 c; };
			std::vector<Line> L;

			auto add = [&](const char* label, const std::string& val, bool ok)
				{
					char b[256];
					snprintf(b, sizeof(b), "%-16s %s", label, val.c_str());
					L.push_back({ b, ok ? IM_COL32(130, 255, 150, 255) : IM_COL32(255, 115, 115, 255) });
				};
			auto hex = [](uint64_t base, uint64_t abs)
				{
					if (!abs || !base) return std::string("-");
					char b[32]; snprintf(b, sizeof(b), "+0x%X", (unsigned)(abs - base));
					return std::string(b);
				};
			auto num = [](uint64_t v)
				{
					char b[32]; snprintf(b, sizeof(b), "%llX", (unsigned long long)v);
					return std::string(b);
				};

			add("build", std::to_string(r.build) + " / gameBuild " + std::to_string(r.gameBuild), r.buildFound);
			add("module", num(r.modBase) + " size " + std::to_string(r.modSize), r.modBase != 0);
			add("World", hex(r.modBase, r.worldGlobal) + " -> " + num(r.world) + " ok=" + std::to_string((int)r.worldOk), r.worldOk);
			add("LocalPed", num(r.localPed), r.localPed != 0);
			add("ReplayIfc", hex(r.modBase, r.replayGlobal) + " -> " + num(r.replay), r.replayOk);
			add("PedIface", num(r.pedIface), r.pedIface != 0);
			add("PedList", num(r.pedList), r.pedList != 0);
			add("PedSlots", std::to_string(r.pedNonNull) + "/" + std::to_string(r.pedSlots) + " vtOk=" + std::to_string(r.pedVtableOk), r.pedVtableOk > 0);
			add("ViewPort", hex(r.modBase, r.viewGlobal) + " -> " + num(r.view), r.viewOk);
			add("Matrix", "nz=" + std::to_string(r.matrixNonZero) + " nan=" + std::to_string(r.matrixNaN), r.viewOk);
			add("Camera", hex(r.modBase, r.camGlobal) + " -> " + num(r.cam), r.camOk);
			add("HandleBullet", hex(r.modBase, r.bullet), r.bullet != 0);
			add("BlipList", hex(r.modBase, r.blip), r.blip != 0);
			add("Entities", std::to_string(r.entityCount), r.entityCount > 0);
			add("Vehicles", std::to_string(r.vehicleCount), true);
			add("LocalInList", std::to_string((int)r.localInList), r.localInList);
			add("W2S local", std::to_string((int)r.localScreen.x) + "," + std::to_string((int)r.localScreen.y),
				r.localScreen.x > 0.f && r.localScreen.y > 0.f);

			float w = 0.f;
			for (auto& l : L) w = std::max(w, ImGui::CalcTextSize(l.t.c_str()).x);

			const float lh = ImGui::GetTextLineHeight() + 2.f;
			const ImVec2 o(14.f, 62.f);
			const ImVec2 tl(o.x - 8.f, o.y - 6.f);
			const ImVec2 br(o.x + w + 8.f, o.y + lh * (float)L.size() + 22.f);

			dl->AddRectFilled(tl, br, IM_COL32(12, 12, 16, 225), 5.f);
			dl->AddRect(tl, br, IM_COL32(70, 70, 90, 255), 5.f);

			float y = o.y;
			for (auto& l : L) { dl->AddText(ImVec2(o.x, y), l.c, l.t.c_str()); y += lh; }
			dl->AddText(ImVec2(o.x, y + 4), IM_COL32(160, 160, 175, 255),
				("F9 hide  |  F8 copy  |  score " + std::to_string(r.score) + "/" + std::to_string(r.total)).c_str());
		}
	}
}