#include "PlayerTools.h"

#include <algorithm>

namespace Horion::Win32 {
namespace {

std::string_view trim(std::string_view text) {
	const auto start = text.find_first_not_of(" \t");
	if (start == text.npos) return {};
	return text.substr(start, text.find_last_not_of(" \t") - start + 1);
}

std::string nameKey(std::string_view name) {
	auto key = cleanPlayerName(name);
	for (auto& c : key) if (c >= 'A' && c <= 'Z') c = char(c + ('a' - 'A'));
	return key;
}

bool suffix(std::string_view value, std::string_view end) {
	return value.size() >= end.size() && value.substr(value.size() - end.size()) == end;
}

std::string_view itemName(std::string_view name) {
	if (name.substr(0, 5) == "item." || name.substr(0, 5) == "tile.") name.remove_prefix(5);
	if (name.substr(0, 10) == "minecraft:") name.remove_prefix(10);
	if (suffix(name, ".name")) name.remove_suffix(5);
	return name;
}

}  // namespace

std::uint32_t PlayerSettings::mask() const {
	std::uint32_t bits = 0;
	for (unsigned i = 0; i < modules.size(); ++i) if (modules[i]) bits |= std::uint32_t(1) << i;
	return bits;
}

bool isFoodItem(std::string_view name) {
	constexpr std::string_view foods[]{"apple", "golden_apple", "enchanted_golden_apple", "appleEnchanted", "mushroom_stew", "bread", "porkchop",
	    "cooked_porkchop", "cookie", "melon", "melon_slice", "beef", "cooked_beef", "chicken", "cooked_chicken", "carrot", "golden_carrot",
	    "potato", "baked_potato", "poisonous_potato", "pumpkin_pie", "rabbit", "cooked_rabbit", "rabbit_stew", "mutton", "cooked_mutton",
	    "fish", "cooked_fish", "cod", "cooked_cod", "salmon", "cooked_salmon", "tropical_fish", "rotten_flesh", "dried_kelp", "sweet_berries",
	    "beetroot", "beetroot_soup", "suspicious_stew", "honey_bottle", "pufferfish", "spider_eye", "chorus_fruit"};
	return std::find(std::begin(foods), std::end(foods), itemName(name)) != std::end(foods);
}

void classifyPlayerItem(PlayerItem& item, std::string_view name, bool block) {
	name = itemName(name);
	if (name.empty()) { item.known = false; return; }
	if (name == "totem" || name == "totem_of_undying") item.group = ItemGroup::Totem;
	else if (isFoodItem(name)) item.group = ItemGroup::Food;
	else {
		constexpr std::string_view swords[]{"golden_sword", "wooden_sword", "stone_sword", "iron_sword", "diamond_sword", "netherite_sword"};
		const auto sword = std::find(std::begin(swords), std::end(swords), name);
		item.weaponRank = sword == std::end(swords) ? 0 : static_cast<int>(sword - std::begin(swords)) + 1;
		if (item.weaponRank || suffix(name, "_sword") || suffix(name, "_pickaxe") || suffix(name, "_axe") || suffix(name, "_hoe") ||
		    suffix(name, "_shovel") || name == "bow" || name == "crossbow" || name == "trident" || name == "flint_and_steel" ||
		    name == "shears" || name == "shield" || name == "fishing_rod" || name == "ender_pearl") item.group = ItemGroup::Tool;
		else if (block) item.group = ItemGroup::Block;
	}
}

std::optional<ArmorChoice> chooseArmor(const Backpack& items, const WornArmor& worn) {
	std::optional<ArmorChoice> result;
	int bestGain = 0;
	for (int slot = 0; slot < static_cast<int>(items.size()); ++slot) {
		const auto& item = items[slot];
		if (!item.known || item.group != ItemGroup::Armor || item.count != 1 || item.armorSlot < 0 || item.armorSlot >= static_cast<int>(worn.size())) continue;
		const auto& current = worn[item.armorSlot];
		// Never displace customized gear, an elytra, or anything we cannot rank.
		if (!current.known || current.tagged || (!current.empty() && (current.group != ItemGroup::Armor || current.armorSlot != item.armorSlot))) continue;
		const auto gain = item.protection - current.protection;
		if (gain > bestGain) { bestGain = gain; result = ArmorChoice{slot, item.armorSlot}; }
	}
	return result;
}

std::optional<int> chooseTotem(const Backpack& items, const PlayerItem& offhand) {
	if (!offhand.empty()) return {};
	for (int i = 0; i < static_cast<int>(items.size()); ++i)
		if (items[i].known && items[i].group == ItemGroup::Totem && items[i].count == 1) return i;
	return {};
}

std::optional<int> chooseSword(const Backpack& items) {
	if (!items[0].known || items[0].tagged) return {};
	int best = 0;
	for (int i = 1; i < static_cast<int>(items.size()); ++i)
		if (items[i].known && items[i].count == 1 && items[i].weaponRank > items[best].weaponRank) best = i;
	return best ? std::optional<int>(best) : std::nullopt;
}

std::optional<StackMerge> chooseMerge(const Backpack& items, int limit, const std::function<bool(int, int)>& compatible) {
	limit = std::clamp(limit, 1, 64);
	// Fill earlier existing stacks first. Never touch custom tags or create
	// counts a native inventory could not accept in the absence of the helper.
	for (int dst = 0; dst < static_cast<int>(items.size()); ++dst) {
		const auto& to = items[dst];
		const int room = std::min(limit, to.nativeLimit) - to.count;
		if (!to.known || to.tagged || to.count <= 0 || room <= 0) continue;
		for (int src = static_cast<int>(items.size()) - 1; src > dst; --src) {
			const auto& from = items[src];
			if (!from.known || from.tagged || from.count <= 0 || from.count > from.nativeLimit || from.nativeLimit != to.nativeLimit ||
			    from.group != to.group || !compatible(src, dst)) continue;
			return StackMerge{src, dst, std::min(room, from.count)};
		}
	}
	return {};
}

bool keepItem(const PlayerSettings& s, const PlayerItem& item) {
	if (!item.known || item.empty() || item.tagged) return true;
	switch (item.group) {
	case ItemGroup::Tool: return s.keepTools;
	case ItemGroup::Armor: return s.keepArmor;
	case ItemGroup::Food: return s.keepFood;
	case ItemGroup::Block: return s.keepBlocks;
	case ItemGroup::Totem: return true;
	case ItemGroup::Other: return s.keepOther;
	}
	return true;
}

std::optional<int> chooseDrop(const Backpack& items, const PlayerSettings& settings, int fromSlot) {
	for (int i = std::max(9, fromSlot); i < static_cast<int>(items.size()); ++i)
		if (!keepItem(settings, items[i])) return i;
	return {};
}

bool allowEntityMarker(const PlayerSettings& s, bool player, bool named) {
	return !s[PlayerModule::AntiBot] || ((!s.playersOnly || player) && (!s.requireName || named));
}

std::string cleanPlayerName(std::string_view input) {
	const auto line = input.substr(0, input.find_first_of("\r\n"));
	std::string text;
	for (std::size_t i = 0; i < line.size(); ++i) {
		const auto c = static_cast<unsigned char>(line[i]);
		if (c == 0xC2 && i + 2 < line.size() && static_cast<unsigned char>(line[i + 1]) == 0xA7) { i += 2; continue; }
		if (c < 0x20 || c == 0x7F || text.size() == 64) return {};
		text += line[i];
	}
	return std::string(trim(text));
}

bool FriendRoster::contains(std::string_view name) const {
	const auto key = nameKey(name);
	return !key.empty() && std::any_of(entries.begin(), entries.end(), [&](const auto& value) { return nameKey(value) == key; });
}

std::string FriendRoster::toggle(std::string_view name) {
	const auto clean = cleanPlayerName(name);
	if (clean.empty()) return "No usable player name.";
	return command(std::string(contains(clean) ? "remove " : "add ") + clean);
}

std::string FriendRoster::command(std::string_view args) {
	args = trim(args);
	const auto end = args.find_first_of(" \t");
	const auto action = args.substr(0, end);
	const auto argument = end == args.npos ? std::string_view{} : trim(args.substr(end));
	if (action == "list" && argument.empty()) {
		if (entries.empty()) return "No friends in this world.";
		std::string result = "Friends: ";
		for (const auto& entry : entries) {
			if (result.size() + entry.size() + 2 > 240) { result += ", ... (" + std::to_string(entries.size()) + " total)"; break; }
			if (result.size() != 9) result += ", ";
			result += entry;
		}
		return result;
	}
	if (action == "clear" && argument.empty()) { entries.clear(); return "Friend list cleared."; }
	if (action != "add" && action != "remove") return "Use .friend add <name>, .friend remove <name>, .friend list, or .friend clear.";
	const auto name = cleanPlayerName(argument);
	if (name.empty()) return "Enter a valid player name.";
	const auto key = nameKey(name);
	const auto match = std::find_if(entries.begin(), entries.end(), [&](const auto& value) { return nameKey(value) == key; });
	if (action == "add") {
		if (match != entries.end()) return name + " is already on the friend list.";
		if (entries.size() >= 32) return "Friend list is full (32 names).";
		entries.push_back(name);
		return "Added " + name + '.';
	}
	if (match == entries.end()) return name + " is not on the friend list.";
	entries.erase(match);
	return "Removed " + name + '.';
}

}  // namespace Horion::Win32
