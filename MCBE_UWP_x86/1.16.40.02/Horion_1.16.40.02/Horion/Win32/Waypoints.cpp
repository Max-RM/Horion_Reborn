#include "Visual.h"

#include "WorldTools.h"

#include <Windows.h>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cwchar>
#include <limits>
#include <locale>
#include <sstream>
#include <utility>

namespace Horion::Win32 {
namespace {

constexpr std::string_view header = "Horion Waypoints 1";
constexpr std::size_t maxFileSize = 4096;

std::string_view word(std::string_view& rest) {
	rest.remove_prefix(std::min(rest.find_first_not_of(" \t"), rest.size()));
	const auto next = rest.substr(0, rest.find_first_of(" \t"));
	rest.remove_prefix(next.size());
	return next;
}

bool validName(std::string_view name) {
	return !name.empty() && name.size() <= 24 &&
	       std::all_of(name.begin(), name.end(), [](char c) { return c > 0x20 && c < 0x7f; });
}

bool coordinate(std::string_view text, float& value) {
	if (!text.empty() && text.front() == '+') text.remove_prefix(1);
	if (text.empty()) return false;
	const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
	return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size() && std::isfinite(value) &&
	       std::abs(double(value)) <= worldCoordinateLimit;
}

std::wstring fileForWorld(std::wstring folder, std::string_view key) {
	std::uint64_t hash = 14695981039346656037ull;
	for (const unsigned char c : key) {
		hash ^= c;
		hash *= 1099511628211ull;
	}
	wchar_t suffix[17]{};
	std::swprintf(suffix, std::size(suffix), L"%016llx", static_cast<unsigned long long>(hash));
	if (folder.back() != L'\\' && folder.back() != L'/') folder += L'\\';
	return folder + L"HorionWaypoints-" + suffix + L".txt";
}

bool readWaypoints(const std::wstring& path, std::string_view key, std::vector<Waypoint>& records) {
	const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
	                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
	std::array<char, maxFileSize + 1> buffer;
	DWORD bytes = 0;
	const bool read = ReadFile(file, buffer.data(), static_cast<DWORD>(buffer.size()), &bytes, nullptr) != FALSE;
	CloseHandle(file);
	if (!read || bytes > maxFileSize) return false;

	std::istringstream input(std::string(buffer.data(), bytes));
	input.imbue(std::locale::classic());
	std::string line;
	if (!std::getline(input, line) || line != header || !std::getline(input, line) || line != key) return false;
	std::vector<Waypoint> parsed;
	while (std::getline(input, line)) {
		std::istringstream row(line);
		row.imbue(std::locale::classic());
		Waypoint point{};
		std::string extra;
		if (parsed.size() == WaypointList::capacity || !(row >> point.name >> point.dimension >> point.position.x >> point.position.y >> point.position.z) ||
		    (row >> extra) || !validName(point.name) || point.dimension < 0 || point.dimension > 2 || !floorWorldCell(point.position) ||
		    std::any_of(parsed.begin(), parsed.end(), [&](const Waypoint& p) { return p.name == point.name; })) return false;
		parsed.push_back(std::move(point));
	}
	records = std::move(parsed);
	return true;
}

bool saveWaypoints(const std::wstring& path, std::string_view key, const std::vector<Waypoint>& records) {
	std::ostringstream out;
	out.imbue(std::locale::classic());
	out.precision(std::numeric_limits<float>::max_digits10);
	out << header << '\n' << key << '\n';
	for (const auto& point : records)
		out << point.name << ' ' << point.dimension << ' ' << point.position.x << ' ' << point.position.y << ' ' << point.position.z << '\n';
	const auto bytes = out.str();
	if (!out || bytes.size() > maxFileSize) return false;
	const auto temp = path + L".tmp-" + std::to_wstring(GetCurrentProcessId());
	const HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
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

WaypointList::WaypointList(std::wstring storageFolder) : folder(std::move(storageFolder)) {}

bool WaypointList::inWorld(const BuildContext& world) const {
	return world.level == level && world.localServer == server;
}

void WaypointList::worldChanged(const BuildContext& world, std::string_view storageKey) {
	if (inWorld(world)) return;
	level = world.level;
	server = world.localServer;
	records.clear();
	file.clear();
	key.clear();
	readable = true;
	if (!level || !server || folder.empty() || storageKey.empty() || storageKey.size() > 1024 ||
	    std::any_of(storageKey.begin(), storageKey.end(), [](unsigned char c) { return c < 0x20 || c == 0x7f; })) return;
	key = storageKey;
	file = fileForWorld(folder, key);
	readable = readWaypoints(file, key, records);
}

std::string WaypointList::commit(std::vector<Waypoint> updated, std::string message) {
	if (!file.empty() && !saveWaypoints(file, key, updated)) return "Could not save waypoints; no changes were applied.";
	records = std::move(updated);
	if (file.empty()) message += " Changes are for this session only.";
	return message;
}

std::string WaypointList::command(std::string_view args, const BuildContext& world) {
	if (!world.level || !world.localServer || !world.player) return "Waypoints are available in a locally hosted world.";
	worldChanged(world);
	if (!readable) {
		readable = readWaypoints(file, key, records);
		if (!readable) return "Could not read this world's waypoint file; it was left unchanged.";
	}
	const auto action = word(args), name = word(args);
	if (action == "list" && name.empty()) {
		if (records.empty()) return "No waypoints in this world.";
		std::string out = "Waypoints:";
		for (const auto& point : records) out += ' ' + point.name;
		return out;
	}
	if (action == "removeall" && name.empty()) return commit({}, "Cleared waypoints in this world.");
	if ((action != "add" && action != "remove") || !validName(name))
		return "Use .wp add <name> [x y z], .wp remove <name>, .wp list or .wp removeall.";
	const auto found = std::find_if(records.begin(), records.end(), [&](const Waypoint& point) { return point.name == name; });
	const auto x = word(args);
	if (action == "remove") {
		if (!x.empty()) return "Use .wp remove <name>.";
		if (found == records.end()) return "No waypoint with that name.";
		auto updated = records;
		updated.erase(updated.begin() + (found - records.begin()));
		return commit(std::move(updated), "Removed waypoint " + std::string(name) + '.');
	}
	if (found != records.end()) return "That waypoint already exists.";
	if (records.size() >= capacity) return "This world already has 16 waypoints.";
	auto position = world.feet;
	if (!x.empty()) {
		const auto y = word(args), z = word(args);
		if (!coordinate(x, position.x) || !coordinate(y, position.y) || !coordinate(z, position.z) || !word(args).empty())
			return "Supply all three coordinates, or omit them.";
	} else {
		position = {std::floor(position.x) + .5f, std::floor(position.y), std::floor(position.z) + .5f};
	}
	if (!floorWorldCell(position) || world.dimension < 0 || world.dimension > 2) return "Waypoint is outside the world bounds.";
	auto updated = records;
	updated.push_back({std::string(name), position, world.dimension});
	return commit(std::move(updated), "Added waypoint " + std::string(name) + ". Enable Visual > Waypoints or Compass to show it.");
}

}  // namespace Horion::Win32
