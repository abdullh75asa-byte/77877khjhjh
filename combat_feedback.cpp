#include "combat_feedback.hpp"
#include "../Options.hpp"
#include "../FivemSDK/Fivem.hpp"
#include "playernames.hpp"
#include <thread>
#include <chrono>
#include <cmath>
#include <imgui.h>

// Notify system for toast messages
#include "../../../menu_new/helpers/notify.h"

namespace Cheat {
namespace CombatFeedback {

	// Global state
	std::map<uintptr_t, HitInfo> hitInfoMap;
	std::vector<DamageIndicator> damageIndicators;
	std::mutex combatMutex;

	// Internal state for hitmarker flash
	static float s_hitmarkerAlpha = 0.0f;
	static float s_hitmarkerTime = 0.0f;

	// ---- Helper: Get closest bone name from impact position ----
	static std::string GetClosestBoneName(CPed* ped, const Vector3D& impactPos)
	{
		if (!ped) return "Body";

		struct BoneCheck { int boneId; const char* name; };
		BoneCheck checks[] = {
			{ 0, "Head" }, { 1, "Neck" }, { 2, "Chest" },
			{ 5, "Left Arm" }, { 6, "Right Arm" },
			{ 7, "Left Hand" }, { 8, "Right Hand" },
			{ 11, "Left Leg" }, { 12, "Right Leg" }
		};

		float minDist = 999999.0f;
		std::string result = "Body";

		uintptr_t pedPtr = reinterpret_cast<uintptr_t>(ped);
		for (auto& bc : checks)
		{
			Vector3D bonePos = Vector3D(0,0,0);
			if (bonePos.x == 0 && bonePos.y == 0 && bonePos.z == 0) continue;

			float dx = bonePos.x - impactPos.x;
			float dy = bonePos.y - impactPos.y;
			float dz = bonePos.z - impactPos.z;
			float dist = sqrtf(dx*dx + dy*dy + dz*dz);

			if (dist < minDist) {
				minDist = dist;
				result = bc.name;
			}
		}

		return result;
	}

	// ---- HitlogLoop: background thread monitoring all peds for health changes ----
	void HitlogLoop()
	{
		while (!g_Options.General.ShutDown)
		{
			// Only process if any combat feedback feature is enabled
			if (!g_Options.ESP.HitLog && !g_Options.ESP.ShowDamage && !g_Options.ESP.HitSound && !g_Options.ESP.KillSound)
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(50));
				continue;
			}

			try {
				auto localPlayer = C_Five.GetLocalPlayerInfo();
				if (!localPlayer.Ped)
				{
					std::this_thread::sleep_for(std::chrono::milliseconds(100));
					continue;
				}

				uintptr_t localPedPtr = reinterpret_cast<uintptr_t>(localPlayer.Ped);

				// Read weapon impact position from local player's weapon manager
				uintptr_t weaponMgr = M_base::mem::Read<uintptr_t>(localPedPtr + 0x10B8);
				Vector3D currentImpact(0, 0, 0);
				bool hasValidImpact = false;

				if (weaponMgr) {
					currentImpact = M_base::mem::Read<Vector3D>(weaponMgr + 0x1B0);
					if (currentImpact.x != 0 || currentImpact.y != 0 || currentImpact.z != 0)
						hasValidImpact = true;
				}

				// Iterate all entities
				{
					std::lock_guard<std::mutex> lk(C_Five.GetLockLists());
					for (auto& entity : C_Five.GetEntitiyList())
					{
						if (!entity.StaticInfo.Ped || reinterpret_cast<uintptr_t>(entity.StaticInfo.Ped) == localPedPtr)
							continue;

						uintptr_t entPtr = reinterpret_cast<uintptr_t>(entity.StaticInfo.Ped);
						int currentHealth = (int)entity.Health;
						if (currentHealth < 0) currentHealth = 0;

						std::lock_guard<std::mutex> clk(combatMutex);
						auto it = hitInfoMap.find(entPtr);

						if (it != hitInfoMap.end())
						{
							int prevHealth = it->second.previousHealth;

							if (currentHealth < prevHealth && prevHealth > 0)
							{
								int damage = prevHealth - currentHealth;
								if (damage > 0 && damage < 500)
								{
									if (!hasValidImpact) {
										hitInfoMap[entPtr] = { currentHealth, (float)ImGui::GetTime() };
										continue;
									}

									// Verify this was OUR hit by checking impact proximity to target bones
									bool isMyHit = false;
									for (int bi = 0; bi < 14; bi++)
									{
										Vector3D bonePos = entity.StaticInfo.Ped->GetBonePosition(bi);
										if (bonePos.x == 0 && bonePos.y == 0 && bonePos.z == 0) continue;
										float dx = bonePos.x - currentImpact.x;
										float dy = bonePos.y - currentImpact.y;
										float dz = bonePos.z - currentImpact.z;
										float dist = sqrtf(dx*dx + dy*dy + dz*dz);
										if (dist < 1.5f) { isMyHit = true; break; }
									}

									if (!isMyHit)
									{
										// Fallback: check distance to entity position
										float dx = entity.WorldPos.x - currentImpact.x;
										float dy = entity.WorldPos.y - currentImpact.y;
										float dz = entity.WorldPos.z - currentImpact.z;
										if (sqrtf(dx*dx + dy*dy + dz*dz) < 2.0f)
											isMyHit = true;
									}

									if (!isMyHit) {
										hitInfoMap[entPtr] = { currentHealth, (float)ImGui::GetTime() };
										continue;
									}

									// Determine hit bone
									std::string boneName = GetClosestBoneName(entity.StaticInfo.Ped, currentImpact);
									bool isKill = (currentHealth <= 0);

									// Get player name
									std::string playerName = entity.Name.empty() ? "Player" : entity.Name;

									// Trigger hitmarker flash
									s_hitmarkerAlpha = 1.0f;
									s_hitmarkerTime = (float)ImGui::GetTime();

									// Toast notification
									if (g_Options.ESP.HitLog)
									{
										std::string msg = "Hit " + playerName + " in " + boneName +
											" for " + std::to_string(damage) + " dmg";
										if (isKill)
											msg += " [KILLED]";
										else
											msg += " (" + std::to_string(currentHealth) + " HP)";

										notify::push(msg.c_str(), !isKill);
									}

									// Floating damage indicator
									if (g_Options.ESP.ShowDamage)
									{
										DamageIndicator di;
										di.worldPosition = currentImpact;
										di.worldPosition.z += 0.5f;
										di.damage = damage;
										di.lifetime = 2.0f;
										di.maxLifetime = 2.0f;
										di.isKill = isKill;
										di.color = isKill ? ImVec4(1.0f, 0.0f, 0.0f, 1.0f) : ImVec4(1.0f, 1.0f, 0.0f, 1.0f);
										damageIndicators.push_back(di);
									}

									// Audio feedback
									if (isKill && g_Options.ESP.KillSound)
										Beep(880, 100);
									else if (!isKill && g_Options.ESP.HitSound)
										Beep(600, 50);
								}
							}
						}

						hitInfoMap[entPtr] = { currentHealth, (float)ImGui::GetTime() };
					}
				}

				// Cleanup stale entries
				float currentTime = (float)ImGui::GetTime();
				std::lock_guard<std::mutex> clk(combatMutex);
				for (auto it = hitInfoMap.begin(); it != hitInfoMap.end();)
				{
					if (currentTime - it->second.lastUpdateTime > 5.0f)
						it = hitInfoMap.erase(it);
					else
						++it;
				}
			}
			catch (...) {
				std::this_thread::sleep_for(std::chrono::milliseconds(100));
			}

			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
	}

	// ---- DrawFloatingDamage: render floating 3D damage indicators ----
	void DrawFloatingDamage()
	{
		if (!g_Options.ESP.ShowDamage) return;

		float currentTime = (float)ImGui::GetTime();
		auto* drawList = ImGui::GetBackgroundDrawList();
		float sizeMultiplier = (float)g_Options.ESP.ShowDamageSize;

		std::lock_guard<std::mutex> lk(combatMutex);

		for (auto it = damageIndicators.begin(); it != damageIndicators.end();)
		{
			float elapsed = it->maxLifetime - it->lifetime;
			it->lifetime -= ImGui::GetIO().DeltaTime;

			if (it->lifetime <= 0) {
				it = damageIndicators.erase(it);
				continue;
			}

			// Animate: float upward and fade out
			Vector3D renderPos = it->worldPosition;
			renderPos.z += elapsed * 0.8f; // float up

			ImVec2 screenPos = C_Five.WorldToScreen(renderPos);
			if (screenPos.x > 0 && screenPos.y > 0 &&
				screenPos.x < ImGui::GetIO().DisplaySize.x &&
				screenPos.y < ImGui::GetIO().DisplaySize.y)
			{
				float alpha = it->lifetime / it->maxLifetime;
				float scale = 1.0f + (1.0f - alpha) * 0.5f; // grow slightly as it fades

				char buf[32];
				snprintf(buf, sizeof buf, "%s%d", it->isKill ? "-" : "-", it->damage);

				ImU32 color = ImGui::ColorConvertFloat4ToU32(ImVec4(
					it->color.x, it->color.y, it->color.z, alpha));
				ImU32 shadow = ImGui::ColorConvertFloat4ToU32(ImVec4(0, 0, 0, alpha * 0.7f));

				float fontSize = 16.0f * scale * sizeMultiplier;

				// Shadow
				drawList->AddText(nullptr, fontSize,
					ImVec2(screenPos.x + 1, screenPos.y + 1), shadow, buf);
				// Main text
				drawList->AddText(nullptr, fontSize,
					screenPos, color, buf);

				if (it->isKill)
				{
					// Draw skull indicator for kills
					drawList->AddText(nullptr, fontSize * 0.8f,
						ImVec2(screenPos.x - fontSize * 2, screenPos.y), color, "[KILLED]");
				}
			}

			++it;
		}
	}

	// ---- DrawHitmarker: render X flash at crosshair center ----
	void DrawHitmarker()
	{
		if (!g_Options.ESP.HitMarker) return;
		if (s_hitmarkerAlpha <= 0.01f) return;

		// Fade out over 0.3 seconds
		float elapsed = (float)ImGui::GetTime() - s_hitmarkerTime;
		s_hitmarkerAlpha = 1.0f - (elapsed / 0.3f);
		if (s_hitmarkerAlpha < 0) s_hitmarkerAlpha = 0;

		ImVec2 center(ImGui::GetIO().DisplaySize.x * 0.5f, ImGui::GetIO().DisplaySize.y * 0.5f);
		float sz = 8.0f;
		ImU32 col = ImGui::ColorConvertFloat4ToU32(ImVec4(1, 1, 1, s_hitmarkerAlpha));
		auto* dl = ImGui::GetBackgroundDrawList();

		// Draw X shape
		dl->AddLine(ImVec2(center.x - sz, center.y - sz), ImVec2(center.x - sz*0.3f, center.y - sz*0.3f), col, 2.0f);
		dl->AddLine(ImVec2(center.x + sz, center.y - sz), ImVec2(center.x + sz*0.3f, center.y - sz*0.3f), col, 2.0f);
		dl->AddLine(ImVec2(center.x - sz, center.y + sz), ImVec2(center.x - sz*0.3f, center.y + sz*0.3f), col, 2.0f);
		dl->AddLine(ImVec2(center.x + sz, center.y + sz), ImVec2(center.x + sz*0.3f, center.y + sz*0.3f), col, 2.0f);
	}

} // namespace CombatFeedback
} // namespace Cheat
