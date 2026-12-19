#pragma once
#include <string>
#include <vector>
#include <mutex>
#include <imgui.h>
#include "../Options.hpp"
#include "../../Utils/Math/Vectors/Vector3D.hpp"

namespace Cheat {
namespace AimWarning {

	struct AimerInfo {
		std::string name;
		float distance;
		bool isAiming;   // actively aiming (hand raised)
		bool isLooking;  // looking in our direction
	};

	// Current list of players aiming/looking at us
	extern std::vector<AimerInfo> currentAimers;
	extern std::mutex aimerMutex;

	// HUD position (draggable)
	extern float hudPosX;
	extern float hudPosY;
	extern bool isDragging;

	// Background detection thread
	void AimWarningLoop();

	// Render the warning HUD (call from render loop)
	void DrawAimWarningHUD();

} // namespace AimWarning
} // namespace Cheat
