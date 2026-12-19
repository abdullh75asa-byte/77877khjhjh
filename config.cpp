#include "config.hpp"
#include "Options.hpp"
#include "nlohmann/json.hpp"
#include <fstream>
#include <filesystem>
#include <Windows.h>

using json = nlohmann::json;
namespace fs = std::filesystem;

namespace Cheat {
namespace Config {

	std::string GetConfigDir()
	{
		// Use APPDATA so configs persist regardless of injection target
		std::string dir;
		std::string oldDir;
		char* appdata = nullptr;
		size_t len = 0;
		if (_dupenv_s(&appdata, &len, "APPDATA") == 0 && appdata)
		{
			std::string base = std::string(appdata);
			dir = base + "\\HAINEConfigs";
			oldDir = base + "\\GuideHAINEConfigs";
			free(appdata);
		}
		else
		{
			// Fallback: use temp directory (already ends with backslash)
			char tmp[MAX_PATH];
			GetTempPathA(MAX_PATH, tmp);
			std::string base = std::string(tmp);
			dir = base + "HAINEConfigs";
			oldDir = base + "GuideHAINEConfigs";
		}

		try {
			if (!fs::exists(dir))
				fs::create_directories(dir);
		} catch (...) {}

		// One-time migration from the old folder name so existing configs reappear
		static bool migrated = false;
		if (!migrated)
		{
			migrated = true;
			try {
				if (!oldDir.empty() && oldDir != dir && fs::exists(oldDir))
				{
					for (auto& entry : fs::directory_iterator(oldDir))
					{
						try {
							if (entry.path().extension() == ".json")
								fs::copy_file(entry.path(), fs::path(dir) / entry.path().filename(),
									fs::copy_options::skip_existing);
						} catch (...) {}
					}
				}
			} catch (...) {}
		}

		return dir;
	}

	std::vector<std::string> GetConfigList()
	{
		std::vector<std::string> list;
		std::string dir = GetConfigDir();

		try {
			for (auto& entry : fs::directory_iterator(dir))
			{
				if (entry.path().extension() == ".json")
				{
					list.push_back(entry.path().stem().string());
				}
			}
		} catch (...) {}

		return list;
	}

	// Helper: serialize a float[4] color array
	static json ColorToJson(const float col[4])
	{
		return json::array({ col[0], col[1], col[2], col[3] });
	}

	// Helper: deserialize a float[4] color array
	static void JsonToColor(const json& j, float col[4])
	{
		if (j.is_array() && j.size() >= 4)
		{
			col[0] = j[0].get<float>();
			col[1] = j[1].get<float>();
			col[2] = j[2].get<float>();
			col[3] = j[3].get<float>();
		}
	}

	bool SaveConfig(const std::string& name)
	{
		try {
			json j;

			// General
			j["General"]["StreamProof"] = g_Options.General.StreamProof;
			j["General"]["HideOnAltTab"] = g_Options.General.HideOnAltTab;
			j["General"]["ShowActiveFeatures"] = g_Options.General.ShowActiveFeatures;
			j["General"]["MenuKey"] = g_Options.General.MenuKey;
			j["General"]["PanicKey"] = g_Options.General.PanicKey;
			j["General"]["ThreadDelay"] = g_Options.General.ThreadDelay;

			// Aimbot
			j["Aimbot"]["enable"] = g_Options.Aimbot.enable;
			j["Aimbot"]["fov"] = g_Options.Aimbot.fov;
			j["Aimbot"]["distance"] = g_Options.Aimbot.distance;
			j["Aimbot"]["xsmooth"] = g_Options.Aimbot.xsmooth;
			j["Aimbot"]["ysmooth"] = g_Options.Aimbot.ysmooth;
			j["Aimbot"]["bone"] = g_Options.Aimbot.bone;
			j["Aimbot"]["key"] = g_Options.Aimbot.key;
			j["Aimbot"]["drawFov"] = g_Options.Aimbot.drawFov;
			j["Aimbot"]["cVisible"] = g_Options.Aimbot.cVisible;
			j["Aimbot"]["prediction"] = g_Options.Aimbot.prediction;
			j["Aimbot"]["predictionAmount"] = g_Options.Aimbot.predictionAmount;
			j["Aimbot"]["humanizedAim"] = g_Options.Aimbot.humanizedAim;
			j["Aimbot"]["maxLockTime"] = g_Options.Aimbot.maxLockTime;
			j["Aimbot"]["minLockTime"] = g_Options.Aimbot.minLockTime;
			j["Aimbot"]["breakLockChance"] = g_Options.Aimbot.breakLockChance;
			j["Aimbot"]["targetSwitchDelay"] = g_Options.Aimbot.targetSwitchDelay;
			j["Aimbot"]["jitterAmount"] = g_Options.Aimbot.jitterAmount;
			j["Aimbot"]["reactionDelay"] = g_Options.Aimbot.reactionDelay;
			j["Aimbot"]["smoothCurvePower"] = g_Options.Aimbot.smoothCurvePower;
			j["Aimbot"]["humanizeFactor"] = g_Options.Aimbot.humanizeFactor;
			j["Aimbot"]["randomBoneSwitch"] = g_Options.Aimbot.randomBoneSwitch;
			j["Aimbot"]["boneSwitchInterval"] = g_Options.Aimbot.boneSwitchInterval;
			j["Aimbot"]["IgnoreDead"] = g_Options.Aimbot.IgnoreDead;
			j["Aimbot"]["IgnoreInvisible"] = g_Options.Aimbot.IgnoreInvisible;
			j["Aimbot"]["IgnoreFriends"] = g_Options.Aimbot.IgnoreFriends;
			j["Aimbot"]["FovColor"] = ColorToJson(g_Options.Aimbot.AimbotFovColor);
			j["Aimbot"]["jitterFrequency"] = g_Options.Aimbot.jitterFrequency;
			j["Aimbot"]["jitterFrequency"] = g_Options.Aimbot.jitterFrequency;
			for (int i = 0; i < 14; i++)
				j["Aimbot"]["bones"][i] = g_Options.Aimbot.bones[i];

			// Silent
			j["Silent"]["enable"] = g_Options.Silent.enable;
			j["Silent"]["fov"] = g_Options.Silent.fov;
			j["Silent"]["distance"] = g_Options.Silent.distance;
			j["Silent"]["bone"] = g_Options.Silent.bone;
			j["Silent"]["key"] = g_Options.Silent.key;
			j["Silent"]["misschance"] = g_Options.Silent.misschance;
			j["Silent"]["legitRadius"] = g_Options.Silent.legitRadius;
			j["Silent"]["fireOnly"] = g_Options.Silent.fireOnly;
			j["Silent"]["drawFov"] = g_Options.Silent.drawFov;
			j["Silent"]["cVisible"] = g_Options.Silent.cVisible;
			j["Silent"]["Magic"] = g_Options.Silent.Magic;
			j["Silent"]["Magic_key"] = g_Options.Silent.Magic_key;
			j["Silent"]["WheelSilent"] = g_Options.Silent.WheelSilent;
			j["Silent"]["WheelSilentKey"] = g_Options.Silent.WheelSilentKey;
			j["Silent"]["WheelSilentDistance"] = g_Options.Silent.WheelSilentDistance;
			j["Silent"]["prediction"] = g_Options.Silent.prediction;
			j["Silent"]["predictionAmount"] = g_Options.Silent.predictionAmount;
			j["Silent"]["showLockedBone"] = g_Options.Silent.showLockedBone;
			j["Silent"]["psltEnabled"] = g_Options.Silent.psltEnabled;
			for (int i = 0; i < 14; i++)
				j["Silent"]["bones"][i] = g_Options.Silent.bones[i];
			j["Silent"]["IgnoreDead"] = g_Options.Silent.IgnoreDead;
			j["Silent"]["IgnoreInvisible"] = g_Options.Silent.IgnoreInvisible;
			j["Silent"]["IgnoreFriends"] = g_Options.Silent.IgnoreFriends;
			j["Silent"]["FovColor"] = ColorToJson(g_Options.Silent.SilentFovColor);

			// Triggerbot
			j["Triggerbot"]["enable"] = g_Options.Triggerbot.enable;
			j["Triggerbot"]["key"] = g_Options.Triggerbot.key;
			j["Triggerbot"]["delay"] = g_Options.Triggerbot.delay;
			j["Triggerbot"]["fov"] = g_Options.Triggerbot.fov;
			j["Triggerbot"]["distance"] = g_Options.Triggerbot.distance;
			j["Triggerbot"]["bone"] = g_Options.Triggerbot.bone;
			j["Triggerbot"]["cVisible"] = g_Options.Triggerbot.cVisible;
			j["Triggerbot"]["autoShoot"] = g_Options.Triggerbot.autoShoot;
			j["Triggerbot"]["IgnoreDead"] = g_Options.Triggerbot.IgnoreDead;
			j["Triggerbot"]["IgnoreInvisible"] = g_Options.Triggerbot.IgnoreInvisible;
			j["Triggerbot"]["IgnoreFriends"] = g_Options.Triggerbot.IgnoreFriends;

			// ESP
			j["ESP"]["enable"] = g_Options.ESP.enable;
			j["ESP"]["visible"] = g_Options.ESP.visible;
			j["ESP"]["MaxDistance"] = g_Options.ESP.MaxDistance;
			j["ESP"]["Box"] = g_Options.ESP.Box;
			j["ESP"]["BoxDashed"] = g_Options.ESP.BoxDashed;
			j["ESP"]["Skeleton"] = g_Options.ESP.Skeleton;
			j["ESP"]["Name"] = g_Options.ESP.Name;
			j["ESP"]["ShowID"] = g_Options.ESP.ShowID;
			j["ESP"]["ShowGender"] = g_Options.ESP.ShowGender;
			j["ESP"]["HeadCircle"] = g_Options.ESP.HeadCircle;
			j["ESP"]["FilledBox"] = g_Options.ESP.FilledBox;
			j["ESP"]["HealthBar"] = g_Options.ESP.HealthBar;
			j["ESP"]["ArmorBar"] = g_Options.ESP.ArmorBar;
			j["ESP"]["WeaponName"] = g_Options.ESP.WeaponName;
			j["ESP"]["DistanceESP"] = g_Options.ESP.DistanceESP;
			j["ESP"]["SnapLines"] = g_Options.ESP.SnapLines;
			j["ESP"]["Arrow"] = g_Options.ESP.Arrow;
			j["ESP"]["OffscreenESP"] = g_Options.ESP.OffscreenESP;
			j["ESP"]["ShowDamage"] = g_Options.ESP.ShowDamage;
			j["ESP"]["ShowDamageSize"] = g_Options.ESP.ShowDamageSize;
			j["ESP"]["HitMarker"] = g_Options.ESP.HitMarker;
			j["ESP"]["HitLog"] = g_Options.ESP.HitLog;
			j["ESP"]["HitSound"] = g_Options.ESP.HitSound;
			j["ESP"]["KillSound"] = g_Options.ESP.KillSound;
			j["ESP"]["HitParticles"] = g_Options.ESP.HitParticles;
			j["ESP"]["AimingAtYou"] = g_Options.ESP.AimingAtYou;
			j["ESP"]["VehicleESP"] = g_Options.ESP.VehicleESP;
			j["ESP"]["ShowFriends"] = g_Options.ESP.ShowFriends;
			j["ESP"]["BoxColor"] = ColorToJson(g_Options.ESP.BoxColor);
			j["ESP"]["SkeletonColor"] = ColorToJson(g_Options.ESP.SkeletonColor);
			j["ESP"]["NameColor"] = ColorToJson(g_Options.ESP.NameColor);
			j["ESP"]["DistanceColor"] = ColorToJson(g_Options.ESP.DistanceColor);
			j["ESP"]["WeaponNameColor"] = ColorToJson(g_Options.ESP.WeaponNameColor);
			j["ESP"]["HealthBarColor"] = ColorToJson(g_Options.ESP.HealthBarColor);
			j["ESP"]["ArmorBarColor"] = ColorToJson(g_Options.ESP.ArmorBarColor);
			j["ESP"]["FriendColor"] = ColorToJson(g_Options.ESP.FriendColor);
			j["ESP"]["LockedColor"] = ColorToJson(g_Options.ESP.LockedColor);
			j["ESP"]["InvisibleColor"] = ColorToJson(g_Options.ESP.InvisibleColor);
			j["ESP"]["FilledBoxColor"] = ColorToJson(g_Options.ESP.FilledBoxColor);
			j["ESP"]["AimingAtYouColor"] = ColorToJson(g_Options.ESP.AimingAtYouColor);
			j["ESP"]["SnaplinesColor"] = ColorToJson(g_Options.ESP.SnaplinesColor);
			j["ESP"]["IDColor"] = ColorToJson(g_Options.ESP.IDColor);
			j["ESP"]["HitParticleColor"] = ColorToJson(g_Options.ESP.HitParticleColor);
			j["ESP"]["HeadCircleColor"] = ColorToJson(g_Options.ESP.HeadCircleColor);
			j["ESP"]["CorneredBoxColor"] = ColorToJson(g_Options.ESP.CorneredBoxColor);
			j["ESP"]["VehicleColor"] = ColorToJson(g_Options.ESP.VehicleColor);
			j["ESP"]["CorneredBox"] = g_Options.ESP.CorneredBox;
			j["ESP"]["VehicleBox"] = g_Options.ESP.VehicleBox;
			j["ESP"]["VehicleName"] = g_Options.ESP.VehicleName;
			j["ESP"]["VehicleDistance"] = g_Options.ESP.VehicleDistance;
			j["ESP"]["VehicleHealthBar"] = g_Options.ESP.VehicleHealthBar;
			j["ESP"]["VehicleMaxDistance"] = g_Options.ESP.VehicleMaxDistance;
			j["ESP"]["NamePosition"] = g_Options.ESP.NamePosition;
			j["ESP"]["DistancePosition"] = g_Options.ESP.DistancePosition;
			j["ESP"]["WeaponPosition"] = g_Options.ESP.WeaponPosition;
			j["ESP"]["IDPosition"] = g_Options.ESP.IDPosition;
			j["ESP"]["HealthBarPosition"] = g_Options.ESP.HealthBarPosition;
			j["ESP"]["ArmorBarPosition"] = g_Options.ESP.ArmorBarPosition;
			// bar stil secenekleri - daha once tanimliydi ama hicbir yerde
			// kaydedilmiyordu, menu ayarlari program kapandinca kayboluyordu.
			j["ESP"]["baropt"] = g_Options.ESP.baropt;
			// ekran disi gosterge - daha once tanimliydi, kaydedilmiyordu
			j["ESP"]["OffscreenESP"] = g_Options.ESP.OffscreenESP;
			j["ESP"]["OffscreenESPPulse"] = g_Options.ESP.OffscreenESPPulse;
			j["ESP"]["OffscreenESPRange"] = g_Options.ESP.OffscreenESPRange;
			j["ESP"]["OffscreenESPColor"] = ColorToJson(g_Options.ESP.OffscreenESPColor);
			j["ESP"]["HealthBarp"] = g_Options.ESP.HealthBarp;
			j["ESP"]["ArmorBarp"] = g_Options.ESP.ArmorBarp;
			j["ESP"]["HealthBarColor2"] = ColorToJson(g_Options.ESP.HealthBarColor2);
			j["ESP"]["ArmorBarColor2"] = ColorToJson(g_Options.ESP.ArmorBarColor2);
			j["ESP"]["FriendAddKey"] = g_Options.ESP.FriendAddKey;

			// Player
			j["Player"]["God"] = g_Options.Player.God;
			j["Player"]["GodKey"] = g_Options.Player.GodKey;
			j["Player"]["SemiGod"] = g_Options.Player.SemiGod;
			j["Player"]["SemiGodKey"] = g_Options.Player.SemiGodKey;
			j["Player"]["SemiGodHealth"] = g_Options.Player.SemiGodHealth;
			j["Player"]["Passive"] = g_Options.Player.Passive;
			j["Player"]["PassiveKey"] = g_Options.Player.PassiveKey;
			j["Player"]["NoRecoil"] = g_Options.Player.NoRecoil;
			j["Player"]["NoRecoilValue"] = g_Options.Player.NoRecoilValue;
			j["Player"]["NoSpread"] = g_Options.Player.NoSpread;
			j["Player"]["NoSpreadValue"] = g_Options.Player.NoSpreadValue;
			j["Player"]["NoReload"] = g_Options.Player.NoReload;
			j["Player"]["NoReloadValue"] = g_Options.Player.NoReloadValue;
			j["Player"]["RangeModify"] = g_Options.Player.RangeModify;
			j["Player"]["RangeModifyValue"] = g_Options.Player.RangeModifyValue;
			j["Player"]["DamageBoost"] = g_Options.Player.DamageBoost;
			j["Player"]["DamageAmount"] = g_Options.Player.DamageAmount;
			j["Player"]["DamageCap"] = g_Options.Player.DamageCap;
			j["Player"]["InfiniteAmmo"] = g_Options.Player.InfiniteAmmo;
			j["Player"]["SafeRefill"] = g_Options.Player.SafeRefill;
			j["Player"]["noclip"] = g_Options.Player.noclip;
			j["Player"]["NoclipKey"] = g_Options.Player.NoclipKey;
			j["Player"]["noclipspeed"] = g_Options.Player.noclipspeed;
			j["Player"]["PSpeed"] = g_Options.Player.PSpeed;
			j["Player"]["PSpeedAmount"] = g_Options.Player.PSpeedAmount;
			j["Player"]["NoFallDamage"] = g_Options.Player.NoFallDamage;
			j["Player"]["GhostPeekEnabled"] = g_Options.Player.GhostPeekEnabled;
			j["Player"]["Health"] = g_Options.Player.Health;
			j["Player"]["HealthAmmount"] = g_Options.Player.HealthAmmount;
			j["Player"]["HealthKey"] = g_Options.Player.HealthKey;
			j["Player"]["Armor"] = g_Options.Player.Armor;
			j["Player"]["ArmorAmmount"] = g_Options.Player.ArmorAmmount;
			j["Player"]["ArmorKey"] = g_Options.Player.ArmorKey;
			j["Player"]["CamFovModify"] = g_Options.Player.CamFovModify;
			j["Player"]["CamFovAmount"] = g_Options.Player.CamFovAmount;
			j["Player"]["SDamageBoost"] = g_Options.Player.SDamageBoost;
			j["Player"]["SDamageBoostKey"] = g_Options.Player.SDamageBoostKey;
			j["Player"]["SDamageBoostValue"] = g_Options.Player.SDamageBoostValue;
			j["Player"]["Invisible"] = g_Options.Player.Invisible;
			j["Player"]["Nocollision"] = g_Options.Player.Nocollision;
			j["Player"]["Absorption"] = g_Options.Player.Absorption;
			j["Player"]["AbsorptionPercent"] = g_Options.Player.AbsorptionPercent;
			j["Player"]["Shrink"] = g_Options.Player.Shrink;
			j["Player"]["ShrinkAmount"] = g_Options.Player.ShrinkAmount;
			j["Player"]["Freecam"] = g_Options.Player.Freecam;
			j["Player"]["FreecamKey"] = g_Options.Player.FreecamKey;
			j["Player"]["FreecamSpeed"] = g_Options.Player.FreecamSpeed;
			j["Player"]["FixVehicleKey"] = g_Options.Player.FixVehicleKey;
			j["Player"]["TeleportToWaypointKey"] = g_Options.Player.TeleportToWaypointKey;
			j["Player"]["TeleportToSavedLocationKey"] = g_Options.Player.TeleportToSavedLocationKey;
			j["Player"]["FreecamTeleportKey"] = g_Options.Player.FreecamTeleportKey;
			j["Player"]["GhostPeekMarkKey"] = g_Options.Player.GhostPeekMarkKey;
			j["Player"]["GhostPeekReturnKey"] = g_Options.Player.GhostPeekReturnKey;
			j["Player"]["VehicleSpeed"] = g_Options.Player.VehicleSpeed;
			j["Player"]["VehicleSpeedAmount"] = g_Options.Player.VehicleSpeedAmount;
			j["Player"]["ShiftBoost"] = g_Options.Player.ShiftBoost;
			j["Player"]["ShiftBoostKey"] = g_Options.Player.ShiftBoostKey;
			j["Player"]["ShiftBoostAccel"] = g_Options.Player.ShiftBoostAccel;
			j["Player"]["ShiftBoostMaxSpeed"] = g_Options.Player.ShiftBoostMaxSpeed;
			j["Player"]["VehicleGod"] = g_Options.Player.VehicleGod;
			j["Player"]["HasSavedLocation"] = g_Options.Player.HasSavedLocation;
			j["Player"]["SavedLocation"] = { g_Options.Player.SavedLocation.x, g_Options.Player.SavedLocation.y, g_Options.Player.SavedLocation.z };
			j["Player"]["HasGhostPeekPosition"] = g_Options.Player.HasGhostPeekPosition;
			j["Player"]["GhostPeekPosition"] = { g_Options.Player.GhostPeekPosition.x, g_Options.Player.GhostPeekPosition.y, g_Options.Player.GhostPeekPosition.z };

			// Crosshair
			j["Crosshair"]["enable"] = g_Options.Crosshair.enable;
			j["Crosshair"]["style"] = g_Options.Crosshair.style;
			j["Crosshair"]["size"] = g_Options.Crosshair.size;
			j["Crosshair"]["thickness"] = g_Options.Crosshair.thickness;
			j["Crosshair"]["gap"] = g_Options.Crosshair.gap;
			j["Crosshair"]["color"] = ColorToJson(g_Options.Crosshair.color);

			// Radar
			j["Radar"]["enable"] = g_Options.Radar.enable;
			j["Radar"]["range"] = g_Options.Radar.range;
			j["Radar"]["size"] = g_Options.Radar.size;
			j["Radar"]["showPlayers"] = g_Options.Radar.showPlayers;
			j["Radar"]["showVehicles"] = g_Options.Radar.showVehicles;
			j["Radar"]["showNames"] = g_Options.Radar.showNames;
			j["Radar"]["showWaves"] = g_Options.Radar.showWaves;
			j["Radar"]["animateWaves"] = g_Options.Radar.animateWaves;
			j["Radar"]["position"] = g_Options.Radar.position;
			j["Radar"]["customPosX"] = g_Options.Radar.customPosX;
			j["Radar"]["customPosY"] = g_Options.Radar.customPosY;
			j["Radar"]["useCustomPos"] = g_Options.Radar.useCustomPos;
			j["Radar"]["showDirection"] = g_Options.Radar.showDirection;
			j["Radar"]["circleStyle"] = g_Options.Radar.circleStyle;
			j["Radar"]["backgroundColor"] = ColorToJson(g_Options.Radar.backgroundColor);
			j["Radar"]["borderColor"] = ColorToJson(g_Options.Radar.borderColor);
			j["Radar"]["enemyColor"] = ColorToJson(g_Options.Radar.enemyColor);
			j["Radar"]["friendColor"] = ColorToJson(g_Options.Radar.friendColor);
			j["Radar"]["vehicleColor"] = ColorToJson(g_Options.Radar.vehicleColor);

			// PlayersAround
			j["PlayersAround"]["enable"] = g_Options.PlayersAround.enable;
			j["PlayersAround"]["distance"] = g_Options.PlayersAround.distance;
			j["PlayersAround"]["showDistance"] = g_Options.PlayersAround.showDistance;
			j["PlayersAround"]["posX"] = g_Options.PlayersAround.posX;
			j["PlayersAround"]["posY"] = g_Options.PlayersAround.posY;

			// Exploit
			j["Exploit"]["rocket_boost"] = g_Options.Exploit.rocket_boost;
			j["Exploit"]["jump"] = g_Options.Exploit.jump;
			j["Exploit"]["parachute"] = g_Options.Exploit.parachute;
			j["Exploit"]["Gravity"] = g_Options.Exploit.Gravity;
			j["Exploit"]["GravityCount"] = g_Options.Exploit.GravityCount;
			j["Exploit"]["stealcar"] = g_Options.Exploit.stealcar;
			j["Exploit"]["SuperHandling"] = g_Options.Exploit.SuperHandling;
			j["Exploit"]["FuelToZeroKey"] = g_Options.Exploit.FuelToZeroKey;
			j["Exploit"]["StrafeMacro"] = g_Options.Exploit.StrafeMacro;
			j["Exploit"]["StrafeMacroBind"] = g_Options.Exploit.StrafeMacroBind;
			j["Exploit"]["StrafeMacroDelay"] = g_Options.Exploit.StrafeMacroDelay;
			j["Exploit"]["tpHopDelay"] = g_Options.Exploit.tpHopDelay;

			// Write to file
			std::string filepath = GetConfigDir() + "\\" + name + ".json";
			std::ofstream file(filepath);
			if (!file.is_open()) return false;
			file << j.dump(2);
			file.close();
			return true;
		}
		catch (...) {
			return false;
		}
	}

	bool LoadConfig(const std::string& name)
	{
		try {
			std::string filepath = GetConfigDir() + "\\" + name + ".json";
			std::ifstream file(filepath);
			if (!file.is_open()) return false;

			json j;
			file >> j;
			file.close();

			// Full reset first: load = exactly this file + clean defaults.
			// Without this, stale in-session state (or garbage from older
			// builds) survives a load and features turn on by themselves.
			// Keybinds are NOT part of the file, so they are preserved.
			{
				Options keep = g_Options;
				g_Options = Options();
				g_Options.General.ShutDown = keep.General.ShutDown;
				g_Options.General.MenuKey = keep.General.MenuKey;
				g_Options.Player.GodKey = keep.Player.GodKey;
				g_Options.Player.SemiGodKey = keep.Player.SemiGodKey;
				g_Options.Player.PassiveKey = keep.Player.PassiveKey;
				g_Options.Player.HealthKey = keep.Player.HealthKey;
				g_Options.Player.ArmorKey = keep.Player.ArmorKey;
				g_Options.Player.NoclipKey = keep.Player.NoclipKey;
				g_Options.Player.FreecamKey = keep.Player.FreecamKey;
				g_Options.Player.FixVehicleKey = keep.Player.FixVehicleKey;
				g_Options.Player.TeleportToWaypointKey = keep.Player.TeleportToWaypointKey;
				g_Options.Player.TeleportToSavedLocationKey = keep.Player.TeleportToSavedLocationKey;
				g_Options.Player.FreecamTeleportKey = keep.Player.FreecamTeleportKey;
				g_Options.Player.GhostPeekMarkKey = keep.Player.GhostPeekMarkKey;
				g_Options.Player.GhostPeekReturnKey = keep.Player.GhostPeekReturnKey;
				g_Options.Player.SDamageBoostKey = keep.Player.SDamageBoostKey;
				g_Options.ESP.FriendAddKey = keep.ESP.FriendAddKey;
				g_Options.Exploit.FuelToZeroKey = keep.Exploit.FuelToZeroKey;
				g_Options.Exploit.StrafeMacroBind = keep.Exploit.StrafeMacroBind;
			}

			// Helper macro for safe reads
			#define LOAD_BOOL(section, field) if (j.contains(#section) && j[#section].contains(#field)) g_Options.section.field = j[#section][#field].get<bool>()
			#define LOAD_INT(section, field) if (j.contains(#section) && j[#section].contains(#field)) g_Options.section.field = j[#section][#field].get<int>()
			#define LOAD_FLOAT(section, field) if (j.contains(#section) && j[#section].contains(#field)) g_Options.section.field = j[#section][#field].get<float>()
			#define LOAD_COLOR(section, field) if (j.contains(#section) && j[#section].contains(#field)) JsonToColor(j[#section][#field], g_Options.section.field)
			#define LOAD_VEC3(section, field) if (j.contains(#section) && j[#section].contains(#field) && j[#section][#field].is_array() && j[#section][#field].size() >= 3) { g_Options.section.field.x = j[#section][#field][0].get<float>(); g_Options.section.field.y = j[#section][#field][1].get<float>(); g_Options.section.field.z = j[#section][#field][2].get<float>(); }

			// General
			LOAD_BOOL(General, StreamProof);
			LOAD_BOOL(General, HideOnAltTab);
			LOAD_BOOL(General, ShowActiveFeatures);
			LOAD_INT(General, MenuKey);
			LOAD_INT(General, PanicKey);
			LOAD_FLOAT(General, ThreadDelay);

			// Aimbot
			LOAD_BOOL(Aimbot, enable);
			LOAD_INT(Aimbot, fov);
			LOAD_INT(Aimbot, distance);
			LOAD_FLOAT(Aimbot, xsmooth);
			LOAD_FLOAT(Aimbot, ysmooth);
			LOAD_INT(Aimbot, bone);
			LOAD_INT(Aimbot, key);
			LOAD_BOOL(Aimbot, drawFov);
			LOAD_BOOL(Aimbot, cVisible);
			LOAD_BOOL(Aimbot, prediction);
			LOAD_FLOAT(Aimbot, predictionAmount);
			LOAD_BOOL(Aimbot, humanizedAim);
			LOAD_FLOAT(Aimbot, maxLockTime);
			LOAD_FLOAT(Aimbot, minLockTime);
			LOAD_FLOAT(Aimbot, breakLockChance);
			LOAD_FLOAT(Aimbot, targetSwitchDelay);
			LOAD_FLOAT(Aimbot, jitterAmount);
			LOAD_FLOAT(Aimbot, reactionDelay);
			LOAD_FLOAT(Aimbot, smoothCurvePower);
			LOAD_FLOAT(Aimbot, humanizeFactor);
			LOAD_BOOL(Aimbot, randomBoneSwitch);
			LOAD_INT(Aimbot, boneSwitchInterval);
			LOAD_FLOAT(Aimbot, jitterFrequency);
			LOAD_BOOL(Aimbot, IgnoreDead);
			LOAD_BOOL(Aimbot, IgnoreInvisible);
			LOAD_BOOL(Aimbot, IgnoreFriends);
			if (j.contains("Aimbot") && j["Aimbot"].contains("FovColor"))
				JsonToColor(j["Aimbot"]["FovColor"], g_Options.Aimbot.AimbotFovColor);
			if (j.contains("Aimbot") && j["Aimbot"].contains("bones"))
				for (int i = 0; i < 14 && i < (int)j["Aimbot"]["bones"].size(); i++)
					g_Options.Aimbot.bones[i] = j["Aimbot"]["bones"][i].get<bool>();

			// Silent
			LOAD_BOOL(Silent, enable);
			LOAD_INT(Silent, fov);
			LOAD_INT(Silent, distance);
			LOAD_INT(Silent, bone);
			LOAD_INT(Silent, key);
			LOAD_INT(Silent, misschance);
			LOAD_INT(Silent, legitRadius);
			LOAD_BOOL(Silent, fireOnly);
			LOAD_BOOL(Silent, drawFov);
			LOAD_BOOL(Silent, cVisible);
			LOAD_BOOL(Silent, Magic);
			LOAD_INT(Silent, Magic_key);
			LOAD_BOOL(Silent, WheelSilent);
			LOAD_INT(Silent, WheelSilentKey);
			LOAD_INT(Silent, WheelSilentDistance);
			LOAD_BOOL(Silent, prediction);
			LOAD_FLOAT(Silent, predictionAmount);
			LOAD_BOOL(Silent, showLockedBone);
			LOAD_BOOL(Silent, psltEnabled);
			LOAD_BOOL(Silent, IgnoreDead);
			LOAD_BOOL(Silent, IgnoreInvisible);
			LOAD_BOOL(Silent, IgnoreFriends);
			if (j.contains("Silent") && j["Silent"].contains("FovColor"))
				JsonToColor(j["Silent"]["FovColor"], g_Options.Silent.SilentFovColor);
			if (j.contains("Silent") && j["Silent"].contains("bones"))
				for (int i = 0; i < 14 && i < (int)j["Silent"]["bones"].size(); i++)
					g_Options.Silent.bones[i] = j["Silent"]["bones"][i].get<bool>();

			// Triggerbot
			LOAD_BOOL(Triggerbot, enable);
			LOAD_INT(Triggerbot, key);
			LOAD_INT(Triggerbot, delay);
			LOAD_INT(Triggerbot, fov);
			LOAD_INT(Triggerbot, distance);
			LOAD_INT(Triggerbot, bone);
			LOAD_BOOL(Triggerbot, cVisible);
			LOAD_BOOL(Triggerbot, autoShoot);
			LOAD_BOOL(Triggerbot, IgnoreDead);
			LOAD_BOOL(Triggerbot, IgnoreInvisible);
			LOAD_BOOL(Triggerbot, IgnoreFriends);

			// ESP
			LOAD_BOOL(ESP, enable);
			LOAD_BOOL(ESP, visible);
			LOAD_INT(ESP, MaxDistance);
			LOAD_BOOL(ESP, Box);
			LOAD_BOOL(ESP, BoxDashed);
			LOAD_BOOL(ESP, Skeleton);
			LOAD_BOOL(ESP, Name);
			LOAD_BOOL(ESP, ShowID);
			LOAD_BOOL(ESP, ShowGender);
			LOAD_BOOL(ESP, HeadCircle);
			LOAD_BOOL(ESP, FilledBox);
			LOAD_BOOL(ESP, HealthBar);
			LOAD_BOOL(ESP, ArmorBar);
			LOAD_BOOL(ESP, WeaponName);
			LOAD_BOOL(ESP, DistanceESP);
			LOAD_BOOL(ESP, SnapLines);
			LOAD_BOOL(ESP, Arrow);
			LOAD_BOOL(ESP, OffscreenESP);
			LOAD_BOOL(ESP, ShowDamage);
			LOAD_INT(ESP, ShowDamageSize);
			LOAD_BOOL(ESP, HitMarker);
			LOAD_BOOL(ESP, HitLog);
			LOAD_BOOL(ESP, HitSound);
			LOAD_BOOL(ESP, KillSound);
			LOAD_BOOL(ESP, HitParticles);
			LOAD_BOOL(ESP, AimingAtYou);
			LOAD_BOOL(ESP, VehicleESP);
			LOAD_BOOL(ESP, ShowFriends);
			LOAD_COLOR(ESP, BoxColor);
			LOAD_COLOR(ESP, SkeletonColor);
			LOAD_COLOR(ESP, NameColor);
			LOAD_COLOR(ESP, DistanceColor);
			LOAD_COLOR(ESP, WeaponNameColor);
			LOAD_COLOR(ESP, HealthBarColor);
			LOAD_COLOR(ESP, ArmorBarColor);
			LOAD_COLOR(ESP, FriendColor);
			LOAD_COLOR(ESP, LockedColor);
			LOAD_COLOR(ESP, InvisibleColor);
			LOAD_COLOR(ESP, FilledBoxColor);
			LOAD_COLOR(ESP, AimingAtYouColor);
			LOAD_COLOR(ESP, SnaplinesColor);
			LOAD_COLOR(ESP, IDColor);
			LOAD_COLOR(ESP, HitParticleColor);
			LOAD_COLOR(ESP, HeadCircleColor);
			LOAD_COLOR(ESP, CorneredBoxColor);
			LOAD_COLOR(ESP, VehicleColor);
			LOAD_BOOL(ESP, CorneredBox);
			LOAD_BOOL(ESP, VehicleBox);
			LOAD_BOOL(ESP, VehicleName);
			LOAD_BOOL(ESP, VehicleDistance);
			LOAD_BOOL(ESP, VehicleHealthBar);
			LOAD_INT(ESP, VehicleMaxDistance);
			LOAD_INT(ESP, NamePosition);
			LOAD_INT(ESP, DistancePosition);
			LOAD_INT(ESP, WeaponPosition);
			LOAD_INT(ESP, IDPosition);
			LOAD_INT(ESP, HealthBarPosition);
			LOAD_INT(ESP, ArmorBarPosition);
			LOAD_INT(ESP, baropt);
			LOAD_BOOL(ESP, OffscreenESP);
			LOAD_BOOL(ESP, OffscreenESPPulse);
			LOAD_FLOAT(ESP, OffscreenESPRange);
			LOAD_COLOR(ESP, OffscreenESPColor);
			LOAD_BOOL(ESP, HealthBarp);
			LOAD_BOOL(ESP, ArmorBarp);
			LOAD_COLOR(ESP, HealthBarColor2);
			LOAD_COLOR(ESP, ArmorBarColor2);
			LOAD_INT(ESP, FriendAddKey);

			// Player
			LOAD_BOOL(Player, God);
			LOAD_INT(Player, GodKey);
			LOAD_BOOL(Player, SemiGod);
			LOAD_INT(Player, SemiGodKey);
			LOAD_FLOAT(Player, SemiGodHealth);
			LOAD_BOOL(Player, Passive);
			LOAD_INT(Player, PassiveKey);
			LOAD_BOOL(Player, NoRecoil);
			LOAD_FLOAT(Player, NoRecoilValue);
			LOAD_BOOL(Player, NoSpread);
			LOAD_FLOAT(Player, NoSpreadValue);
			LOAD_BOOL(Player, NoReload);
			LOAD_FLOAT(Player, NoReloadValue);
			LOAD_BOOL(Player, RangeModify);
			LOAD_FLOAT(Player, RangeModifyValue);
			LOAD_BOOL(Player, DamageBoost);
			LOAD_FLOAT(Player, DamageAmount);
			LOAD_BOOL(Player, DamageCap);
			LOAD_BOOL(Player, InfiniteAmmo);
			LOAD_BOOL(Player, SafeRefill);
			LOAD_BOOL(Player, noclip);
			LOAD_INT(Player, NoclipKey);
			LOAD_FLOAT(Player, noclipspeed);
			LOAD_BOOL(Player, PSpeed);
			LOAD_FLOAT(Player, PSpeedAmount);
			LOAD_BOOL(Player, NoFallDamage);
			LOAD_BOOL(Player, GhostPeekEnabled);
			LOAD_BOOL(Player, Health);
			LOAD_FLOAT(Player, HealthAmmount);
			LOAD_INT(Player, HealthKey);
			LOAD_BOOL(Player, Armor);
			LOAD_FLOAT(Player, ArmorAmmount);
			LOAD_INT(Player, ArmorKey);
			LOAD_BOOL(Player, CamFovModify);
			LOAD_FLOAT(Player, CamFovAmount);
			LOAD_BOOL(Player, SDamageBoost);
			LOAD_INT(Player, SDamageBoostKey);
			LOAD_FLOAT(Player, SDamageBoostValue);
			LOAD_BOOL(Player, Invisible);
			LOAD_BOOL(Player, Nocollision);
			LOAD_BOOL(Player, Absorption);
			LOAD_FLOAT(Player, AbsorptionPercent);
			LOAD_BOOL(Player, Shrink);
			LOAD_FLOAT(Player, ShrinkAmount);
			LOAD_BOOL(Player, Freecam);
			LOAD_INT(Player, FreecamKey);
			LOAD_FLOAT(Player, FreecamSpeed);
			LOAD_INT(Player, FixVehicleKey);
			LOAD_INT(Player, TeleportToWaypointKey);
			LOAD_INT(Player, TeleportToSavedLocationKey);
			LOAD_INT(Player, FreecamTeleportKey);
			LOAD_INT(Player, GhostPeekMarkKey);
			LOAD_INT(Player, GhostPeekReturnKey);
			LOAD_BOOL(Player, VehicleSpeed);
			LOAD_FLOAT(Player, VehicleSpeedAmount);
			LOAD_BOOL(Player, ShiftBoost);
			LOAD_INT(Player, ShiftBoostKey);
			LOAD_FLOAT(Player, ShiftBoostAccel);
			LOAD_FLOAT(Player, ShiftBoostMaxSpeed);
			LOAD_BOOL(Player, VehicleGod);
			LOAD_BOOL(Player, HasSavedLocation);
			LOAD_VEC3(Player, SavedLocation);
			LOAD_BOOL(Player, HasGhostPeekPosition);
			LOAD_VEC3(Player, GhostPeekPosition);

			// Crosshair
			LOAD_BOOL(Crosshair, enable);
			LOAD_INT(Crosshair, style);
			LOAD_FLOAT(Crosshair, size);
			LOAD_FLOAT(Crosshair, thickness);
			LOAD_FLOAT(Crosshair, gap);
			LOAD_COLOR(Crosshair, color);

			// Radar
			LOAD_BOOL(Radar, enable);
			LOAD_INT(Radar, range);
			LOAD_INT(Radar, size);
			LOAD_BOOL(Radar, showPlayers);
			LOAD_BOOL(Radar, showVehicles);
			LOAD_BOOL(Radar, showNames);
			LOAD_BOOL(Radar, showWaves);
			LOAD_BOOL(Radar, animateWaves);
			LOAD_INT(Radar, position);
			LOAD_FLOAT(Radar, customPosX);
			LOAD_FLOAT(Radar, customPosY);
			LOAD_BOOL(Radar, useCustomPos);
			LOAD_BOOL(Radar, showDirection);
			LOAD_BOOL(Radar, circleStyle);
			LOAD_COLOR(Radar, backgroundColor);
			LOAD_COLOR(Radar, borderColor);
			LOAD_COLOR(Radar, enemyColor);
			LOAD_COLOR(Radar, friendColor);
			LOAD_COLOR(Radar, vehicleColor);

			// PlayersAround
			LOAD_BOOL(PlayersAround, enable);
			LOAD_INT(PlayersAround, distance);
			LOAD_BOOL(PlayersAround, showDistance);
			LOAD_FLOAT(PlayersAround, posX);
			LOAD_FLOAT(PlayersAround, posY);

			// Exploit
			LOAD_BOOL(Exploit, rocket_boost);
			LOAD_BOOL(Exploit, jump);
			LOAD_BOOL(Exploit, parachute);
			LOAD_BOOL(Exploit, Gravity);
			LOAD_FLOAT(Exploit, GravityCount);
			LOAD_BOOL(Exploit, stealcar);
			LOAD_BOOL(Exploit, SuperHandling);
			LOAD_INT(Exploit, FuelToZeroKey);
			LOAD_BOOL(Exploit, StrafeMacro);
			LOAD_INT(Exploit, StrafeMacroBind);
			LOAD_INT(Exploit, StrafeMacroDelay);
			LOAD_INT(Exploit, tpHopDelay);

			#undef LOAD_BOOL
			#undef LOAD_INT
			#undef LOAD_FLOAT
			#undef LOAD_COLOR
			#undef LOAD_VEC3

			return true;
		}
		catch (...) {
			return false;
		}
	}

	bool DeleteConfig(const std::string& name)
	{
		try {
			std::string filepath = GetConfigDir() + "\\" + name + ".json";
			return fs::remove(filepath);
		}
		catch (...) {
			return false;
		}
	}

} // namespace Config
} // namespace Cheat
