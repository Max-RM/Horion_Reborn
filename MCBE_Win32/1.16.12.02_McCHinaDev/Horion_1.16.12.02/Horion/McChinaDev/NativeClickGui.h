#pragma once

#include "NativeGame.h"

namespace Horion::McChinaDev::NativeClickGui {

// The loader owns MinHook initialization and keeps every trampoline until its
// callbacks have retired. The overlay restores native mouse capture on update.
bool install(const std::uint8_t* base, Native::GameStrings strings);
bool prepareUnload(bool chatFeedback = false);
bool available();
std::string copyLastExport(void* client);
std::string itemCommand(void* client, std::string_view args);
std::string inventoryCommand(void* client, std::string_view args);
std::string friendCommand(void* client, std::string_view args);
std::string settingsCommand(void* client, std::string_view args, bool clear, bool save);
std::string pathCommand(void* client, std::string_view args);
std::string waypointCommand(void* client, std::string_view args);
std::string buildReachCommand(const void* client, bool update, std::optional<float> requested);

}  // namespace Horion::McChinaDev::NativeClickGui
