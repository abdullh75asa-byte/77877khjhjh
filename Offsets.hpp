#pragma once

#include <cstdint>

namespace Cheat
{
	extern uint64_t EntityType;
	extern uint64_t Armor;
	extern uint64_t BoneManager;
	extern uint64_t PlayerInfo;
	extern uint64_t PlayerNetID;
	extern uint64_t Id;
	extern uint64_t Health;
	extern uint64_t WeaponManager;
	extern uint64_t FragInsNmGTA;
	extern uint64_t ConfigFlags;
	extern uint64_t MaxHealth;
	extern uint64_t LastVehicle;
	extern uint64_t Driver;
	extern uint64_t DoorLock;
	extern uint64_t Handling;
	extern uint64_t EngineHealth;
	extern uint64_t VehFix2;
	extern uint64_t VehFix3;
	extern uint64_t VehFix4;
	extern uint64_t VehicleState;
	extern uint64_t Stamina;
	extern uint64_t VisibleFlag;
	extern uint64_t PlayerSpeed;
	extern uint64_t SyncTree;
	extern uint64_t gravity;
	extern uint64_t invisible;
	extern uint64_t Freecam_offset;

	// ---- Shift boost zinciri ----
	// ped -> vehicle -> dynamic component -> collider -> velocity
	extern uint64_t VehDynComp;        // vehicle + X -> component
	extern uint64_t DynCompCollider;   // component + X -> collider
	extern uint64_t ColliderVelocity;  // collider + X -> vec3 hiz
	extern uint64_t VehTransformFwd;   // vehicle + X -> vec3 yon
}