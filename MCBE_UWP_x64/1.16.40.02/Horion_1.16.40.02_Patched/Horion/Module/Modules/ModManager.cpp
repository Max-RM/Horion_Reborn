#include "ModManager.h"

#include <Windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "../../../Utils/Logger.h"
#include "../../../Utils/Utils.h"

// ---------------------------------------------------------------------------------------
// Patch table.
//
// The source/target strings are the verified MPC signatures. A token of "??"
// in SOURCE matches any byte; a token of "??" in TARGET copies the byte that
// was found in the image. Every literal token in TARGET is the patched value.
// The first variant that resolves wins, so a "!" fallback is just the next
// entry in the same array.
// ---------------------------------------------------------------------------------------
namespace {
enum PatchId {
	P_EPPL_A, P_EPPL_B, P_EPPL_C, P_EPPL_D, P_EPPL_E,
	P_EPPL_F, P_EPPL_G,
	P_STRUCT,
	P_NETHER,
	P_FILL1, P_FILL2,
	P_TICK_A, P_TICK_B,
	P_MAXPL1, P_MAXPL2,
	P_LIQUID,
	P_SPONGE_A, P_SPONGE_B,
	P_ENDGATE_A, P_ENDGATE_B, P_ENDGATE_C,
	P_VILLAGE,
	P_COUNT
};

struct PatchVariant {
	const char* source;
	const char* target;
};

struct PatchUnitDef {
	const char* key;
	const PatchVariant* variants;
	int variantCount;
};

struct ChangedByte {
	unsigned char* address;
	unsigned char original;
	unsigned char patched;
};

struct PatchUnitState {
	bool resolved = false;
	bool valid = false;
	bool applied = false;
	std::vector<ChangedByte> changed;
};

constexpr int kNoByte = -1;

// Generated from Patches_release_signatures.py (the verified MPC list).
static const PatchVariant kEPPL_A[] = {
    {"10 59 ?? 4C 8B 45 B7 48 8D 55 97 49 8B CE E8 ?? ?? ?? 00 F3 0F 10 58 08 F3 0F 10 50 04 F3 0F 10 08",
     "?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 90 90 90 90 90 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ??"},
};

static const PatchVariant kEPPL_B[] = {
    {"C8 E8 ?? ?? ?? 00 8B 45 87 FF C3 83 FB 0B 75 ?? 48 8B 5E 68 49 8B 04 24 49 8B CC FF 50 08",
     "?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 90 90 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ??"},
};

static const PatchVariant kEPPL_C[] = {
    {"20 4C 8D 4D F7 4D 8B C4 48 8B D7 48 8B CB E8 ?? ?? FC FF 48 8B D8 48 C7 44 24 50 02 00 00 00 48 8D",
     "?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 90 90 90 90 90 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ??"},
};

static const PatchVariant kEPPL_D[] = {
    {"45 07 48 89 44 24 58 49 8B 14 24 49 8B CC FF 52 08 8B C8 48 C1 E1 04 4C 8D 86 B8 00 00 00 4C",
     "?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 90 90 90 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ??"},
};

static const PatchVariant kEPPL_E[] = {
    {"4C 8D 4D A7 48 8B D0 48 8B CB E8 ?? ?? ?? 00 49 8B 47 10 48 8B 08 48 8B 15 ?? ?? ?? 02",
     "?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 90 90 90 90 90 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ??"},
};

static const PatchVariant kEPPL_F[] = {
    {"FA 48 8B C2 48 C1 E8 3F 48 03 D0 48 83 FA 0C 77 04 B0 01 EB 02 32 C0 48 8B 4C 24 40 48",
     "?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? FF ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ??"},
};

static const PatchVariant kEPPL_G[] = {
    {"FA 48 8B C2 48 C1 E8 3F 48 03 D0 48 83 FA 0C 0F 96 C0 EB 0A 44 3A FD 0F 95 C0 EB 02 32",
     "?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? FF ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ??"},
};

static const PatchVariant kSTRUCT[] = {
    {"00 00 00 00 00 00 0F 00 00 00 00 00 00 00 01 00 00 00 01 00 00 00 01 00 00 00 00 00 00 00 40 00 00 00 00 01 00 00 40 00 00 00 00 00 00 00 00 00 00 80 00 00 00 80 00 00",
     "?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 00 00 00 80 00 00 00 80 00 00 00 80 00 00 00 00 FF FF FF 7F FF FF FF 7F FF FF FF 7F ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ??"},
};

static const PatchVariant kNETHER[] = {
    {"C6 44 24 36 00 41 B9 80 00 00 00 48 8D 44 24",
     "?? ?? ?? ?? ?? ?? ?? 00 01 ?? ?? ?? ?? ?? ??"},
    {"48 89 44 24 28 41 B9 80 00 00 00 48 8B D7 48 89 5C 24 20",
     "?? ?? ?? ?? ?? ?? ?? 00 01 ?? ?? ?? ?? ?? ?? ?? ?? ?? ??"},
};

static const PatchVariant kFILL1[] = {
    {"F8 8B C2 2B C1 FF C0 44 0F AF F8 41 81 FF 00 80 00 00 0F 8E ?? 01 00 00 41 8B D7 48 8D 4D ?? E8",
     "?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? FF FF FF 7F ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ??"},
};

static const PatchVariant kFILL2[] = {
    {"8D 4D ?? E8 ?? ?? ?? FE 33 DB 89 5D ?? BA 00 80 00 00 48 8D 4D ?? E8 ?? ?? ?? FE 89 5D ?? 0F 57",
     "?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? FF FF FF 7F ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ??"},
};

static const PatchVariant kTICK_A[] = {
    {"8B FA 48 8B F9 41 83 79 24 64 7E 07 33 C0 E9 69 02 00 00 66 0F 6F 05 ?? ?? ?? 00 F3 0F 7F 45 07 C6",
     "?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 90 90 90 90 90 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ??"},
};

static const PatchVariant kTICK_B[] = {
    {"00 00 83 F8 0A 72 07 B8 01 00 00 00 EB 18 4C 8D 4C 24 60 C6 44 24 20 00 4C 8B C6 48",
     "?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 90 90 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ??"},
};

static const PatchVariant kMAXPL1[] = {
    {"24 20 0F 29 44 24 20 E8 26 FC FF FF 33 FF 83 FB 1E 7E 08 8D 5F 1E 8D 7B E3 EB 0B 3B D8 7D 07",
     "?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 90 90 90 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ??"},
};

static const PatchVariant kMAXPL2[] = {
    {"7E 08 8D 5F 1E 8D 7B E3 EB 0B 3B D8 7D 07 8B D8 BF FF FF FF FF 8B 8E ?? 02 00 00 89 9E",
     "?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 90 90 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ??"},
};

static const PatchVariant kLIQUID[] = {
    {"45 8B CC 44 88 74 24 20 4C 8B C6 48 8B D5 49 8B CF",
     "90 90 90 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ??"},
};

static const PatchVariant kSPONGE_A[] = {
    {"55 F7 48 8B CF E8 ?? ?? 04 00 FF C6 83 FB 06 89 75 87 0F 83 1F 04 00 00 48 8B 55 27 48",
     "?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? FF ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ??"},
};

static const PatchVariant kSPONGE_B[] = {
    {"45 A7 44 8B 4D AB 0F 8C 83 FA FF FF 83 FE 40 77 0B 48 83 7D 27 00 0F 85 13 FA FF FF 85",
     "?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? FF ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ??"},
};

static const PatchVariant kENDGATE_A[] = {
    {"47 20 8B 88 ?? 00 00 00 39 0D ?? ?? ?? 01 75 38 48 8B 93 D8 02 00 00 48 83 FA FF 74 14 48",
     "?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 90 90 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ??"},
};

static const PatchVariant kENDGATE_B[] = {
    {"0F 85 ?? ?? ?? ?? 8B 4B 2C 33 C0 8B 53 30 44 8B 43 34",
     "90 90 90 90 90 90 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ??"},
    {"41 83 FE 04 0F 85 ?? ?? ?? ?? 8B 4B 2C 85 C9",
     "?? ?? ?? ?? 90 90 90 90 90 90 ?? ?? ?? ?? ??"},
};

static const PatchVariant kENDGATE_C[] = {
    {"FF 90 ?? 05 00 00 8B 08 39 0D ?? ?? ?? 01 0F 85 ?? 01 00 00 41 C7 86 D4 00 00 00 64 00 00 00 66 41 0F",
     "?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 90 90 90 90 90 90 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ??"},
};

static const PatchVariant kVILLAGE[] = {
    {"44 24 48 48 89 44 24 40 C7 85 C0 00 00 00 06 00 00 00 48 8D 85 C8 00 00 00 48 89 85 B0",
     "?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 7F ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ??"},
};

static const PatchUnitDef kPatchUnits[P_COUNT] = {
    {"EPPL_A", kEPPL_A, 1},
    {"EPPL_B", kEPPL_B, 1},
    {"EPPL_C", kEPPL_C, 1},
    {"EPPL_D", kEPPL_D, 1},
    {"EPPL_E", kEPPL_E, 1},
    {"EPPL_F", kEPPL_F, 1},
    {"EPPL_G", kEPPL_G, 1},
    {"STRUCT", kSTRUCT, 1},
    {"NETHER", kNETHER, 2},
    {"FILL1", kFILL1, 1},
    {"FILL2", kFILL2, 1},
    {"TICK_A", kTICK_A, 1},
    {"TICK_B", kTICK_B, 1},
    {"MAXPL1", kMAXPL1, 1},
    {"MAXPL2", kMAXPL2, 1},
    {"LIQUID", kLIQUID, 1},
    {"SPONGE_A", kSPONGE_A, 1},
    {"SPONGE_B", kSPONGE_B, 1},
    {"ENDGATE_A", kENDGATE_A, 1},
    {"ENDGATE_B", kENDGATE_B, 2},
    {"ENDGATE_C", kENDGATE_C, 1},
    {"VILLAGE", kVILLAGE, 1},
};

std::mutex g_patchMutex;
PatchUnitState g_patchState[P_COUNT];
bool g_fillForced = false;
bool g_tickingForced = false;

bool parsePattern(const char* text, std::vector<int>& out) {
	out.clear();
	if (text == nullptr)
		return false;

	const char* p = text;
	while (*p != '\0') {
		while (*p == ' ' || *p == '\t')
			++p;
		if (*p == '\0')
			break;

		if (*p == '?') {
			out.push_back(kNoByte);
			++p;
			if (*p == '?')
				++p;
			continue;
		}

		char* end = nullptr;
		long value = strtol(p, &end, 16);
		if (end == p || value < 0 || value > 255)
			return false;
		out.push_back(static_cast<int>(value));
		p = end;
	}

	return !out.empty();
}

std::string buildSignature(const std::vector<int>& tokens, const std::vector<char>& relax) {
	std::string signature;
	signature.reserve(tokens.size() * 3);

	for (size_t i = 0; i < tokens.size(); ++i) {
		if (i != 0)
			signature.push_back(' ');

		const bool wildcard = tokens[i] == kNoByte || (i < relax.size() && relax[i] != 0);
		if (wildcard) {
			signature.push_back('?');
		} else {
			char buffer[4];
			sprintf_s(buffer, sizeof(buffer), "%02X", tokens[i]);
			signature.append(buffer);
		}
	}

	return signature;
}

bool resolveUnit(int id) {
	PatchUnitState& state = g_patchState[id];
	if (state.resolved)
		return state.valid;

	state.resolved = true;
	state.valid = false;
	state.changed.clear();

	const PatchUnitDef& def = kPatchUnits[id];
	for (int variantIndex = 0; variantIndex < def.variantCount; ++variantIndex) {
		const PatchVariant& variant = def.variants[variantIndex];

		std::vector<int> source;
		std::vector<int> target;
		if (!parsePattern(variant.source, source) || !parsePattern(variant.target, target))
			continue;
		if (source.size() != target.size() || source.empty())
			continue;

		// Positions where TARGET writes a literal that differs from SOURCE. They
		// are wildcarded in the relaxed signature, so the patch can still be found
		// when the image was already patched by an external tool.
		std::vector<char> changedMask(source.size(), 0);
		for (size_t i = 0; i < source.size(); ++i) {
			if (target[i] == kNoByte)
				continue;
			if (source[i] == kNoByte || source[i] != target[i])
				changedMask[i] = 1;
		}

		uintptr_t site = 0;
		std::string exact = buildSignature(source, std::vector<char>());
		site = Utils::FindSignatureModule("Minecraft.Windows.exe", exact.c_str());
		if (site == 0) {
			std::string relaxed = buildSignature(source, changedMask);
			site = Utils::FindSignatureModule("Minecraft.Windows.exe", relaxed.c_str());
		}
		if (site == 0)
			continue;

		const unsigned char* memory = reinterpret_cast<const unsigned char*>(site);
		state.changed.clear();

		for (size_t i = 0; i < source.size(); ++i) {
			if (target[i] == kNoByte)
				continue;

			const unsigned char actual = memory[i];
			const unsigned char wanted = static_cast<unsigned char>(target[i]);
			if (actual != wanted) {
				state.changed.push_back(
				    ChangedByte{const_cast<unsigned char*>(memory + i), actual, wanted});
			}
		}

		state.valid = true;
		return true;
	}

	return false;
}

bool writeChangedBytes(const std::vector<ChangedByte>& changed, bool patched) {
	size_t index = 0;
	while (index < changed.size()) {
		size_t end = index + 1;
		while (end < changed.size() &&
		       changed[end].address == changed[end - 1].address + 1)
			++end;

		unsigned char* start = changed[index].address;
		const SIZE_T size = end - index;

		DWORD oldProtect = 0;
		if (!VirtualProtect(start, size, PAGE_EXECUTE_READWRITE, &oldProtect))
			return false;

		for (size_t i = index; i < end; ++i)
			*changed[i].address = patched ? changed[i].patched : changed[i].original;

		DWORD ignored = 0;
		VirtualProtect(start, size, oldProtect, &ignored);
		FlushInstructionCache(GetCurrentProcess(), start, size);

		index = end;
	}

	return true;
}

bool applyUnit(int id, bool enable) {
	PatchUnitState& state = g_patchState[id];
	if (!resolveUnit(id))
		return false;
	if (state.applied == enable)
		return true;

	if (!writeChangedBytes(state.changed, enable))
		return false;

	state.applied = enable;
	return true;
}
} // namespace

ModManager* ModManager::s_instance = nullptr;

ModManager::ModManager()
    : IModule(0, Category::WORLD,
              "Runtime game patches: EPPL, structure/Nether limits, /fill, /tickingarea, /setmaxplayers, Brison, sponges, end gateway, villages") {
	s_instance = this;

	auto bind = [this](SettingEntry* setting) {
		if (setting != nullptr)
			setting->onChange = [this]() { this->syncPatches(); };
	};

	bind(registerBoolSetting("EPPL piston mod", &this->epplPiston, false));
	bind(registerBoolSetting("EPPL Optimization", &this->epplAnimation, false));
	bind(registerBoolSetting("Structure block limit", &this->structureLimit, false));
	bind(registerBoolSetting("Nether height (256)", &this->netherHeight, false));

	registerSeparatorSetting("Command limits");
	bind(registerBoolSetting("Fill limit", &this->fillLimit, false));
	bind(registerBoolSetting("Tickingarea limits", &this->tickingLimits, false));
	bind(registerBoolSetting("Setmaxplayers limit", &this->maxPlayers, false));

	registerSeparatorSetting("World");
	bind(registerBoolSetting("Brison infinity water", &this->brisonWater, false));
	bind(registerBoolSetting("Unlimited sponges", &this->unlimitedSponges, false));

	registerSeparatorSetting("Portals & villages");
	bind(registerBoolSetting("End gateway portal", &this->endGateway, false));
	bind(registerBoolSetting("Village size", &this->villageSize, false));
}

ModManager::~ModManager() {
	if (s_instance != this)
		return;

	// Restore every applied patch before the module disappears (DLL unload,
	// module list teardown). The game image outlives this object, so leaving
	// bytes patched would change the game with no way to toggle them back.
	{
		std::lock_guard<std::mutex> lock(g_patchMutex);
		g_fillForced = false;
		g_tickingForced = false;
		for (int unit = 0; unit < P_COUNT; ++unit) {
			if (g_patchState[unit].applied)
				applyUnit(unit, false);
		}
	}

	s_instance = nullptr;
}

const char* ModManager::getModuleName() {
	return "ModManager";
}

void ModManager::onEnable() {
	syncPatches();
}

void ModManager::onDisable() {
	syncPatches();
}

void ModManager::onTick(C_GameMode*) {
	syncPatches();
}

bool ModManager::unitDesired(int unit) {
	const bool on = isEnabled();

	switch (unit) {
	case P_EPPL_F:
	case P_EPPL_G:
		return on && epplPiston;
	case P_EPPL_A:
	case P_EPPL_B:
	case P_EPPL_C:
	case P_EPPL_D:
	case P_EPPL_E:
		return on && epplAnimation;
	case P_STRUCT:
		return on && structureLimit;
	case P_NETHER:
		return on && netherHeight;
	case P_FILL1:
	case P_FILL2:
		return (on && fillLimit) || g_fillForced;
	case P_TICK_A:
	case P_TICK_B:
		return (on && tickingLimits) || g_tickingForced;
	case P_MAXPL1:
	case P_MAXPL2:
		return on && maxPlayers;
	case P_LIQUID:
		return on && brisonWater;
	case P_SPONGE_A:
	case P_SPONGE_B:
		return on && unlimitedSponges;
	case P_ENDGATE_A:
	case P_ENDGATE_B:
	case P_ENDGATE_C:
		return on && endGateway;
	case P_VILLAGE:
		return on && villageSize;
	default:
		return false;
	}
}

void ModManager::syncPatchesLocked() {
	for (int unit = 0; unit < P_COUNT; ++unit) {
		const bool want = unitDesired(unit);
		// Nothing to do for an option that is off and was never applied; this
		// keeps the first tick from scanning the image for every patch.
		if (!want && !g_patchState[unit].applied)
			continue;

		if (!applyUnit(unit, want) && want) {
			static bool logged[P_COUNT] = {};
			if (!logged[unit]) {
				logged[unit] = true;
				logF("ModManager: patch %s not found on this build", kPatchUnits[unit].key);
			}
		}
	}
}

void ModManager::syncPatches() {
	std::lock_guard<std::mutex> lock(g_patchMutex);
	syncPatchesLocked();
}

void ModManager::setAutoBuilderFill(bool on) {
	std::lock_guard<std::mutex> lock(g_patchMutex);
	g_fillForced = on;

	if (s_instance != nullptr)
		s_instance->syncPatchesLocked();
	else {
		applyUnit(P_FILL1, on);
		applyUnit(P_FILL2, on);
	}
}

void ModManager::setAutoBuilderTicking(bool on) {
	std::lock_guard<std::mutex> lock(g_patchMutex);
	g_tickingForced = on;

	if (s_instance != nullptr)
		s_instance->syncPatchesLocked();
	else {
		applyUnit(P_TICK_A, on);
		applyUnit(P_TICK_B, on);
	}
}

bool ModManager::isFillPatchAvailable() {
	std::lock_guard<std::mutex> lock(g_patchMutex);
	return resolveUnit(P_FILL1) && resolveUnit(P_FILL2);
}

bool ModManager::isTickingPatchAvailable() {
	std::lock_guard<std::mutex> lock(g_patchMutex);
	return resolveUnit(P_TICK_A) && resolveUnit(P_TICK_B);
}

bool ModManager::isFillPatchActive() {
	std::lock_guard<std::mutex> lock(g_patchMutex);
	return g_patchState[P_FILL1].applied && g_patchState[P_FILL2].applied;
}

bool ModManager::isTickingPatchActive() {
	std::lock_guard<std::mutex> lock(g_patchMutex);
	return g_patchState[P_TICK_A].applied && g_patchState[P_TICK_B].applied;
}
