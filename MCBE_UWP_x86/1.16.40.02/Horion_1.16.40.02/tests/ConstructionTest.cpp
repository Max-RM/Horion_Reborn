#include "../Source/Win32/Construction.h"
#include "../Source/Win32/ItemSnbt.h"

#include <cstdlib>
#include <iostream>

using namespace BuildHelper::Win32;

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
	check(tools.drainTick() == std::vector<std::string>{"/fill 10 64 11 10 64 12 air", "/fill 10 64 16 10 64 17 air"},
	      "Undo clears the same geometry as the original");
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
}
