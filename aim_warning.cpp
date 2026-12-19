#include "aim_warning.hpp"
#include "../Options.hpp"
#include "../FivemSDK/Fivem.hpp"
#include <thread>
#include <chrono>
#include <cmath>
#include <imgui.h>

namespace Cheat {
namespace AimWarning {

	// Global state
	std::vector<AimerInfo> currentAimers;
	std::mutex aimerMutex;
	float hudPosX = 18.0f;
	float hudPosY = 500.0f;
	bool isDragging = false;

	// ---- Helper: normalize a Vector3D ----
	static Vector3D Normalize(const Vector3D& v)
	{
		float len = sqrtf(v.x*v.x + v.y*v.y + v.z*v.z);
		if (len < 0.0001f) return Vector3D(0, 0, 0);
		return Vector3D(v.x / len, v.y / len, v.z / len);
	}

	// ---- Helper: dot product ----
	static float Dot(const Vector3D& a, const Vector3D& b)
	{
		return a.x*b.x + a.y*b.y + a.z*b.z;
	}

	// ---- AimWarningLoop: background thread checking if other peds are aiming at us ----
	void AimWarningLoop()
	{
		while (!g_Options.General.ShutDown)
		{
			if (!g_Options.ESP.AimingAtYou)
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(100));
				continue;
			}

			try {
				auto localPlayer = C_Five.GetLocalPlayerInfo();
				if (!localPlayer.Ped)
				{
					std::this_thread::sleep_for(std::chrono::milliseconds(100));
					continue;
				}

				Vector3D localPos = localPlayer.Cordinates;
				std::vector<AimerInfo> newAimers;

				{
					std::lock_guard<std::mutex> lk(C_Five.GetLockLists());
					for (auto& entity : C_Five.GetEntitiyList())
					{
						if (!entity.StaticInfo.Ped || entity.StaticInfo.Ped == localPlayer.StaticInfo.Ped)
							continue;

						// Only check players within 200m
						float dx = entity.Cordinates.x - localPos.x;
						float dy = entity.Cordinates.y - localPos.y;
						float dz = entity.Cordinates.z - localPos.z;
						float dist = sqrtf(dx*dx + dy*dy + dz*dz);
						if (dist > 200.0f || dist < 1.0f) continue;

						// Get the ped's head and hand positions to determine look/aim direction
						Vector3D headPos = entity.HeadVEC;  // Head
						Vector3D rHandPos = entity.R_HandVEC; // Right Hand
						Vector3D lHandPos = entity.L_HandVEC; // Left Hand
						Vector3D chestPos = entity.ChestVEC; // Chest

						if (headPos.x == 0 && headPos.y == 0 && headPos.z == 0) continue;

						bool isAiming = false;
						bool isLooking = false;

						// Check if hands are raised (aiming posture)
						// When a ped aims, their hands elevate above chest level
						if (rHandPos.z > 0 && chestPos.z > 0)
						{
							float handElevation = rHandPos.z - chestPos.z;
							if (handElevation > 0.15f) // hands are raised = aiming stance
							{
								// Check if the hand-to-us vector aligns with their aim direction
								Vector3D handToUs = Normalize(Vector3D(
									localPos.x - rHandPos.x,
									localPos.y - rHandPos.y,
									localPos.z - rHandPos.z
								));

								// Calculate their forward direction from head to hand
								Vector3D aimDir = Normalize(Vector3D(
									rHandPos.x - headPos.x,
									rHandPos.y - headPos.y,
									rHandPos.z - headPos.z
								));

								float dot = Dot(handToUs, aimDir);
								if (dot > 0.7f) // Within ~45 degree cone
									isAiming = true;
							}
						}

						// Check if they're looking at us (head direction vs direction to us)
						{
							Vector3D headToUs = Normalize(Vector3D(
								localPos.x - headPos.x,
								localPos.y - headPos.y,
								localPos.z - headPos.z
							));

							// Approximate head forward from entity's position facing direction
							// Use the entity position to head bone as a rough "up" to derive forward
							Vector3D entityForward = Normalize(Vector3D(
								headPos.x - entity.Cordinates.x,
								headPos.y - entity.Cordinates.y,
								0.0f // only XY plane for look direction
							));

							float dot = Dot(headToUs, entityForward);
							if (dot > 0.85f) // Within ~30 degree cone
								isLooking = true;
						}

						if (isAiming || isLooking)
						{
							AimerInfo info;
							info.name = entity.Name.empty() ? ("ID:" + std::to_string(entity.NetworkId)) : entity.Name;
							info.distance = dist;
							info.isAiming = isAiming;
							info.isLooking = isLooking;
							newAimers.push_back(info);
						}
					}
				}

				{
					std::lock_guard<std::mutex> lk(aimerMutex);
					currentAimers = newAimers;
				}
			}
			catch (...) {
				std::this_thread::sleep_for(std::chrono::milliseconds(100));
			}

			std::this_thread::sleep_for(std::chrono::milliseconds(50));
		}
	}

	// ---- DrawAimWarningHUD: render the warning box on screen ----
	void DrawAimWarningHUD()
	{
		if (!g_Options.ESP.AimingAtYou) return;

		std::lock_guard<std::mutex> lk(aimerMutex);
		if (currentAimers.empty()) return;

		auto* drawList = ImGui::GetBackgroundDrawList();
		ImColor alertColor(g_Options.ESP.AimingAtYouColor[0], g_Options.ESP.AimingAtYouColor[1],
			g_Options.ESP.AimingAtYouColor[2], g_Options.ESP.AimingAtYouColor[3]);

		float width = 220.0f;
		float headerH = 28.0f;
		float rowH = 22.0f;
		float totalH = headerH + rowH * (float)currentAimers.size() + 8.0f;

		ImVec2 pos(hudPosX, hudPosY);

		// Make HUD draggable
		ImVec2 mousePos = ImGui::GetIO().MousePos;
		bool mouseDown = ImGui::GetIO().MouseDown[0];
		ImVec2 rectMin = pos;
		ImVec2 rectMax(pos.x + width, pos.y + totalH);

		if (mouseDown && mousePos.x >= rectMin.x && mousePos.x <= rectMax.x &&
			mousePos.y >= rectMin.y && mousePos.y <= rectMax.y)
		{
			if (!isDragging) isDragging = true;
		}
		if (!mouseDown) isDragging = false;

		if (isDragging)
		{
			hudPosX += ImGui::GetIO().MouseDelta.x;
			hudPosY += ImGui::GetIO().MouseDelta.y;
			pos = ImVec2(hudPosX, hudPosY);
		}

		// Background
		drawList->AddRectFilled(pos, ImVec2(pos.x + width, pos.y + totalH),
			ImGui::ColorConvertFloat4ToU32(ImVec4(0.08f, 0.08f, 0.08f, 0.85f)), 6.0f);

		// Alert border
		drawList->AddRect(pos, ImVec2(pos.x + width, pos.y + totalH),
			alertColor, 6.0f, 0, 1.5f);

		// Pulsing header
		float pulse = (sinf((float)ImGui::GetTime() * 4.0f) + 1.0f) * 0.5f;
		ImColor headerBg(alertColor.Value.x * 0.3f, alertColor.Value.y * 0.3f,
			alertColor.Value.z * 0.3f, 0.3f + pulse * 0.4f);
		drawList->AddRectFilled(pos, ImVec2(pos.x + width, pos.y + headerH), headerBg, 6.0f);

		// Header text
		char hdr[64];
		snprintf(hdr, sizeof hdr, "!! %d AIMING AT YOU !!", (int)currentAimers.size());
		ImVec2 textSize = ImGui::CalcTextSize(hdr);
		drawList->AddText(ImVec2(pos.x + (width - textSize.x) * 0.5f, pos.y + 5.0f),
			alertColor, hdr);

		// List aimers
		float y = pos.y + headerH + 4.0f;
		for (auto& a : currentAimers)
		{
			char row[128];
			snprintf(row, sizeof row, "%s %s (%.0fm)",
				a.isAiming ? "[AIM]" : "[LOOK]",
				a.name.c_str(), a.distance);

			ImColor rowColor = a.isAiming ? alertColor : ImColor(1.0f, 0.8f, 0.2f, 0.9f);
			drawList->AddText(ImVec2(pos.x + 8.0f, y), rowColor, row);
			y += rowH;
		}
	}

} // namespace AimWarning
} // namespace Cheat
