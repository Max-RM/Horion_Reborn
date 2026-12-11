#include "../Horion/Common/PlayerTools.h"

#include <cstdlib>
#include <iostream>

using namespace Horion::Win32;

namespace {

void check(bool value, const char* message) {
	if (!value) { std::cerr << message << '\n'; std::exit(EXIT_FAILURE); }
}

PlayerItem stack(ItemGroup group, int count = 1, int limit = 64) {
	PlayerItem s;
	s.group = group; s.count = count; s.nativeLimit = limit; s.known = true;
	return s;
}

}  // namespace

int main() {
	PlayerSettings settings;
	check(settings.mask() == 0, "New Player modules are opt-in");
	auto named = stack(ItemGroup::Other);
	classifyPlayerItem(named, "minecraft:golden_apple", false);
	check(named.group == ItemGroup::Food && isFoodItem("bread") && isFoodItem("item.apple.name") && !isFoodItem("minecraft:bow"),
	      "Shared food classification recognizes the native names and excludes other held actions");
	named = stack(ItemGroup::Other);
	classifyPlayerItem(named, "minecraft:diamond_sword", false);
	check(named.group == ItemGroup::Tool && named.weaponRank == 5, "Recognize the native namespaced sword for sorting");
	named = stack(ItemGroup::Other);
	classifyPlayerItem(named, "minecraft:", false);
	check(!named.known && keepItem(settings, named), "Protect items whose native ID is missing");
	Backpack bag;
	WornArmor worn;
	bag[11] = bag[12] = stack(ItemGroup::Armor, 1, 1);
	bag[11].armorSlot = bag[12].armorSlot = 1;
	bag[11].protection = 3; bag[12].protection = 8;
	worn[1] = stack(ItemGroup::Other, 0);
	auto best = chooseArmor(bag, worn);
	check(best && best->source == 12 && best->armorSlot == 1, "Prefer the strongest armor for the empty matching slot");
	worn[1] = bag[11]; worn[1].tagged = true;
	check(!chooseArmor(bag, worn), "Do not displace enchanted or customized armor");
	worn[1] = stack(ItemGroup::Other, 1, 1);
	check(!chooseArmor(bag, worn), "Do not replace an Elytra or other unknown equipped item");
	bag[20] = stack(ItemGroup::Totem, 1, 1);
	check(chooseTotem(bag, stack(ItemGroup::Other, 0)) == 20, "Fill an empty offhand from the backpack");
	check(!chooseTotem(bag, worn[1]) && !chooseTotem(bag, {}), "Never replace an occupied or unverified offhand");

	bag[4] = stack(ItemGroup::Block, 12, 16);
	bag[32] = stack(ItemGroup::Block, 8, 16);
	const auto match = [](int a, int b) { return a == 32 && b == 4; };
	auto merged = chooseMerge(bag, 64, match);
	check(merged && merged->source == 32 && merged->destination == 4 && merged->count == 4, "Never exceed the native limit");
	check(chooseMerge(bag, 14, match)->count == 2, "The merge cap also respects the chosen lower limit");
	check(!chooseMerge(bag, 64, [](int, int) { return false; }), "Never merge incompatible item states");
	bag[32].tagged = true;
	check(!chooseMerge(bag, 64, match), "Never merge tagged stacks");
	settings.keepBlocks = settings.keepOther = false;
	bag[25] = stack(ItemGroup::Block);
	bag[31] = stack(ItemGroup::Food);
	check(chooseDrop(bag, settings) == 25, "Cleanup targets the configured categories in backpack slots only");
	check(!chooseDrop(bag, settings, 26), "Cleanup skips tagged stacks, food, and unknown native items");
	bag[0] = stack(ItemGroup::Tool, 1, 1); bag[0].weaponRank = 2;
	bag[12] = stack(ItemGroup::Tool, 1, 1); bag[12].weaponRank = 5;
	check(chooseSword(bag) == 12, "Optional sorting moves a stronger recognized sword into slot one");
	bag[0].tagged = true;
	check(!chooseSword(bag), "Sorting keeps the named or enchanted first slot intact");

	check(allowEntityMarker(settings, false, false), "Entity overlays remain unchanged when the filter is off");
	settings[PlayerModule::AntiBot] = true;
	check(allowEntityMarker(settings, true, false) && !allowEntityMarker(settings, false, true), "Players-only applies only when requested");
	settings.playersOnly = false; settings.requireName = true;
	check(!allowEntityMarker(settings, true, false) && allowEntityMarker(settings, false, true), "Choose named entities independently of their type");

	FriendRoster names;
	check(names.command("add Alex Smith") == "Added Alex Smith." && names.contains(" ALEX smith "), "Native gamertags may include spaces and case variants");
	check(names.contains("\xC2\xA7" "aAlex Smith\n20 HP"), "Ignore color and multiline presentation when matching a player");
	check(names.command("add alex smith").find("already") != std::string::npos, "Cannot add duplicates using alternate case");
	check(names.toggle("alex smith") == "Removed alex smith." && !names.contains("Alex Smith"), "A second middle-click removes the friend");
	check(names.command("add \x01" "Bob") == "Enter a valid player name.", "Reject control characters in roster names");
	check(names.command("add Sam") == "Added Sam." && names.command("list") == "Friends: Sam", "List clean names");
	names.clear();
	check(names.command("list") == "No friends in this world.", "Roster can be discarded on world exit");
}
