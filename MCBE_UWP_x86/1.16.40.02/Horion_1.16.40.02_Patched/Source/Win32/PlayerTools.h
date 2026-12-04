#pragma once

#include "BuildCommands.h"

#include <functional>

namespace BuildHelper::Win32 {

enum class PlayerModule : unsigned {
	AutoArmor, ChestAssist, EntityFilter, FriendFilter, InventoryCleaner, MidClick, QuickEat, StackLimit, SwingAnim, TotemSwap, Count
};
inline constexpr auto playerModuleCount = static_cast<unsigned>(PlayerModule::Count);
constexpr std::uint32_t playerBit(PlayerModule id) { return std::uint32_t(1) << static_cast<unsigned>(id); }
inline constexpr std::uint32_t allPlayerModules = (std::uint32_t(1) << playerModuleCount) - 1;

struct PlayerEntry { std::string_view name, help; };
inline constexpr std::array<PlayerEntry, playerModuleCount> playerEntries{{
	{"AutoArmor", "Equip better armor from your local inventory"},
	{"ChestAssist", "Look at a nearby chest with an empty hand to open it"},
	{"EntityFilter", "Filter entity markers drawn by the Visual tools"},
	{"FriendFilter", "Prevent accidental hits on players in .friend list"},
	{"InventoryCleaner", "Drop selected categories of backpack items with .inv clean"},
	{"MidClick", "Middle-click a player to toggle their entry in .friend list"},
	{"QuickEat", "Finish eating food sooner without editing the item type"},
	{"StackLimit", "Consolidate ordinary stacks up to the chosen and native limits"},
	{"SwingAnim", "Hide the local player's swing animation"},
	{"TotemSwap", "Move one Totem of Undying into an empty offhand"},
}};

struct PlayerSettings {
	std::array<bool, playerModuleCount> modules{};
	int chestRange = 4, stackLimit = 64, eatTicks = 5;
	bool playersOnly = true, requireName = false;
	bool keepTools = true, keepArmor = true, keepFood = true, keepBlocks = true, keepOther = true, autoSort = false;
	bool& operator[](PlayerModule id) { return modules[static_cast<unsigned>(id)]; }
	bool operator[](PlayerModule id) const { return modules[static_cast<unsigned>(id)]; }
	std::uint32_t mask() const;
};

enum class ItemGroup { Other, Tool, Armor, Food, Block, Totem };
struct PlayerItem {
	ItemGroup group = ItemGroup::Other;
	int count = 0, nativeLimit = 0;
	int armorSlot = -1, protection = 0, weaponRank = 0;
	bool tagged = false, known = false;
	bool empty() const { return known && count == 0; }
};

using Backpack = std::array<PlayerItem, 36>;
using WornArmor = std::array<PlayerItem, 4>;
struct ArmorChoice { int source, armorSlot; };
struct StackMerge { int source, destination, count; };

std::optional<ArmorChoice> chooseArmor(const Backpack& items, const WornArmor& worn);
std::optional<int> chooseTotem(const Backpack& items, const PlayerItem& offhand);
std::optional<int> chooseSword(const Backpack& items);
std::optional<StackMerge> chooseMerge(const Backpack& items, int limit, const std::function<bool(int, int)>& compatible);
bool keepItem(const PlayerSettings& settings, const PlayerItem& item);
std::optional<int> chooseDrop(const Backpack& items, const PlayerSettings& settings, int fromSlot = 9);
bool allowEntityMarker(const PlayerSettings& settings, bool player, bool named);

std::string cleanPlayerName(std::string_view name);
class FriendRoster {
public:
	bool contains(std::string_view name) const;
	std::string toggle(std::string_view name);
	std::string command(std::string_view args);
	void clear() { entries.clear(); }
private:
	std::vector<std::string> entries;
};

}  // namespace BuildHelper::Win32
