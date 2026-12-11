#pragma once

#include "NativeGame.h"
#include "../Common/Movement.h"

namespace Horion::McChinaDev::NativeMovement {

std::uint32_t install(const std::uint8_t* base);
void configure(const Win32::MovementSettings& settings);
bool inventoryScreen(const void* scene);

struct TickResult {
	std::string_view notice;
	bool routeEnded = false;
};

TickResult tick(void* client, const Win32::BuildContext& world, bool playing, bool inventory,
	            const Win32::MovementInput& input, const Win32::MovementSettings& settings);
std::string command(void* client, const Win32::BuildContext& world, std::string_view args, Win32::MovementSettings& settings);

bool trackingClient(const void* client);
void updateClient(const void* client, bool playing, const Win32::MovementInput& input);
void stop() noexcept;
bool prepareUnload();

}  // namespace Horion::McChinaDev::NativeMovement
