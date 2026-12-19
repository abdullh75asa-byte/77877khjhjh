#pragma once
#include <string>
#include <vector>
#include <map>
#include <mutex>
#include <imgui.h>
#include "../Options.hpp"
#include "../../Utils/Math/Vectors/Vector3D.hpp"

namespace Cheat {
namespace CombatFeedback {

	struct HitInfo {
		int previousHealth;
		float lastUpdateTime;
	};

	struct DamageIndicator {
		Vector3D worldPosition;
		int damage;
		float lifetime;
		float maxLifetime;
		bool isKill;
		ImVec4 color;
	};

	// Thread-safe data
	extern std::map<uintptr_t, HitInfo> hitInfoMap;
	extern std::vector<DamageIndicator> damageIndicators;
	extern std::mutex combatMutex;

	// Background hitlog detection thread
	void HitlogLoop();

	// Render floating damage numbers (call from render loop every frame)
	void DrawFloatingDamage();

	// Render hitmarker X flash at crosshair center
	void DrawHitmarker();

} // namespace CombatFeedback
} // namespace Cheat
