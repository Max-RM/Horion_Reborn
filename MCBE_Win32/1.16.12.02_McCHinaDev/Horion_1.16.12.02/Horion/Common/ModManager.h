#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace Horion::Win32 {

enum class GameMod : unsigned {
	Piston, PistonOptimization, Structure, Nether, Fill, TickingArea, MaxPlayers, InfiniteWater, Sponges, EndGateway, Villages, Count
};

inline constexpr unsigned gameModCount = static_cast<unsigned>(GameMod::Count);
constexpr std::uint32_t gameModBit(GameMod option) { return 1u << static_cast<unsigned>(option); }
inline constexpr std::array<std::string_view, gameModCount> gameModNames{
	"EPPL piston", "EPPL optimization", "Structure limits", "Nether height 256", "/fill limit", "/tickingarea limits",
	"Max players", "Brison infinite water", "Unlimited sponges", "End gateway", "Village size"
};

struct ModManagerSettings {
	bool enabled = false;
	std::array<bool, gameModCount> options{};
	std::uint32_t mask() const {
		std::uint32_t result = 0;
		if (enabled)
			for (unsigned i = 0; i < options.size(); ++i) if (options[i]) result |= 1u << i;
		return result;
	}
};

struct ModManagerFeatures {
	std::uint32_t available = 0, external = 0;
	explicit operator bool() const { return available || external; }
};

}  // namespace Horion::Win32
