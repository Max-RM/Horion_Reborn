#pragma once

#include "Construction.h"

#include <mutex>

namespace Horion::Win32 {

// A client build samples terrain from the matching integrated dimension.
class ConstructionTerrain {
public:
	AreaReadiness request(const void* level, std::uint64_t id, int dimension, const ConstructionArea& bounds) {
		const std::lock_guard lock(mutex);
		if (!level || !id || id == UINT64_MAX) return {};
		if (check.level != level || check.id != id || check.dimension != dimension || check.bounds != bounds)
			check = {level, id, dimension, bounds};
		return check.readiness;
	}

	template <typename Loaded>
	void observe(const void* level, std::uint64_t id, int dimension, Loaded&& loaded) {
		const std::lock_guard lock(mutex);
		if (check.level && check.level == level && check.id == id && check.dimension == dimension)
			check.readiness = loaded(check.bounds);
	}

	void clear() {
		const std::lock_guard lock(mutex);
		check = {};
	}

private:
	struct Check {
		const void* level = nullptr;
		std::uint64_t id = 0;
		int dimension = 0;
		ConstructionArea bounds{};
		AreaReadiness readiness{};
	};
	std::mutex mutex;
	Check check;
};

template <typename Query>
AreaReadiness sampleConstructionColumns(const ConstructionArea& area, const Query& query) {
	const auto chunk = [](int block) { return block >= 0 ? block / 16 : (block - 15) / 16; };
	AreaReadiness sample;
	for (int z = chunk(area[0][2]); z <= chunk(area[1][2]); ++z)
		for (int x = chunk(area[0][0]); x <= chunk(area[1][0]); ++x) {
			++sample.total;
			if (query(std::array<int, 2>{x, z})) ++sample.ready;
		}
	return sample;
}

}  // namespace Horion::Win32
