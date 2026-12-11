#include "Settings.h"

#include "Construction.h"
#include "Diagnostics.h"
#include "../../Utils/Json.hpp"

#include <Windows.h>
#include <cmath>
#include <limits>
#include <type_traits>

namespace Horion::Win32 {
namespace {

using Json = nlohmann::json;
constexpr DWORD maxSettingsBytes = 128 * 1024;
constexpr int settingsVersion = 1;

struct ReadSettings {
	const Json& object;

	void operator()(const char* key, bool& value) const {
		const auto field = object.find(key);
		if (field != object.end() && field->is_boolean()) value = field->get<bool>();
	}

	void operator()(const char* key, std::string& value) const {
		const auto field = object.find(key);
		if (field == object.end() || !field->is_string()) return;
		const auto& text = field->get_ref<const std::string&>();
		if (text.size() <= 256 && text.find_first_of("\r\n\0", 0, 3) == text.npos) value = text;
	}

	template <typename T, typename Min, typename Max>
	void operator()(const char* key, T& value, Min min, Max max) const {
		const auto field = object.find(key);
		if (field == object.end() || !field->is_number()) return;
		const auto number = field->get<double>();
		if constexpr (std::is_floating_point_v<T>) {
			if (!std::isfinite(number) || std::abs(number) > std::numeric_limits<T>::max()) return;
			const auto rounded = static_cast<T>(number);
			if (rounded >= min && rounded <= max) value = rounded;
		} else if (field->is_number_integer() && number >= static_cast<double>(min) && number <= static_cast<double>(max)) {
			value = static_cast<T>(number);
		}
	}
};

struct WriteSettings {
	Json& object;

	template <typename T, typename... Bounds>
	void operator()(const char* key, const T& value, Bounds...) const {
		if constexpr (std::is_enum_v<T>) object[key] = static_cast<int>(value);
		else object[key] = value;
	}
};

template <typename Group, typename Modules, typename Entries>
void moduleSwitches(Group field, Modules& modules, const Entries& entries, unsigned skip = Entries{}.size()) {
	for (unsigned i = 0; i < entries.size(); ++i) {
		if (i != skip) field(entries[i].name.data(), modules[i]);
	}
}

template <typename Tools, typename Section>
void settingsFields(Tools& tools, Section section) {
	section("AutoBuilder", [&](auto field) {
		auto& s = tools.builder;
		field("enabled", s.enabled);
		field("blockLength", s.blockLengthText);
		field("repeatText", s.repeatText);
		field("block", s.blockText);
		field("repeat", s.repeat, 1, 1000);
		field("gap", s.gap, 0, 64);
		bool sticky = s.mode == BuilderMode::Sticky;
		field("stickyMode", sticky);
		if constexpr (!std::is_const_v<Tools>) if (sticky) s.mode = BuilderMode::Sticky;
		field("mode", s.mode, BuilderMode::Line, BuilderMode::Shapes);
		field("stickyType", s.stickyType, BuilderShell::Solid, BuilderShell::Frame);
		field("stickyFaceOffset", s.stickyFaceOffset);
		field("noBlockPlace", s.noBlockPlace);
		field("shape", s.shape, BuilderShape::Cube, BuilderShape::Sphere);
		field("cubeType", s.cubeType, BuilderShell::Solid, BuilderShell::Frame);
		field("sphereType", s.sphereType, BuilderShell::Solid, BuilderShell::Hollow);
		field("cubeLength", s.cubeLengthText);
		field("cubeWidth", s.cubeWidthText);
		field("cubeHeight", s.cubeHeightText);
		field("sphereRadius", s.sphereRadiusText);
		field("sphereSquash", s.sphereSquash, 0, 100);
		field("sphereSquashAxis", s.sphereSquashAxis, 0, 2);
		field("sphereSquashAxis2", s.sphereSquashAxis2, 0, 3);
		field("lockDirection", s.lockDirection);
		field("verticalDirection", s.verticalDirection);
		field("useBlockData", s.useBlockData);
		field("blockData", s.blockData, 0, 255);
		field("blockDataText", s.blockDataText);
		field("airWhenNoBlock", s.airWhenNoBlock);
		field("undoHotkeys", s.undoHotkeys);
		field("commandsPerTick", s.commandsPerTick, 1, 100);
		field("tickingArea", s.tickingArea);
		field("probeFarEnd", s.probeFarEnd);
		field("chatMessages", s.chatMessages);
		field("renderSelection", s.renderSelection);
		field("renderAlpha", s.renderAlpha, .05f, 1.f);
	});
	section("Schematic", [&](auto field) {
		auto& s = tools.builder.schematic;
		field("x", s.x);
		field("y", s.y);
		field("z", s.z);
		field("optimize", s.optimize);
		field("includeAir", s.includeAir);
		field("includeWater", s.includeWater);
		field("dryWaterlogged", s.dryWaterlogged);
		field("includeLava", s.includeLava);
		field("includeVoid", s.includeVoid);
		field("atAim", s.atAim);
	});
	section("ModManager", [&](auto field) {
		auto& s = tools.modManager;
		field("enabled", s.enabled);
		for (unsigned i = 0; i < gameModCount; ++i) field(gameModNames[i].data(), s.options[i]);
	});
	section("AutoCords", [&](auto field) {
		auto& s = tools.cords;
		field("enabled", s.enabled);
		field("mode", s.mode, CordsMode::SetBlock, CordsMode::TestForBlocks);
		field("cloneMask", s.cloneMask, CloneMask::None, CloneMask::Replace);
		field("cloneMove", s.cloneMove, CloneMove::None, CloneMove::Normal);
		field("structure", s.structure, StructureMode::None, StructureMode::Save);
		field("teleportBackToOrigin", s.teleportBackToOrigin);
		field("axeToolMode", s.axeToolMode);
		field("renderSelection", s.renderSelection);
		field("renderAlpha", s.renderAlpha, .05f, 1.f);
		field("giveBlockItem", s.giveBlockItem);
	});
	section("HUD", [&](auto field) {
		auto& s = tools.hud;
		field("enabled", s.enabled);
		field("coordinates", s.coordinates);
		field("scale", s.scale, .5f, 1.5f);
		field("tabGui", s.tabGui);
		field("arrayList", s.arrayList);
		field("clickToggle", s.clickToggle);
		field("watermark", s.watermark);
		field("keybinds", s.keybinds);
		field("armor", s.armor);
		field("keystrokes", s.keystrokes);
		field("fps", s.fps);
		field("cps", s.cps);
		field("alwaysShow", s.alwaysShow);
	});
	section("Compass", [&](auto field) {
		auto& s = tools.compass;
		field("enabled", s.enabled);
		field("opacity", s.opacity, CompassSettings::minOpacity, CompassSettings::maxOpacity);
		field("range", s.range, CompassSettings::minRange, CompassSettings::maxRange);
		field("useXZ", s.useXZ);
		field("showWaypoints", s.showWaypoints);
	});
	section("Visual", [&](auto field) {
		auto& s = tools.visual;
		field("showTooltips", s.showTooltips);
		field("ESP", s.entityOutline);
		field("outlineRainbow", s.outlineRainbow);
		field("mobOutline", s.mobOutline);
		field("outline2d", s.outline2d);
		field("Tracer", s.pathLine);
		field("NameTags", s.namePlates);
		field("displayArmor", s.displayArmor);
		field("Radar", s.minimap);
		field("minimapGrid", s.minimapGrid);
		field("minimapSize", s.minimapSize, 50, 200);
		field("minimapPixel", s.minimapPixel, 2.f, 4.f);
		field("minimapZoom", s.minimapZoom, .25f, 4.f);
		field("minimapBackground", s.minimapBackground, .1f, 1.f);
		field("minimapOpacity", s.minimapOpacity, .1f, 1.f);
		field("ChestESP", s.chestOutline);
		field("Xray", s.oreHighlight);
		field("Waypoints", s.waypoints);
		field("interdimensional", s.interdimensional);
		field("waypointCoords", s.waypointCoords);
		field("waypointSize", s.waypointSize, .3f, 1.6f);
		field("TimeChanger", s.timeChanger);
		field("dayFraction", s.dayFraction, .1f, 1.f);
		field("Freelook", s.freelook);
		field("NoHurtcam", s.shakeControl);
	});
	section("LocalView", [&](auto field) {
		auto& s = tools.localView;
		field("BuildReach", s.buildReach);
		field("localReach", s.localReach, LocalViewSettings::minReach, LocalViewSettings::maxReach);
		field("FullBright", s.fullBright);
		field("sky", s.sky, SkyMode::Vanilla, SkyMode::Rainbow);
		field("Zoom", s.zoom);
		field("smoothZoom", s.smoothZoom);
		field("zoomFactor", s.zoomFactor, LocalViewSettings::minZoom, LocalViewSettings::maxZoom);
		field("Timer", s.timeScale);
		field("ticksPerSecond", s.ticksPerSecond, LocalViewSettings::minTickRate, LocalViewSettings::maxTickRate);
	});
	section("NBT", [&](auto field) {
		field("Nbt", tools.nbt.inspectMob);
		field("NbtReadFix", tools.nbt.fullItemRead);
	});
	section("World", [&](auto field) {
		auto& s = tools.worldTools;
		field("Scaffold", s.bridge);
		field("bridgeSpoof", s.bridgeSpoof);
		field("Tower", s.pillar);
		field("pillarMotion", s.pillarMotion, .3f, 1.f);
		field("Nuker", s.area);
		field("autoDestroy", s.autoDestroy);
		field("veinMiner", s.veinMiner);
		field("radius", s.radius, 1, WorldToolSettings::maxRadius);
		field("InstaBreak", s.fastBreak);
		field("breakSpeed", s.breakSpeed, 2, WorldToolSettings::maxBreakSpeed);
	});
	section("Movement", [&](auto field) {
		auto& s = tools.movement;
		moduleSwitches(field, s.modules, moveEntries, static_cast<unsigned>(MoveModule::FollowPath));
		field("sprintAllDirections", s.sprintAllDirections);
		field("legacyJump", s.legacyJump);
		field("avoidOvershooting", s.avoidOvershooting);
		field("slideSpeed", s.slideSpeed, 1.f, 3.f);
		field("hopSpeed", s.hopSpeed, .1f, .8f);
		field("jumpHeight", s.jumpHeight, .5f, 5.f);
		field("fallSpeed", s.fallSpeed, -2.f, 1.f);
		field("sprintSpeed", s.sprintSpeed, .1f, 3.f);
		field("stepHeight", s.stepHeight, 1.f, 10.f);
		field("thrustSpeed", s.thrustSpeed, .2f, 3.f);
		field("climbSpeed", s.climbSpeed, .1f, 1.f);
		field("knockbackLinear", s.knockbackLinear, 0.f, 1.f);
		field("knockbackHeight", s.knockbackHeight, 0.f, 1.f);
		field("voidDistance", s.voidDistance, 1, 20);
	});
	section("Player", [&](auto field) {
		auto& s = tools.playerTools;
		moduleSwitches(field, s.modules, playerEntries);
		field("chestRange", s.chestRange, 1, 10);
		field("stackLimit", s.stackLimit, 1, 64);
		field("eatTicks", s.eatTicks, 5, 20);
		field("lootCloseDelay", s.lootCloseDelay, 0, 20);
		field("lootUsefulOnly", s.lootUsefulOnly);
		field("playersOnly", s.playersOnly);
		field("requireName", s.requireName);
		field("keepTools", s.keepTools);
		field("keepArmor", s.keepArmor);
		field("keepFood", s.keepFood);
		field("keepBlocks", s.keepBlocks);
		field("keepOther", s.keepOther);
		field("autoSort", s.autoSort);
	});
	section("Combat", [&](auto field) {
		auto& s = tools.combat;
		moduleSwitches(field, s.modules, combatEntries);
		field("rightClick", s.rightClick);
		field("weapons", s.weapons);
		field("hold", s.hold);
		field("autoDelay", s.autoDelay, 0, 20);
		field("clickDelay", s.clickDelay, 0, 20);
		field("meleeDelay", s.meleeDelay, 0, 20);
		field("predict", s.predict);
		field("visualize", s.visualize);
		field("autoPlaceCrystal", s.autoPlaceCrystal);
		field("crystalRange", s.crystalRange, 1, 10);
		field("boxWidth", s.boxWidth, .6f, 10.f);
		field("boxHeight", s.boxHeight, 1.8f, 10.f);
		field("reach", s.reach, 3.f, 7.f);
		field("meleeRange", s.meleeRange, 2.f, 7.f);
		field("multiTarget", s.multiTarget);
		field("autoWeapon", s.autoWeapon);
		field("hurtTime", s.hurtTime);
		field("aimRange", s.aimRange, 3.f, 8.f);
		field("horizontalSpeed", s.horizontalSpeed, 10.f, 90.f);
		field("verticalSpeed", s.verticalSpeed, 10.f, 90.f);
		field("horizontalCone", s.horizontalCone, 20.f, 180.f);
		field("verticalCone", s.verticalCone, 20.f, 180.f);
		field("requireClick", s.requireClick);
		field("requireWeapon", s.requireWeapon);
		field("aimVertical", s.aimVertical);
		field("aimLock", s.aimLock);
		field("sameColor", s.sameColor);
	});
	section("Misc", [&](auto field) {
		auto& s = tools.misc;
		moduleSwitches(field, s.modules, miscEntries, static_cast<unsigned>(MiscModule::Freecam));
		field("autoBreakRange", s.autoBreakRange, 1, 10);
		field("repeatDelay", s.repeatDelay, 1, 10);
		field("beds", s.beds);
		field("eggs", s.eggs);
		field("cakes", s.cakes);
		field("chests", s.chests);
		field("barrels", s.barrels);
		field("onlyHand", s.onlyHand);
		field("randomRoll", s.randomRoll);
		field("fastItemLerp", s.fastItemLerp);
		field("chatText", s.chatText);
	});
}

std::string encode(const Construction& tools, const Keybinds& keybinds) {
	Json document = {{"version", settingsVersion}};
	settingsFields(tools, [&](const char* name, auto section) { section(WriteSettings{document[name]}); });
	document["Keybinds"] = keybinds;
	if (!tools.pendingAreaRemovals.empty()) {
		auto& leases = document["BuildAreas"] = Json::array();
		for (const auto& lease : tools.pendingAreaRemovals)
			leases.push_back({{"save", lease.save}, {"dimension", lease.dimension}, {"name", lease.name}});
	}
	return document.dump(2) + '\n';
}

bool readSettings(const std::wstring& path, Construction& tools) {
	const auto file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
	                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
	std::array<char, maxSettingsBytes + 1> bytes;
	DWORD size = 0;
	const bool read = ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &size, nullptr) != FALSE;
	CloseHandle(file);
	if (!read || size > maxSettingsBytes) return false;
	const auto document = Json::parse(bytes.data(), bytes.data() + size, nullptr, false);
	if (!document.is_object()) return false;
	const auto version = document.find("version");
	if (version == document.end() || !version->is_number_integer() || *version != settingsVersion) return false;
	settingsFields(tools, [&](const char* name, auto section) {
		const auto group = document.find(name);
		if (group != document.end() && group->is_object()) section(ReadSettings{*group});
	});
	const auto keybinds = document.find("Keybinds");
	if (keybinds != document.end() && keybinds->is_object() && keybinds->size() <= 128) {
		tools.keybinds.clear();
		for (auto it = keybinds->begin(); it != keybinds->end(); ++it) {
			if (it.key().empty() || it.key().size() > 48 || !it->is_number_integer()) continue;
			const auto n = it->get<double>();
			if (n < 0 || n > 0x7ff) continue;
			auto key = unpackedKey(static_cast<unsigned>(n));
			key.key = normalizeKey(key.key);
			if (!reserved(key)) tools.keybinds[it.key()] = key.key ? packedKey(key) : 0;
		}
	}
	const auto leases = document.find("BuildAreas");
	if (leases != document.end() && leases->is_array() && leases->size() <= 32) {
		tools.pendingAreaRemovals.clear();
		for (const auto& lease : *leases) {
			if (!lease.is_object()) continue;
			const auto save = lease.find("save"), dimension = lease.find("dimension"), name = lease.find("name");
			if (save == lease.end() || !save->is_string() || dimension == lease.end() || !dimension->is_number_integer() ||
			    name == lease.end() || !name->is_string()) continue;
			const auto& savedWorld = save->get_ref<const std::string&>();
			const auto& area = name->get_ref<const std::string&>();
			const auto dim = dimension->get<double>();
			if (savedWorld.empty() || savedWorld.size() > 1024 || dim < 0 || dim > 2 || area.size() <= 9 || area.size() > 48 ||
			    area.compare(0, 9, "bh_build_") != 0 || area.find_first_not_of("0123456789_", 9) != std::string::npos) continue;
			tools.pendingAreaRemovals.push_back({savedWorld, static_cast<int>(dim), area});
		}
	}
	return true;
}

bool replaceSettings(const std::wstring& path, std::string_view bytes) {
	if (bytes.size() > maxSettingsBytes) return false;
	const auto temp = path + L".tmp-" + std::to_wstring(GetCurrentProcessId());
	const auto file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE) return false;
	DWORD written = 0;
	const bool complete = WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) &&
	                      written == bytes.size() && FlushFileBuffers(file);
	CloseHandle(file);
	if (complete && MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
	DeleteFileW(temp.c_str());
	return false;
}

}  // namespace

std::wstring desktopSettingsFolder(DesktopHost host) {
	const DWORD capacity = GetEnvironmentVariableW(L"APPDATA", nullptr, 0);
	if (!capacity) return {};
	std::wstring folder(capacity, L'\0');
	const DWORD length = GetEnvironmentVariableW(L"APPDATA", folder.data(), capacity);
	if (!length || length >= capacity) return {};
	folder.resize(length);
	return folder + (host == DesktopHost::Win32Craft ? L"\\MinecraftPE\\games\\Horion" : L"\\MinecraftPE_Netease\\Horion");
}

void SettingsStore::load(const std::wstring& folder, Construction& tools) noexcept {
	if (folder.empty()) return;
	try {
		if (!CreateDirectoryW(folder.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) {
			Diagnostics::write("Settings: cannot open %ls.", folder.c_str());
			return;
		}
		auto file = folder + L"\\settings.json";
		if (!readSettings(file, tools)) {
			Diagnostics::write("Settings: unreadable or unsupported file left intact: %ls.", file.c_str());
			return;
		}
		savedKeybinds = tools.keybinds;
		saved = encode(tools, savedKeybinds);
		path = std::move(file);
		Diagnostics::write("Settings: using %ls.", path.c_str());
	} catch (...) {
		Diagnostics::write("Settings: could not load desktop settings.");
	}
}

bool SettingsStore::save(const Construction& tools, bool saveKeybinds) noexcept {
	if (path.empty()) return false;
	try {
		auto bytes = encode(tools, saveKeybinds ? tools.keybinds : savedKeybinds);
		if (bytes == saved) return true;
		if (replaceSettings(path, bytes)) {
			if (saveKeybinds) savedKeybinds = tools.keybinds;
			saved = std::move(bytes);
			reportedSaveFailure = false;
			return true;
		}
	} catch (...) {}
	if (!reportedSaveFailure) {
		reportedSaveFailure = true;
		Diagnostics::write("Settings: could not save %ls.", path.c_str());
	}
	return false;
}

}  // namespace Horion::Win32
