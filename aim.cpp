#include <imgui.h>
#include "aim.hpp"
#include "../Options.hpp"
#include <map>
#include <cmath>
#include "../../../framework/settings/variables.h"

namespace Cheat
{
	static std::vector<int> GetSelectedAimbotBones()
	{
		std::vector<int> selected;
		// Use bone array from g_Options.Aimbot.bones[] (synced with preview)
		for (int i = 0; i < 14; i++)
		{
			if (g_Options.Aimbot.bones[i])
				selected.push_back(i);
		}
		return selected;
	}

	// Maps the 14 preview bones (HB[] order) to the exact same joints the ESP skeleton draws.
	static Vector3D GetBonePosition(const Entity& entity, int boneIndex)
	{
		switch (boneIndex)
		{
		case 0:  return entity.HeadVEC;                                 // Head
		case 1:  return entity.NeckVEC;                                 // Neck
		case 2:  return entity.ChestVEC;                                // Chest
		case 3:  return C_Five.GetBonePosVec3(entity, SKEL_L_UpperArm); // L Shoulder
		case 4:  return C_Five.GetBonePosVec3(entity, SKEL_L_Forearm);  // L Elbow
		case 5:  return C_Five.GetBonePosVec3(entity, SKEL_L_Hand);     // L Hand
		case 6:  return C_Five.GetBonePosVec3(entity, SKEL_R_UpperArm); // R Shoulder
		case 7:  return C_Five.GetBonePosVec3(entity, SKEL_R_Forearm);  // R Elbow
		case 8:  return C_Five.GetBonePosVec3(entity, SKEL_R_Hand);     // R Hand
		case 9:  return C_Five.GetBonePosVec3(entity, SKEL_Pelvis);     // Pelvis
		case 10: { Vector3D v = entity.L_CalfVEC; if (v.x == 0 && v.y == 0 && v.z == 0) v = C_Five.GetBonePosVec3(entity, SKEL_L_Calf); return v; } // L Knee
		case 11: return entity.LeftFootVEC;                            // L Foot (always cached)
		case 12: { Vector3D v = entity.R_CalfVEC; if (v.x == 0 && v.y == 0 && v.z == 0) v = C_Five.GetBonePosVec3(entity, SKEL_R_Calf); return v; } // R Knee
		case 13: return entity.RightFootVEC;                           // R Foot (always cached)
		default: return Vector3D(0, 0, 0);                             // never force head
		}
	}

	static Vector3D GetClosestSelectedBone(const Entity& entity, const std::vector<int>& selectedBones)
	{
		if (selectedBones.empty()) return entity.HeadVEC;
		if (selectedBones.size() == 1) return GetBonePosition(entity, selectedBones[0]);
		Vector3D closestPos = { 0, 0, 0 };
		float closestDist = FLT_MAX;
		int screenCenterX = GetSystemMetrics(SM_CXSCREEN) / 2;
		int screenCenterY = GetSystemMetrics(SM_CYSCREEN) / 2;
		for (int boneIndex : selectedBones) {
			Vector3D bonePos = GetBonePosition(entity, boneIndex);
			if (bonePos.x == 0 && bonePos.y == 0 && bonePos.z == 0) continue;
			ImVec2 screenPos = C_Five.WorldToScreen(bonePos);
			if (screenPos.x != 0 || screenPos.y != 0) {
				float dist = sqrtf((screenPos.x - screenCenterX) * (screenPos.x - screenCenterX) + (screenPos.y - screenCenterY) * (screenPos.y - screenCenterY));
				if (dist < closestDist) { closestDist = dist; closestPos = bonePos; }
			}
		}
		if (closestPos.x == 0 && closestPos.y == 0 && closestPos.z == 0) closestPos = GetBonePosition(entity, selectedBones[0]);
		return closestPos;
	}

	// ---- Humanized Aim Engine (ported from SHAKE legit_aim) ----
	static uintptr_t s_currentTarget = 0;
	static float s_lockStartTime = 0.0f;
	static float s_currentLockDuration = 0.0f;
	static float s_lastTargetSwitchTime = 0.0f;
	static float s_lastJitterTime = 0.0f;
	static Vector3D s_jitterOffset(0, 0, 0);
	static int s_shotsOnTarget = 0;
	static int s_currentBoneIndex = 0;
	static std::map<uintptr_t, float> s_targetCooldowns;

	static float EaseOutQuad(float t) { return 1.0f - (1.0f - t) * (1.0f - t); }
	static float EaseInOutCubic(float t) {
		return t < 0.5f ? 4.0f * t * t * t : 1.0f - powf(-2.0f * t + 2.0f, 3.0f) / 2.0f;
	}

	static float GetRandomLockTime() {
		return g_Options.Aimbot.minLockTime + static_cast<float>(rand()) / (static_cast<float>(RAND_MAX / (g_Options.Aimbot.maxLockTime - g_Options.Aimbot.minLockTime)));
	}

	static bool ShouldBreakLock() {
		return (static_cast<float>(rand() % 100) < g_Options.Aimbot.breakLockChance);
	}

	static Vector3D GetJitterOffset(float time) {
		if (time - s_lastJitterTime > g_Options.Aimbot.jitterFrequency) {
			s_lastJitterTime = time;
			float ja = g_Options.Aimbot.jitterAmount;
			s_jitterOffset.x = (static_cast<float>(rand() % 200) - 100.0f) / 100.0f * ja;
			s_jitterOffset.y = (static_cast<float>(rand() % 200) - 100.0f) / 100.0f * ja;
			s_jitterOffset.z = (static_cast<float>(rand() % 100) - 50.0f) / 100.0f * ja * 0.3f;
		}
		return s_jitterOffset;
	}

	void Aim::run()
	{
		auto localplayer = C_Five.GetLocalPlayerInfo();
		auto localpos = localplayer.WorldPos;
		int maxdistance = g_Options.Aimbot.distance;
		while (!g_Options.General.ShutDown) {
			bool vischeck = g_Options.Aimbot.cVisible;
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
			if (!g_Options.Aimbot.enable) continue;
			Entity ClosestEntity;
			if (C_Five.FindClosestEntity(g_Options.Aimbot.fov, maxdistance, vischeck, &ClosestEntity, g_Options.Aimbot.IgnoreDead, g_Options.Aimbot.IgnoreInvisible, g_Options.Aimbot.IgnoreFriends, false)) {
				// 0x8000 maskesi olmadan GetAsyncKeyState, tus bir kez basildiktan sonra
		// bir sonraki cagriya kadar "basili" donmeye devam eder. Aimbot
		// bu yuzden tusu biraktiktan sonra da bir sure tetikleniyordu.
		if (!(GetAsyncKeyState(g_Options.Aimbot.key) & 0x8000)) {
					s_currentTarget = 0; // Reset when key released
					continue;
				}

				std::vector<int> selectedBones = GetSelectedAimbotBones();
				Vector3D BonePos = GetClosestSelectedBone(ClosestEntity, selectedBones);
				if (BonePos.x == 0 && BonePos.y == 0 && BonePos.z == 0) BonePos = C_Five.GetClosestHitBox(ClosestEntity);

				// Prediction: lead the target by its recent movement
				if (g_Options.Aimbot.prediction && ClosestEntity.HasPrevBones) {
					float k = g_Options.Aimbot.predictionAmount * 20.f;
					BonePos.x += (ClosestEntity.HeadVEC.x - ClosestEntity.PrevHeadVEC.x) * k;
					BonePos.y += (ClosestEntity.HeadVEC.y - ClosestEntity.PrevHeadVEC.y) * k;
					BonePos.z += (ClosestEntity.HeadVEC.z - ClosestEntity.PrevHeadVEC.z) * k;
				}

				if (g_Options.Aimbot.humanizedAim)
				{
					// ---- Humanized Aim (SHAKE legit_aim port) ----
					float currentTime = (float)GetTickCount64() / 1000.0f;
					uintptr_t entityAddr = reinterpret_cast<uintptr_t>(ClosestEntity.StaticInfo.Ped);

					// Target switch handling
					if (entityAddr != s_currentTarget)
					{
						if (currentTime - s_lastTargetSwitchTime < g_Options.Aimbot.targetSwitchDelay)
							continue; // Too soon to switch targets

						// Check cooldown
						auto cit = s_targetCooldowns.find(entityAddr);
						if (cit != s_targetCooldowns.end() && currentTime - cit->second < 1.0f)
							continue; // Target on cooldown

						s_currentTarget = entityAddr;
						s_lockStartTime = currentTime;
						s_currentLockDuration = GetRandomLockTime();
						s_lastTargetSwitchTime = currentTime;
						s_shotsOnTarget = 0;
					}

					// Check if lock has expired
					float lockElapsed = currentTime - s_lockStartTime;
					if (lockElapsed > s_currentLockDuration)
					{
						if (ShouldBreakLock()) {
							s_targetCooldowns[s_currentTarget] = currentTime;
							s_currentTarget = 0;
							continue;
						}
						s_currentLockDuration = GetRandomLockTime();
						s_lockStartTime = currentTime;
					}

					// Reaction delay
					if (lockElapsed < g_Options.Aimbot.reactionDelay)
						continue;

					// Random bone switch during spray
					if (g_Options.Aimbot.randomBoneSwitch && s_shotsOnTarget >= g_Options.Aimbot.boneSwitchInterval)
					{
						if (!selectedBones.empty()) {
							s_currentBoneIndex = selectedBones[rand() % selectedBones.size()];
							BonePos = GetBonePosition(ClosestEntity, s_currentBoneIndex);
						}
						s_shotsOnTarget = 0;
					}

					// Apply jitter
					Vector3D jitter = GetJitterOffset(currentTime);
					BonePos.x += jitter.x * 0.01f;
					BonePos.y += jitter.y * 0.01f;
					BonePos.z += jitter.z * 0.01f;

					// Humanized smoothing with easing curve
					float normalizedLock = lockElapsed / s_currentLockDuration;
					float easeFactor = EaseInOutCubic(min(normalizedLock * 2.0f, 1.0f));
					float smoothX = g_Options.Aimbot.xsmooth * (1.0f + (1.0f - easeFactor) * g_Options.Aimbot.humanizeFactor);
					float smoothY = g_Options.Aimbot.ysmooth * (1.0f + (1.0f - easeFactor) * g_Options.Aimbot.humanizeFactor);

					// Random variation
					float variation = 1.0f + ((static_cast<float>(rand() % 20) - 10.0f) / 100.0f) * (1.0f - g_Options.Aimbot.humanizeFactor);
					smoothX *= variation;
					smoothY *= variation;

					C_Five.CameraMove(BonePos, smoothX, smoothY);
					s_shotsOnTarget++;
				}
				else
				{
					// ---- Normal aim (original) ----
					C_Five.CameraMove(BonePos, g_Options.Aimbot.xsmooth, g_Options.Aimbot.ysmooth);
				}
			}
		}
	}
}
