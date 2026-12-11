#include "Construction.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <iterator>
#include <utility>

namespace BuildHelper::Win32 {
namespace {

constexpr int worldEdge = 29999999;
constexpr int yMax = 255;
constexpr int fillLimit = 32768;
constexpr int lengthLimit = 1000000;  // AutoBuilder::lineLength
constexpr std::size_t commandLimit = 4096;  // Bound the queue on 32-bit hosts.
constexpr std::size_t historyLimit = 32;

bool validBlock(const BlockPosition& p) {
	return p[0] >= -worldEdge && p[0] <= worldEdge && p[1] >= 0 && p[1] <= yMax &&
	       p[2] >= -worldEdge && p[2] <= worldEdge;
}

std::string coordinates(const BlockPosition& p) {
	return std::to_string(p[0]) + ' ' + std::to_string(p[1]) + ' ' + std::to_string(p[2]);
}

SelectionBox box(BlockPosition a, BlockPosition b, float r, float g, float blue, float alpha) {
	for (std::size_t i = 0; i < a.size(); ++i)
		if (a[i] > b[i])
			std::swap(a[i], b[i]);
	return {a, b, r, g, blue, alpha};
}

BlockPosition advance(BlockPosition point, const BlockPosition& axis, int distance) {
	for (std::size_t i = 0; i < point.size(); ++i)
		point[i] += axis[i] * distance;
	return point;
}

std::string_view trim(std::string_view value) {
	const auto start = value.find_first_not_of(" \t\r\n");
	if (start == value.npos)
		return {};
	return value.substr(start, value.find_last_not_of(" \t\r\n") - start + 1);
}

int positive(std::string_view text, int fallback) {
	text = trim(text);
	if (text.empty())
		return fallback;
	// Like the original stoll-based settings, keep the positive prefix and
	// clamp the effective length rather than breaking the existing default.
	if (text.front() == '+')
		text.remove_prefix(1);
	long long value = 0;
	const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
	if (parsed.ec != std::errc{})
		return fallback;
	return static_cast<int>(std::clamp(value, 1LL, static_cast<long long>(lengthLimit)));
}

std::string blockArgument(const AutoBuilderSettings& settings, std::string_view held) {
	const auto custom = trim(settings.blockText);
	std::string value(custom.empty() ? trim(held) : custom);
	std::transform(value.begin(), value.end(), value.begin(), [](char c) {
		return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 'a' - 'A') : c;
	});
	for (const std::string_view prefix : {"item.", "tile.", "minecraft:"})
		if (value.compare(0, prefix.size(), prefix) == 0)
			value.erase(0, prefix.size());
	const auto split = value.find_first_of(" \t");
	const auto id = std::string_view(value).substr(0, split);
	if (id.empty() || id.size() > 64)
		return {};
	bool colon = false;
	for (std::size_t i = 0; i < id.size(); ++i) {
		const auto c = id[i];
		if (c == ':' && !colon && i != 0 && i + 1 < id.size())
			colon = true;
		else if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.'))
			return {};
	}
	int data = settings.blockData;
	if (split != value.npos) {
		const auto suffix = trim(std::string_view(value).substr(split));
		if (suffix.empty())
			return {};
		const auto end = suffix.data() + suffix.size();
		const auto converted = std::from_chars(suffix.data(), end, data);
		if (converted.ec != std::errc{} || converted.ptr != end || data < 0 || data > 255)
			return {};
	}
	return split != value.npos || settings.useBlockData
	    ? std::string(id) + ' ' + std::to_string(std::clamp(data, 0, 255)) : std::string(id);
}

bool addFill(const BlockPosition& lo, const BlockPosition& hi, const std::string& block,
             std::vector<std::string>& commands, std::vector<std::string>& backward, bool singleUsesSetblock) {
	const auto dx = hi[0] - lo[0] + 1, dy = hi[1] - lo[1] + 1, dz = hi[2] - lo[2] + 1;
	const auto volume = static_cast<long long>(dx) * dy * dz;
	if (volume > static_cast<long long>(commandLimit) * fillLimit)
		return false;
	if (volume <= fillLimit) {
		if (commands.size() >= commandLimit)
			return false;
		const auto prefix = volume == 1 && singleUsesSetblock ? "/setblock " + coordinates(lo) + ' '
		    : "/fill " + coordinates(lo) + ' ' + coordinates(hi) + ' ';
		commands.push_back(prefix + block);
		// AutoBuilder's original Undo clears the generated geometry; it does
		// not restore the blocks that were present before the operation.
		backward.push_back(prefix + "air");
		return true;
	}
	// AutoBuilder::addFill splits the longest dimension (X wins ties, then Y).
	const std::size_t axis = dx >= dy && dx >= dz ? 0 : dy >= dz ? 1 : 2;
	auto end = hi, start = lo;
	end[axis] = lo[axis] + (hi[axis] - lo[axis]) / 2;
	start[axis] = end[axis] + 1;
	return addFill(lo, end, block, commands, backward, singleUsesSetblock) &&
	       addFill(start, hi, block, commands, backward, singleUsesSetblock);
}

std::string relativeCommand(const AutoCordsSettings& settings, const std::array<BlockPosition, 4>& points, std::size_t count) {
	constexpr const char* commands[] = {"/setblock", "/fill", "/clone", "/tickingarea add", "/testforblocks"};
	constexpr const char* masks[] = {"", "filtered", "masked", "replace"};
	constexpr const char* moves[] = {"", "force", "move", "normal"};
	std::string result = commands[static_cast<unsigned>(settings.mode)];
	for (std::size_t i = 1; i < count; ++i) {
		for (std::size_t j = 0; j < 3; ++j) {
			result += " ~";
			const int relative = points[i][j] - points[0][j];
			if (relative != 0)
				result += std::to_string(relative);
		}
	}
	if (settings.mode == CordsMode::Clone && settings.cloneMask != CloneMask::None) {
		result += ' ';
		result += masks[static_cast<unsigned>(settings.cloneMask)];
		if (settings.cloneMove != CloneMove::None) {
			result += ' ';
			result += moves[static_cast<unsigned>(settings.cloneMove)];
		}
	}
	return result;
}

std::string commandBlockItem(const std::string& command) {
	// relativeCommand emits only fixed command words and numeric coordinates.
	return "{Count:1b,Damage:0s,Name:\"minecraft:command_block\",tag:{BlockEntityTag:{id:\"CommandBlock\",Command:\"" + command +
	       "\",ExecuteOnFirstTick:0b,TrackOutput:1b,auto:0b,powered:0b,conditionMet:0b,TickDelay:0}}}";
}

std::string structureBlockItem(StructureMode mode, const BlockPosition& origin, const BlockPosition& a, const BlockPosition& b) {
	const auto area = box(a, b, 0, 0, 0, 0);
	std::string out = "{Count:1b,Damage:0s,Name:\"minecraft:structure_block\",tag:{display:{Lore:[\"(+DATA)\"]},"
	                  "BlockEntityTag:{id:\"StructureBlock\",data:";
	out += mode == StructureMode::Save ? '1' : '2';
	out += ",dataField:\"\",ignoreEntities:0b,includePlayers:0b,integrity:100f,isPowered:0b,mirror:0b,redstoneSaveMode:0,"
	       "removeBlocks:0b,rotation:0b,seed:0l,showBoundingBox:1b,structureName:\"\"";
	for (std::size_t i = 0; i < 3; ++i) {
		const char axis = "xyz"[i];
		out += ',';
		out += axis;
		out += "StructureOffset:" + std::to_string(area.minimum[i] - origin[i]);
		out += ',';
		out += axis;
		out += "StructureSize:" + std::to_string(area.maximum[i] - area.minimum[i] + 1);
	}
	return out + "}}}";
}

}  // namespace

std::optional<BlockPosition> placementPosition(const BlockHit& hit) {
	constexpr BlockPosition offsets[] = {{0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}, {-1, 0, 0}, {1, 0, 0}};
	if (hit.face >= std::size(offsets) || !validBlock(hit.block))
		return std::nullopt;
	const auto result = advance(hit.block, offsets[hit.face], 1);
	return validBlock(result) ? std::optional<BlockPosition>(result) : std::nullopt;
}

std::optional<BlockPosition> axisFromView(ViewAngles view, bool verticalDirection) {
	if (!std::isfinite(view.pitch) || !std::isfinite(view.yaw) || std::abs(view.pitch) > 90.01f)
		return std::nullopt;
	constexpr float radians = 0.017453292519943295f;
	const float pitch = view.pitch * radians;
	const float yaw = view.yaw * radians;
	const float dx = -std::sin(yaw) * std::cos(pitch);
	const float dz = std::cos(yaw) * std::cos(pitch);
	if (verticalDirection && std::abs(view.pitch) >= 80.f)
		return BlockPosition{0, view.pitch > 0.f ? -1 : 1, 0};
	if (std::abs(dx) >= std::abs(dz))
		return BlockPosition{dx >= 0.f ? 1 : -1, 0, 0};
	return BlockPosition{0, 0, dz >= 0.f ? 1 : -1};
}

void Construction::worldChanged(const BuildContext& context) {
	if (level == context.level && player == context.player && dimension == context.dimension)
		return;
	level = context.level;
	player = context.player;
	dimension = context.dimension;
	resetCords();
	resetBuffer();
	undoStack.clear();
	redoStack.clear();
	prevZ = prevY = false;
	notices.clear();
	anchor.reset();
	lockedAxis.reset();
}

void Construction::resetCords() {
	clickCount = 0;
	structureOrigin = false;
	savedPose.reset();
}

void Construction::setCordsEnabled(bool enabled) {
	if (cords.enabled == enabled)
		return;
	cords.enabled = enabled;
	resetCords();
	if (enabled)
		notices.emplace_back("[AutoCords] First click must be on a command or structure block, then click on other points. Restart the module to reset if you mis-click.");
}

void Construction::setCordsMode(CordsMode mode) {
	if (cords.mode != mode) {
		cords.mode = mode;
		resetCords();
	}
	if (mode != CordsMode::Clone)
		setCloneMask(CloneMask::None);
}

void Construction::setCloneMask(CloneMask mask) {
	cords.cloneMask = cords.mode == CordsMode::Clone ? mask : CloneMask::None;
	if (cords.cloneMask == CloneMask::None)
		cords.cloneMove = CloneMove::None;
}

void Construction::setCloneMove(CloneMove move) {
	cords.cloneMove = cords.mode == CordsMode::Clone && cords.cloneMask != CloneMask::None ? move : CloneMove::None;
}

void Construction::setStructureMode(StructureMode mode) {
	if (cords.structure != mode) {
		cords.structure = mode;
		resetCords();
	}
}

void Construction::setBuilderEnabled(bool enabled) {
	if (builder.enabled == enabled)
		return;
	builder.enabled = enabled;
	// The original pauses an active job on disable; only Reset buffer or a
	// world change discards the command queue.
	if (enabled) {
		anchor.reset();
		notices.emplace_back("[AutoBuilder] Commands work only if you have OP (operator) rights or cheats are enabled.");
		notices.push_back("[AutoBuilder] Right-click to build. Repeat=" + std::to_string(positive(builder.repeatText, builder.repeat)) +
		                  ", length=" + std::to_string(positive(builder.blockLengthText, 2)) +
		                  ", gap=" + std::to_string(std::clamp(builder.gap, 0, 64)) + '.');
		if (builder.stickyMode)
			notices.emplace_back("[AutoBuilder] Sticky mode: right-click two opposite corners to fill a cuboid.");
	} else if (!queued.empty()) {
		notices.emplace_back("[AutoBuilder] Build paused.");
	}
}

void Construction::setStickyMode(bool enabled) {
	builder.stickyMode = enabled;
	if (!enabled)
		anchor.reset();
}

void Construction::setDirectionLock(bool enabled, const std::optional<ViewAngles>& view) {
	builder.lockDirection = enabled;
	lockedAxis = enabled && view ? axisFromView(*view, builder.verticalDirection) : std::nullopt;
	if (lockedAxis)
		notices.push_back("[AutoBuilder] Direction locked: " + coordinates(*lockedAxis) + '.');
}

void Construction::resetBuffer(bool notify) {
	if (notify)
		notices.emplace_back(!queued.empty() ? "[AutoBuilder] Buffer reset." : "[AutoBuilder] Buffer is already empty.");
	queued.clear();
	next = 0;
	jobBounds.reset();
	recording.reset();
}

void Construction::replay(bool redo) {
	if (!level || !player)
		return;
	if (!queued.empty()) {
		notices.emplace_back("[AutoBuilder] Wait for the current build to finish.");
		return;
	}
	auto& source = redo ? redoStack : undoStack;
	auto& destination = redo ? undoStack : redoStack;
	if (source.empty()) {
		notices.emplace_back(redo ? "[AutoBuilder] Nothing to redo." : "[AutoBuilder] Nothing to undo.");
		return;
	}
	auto commands = redo ? source.back().forward : source.back().backward;
	destination.push_back(std::move(source.back()));
	source.pop_back();
	queued = std::move(commands);
	next = 0;
	notices.push_back(std::string(redo ? "[AutoBuilder] Redo queued (" : "[AutoBuilder] Undo queued (") +
	                  std::to_string(queued.size()) + " command(s)).");
}

void Construction::undo() { replay(false); }
void Construction::redo() { replay(true); }

void Construction::updateUndoHotkeys(bool playing, bool zDown, bool yDown) {
	if (!playing || !builder.enabled || !builder.undoHotkeys) {
		prevZ = prevY = false;
		return;
	}
	if (zDown && !prevZ)
		undo();
	if (yDown && !prevY)
		redo();
	prevZ = zDown;
	prevY = yDown;
}

bool Construction::shouldBlockVanillaClick(const BuildAim& aim) const {
	return level && player && cords.enabled && cords.axeToolMode && aim.woodenAxe && aim.hit.has_value();
}

std::optional<BlockPosition> Construction::direction(const BuildAim& aim) const {
	if (builder.lockDirection && lockedAxis)
		return lockedAxis;
	return aim.view ? axisFromView(*aim.view, builder.verticalDirection) : std::nullopt;
}

int Construction::lineLength() const {
	const long long r = positive(builder.repeatText, builder.repeat);
	const long long bl = positive(builder.blockLengthText, 2);
	return static_cast<int>(std::min<long long>(lengthLimit, r * bl + (r - 1) * std::clamp(builder.gap, 0, 64)));
}

void Construction::cordsClick(const BuildAim& aim, ConstructionFeedback& result) {
	if (!cords.enabled || (cords.axeToolMode && !aim.woodenAxe) || !aim.hit || !validBlock(aim.hit->block))
		return;
	const auto& hit = *aim.hit;
	if (clickCount == 0) {
		if (hit.kind == HitBlockKind::Other) {
			result.messages.emplace_back("[AutoCords] First click must be a command block or structure block.");
			return;
		}
		structureOrigin = hit.kind == HitBlockKind::Structure;
		clickedBlocks[clickCount++] = hit.block;
		if (cords.teleportBackToOrigin && aim.position && aim.view)
			savedPose = PlayerPose{*aim.position, *aim.view};
		result.messages.push_back(std::string("[AutoCords] Origin (") + (structureOrigin ? "structure block" : "command block") +
		                          ") saved at " + coordinates(hit.block) + '.');
		return;
	}
	constexpr std::size_t requiredByMode[] = {2, 3, 4, 3, 4};
	const auto required = structureOrigin ? (cords.structure == StructureMode::Save ? 3u : 2u)
	                                      : requiredByMode[static_cast<unsigned>(cords.mode)];
	clickedBlocks[clickCount++] = hit.block;
	if (clickCount < required) {
		result.messages.push_back("[AutoCords] Point " + std::to_string(clickCount) + " saved at " + coordinates(hit.block) + '.');
		return;
	}
	if (!structureOrigin) {
		result.clipboard = relativeCommand(cords, clickedBlocks, clickCount);
		result.messages.push_back("[AutoCords] " + result.clipboard);
		if (cords.giveBlockItem)
			result.itemSnbt = commandBlockItem(result.clipboard);
	} else if (cords.structure != StructureMode::None) {
		result.clipboard = structureBlockItem(cords.structure, clickedBlocks[0], clickedBlocks[1], clickedBlocks[clickCount - 1]);
		if (cords.giveBlockItem)
			result.itemSnbt = result.clipboard;
		result.messages.emplace_back("[AutoCords] Structure SNBT ready for the clipboard.");
	} else {
		result.messages.emplace_back("[AutoCords] Structure block detected, but Struct LOAD/SAVE not set.");
	}
	if (cords.teleportBackToOrigin)
		result.restore = savedPose;
	resetCords();
}

void Construction::builderClick(const BuildAim& aim, bool senderAvailable, ConstructionFeedback& result) {
	if (!builder.enabled || !aim.hit)
		return;
	const auto start = placementPosition(*aim.hit);
	if (!start)
		return;
	if (!queued.empty()) {
		result.messages.emplace_back("[AutoBuilder] A build is already in progress.");
		return;
	}
	if (!senderAvailable) {
		result.messages.emplace_back("[AutoBuilder] The game's command sender is unavailable.");
		return;
	}
	const auto block = blockArgument(builder, aim.heldBlock);
	if (block.empty()) {
		result.messages.emplace_back("[AutoBuilder] Hold a block or type a block id in the Block field.");
		return;
	}
	if (builder.stickyMode && !anchor) {
		anchor = start;
		result.messages.push_back("[AutoBuilder] First corner set at " + coordinates(*start) + ". Right-click the opposite corner.");
		return;
	}

	BuildOp proposed;
	SelectionBox bounds{};
	bool ok = true;
	if (builder.stickyMode) {
		bounds = box(*anchor, *start, .2f, 1.f, .2f, builder.renderAlpha);
		anchor.reset();
		ok = addFill(bounds.minimum, bounds.maximum, block, proposed.forward, proposed.backward, false);
	} else {
		if (builder.lockDirection && !lockedAxis && aim.view)
			lockedAxis = axisFromView(*aim.view, builder.verticalDirection);
		const auto axis = direction(aim);
		if (!axis) {
			result.messages.emplace_back("[AutoBuilder] Camera direction unavailable.");
			return;
		}
		const int total = lineLength();
		const auto last = advance(*start, *axis, total - 1);
		if (!validBlock(last)) {
			result.messages.emplace_back("[AutoBuilder] Line extends outside the world build bounds.");
			return;
		}
		bounds = box(*start, last, .2f, 1.f, .2f, builder.renderAlpha);
		const int gap = std::clamp(builder.gap, 0, 64);
		const int length = gap == 0 ? total : positive(builder.blockLengthText, 2);
		for (int startIndex = 0; ok && startIndex < total; startIndex += length + gap) {
			const int endIndex = std::min(startIndex + length, total) - 1;
			const auto segment = box(advance(*start, *axis, startIndex), advance(*start, *axis, endIndex), 0, 0, 0, 0);
			ok = addFill(segment.minimum, segment.maximum, block, proposed.forward, proposed.backward, true);
		}
	}
	if (!ok || proposed.forward.empty()) {
		result.messages.emplace_back("[AutoBuilder] Selection is too large for the Win32 command buffer.");
		return;
	}
	queued = proposed.forward;
	recording = std::move(proposed);
	next = 0;
	jobBounds = bounds;
	result.messages.push_back("[AutoBuilder] Build queued: " + std::to_string(queued.size()) + " command(s).");
}

ConstructionFeedback Construction::rightClick(const BuildAim& aim, bool senderAvailable) {
	ConstructionFeedback result;
	if (level && player) {
		cordsClick(aim, result);
		builderClick(aim, senderAvailable, result);
	}
	return result;
}

std::vector<std::string> Construction::takeNotices() {
	return std::exchange(notices, {});
}

std::vector<std::string> Construction::drainTick() {
	std::vector<std::string> batch;
	if (!builder.enabled || queued.empty() || !level || !player)
		return batch;
	const auto end = std::min(queued.size(), next + static_cast<std::size_t>(std::clamp(builder.commandsPerTick, 1, 20)));
	batch.reserve(end - next);
	while (next < end)
		batch.push_back(std::move(queued[next++]));
	if (next == queued.size()) {
		if (recording) {
			if (undoStack.size() == historyLimit)
				undoStack.erase(undoStack.begin());
			undoStack.push_back(std::move(*recording));
			redoStack.clear();
			notices.push_back("[AutoBuilder] Build commands sent (" + std::to_string(queued.size()) + "). Undo is available.");
		}
		resetBuffer();
	}
	return batch;
}

std::vector<SelectionBox> Construction::selection(const BuildAim& aim) const {
	std::vector<SelectionBox> result;
	if (!level || !player)
		return result;
	if (cords.enabled && cords.renderSelection) {
		for (std::size_t i = 0; i < clickCount; ++i)
			result.push_back(box(clickedBlocks[i], clickedBlocks[i], .2f, .8f, 1.f, cords.renderAlpha));
		if (clickCount >= 3)
			result.push_back(box(clickedBlocks[1], clickedBlocks[2], 1.f, .6f, .2f, cords.renderAlpha));
	}
	if (builder.enabled && builder.renderSelection) {
		const float alpha = builder.renderAlpha;
		if (anchor)
			result.push_back(box(*anchor, *anchor, .2f, .8f, 1.f, alpha));
		if (jobBounds) {
			auto current = *jobBounds;
			current.alpha = alpha;
			result.push_back(current);
		} else if (aim.hit) {
			if (const auto start = placementPosition(*aim.hit)) {
				if (builder.stickyMode && anchor)
					result.push_back(box(*anchor, *start, 1.f, .6f, .2f, alpha));
				else if (!builder.stickyMode) {
					if (const auto axis = direction(aim)) {
						const auto last = advance(*start, *axis, lineLength() - 1);
						if (validBlock(last))
							result.push_back(box(*start, last, 1.f, .6f, .2f, alpha));
					}
				}
			}
		}
	}
	return result;
}

}  // namespace BuildHelper::Win32
