#include "../Horion/Common/Construction.h"
#include "../Horion/Common/ConstructionTerrain.h"
#include "../Horion/Common/ItemSnbt.h"

#include <cstdlib>
#include <iostream>

using namespace Horion::Win32;

namespace {

void check(bool condition, const char* description) {
	if (!condition) {
		std::cerr << description << '\n';
		std::exit(EXIT_FAILURE);
	}
}

}  // namespace

int main() {
	check(placementPosition({{0, 0, 0}, 1}) == BlockPosition{0, 1, 0}, "Use a valid hit at the world origin");
	check(!placementPosition({{0, 0, 0}, 0}), "Reject a face outside the build height");
	check(placementPosition({{2, 64, -1}, 4}) == BlockPosition{1, 64, -1}, "West face places on -X");
	check(axisFromView({0, 90}, false) == BlockPosition{-1, 0, 0}, "Camera yaw +90 snaps west");
	check(axisFromView({-82, 0}, false) == BlockPosition{0, 0, 1}, "Vertical building is opt-in");
	check(axisFromView({-82, 0}, true) == BlockPosition{0, 1, 0}, "Snap upward only near vertical");

	int level, player, otherLevel;
	Construction tools;
	tools.worldChanged({&level, &player, 0, {0, 63, 0}});
	tools.setBuilderEnabled(true);
	tools.builder.commandsPerTick = 2;
	BuildAim aim{BlockHit{{10, 64, 10}, 3}, ViewAngles{0, 0}, "tile.stone"};
	const auto preview = tools.selection(aim);
	check(preview.size() == 1 && preview[0].minimum == BlockPosition{10, 64, 11} &&
	      preview[0].maximum == BlockPosition{10, 64, 27} && preview[0].red == 1.f,
	      "The default orange preview starts on the clicked face and includes the gaps");
	check(!tools.rightClick(aim, true).messages.empty(), "Right click queues construction");
	const auto running = tools.selection(aim);
	check(running.size() == 1 && running[0].green == 1.f, "Queued outline is green");
	const auto first = tools.drainTick();
	const auto second = tools.drainTick();
	check(first == std::vector<std::string>{"/fill 10 64 11 10 64 12 stone", "/fill 10 64 16 10 64 17 stone"} &&
	      second == std::vector<std::string>{"/fill 10 64 21 10 64 22 stone", "/fill 10 64 26 10 64 27 stone"},
	      "Use the held block; dispatch one tick at a time without losing gaps");
	check(tools.drainTick().empty(), "No phantom commands remain");
	tools.builder.undoHotkeys = true;
	tools.updateUndoHotkeys(false, true, false);
	check(tools.drainTick().empty(), "Editing or an inactive world cannot trigger undo hotkeys");
	tools.updateUndoHotkeys(true, true, false);
	check(tools.drainTick() == std::vector<std::string>{"/fill 10 64 26 10 64 27 air", "/fill 10 64 21 10 64 22 air"},
	      "Undo clears the generated geometry in reverse order");
	tools.updateUndoHotkeys(true, true, false);
	check(tools.drainTick().size() == 2 && tools.drainTick().empty(), "Holding Ctrl+Z does not requeue undo");
	tools.redo();
	tools.setBuilderEnabled(false);
	check(tools.drainTick().empty(), "Disabling AutoBuilder pauses its queue");
	tools.setBuilderEnabled(true);
	check(tools.drainTick() == first && tools.drainTick() == second, "Resume and replay the original commands");
	tools.setDirectionLock(true, ViewAngles{0, 90});
	check(tools.selection(aim)[0].minimum == BlockPosition{-6, 64, 11}, "Direction lock keeps the old camera axis");
	tools.setStickyMode(true);
	tools.rightClick(aim, true);
	check(tools.drainTick().empty(), "Sticky mode waits for the second click");
	aim.hit = BlockHit{{11, 66, 12}, 3};
	tools.rightClick(aim, true);
	check(tools.drainTick() == std::vector<std::string>{"/fill 10 64 11 11 66 13 stone"}, "Sticky mode uses the two placement cells");
	tools.rightClick(aim, true);
	tools.worldChanged({&otherLevel, &player, 0, {0, 63, 0}});
	check(tools.selection(aim).empty(), "Clear a sticky anchor when the world changes");

	tools.setBuilderEnabled(false);
	tools.setCordsEnabled(true);
	tools.setCordsMode(CordsMode::Fill);
	check(!tools.rightClick(aim, true).messages.empty() && tools.selection(aim).empty(), "Reject a non-command origin");
	tools.cords.teleportBackToOrigin = true;
	aim.position = Position{1.f, 65.f, 7.f};
	aim.hit = BlockHit{{5, 64, 5}, 0, HitBlockKind::Command};
	tools.rightClick(aim, true);
	check(tools.selection(aim)[0].minimum == BlockPosition{5, 64, 5}, "AutoCords saves the clicked block, not its adjacent cell");
	aim.hit = BlockHit{{7, 64, 3}, 2};
	tools.rightClick(aim, true);
	aim.hit = BlockHit{{15, 70, 5}, 1};
	const auto result = tools.rightClick(aim, true);
	check(result.clipboard == "/fill ~2 ~ ~-2 ~10 ~6 ~", "Copy relative coordinates from the origin");
	check(result.itemSnbt.empty(), "Do not prepare an item unless Give block item is enabled");
	check(result.restore && result.restore->position.z == 7.f && result.restore->view.yaw == 0.f,
	      "TP back preserves the player's original position and camera");
	check(tools.drainTick().empty(), "AutoCords never sends its command to the world");

	tools.setCordsMode(CordsMode::SetBlock);
	tools.cords.giveBlockItem = true;
	aim.hit = BlockHit{{4, 65, 4}, 0, HitBlockKind::Command};
	tools.rightClick(aim, true);
	aim.hit = BlockHit{{6, 66, 3}, 1};
	const auto commandItem = tools.rightClick(aim, true);
	std::string error;
	check(commandItem.clipboard == "/setblock ~2 ~1 ~-1" && commandItem.itemSnbt.find("BlockEntityTag:") != std::string::npos &&
	      commandItem.itemSnbt.find(commandItem.clipboard) != std::string::npos && commandItem.itemSnbt.find("auto:0b") != std::string::npos,
	      "Keep the command in the clipboard and prepare one inactive command block for inventory");
	check(encodeItemSnbt(commandItem.itemSnbt, error).has_value(), "Command block template can be imported by the item editor");
	check(tools.drainTick().empty(), "Item preparation must not execute the generated command");

	tools.setStructureMode(StructureMode::Load);
	aim.hit = BlockHit{{1, 64, 1}, 0, HitBlockKind::Structure};
	tools.rightClick(aim, true);
	aim.hit = BlockHit{{-4, 69, 15}, 1};
	const auto structureItem = tools.rightClick(aim, true);
	check(structureItem.clipboard == structureItem.itemSnbt && structureItem.itemSnbt.find("id:\"StructureBlock\",data:2") != std::string::npos &&
	      structureItem.itemSnbt.find("xStructureOffset:-5") != std::string::npos, "Prepare a structure-load item with the correct relative offset");
	check(encodeItemSnbt(structureItem.itemSnbt, error).has_value(), "Structure block template can be imported by the item editor");

	tools.setCordsMode(CordsMode::Clone);
	tools.setCloneMove(CloneMove::Move);
	check(tools.cords.cloneMove == CloneMove::None, "A clone move requires a mask");
	tools.setCloneMask(CloneMask::Masked);
	tools.setCloneMove(CloneMove::Move);
	tools.setCloneMask(CloneMask::None);
	check(tools.cords.cloneMove == CloneMove::None, "Clearing a mask also clears movement");
	tools.setCloneMask(CloneMask::Replace);
	tools.setCloneMove(CloneMove::Move);
	tools.setCordsMode(CordsMode::Clone);
	check(tools.cords.cloneMask == CloneMask::Replace && tools.cords.cloneMove == CloneMove::Move,
	      "Re-selecting Clone preserves its choices");
	tools.setCordsMode(CordsMode::SetBlock);
	tools.setCloneMask(CloneMask::Masked);
	tools.setCloneMove(CloneMove::Force);
	tools.setCordsMode(CordsMode::Clone);
	check(tools.cords.cloneMask == CloneMask::None && tools.cords.cloneMove == CloneMove::None,
	      "Switching to SetBlock clears clone-only choices before returning to Clone");

	Construction delivery;
	delivery.worldChanged({&level, &player, 0, {0, 63, 0}});
	delivery.setBuilderEnabled(true);
	delivery.builder.commandsPerTick = 2;
	const BuildAim line{BlockHit{{10, 64, 10}, 3}, ViewAngles{0, 0}, "minecraft:stone"};
	delivery.rightClick(line, true);
	const auto attempted = delivery.commandsForTick();
	check(attempted.commands == first, "Prepare a native tick without moving its commands out of the queue");
	delivery.commandsSent(attempted, 1);
	check(delivery.commandsForTick().commands.empty(), "Stop after a native command rejection");
	delivery.undo();
	const auto undo = delivery.commandsForTick();
	check(undo.commands == std::vector<std::string>{"/fill 10 64 11 10 64 12 air"}, "Undo only the part submitted to the game");
	delivery.commandsSent(undo, 0);
	delivery.undo();
	check(delivery.drainTick() == undo.commands, "A rejected undo leaves the operation available for retry");
	delivery.redo();
	const auto oldWorld = delivery.commandsForTick();
	delivery.worldChanged({&level, &player, 1, {0, 63, 0}});
	delivery.rightClick(line, true);
	delivery.commandsSent(oldWorld, oldWorld.commands.size());
	check(delivery.drainTick() == first, "A reply from the old dimension cannot advance the new queue");

	const BuildContext world{&level, &player, 0, {10, 64, 10}, &otherLevel};
	Construction schematic;
	schematic.worldChanged(world);
	schematic.setBuilderMode(BuilderMode::Schematic);
	const std::vector<SchematicPlacement> blocks{{{11, 64, 10}, {12, 64, 10}, "stone"},
	                                           {{400, 64, -401}, {400, 64, -401}, "sand", true}};
	const auto imported = schematic.queueSchematic(world, blocks);
	check(imported.queued && schematic.builder.enabled && imported.message.find("2 command(s)") != std::string::npos,
	      "Import starts a disabled builder and keeps absolute cells and converter order");
	constexpr std::string_view save = "worlds/test";
	bool loaded = false;
	unsigned probes = 0;
	const auto probe = [&](const ConstructionArea& bounds) {
		check(bounds[0] == BlockPosition{400, 64, -401} && bounds[1] == bounds[0], "Probe the exact distant batch only");
		++probes;
		return AreaReadiness{loaded ? 1u : 0u, 1u};
	};
	schematic.builder.commandsPerTick = 1;
	auto batch = schematic.nativeBatch(world, 100, true, probe, save);
	check(probes == 0 && batch.commands == std::vector<std::string>{"/fill 11 64 10 12 64 10 stone"},
	      "A near batch uses neither a ticking area nor a probe");
	schematic.commandsSent(batch, 1);
	batch = schematic.nativeBatch(world, 110, true, probe, save);
	check(batch.kind == ConstructionBatch::Kind::AddArea && schematic.pendingAreaRemovals.size() == 1,
	      "Journal the exact named ticking area before submitting it");
	const auto areaName = batch.areaName;
	schematic.commandsSent(batch, 1);
	check(schematic.nativeBatch(world, 120, true, probe, save).commands.empty() && probes == 1,
	      "Wait for the hosted terrain probe before sending a distant command");
	loaded = true;
	batch = schematic.nativeBatch(world, 130, true, probe, save);
	check(batch.commands == std::vector<std::string>{"/setblock 400 64 -401 sand"}, "Resume the distant build once its columns load");
	schematic.undo();
	schematic.commandsSent(batch, 1);
	check(schematic.nativeBatch(world, 140, true, probe, save).commands == std::vector<std::string>{"/setblock 400 64 -401 air"},
	      "A queued undo follows the completed build and starts with the last block");
	schematic.worldChanged({});
	auto nether = world;
	nether.dimension = 1;
	schematic.worldChanged(nether);
	check(schematic.nativeBatch(nether, 150, true, probe, save).commands.empty(), "Never clean an area using another dimension's sender");
	schematic.worldChanged(world);
	check(schematic.nativeBatch(world, 160, true, probe, "worlds/other").commands.empty(), "Never clean a different save's area");
	batch = schematic.nativeBatch(world, 170, false, {}, save);
	check(batch.commands == std::vector<std::string>{"/tickingarea remove " + areaName}, "Recover the owned area on rejoining its save and dimension");
	schematic.commandsSent(batch, 0);
	check(schematic.nativeBatch(world, 180, true, probe, save).areaName == areaName, "Retain the area after rejected cleanup");
	schematic.commandsSent(batch, 1);
	check(schematic.pendingAreaRemovals.empty() && !schematic.hasActiveTickingArea(), "An acknowledged removal clears the journal");

	Construction longLine;
	const BuildContext westWorld{&level, &player, 0, {-48.f, 59.f, -160.f}, &otherLevel};
	longLine.worldChanged(westWorld);
	longLine.setBuilderEnabled(true);
	longLine.builder.blockLengthText = "800";
	longLine.builder.repeat = 1;
	longLine.builder.gap = 0;
	const BuildAim west{BlockHit{{-48, 59, -160}, 4}, ViewAngles{0, 90}, "minecraft:stone"};
	longLine.rightClick(west, true);
	unsigned columnsReady = 4;
	const auto longProbe = [&](const ConstructionArea& bounds) {
		return sampleConstructionColumns(bounds, [&](const auto& column) { return column[0] > -4 - static_cast<int>(columnsReady); });
	};
	const auto add = longLine.nativeBatch(westWorld, 100, true, longProbe, save);
	check(add.kind == ConstructionBatch::Kind::AddArea && add.commands.front().find("-848 59 -160 -49 59 -160") != std::string::npos,
	      "The reported 800-block line covers the exact 50 negative-coordinate chunk columns");
	longLine.commandsSent(add, 1, 100);
	check(longLine.nativeBatch(westWorld, 1000, true, longProbe, save).commands.empty(), "A partially loaded line waits for its remaining columns");
	columnsReady = 35;
	check(longLine.nativeBatch(westWorld, 14500, true, longProbe, save).commands.empty() &&
	      longLine.nativeBatch(westWorld, 20000, true, longProbe, save).commands.empty(), "Newly ready chunks extend the wait beyond the original timeout");
	columnsReady = 50;
	const auto place = longLine.nativeBatch(westWorld, 20500, true, longProbe, save);
	check(place.commands == std::vector<std::string>{"/fill -848 59 -160 -49 59 -160 stone"}, "Send the complete native line after the server reports all 50 columns ready");
	longLine.commandsSent(place, 1, 20500);
	check(longLine.nativeBatch(westWorld, 20550, true, longProbe, save).commands.empty() &&
	      longLine.nativeBatch(westWorld, 21000, true, longProbe, save).kind == ConstructionBatch::Kind::RemoveArea,
	      "Keep the ticking area for the last fill to execute before removal");

	Construction shapes;
	shapes.worldChanged(world);
	shapes.setBuilderEnabled(true);
	shapes.setBuilderMode(BuilderMode::Shapes);
	shapes.builder.shape = BuilderShape::Sphere;
	shapes.builder.sphereRadiusText = "2";
	check(shapes.shouldBlockVanillaClick(line) && shapes.selection(line)[0].minimum == BlockPosition{10, 64, 11} &&
	      shapes.selection(line)[0].maximum == BlockPosition{14, 68, 15}, "Sphere preview grows from the clicked face and suppresses vanilla placement");
}
