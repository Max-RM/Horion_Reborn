#pragma once

#include "NativeGame.h"
#include "../Common/PlayerTools.h"

namespace Horion::McChinaDev::NativeInventory {

enum class Operation { ReadFull, ReadTag, Replace, Give, GiveBlock };
using HostTick = void (*)(const void* player) noexcept;

struct Features {
	bool items = false, mobs = false, hostTick = false;
	std::uint32_t player = 0;
};

struct Reply {
	std::string message, snbt;
	std::string_view prefix;
};

Features install(const std::uint8_t* base, Native::GameStrings strings, HostTick observeHost);
std::string submit(const Win32::BuildContext& world, Operation operation, std::optional<int> slot, std::string_view snbt);
std::optional<Reply> updateClient(void* client, const Win32::BuildContext& world, bool playing, const Win32::PlayerSettings& settings,
                                  const void* scene = nullptr);
std::string_view cleanerCommand(const Win32::BuildContext& world, std::string_view args, const Win32::PlayerSettings& settings);
std::string readPickedActor(const Win32::BuildContext& world);
void stop();

}  // namespace Horion::McChinaDev::NativeInventory
