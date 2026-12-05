#include "BindCommand.h"

#include "../../Module/ModuleManager.h"
#include "../../../Utils/Utils.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace {
	std::string lowerCopy(const std::string& value) {
		std::string result = value;
		std::transform(result.begin(), result.end(), result.begin(),
		               [](unsigned char c) { return (char)std::tolower(c); });
		return result;
	}

	bool parseModifier(const std::string& token, int& modifiers) {
		const std::string lower = lowerCopy(token);
		if (lower == "ctrl" || lower == "control") {
			modifiers |= KEYBIND_MOD_CTRL;
			return true;
		}
		if (lower == "shift") {
			modifiers |= KEYBIND_MOD_SHIFT;
			return true;
		}
		if (lower == "alt" || lower == "menu") {
			modifiers |= KEYBIND_MOD_ALT;
			return true;
		}
		return false;
	}

	int keyNameToCode(const std::string& key) {
		if (key.size() == 1) {
			unsigned char code = (unsigned char)key[0];
			if (code >= 'a' && code <= 'z')
				code -= 0x20;
			if ((code >= '0' && code <= '9') || (code >= 'A' && code <= 'Z'))
				return code;
			return -1;
		}

		const std::string lower = lowerCopy(key);
		static const struct {
			const char* name;
			int code;
		} aliases[] = {
		    {"space", VK_SPACE},     {"enter", VK_RETURN},   {"return", VK_RETURN},
		    {"esc", VK_ESCAPE},      {"escape", VK_ESCAPE},  {"tab", VK_TAB},
		    {"backspace", VK_BACK},  {"insert", VK_INSERT},  {"delete", VK_DELETE},
		    {"home", VK_HOME},       {"end", VK_END},        {"pageup", VK_PRIOR},
		    {"pagedown", VK_NEXT},   {"left", VK_LEFT},      {"right", VK_RIGHT},
		    {"up", VK_UP},           {"down", VK_DOWN},      {"ctrl", VK_CONTROL},
		    {"control", VK_CONTROL}, {"shift", VK_SHIFT},    {"alt", VK_MENU},
		    {"menu", VK_MENU},
		};
		for (const auto& alias : aliases) {
			if (lower == alias.name)
				return alias.code;
		}

		const int keyCount = (int)(sizeof(KeyNames) / sizeof(KeyNames[0]));
		for (int i = 1; i < keyCount; i++) {
			if (KeyNames[i] == nullptr)
				continue;
			const std::string name = KeyNames[i];
			if (name == "Unknown")
				continue;
			if (lowerCopy(name) == lower)
				return i;
		}
		return -1;
	}

	bool parseKeybind(const std::string& text, int& key, int& modifiers) {
		key = 0;
		modifiers = 0;

		std::vector<std::string> parts;
		size_t start = 0;
		while (true) {
			const size_t plus = text.find('+', start);
			const std::string part = text.substr(start, plus == std::string::npos ? std::string::npos : plus - start);
			if (part.empty())
				return false;
			parts.push_back(part);
			if (plus == std::string::npos)
				break;
			start = plus + 1;
		}
		if (parts.empty())
			return false;

		for (size_t i = 0; i + 1 < parts.size(); i++) {
			if (!parseModifier(parts[i], modifiers))
				return false;
		}

		key = keyNameToCode(parts.back());
		return key > 0;
	}
}

BindCommand::BindCommand() : IMCCommand("bind", "Binds modules to specific keys", "<module> <key|mod+key|none>") {
	registerAlias("b");
}

BindCommand::~BindCommand() {
}

bool BindCommand::execute(std::vector<std::string>* args) {
	assertTrue(args->size() >= 2);
	std::string moduleName = args->at(1);
	assertTrue(moduleName.size() > 0);

	auto modOpt = moduleMgr->getModuleByName(moduleName);
	if (!modOpt.has_value()) {
		clientMessageF("%sCould not find module with name: %s", RED, moduleName.c_str());
		return true;
	}
	auto mod = modOpt.value();

	if (args->size() >= 3) {
		std::string key = args->at(2);
		assertTrue(key.size() > 0);

		if (lowerCopy(key) == "none") {
			mod->setKeybind(0x0);
			clientMessageF("%sSuccessfully unbound %s!", GREEN, mod->getModuleName());
			return true;
		}

		int keyCode = 0;
		int modifiers = 0;
		if (!parseKeybind(key, keyCode, modifiers)) {
			clientMessageF("%sInvalid key! Use a key name, a single character, or ctrl+shift+key.", RED);
			return true;
		}

		mod->setKeybind(keyCode, modifiers);
		clientMessageF("%sThe keybind of %s is now '%s'", GREEN, mod->getModuleName(),
		               mod->getKeybindDisplayName().c_str());
		return true;
	}

	clientMessageF("%s%s is currently bound to %s", RED, mod->getModuleName(),
	               mod->getKeybindDisplayName().c_str());
	return true;
}
