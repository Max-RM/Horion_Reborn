#pragma once

#include "GameProfile.h"
#include "PlayerTools.h"
#include "Visual.h"

namespace Horion::Win32::NativeVisual {

struct Features { bool actors, armor, terrain, day, camera; };
struct Snapshot {
	std::vector<ActorMark> actors;
	std::vector<BlockMark> blocks;
	std::string armor;
	CameraFrame camera;
};

using PlayingWorld = BuildContext (*)(const void*) noexcept;
void install(const std::uint8_t* base, bool (*matches)(const std::uint8_t*, const Profile::Signature&), PlayingWorld context);
Features available();
void configure(const VisualSettings& settings, bool extraProjection = false);
void trackLevel(const void* level);
void observeFov(const void* client, const BuildContext& world, float fov);
void tick(const BuildContext& world, const VisualSettings& settings, const HudSettings& hud, const PlayerSettings& player);
Snapshot snapshot(const BuildContext& world);
void stop() noexcept;

}  // namespace Horion::Win32::NativeVisual
