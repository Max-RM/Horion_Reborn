#include "../Horion/Common/Construction.h"
#include "../Horion/Common/Settings.h"

#include <Windows.h>
#include <filesystem>
#include <fstream>
#include <iostream>

using namespace Horion::Win32;
namespace fs = std::filesystem;

static bool check(bool value, const char* label) {
	if (!value) std::cerr << label << '\n';
	return value;
}

static std::string read(const fs::path& path) {
	std::ifstream file(path, std::ios::binary);
	return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

int wmain(int argc, wchar_t** argv) {
	if (argc != 2) return 2;
	const auto root = fs::path(argv[1]) / (L"profile-" + std::to_wstring(GetCurrentProcessId()));
	if (!fs::create_directory(root) || !SetEnvironmentVariableW(L"APPDATA", root.c_str())) return 2;
	struct TemporaryFolder {
		fs::path root;
		~TemporaryFolder() { std::error_code error; fs::remove_all(root, error); }
	} temporary{root};
	const auto craft = desktopSettingsFolder(DesktopHost::Win32Craft);
	const auto desktop = desktopSettingsFolder(DesktopHost::McChinaDev);
	if (!check(craft == root.wstring() + L"\\MinecraftPE\\games\\Horion" &&
	           desktop == root.wstring() + L"\\MinecraftPE_Netease\\Horion", "Desktop config roots must be separate")) return 1;
	fs::create_directories(fs::path(craft).parent_path() / L"com.mojang");
	fs::create_directories(fs::path(desktop).parent_path() / L"minecraftWorlds");
	const auto path = fs::path(desktop) / L"settings.json";
	Construction tools;
	SettingsStore store;
	store.load(desktop, tools);
	store.save(tools);
	if (!check(!fs::exists(path), "Unchanged defaults should not overwrite a settings file")) return 1;
	tools.builder.enabled = true;
	tools.builder.blockText = "minecraft:stone";
	tools.cords.cloneMask = CloneMask::Filtered;
	tools.hud.coordinates = true;
	tools.compass.opacity = .3f;
	tools.worldTools.bridgeSpoof = true;
	tools.localView.localReach = 48.5f;
	tools.localView.sky = SkyMode::Rainbow;
	tools.movement[MoveModule::HighJump] = true;
	tools.movement[MoveModule::FollowPath] = true;
	tools.visual.minimapZoom = 2.75f;
	tools.playerTools[PlayerModule::AutoArmor] = true;
	tools.builder.mode = BuilderMode::Schematic;
	tools.builder.schematic.x = "~-12";
	tools.modManager.enabled = true;
	tools.modManager.options[static_cast<unsigned>(GameMod::Fill)] = true;
	tools.keybinds["AutoBuilder"] = packedKey({'K', Ctrl | Shift});
	tools.pendingAreaRemovals.push_back({"worlds/fixture", 1, "bh_build_123_0"});
	store.save(tools);
	Construction reloaded;
	SettingsStore{}.load(desktop, reloaded);
	if (!check(reloaded.builder.enabled && reloaded.builder.blockText == "minecraft:stone" && reloaded.cords.cloneMask == CloneMask::Filtered &&
	           reloaded.hud.coordinates && reloaded.compass.opacity == .3f && reloaded.worldTools.bridgeSpoof &&
	           reloaded.localView.localReach == 48.5f && reloaded.localView.sky == SkyMode::Rainbow && reloaded.visual.minimapZoom == 2.75f &&
	           reloaded.playerTools[PlayerModule::AutoArmor] && reloaded.movement[MoveModule::HighJump] && !reloaded.movement[MoveModule::FollowPath],
	           "Reload must restore durable settings without an active route")) return 1;
	if (!check(reloaded.builder.mode == BuilderMode::Schematic && reloaded.builder.schematic.x == "~-12" &&
	           reloaded.modManager.mask() == gameModBit(GameMod::Fill) && reloaded.pendingAreaRemovals.size() == 1 &&
	           reloaded.pendingAreaRemovals[0].name == "bh_build_123_0" && reloaded.keybinds.empty(),
	           "Save the present build options and recovery journal without saving an unsaved chord")) return 1;
	if (!check(store.save(tools, true), "Explicit save writes a chord")) return 1;
	SettingsStore{}.load(desktop, reloaded);
	if (!check(reloaded.keybinds == tools.keybinds, "Reload the exact key chord after explicit save")) return 1;
	Construction win32Craft;
	SettingsStore{}.load(craft, win32Craft);
	if (!check(!win32Craft.builder.enabled && win32Craft.localView.localReach == LocalViewSettings::minReach,
	           "One host must not load the other host's settings")) return 1;
	const auto saved = read(path);
	const auto reader = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (reader == INVALID_HANDLE_VALUE) return 2;
	tools.hud.scale = 1.25f;
	store.save(tools);
	CloseHandle(reader);
	if (!check(!saved.empty() && read(path) == saved, "A failed replacement must leave the previous file intact")) return 1;
	store.save(tools);
	Construction retried;
	SettingsStore{}.load(desktop, retried);
	if (!check(retried.hud.scale == 1.25f, "Retry the same settings change after a failed replacement")) return 1;
	std::ofstream(path, std::ios::binary) << R"({"version":1,"AutoBuilder":{"stickyMode":true},"LocalView":{"localReach":9000,"sky":5,"FullBright":true},"Visual":{"waypointSize":0.3},"HUD":{"coordinates":123}})";
	Construction partial;
	SettingsStore{}.load(desktop, partial);
	if (!check(partial.localView.localReach == LocalViewSettings::minReach && partial.localView.sky == SkyMode::Vanilla &&
	           partial.localView.fullBright && partial.visual.waypointSize == .3f && !partial.hud.coordinates,
	           "Malformed or out-of-range fields must not block valid fields")) return 1;
	if (!check(partial.builder.mode == BuilderMode::Sticky, "Migrate the previous stickyMode flag")) return 1;
	constexpr std::string_view future = R"({"version":2,"HUD":{"coordinates":true}})";
	for (const auto content : {future, std::string_view{"{invalid"}}) {
		std::ofstream(path, std::ios::binary) << content;
		Construction defaults;
		SettingsStore unknown;
		unknown.load(desktop, defaults);
		defaults.builder.enabled = true;
		unknown.save(defaults);
		if (!check(!defaults.hud.coordinates && read(path) == content, "Unreadable and newer files must be left intact")) return 1;
	}
	return 0;
}
