#pragma once

#include "NativeGame.h"
#include "../Common/Visual.h"

namespace Horion::McChinaDev::NativeVisual {

struct Features {
	bool projection = false, actors = false, armor = false, terrain = false, waypointStorage = false;
};

struct Scene {
	std::vector<Win32::ActorMark> actors;
	std::vector<Win32::BlockMark> blocks;
	std::string armor;
};

Features install(const std::uint8_t* base);
// Called from the local HUD render path under the overlay's draw lock.
const Scene& sample(const Win32::BuildContext& world, const Win32::Construction& tools, std::uint64_t now);
Win32::CameraFrame cameraFrame(const void* client, const Win32::BuildContext& world);
std::string_view worldSaveKey(const Win32::BuildContext& world);

}  // namespace Horion::McChinaDev::NativeVisual
