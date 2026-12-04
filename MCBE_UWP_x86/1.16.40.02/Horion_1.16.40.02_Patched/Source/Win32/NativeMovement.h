#pragma once

#include "GameProfile.h"
#include "Movement.h"

namespace BuildHelper::Win32::NativeMovement {

void install(const std::uint8_t* base, bool (*matches)(const std::uint8_t*, const Profile::Signature&));
std::uint32_t available();
bool inventoryScreen(const void* client);
void configure(const MovementSettings& settings);
std::string command(const BuildContext& world, std::string_view args, MovementSettings& settings);
struct TickResult { std::string_view notice; bool routeEnded = false; };
TickResult tick(const BuildContext& world, bool playing, bool inventory, const MovementInput& input, const MovementSettings& settings);
bool trackLocal(const BuildContext& world, bool playing);
void releaseLocal(const BuildContext& world, const MovementInput& input);
void stop() noexcept;

}  // namespace BuildHelper::Win32::NativeMovement
