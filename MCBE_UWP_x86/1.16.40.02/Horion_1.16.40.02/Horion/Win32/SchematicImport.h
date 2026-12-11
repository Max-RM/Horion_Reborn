#pragma once

#include "Construction.h"

#include <future>

namespace Horion::Win32::SchematicImport {

struct File {
	std::wstring path;
	bool temporary = false;
	std::string error;
};
using Picker = std::future<File> (*)();
std::future<File> pickUwpFile();
std::future<File> pickDesktopFile();

// Call from a verified client update while holding its construction settings lock.
SchematicQueueResult tick(Construction& tools, const BuildContext& world, Picker picker);
void stop();
bool idle();

}  // namespace Horion::Win32::SchematicImport
