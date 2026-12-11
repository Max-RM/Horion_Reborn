#pragma once

#include "BuildCommands.h"

namespace Horion::Win32 {

enum class MiscModule : unsigned { Fucker, Spammer, Freecam, Derp, AntiImmobile, NoPaintingCrash, VanillaPlus, Teleport, Count };
inline constexpr auto miscCount = static_cast<unsigned>(MiscModule::Count);
constexpr std::uint32_t miscBit(MiscModule id) { return std::uint32_t(1) << static_cast<unsigned>(id); }
struct MiscEntry { std::string_view name, help; };
inline constexpr std::array<MiscEntry, miscCount> miscEntries{{
	{"Fucker", "Break selected block types in local Creative"},
	{"Spammer", "Repeat your text in the locally hosted world's chat"},
	{"Freecam", "Survey the local world and return to the starting pose"},
	{"Derp", "Rotate your view in the local world"},
	{"AntiImmobile", "Keep local movement responsive while alive and playing"},
	{"NoPaintingCrash", "Skip painting rendering in the local world"},
	{"Vanilla+", "Speed up the item pickup animation"},
	{"Teleport", "Right-click a block; sneak to use the normal local teleport command"},
}};

struct MiscSettings {
	std::array<bool, miscCount> modules{};
	int autoBreakRange = 5, repeatDelay = 2;
	bool beds = true, eggs = true, cakes = true, chests = false, barrels = false;
	bool onlyHand = false, randomRoll = false, fastItemLerp = true;
	std::string chatText;
	bool& operator[](MiscModule id) { return modules[static_cast<unsigned>(id)]; }
	bool operator[](MiscModule id) const { return modules[static_cast<unsigned>(id)]; }
	std::uint32_t mask() const {
		std::uint32_t result = 0;
		for (unsigned i = 0; i < miscCount; ++i)
			if (modules[i]) result |= std::uint32_t(1) << i;
		return result;
	}
};

inline bool autoBreakMatches(const MiscSettings& s, std::string_view name) {
	if (name.substr(0, 10) == "minecraft:") name.remove_prefix(10);
	return (s.beds && name == "bed") || (s.eggs && name == "dragon_egg") || (s.cakes && name == "cake") ||
	       (s.chests && (name == "chest" || name == "trapped_chest")) || (s.barrels && name == "barrel");
}

inline std::string_view repeatMessage(std::string_view text) {
	const auto first = text.find_first_not_of(' ');
	if (first == text.npos) return {};
	text = text.substr(first, text.find_last_not_of(' ') - first + 1);
	if (text.size() > 160 || text.front() == '/' || text.front() == '.') return {};
	for (const unsigned char c : text) if (c < 32 || c == 127) return {};
	return text;
}

}  // namespace Horion::Win32
