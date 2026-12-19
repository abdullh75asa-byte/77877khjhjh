#include <windows.h>
#include <tlhelp32.h>
#include <cctype>
#include "Fivem.hpp"
#include <fstream>
#include <filesystem>
#include <unordered_map>
#include <sstream>
#include <psapi.h>
#include <regex>
#include <thread>
#include <functional>
// DirectX included via FrameWork
#include "../../Utils/Math/Vectors/Vector3D.hpp"
#include "simplemath.h"
#include "GTADefines.hpp"
#include "../Features/esp.hpp"
#include <cmath>
#include <cstring>
#include <iostream>
#include "../Options.hpp"
#include <unordered_set>
#include <algorithm>
#include <wininet.h>
#include <Main/Features/playernames.hpp>

#ifdef INJECTED_MODE
#include "../../Injector/InjectedMode.hpp"
#endif

#pragma comment(lib, "wininet.lib")

struct PedBarFix {
	int id;
	float health;   // last-known-good (>0) health
	float armor;    // last-known-good armor
	int hZero = 0;  // consecutive zero-health reads (transient-bad-read filter)
	int aZero = 0;  // consecutive zero-armor reads
	float maxHp = 100.f;  // gercek max can (bazi sunucularda 200)
};

std::vector<PedBarFix> pedBarFix;

// cheat_debug.log writer (defined in Cheat.cpp, global scope)
void CheatLog(const char* msg);

// ===================================================================
//  ReplayInterface dogrulama / yedek cozumleme
// ===================================================================
namespace
{
	// Windows x64 kullanici modu heap isaretcileri modul imajindan
	// (0x7FFxxxxxxxxx) belirgin sekilde asagidadir.
	inline bool IsHeapPointer(uint64_t p)
	{
		return p > 0x10000 && p < 0x0000700000000000ULL;
	}

	bool IsValidReplayGlobal(uint64_t globalAddr, uint64_t modBase, uint32_t modSize)
	{
		if (!globalAddr || !modBase || !modSize) return false;

		const uint64_t replay = M_base::mem::Read<uint64_t>(globalAddr);
		if (!IsHeapPointer(replay)) return false;

		const uint64_t pedInterface = M_base::mem::Read<uint64_t>(replay + 0x18);
		if (!IsHeapPointer(pedInterface)) return false;

		const uint64_t pedList = M_base::mem::Read<uint64_t>(pedInterface + 0x100);
		if (!IsHeapPointer(pedList)) return false;

		// Ilk slot her zaman dolu olmayabilir: ilk 16 ped slotunu kontrol et.
		for (int i = 0; i < 16; ++i)
		{
			const uint64_t ped = M_base::mem::Read<uint64_t>(pedList + (uint64_t)i * 0x10);
			if (!IsHeapPointer(ped)) continue;

			const uint64_t vtable = M_base::mem::Read<uint64_t>(ped);
			if (vtable >= modBase && vtable < modBase + modSize)
				return true;
		}
		return false;
	}

	uint64_t FindReplayGlobalNear(uint64_t modBase, uint32_t modSize,
		uint64_t center, uint64_t radius)
	{
		if (!modBase || !modSize || !center) return 0;

		uint64_t lo = (center > radius) ? (center - radius) : modBase;
		uint64_t hi = center + radius;
		if (lo < modBase) lo = modBase;
		if (hi > modBase + modSize) hi = modBase + modSize;
		lo &= ~7ULL;
		hi &= ~7ULL;
		if (hi <= lo) return 0;

		const HANDLE h = M_base::mem::GetAttachedHandle();
		if (!h) return 0;

		const size_t CHUNK = 0x100000;              // 1 MB toplu okuma
		std::vector<uint8_t> buf(CHUNK + 8);

		for (uint64_t addr = lo; addr < hi; addr += CHUNK)
		{
			const size_t want = (size_t)std::min<uint64_t>(CHUNK + 8, hi - addr);
			SIZE_T got = 0;
			if (!ReadProcessMemory(h, (LPCVOID)addr, buf.data(), want, &got) || got < 8)
				continue;

			const size_t count = got / 8;
			for (size_t i = 0; i < count; ++i)
			{
				uint64_t value = 0;
				std::memcpy(&value, buf.data() + i * 8, sizeof(value));
				if (!IsHeapPointer(value)) continue;

				const uint64_t globalAddr = addr + i * 8;
				if (IsValidReplayGlobal(globalAddr, modBase, modSize))
					return globalAddr;
			}
		}
		return 0;
	}

	// 0x24C'deki view matrix'in gercekten matris gibi gorunup gormedigi.
	bool LooksLikeViewMatrix(uint64_t viewPortGlobal)
	{
		const uint64_t pvp = M_base::mem::Read<uint64_t>(viewPortGlobal);
		if (!IsHeapPointer(pvp)) return false;

		float mtx[12] = {};
		if (!M_base::mem::ReadProcessMemoryImpl(pvp + 0x24C, mtx, sizeof(mtx)))
			return false;

		int nonZero = 0;
		for (int i = 0; i < 12; i++)
		{
			if (mtx[i] != mtx[i]) return false;          // NaN
			if (fabsf(mtx[i]) > 500.f) return false;     // matris degil
			if (fabsf(mtx[i]) > 0.0001f) nonZero++;
		}
		return nonZero >= 6;
	}

	// Verilen adreste beklenen baytlar var mi?
	bool BytesEqual(uintptr_t addr, const uint8_t* want, size_t n)
	{
		if (n > 16) return false;
		uint8_t got[16] = {};
		if (!M_base::mem::ReadProcessMemoryImpl(addr, got, n)) return false;
		return memcmp(got, want, n) == 0;
	}
}

namespace Cheat
{
	uint64_t EntityType;
	uint64_t Armor;
	uint64_t BoneManager;
	uint64_t PlayerInfo;
	uint64_t PlayerNetID;
	uint64_t Id;
	uint64_t Health;
	uint64_t WeaponManager;
	uint64_t FragInsNmGTA;
	uint64_t ConfigFlags;
	uint64_t MaxHealth;
	uint64_t LastVehicle;
	uint64_t Driver;
	uint64_t DoorLock;
	uint64_t Handling;
	uint64_t EngineHealth;
	uint64_t VehFix2;
	uint64_t VehFix3;
	uint64_t VehFix4;
	uint64_t VehDynComp;
	uint64_t DynCompCollider;
	uint64_t ColliderVelocity;
	uint64_t VehTransformFwd;
	uint64_t VehicleState;
	uint64_t Stamina;
	uint64_t VisibleFlag;
	uint64_t PlayerSpeed;
	uint64_t SyncTree;
	uint64_t Freecam_offset;
	uint64_t gravity;
	uint64_t invisible;


	int initializetime = 0;

	int ModuleBase = 0;

	// ===================================================================
	//  BUILD TABLOSU - en yeniden en eskiye
	//
	//  Alan sirasi: build, ver, world, replay, viewport, camera, blip,
	//  handle, aimingAt, aimingByte, entityType, playerInfo, netId,
	//  health, maxHealth, armor, weaponManager, boneList, vehicle,
	//  visibleFlag, fragIns, configFlags, driver, doorLock, handling,
	//  engineHealth, vehicleState, stamina, playerSpeed, gravity,
	//  syncTree, invisible, freecam
	//
	//  replay = 0 olan satirlarda ReplayInterface yapisal tarama ile
	//  bulunur (asagida). ProbeBuild her satiri canli bellekte
	//  dogrular; tutmayan satir elenir.
	// ===================================================================
	static const BuildEntry kBuilds[] =
	{
		{ 3889, GAME_VERSION_GTA_b3889, 0x261EB28, 0x1FD8568, 0x2081740, 0x20828C0, 0x2082D20, 0x103E8A0, 0x201EA30, 0x2D3839C,
		  0x1098, 0x10A8, 0xE8, 0x280, 0x284, 0x150C, 0x10B8, 0x410, 0xD10, 0x145C, 0x1430, 0x1444, 0xC90, 0x13C0, 0x960,
		  0x840, 0x972, 0xCF4, 0xD50, 0xC9C, 0x1198558, 0x6AE372, 0x0 },

		{ 3751, GAME_VERSION_GTA_b3751, 0x2603908, 0x0, 0x206C060, 0x206D1C0, 0x206D600, 0x102B560, 0x200FA10, 0x2D3839C,
		  0x1098, 0x10A8, 0xE8, 0x280, 0x284, 0x150C, 0x10B8, 0x410, 0xD10, 0x145C, 0x1430, 0x1444, 0xC90, 0x13C0, 0x960,
		  0x910, 0x972, 0xCF4, 0xD50, 0xC9C, 0x118786C, 0x6AE372, 0x0 },

		{ 3570, GAME_VERSION_GTA_b3570, 0x25EC580, 0x1FB0418, 0x2058BA0, 0x2059778, 0x2061870, 0x102D550, 0x200FA10, 0x2D3839C,
		  0x1098, 0x10A8, 0xE8, 0x280, 0x284, 0x150C, 0x10B8, 0x410, 0xD10, 0x145C, 0x1430, 0x1444, 0xC90, 0x13C0, 0x960,
		  0x910, 0x972, 0xCF4, 0xD50, 0xC9C, 0x118786C, 0x6AE372, 0x27D653 },

		{ 3407, GAME_VERSION_GAME_b3407, 0x25D7108, 0x1F9A9D8, 0x20431C0, 0x2043DF8, 0x20440C8, 0x102FF8C, 0x200FA10, 0x2D3839C,
		  0x1098, 0x10A8, 0xE8, 0x280, 0x284, 0x150C, 0x10B8, 0x410, 0xD10, 0x145C, 0x1430, 0x1444, 0xC90, 0x13C0, 0x960,
		  0x910, 0x972, 0xCF4, 0xD50, 0xC9C, 0x1198558, 0x6AC2DA, 0x27BD43 },

		{ 3323, GAME_VERSION_GAME_b3323, 0x25C15B0, 0x1F85458, 0x202DC50, 0x202E878, 0x20333E0, 0x1026CB0, 0x200FA10, 0x2D3839C,
		  0x1098, 0x10A8, 0xE8, 0x280, 0x284, 0x150C, 0x10B8, 0x410, 0xD10, 0x145C, 0x1430, 0x1444, 0xC90, 0x13C0, 0x960,
		  0x910, 0x972, 0xCF4, 0xD40, 0x0, 0x1198558, 0x6A51DA, 0x0 },

		{ 3258, GAME_VERSION_GTA_b3258, 0x25B14B0, 0x1FBD4F0, 0x201DBA0, 0x201E7D0, 0x2023400, 0x101A660, 0x0, 0x2D3839C,
		  0x1098, 0x10A8, 0xE8, 0x280, 0x284, 0x150C, 0x10B8, 0x410, 0xD10, 0x145C, 0x1430, 0x1444, 0xC90, 0x13C0, 0x960,
		  0x840, 0x972, 0xCF4, 0xD50, 0xC8C, 0x1198558, 0x6A46EE, 0x2552741 },

		{ 3095, GAME_VERSION_GTA_b3095, 0x2593320, 0x1F58B58, 0x20019E0, 0x20025B8, 0x2002888, 0x100F5A4, 0x200FA10, 0x2D3839C,
		  0x1098, 0x10A8, 0xE8, 0x280, 0x284, 0x150C, 0x10B8, 0x410, 0xD10, 0x145C, 0x1430, 0x1444, 0xC98, 0x1370, 0x960,
		  0x840, 0x972, 0xCF4, 0xD40, 0x0, 0x118786C, 0x6A46EE, 0x0 },

		{ 2944, GAME_VERSION_GTA_b2944, 0x257BEA0, 0x1F42068, 0x1FEAAC0, 0x1FEB968, 0x1FF3130, 0x1003F80, 0x1FF8AF0, 0x2CE2A94,
		  0x1098, 0x10A8, 0xE8, 0x280, 0x284, 0x150C, 0x10B8, 0x410, 0xD10, 0x145C, 0x1430, 0x1444, 0xC48, 0x1370, 0x918,
		  0x840, 0x92A, 0xCF4, 0xD40, 0x0, 0x118786C, 0x6A46EE, 0x0 },

		{ 2802, GAME_VERSION_GTA_b2802, 0x254D448, 0x1F5B820, 0x1FBC100, 0x1FBCCD8, 0x1FBCFA8, 0xFF716C, 0x1FCA160, 0x2CA3594,
		  0x1098, 0x10A8, 0x88, 0x280, 0x284, 0x1530, 0x10B8, 0x410, 0xD10, 0x145C, 0x1430, 0x1444, 0xC48, 0x1370, 0x938,
		  0x910, 0x94A, 0xCF4, 0xCF0, 0x0, 0x1120D30, 0x6A46EE, 0x0 },

		{ 2699, GAME_VERSION_GTA_b2699, 0x26684D8, 0x20304C8, 0x20D8C90, 0x20D9868, 0x20E1420, 0xFF9D90, 0x20E6CC0, 0x2DA1950,
		  0x10B8, 0x10C8, 0x88, 0x280, 0x2A0, 0x1530, 0x10D8, 0x430, 0xD30, 0x147C, 0x1450, 0x1464, 0xC68, 0x1390, 0x938,
		  0x910, 0x94A, 0xCF4, 0xCF0, 0x0, 0x1120D30, 0x6A46EE, 0x0 },

		{ 2612, GAME_VERSION_GTA_b2612, 0x2567DB0, 0x1F77EF0, 0x1FD8570, 0x1FD9418, 0x1FDDD20, 0xFF340C, 0x1FE6960, 0x2C33DB0,
		  0x10B8, 0x10C8, 0x88, 0x280, 0x2A0, 0x1530, 0x10D8, 0x430, 0xD30, 0x147C, 0x1450, 0x1464, 0xC68, 0x1390, 0x938,
		  0x910, 0x94A, 0xCF4, 0xCF0, 0x0, 0x1120D30, 0x0, 0x0 },

		{ 2545, GAME_VERSION_GTA_b2545, 0x25667E8, 0x1F2E7A8, 0x1FD6F70, 0x1FD7E18, 0x1FDCB20, 0xFF1B40, 0x1FE5360, 0x2C32630,
		  0x10B8, 0x10A8, 0x88, 0x280, 0x2A0, 0x1530, 0x10D8, 0x430, 0xD30, 0x147C, 0x1450, 0x1464, 0xC68, 0x1390, 0x938,
		  0x910, 0x94A, 0xCF4, 0xCF0, 0x0, 0x118786C, 0x0, 0x0 },

		{ 2372, GAME_VERSION_GTA_b2372, 0x252DCD8, 0x1F05208, 0x1F9E9F0, 0x1F9F898, 0x1F9FFA0, 0xFE7EF8, 0x1FACDE0, 0x2BF7CF0,
		  0x10B8, 0x10C8, 0x88, 0x280, 0x2A0, 0x14E0, 0x10D8, 0x430, 0xD30, 0x142C, 0x1400, 0x1414, 0xC68, 0x1390, 0x938,
		  0x910, 0x94A, 0xCD4, 0xCF0, 0x0, 0x1120D30, 0x0, 0x0 },

		{ 2189, GAME_VERSION_GTA_b2189, 0x24E6D90, 0x1EE18A8, 0x1F888C0, 0x1F89768, 0x1F6EF80, 0xFE2154, 0x1F7CBD0, 0x2BC0FCC,
		  0x10B8, 0x10C8, 0x78, 0x280, 0x2A0, 0x14E0, 0x10D8, 0x430, 0xD30, 0x142C, 0x1400, 0x1414, 0xC68, 0x1390, 0x938,
		  0x910, 0x94A, 0xCD4, 0xCF0, 0x0, 0x1120D30, 0x0, 0x0 },

		{ 2060, GAME_VERSION_GTA_b2060, 0x24C8858, 0x1EC3828, 0x1F6A7E0, 0x1F6B940, 0x1F4F940, 0xFCE6EC, 0x1F5EB20, 0x2B958CC,
		  0x10B8, 0x10A8, 0x78, 0x280, 0x2A0, 0x14E0, 0x10D8, 0x430, 0xD28, 0x142C, 0x1400, 0x1414, 0xC68, 0x1390, 0x938,
		  0x910, 0x94A, 0xCD4, 0xCF0, 0x0, 0x118786C, 0x0, 0x0 },
	};

	// ===================================================================
	//  PedInList - bir ped isaretcisinin gercekten ped listesinde olup
	//  olmadigini dogrular. World adayi bu kontrolu gecemezse
	//  (rastgele bir heap bloguna isaret ediyorsa) reddedilir.
	// ===================================================================
	bool CFiveFramework::PedInList(CPedInterface* pi, uint64_t ped)
	{
		if (!pi || !IsHeapPointer(ped)) return false;

		CPedList* list = pi->PedList();
		if (!list) return false;

		for (int i = 0; i < 256; i++)
		{
			if ((uint64_t)list->Ped(i) == ped)
				return true;
		}
		return false;
	}

	// ===================================================================
	//  ProbeBuild
	//
	//  Bir build setini uygular ve CANLI bellekte dogrular. Dogrulama
	//  noktalari:
	//    World        -> heap + LocalPlayer heap + LocalPlayer LISTEDE
	//    ReplayIfc    -> yapi zinciri (vtable modul icinde)
	//    ViewPort     -> 0x24C'deki matris matris gibi
	//  Camera / BlipList / HandleBullet yumusak dogrulanir (yanlissa
	//  build elenmez, sadece loglanir) - boylece tek bir bayat yan
	//  alan yuzunden calisan bir build kaybedilmez.
	//
	//  LocalPlayer'in ped listesinde olmasi en guclu sinyal: yanlis
	//  build'in World+8 degeri gercek bir ped'e denk gelmez.
	// ===================================================================
	bool CFiveFramework::ProbeBuild(const BuildEntry& e)
	{
		if (!ModuleBase || !e.world || !e.viewport) return false;

		pViewPort = 0;
		m_w2sReady = false;

		// ---- uygula ----
		World = ModuleBase + e.world;
		ReplayInterface = e.replay ? ModuleBase + e.replay : 0;
		ViewPort = ModuleBase + e.viewport;
		Camera = e.camera ? ModuleBase + e.camera : 0;
		BlipList = e.blip ? ModuleBase + e.blip : 0;
		PlayerAimingAt = e.aimingAt ? ModuleBase + e.aimingAt : 0;
		bIsPlayerAiming = e.aimingByte ? ModuleBase + e.aimingByte : 0;

		EntityType = e.entityType; PlayerInfo = e.playerInfo; PlayerNetID = e.netId; Id = e.netId;
		Health = e.health; MaxHealth = e.maxHealth; Armor = e.armor; WeaponManager = e.weaponManager;
		BoneManager = e.boneList; LastVehicle = e.vehicle; VisibleFlag = e.visibleFlag;
		FragInsNmGTA = e.fragIns; ConfigFlags = e.configFlags; Driver = e.driver; DoorLock = e.doorLock;
		Handling = e.handling; EngineHealth = e.engineHealth; VehicleState = e.vehicleState;
		Stamina = e.stamina; PlayerSpeed = e.playerSpeed; gravity = e.gravity;
		SyncTree = e.syncTree; invisible = e.invisible; Freecam_offset = e.freecam;

		// HandleBullet: hook'un oturmasi gereken komut F3 41 0F 10 19.
		// Bazi tablolar bu adresin 3 bayt oncesini tutuyor; ikisini de dene.
		{
			static const uint8_t kBullet[5] = { 0xF3,0x41,0x0F,0x10,0x19 };
			uintptr_t hb = e.handle ? ModuleBase + e.handle : 0;
			if (hb && !BytesEqual(hb, kBullet, 5) && BytesEqual(hb - 3, kBullet, 5))
				hb -= 3;
			HandleBullet = hb;
		}

		// ---- dogrula ----
		const uint64_t w = M_base::mem::Read<uint64_t>(World);
		if (!IsHeapPointer(w)) return false;

		const uint64_t lp = M_base::mem::Read<uint64_t>(w + 0x8);
		if (!IsHeapPointer(lp)) return false;

		// ReplayInterface: tabloda yoksa yapisal olarak ara
		if (!ReplayInterface || !IsValidReplayGlobal(ReplayInterface, ModuleBase, (uint32_t)M_base::mem::GetRealModuleSize(ModuleBase)))
		{
			const uint32_t ms = (uint32_t)M_base::mem::GetRealModuleSize(ModuleBase);
			uint64_t hit = 0;
			if (ms)
			{
				if (ViewPort > 0xA8788) hit = FindReplayGlobalNear(ModuleBase, ms, ViewPort - 0xA8788, 0x20000);
				if (!hit && ViewPort > 0x606B0) hit = FindReplayGlobalNear(ModuleBase, ms, ViewPort - 0x606B0, 0x20000);
			}
			if (!hit) return false;
			ReplayInterface = hit;
		}

		CReplayInterface* pri = (CReplayInterface*)M_base::mem::Read<uint64_t>(ReplayInterface);
		if (!pri) return false;
		CPedInterface* pi = pri->PedInterface();
		if (!pi) return false;

		// EN GUCLU SINYAL: yerel ped gercekten listede mi?
		if (!PedInList(pi, lp)) return false;

		if (!LooksLikeViewMatrix(ViewPort)) return false;

		// yumusak kontroller
		if (Camera)
		{
			const uint64_t c = M_base::mem::Read<uint64_t>(Camera);
			if (!IsHeapPointer(c) ||
				(!IsHeapPointer(M_base::mem::Read<uint64_t>(c + 0x2C0)) &&
					!IsHeapPointer(M_base::mem::Read<uint64_t>(c + 0x3C0))))
			{
				char m[128];
				snprintf(m, sizeof(m), "build %d: Camera +0x%X dogrulanamadi (aimbot kafa kemigine duser)",
					e.build, (unsigned)e.camera);
				CheatLog(m);
			}
		}
		if (BlipList && !IsHeapPointer(M_base::mem::Read<uint64_t>(BlipList)))
			BlipList = 0;

		if (HandleBullet)
		{
			static const uint8_t kBullet[5] = { 0xF3,0x41,0x0F,0x10,0x19 };
			if (!BytesEqual(HandleBullet, kBullet, 5))
			{
				char m[128];
				snprintf(m, sizeof(m), "build %d: HandleBullet +0x%X dogrulanamadi (silent hook riskli)",
					e.build, (unsigned)e.handle);
				CheatLog(m);
			}
		}

		GameBuild = e.ver;
		buildNumber = e.build;

		char ok[192];
		snprintf(ok, sizeof(ok),
			"BUILD %d DOGRULANDI (World=+0x%X LocalPed=%llX ReplayIfc=+0x%X ViewPort=+0x%X)",
			e.build, (unsigned)e.world, (unsigned long long)lp,
			(unsigned)(ReplayInterface - ModuleBase), (unsigned)e.viewport);
		CheatLog(ok);

		return true;
	}

	// ===================================================================
	//  ResolveLocalPlayerPed
	//
	//  World global'i bayat olabilir: pWorld cop, LocalPlayer() 0 doner,
	//  bu yuzden local=0 ve butun ozellikler olur. Burada iki yol var:
	//    1) World yolu - ama ped'in listede oldugu DOGRULANIRSA kabul
	//    2) Kamera konumuna en yakin ped (kamera oyuncunun uzerinde olur)
	//  Ikinci yol World'e hic bagimli degil.
	// ===================================================================
	uintptr_t CFiveFramework::ResolveLocalPlayerPed()
	{
		// 1) World yolu (dogrulanmis)
		if (pWorld)
		{
			CPed* lp = pWorld->LocalPlayer();
			if (lp && (!pPedInterface || PedInList(pPedInterface, (uint64_t)lp)))
				return (uintptr_t)lp;
		}

		// 2) Kamera konumuna en yakin ped
		if (pPedInterface && pCamGameplayDirector)
		{
			CCamFollowPedCamera* cam = pCamGameplayDirector->GetFollowPedCamera();
			if (cam)
			{
				const Vector3D cpos = cam->GetCameraPosition();
				if (cpos.x != 0.f || cpos.y != 0.f || cpos.z != 0.f)
				{
					CPedList* list = pPedInterface->PedList();
					if (list)
					{
						uintptr_t best = 0;
						float bestD = 6.0f;   // kamera oyuncunun uzerinde: ~0.2-4 m
						for (int i = 0; i < 256; i++)
						{
							CPed* p = list->Ped(i);
							if (!p) continue;
							const Vector3D pp = p->GetCoordinate();
							const float d = pp.DistTo(cpos);
							if (d > 0.01f && d < bestD) { bestD = d; best = (uintptr_t)p; }
						}
						if (best) return best;
					}
				}
			}
		}

		return 0;
	}

	void CFiveFramework::Initialize()
	{
		if (Build_Found)
			return;

		HKEY hKey;
		WCHAR Buffer[MAX_PATH];
		DWORD BufferSize = sizeof(Buffer);
		if (SafeCall(RegOpenKeyEx)(HKEY_CURRENT_USER, xorstr_(L"SOFTWARE\\CitizenFX\\FiveM"), 0, KEY_READ, &hKey) == ERROR_SUCCESS)
		{

			if (RegQueryValueEx(hKey, xorstr_(L"Last Run Location"), NULL, NULL, (LPBYTE)Buffer, &BufferSize) == ERROR_SUCCESS)
			{
				std::string BasePath = M_base::Misc::Wstring2String(std::wstring(Buffer));
				if (!BasePath.empty())
				{
					FivemFolder = BasePath;
					iniPath = BasePath + xorstr_("CitizenFX.ini");

				}
			}
			SafeCall(RegCloseKey)(hKey);
		}
		std::wifstream iniFile(iniPath);
		if (!iniFile.is_open())
		{
			return;
		}

		std::wstring line;
		std::wstring savedBuildNumber;
		while (std::getline(iniFile, line))
		{
			if (line.find(xorstr_(L"SavedBuildNumber")) != std::wstring::npos)
			{
				size_t pos = line.find(L"=");
				if (pos != std::wstring::npos)
				{
					savedBuildNumber = line.substr(pos + 1);
					break;
				}
			}
		}
		iniFile.close();

		if (savedBuildNumber.empty())
		{
			return;
		}

		std::string CitizenfxPath = std::string(getenv(xorstr_("LOCALAPPDATA"))) + xorstr_("\\FiveM\\FiveM.app\\CitizenFX.ini");

		int replaceExecutableValue = 0;

		std::ifstream CitizenfxFile(CitizenfxPath);
		if (CitizenfxFile.is_open()) {
			std::string line;
			while (std::getline(CitizenfxFile, line)) {
				if (line.find(xorstr_("ReplaceExecutable=")) != std::string::npos) {
					replaceExecutableValue = std::stoi(line.substr(line.find('=') + 1));
					break;
				}
			}
			CitizenfxFile.close();
		}

		int ppid = GetGTAPID();
		auto name = GetProcessName(ppid);
		std::string nameLower = name;
		std::transform(nameLower.begin(), nameLower.end(), nameLower.begin(), ::tolower);

		// 1) process/modul adi -> hizli ipucu (tek basina yeterli degil)
		int buildHint = GetBuildFromModuleName(ppid);

		// 2) bellek taramasi (eski yontem, yedek)
		if (!buildHint)
			buildHint = GetBuild(ppid);

		// 3) CitizenFX.ini (son care, sadece ipucu)
		if (!buildHint && !savedBuildNumber.empty())
		{
			try { buildHint = std::stoi(savedBuildNumber); }
			catch (...) { buildHint = 0; }
		}

		if (buildHint < 1000 || buildHint > 30000)
			buildHint = 0;

		{
			char bm[160];
			snprintf(bm, sizeof(bm), "build ipucu: %d (proc: %s) - tablo ile dogrulanacak",
				buildHint, ppid ? GetProcessName(ppid).c_str() : "yok");
			CheatLog(bm);
		}

		Pid = GetGTAPID();
		if (!Pid)
		{
			CheatLog("FiveM sureci bulunamadi");
			return;
		}
		ModuleName = GetProcessName(Pid);
		ModuleBase = M_base::mem::GetModuleBaseByName(Pid, M_base::Misc::String2WString(ModuleName));
		if (!ModuleBase)
		{
			CheatLog("modul tabani okunamadi");
			return;
		}

		M_base::mem::AttachProces(Pid);
		if (!M_base::mem::GetAttachedHandle())
		{
			CheatLog("ATTACH BASARISIZ - yonetici hakki yok");
			MessageBoxA(nullptr,
				"FiveM bellegine baglanilamadi.\n\n"
				"- Programi YONETICI OLARAK calistir.\n"
				"- FiveM bir sunucuya girmis olmali.\n"
				"- Windows Defender / antivirus overlay'i engelliyor olabilir.\n\n"
				"Ayrinti: cheat_debug.log",
				"premium_menu", MB_OK | MB_ICONERROR);
			return;
		}

		// -----------------------------------------------------------------
		// BUILD TARAMASI
		//
		// Ipucu veren build once denenir (hizli yol), sonra digerleri
		// yeniden eskiye. Her satir canli bellekte dogrulanir; tutmayan
		// satir elenir. Boylece yanlis/eksik modul adi, ini degeri veya
		// desteklenmeyen bir build sistemi kilitlemez.
		// -----------------------------------------------------------------
		std::vector<const BuildEntry*> order;
		order.reserve(std::size(kBuilds));
		if (buildHint)
			for (const auto& e : kBuilds) if (e.build == buildHint) order.push_back(&e);
		for (const auto& e : kBuilds) if (e.build != buildHint) order.push_back(&e);

		detectedBuild = 0;
		for (const BuildEntry* e : order)
		{
			if (ProbeBuild(*e))
			{
				detectedBuild = e->build;
				Build_Found = true;
				break;
			}
		}

		if (!Build_Found)
		{
			// Hicbiri tutmadi: 3889 yapi offset'leri + zorunlu imza taramasi
			CheatLog("tablo dogrulamasi tutmadi -> 3889 yapi offset'leri + imza taramasi");
			ApplyBuild3889();
			World = 0; ReplayInterface = 0; ViewPort = 0; Camera = 0; BlipList = 0;
			HandleBullet = 0; PlayerAimingAt = 0; bIsPlayerAiming = 0;
			pViewPort = 0; m_w2sReady = false;

			if (!ScanForOffsets()) return;

			LoadOverridesFromJson(true);

			if (World && ReplayInterface && ViewPort && Camera)
			{
				Build_Found = true;
				detectedBuild = buildNumber;
			}
			else
			{
				CheatLog("KRITIK: isaretci eksik - build_offsets.json'a yaz");
				return;
			}
		}
		else
		{
			// Bulundu: imzalarla ince ayar (sadece dogrulanan adaylar uygulanir)
			const bool scanOk = ScanForOffsets();
			char m[128];
			snprintf(m, sizeof(m), "build %d dogrulandi, imza ince ayari: %d", detectedBuild, (int)scanOk);
			CheatLog(m);
		}

		// JSON her zaman ve EZME yetkisiyle: kullanici dosyadan duzeltsin
		LoadOverridesFromJson(true);

		// JSON da cop yazmis olabilir: World'u bir kez daha dogrula
		if (World)
		{
			const uint64_t w = M_base::mem::Read<uint64_t>(World);
			if (!IsHeapPointer(w))
			{
				CheatLog("KRITIK: World global gecersiz - sifirlandi (kamera yolu devralir)");
				World = 0;
			}
		}

		{
			char okm[256];
			snprintf(okm, sizeof(okm), "HAZIR: build=%d World=+0x%X ViewPort=+0x%X Camera=+0x%X ReplayIfc=+0x%X HandleBullet=+0x%X",
				detectedBuild,
				(unsigned)(World ? World - ModuleBase : 0),
				(unsigned)(ViewPort ? ViewPort - ModuleBase : 0),
				(unsigned)(Camera ? Camera - ModuleBase : 0),
				(unsigned)(ReplayInterface ? ReplayInterface - ModuleBase : 0),
				(unsigned)(HandleBullet ? HandleBullet - ModuleBase : 0));
			CheatLog(okm);
		}

		InitializeServerInfo();
	}

	// ===================================================================
	//  ApplyBuild3407
	// ===================================================================
	void CFiveFramework::ApplyBuild3407()
	{
		GameBuild = GAME_VERSION_GAME_b3407;
		if (!ModuleBase) return;

		World = ModuleBase + 0x25D7108;
		ReplayInterface = ModuleBase + 0x1F9A9D8;
		ViewPort = ModuleBase + 0x20431C0;
		Camera = ModuleBase + 0x2043DF8;
		bIsPlayerAiming = ModuleBase + 0x2D3839C;
		PlayerAimingAt = ModuleBase + 0x200FA10;
		HandleBullet = ModuleBase + 0x102FF8C;
		BlipList = ModuleBase + 0x20440C8;

		EntityType = 0x1098;
		Armor = 0x150C;
		BoneManager = 0x410;
		PlayerInfo = 0x10A8;
		PlayerNetID = 0xE8;
		WeaponManager = 0x10B8;
		FragInsNmGTA = 0x1430;
		ConfigFlags = 0x1444;
		MaxHealth = 0x284;
		LastVehicle = 0xD10;
		Driver = 0xC90;
		DoorLock = 0x13C0;
		Handling = 0x960;
		VehDynComp = 0x50;
		DynCompCollider = 0x50;
		ColliderVelocity = 0x70;
		VehTransformFwd = 0x70;
		VehicleState = 0x972;
		Stamina = 0xCF4;
		VisibleFlag = 0x145C;
		PlayerSpeed = 0xD50;
		gravity = 0xc9c;
		SyncTree = 0x1198558;
		Freecam_offset = 0x27BD43;
		invisible = 0x6AC2DA;
	}

	// ===================================================================
	//  ApplyBuild3889 - en yeni bilinen build
	// ===================================================================
	void CFiveFramework::ApplyBuild3889()
	{
		GameBuild = GAME_VERSION_GTA_b3889;
		if (!ModuleBase) return;

		World = ModuleBase + 0x261EB28;
		ReplayInterface = ModuleBase + 0x1FD8568;
		ViewPort = ModuleBase + 0x2081740;
		Camera = ModuleBase + 0x20828C0;
		BlipList = ModuleBase + 0x2082D20;
		HandleBullet = ModuleBase + 0x103E8A0;
		PlayerAimingAt = ModuleBase + 0x201EA30;
		bIsPlayerAiming = ModuleBase + 0x2D3839C;

		EntityType = 0x1098; PlayerInfo = 0x10A8; PlayerNetID = 0xE8; Id = 0xE8;
		Health = 0x280; MaxHealth = 0x284; Armor = 0x150C; WeaponManager = 0x10B8;
		FragInsNmGTA = 0x1430; ConfigFlags = 0x1444; BoneManager = 0x410;
		LastVehicle = 0xD10; VisibleFlag = 0x145C; Driver = 0xC90; DoorLock = 0x13C0;
		Handling = 0x960; EngineHealth = 0x840; VehicleState = 0x972; Stamina = 0xCF4;
		PlayerSpeed = 0xD50; gravity = 0xC9C;
		VehDynComp = 0x50; DynCompCollider = 0x50; ColliderVelocity = 0x70; VehTransformFwd = 0x70;
		SyncTree = 0x1198558; invisible = 0x6AE372; Freecam_offset = 0;
	}

	// ===================================================================
	//  LoadOverridesFromJson
	// ===================================================================
	void CFiveFramework::LoadOverridesFromJson(bool force)
	{
		std::ifstream f("build_offsets.json");
		if (!f.is_open())
		{
			CheatLog("build_offsets.json yok (opsiyonel)");
			return;
		}

		std::string all((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
		f.close();
		if (all.size() < 10) return;

		int applied = 0, skipped = 0;
		auto grab = [&](const char* key, uintptr_t& target) -> bool {
			const std::string k = std::string("\"") + key + "\"";
			size_t p = all.find(k);
			if (p == std::string::npos) return false;
			p = all.find(':', p);
			if (p == std::string::npos) return false;
			++p;
			while (p < all.size() && (all[p] == ' ' || all[p] == '"')) ++p;
			const uintptr_t v = (uintptr_t)_strtoui64(all.c_str() + p, nullptr, 0);
			if (v == 0) return false;

			// force = true ise imza taramasinin buldugu deger de ezilir.
			if (target && !force) { ++skipped; return false; }

			target = ModuleBase + v;
			++applied;
			return true;
			};

		grab("World", World);
		grab("Camera", Camera);
		grab("ViewPort", ViewPort);
		grab("ReplayInterface", ReplayInterface);
		grab("bIsPlayerAiming", bIsPlayerAiming);
		grab("PlayerAimingAt", PlayerAimingAt);
		grab("HandleBullet", HandleBullet);
		grab("BlipList", BlipList);

		char b[160];
		snprintf(b, sizeof(b), "build_offsets.json: %d uygulandi, %d atlandi (force=%d)",
			applied, skipped, (int)force);
		CheatLog(b);
	}

	// ===================================================================
	//  ScanForOffsets
	//
	//  SIRA ONEMLI: once ReplayInterface (yapisi dogrulanabilir), sonra
	//  ped listesi, sonra World (ped listesine karsi dogrulanir), sonra
	//  ViewPort / Camera / BlipList. Her aday hit dogrulanir.
	// ===================================================================
	bool CFiveFramework::ScanForOffsets()
	{
		if (!Pid || !ModuleBase) return false;

		M_base::mem::AttachProces(Pid);

		const uint32_t modSize = (uint32_t)M_base::mem::GetRealModuleSize(ModuleBase);
		if (!modSize)
		{
			CheatLog("scan: modul boyutu okunamadi, atlandi");
			return false;
		}

		const uint64_t b = ModuleBase;
		int found = 0;

		// Sabit degerler: dogrulama gecemezse son care olarak korunur.
		const uintptr_t hardWorld = World;
		const uintptr_t hardReplay = ReplayInterface;
		const uintptr_t hardViewPort = ViewPort;
		const uintptr_t hardCamera = Camera;
		const uintptr_t hardBlip = BlipList;
		const uintptr_t hardHandle = HandleBullet;

		World = 0;
		ReplayInterface = 0;
		ViewPort = 0;
		Camera = 0;
		BlipList = 0;
		pViewPort = 0;
		m_w2sReady = false;

		auto resolveValidated = [&](const char* name,
			const std::vector<std::vector<uint8_t>>& sigs, int opLen,
			const std::function<bool(uintptr_t)>& validate) -> uintptr_t {

				for (const auto& sig : sigs)
				{
					for (uint32_t off = 0; ; )
					{
						const uintptr_t hit = M_base::mem::FindSignatureFrom(sig, b, modSize, off);
						if (!hit) break;

						const uintptr_t r = (uintptr_t)M_base::mem::ResolveRIPRel(hit, opLen);
						if (r > b && r < b + modSize && validate(r))
						{
							char m[128];
							snprintf(m, sizeof(m), "scan: %-14s +0x%X (IMZA+DOGRULAMA)", name, (unsigned)(r - b));
							CheatLog(m);
							return r;
						}

						off = (uint32_t)(hit - b) + 1;
					}
				}

				char m[128];
				snprintf(m, sizeof(m), "scan: %-14s imza/dogrulama YOK", name);
				CheatLog(m);
				return 0;
			};

		// 1) ViewPort - view matrix icerigi dogrulanir
		{
			const uintptr_t vp = resolveValidated("ViewPort",
				{ { 0x48,0x8B,0x15,0,0,0,0, 0x48,0x8D,0x2D,0,0,0,0, 0x48,0x8B,0xCD } }, 3,
				[&](uintptr_t g) -> bool { return LooksLikeViewMatrix(g); });
			if (vp) { ViewPort = vp; ++found; }
		}

		// 2) ReplayInterface - yapi zinciri dogrulanir
		{
			const uintptr_t rp = resolveValidated("ReplayIfc",
				{ { 0x48,0x8D,0x0D,0,0,0,0, 0x48,0x8B,0xD7,0xE8 },
				  { 0x48,0x8D,0x0D,0,0,0,0, 0x48,0,0,0xE8,0,0,0,0, 0x48,0x8D,0x0D,0,0,0,0, 0x8A,0xD8,
					0xE8,0,0,0,0, 0x84,0xDB, 0x75,0x13, 0x48,0x8D,0x0D,0,0,0,0, 0x48,0x8B,0xD7, 0xE8 } }, 3,
				[&](uintptr_t g) -> bool { return IsValidReplayGlobal(g, b, modSize); });
			if (rp) { ReplayInterface = rp; ++found; }
		}

		if (!ReplayInterface)
		{
			uint64_t hit = 0;
			if (ViewPort && ViewPort > 0xA8788)
				hit = FindReplayGlobalNear(b, modSize, ViewPort - 0xA8788, 0x20000);
			if (!hit && ViewPort && ViewPort > 0x606B0)
				hit = FindReplayGlobalNear(b, modSize, ViewPort - 0x606B0, 0x20000);
			if (!hit)
				hit = FindReplayGlobalNear(b, modSize, b + 0x1F80000, 0x300000);

			if (hit)
			{
				ReplayInterface = hit;
				++found;
				char m[128];
				snprintf(m, sizeof(m), "scan: %-14s +0x%X (YAPI ILE BULUNDU)", "ReplayIfc", (unsigned)(hit - b));
				CheatLog(m);
			}
			else if (hardReplay && IsValidReplayGlobal(hardReplay, b, modSize))
			{
				ReplayInterface = hardReplay;
				++found;
				CheatLog("scan: ReplayIfc sabit offset dogrulandi");
			}
			else if (hardReplay)
			{
				ReplayInterface = hardReplay;
				CheatLog("scan: ReplayIfc sabit offset DOGRULANAMADI (yine de birakildi)");
			}
		}

		CPedInterface* vPedIfc = nullptr;
		if (ReplayInterface)
		{
			CReplayInterface* pr = (CReplayInterface*)M_base::mem::Read<uint64_t>(ReplayInterface);
			if (pr) vPedIfc = pr->PedInterface();
		}

		// 3) World - ped listesine karsi dogrulanir
		{
			const uintptr_t w = resolveValidated("World",
				{ { 0x48,0x8B,0x05,0,0,0,0, 0x45,0,0,0,0, 0x48,0x8B,0x48,0x08, 0x48,0x85,0xC9,0x74,0x07 },
				  { 0x48,0x8B,0x05,0,0,0,0, 0x33,0xD2, 0x48,0x8B,0x40,0x08, 0x8A,0xCA, 0x48,0x85,0xC0,0x74,0x16 } }, 3,
				[&](uintptr_t g) -> bool {
					const uint64_t pw = M_base::mem::Read<uint64_t>(g);
					if (!IsHeapPointer(pw)) return false;
					const uint64_t lp = M_base::mem::Read<uint64_t>(pw + 0x8);
					if (!IsHeapPointer(lp)) return false;
					if (!vPedIfc) return true;
					return PedInList(vPedIfc, lp);
				});
			if (w) { World = w; ++found; }
		}

		if (!World && hardWorld)
		{
			const uint64_t pw = M_base::mem::Read<uint64_t>(hardWorld);
			const uint64_t lp = pw ? M_base::mem::Read<uint64_t>(pw + 0x8) : 0;
			if (IsHeapPointer(pw) && IsHeapPointer(lp) && (!vPedIfc || PedInList(vPedIfc, lp)))
			{
				World = hardWorld;
				++found;
				CheatLog("scan: World sabit offset dogrulandi");
			}
			else
			{
				World = hardWorld;
				CheatLog("scan: World sabit offset DOGRULANAMADI (yerel oyuncu kamera ile aranacak)");
			}
		}

		// 4) Camera - follow camera isaretcisi (yumusak)
		{
			const uintptr_t cam = resolveValidated("Camera",
				{ { 0x48,0x8B,0x05,0,0,0,0, 0x48,0x8B,0x98,0,0,0,0, 0xEB },
				  { 0x4C,0x8B,0x35,0,0,0,0, 0x33,0xFF, 0x32,0xDB } }, 3,
				[&](uintptr_t g) -> bool {
					const uint64_t c = M_base::mem::Read<uint64_t>(g);
					if (!IsHeapPointer(c)) return false;
					if (IsHeapPointer(M_base::mem::Read<uint64_t>(c + 0x2C0))) return true;
					if (IsHeapPointer(M_base::mem::Read<uint64_t>(c + 0x3C0))) return true;
					return false;
				});
			if (cam) { Camera = cam; ++found; }
			else if (hardCamera) { Camera = hardCamera; }
		}

		// 5) BlipList
		{
			const uintptr_t bl = resolveValidated("BlipList",
				{ { 0x4C,0x8D,0x05,0,0,0,0, 0x0F,0xB7,0xC1 } }, 3,
				[&](uintptr_t g) -> bool {
					return IsHeapPointer(M_base::mem::Read<uint64_t>(g));
				});
			if (bl) { BlipList = bl; ++found; }
			else if (hardBlip) { BlipList = hardBlip; }
		}

		// 6) Aiming - 80 3D <disp32> <imm8> = 7 bayt, veri bolumunde olmali
		{
			const uintptr_t a = M_base::mem::FindSignature(
				{ 0x80,0x3D,0,0,0,0,0, 0x74,0, 0x48,0x8B,0x05 }, b, modSize);
			if (a)
			{
				const uintptr_t r1 = (uintptr_t)M_base::mem::ResolveRIPRelAdv(a, 2, 7);
				const uintptr_t r2 = (uintptr_t)M_base::mem::ResolveRIPRel(a + 9, 3);

				const bool dataR1 = r1 > b + 0x1F00000 && r1 < b + modSize;
				const bool dataR2 = r2 > b + 0x1F00000 && r2 < b + modSize;

				if (dataR1 && M_base::mem::Read<uint8_t>(r1) <= 1) { bIsPlayerAiming = r1; ++found; }
				else CheatLog("scan: Aiming bayt adayi .text'te -> sabit offset korundu");

				if (dataR2) { PlayerAimingAt = r2; ++found; }

				char m[160];
				snprintf(m, sizeof(m), "scan: Aiming +0x%X / +0x%X", (unsigned)(r1 - b), (unsigned)(r2 - b));
				CheatLog(m);
			}
		}

		// 7) HandleBullet - F3 41 0F 10 19 komutunun basi
		{
			static const uint8_t kBullet[5] = { 0xF3,0x41,0x0F,0x10,0x19 };
			const uintptr_t a = M_base::mem::FindSignature(
				{ 0xF3,0x41,0x0F,0x10,0x19,0xF3,0x41,0x0F,0x10,0x41,0x04,
				  0xF3,0x41,0x0F,0x10,0x51,0x08 }, b, modSize);
			if (a && BytesEqual(a, kBullet, 5))
			{
				HandleBullet = a;
				++found;
				char m[112];
				snprintf(m, sizeof(m), "scan: HandleBullet +0x%X", (unsigned)(a - b));
				CheatLog(m);
			}
			else if (hardHandle)
			{
				HandleBullet = hardHandle;
			}
		}

		// -----------------------------------------------------------
		// ARAC STRUCT OFFSETLERI
		// -----------------------------------------------------------
		if (!EngineHealth)
			EngineHealth = 0x910;

		auto resolveStructOffset = [&](const char* name,
			const std::vector<uint8_t>& sig, int dispOff, uint64_t& out) {

				const uintptr_t a = M_base::mem::FindSignature(sig, b, modSize);
				if (!a) return;

				const int32_t disp = M_base::mem::Read<int32_t>(a + dispOff);
				if (disp <= 0x100 || disp > 0x8000) return;

				out = (uint64_t)disp;
				++found;
				char m[128];
				snprintf(m, sizeof(m), "scan: %-14s +0x%X (IMZA)", name, (unsigned)out);
				CheatLog(m);
			};

		resolveStructOffset("VehDoorLock",
			{ 0x74,0x00,0x83,0xB9,0,0,0,0,0x00,0x75,0x00,0x45,0x84,0xF6 }, 4, DoorLock);
		resolveStructOffset("VehEngineHP",
			{ 0xF3,0x0F,0x11,0x80,0,0,0,0,0x48,0x8B,0x87,0,0,0,0,0xF3,0x0F,0x10,0x05 }, 4, EngineHealth);
		resolveStructOffset("VehHandling",
			{ 0x48,0x8B,0x83,0,0,0,0,0x8B,0xD5,0x48,0x89,0x44,0x24,0x00,0x4C,0x89,0x74,0x24 }, 3, Handling);
		resolveStructOffset("VehDriver",
			{ 0x4C,0x8B,0x94,0xC7,0,0,0,0,0xEB,0x00,0x4D,0x8B,0xD6,0x41,0x8A,0x82 }, 4, Driver);
		resolveStructOffset("VehFix2",
			{ 0xF3,0x0F,0x10,0x80,0,0,0,0,0xF3,0x0F,0x10,0x89,0,0,0,0,0x0F,0x28,0xDA }, 4, VehFix2);
		resolveStructOffset("VehFix3",
			{ 0xF3,0x0F,0x10,0xB8,0,0,0,0,0x8B,0x81 }, 4, VehFix3);
		resolveStructOffset("VehFix4",
			{ 0x8A,0x87,0,0,0,0,0xC0,0xE8,0x00,0x88,0x82,0,0,0,0,
			 0x8A,0x87,0,0,0,0,0xC0,0xE8,0x00,0x41,0x22,0xC6,
			 0x88,0x82,0,0,0,0,0x48,0x8B,0x87 }, 2, VehFix4);

		char om[320];
		snprintf(om, sizeof(om),
			"offsets: World=+0x%X ViewPort=+0x%X Camera=+0x%X BlipList=+0x%X HandleBullet=+0x%X ReplayIfc=+0x%X",
			(unsigned)(World ? World - b : 0),
			(unsigned)(ViewPort ? ViewPort - b : 0),
			(unsigned)(Camera ? Camera - b : 0),
			(unsigned)(BlipList ? BlipList - b : 0),
			(unsigned)(HandleBullet ? HandleBullet - b : 0),
			(unsigned)(ReplayInterface ? ReplayInterface - b : 0));
		CheatLog(om);

		return World && ReplayInterface && ViewPort && Camera;
	}

	std::string CFiveFramework::GetProcessName(DWORD processID) {
		HANDLE hProcess = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, processID);
		if (!hProcess) {
			return xorstr_("Unknown");
		}

		char processName[MAX_PATH] = "<Unknown>";
		if (GetModuleBaseNameA(hProcess, NULL, processName, sizeof(processName) / sizeof(char)) == 0) {
		}

		CloseHandle(hProcess);
		return std::string(processName);
	}

	uintptr_t CFiveFramework::GetRemoteModuleHandle(DWORD dwProcessId, const wchar_t* szModuleName) {
		HANDLE hSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, dwProcessId);
		if (hSnapshot == INVALID_HANDLE_VALUE)
			return 0;

		MODULEENTRY32 me32 = { sizeof(MODULEENTRY32) };

		if (Module32First(hSnapshot, &me32)) {
			do {
				if (_wcsicmp(me32.szModule, szModuleName) == 0) {
					CloseHandle(hSnapshot);
					return reinterpret_cast<uintptr_t>(me32.hModule);
				}
			} while (Module32Next(hSnapshot, &me32));
		}

		CloseHandle(hSnapshot);
		return 0;
	}


	int CFiveFramework::GetGTAPID() {
#ifdef INJECTED_MODE
		// Zaten GTAProcess icindeyiz - tarama yok, kendimizi donuyoruz
		return static_cast<int>(GetCurrentProcessId());
#endif
		HANDLE hProcessSnap;
		PROCESSENTRY32 pe32;
		int result = 0;

		hProcessSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
		if (hProcessSnap == INVALID_HANDLE_VALUE) {
			return 0;
		}

		pe32.dwSize = sizeof(PROCESSENTRY32);
		if (!Process32First(hProcessSnap, &pe32)) {
			CloseHandle(hProcessSnap);
			return 0;
		}

		do {
			char buffer[260] = { 0 };
			int converted = WideCharToMultiByte(CP_UTF8, 0, pe32.szExeFile, -1, buffer, 260, NULL, NULL);
			if (converted == 0) {
				continue;
			}

			std::string exeName = buffer;
			std::transform(exeName.begin(), exeName.end(), exeName.begin(), ::tolower);


			if (exeName.find("fivem") == 0 &&
				(exeName.find(xorstr_("gameprocess.exe")) != std::string::npos ||
					exeName.find(xorstr_("gtaprocess.exe")) != std::string::npos)) {
				result = static_cast<int>(pe32.th32ProcessID);
				break;
			}
		} while (Process32Next(hProcessSnap, &pe32));

		CloseHandle(hProcessSnap);

		return result;
	}

	// ===================================================================
	//  ParseBuildFromName - "FiveM_b3889_GTAProcess.exe" -> 3889
	// ===================================================================
	static int ParseBuildFromName(const std::string& name)
	{
		static const std::regex re("_b([0-9]{3,5})_", std::regex::icase);
		std::smatch m;
		if (std::regex_search(name, m, re) && m.size() > 1)
		{
			const int v = std::atoi(m[1].str().c_str());
			if (v >= 1000 && v <= 30000) return v;
		}
		return 0;
	}

	int CFiveFramework::GetBuildFromModuleName(DWORD Pid)
	{
		if (!Pid) return 0;

		int b = ParseBuildFromName(GetProcessName(Pid));
		if (b) return b;

		HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, Pid);
		if (snap != INVALID_HANDLE_VALUE)
		{
			MODULEENTRY32 me{ sizeof(MODULEENTRY32) };
			if (Module32First(snap, &me))
			{
				do {
					std::string n = M_base::Misc::Wstring2String(std::wstring(me.szModule));
					b = ParseBuildFromName(n);
					if (b) break;
				} while (Module32Next(snap, &me));
			}
			CloseHandle(snap);
		}
		return b;
	}

	int CFiveFramework::GetBuild(int Pid) {
		HANDLE hProcess = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, Pid);
		if (!hProcess) {
			return 0;
		}

		HMODULE hMods[1024];
		DWORD cbNeeded;
		uintptr_t baseAddress = 0;

		if (EnumProcessModules(hProcess, hMods, sizeof(hMods), &cbNeeded)) {
			baseAddress = reinterpret_cast<uintptr_t>(hMods[0]);
		}
		else {
			CloseHandle(hProcess);
			return 0;
		}

		MODULEINFO moduleInfo;
		if (!GetModuleInformation(hProcess, hMods[0], &moduleInfo, sizeof(moduleInfo))) {
			CloseHandle(hProcess);
			return 0;
		}

		std::string prefix = xorstr_("_SubProcess_game_");
		std::string suffix = xorstr_(".bin");

		const size_t CHUNK_SIZE = 4096;
		char* buffer = new char[CHUNK_SIZE + prefix.length()];

		const size_t ONE_MB = 1024 * 1024;
		const size_t HUNDRED_MB = 100 * ONE_MB;

		size_t maxSearchSize = HUNDRED_MB;
		if (static_cast<size_t>(moduleInfo.SizeOfImage) < maxSearchSize) {
			maxSearchSize = static_cast<size_t>(moduleInfo.SizeOfImage);
		}

		int result = 0;

		for (size_t offset = 0; offset < maxSearchSize; offset += CHUNK_SIZE) {
			SIZE_T bytesRead = 0;
			memset(buffer, 0, CHUNK_SIZE + prefix.length());

			if (!ReadProcessMemory(hProcess, (LPCVOID)(baseAddress + offset), buffer, CHUNK_SIZE, &bytesRead) || bytesRead == 0) {
				continue;
			}

			std::string chunk(buffer, bytesRead);

			size_t prefixPos = chunk.find(prefix);
			if (prefixPos != std::string::npos) {
				std::string extendedChunk = chunk;

				if (prefixPos + prefix.length() + 20 > bytesRead) {
					char extraBuffer[1024] = { 0 };
					SIZE_T extraBytesRead = 0;

					if (ReadProcessMemory(hProcess, (LPCVOID)(baseAddress + offset + bytesRead),
						extraBuffer, sizeof(extraBuffer), &extraBytesRead) && extraBytesRead > 0) {
						extendedChunk.append(extraBuffer, extraBytesRead);
					}
				}

				size_t suffixPos = extendedChunk.find(suffix, prefixPos);
				if (suffixPos != std::string::npos && suffixPos > prefixPos) {
					size_t versionStart = prefixPos + prefix.length();
					std::string versionStr = extendedChunk.substr(versionStart, suffixPos - versionStart);

					std::string numericPart;
					for (char c : versionStr) {
						if (std::isdigit(c)) {
							numericPart += c;
						}
						else {
							break;
						}
					}

					if (!numericPart.empty()) {
						try {
							result = std::stoi(numericPart);
							break;
						}
						catch (...) {}
					}
				}
			}
		}

		delete[] buffer;
		CloseHandle(hProcess);
		return result;
	}

	void CFiveFramework::InitializeServerInfo()
	{
		if (FivemFolder.empty() || CrashoMetryLocation.empty())
		{
			HKEY hKey;
			WCHAR Buffer[MAX_PATH];
			DWORD BufferSize = sizeof(Buffer);
			if (SafeCall(RegOpenKeyEx)(HKEY_CURRENT_USER, xorstr_(L"SOFTWARE\\CitizenFX\\FiveM"), 0, KEY_READ, &hKey) == ERROR_SUCCESS)
			{
				if (RegQueryValueEx(hKey, xorstr_(L"Last Run Location"), NULL, NULL, (LPBYTE)Buffer, &BufferSize) == ERROR_SUCCESS)
				{
					std::string BasePath = M_base::Misc::Wstring2String(std::wstring(Buffer));
					if (!BasePath.empty())
					{
						FivemFolder = BasePath;
						CrashoMetryLocation = BasePath + xorstr_("data\\cache\\crashometry");
					}
				}
				SafeCall(RegCloseKey)(hKey);
			}
		}

		RefreshServerAddress();

		static bool isnameinit = false;
		if (ServerIp.size() > 4 && !isnameinit)
		{
			isnameinit = true;
			std::thread([&]() { this->UpdateNamesThread(); }).detach();
		}
	}

	bool CFiveFramework::RefreshServerAddress()
	{
		std::string oldIp = ServerIp;
		std::string oldPort = ServerPort;

		if (!CrashoMetryLocation.empty())
		{
			std::ifstream Crashometry(CrashoMetryLocation, std::ios::binary);
			if (Crashometry.is_open())
			{
				std::string RawText((std::istreambuf_iterator<char>(Crashometry)), std::istreambuf_iterator<char>());
				if (!RawText.empty())
				{
					auto crashVal = [&](const char* key) -> std::string {
						size_t want = strlen(key);
						size_t i = 0;
						while (i + 8 <= RawText.size())
						{
							uint32_t kl = 0, vl = 0;
							memcpy(&kl, RawText.data() + i, 4); i += 4;
							memcpy(&vl, RawText.data() + i, 4); i += 4;
							if (kl == 0 || kl > 256 || vl > 8192) break;
							if (i + kl + vl > RawText.size()) break;
							if (kl == want && memcmp(RawText.data() + i, key, want) == 0)
							{
								std::string v(RawText.data() + i + kl, vl);
								size_t s = 0;
								while (s < v.size() && (v[s] == '\0' || v[s] == ' ')) ++s;
								while (!v.empty() && (v.back() == '\0' || v.back() == ' ')) v.pop_back();
								return s < v.size() ? v.substr(s) : std::string();
							}
							i += kl + vl;
						}
						return std::string();
						};

					std::string hostport = crashVal("last_server");

					if (hostport.empty())
					{
						std::string url = crashVal("last_server_url");
						if (!url.empty())
						{
							size_t scheme = url.find("://");
							std::string h = (scheme == std::string::npos) ? url : url.substr(scheme + 3);
							size_t slash = h.find('/');
							if (slash != std::string::npos) h = h.substr(0, slash);
							hostport = h;
						}
					}

					if (hostport.find("cfx.re") != std::string::npos)
					{
						std::string loc = M_base::Misc::ResolveHttpRedirect(
							M_base::Misc::String2WString("https://" + hostport));
						if (!loc.empty())
						{
							size_t scheme = loc.find("://");
							std::string h = (scheme == std::string::npos) ? loc : loc.substr(scheme + 3);
							size_t slash = h.find('/');
							if (slash != std::string::npos) h = h.substr(0, slash);
							hostport = h;
						}
						else
						{
							hostport.clear();
						}
					}

					size_t colon = hostport.find_last_of(':');
					if (colon != std::string::npos && colon + 1 < hostport.size())
					{
						std::string port = hostport.substr(colon + 1);
						bool digits = !port.empty();
						for (char c : port) if (c < '0' || c > '9') { digits = false; break; }
						if (digits)
						{
							ServerIp = hostport.substr(0, colon);
							ServerPort = port;
						}
					}

					{
						char buf[160];
						snprintf(buf, sizeof(buf), "ServerInfo: ip='%s' port='%s' (raw %llu bytes)",
							ServerIp.c_str(), ServerPort.c_str(),
							(unsigned long long)RawText.size());
						CheatLog(buf);
					}
				}
			}
		}

		bool changed = (ServerIp != oldIp || ServerPort != oldPort);
		if (changed)
		{
			char buf[192];
			snprintf(buf, sizeof(buf), "ServerInfo: SWITCHED to '%s:%s' (was '%s:%s')",
				ServerIp.c_str(), ServerPort.c_str(), oldIp.c_str(), oldPort.c_str());
			CheatLog(buf);
		}
		return changed;
	}

	float CFiveFramework::ImVec2Distance(const ImVec2& a, const ImVec2& b) {
		return sqrtf((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y));
	}

	ImVec2 CFiveFramework::WorldToScreen2(Vector3D Pos)
	{
		if (!pViewPort)
		{
			pViewPort = M_base::mem::Read<uint64_t>(ViewPort);
			if (!pViewPort)
				return ImVec2(0, 0);
		}

		Matrix4x4 ViewMatrix = M_base::mem::Read<Matrix4x4>(pViewPort + 0x24C);
		ViewMatrix.TransposeThisMatrix();

		Vector4D VecX(ViewMatrix._21, ViewMatrix._22, ViewMatrix._23, ViewMatrix._24);
		Vector4D VecY(ViewMatrix._31, ViewMatrix._32, ViewMatrix._33, ViewMatrix._34);
		Vector4D VecZ(ViewMatrix._41, ViewMatrix._42, ViewMatrix._43, ViewMatrix._44);

		Vector3D ScreenPos;
		ScreenPos.x = (VecX.x * Pos.x) + (VecX.y * Pos.y) + (VecX.z * Pos.z) + VecX.w;
		ScreenPos.y = (VecY.x * Pos.x) + (VecY.y * Pos.y) + (VecY.z * Pos.z) + VecY.w;
		ScreenPos.z = (VecZ.x * Pos.x) + (VecZ.y * Pos.y) + (VecZ.z * Pos.z) + VecZ.w;

		ScreenPos.z = 1.0f / ScreenPos.z;
		ScreenPos.x *= ScreenPos.z;
		ScreenPos.y *= ScreenPos.z;


		ScreenPos.x += ImGui::GetIO().DisplaySize.x / 2 + float(0.5f * ScreenPos.x * ImGui::GetIO().DisplaySize.x + 0.5f);
		ScreenPos.y = ImGui::GetIO().DisplaySize.y / 2 - float(0.5f * ScreenPos.y * ImGui::GetIO().DisplaySize.y + 0.5f);

		return ImVec2(ScreenPos.x, ScreenPos.y);
	}

	ImVec2 CFiveFramework::WorldToScreen(Vector3D Pos)
	{
		if (!pViewPort)
		{
			pViewPort = M_base::mem::Read<uint64_t>(ViewPort);
			if (!pViewPort)
				return ImVec2(0, 0);
		}

		Matrix4x4 ViewMatrix = M_base::mem::Read<Matrix4x4>(pViewPort + 0x24C);

		ViewMatrix.TransposeThisMatrix();

		Vector4D VecX(ViewMatrix._21, ViewMatrix._22, ViewMatrix._23, ViewMatrix._24);
		Vector4D VecY(ViewMatrix._31, ViewMatrix._32, ViewMatrix._33, ViewMatrix._34);
		Vector4D VecZ(ViewMatrix._41, ViewMatrix._42, ViewMatrix._43, ViewMatrix._44);

		Vector3D ScreenPos;
		ScreenPos.x = (VecX.x * Pos.x) + (VecX.y * Pos.y) + (VecX.z * Pos.z) + VecX.w;
		ScreenPos.y = (VecY.x * Pos.x) + (VecY.y * Pos.y) + (VecY.z * Pos.z) + VecY.w;
		ScreenPos.z = (VecZ.x * Pos.x) + (VecZ.y * Pos.y) + (VecZ.z * Pos.z) + VecZ.w;

		if (ScreenPos.z <= 0.1f)
			return ImVec2(0, 0);

		ScreenPos.z = 1.0f / ScreenPos.z;
		ScreenPos.x *= ScreenPos.z;
		ScreenPos.y *= ScreenPos.z;

		ScreenPos.x += ImGui::GetIO().DisplaySize.x / 2 + float(0.5f * ScreenPos.x * ImGui::GetIO().DisplaySize.x + 0.5f);
		ScreenPos.y = ImGui::GetIO().DisplaySize.y / 2 - float(0.5f * ScreenPos.y * ImGui::GetIO().DisplaySize.y + 0.5f);

		return ImVec2(ScreenPos.x, ScreenPos.y);
	}

	void CFiveFramework::CacheW2S()
	{
		m_w2sReady = false;
		if (!pViewPort)
		{
			pViewPort = M_base::mem::Read<uint64_t>(ViewPort);
			if (!pViewPort)
				return;
		}
		Matrix4x4 ViewMatrix = M_base::mem::Read<Matrix4x4>(pViewPort + 0x24C);
		ViewMatrix.TransposeThisMatrix();
		m_w2s[0] = ViewMatrix._21; m_w2s[1] = ViewMatrix._22; m_w2s[2] = ViewMatrix._23; m_w2s[3] = ViewMatrix._24;
		m_w2s[4] = ViewMatrix._31; m_w2s[5] = ViewMatrix._32; m_w2s[6] = ViewMatrix._33; m_w2s[7] = ViewMatrix._34;
		m_w2s[8] = ViewMatrix._41; m_w2s[9] = ViewMatrix._42; m_w2s[10] = ViewMatrix._43; m_w2s[11] = ViewMatrix._44;
		m_w2sReady = true;
	}

	ImVec2 CFiveFramework::WorldToScreenC(Vector3D Pos)
	{
		if (!m_w2sReady)
			return WorldToScreen(Pos);

		Vector3D s;
		s.x = m_w2s[0] * Pos.x + m_w2s[1] * Pos.y + m_w2s[2] * Pos.z + m_w2s[3];
		s.y = m_w2s[4] * Pos.x + m_w2s[5] * Pos.y + m_w2s[6] * Pos.z + m_w2s[7];
		s.z = m_w2s[8] * Pos.x + m_w2s[9] * Pos.y + m_w2s[10] * Pos.z + m_w2s[11];

		if (s.z <= 0.1f)
			return ImVec2(0, 0);

		s.z = 1.0f / s.z;
		s.x *= s.z;
		s.y *= s.z;

		s.x += ImGui::GetIO().DisplaySize.x / 2 + float(0.5f * s.x * ImGui::GetIO().DisplaySize.x + 0.5f);
		s.y = ImGui::GetIO().DisplaySize.y / 2 - float(0.5f * s.y * ImGui::GetIO().DisplaySize.y + 0.5f);
		return ImVec2(s.x, s.y);
	}

	float CalcDist(ImVec2 pos1, ImVec2 pos2)
	{
		float dx = pos2.x - pos1.x;
		float dy = pos2.y - pos1.y;
		return std::sqrt(dx * dx + dy * dy);
	}

	bool DeadCheck(Entity& Peds, Vector3D HeadPos, Vector3D ChestPos)
	{
		auto Ped = Peds.StaticInfo.Ped;

		if ((HeadPos.x == 0.f && HeadPos.y == 0.f && HeadPos.z == 0.f) ||
			(ChestPos.x == 0.f && ChestPos.y == 0.f && ChestPos.z == 0.f))
		{
			Peds.Dead = false;
			return false;
		}

		float HDiff = std::abs(HeadPos.z - ChestPos.z);

		if (HDiff < 0.03f)
		{
			Peds.Dead = true;
			return true;
		}
		else
		{
			Peds.Dead = false;
			return false;
		}
	}

	static void ResolveBars(int netId, float rawH, float rawA, bool deadPosture, float& outH, float& outA,
		int& outMax, float realMax)
	{
		float effH = rawH - 100.f;

		PedBarFix* f = nullptr;
		for (auto& item : pedBarFix) if (item.id == netId) { f = &item; break; }
		if (!f) { pedBarFix.push_back({ netId, (effH > 0.f ? effH : 0.f), (rawA > 0.f ? rawA : 0.f), 0, 0, 100.f }); f = &pedBarFix.back(); }

		if (realMax > 1.f && realMax < 5000.f)
		{
			if (f->maxHp < 1.f) f->maxHp = realMax;
			else if (fabsf(f->maxHp - realMax) > 1.f && effH > 1.f)
				f->maxHp = realMax;
		}
		const float denom = (f->maxHp > 1.f) ? f->maxHp : 100.f;

		if (effH > 0.f) {
			f->hZero = 0;
		}
		else {
			if (f->hZero < 3) f->hZero++;
		}
		const bool dead = (deadPosture || f->hZero >= 3);
		const float target = dead ? 0.f : (effH > 0.f ? effH : f->health);

		f->health = (f->health < 0.f) ? target
			: (f->health + (target - f->health) * 0.35f);
		if (std::fabs(f->health - target) < 0.5f)
			f->health = target;

		outH = f->health;
		outMax = (int)(denom + 0.5f);

		if (rawA > 0.f) {
			f->aZero = 0;
		}
		else {
			if (f->aZero < 3) f->aZero++;
		}
		const bool deadA = (deadPosture || f->aZero >= 3);
		const float targetA = deadA ? 0.f : (rawA > 0.f ? rawA : f->armor);

		f->armor = (f->armor < 0.f) ? targetA
			: (f->armor + (targetA - f->armor) * 0.35f);
		if (std::fabs(f->armor - targetA) < 0.5f)
			f->armor = targetA;

		outA = f->armor;
	}

	const float PI = 3.14159265358979323846f;

	float RAD2DEG(float radians) {
		return radians * (180.0f / PI);
	}

	int loop1 = 900;
	int loop2 = 1;
	int loop3 = 100;
	int loop4 = 10;
	int loop5 = 30;
	int loop6 = 900;


	int RefreshThreshold = 600;
	int RefreshThreshold2 = 80;

	int LastValidEntities = 0;
	bool vischeck = false;
	std::unordered_map<uint32_t, int> LastHealth;
	std::unordered_map<uint32_t, int> LastArmor;
	std::unordered_map<uint32_t, int> Azero;

	bool CFiveFramework::UpdateEntityList()
	{
		++loop1;
		++loop2;
		++loop3;
		++loop4;
		++loop5;

		if (loop1 > RefreshThreshold)
		{
			loop1 = 0;
			LockLists.lock();
			EntityList.clear();

			if (!ReplayInterface)
			{
				static DWORD lastReplayTry = 0;
				const DWORD nowTick = GetTickCount();
				if (nowTick - lastReplayTry > 3000)
				{
					lastReplayTry = nowTick;
					const uint32_t ms = (uint32_t)M_base::mem::GetRealModuleSize(ModuleBase);
					if (ms)
					{
						uint64_t hit = 0;
						if (ViewPort && ViewPort > 0xA8788)
							hit = FindReplayGlobalNear(ModuleBase, ms, ViewPort - 0xA8788, 0x20000);
						if (!hit && ViewPort && ViewPort > 0x606B0)
							hit = FindReplayGlobalNear(ModuleBase, ms, ViewPort - 0x606B0, 0x20000);
						if (hit)
						{
							ReplayInterface = hit;
							char m[128];
							snprintf(m, sizeof(m), "lazy: ReplayIfc +0x%X (YAPI ILE BULUNDU)", (unsigned)(hit - ModuleBase));
							CheatLog(m);
						}
					}
				}
			}

			pReplayInterface = (CReplayInterface*)M_base::mem::Read<uint64_t>(ReplayInterface);
			if (!pReplayInterface)
			{
				LockLists.unlock();
				return false;
			}
			pPedInterface = pReplayInterface->PedInterface();
			if (!pPedInterface || !pPedInterface->PedList())
			{
				LockLists.unlock();
				return false;
			}

			pCamGameplayDirector = (CCamGameplayDirector*)M_base::mem::Read<uint64_t>(Camera);
			pWorld = (CWorld*)M_base::mem::Read<uint64_t>(World);

			// Yerel oyuncu: once World (dogrulanmis), olmazsa kamera en yakin ped.
			pLocalPlayer = (CPed*)ResolveLocalPlayerPed();

			auto localplayer = C_Five.GetLocalPlayerInfo();
			auto localpos = localplayer.WorldPos;
			CacheW2S();
			int dbgSlots = 0, dbgNonNull = 0, dbgWithInfo = 0, dbgAdded = 0;
			bool dbgLocalFound = false;
			for (size_t i = 0; i < 256; i++)
			{
				++dbgSlots;
				CPed* Ped = pPedInterface->PedList()->Ped(i);
				if (!Ped) continue;
				++dbgNonNull;

				uintptr_t PInfo = M_base::mem::Read<uintptr_t>(Ped + PlayerInfo);
				if (PInfo) ++dbgWithInfo;
				PedStaticInfo StaticInfo;

				StaticInfo.Ped = Ped;
				StaticInfo.iIndex = i;
				StaticInfo.bIsLocalPlayer = (Ped == pLocalPlayer);

				// NetId: okuma bir metin/pointer alanina kaymissa 4 baytlik
				// cop gelir (orn. 0x7473656E = "nest"). Makul aralik
				// disindakini 0 say ve anahtar olarak kullanma.
				int NetId = PInfo ? M_base::mem::Read<int>((uintptr_t)PInfo + PlayerNetID) : 0;
				if (NetId <= 0 || NetId > 65535)
					NetId = 0;
				StaticInfo.NetId = NetId;

				const int keyId = NetId ? NetId : (0x40000000 + (int)i);

				Entity CurrentEntity;
				CurrentEntity.StaticInfo = StaticInfo;
				CurrentEntity.StaticInfo.Name = PlayerNames::GetPedName(Ped);
				CurrentEntity.Cordinates = Ped->GetCoordinate();
				CurrentEntity.PedLocation = WorldToScreenC(CurrentEntity.Cordinates);

				Vector3D HeadVEC = GetBonePosVec3(CurrentEntity, SKEL_Head);
				Vector3D LeftfootVEC = GetBonePosVec3(CurrentEntity, SKEL_L_Foot);
				Vector3D RightfootVEC = GetBonePosVec3(CurrentEntity, SKEL_R_Foot);
				Vector3D NeckVEC = GetBonePosVec3(CurrentEntity, SKEL_Neck_1);
				Vector3D ChestVEC = GetBonePosVec3(CurrentEntity, SKEL_Spine3);

				const Vector3D root = CurrentEntity.Cordinates;
				auto badBone = [&](const Vector3D& v) {
					if (!(v.x == v.x && v.y == v.y && v.z == v.z))
						return true;                       // NaN
					const float dx = v.x - root.x;
					const float dy = v.y - root.y;
					const float dz = v.z - root.z;
					return (dx * dx + dy * dy + dz * dz) > 9.0f;
					};

				if (badBone(HeadVEC))
					HeadVEC = GetBone(CurrentEntity, 0);
				if (badBone(HeadVEC))
					HeadVEC = root + Vector3D(0.f, 0.f, 0.9f);

				if (badBone(ChestVEC))
					ChestVEC = HeadVEC - Vector3D(0.f, 0.f, 0.45f);
				if (badBone(NeckVEC))
					NeckVEC = HeadVEC - Vector3D(0.f, 0.f, 0.15f);

				if (badBone(LeftfootVEC))
					LeftfootVEC = root;
				if (badBone(RightfootVEC))
					RightfootVEC = root;

				CurrentEntity.HeadVEC = HeadVEC;
				CurrentEntity.LeftFootVEC = LeftfootVEC;
				CurrentEntity.RightFootVEC = RightfootVEC;
				CurrentEntity.NeckVEC = NeckVEC;
				CurrentEntity.ChestVEC = ChestVEC;

				bool is_invisible = M_base::mem::Read<BYTE>(Ped + 0x2C) == 0x1;
				CurrentEntity.Visible = Ped->IsVisible() || is_invisible;

				CurrentEntity.HeadPos = WorldToScreenC(HeadVEC);
				CurrentEntity.LeftFootPos = WorldToScreenC(LeftfootVEC);
				CurrentEntity.RightFootPos = WorldToScreenC(RightfootVEC);
				CurrentEntity.NeckPos = WorldToScreenC(NeckVEC);
				CurrentEntity.ChestPos = WorldToScreenC(ChestVEC);

				{
					bool deadP = DeadCheck(CurrentEntity, HeadVEC, ChestVEC);
					const float realMax = (float)Ped->GetMaxHealth();
					if (realMax > 1.f && realMax < 5000.f)
						CurrentEntity.MaxHealth = (int)realMax;

					const float rawH = Ped->GetHealth();
					const float rawA = Ped->GetArmor();

					ResolveBars(keyId, rawH, rawA, deadP, CurrentEntity.Health, CurrentEntity.Armor,
						CurrentEntity.MaxHealth, realMax);
				}
				CurrentEntity.Distance = localpos.DistTo(CurrentEntity.Cordinates);

				auto friendIt = NetIdFriendList.find(keyId);
				if (friendIt != NetIdFriendList.end()) {
					CurrentEntity.IsFriend = friendIt->second;
					CurrentEntity.StaticInfo.IsFriend = CurrentEntity.IsFriend;
					FriendList[Ped] = CurrentEntity.IsFriend;
				}
				else {
					CurrentEntity.IsFriend = FriendList[Ped];
					if (CurrentEntity.IsFriend) {
						NetIdFriendList[keyId] = true;
					}
					CurrentEntity.StaticInfo.IsFriend = CurrentEntity.IsFriend;
				}
				if (CurrentEntity.StaticInfo.bIsLocalPlayer) {
					LocalPlayerInfo.Ped = Ped;
					LocalPlayerInfo.iIndex = i;
					LocalPlayerInfo.PInfo = PInfo;
					LocalPlayerInfo.WorldPos = CurrentEntity.Cordinates;
					LocalPlayerInfo.ScreenPos = WorldToScreenC(CurrentEntity.Cordinates);
					dbgLocalFound = true;
				}
				EntityList.push_back(CurrentEntity);
				++dbgAdded;
			}

			{
				static DWORD lastDbg = 0;
				const DWORD nowDbg = GetTickCount();
				if (nowDbg - lastDbg > 5000)
				{
					lastDbg = nowDbg;
					char dm[320];
					snprintf(dm, sizeof(dm),
						"peds: slots=%d nonNull=%d withInfo=%d added=%d local=%d build=%d "
						"World=+0x%X pWorld=%llX localPed=%llX ReplayIfc=%llX MaxPed=%u",
						dbgSlots, dbgNonNull, dbgWithInfo, dbgAdded, dbgLocalFound ? 1 : 0,
						detectedBuild,
						(unsigned)(World ? World - ModuleBase : 0),
						(unsigned long long)pWorld,
						(unsigned long long)pLocalPlayer,
						(unsigned long long)ReplayInterface,
						(unsigned)(pPedInterface ? M_base::mem::Read<uint32_t>((uintptr_t)pPedInterface + 0x108) : 0));
					CheatLog(dm);

					if (!dbgLocalFound)
					{
						static DWORD lastWarn = 0;
						if (nowDbg - lastWarn > 8000)
						{
							lastWarn = nowDbg;
							CheatLog("UYARI: yerel oyuncu cozulemedi - build tablosunda World/Camera yanlis");
						}
					}
				}
			}

			{
				std::vector<VehicleInfo> localVehicles;
				if (pReplayInterface) {
					CVehicleInterface* pVehicleInterface = pReplayInterface->VehicleInterface();
					if (pVehicleInterface) {
						CVehicleList* pVehicles = pVehicleInterface->VehicleList();
						if (pVehicles) {
							uint64_t vehicleCount = pVehicleInterface->VehicleMaximum();
							localVehicles.reserve(vehicleCount < 256 ? vehicleCount : 256);
							for (size_t i = 0; i < vehicleCount && i < 256; i++) {
								CVehicle* Vehicle = pVehicles->Vehicle(i);
								if (!Vehicle) continue;

								VehicleInfo CurrentVehicle;
								CurrentVehicle.Vehicle = Vehicle;
								CurrentVehicle.ModelInfo = Vehicle->GetModelInfo();
								CurrentVehicle.iIndex = i;
								CurrentVehicle.Cordinates = Vehicle->GetCoordinate();
								CurrentVehicle.Distance = localpos.DistTo(CurrentVehicle.Cordinates);
								CurrentVehicle.Health = Vehicle->GetHealth();
								CurrentVehicle.LockState = Vehicle->Is_Locked((uint64_t)Vehicle);
								CurrentVehicle.Driver = Vehicle->Has_Driver((uint64_t)Vehicle);
								CurrentVehicle.randomId = i;

								if (CurrentVehicle.ModelInfo) {
									CurrentVehicle.Name = M_base::mem::ReadProcessMemoryString(CurrentVehicle.ModelInfo + 0x298, 24);
									if (CurrentVehicle.Name.size() > 24)
										continue;
								}
								else {
									CurrentVehicle.Name = "Unknown_Vehicle";
								}
								localVehicles.push_back(std::move(CurrentVehicle));
							}
						}
					}
				}
				LockLists2.lock();
				VehicleList.swap(localVehicles);
				LockLists2.unlock();
			}

			LockLists.unlock();
			return true;
		}

		if (loop4 > 10)
		{
			loop4 = 0;
			int validEntities = 0;
			LockLists.lock();
			for (const auto& CurrentEntity : EntityList)
			{
				if (CurrentEntity.StaticInfo.Ped && CurrentEntity.StaticInfo.NetId != -1)
					validEntities++;
			}
			if (validEntities >= 70) {
				RefreshThreshold = 700;
				RefreshThreshold2 = 120;
			}
			else if (validEntities >= 40) {
				RefreshThreshold = 400;
				RefreshThreshold2 = 70;
			}
			else if (validEntities >= 20) {
				RefreshThreshold = 200;
				RefreshThreshold2 = 40;
			}
			else if (validEntities >= 11) {
				RefreshThreshold = 150;
				RefreshThreshold2 = 25;
			}
			else {
				RefreshThreshold = 100;
				RefreshThreshold2 = 20;
			}
			if (LastValidEntities - validEntities >= 10) {
				loop1 = RefreshThreshold;
				loop3 = RefreshThreshold2;
			}
			LastValidEntities = validEntities;
			LockLists.unlock();
		}

		if (loop5 > 30)
		{
			auto localplayer = C_Five.GetLocalPlayerInfo();
			auto localpos = localplayer.WorldPos;
			loop5 = 0;
			LockLists2.lock();
			for (auto& CurrentVeh : VehicleList)
			{
				auto Vehicle = CurrentVeh.Vehicle;
				CurrentVeh.Cordinates = Vehicle->GetCoordinate();
				CurrentVeh.Distance = localpos.DistTo(CurrentVeh.Cordinates);
				CurrentVeh.Health = M_base::mem::Read<float>(Vehicle + 0x280);
			}
			LockLists2.unlock();
			LockLists.lock();
			for (auto& CurrentEntity : EntityList)
			{
				CurrentEntity.Distance = localpos.DistTo(CurrentEntity.Cordinates);
			}
			LockLists.unlock();
			return false;
		}

		if (loop3 > RefreshThreshold2)
		{
			loop3 = 0;
			LockLists.lock();
			for (auto& CurrentEntity : EntityList) {
				CPed* Ped = CurrentEntity.StaticInfo.Ped;
				Vector3D HVEC = GetBonePosVec3(CurrentEntity, SKEL_Head);
				Vector3D CVEC = GetBonePosVec3(CurrentEntity, SKEL_Spine3);
				bool t = DeadCheck(CurrentEntity, HVEC, CVEC);
				if (g_Options.ESP.ArmorBar || g_Options.ESP.HealthBar)
				{
					const float realMax = (float)Ped->GetMaxHealth();
					CurrentEntity.MaxHealth = (realMax > 1.f && realMax < 5000.f) ? (int)realMax : 100;

					const int keyId = CurrentEntity.StaticInfo.NetId
						? CurrentEntity.StaticInfo.NetId
						: (0x40000000 + CurrentEntity.StaticInfo.iIndex);

					ResolveBars(keyId, Ped->GetHealth(), Ped->GetArmor(), t, CurrentEntity.Health, CurrentEntity.Armor,
						CurrentEntity.MaxHealth, realMax);
				}
				CurrentEntity.Cordinates = Ped->GetCoordinate();
				bool is_invisible = M_base::mem::Read<BYTE>(Ped + 0x2C) == 0x1;
				CurrentEntity.Visible = Ped->IsVisible() || is_invisible;
			}
			LockLists.unlock();
			return false;
		}

		if (loop2 > 0)
		{
			loop2 = 0;
			bool needSkeleton = g_Options.ESP.Skeleton;
			CacheW2S();

			if (!pLocalPlayer && pPedInterface)
				pLocalPlayer = (CPed*)ResolveLocalPlayerPed();

			LockLists.lock();
			for (auto& CurrentEntity : EntityList) {
				CPed* Ped = CurrentEntity.StaticInfo.Ped;
				if (!Ped) continue;
				CurrentEntity.Cordinates = Ped->GetCoordinate();
				CurrentEntity.PedLocation = WorldToScreenC(CurrentEntity.Cordinates);
				Vector3D HeadVEC = GetBonePosVec3(CurrentEntity, SKEL_Head);
				Vector3D LeftfootVEC = GetBonePosVec3(CurrentEntity, SKEL_L_Foot);
				Vector3D RightfootVEC = GetBonePosVec3(CurrentEntity, SKEL_R_Foot);

				Vector3D NeckVEC = GetBonePosVec3(CurrentEntity, SKEL_Neck_1);
				Vector3D ChestVEC = GetBonePosVec3(CurrentEntity, SKEL_Spine3);

				const Vector3D root = CurrentEntity.Cordinates;
				auto badBone = [&](const Vector3D& v) {
					if (!(v.x == v.x && v.y == v.y && v.z == v.z))
						return true;
					const float dx = v.x - root.x;
					const float dy = v.y - root.y;
					const float dz = v.z - root.z;
					return (dx * dx + dy * dy + dz * dz) > 9.0f;
					};

				if (badBone(HeadVEC))
					HeadVEC = GetBone(CurrentEntity, 0);
				if (badBone(HeadVEC))
					HeadVEC = root + Vector3D(0.f, 0.f, 0.9f);
				if (badBone(ChestVEC))
					ChestVEC = HeadVEC - Vector3D(0.f, 0.f, 0.45f);
				if (badBone(NeckVEC))
					NeckVEC = HeadVEC - Vector3D(0.f, 0.f, 0.15f);
				if (badBone(LeftfootVEC))
					LeftfootVEC = root;
				if (badBone(RightfootVEC))
					RightfootVEC = root;

				const float lerpFactor = 0.6f;
				auto LerpVec3 = [](const Vector3D& prev, const Vector3D& curr, float t) -> Vector3D {
					return Vector3D(
						prev.x + (curr.x - prev.x) * t,
						prev.y + (curr.y - prev.y) * t,
						prev.z + (curr.z - prev.z) * t
					);
					};

				if (CurrentEntity.HasPrevBones) {
					CurrentEntity.HeadVEC = LerpVec3(CurrentEntity.PrevHeadVEC, HeadVEC, lerpFactor);
					CurrentEntity.NeckVEC = LerpVec3(CurrentEntity.PrevNeckVEC, NeckVEC, lerpFactor);
					CurrentEntity.LeftFootVEC = LerpVec3(CurrentEntity.PrevL_FootVEC, LeftfootVEC, lerpFactor);
					CurrentEntity.RightFootVEC = LerpVec3(CurrentEntity.PrevR_FootVEC, RightfootVEC, lerpFactor);
				}
				else {
					CurrentEntity.HeadVEC = HeadVEC;
					CurrentEntity.NeckVEC = NeckVEC;
					CurrentEntity.LeftFootVEC = LeftfootVEC;
					CurrentEntity.RightFootVEC = RightfootVEC;
				}

				CurrentEntity.PrevHeadVEC = HeadVEC;
				CurrentEntity.PrevNeckVEC = NeckVEC;
				CurrentEntity.PrevL_FootVEC = LeftfootVEC;
				CurrentEntity.PrevR_FootVEC = RightfootVEC;
				CurrentEntity.HasPrevBones = true;

				CurrentEntity.ChestVEC = ChestVEC;
				CurrentEntity.HeadPos = WorldToScreenC(CurrentEntity.HeadVEC);
				CurrentEntity.LeftFootPos = WorldToScreenC(CurrentEntity.LeftFootVEC);
				CurrentEntity.RightFootPos = WorldToScreenC(CurrentEntity.RightFootVEC);
				CurrentEntity.NeckPos = WorldToScreenC(CurrentEntity.NeckVEC);
				CurrentEntity.ChestPos = WorldToScreenC(ChestVEC);

				if (needSkeleton) {
					Vector3D pelvisRaw = GetBonePosVec3(CurrentEntity, SKEL_Pelvis);
					if (CurrentEntity.HasPrevBones && CurrentEntity.PrevPelvisVEC.x != 0) {
						CurrentEntity.PelvisVEC = LerpVec3(CurrentEntity.PrevPelvisVEC, pelvisRaw, lerpFactor);
					}
					else {
						CurrentEntity.PelvisVEC = pelvisRaw;
					}
					CurrentEntity.PrevPelvisVEC = pelvisRaw;

					CurrentEntity.L_UpperArmVEC = GetBonePosVec3(CurrentEntity, SKEL_L_UpperArm);
					CurrentEntity.L_ForearmVEC = GetBonePosVec3(CurrentEntity, SKEL_L_Forearm);
					CurrentEntity.L_HandVEC = GetBonePosVec3(CurrentEntity, SKEL_L_Hand);
					CurrentEntity.R_UpperArmVEC = GetBonePosVec3(CurrentEntity, SKEL_R_UpperArm);
					CurrentEntity.R_ForearmVEC = GetBonePosVec3(CurrentEntity, SKEL_R_Forearm);
					CurrentEntity.R_HandVEC = GetBonePosVec3(CurrentEntity, SKEL_R_Hand);
					CurrentEntity.L_ThighVEC = GetBonePosVec3(CurrentEntity, SKEL_L_Thigh);
					CurrentEntity.L_CalfVEC = GetBonePosVec3(CurrentEntity, SKEL_L_Calf);
					CurrentEntity.R_ThighVEC = GetBonePosVec3(CurrentEntity, SKEL_R_Thigh);
					CurrentEntity.R_CalfVEC = GetBonePosVec3(CurrentEntity, SKEL_R_Calf);
				}

				CurrentEntity.StaticInfo.bIsLocalPlayer = (Ped == pLocalPlayer);
				if (CurrentEntity.StaticInfo.bIsLocalPlayer) {
					LocalPlayerInfo.WorldPos = CurrentEntity.Cordinates;
					LocalPlayerInfo.ScreenPos = WorldToScreenC(CurrentEntity.Cordinates);
				}
			}
			LockLists.unlock();
			return false;
		}
		return false;
	}

	Vector3D CFiveFramework::GetClosestHitBox(Entity Ped)
	{
		if (!pCamGameplayDirector)
			return Ped.HeadVEC;

		auto FollowPedCamera = pCamGameplayDirector->GetFollowPedCamera();
		if (!FollowPedCamera)
			return Ped.HeadVEC;

		Vector3D CrossPos = FollowPedCamera->GetCrosshairPosition();
		ImVec2 CrosshairScr = WorldToScreen2(CrossPos);

		Vector3D ClosestBone = { 0, 0, 0 };
		float ClosestDistance = FLT_MAX;

		struct BoneData {
			Vector3D worldPos;
			unsigned int boneMask;
		};

		BoneData bones[] = {
			{ Ped.HeadVEC, SKEL_Head },
			{ Ped.NeckVEC, SKEL_Neck_1 },
			{ Ped.ChestVEC, SKEL_Spine3 },
			{ Ped.LeftFootVEC, SKEL_L_Foot },
			{ Ped.RightFootVEC, SKEL_R_Foot },
			{ GetBonePosVec3(Ped, SKEL_Pelvis), SKEL_Pelvis },
			{ GetBonePosVec3(Ped, SKEL_Spine_Root), SKEL_Spine_Root },
			{ GetBonePosVec3(Ped, SKEL_Spine0), SKEL_Spine0 },
			{ GetBonePosVec3(Ped, SKEL_Spine1), SKEL_Spine1 },
			{ GetBonePosVec3(Ped, SKEL_Spine2), SKEL_Spine2 },
			{ GetBonePosVec3(Ped, SKEL_L_Clavicle), SKEL_L_Clavicle },
			{ GetBonePosVec3(Ped, SKEL_R_Clavicle), SKEL_R_Clavicle },
			{ GetBonePosVec3(Ped, SKEL_L_UpperArm), SKEL_L_UpperArm },
			{ GetBonePosVec3(Ped, SKEL_R_UpperArm), SKEL_R_UpperArm },
			{ GetBonePosVec3(Ped, SKEL_L_Forearm), SKEL_L_Forearm },
			{ GetBonePosVec3(Ped, SKEL_R_Forearm), SKEL_R_Forearm },
			{ GetBonePosVec3(Ped, SKEL_L_Hand), SKEL_L_Hand },
			{ GetBonePosVec3(Ped, SKEL_R_Hand), SKEL_R_Hand },
			{ GetBonePosVec3(Ped, SKEL_L_Thigh), SKEL_L_Thigh },
			{ GetBonePosVec3(Ped, SKEL_R_Thigh), SKEL_R_Thigh },
			{ GetBonePosVec3(Ped, SKEL_L_Calf), SKEL_L_Calf },
			{ GetBonePosVec3(Ped, SKEL_R_Calf), SKEL_R_Calf },
			{ GetBonePosVec3(Ped, SKEL_L_Toe0), SKEL_L_Toe0 },
			{ GetBonePosVec3(Ped, SKEL_R_Toe0), SKEL_R_Toe0 },
			{ GetBonePosVec3(Ped, SKEL_L_Finger00), SKEL_L_Finger00 },
			{ GetBonePosVec3(Ped, SKEL_L_Finger01), SKEL_L_Finger01 },
			{ GetBonePosVec3(Ped, SKEL_L_Finger02), SKEL_L_Finger02 },
			{ GetBonePosVec3(Ped, SKEL_L_Finger10), SKEL_L_Finger10 },
			{ GetBonePosVec3(Ped, SKEL_L_Finger11), SKEL_L_Finger11 },
			{ GetBonePosVec3(Ped, SKEL_L_Finger12), SKEL_L_Finger12 },
			{ GetBonePosVec3(Ped, SKEL_L_Finger20), SKEL_L_Finger20 },
			{ GetBonePosVec3(Ped, SKEL_L_Finger21), SKEL_L_Finger21 },
			{ GetBonePosVec3(Ped, SKEL_L_Finger22), SKEL_L_Finger22 },
			{ GetBonePosVec3(Ped, SKEL_L_Finger30), SKEL_L_Finger30 },
			{ GetBonePosVec3(Ped, SKEL_L_Finger31), SKEL_L_Finger31 },
			{ GetBonePosVec3(Ped, SKEL_L_Finger32), SKEL_L_Finger32 },
			{ GetBonePosVec3(Ped, SKEL_L_Finger40), SKEL_L_Finger40 },
			{ GetBonePosVec3(Ped, SKEL_L_Finger41), SKEL_L_Finger41 },
			{ GetBonePosVec3(Ped, SKEL_L_Finger42), SKEL_L_Finger42 },
			{ GetBonePosVec3(Ped, SKEL_R_Finger00), SKEL_R_Finger00 },
			{ GetBonePosVec3(Ped, SKEL_R_Finger01), SKEL_R_Finger01 },
			{ GetBonePosVec3(Ped, SKEL_R_Finger02), SKEL_R_Finger02 },
			{ GetBonePosVec3(Ped, SKEL_R_Finger10), SKEL_R_Finger10 },
			{ GetBonePosVec3(Ped, SKEL_R_Finger11), SKEL_R_Finger11 },
			{ GetBonePosVec3(Ped, SKEL_R_Finger12), SKEL_R_Finger12 },
			{ GetBonePosVec3(Ped, SKEL_R_Finger20), SKEL_R_Finger20 },
			{ GetBonePosVec3(Ped, SKEL_R_Finger21), SKEL_R_Finger21 },
			{ GetBonePosVec3(Ped, SKEL_R_Finger22), SKEL_R_Finger22 },
			{ GetBonePosVec3(Ped, SKEL_R_Finger30), SKEL_R_Finger30 },
			{ GetBonePosVec3(Ped, SKEL_R_Finger31), SKEL_R_Finger31 },
			{ GetBonePosVec3(Ped, SKEL_R_Finger32), SKEL_R_Finger32 },
			{ GetBonePosVec3(Ped, SKEL_R_Finger40), SKEL_R_Finger40 },
			{ GetBonePosVec3(Ped, SKEL_R_Finger41), SKEL_R_Finger41 },
			{ GetBonePosVec3(Ped, SKEL_R_Finger42), SKEL_R_Finger42 },
			{ GetBonePosVec3(Ped, MH_L_Elbow), MH_L_Elbow },
			{ GetBonePosVec3(Ped, MH_R_Elbow), MH_R_Elbow },
			{ GetBonePosVec3(Ped, MH_L_Knee), MH_L_Knee },
			{ GetBonePosVec3(Ped, MH_R_Knee), MH_R_Knee },
			{ GetBonePosVec3(Ped, RB_L_ThighRoll), RB_L_ThighRoll },
			{ GetBonePosVec3(Ped, RB_R_ThighRoll), RB_R_ThighRoll },
			{ GetBonePosVec3(Ped, RB_L_ForeArmRoll), RB_L_ForeArmRoll },
			{ GetBonePosVec3(Ped, RB_R_ForeArmRoll), RB_R_ForeArmRoll },
			{ GetBonePosVec3(Ped, RB_L_ArmRoll), RB_L_ArmRoll },
			{ GetBonePosVec3(Ped, RB_R_ArmRoll), RB_R_ArmRoll },
			{ GetBonePosVec3(Ped, IK_L_Foot), IK_L_Foot },
			{ GetBonePosVec3(Ped, IK_R_Foot), IK_R_Foot },
			{ GetBonePosVec3(Ped, IK_L_Hand), IK_L_Hand },
			{ GetBonePosVec3(Ped, IK_R_Hand), IK_R_Hand },
			{ GetBonePosVec3(Ped, IK_Head), IK_Head },
			{ GetBonePosVec3(Ped, IK_Root), IK_Root },
			{ GetBonePosVec3(Ped, PH_L_Foot), PH_L_Foot },
			{ GetBonePosVec3(Ped, PH_R_Foot), PH_R_Foot },
			{ GetBonePosVec3(Ped, PH_L_Hand), PH_L_Hand },
			{ GetBonePosVec3(Ped, PH_R_Hand), PH_R_Hand },
			{ GetBonePosVec3(Ped, RB_Neck_1), RB_Neck_1 },
			{ GetBonePosVec3(Ped, FACIAL_facialRoot), FACIAL_facialRoot },
			{ GetBonePosVec3(Ped, FB_L_Brow_Out_000), FB_L_Brow_Out_000 },
			{ GetBonePosVec3(Ped, FB_R_Brow_Out_000), FB_R_Brow_Out_000 },
			{ GetBonePosVec3(Ped, FB_Brow_Centre_000), FB_Brow_Centre_000 },
			{ GetBonePosVec3(Ped, FB_L_Eye_000), FB_L_Eye_000 },
			{ GetBonePosVec3(Ped, FB_R_Eye_000), FB_R_Eye_000 },
			{ GetBonePosVec3(Ped, FB_L_CheekBone_000), FB_L_CheekBone_000 },
			{ GetBonePosVec3(Ped, FB_R_CheekBone_000), FB_R_CheekBone_000 },
			{ GetBonePosVec3(Ped, FB_Jaw_000), FB_Jaw_000 },
			{ GetBonePosVec3(Ped, FB_UpperLipRoot_000), FB_UpperLipRoot_000 },
			{ GetBonePosVec3(Ped, FB_UpperLip_000), FB_UpperLip_000 },
			{ GetBonePosVec3(Ped, FB_LowerLipRoot_000), FB_LowerLipRoot_000 },
			{ GetBonePosVec3(Ped, FB_LowerLip_000), FB_LowerLip_000 },
			{ GetBonePosVec3(Ped, FB_L_Lip_Top_000), FB_L_Lip_Top_000 },
			{ GetBonePosVec3(Ped, FB_R_Lip_Top_000), FB_R_Lip_Top_000 },
			{ GetBonePosVec3(Ped, FB_L_Lip_Bot_000), FB_L_Lip_Bot_000 },
			{ GetBonePosVec3(Ped, FB_R_Lip_Bot_000), FB_R_Lip_Bot_000 },
			{ GetBonePosVec3(Ped, FB_L_Lip_Corner_000), FB_L_Lip_Corner_000 },
			{ GetBonePosVec3(Ped, FB_R_Lip_Corner_000), FB_R_Lip_Corner_000 },
			{ GetBonePosVec3(Ped, FB_Tongue_000), FB_Tongue_000 }
		};

		for (const auto& bone : bones)
		{
			if (bone.worldPos.x == 0 && bone.worldPos.y == 0 && bone.worldPos.z == 0)
				continue;

			ImVec2 boneScr = WorldToScreen(bone.worldPos);
			if (boneScr.x <= 0 || boneScr.y <= 0)
				continue;

			float distance = CalcDist(CrosshairScr, boneScr);
			if (distance < ClosestDistance)
			{
				ClosestDistance = distance;
				ClosestBone = bone.worldPos;
			}
		}

		if (ClosestBone.x == 0 && ClosestBone.y == 0 && ClosestBone.z == 0)
		{
			ClosestBone = Ped.HeadVEC;
		}

		return ClosestBone;
	}


	bool CFiveFramework::FindClosestEntity(float Fov, int MaxDistance, bool vischeck, Entity* Output, bool ignoreDead, bool ignoreInvisible, bool ignoreFriends, bool ignoreNPC)
	{
		Entity Closest;
		float ClosestScreenDistance = FLT_MAX;
		bool Found = false;
		auto localplayer = C_Five.GetLocalPlayerInfo();

		Vector3D localPlayerPos = localplayer.WorldPos;

		ImVec2 Center(ImGui::GetIO().DisplaySize.x * 0.5f, ImGui::GetIO().DisplaySize.y * 0.5f);
		float displayW = ImGui::GetIO().DisplaySize.x;
		float displayH = ImGui::GetIO().DisplaySize.y;

		LockLists.lock();
		for (const Entity& Current : EntityList)
		{
			try {
				if (Current.StaticInfo.bIsLocalPlayer)
					continue;

				if (ignoreDead && Current.Dead)
					continue;

				if (ignoreFriends && Current.IsFriend)
					continue;

				if (ignoreNPC && Current.StaticInfo.bIsNPC)
					continue;

				if (ignoreInvisible && !Current.Visible)
					continue;

				if (vischeck && !Current.Visible)
					continue;

				float WorldDistance = Current.Cordinates.DistTo(localPlayerPos);

				if (WorldDistance > MaxDistance)
					continue;

				ImVec2 HeadScreen = WorldToScreen(Current.HeadVEC);

				if (HeadScreen.x <= 0 || HeadScreen.y <= 0 ||
					HeadScreen.x >= displayW || HeadScreen.y >= displayH)
					continue;

				float QuickScreenDistance = ImVec2Distance(HeadScreen, Center);

				if (QuickScreenDistance > Fov * 2.0f)
					continue;

				Vector3D ClosestBone = GetClosestHitBox(Current);
				ImVec2 ClosestBoneScreen = WorldToScreen(ClosestBone);

				if (ClosestBoneScreen.x <= 0 || ClosestBoneScreen.y <= 0 ||
					ClosestBoneScreen.x >= displayW || ClosestBoneScreen.y >= displayH)
					continue;

				float ScreenDistance = ImVec2Distance(ClosestBoneScreen, Center);

				if (ScreenDistance > Fov)
					continue;

				if (ScreenDistance < ClosestScreenDistance)
				{
					ClosestScreenDistance = ScreenDistance;
					Closest = Current;
					Found = true;
				}
			}
			catch (...) {
				continue;
			}
		}
		LockLists.unlock();

		if (Found)
			*Output = Closest;

		return Found;
	}

	Vector3D CFiveFramework::GetBone(Entity Ped, int Bone)
	{
		uintptr_t ped = reinterpret_cast<uintptr_t>(Ped.StaticInfo.Ped);
		if (!Ped.StaticInfo.Ped || !BoneManager)
			return Vector3D(0, 0, 0);

		Matrix4x4 matrix = M_base::mem::Read<Matrix4x4>(ped + 0x60);

		if (Bone < 0)
			return Vector3D(0, 0, 0);

		// BoneManager build'e gore 0x410 (yeni) / 0x430 (eski).
		// Dizi 0x10 aralikli: 0 = Head, 1 = Neck, 2 = Chest.
		Vector3D bone = M_base::mem::Read<Vector3D>(ped + BoneManager + 0x10 * Bone);

		float x = bone.x * matrix._11 + bone.y * matrix._21 + bone.z * matrix._31 + matrix._41;
		float y = bone.x * matrix._12 + bone.y * matrix._22 + bone.z * matrix._32 + matrix._42;
		float z = bone.x * matrix._13 + bone.y * matrix._23 + bone.z * matrix._33 + matrix._43;
		return Vector3D(x, y, z);
	}


	Vector3D GetBonePosByInstFragAndID(uint64_t crSkeletonData, unsigned int BoneID)
	{
		Matrix4x4 v4 = M_base::mem::Read<Matrix4x4>(M_base::mem::Read<uint64_t>(crSkeletonData + 0x8));
		Matrix4x4 Result = M_base::mem::Read<Matrix4x4>(M_base::mem::Read<uint64_t>(crSkeletonData + 0x18) + (BoneID << 6));

		Vector3D vec1(v4._11, v4._12, v4._13);
		Vector3D vec2(v4._21, v4._22, v4._23);
		Vector3D vec3(v4._31, v4._32, v4._33);
		Vector3D vec4(v4._41, v4._42, v4._43);
		Vector3D vec5(Result._41, Result._42, Result._43);

		return Vector3D(
			vec1.x * vec5.x + vec4.x + vec2.x * vec5.y + vec3.x * vec5.z,
			vec1.y * vec5.x + vec4.y + vec2.y * vec5.y + vec3.y * vec5.z,
			vec1.z * vec5.x + vec4.z + vec2.z * vec5.y + vec3.z * vec5.z
		);
	}

	Vector3D CFiveFramework::GetBonePosVec3(Entity Ped, unsigned int Mask)
	{
		uint64_t FragInstNMGta = M_base::mem::Read<uint64_t>(Ped.StaticInfo.Ped + FragInsNmGTA);
		if (FragInstNMGta)
		{
			Ped.StaticInfo.crSkeletonData = M_base::mem::Read<uint64_t>(M_base::mem::Read<uint64_t>(FragInstNMGta + 0x68) + 0x178);

			auto it = Ped.StaticInfo.MaskToBoneId.find(Mask);
			if (it == Ped.StaticInfo.MaskToBoneId.end())
			{
				unsigned int BoneId = 0;
				if (GetPedBoneIndex(Ped, Mask, BoneId))
				{
					if (BoneId)
					{
						Ped.StaticInfo.MaskToBoneId[Mask] = BoneId;
						return GetBonePosByInstFragAndID(Ped.StaticInfo.crSkeletonData, BoneId);
					}
				}
			}
			else
			{
				return GetBonePosByInstFragAndID(Ped.StaticInfo.crSkeletonData, it->second);
			}
		}

		return Vector3D(0, 0, 0);
	}

	bool CFiveFramework::GetPedBoneIndex(Entity Ped, unsigned int Mask, unsigned int& newIdx)
	{
		uint64_t crSkeletonData = M_base::mem::Read<uint64_t>(Ped.StaticInfo.crSkeletonData);

		if (M_base::mem::Read<int16_t>(crSkeletonData + 0x1A))
		{
			uint16_t v1 = M_base::mem::Read<uint16_t>(crSkeletonData + 0x18);
			if (v1)
			{
				int64_t v2 = M_base::mem::Read<int64_t>(crSkeletonData + 0x10);
				int Count = 0;
				for (int64_t i = M_base::mem::Read<int64_t>(v2 + 0x8 * (Mask % v1)); ; i = M_base::mem::Read<int64_t>(i + 0x8))
				{
					Count++;
					if (!i || i >= 0xCCCCCCCCCCCCCC || Count > 3)
						return false;

					int v5 = M_base::mem::Read<int>(i);
					if (Mask == v5)
					{
						int v6 = M_base::mem::Read<int>(i + 0x4);
						newIdx = v6;
						return true;
					}
				}
			}
		}
		else if (Mask < M_base::mem::Read<uint64_t>(crSkeletonData + 0x5E))
		{
			newIdx = Mask;
			return true;
		}

		return false;
	}

	void CFiveFramework::CameraMove(Vector3D WorldPosition, int SmoothHorizontal, int SmoothVertical)
	{
		auto FollowPedCamera = pCamGameplayDirector ? pCamGameplayDirector->GetFollowPedCamera() : nullptr;
		if (!FollowPedCamera)
			return;

		Vector3D crosspos = FollowPedCamera->GetCrosshairPosition();
		Vector3D ViewAngles = FollowPedCamera->GetViewAngles();

		Vector3D Direction = WorldPosition - crosspos;
		float Distance = Direction.Length();
		if (Distance < 0.001f)
			return;

		Vector3D AimAngles = { Direction.x / Distance, Direction.y / Distance, Direction.z / Distance };

		Vector3D CamDelta = AimAngles - ViewAngles;
		Vector3D FinalAngles = ViewAngles;

		if (SmoothHorizontal > 0) {
			FinalAngles.x += CamDelta.x / (float)SmoothHorizontal;
			FinalAngles.y += CamDelta.y / (float)SmoothHorizontal;
		}
		else {
			FinalAngles.x += CamDelta.x;
			FinalAngles.y += CamDelta.y;
		}

		if (SmoothVertical > 0) {
			FinalAngles.z += CamDelta.z / (float)SmoothVertical;
		}
		else {
			FinalAngles.z += CamDelta.z;
		}

		FollowPedCamera->SetViewAngles(FinalAngles);
		FollowPedCamera->SetThirdpersonViewAngles(FinalAngles);
	}

	int getPt(int n1, int n2, float perc) {
		return n1 + static_cast<int>((n2 - n1) * perc);
	}

	int getRnd(int min, int max) {
		return (rand() % (max - min)) + min;
	}

	Vector3D CFiveFramework::GetPt(Vector3D A, Vector3D B, float t) {
		return {
			A.x + t * (B.x - A.x),
			A.y + t * (B.y - A.y),
			A.z + t * (B.z - A.z)
		};
	}

	void CFiveFramework::HumanizedAim(Vector3D WorldPosition)
	{
		auto FollowPedCamera = pCamGameplayDirector->GetFollowPedCamera();

		Vector3D crosspos = FollowPedCamera->GetCrosshairPosition();
		Vector3D ViewAngles = FollowPedCamera->GetViewAngles();

		Vector3D Direction = WorldPosition - crosspos;
		float Distance = Direction.Length();

		Vector3D AimAngles = { Direction.x / Distance, Direction.y / Distance, Direction.z / Distance };
		Vector3D CamDelta = AimAngles - ViewAngles;

		Vector3D PInicial = ViewAngles;
		Vector3D PMedio1 = PInicial + (CamDelta * getRnd(0.2f, 0.4f));
		Vector3D PMedio2 = PInicial + (CamDelta * getRnd(0.5f, 0.8f));
		Vector3D PFinal = PInicial + CamDelta;

		float AimbotFixZ = ViewAngles.z - FollowPedCamera->GetThirdpersonViewAngles().z;

		for (float t = 0.0f; t <= 1.01f; t += 0.01f) {
			float easedT = t * t * (3 - 2 * t);

			Vector3D XA = GetPt(PInicial, PMedio1, easedT);
			Vector3D XB = GetPt(PMedio1, PMedio2, easedT);
			Vector3D XC = GetPt(PMedio2, PFinal, easedT);

			Vector3D XM = GetPt(XA, XB, easedT);
			Vector3D XN = GetPt(XB, XC, easedT);

			Vector3D TargetAngles = GetPt(XM, XN, easedT);

			Vector3D ThirdPersonAngles = TargetAngles;
			ThirdPersonAngles.z -= AimbotFixZ;

			FollowPedCamera->SetThirdpersonViewAngles(ThirdPersonAngles);
			FollowPedCamera->SetViewAngles(TargetAngles);

		}
	}

	void CFiveFramework::TeleportFunc(uintptr_t Object, uintptr_t Navigation, uintptr_t ModelInfo, Vector3D Position, Vector3D VisualPosition, bool Stop)
	{
		float BackupMagic = 0.f;
		if (Stop)
		{
			BackupMagic = M_base::mem::Read<float>(ModelInfo + 0x2C);
			M_base::mem::WriteMemory(ModelInfo + 0x2C, 0.f);
		}

		int hopDelay = g_Options.Exploit.tpHopDelay;
		if (hopDelay > 0 && Object && Navigation)
		{
			Vector3D cur = M_base::mem::Read<Vector3D>(Object + 0x90);
			float dx = Position.x - cur.x, dy = Position.y - cur.y, dz = Position.z - cur.z;
			float dist = sqrtf(dx * dx + dy * dy + dz * dz);
			const float HOP = 35.f;
			if (dist > HOP && dist < 20000.f)
			{
				int steps = (int)(dist / HOP);
				if (steps > 16) steps = 16;
				for (int i = 1; i <= steps; i++)
				{
					float t = (float)i / (float)(steps + 1);
					Vector3D hop(cur.x + dx * t, cur.y + dy * t, cur.z + dz * t);
					M_base::mem::WriteMemory(Object + 0x90, hop);
					M_base::mem::WriteMemory(Navigation + 0x50, hop);
					std::this_thread::sleep_for(std::chrono::milliseconds(hopDelay > 2000 ? 2000 : hopDelay));
				}
			}
		}

		M_base::mem::WriteMemory(Object + 0x90, VisualPosition);
		M_base::mem::WriteMemory(Navigation + 0x50, Position);

		if (Stop)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(40));
			M_base::mem::WriteMemory(ModelInfo + 0x2C, BackupMagic);
		}
	}

	nlohmann::json previousServerInfo = nlohmann::json();

	static const std::pair<const char*, const char*> kACPatterns[] = {
{ "felox", "FeloxAC" },
		{ "waveshield", "WaveShield" },{ "wave_shield", "WaveShield" },{ "wave-shield", "WaveShield" },
		{ "fiveguard", "FiveGuard" },{ "five_guard", "FiveGuard" },{ "five-guard", "FiveGuard" },
		{ "0t_ac", "0T_AC" },{ "ot_ac", "0T_AC" },{ "0t-ac", "0T_AC" },
		{ "0tick", "0tick" },
		{ "anti-cheat", "AntiCheat" },{ "anticheat", "AntiCheat" },
		{ "guidac", "GuidAC" },{ "guid_ac", "GuidAC" },
		{ "sniffac", "SniffAC" },{ "sniff_ac", "SniffAC" },
		{ "electronac", "ElectronAC" },{ "electron_ac", "ElectronAC" },
		{ "finiac", "FiniAC" },{ "fini_ac", "FiniAC" },
		{ "reaper", "Reaper" },
		{ "ec_ac", "EagleAC" },{ "eagleac", "EagleAC" },{ "eagle-ac", "EagleAC" },
		{ "fyac", "FYAC" },{ "fy_ac", "FYAC" },
		{ "warden", "WardenAC" },
		{ "vanguard", "VanguardAC" },
	};

	static std::vector<std::string> DetectServerACs(const nlohmann::json& info)
	{
		std::vector<std::string> out;
		try
		{
			if (!info.contains("resources") || !info["resources"].is_array())
				return out;
			for (auto& r : info["resources"])
			{
				if (!r.is_string())
					continue;
				std::string n = r.get<std::string>();
				for (char& c : n) c = (char)std::tolower((unsigned char)c);
				for (auto& pat : kACPatterns)
				{
					if (n.find(pat.first) != std::string::npos &&
						std::find(out.begin(), out.end(), pat.second) == out.end())
					{
						out.push_back(pat.second);
						if (out.size() >= 4)
							return out;
					}
				}
			}
		}
		catch (const std::exception& e) { CheatLog(("[EXC] AC taramasi: " + std::string(e.what())).c_str()); }
		catch (...) { CheatLog("[EXC] AC taramasi (bilinmeyen)"); }
		return out;
	}

	std::vector<std::string> CFiveFramework::GetServerACs()
	{
		std::lock_guard<std::mutex> lock(AcMutex);
		return ServerACs;
	}

	bool CFiveFramework::ServerACReady()
	{
		std::lock_guard<std::mutex> lock(AcMutex);
		return ServerACFetched;
	}

	nlohmann::json CFiveFramework::GetServerInfo()
	{
		if (!ServerIp.empty())
		{
			std::string RawServerInfo = M_base::Misc::DownloadServerInfo(M_base::Misc::String2WString(ServerIp), std::atoi(ServerPort.c_str()));

			if (RawServerInfo.empty())
			{
				return previousServerInfo;
			}

			try
			{
				nlohmann::json parsedData = nlohmann::json::parse(RawServerInfo);
				previousServerInfo = parsedData;
				return parsedData;
			}
			catch (const nlohmann::json::parse_error& ex)
			{
			}
		}

		return previousServerInfo.empty() ? nlohmann::json() : previousServerInfo;
	}

	void CFiveFramework::UpdateNamesThread()
	{
		while (!g_Options.General.ShutDown)
		{
			if (RefreshServerAddress())
			{
				PlayerIdToName.clear();
				PlayerIdToDiscord.clear();
				PlayerIdToSteam.clear();
				PlayerNameToDiscord.clear();
				PlayerNameToSteam.clear();
				std::lock_guard<std::mutex> lock(AcMutex);
				ServerACs.clear();
				ServerACFetched = false;
			}

			try
			{
				PlayersInfo = GetServerInfo();

				for (const auto& Player : PlayersInfo)
				{
					int pid = Player[xorstr_("id")];
					std::string pname = Player[xorstr_("name")];
					PlayerIdToName[pid] = pname;

					if (Player.contains("identifiers"))
					{
						for (const auto& ident : Player["identifiers"])
						{
							std::string s = ident.get<std::string>();
							if (s.rfind("discord:", 0) == 0) { PlayerIdToDiscord[pid] = s.substr(8); PlayerNameToDiscord[pname] = s.substr(8); }
							else if (s.rfind("steam:", 0) == 0) { PlayerIdToSteam[pid] = s.substr(6); PlayerNameToSteam[pname] = s.substr(6); }
						}
					}
				}
				{
					static size_t lastN = (size_t)-1;
					if (PlayerIdToName.size() != lastN)
					{
						lastN = PlayerIdToName.size();
						char buf[96];
						snprintf(buf, sizeof(buf), "ServerInfo: players.json -> %d players",
							(int)PlayerIdToName.size());
						CheatLog(buf);
					}
				}

				try
				{
					std::string rawInfo = M_base::Misc::DownloadServerFile(
						M_base::Misc::String2WString(ServerIp), std::atoi(ServerPort.c_str()), L"/info.json");
					if (!rawInfo.empty())
					{
						nlohmann::json info = nlohmann::json::parse(rawInfo);
						std::vector<std::string> acs = DetectServerACs(info);
						{
							std::lock_guard<std::mutex> lock(AcMutex);
							ServerACs = std::move(acs);
							ServerACFetched = true;
						}
						{
							static bool resLogged = false;
							if (!resLogged)
							{
								resLogged = true;
								try
								{

									std::string names;
									int n = 0;
									if (info.contains("resources") && info["resources"].is_array())
									{
										for (auto& r : info["resources"])
										{
											if (!r.is_string()) continue;
											if (n >= 60) { names += ",..."; break; }
											if (n) names += ",";
											names += r.get<std::string>();
											++n;
										}
									}
									char buf[4096];
									snprintf(buf, sizeof(buf), "ServerInfo: resources(%d): %s",
										n, names.c_str());
									CheatLog(buf);
								}
								catch (const std::exception& e) { CheatLog(("[EXC] resources listesi okunamadi: " + std::string(e.what())).c_str()); }
								catch (...) { CheatLog("[EXC] resources listesi okunamadi (bilinmeyen)"); }
							}
						}
						{
							char buf[192];
							std::string joined;
							{
								std::lock_guard<std::mutex> lock(AcMutex);
								for (size_t i = 0; i < ServerACs.size(); ++i)
								{
									if (i) joined += ",";
									joined += ServerACs[i];
								}
							}
							snprintf(buf, sizeof(buf), "ServerInfo: info.json %llu bytes, AC=[%s], players=%d",
								(unsigned long long)rawInfo.size(), joined.c_str(), (int)PlayerIdToName.size());
							CheatLog(buf);
						}
					}
					else
					{
						static int      emptyStreak = 0;
						static uint64_t lastEmptyMsg = 0;

						++emptyStreak;

						if (emptyStreak == 1 || (emptyStreak % 20) == 0)
						{
							const uint64_t now = GetTickCount64();
							if (now - lastEmptyMsg > 300000ull)
							{
								lastEmptyMsg = now;
								char b[160];
								snprintf(b, sizeof(b),
									"ServerInfo: info.json fetch EMPTY (x%d) - bu sunucu "
									"info.json sunmuyor olabilir, AC listesi bos kalir",
									emptyStreak);
								CheatLog(b);
							}
						}
					}
				}
				catch (const std::exception& e) { CheatLog(("[EXC] info.json AC taramasi: " + std::string(e.what())).c_str()); }
				catch (...) { CheatLog("[EXC] info.json AC taramasi (bilinmeyen)"); }
			}
			catch (const std::exception& e) { CheatLog(("[EXC] players.json okuma: " + std::string(e.what())).c_str()); }
			catch (...) { CheatLog("[EXC] players.json okuma (bilinmeyen)"); }

			std::this_thread::sleep_for(std::chrono::seconds(30));
		}
	}

	bool CFiveFramework::IsOnScreen(ImVec2 Pos)
	{
		if (Pos.x < 0.1f || Pos.y < 0.1 || Pos.x > ImGui::GetIO().DisplaySize.x || Pos.y > ImGui::GetIO().DisplaySize.y)
			return false;

		return true;
	}

}