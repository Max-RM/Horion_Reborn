#pragma once

#include <string>
#include "Keybinds.h"

namespace Horion::Win32 {

class Construction;

enum class DesktopHost { Win32Craft, McChinaDev };
std::wstring desktopSettingsFolder(DesktopHost host);

class SettingsStore {
public:
	void load(const std::wstring& folder, Construction& tools) noexcept;
	bool save(const Construction& tools, bool saveKeybinds = false) noexcept;

private:
	std::wstring path;
	std::string saved;
	Keybinds savedKeybinds;
	bool reportedSaveFailure = false;
};

}  // namespace Horion::Win32
