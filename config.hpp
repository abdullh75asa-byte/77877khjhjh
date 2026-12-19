#pragma once
#include <string>
#include <vector>

namespace Cheat {
namespace Config {

	// Get config directory path (creates if not exists)
	std::string GetConfigDir();

	// List all saved config files (returns names without extension)
	std::vector<std::string> GetConfigList();

	// Save current g_Options to named config file
	bool SaveConfig(const std::string& name);

	// Load named config into g_Options
	bool LoadConfig(const std::string& name);

	// Delete a named config file
	bool DeleteConfig(const std::string& name);

} // namespace Config
} // namespace Cheat
