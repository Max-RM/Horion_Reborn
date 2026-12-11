#include "Construction.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <charconv>
#include <cmath>
#include <iterator>
#include <utility>

namespace Horion::Win32 {
namespace {

constexpr int worldEdge = 29999999;
constexpr int yMax = 255;
constexpr int fillLimit = 32768;
constexpr int lengthLimit = 1000000;  // AutoBuilder::lineLength
constexpr std::size_t commandLimit = 4096;  // Bound the queue on 32-bit hosts.
constexpr std::size_t schematicCommandLimit = 262144;
constexpr std::size_t historyLimit = 32;
constexpr int vanillaAreaChunks = 100;

int chunkOf(int block) { return block >= 0 ? block / 16 : (block - 15) / 16; }

int chunks(const BlockPosition& lo, const BlockPosition& hi, unsigned axis) {
	return chunkOf(hi[axis]) - chunkOf(lo[axis]) + 1;
}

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
	if (custom.empty() && trim(held).empty() && settings.airWhenNoBlock) return "air";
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
	const auto overrideData = trim(settings.blockDataText);
	if (split != value.npos || !overrideData.empty()) {
		const auto suffix = split != value.npos ? trim(std::string_view(value).substr(split)) : overrideData;
		if (suffix.empty())
			return {};
		const auto end = suffix.data() + suffix.size();
		const auto converted = std::from_chars(suffix.data(), end, data);
		if (converted.ec != std::errc{} || converted.ptr != end || data < 0 || data > 255)
			return {};
	}
	return split != value.npos || !overrideData.empty() || settings.useBlockData
	    ? std::string(id) + ' ' + std::to_string(std::clamp(data, 0, 255)) : std::string(id);
}

bool addFill(const BlockPosition& lo, const BlockPosition& hi, const std::string& block,
             std::vector<std::string>& commands, std::vector<std::string>& backward, bool singleUsesSetblock,
             std::size_t budget = commandLimit, int maxVolume = fillLimit) {
	const auto dx = hi[0] - lo[0] + 1, dy = hi[1] - lo[1] + 1, dz = hi[2] - lo[2] + 1;
	const auto volume = static_cast<long long>(dx) * dy * dz;
	if (volume > static_cast<long long>(budget) * maxVolume)
		return false;
	const int chunkX = chunks(lo, hi, 0), chunkZ = chunks(lo, hi, 2);
	const bool wide = std::int64_t(chunkX) * chunkZ > vanillaAreaChunks;
	if (volume <= maxVolume && !wide) {
		if (commands.size() >= budget)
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
	const std::size_t axis = wide ? (chunkX >= chunkZ ? 0 : 2) : (dx >= dy && dx >= dz ? 0 : dy >= dz ? 1 : 2);
	auto end = hi, start = lo;
	end[axis] = lo[axis] + (hi[axis] - lo[axis]) / 2;
	start[axis] = end[axis] + 1;
	return addFill(lo, end, block, commands, backward, singleUsesSetblock, budget, maxVolume) &&
	       addFill(start, hi, block, commands, backward, singleUsesSetblock, budget, maxVolume);
}

std::optional<ConstructionArea> placementArea(std::string_view command) {
	const bool fill = command.substr(0, 6) == "/fill ";
	if (!fill && command.substr(0, 10) != "/setblock ") return {};
	command.remove_prefix(fill ? 6 : 10); // Commands in this queue are /fill and /setblock.
	ConstructionArea box{};
	for (unsigned i = 0; i < (fill ? 6u : 3u); ++i) {
		const auto end = command.find(' ');
		if (end == command.npos) return {};
		int& value = box[i / 3][i % 3];
		const auto parsed = std::from_chars(command.data(), command.data() + end, value);
		if (parsed.ec != std::errc{} || parsed.ptr != command.data() + end) return {};
		command.remove_prefix(end + 1);
	}
	if (!fill) box[1] = box[0];
	return box;
}

void include(ConstructionArea& area, const ConstructionArea& cells) {
	for (unsigned axis = 0; axis < 3; ++axis) {
		area[0][axis] = std::min(area[0][axis], cells[0][axis]);
		area[1][axis] = std::max(area[1][axis], cells[1][axis]);
	}
}

bool nearby(const ConstructionArea& area, const Position& feet) {
	const float point[]{feet.x, feet.y, feet.z};
	float square = 0.f;
	for (unsigned axis = 0; axis < 3; ++axis) {
		const auto distance = std::max(std::abs(point[axis] - area[0][axis]), std::abs(point[axis] - area[1][axis]));
		square += distance * distance;
	}
	return square <= 25.f * 25.f;
}

template <typename Emit>
bool addCuboid(const SelectionBox& bounds, BuilderShell shell, const Emit& emit) {
	if (shell == BuilderShell::Solid) return emit(bounds.minimum, bounds.maximum);
	struct Run { int lo, hi; bool edge; };
	std::array<std::vector<Run>, 3> runs;
	for (std::size_t axis = 0; axis < runs.size(); ++axis) {
		const int lo = bounds.minimum[axis], hi = bounds.maximum[axis];
		runs[axis].push_back({lo, lo, true});
		if (hi - lo > 1) runs[axis].push_back({lo + 1, hi - 1, false});
		if (hi > lo) runs[axis].push_back({hi, hi, true});
	}
	const int edges = shell == BuilderShell::Frame ? 2 : 1;
	for (const auto& x : runs[0]) for (const auto& y : runs[1]) for (const auto& z : runs[2])
		if (int(x.edge) + int(y.edge) + int(z.edge) >= edges && !emit({x.lo, y.lo, z.lo}, {x.hi, y.hi, z.hi})) return false;
	return true;
}

BlockPosition sphereRadii(const AutoBuilderSettings& settings) {
	const int radius = std::min(positive(settings.sphereRadiusText, 5), 127);
	const int squashed = radius * (100 - std::clamp(settings.sphereSquash, 0, 100)) / 100;
	BlockPosition radii{radius, radius, radius};
	radii[std::clamp(settings.sphereSquashAxis, 0, 2)] = squashed;
	if (settings.sphereSquashAxis2 >= 1 && settings.sphereSquashAxis2 <= 3) radii[settings.sphereSquashAxis2 - 1] = squashed;
	return radii;
}

BlockPosition shapeEnd(const AutoBuilderSettings& settings, const BlockPosition& start) {
	if (settings.shape == BuilderShape::Sphere) {
		const auto radii = sphereRadii(settings);
		return {start[0] + 2 * radii[0], start[1] + 2 * radii[1], start[2] + 2 * radii[2]};
	}
	return {start[0] + positive(settings.cubeLengthText, 5) - 1,
	        start[1] + positive(settings.cubeHeightText, 5) - 1,
	        start[2] + positive(settings.cubeWidthText, 5) - 1};
}

int sphereRun(const BlockPosition& radii, int y, int z) {
	if (std::abs(y) > radii[1] || std::abs(z) > radii[2] || radii[0] < 0) return -1;
	const double yr = radii[1] ? double(y) / radii[1] : 0.;
	const double zr = radii[2] ? double(z) / radii[2] : 0.;
	const double remaining = 1. - yr * yr - zr * zr;
	return remaining < -1e-9 ? -1 : int(std::floor(radii[0] * std::sqrt(std::max(0., remaining)) + 1e-9));
}

template <typename Emit>
bool addSphere(const BlockPosition& center, const BlockPosition& radii, BuilderShell shell, const Emit& emit) {
	const BlockPosition inner{radii[0] - 1, radii[1] - 1, radii[2] - 1};
	for (int y = -radii[1]; y <= radii[1]; ++y) for (int z = -radii[2]; z <= radii[2]; ++z) {
		const auto run = [&](int lo, int hi) {
			return emit({center[0] + lo, center[1] + y, center[2] + z}, {center[0] + hi, center[1] + y, center[2] + z});
		};
		const int outer = sphereRun(radii, y, z);
		if (outer < 0) continue;
		const int innerWidth = shell == BuilderShell::Solid ? -1 : std::min(outer - 1, sphereRun(inner, y, z));
		if (innerWidth < 0) {
			if (!run(-outer, outer)) return false;
		} else if (!run(-outer, -innerWidth - 1) || !run(innerWidth + 1, outer)) return false;
	}
	return true;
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

std::optional<ConstructionArea> constructionCommandBounds(std::string_view command) { return placementArea(command); }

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
	if (level == context.level && player == context.player && server == context.localServer && dimension == context.dimension)
		return;
	area.reset();
	level = context.level;
	player = context.player;
	server = context.localServer;
	dimension = context.dimension;
	schematicRequest.reset();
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
		if (builder.mode == BuilderMode::Sticky)
			notices.emplace_back("[AutoBuilder] Sticky mode: right-click two opposite corners to fill a cuboid.");
	} else if (!queued.empty()) {
		notices.emplace_back("[AutoBuilder] Build paused.");
	}
}

void Construction::setBuilderMode(BuilderMode mode) {
	if (builder.mode != mode) anchor.reset();
	builder.mode = mode;
}

void Construction::setStickyMode(bool enabled) { setBuilderMode(enabled ? BuilderMode::Sticky : BuilderMode::Line); }

void Construction::setDirectionLock(bool enabled, const std::optional<ViewAngles>& view) {
	builder.lockDirection = enabled;
	lockedAxis = enabled && view ? axisFromView(*view, builder.verticalDirection) : std::nullopt;
	if (lockedAxis)
		notices.push_back("[AutoBuilder] Direction locked: " + coordinates(*lockedAxis) + '.');
}

void Construction::resetBuffer(bool notify) {
	pendingReplay.reset();
	if (notify) {
		notices.emplace_back(!queued.empty() ? "[AutoBuilder] Buffer reset." : "[AutoBuilder] Buffer is already empty.");
		if (next != 0) {
			finishBuild(false);
			return;
		}
	}
	queued.clear();
	next = 0;
	++revision;
	action = BuildAction::Place;
	jobBounds.reset();
	recording.reset();
}

void Construction::replay(bool redo) {
	if (!level || !player)
		return;
	if (!queued.empty()) {
		pendingReplay = redo ? BuildAction::Redo : BuildAction::Undo;
		notices.emplace_back(redo ? "[AutoBuilder] Redo will run after the current build." : "[AutoBuilder] Undo will run after the current build.");
		return;
	}
	const auto& source = redo ? redoStack : undoStack;
	if (source.empty()) {
		notices.emplace_back(redo ? "[AutoBuilder] Nothing to redo." : "[AutoBuilder] Nothing to undo.");
		return;
	}
	if (redo) queued = source.back().forward;
	else queued.assign(source.back().backward.rbegin(), source.back().backward.rend());
	action = redo ? BuildAction::Redo : BuildAction::Undo;
	++revision;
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
	return level && player && aim.hit && ((cords.enabled && cords.axeToolMode && aim.woodenAxe) ||
	       (builder.enabled && (builder.mode == BuilderMode::Shapes || (builder.mode == BuilderMode::Sticky && builder.noBlockPlace))));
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
	if (!builder.enabled || !aim.hit || builder.mode == BuilderMode::Schematic)
		return;
	const bool sticky = builder.mode == BuilderMode::Sticky;
	const auto start = sticky && !builder.stickyFaceOffset ? std::optional<BlockPosition>{aim.hit->block} : placementPosition(*aim.hit);
	if (!start || !validBlock(*start))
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
	if (sticky && !anchor) {
		anchor = start;
		result.messages.push_back("[AutoBuilder] First corner set at " + coordinates(*start) + ". Right-click the opposite corner.");
		return;
	}

	BuildOp proposed;
	SelectionBox bounds{};
	bool ok = true;
	const auto emit = [&](const BlockPosition& lo, const BlockPosition& hi) {
		return addFill(lo, hi, block, proposed.forward, proposed.backward, false, commandLimit, wideFill ? INT32_MAX : fillLimit);
	};
	if (sticky) {
		bounds = box(*anchor, *start, .2f, 1.f, .2f, builder.renderAlpha);
		anchor.reset();
		ok = addCuboid(bounds, builder.stickyType, emit);
	} else if (builder.mode == BuilderMode::Shapes) {
		const auto end = shapeEnd(builder, *start);
		bounds = box(*start, end, .2f, 1.f, .2f, builder.renderAlpha);
		if (!validBlock(end)) {
			result.messages.emplace_back("[AutoBuilder] Shape extends outside the world build bounds.");
			return;
		}
		if (builder.shape == BuilderShape::Sphere) {
			const auto radii = sphereRadii(builder);
			const BlockPosition center{(*start)[0] + radii[0], (*start)[1] + radii[1], (*start)[2] + radii[2]};
			ok = addSphere(center, radii, builder.sphereType, emit);
		} else {
			ok = addCuboid(bounds, builder.cubeType, emit);
		}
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
			ok = addFill(segment.minimum, segment.maximum, block, proposed.forward, proposed.backward, true, commandLimit, wideFill ? INT32_MAX : fillLimit);
		}
	}
	if (!ok || proposed.forward.empty()) {
		result.messages.emplace_back("[AutoBuilder] Selection is too large for the Win32 command buffer.");
		return;
	}
	enqueue(std::move(proposed), bounds);
	if (builder.chatMessages) result.messages.push_back("[AutoBuilder] Build queued: " + std::to_string(queued.size()) + " command(s).");
}

void Construction::enqueue(BuildOp proposed, SelectionBox bounds) {
	queued = proposed.forward;
	recording = std::move(proposed);
	action = BuildAction::Place;
	next = 0;
	++revision;
	jobBounds = bounds;
}

SchematicQueueResult Construction::queueSchematic(const BuildContext& world, const std::vector<SchematicPlacement>& placements) {
	if (!level || !player || world.level != level || world.player != player || world.localServer != server || world.dimension != dimension)
		return {"The local world changed before import finished."};
	if (builder.mode != BuilderMode::Schematic) return {"Schematic mode was closed before import finished."};
	if (hasPendingBuild()) return {"A build is already in progress."};
	if (placements.empty()) return {"The schematic produced no blocks to place."};
	auto bounds = box(placements.front().first, placements.front().last, .2f, 1.f, .2f, builder.renderAlpha);
	BuildOp proposed;
	for (const auto& placement : placements) {
		const auto cell = box(placement.first, placement.last, 0, 0, 0, 0);
		if (!validBlock(cell.minimum) || !validBlock(cell.maximum)) return {"The schematic extends outside the build bounds."};
		if (!addFill(cell.minimum, cell.maximum, placement.block, proposed.forward, proposed.backward, placement.single,
		             schematicCommandLimit, wideFill ? INT32_MAX : fillLimit))
			return {"The schematic exceeds the x86 command buffer. Try Schematic optimize."};
		for (std::size_t axis = 0; axis < 3; ++axis) {
			bounds.minimum[axis] = std::min(bounds.minimum[axis], cell.minimum[axis]);
			bounds.maximum[axis] = std::max(bounds.maximum[axis], cell.maximum[axis]);
		}
	}
	enqueue(std::move(proposed), bounds);
	builder.enabled = true;
	return {"Schematic queued: " + std::to_string(queued.size()) + " command(s).", true};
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

Construction::BuildOp Construction::BuildOp::takePrefix(std::size_t count) {
	if (count == forward.size()) return std::move(*this);
	const auto forwardEnd = forward.begin() + count, backwardEnd = backward.begin() + count;
	BuildOp prefix;
	prefix.forward.reserve(count);
	prefix.backward.reserve(count);
	std::move(forward.begin(), forwardEnd, std::back_inserter(prefix.forward));
	std::move(backward.begin(), backwardEnd, std::back_inserter(prefix.backward));
	forward.erase(forward.begin(), forwardEnd);
	backward.erase(backward.begin(), backwardEnd);
	return prefix;
}

Construction::BuildOp Construction::BuildOp::takeSuffix(std::size_t count) {
	if (count == forward.size()) return std::move(*this);
	const auto first = forward.end() - count, reverseFirst = backward.end() - count;
	BuildOp suffix{{std::make_move_iterator(first), std::make_move_iterator(forward.end())},
	               {std::make_move_iterator(reverseFirst), std::make_move_iterator(backward.end())}};
	forward.erase(first, forward.end());
	backward.erase(reverseFirst, backward.end());
	return suffix;
}

void Construction::finishBuild(bool complete) {
	if (next != 0) {
		if (recording) {
			recording->forward.resize(next);
			recording->backward.resize(next);
			if (undoStack.size() == historyLimit)
				undoStack.erase(undoStack.begin());
			undoStack.push_back(std::move(*recording));
			redoStack.clear();
			if (complete && builder.chatMessages)
				notices.push_back("[AutoBuilder] Build commands sent (" + std::to_string(next) + "). Undo is available.");
		} else {
			auto& source = action == BuildAction::Redo ? redoStack : undoStack;
			auto& destination = action == BuildAction::Redo ? undoStack : redoStack;
			const bool all = next == source.back().forward.size();
			if (destination.size() == historyLimit) destination.erase(destination.begin());
			destination.push_back(action == BuildAction::Redo ? source.back().takePrefix(next) : source.back().takeSuffix(next));
			if (all) source.pop_back();
		}
	}
	const auto deferred = pendingReplay;
	resetBuffer();
	if (deferred && builder.enabled) replay(*deferred == BuildAction::Redo);
}

std::size_t Construction::batchEnd() const {
	if (!builder.enabled || !level || !player) return next;
	return std::min(queued.size(), next + static_cast<std::size_t>(std::clamp(builder.commandsPerTick, 1, 100)));
}

ConstructionBatch Construction::commandsForTick() const {
	return {{queued.begin() + next, queued.begin() + batchEnd()}, revision};
}

ConstructionBatch Construction::nativeBatch(const BuildContext& world, std::uint64_t now, bool placing,
	                                            const std::function<AreaReadiness(const ConstructionArea&)>& probe, std::string_view save) {
	constexpr std::uint64_t noProgressTimeout = 15000;
	constexpr std::uint64_t areaTimeout = 60000;
	if (!level || world.level != level || world.player != player || world.localServer != server || world.dimension != dimension) return {};
	const auto remove = [&](const std::string& name) {
		return ConstructionBatch{{"/tickingarea remove " + name}, revision, ConstructionBatch::Kind::RemoveArea, name};
	};
	const auto releaseArea = [&] {
		return probe && now < area->retainUntil ? ConstructionBatch{} : remove(area->name);
	};
	if (!save.empty()) {
		for (const auto& lease : pendingAreaRemovals)
			if (lease.dimension == dimension && lease.save == save && (!area || lease.name != area->name)) return remove(lease.name);
	}
	if (!placing || !building() || !builder.tickingArea || !probe) {
		if (area && area->active) return releaseArea();
		area.reset();
		return placing ? commandsForTick() : ConstructionBatch{};
	}
	auto bounds = placementArea(queued[next]);
	if (!bounds) return commandsForTick();
	const auto contains = [&](const ConstructionArea& sample) {
		return chunkOf(sample[0][0]) >= chunkOf(area->bounds[0][0]) && chunkOf(sample[1][0]) <= chunkOf(area->bounds[1][0]) &&
		       chunkOf(sample[0][2]) >= chunkOf(area->bounds[0][2]) && chunkOf(sample[1][2]) <= chunkOf(area->bounds[1][2]);
	};
	if (area && !contains(*bounds)) return releaseArea();
	std::size_t end = next + 1;
	for (; end < batchEnd(); ++end) {
		const auto nextArea = placementArea(queued[end]);
		if (!nextArea || (area && !contains(*nextArea))) break;
		auto combined = *bounds;
		include(combined, *nextArea);
		if (std::int64_t(chunks(combined[0], combined[1], 0)) * chunks(combined[0], combined[1], 2) > vanillaAreaChunks) break;
		bounds = combined;
	}
	if (!area && !nearby(*bounds, world.feet)) {
		static std::atomic<unsigned> sequence{0};
		static const auto session = std::chrono::system_clock::now().time_since_epoch().count();
		if (!save.empty() && pendingAreaRemovals.size() >= 32) {
			notices.emplace_back("[AutoBuilder] Reopen a previous build world to clear its ticking area before starting another distant build.");
			finishBuild(false);
			return {};
		}
		const auto name = "bh_build_" + std::to_string(session) + '_' + std::to_string(sequence.fetch_add(1, std::memory_order_relaxed));
		area = TickingArea{*bounds, name, now + noProgressTimeout, now + areaTimeout};
		if (!save.empty()) pendingAreaRemovals.push_back({std::string(save), dimension, name});
	}
	if (area && !area->active)
		return {{"/tickingarea add " + coordinates(area->bounds[0]) + ' ' + coordinates(area->bounds[1]) + ' ' + area->name},
		        revision, ConstructionBatch::Kind::AddArea, area->name};
	if (area && builder.probeFarEnd) {
		const auto status = probe(area->bounds);
		if (!status.complete()) {
			if (status.ready > area->mostReady) {
				area->mostReady = status.ready;
				area->deadline = std::min(now + noProgressTimeout, area->maxDeadline);
			}
			if (now < area->deadline) return {};
			notices.push_back(status.total ? "[AutoBuilder] Build area timed out: " + std::to_string(status.ready) + '/' +
			                                 std::to_string(status.total) + " server chunks ready." :
			                                 "[AutoBuilder] No terrain sample arrived from the integrated server.");
			finishBuild(false);
			return releaseArea();
		}
	}
	return {{queued.begin() + next, queued.begin() + end}, revision};
}

void Construction::commandsSent(const ConstructionBatch& batch, std::size_t sent, std::uint64_t now) {
	if (batch.commands.empty() || batch.revision != revision) return;
	const auto forgetArea = [&] {
		if (area && area->name == batch.areaName) area.reset();
		pendingAreaRemovals.erase(std::remove_if(pendingAreaRemovals.begin(), pendingAreaRemovals.end(), [&](const auto& lease) {
			return lease.name == batch.areaName;
		}), pendingAreaRemovals.end());
	};
	if (batch.kind == ConstructionBatch::Kind::AddArea) {
		if (sent && area) area->active = true;
		else {
			forgetArea();
			notices.emplace_back("[AutoBuilder] The game rejected the ticking area.");
			finishBuild(false);
		}
		return;
	}
	if (batch.kind == ConstructionBatch::Kind::RemoveArea) {
		if (sent) forgetArea();
		return;
	}
	// The native sender reports submission of a prefix, before server-side execution.
	if (sent && area && area->active && now) area->retainUntil = now + 500;
	next += std::min(sent, batch.commands.size());
	if (sent < batch.commands.size() || next == queued.size()) finishBuild(next == queued.size());
	else ++revision;
}

std::vector<std::string> Construction::drainTick() {
	const auto end = batchEnd();
	if (end == next) return {};
	std::vector<std::string> batch(std::make_move_iterator(queued.begin() + next), std::make_move_iterator(queued.begin() + end));
	next = end;
	if (next == queued.size()) finishBuild(true);
	else ++revision;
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
				if (builder.mode == BuilderMode::Sticky && anchor) {
					const auto corner = builder.stickyFaceOffset ? *start : aim.hit->block;
					result.push_back(box(*anchor, corner, 1.f, .6f, .2f, alpha));
				} else if (builder.mode == BuilderMode::Shapes) {
					const auto end = shapeEnd(builder, *start);
					if (validBlock(end)) result.push_back(box(*start, end, 1.f, .6f, .2f, alpha));
				}
				else if (builder.mode == BuilderMode::Line) {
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

}  // namespace Horion::Win32
