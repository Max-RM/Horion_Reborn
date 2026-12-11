#pragma once

#include "NativeGame.h"
#include "../Common/Construction.h"

namespace Horion::McChinaDev::NativeConstruction {

struct Features {
	bool builder = false, cords = false, axe = false, restorePose = false, selection = false;
	bool playerTick = false;
};

using Tick = void (*)(void*, const Win32::BuildContext&);
using Selection = std::vector<Win32::SelectionBox> (*)(void*, const Win32::BuildContext&, const Win32::BuildAim&);

Features install(const std::uint8_t* base, Native::GameStrings strings, Tick tick, Selection selection);
void stop() noexcept;
bool sameWorld(const Win32::BuildContext& left, const Win32::BuildContext& right);
Win32::BuildContext currentWorld(const void* client);
Win32::BuildAim sampleAim(const Win32::BuildContext& world, bool inspect);
void* hudModel(const void* scene, const void* client);
bool sendCommand(void* model, const void* client, const Win32::BuildContext& world, std::string_view command);
bool removeTickingArea(void* model, const void* client, const Win32::BuildContext& world, std::string_view command);
std::size_t sendCommands(void* model, const void* client, const Win32::BuildContext& world, const std::vector<std::string>& commands,
                         std::string_view addedArea = {});
void restorePose(const void* client, const Win32::BuildContext& world, const Win32::PlayerPose& pose);
bool copyExport(std::string_view text);

}  // namespace Horion::McChinaDev::NativeConstruction
