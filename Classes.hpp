#pragma once

#include "Offsets.hpp"

#include "../../Utils/FrameWork.hpp"
#include "../../Utils/Render/kaanlar.h"
#include "GTADefines.hpp"


enum eCarLockState
{
	CARLOCK_NONE = 0,
	CARLOCK_UNLOCKED = 1,
	CARLOCK_LOCKED = 2,
	CARLOCK_LOCKOUT_PLAYER_ONLY = 3,
	CARLOCK_LOCKED_PLAYER_INSIDE = 4,
	CARLOCK_LOCKED_INITIALLY = 5,
	CARLOCK_FORCE_SHUT_DOORS = 6,
	CARLOCK_LOCKED_BUT_CAN_BE_DAMAGED = 7,
	CARLOCK_LOCKED_BUT_BOOT_UNLOCKED = 8,
	CARLOCK_LOCKED_NO_PASSENGERS = 9,
};


namespace Cheat
{
	class CVehicle
	{
	public:
		uint64_t GetModelInfo()
		{
			if (!this)
				return 0;

			return M_base::mem::Read<uint64_t>(this + 0x20);
		}

		uint64_t GetDriver()
		{
			if (!this)
				return 0;

			return M_base::mem::Read<uint64_t>(this + Driver);
		}
		uintptr_t GetHandling()
		{
			if (!this)
				return 0;

			// Handling offset build'e gore degisir; ScanForOffsets()
			// imza ile dogru degeri bulur, bulamazsa build listesi degeri kalir.
			return M_base::mem::Read<uintptr_t>(this + Handling);
		}
		uint64_t GetNavigation()
		{
			if (!this)
				return 0;

			return M_base::mem::Read<uint64_t>(this + 0x30);
		}

		Vector3D GetCoordinate()
		{
			if (!this)
				return Vector3D{ 0,0,0 };

			return M_base::mem::Read<Vector3D>(this + 0x90);
		}


		void SetDoorLock(int Lock)
		{
			if (!this)
				return;

			M_base::mem::WriteMemory(this + DoorLock, Lock);
		}

		bool Is_Locked(uint64_t c_vehicle)
		{
			if (!this)
				return 0;

			uint32_t m_door_lock_status = M_base::mem::Read<uint32_t>(c_vehicle + DoorLock);

			return  m_door_lock_status != CARLOCK_UNLOCKED;
		}

		bool Has_Driver(uint64_t c_vehicle)
		{
			if (!this)
				return 0;

			return M_base::mem::Read<uint32_t>(c_vehicle + 0xC98);
		}

		float GetHealth()
		{
			if (!this)
				return 0;

			return M_base::mem::Read<float>(this + 0x280);
		}

		void SetHealth(float Health)
		{
			if (!this)
				return;

			M_base::mem::WriteMemory(this + 0x280, Health);
		}

		// Motor cani: offset build'e gore degisir, ScanForOffsets() imza ile
		// dogru degeri cozer (b3751'de eski 0x910 degeri tutmuyordu).
		float GetEngineHealth()
		{
			if (!this)
				return 0;

			return M_base::mem::Read<float>(this + EngineHealth);
		}

		void SetEngineHealth(float Health)
		{
			if (!this)
				return;

			M_base::mem::WriteMemory<float>(this + EngineHealth, Health);
		}

		// Referans Fix() ile ayni: govde cani + motor cani + 3 ek hasar
		// alani. Ek alanlar imza ile cozulur; cozulemezse (0 ise) atlanir
		// ki yanlis adrese yazip oyunu bozmayalim.
		void Fix()
		{
			if (!this)
				return;

			const float Value = 1000.0f;

			M_base::mem::WriteMemory<float>(this + 0x280, Value);
			M_base::mem::WriteMemory<float>(this + EngineHealth, Value);

			auto writeFixFloat = [&](uint64_t off) {
				if (off > 0x100 && off < 0x4000)
					M_base::mem::WriteMemory<float>(this + off, Value);
				};
			writeFixFloat(VehFix2);
			writeFixFloat(VehFix3);

			if (VehFix4 > 0x100 && VehFix4 < 0x4000)
				M_base::mem::WriteMemory<BYTE>(this + VehFix4, 1);
		}

		float GetMaxHealth()
		{
			if (!this)
				return 0;

			return M_base::mem::Read<float>(this + MaxHealth);
		}

		void SetInvencible(bool Toggle)
		{
			if (!this)
				return;

			uint64_t OldFlag = M_base::mem::Read<uint64_t>(this + 0x188);
			M_base::mem::WriteMemory(this + 0x188, Toggle ? (OldFlag | (1 << 8)) : (OldFlag & ~(1 << 8)));
		}

		uint64_t get_handling(uint64_t c_vehicle)
		{
			return M_base::mem::Read<uintptr_t>(c_vehicle + Handling);
		}

		void set_acceleration(uint64_t c_vehicle, float acceleration)
		{
			uint64_t handling = get_handling(c_vehicle);
			M_base::mem::WriteMemory<float>(handling + 0x90, acceleration);

			M_base::mem::WriteMemory<float>(handling + 0x4C, acceleration);
			M_base::mem::WriteMemory<float>(handling + 0x6C, acceleration);
			M_base::mem::WriteMemory<float>(handling + 0x14, acceleration);

		}

		// =========================================================================
		//  SHIFT BOOST
		//
		//  set_acceleration() handling STRUCT'ini kalici olarak degistirir
		//  (aracin fizik davranisi bozulur, geri alinmaz). Bu yontem farkli:
		//  aracin collider'ina hiz VECTORUNU yazar, yani anlik ivme.
		//
		//  Zincir: vehicle -> dynamic component -> collider -> velocity @ +0x70
		//
		//  ONEMLI: bu offset'ler build'e bagli. Kaynak koddaki degerler
		//  b2372 icindi; b3258'de dogrulanmadi. Bu yuzden HER ADIMDA
		//  sifir / gecersiz adres kontrolu yapilir. Zincir bozuksa boost
		//  sessizce devre disi kalir - araca hicbir sey yazilmaz, oyun bozulmaz.
		// =========================================================================
		uint64_t GetCollider()
		{
			if (!this) return 0;
			const uint64_t comp = M_base::mem::Read<uint64_t>((uint64_t)this + VehDynComp);
			if (comp < 0x1000) return 0;                       // gecersiz
			const uint64_t coll = M_base::mem::Read<uint64_t>(comp + DynCompCollider);
			if (coll < 0x1000) return 0;
			return coll;
		}

		Vector3D GetForwardVector()
		{
			if (!this) return Vector3D(0.f, 0.f, 0.f);
			Vector3D f = M_base::mem::Read<Vector3D>((uint64_t)this + VehTransformFwd);
			const float len = sqrtf(f.x * f.x + f.y * f.y + f.z * f.z);
			if (len < 1e-6f) return Vector3D(0.f, 0.f, 0.f);
			return Vector3D(f.x / len, f.y / len, f.z / len);
		}

		// accel : ivme (saniyede kac hiz birimi eklenecegi)
		// maxSp : bu hizin ustune cikilmayacak (headroom)
		// dt    : gecen sure (saniye)
		bool ApplyBoost(float accel, float maxSp, float dt)
		{
			if (!this) return false;

			const uint64_t coll = GetCollider();
			if (!coll) return false;

			const Vector3D fwd = GetForwardVector();
			if (fabsf(fwd.x) + fabsf(fwd.y) + fabsf(fwd.z) < 1e-6f) return false;

			Vector3D vel = M_base::mem::Read<Vector3D>(coll + ColliderVelocity);

			// Gecersiz hiz degeri (okuma basarisiz) - yazma
			if (vel.x != vel.x || vel.y != vel.y || vel.z != vel.z) return false;   // NaN kontrolu
			const float spd = sqrtf(vel.x * vel.x + vel.y * vel.y + vel.z * vel.z);
			if (spd > maxSp * 4.f) return false;      // absurd deger -> zincir yanlis

			const float fwdSpeed = vel.x * fwd.x + vel.y * fwd.y + vel.z * fwd.z;

			float headroom = 1.f - (fwdSpeed / maxSp);
			if (headroom < 0.f) headroom = 0.f;
			if (headroom > 1.f) headroom = 1.f;
			if (headroom <= 0.f) return false;

			const float add = accel * headroom * dt;
			vel.x += fwd.x * add;
			vel.y += fwd.y * add;
			vel.z += fwd.z * add;

			M_base::mem::WriteMemory<Vector3D>(coll + ColliderVelocity, vel);
			return true;
		}
	};

	class CPlayerInfo
	{
	public:
		int GetPlayerID()
		{
			if (!this)
				return 0;

			return M_base::mem::Read<int>(this + PlayerNetID);
		}

		void SetStamina(float Stamina)
		{
			if (!this)
				return;

			M_base::mem::WriteMemory(this + 0xCF0, Stamina);
		}

		void SetSpeed(float Speed)
		{
			if (!this)
				return;

			M_base::mem::WriteMemory<float>(this + PlayerSpeed, Speed);
		}
	};

	class CWeaponInfo
	{
	public:
		std::string GetWeaponName()
		{
			//if (!this)
			//	return NULL;

			return M_base::mem::ReadProcessMemoryString(M_base::mem::Read<uint64_t>(this + 0x05F0));
		}
	};

	class CWeaponManager
	{
	public:
		CWeaponInfo* GetWeaponInfo()
		{
			if (!this)
				return 0;

			return (CWeaponInfo*)M_base::mem::Read<uint64_t>(this + 0x20);
		}

	};

	class CPed
	{
	public:
		CPlayerInfo* GetPlayerInfo()
		{
			if (!this)
				return 0;

			return (CPlayerInfo*)M_base::mem::Read<uint64_t>(this + PlayerInfo);
		}

		CWeaponManager* GetWeaponManager()
		{
			if (!this)
				return 0;

			return (CWeaponManager*)M_base::mem::Read<uint64_t>(this + WeaponManager);
		}

		CVehicle* GetLastVehicle()
		{
			if (!this)
				return 0;

			return (CVehicle*)M_base::mem::Read<uint64_t>(this + LastVehicle);
		}

		uint64_t GetModelInfo()
		{
			if (!this)
				return 0;

			return M_base::mem::Read<uint64_t>(this + 0x20);
		}

		void godmode(bool Toggle)
		{
			M_base::mem::WriteMemory(this + 0x2C, Toggle);
		}

		void invisible(bool Toggle)
		{
			uint8_t value = Toggle ? 0x1 : 0x37;
			M_base::mem::WriteMemory(this + 0x189, value);
		}

		uint64_t GetNavigation()
		{
			if (!this)
				return 0;

			return M_base::mem::Read<uint64_t>(this + 0x30);
		}

		Vector3D GetCoordinate()
		{
			if (!this)
				return Vector3D{ 0,0,0 };

			return M_base::mem::Read<Vector3D>(this + 0x90);
		}

		bool IsGodMode()
		{
			if (!this)
				return false;

			return M_base::mem::Read<bool>(this + 0x189);
		}

		float GetHealth()
		{
			if (!this)
				return 0;

			return M_base::mem::Read<float>(this + 0x280);
		}

		void SetHealth(float NewHealth)
		{
			if (!this)
				return;

			M_base::mem::WriteMemory(this + 0x280, NewHealth);
		}

		float GetMaxHealth()
		{
			if (!this)
				return 0;

			return M_base::mem::Read<float>(this + MaxHealth);
		}

		float GetArmor()
		{
			if (!this)
				return 0;

			return M_base::mem::Read<float>(this + Armor);
		}

		void SetArmor(float NewArmor)
		{
			if (!this)
				return;

			uintptr_t address = reinterpret_cast<uintptr_t>(this) + Armor;
			M_base::mem::WriteMemory<float>(address, NewArmor);
		}

		uint32_t GetPedType()
		{
			if (!this)
				return 0;

			return M_base::mem::Read<uint32_t>(this + EntityType);
		}

		bool IsVisible()
		{
			if (!this)
				return false;

			// Once config flag (195) denenir. ConfigFlags offset'i kaymissa
			// HERKES "gorunmez" sayiliyor ve ignoreInvisible yuzunden
			// hicbir hedef bulunamiyordu. Bu yuzden ham bayt'a dusuyoruz.
			if (ConfigFlags && HasConfigFlag(CPED_CONFIG_FLAG_VisibleOnScreen))
				return true;

			const uint8_t raw = M_base::mem::Read<uint8_t>(this + VisibleFlag);
			return raw == 0x24 || raw == 0x04 || raw == 0x00;
		}

		bool IsNPC()
		{
			uint32_t PedType = GetPedType();

			if (!PedType)
				return false;

			PedType = PedType << 11 >> 25;

			if (PedType != 2)
				return true;

			return false;
		}

		bool IsAnimal()
		{
			uint32_t PedType = GetPedType();

			if (!PedType)
				return false;

			PedType = PedType << 11 >> 25;

			if (PedType > 27)
				return true;

			return false;
		}

		void SetConfigFlag(ePedConfigFlags Flag, bool Value)
		{
			int v1 = (int)Flag;
			if (!this || v1 >= 0x1CA)
				return;

			auto v2 = 1 << (v1 & 0x1F);
			auto v3 = v1 >> 5;
			auto v4 = (uint64_t)this + 4 * v3 + ConfigFlags;
			auto v5 = M_base::mem::Read<long>(v4);

			if (Value != ((v2 & v5) != 0))
			{
				auto v6 = v2 & (v5 ^ -(uint8_t)(Value ? 1 : 0));
				v5 ^= v6;

				M_base::mem::WriteMemory(v4, v5);
			}
		}

		bool HasConfigFlag(ePedConfigFlags Flag)
		{
			int v1 = (int)Flag;
			if (!this || v1 >= 0x1CA)
				return false;

			auto v2 = 1 << (v1 & 0x1F);
			auto v3 = v1 >> 5;
			auto v4 = (uint64_t)this + 4 * v3 + ConfigFlags;
			auto v5 = M_base::mem::Read<long>(v4);

			return (v2 & v5) != 0;
		}
		void Invisible_ON()
		{
			if (!this)
				return;
			M_base::mem::WriteMemory(this + 0xAC, 0);
		}

		void Invisible_Off()
		{
			if (!this)
				return;
			M_base::mem::WriteMemory(this + 0xAC, 1);
		}

		void InfiniteAmmo(bool Toggle)
		{
			uint64_t weapon_manager = M_base::mem::Read<uint64_t>(this + WeaponManager);
			uint64_t weapon_info = M_base::mem::Read<uint64_t>(weapon_manager + 0x20);
			uint64_t ammo_info = M_base::mem::Read<uint64_t>(weapon_info + 0x60);
			uint64_t ammo_count = M_base::mem::Read<uint64_t>(ammo_info + 0x8);
			uint64_t ammo_count2 = M_base::mem::Read<uint64_t>(ammo_count + 0x0);
			M_base::mem::WriteMemory<int>(ammo_count2 + 0x18, 30);

		}

		void Godmode(bool Toggle)
		{
			uint64_t cur_vehicle = M_base::mem::Read<uint64_t>(this + LastVehicle);

			M_base::mem::WriteMemory(this + 0x189, Toggle);
		}
	};

	class CPedList
	{
	public:
		CPed* Ped(int Index)
		{
			if (!this)
				return 0;

			return (CPed*)M_base::mem::Read<uint64_t>(this + (Index * 0x10));
		}
	};

	class CPedInterface
	{
	public:
		CPedList* PedList()
		{
			if (!this)
				return 0;

			return (CPedList*)M_base::mem::Read<uint64_t>(this + 0x100);
		}

		uint64_t PedMaximum()
		{
			if (!this)
				return 0;

			return M_base::mem::Read<uint64_t>(this + 0x108);
		}
	};

	class CVehicleList
	{
	public:
		CVehicle* Vehicle(int Index)
		{
			if (!this)
				return 0;

			return (CVehicle*)M_base::mem::Read<uint64_t>(this + (Index * 0x10));
		}
	};

	class CVehicleInterface
	{
	public:
		CVehicleList* VehicleList()
		{
			if (!this)
				return 0;

			return (CVehicleList*)M_base::mem::Read<uint64_t>(this + 0x180);
		}

		uint64_t VehicleMaximum()
		{
			if (!this)
				return 0;

			return M_base::mem::Read<uint64_t>(this + 0x188);
		}

		uint64_t VehiclesAtList()
		{
			if (!this)
				return 0;

			return M_base::mem::Read<uint64_t>(this + 0x190);
		}
	};

	class CReplayInterface
	{
	public:
		CVehicleInterface* VehicleInterface()
		{
			if (!this)
				return 0;

			return (CVehicleInterface*)M_base::mem::Read<uint64_t>(this + 0x10);
		}

		CPedInterface* PedInterface()
		{
			if (!this)
				return 0;

			return (CPedInterface*)M_base::mem::Read<uint64_t>(this + 0x18);
		}
	};

	class CCamFollowPedCamera
	{
	public:
		Vector3D GetViewAngles()
		{
			if (!this)
				return Vector3D(0, 0, 0);

			return M_base::mem::Read<Vector3D>(this + 0x40);
		}

		void SetViewAngles(Vector3D Angles)
		{
			if (!this)
				return;

			M_base::mem::WriteMemory(this + 0x40, Angles);
		}

		Vector3D GetCrosshairPosition()
		{
			if (!this)
				return Vector3D(0, 0, 0);

			return M_base::mem::Read<Vector3D>(this + 0x60);
		}

		void SetCrosshairPosition(Vector3D Position)
		{
			if (!this)
				return;

			M_base::mem::WriteMemory(this + 0x60, Position);
		}

		Vector3D GetThirdpersonViewAngles()
		{
			if (!this)
				return Vector3D(0, 0, 0);

			return M_base::mem::Read<Vector3D>(this + 0x3d0);
		}

		void SetThirdpersonViewAngles(Vector3D ViewAngles)
		{
			if (!this)
				return;

			M_base::mem::WriteMemory(this + 0x3d0, ViewAngles);
		}


		Vector3D GetCameraPosition()
		{
			if (!this)
				return Vector3D(0, 0, 0);

			return M_base::mem::Read<Vector3D>(this + 0x3F0);
		}
	};

	class CCamGameplayDirector
	{
	public:
		CCamFollowPedCamera* GetFollowPedCamera()
		{
			if (!this)
				return 0;

			// b3751: FollowPedCamera isigi [CamGameplayDirector + 0x2C0].
			// Eski kodumuz +0x3C0 okuyordu; bu yanlis alan oldugu icin
			// aimbot "SetViewAngles" islemi bos/yanlis bir nesneye yaziyor
			// ve nisan hic donmuyordu. Referans hile butun build'lerde
			// +0x2C0 kullaniyor.
			auto* cam = (CCamFollowPedCamera*)M_base::mem::Read<uint64_t>(this + 0x2C0);
			if (cam && (uintptr_t)cam > 0x10000)
				return cam;

			// Yedek: eski offset (baska bir build'de dogru olabilir).
			cam = (CCamFollowPedCamera*)M_base::mem::Read<uint64_t>(this + 0x3C0);
			if (cam && (uintptr_t)cam > 0x10000)
				return cam;

			return 0;
		}
	};

	class CWorld
	{
	public:
		CPed* LocalPlayer()
		{
			if (!this)
				return 0;

			return (CPed*)M_base::mem::Read<uint64_t>(this + 0x8);
		}
	};
}