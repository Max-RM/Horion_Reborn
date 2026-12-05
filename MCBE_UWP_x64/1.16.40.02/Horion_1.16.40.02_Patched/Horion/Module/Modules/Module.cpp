#include "Module.h"

#include "../../../Utils/Json.hpp"
#include "../../../Utils/Logger.h"
#include "../../../Utils/Utils.h"
#include <cstdarg>

using json = nlohmann::json;

IModule::IModule(int key, Category c, const char* tooltip) {
	this->keybind = key;
	this->category = c;
	this->tooltip = tooltip;
	this->registerIntSetting(std::string("keybind"), &this->keybind, this->keybind, 0, 0xFF);
	// Persisted with the module but hidden from the settings list: the ClickGui
	// draws one dedicated Keybind row at the bottom of every module instead.
	this->registerIntSetting(std::string("keybind mods"), &this->keybindMods, this->keybindMods, 0, KEYBIND_MOD_ALL);
	this->registerBoolSetting(std::string("enabled"), &this->enabled, false);
	this->ModulePos = vec2_t(0.f, 0.f);
}

SettingEntry* IModule::registerFloatSetting(std::string name, float* floatPtr, float defaultValue, float minValue, float maxValue) {
#ifdef DEBUG
	if (minValue > maxValue)
		__debugbreak();  // Minimum value is bigger than maximum value
#endif

	SettingEntry* setting = new SettingEntry();
	setting->valueType = ValueType::FLOAT_T;

	setting->value = reinterpret_cast<SettingValue*>(floatPtr);

	// Default Value
	SettingValue* defaultVal = new SettingValue();
	defaultVal->_float = defaultValue;
	setting->defaultValue = defaultVal;

	// Min Value
	SettingValue* minVal = new SettingValue();
	minVal->_float = minValue;
	setting->minValue = minVal;

	// Max Value
	SettingValue* maxVal = new SettingValue();
	maxVal->_float = maxValue;
	setting->maxValue = maxVal;

	strcpy_s(setting->name, sizeof(setting->name), name.c_str());  // Name

	settings.push_back(setting);  // Add to list
	return setting;
}

SettingEntry* IModule::registerIntSetting(std::string name, int* intPtr, int defaultValue, int minValue, int maxValue) {
#ifdef DEBUG
	if (minValue > maxValue)
		__debugbreak();  // Minimum value is bigger than maximum value
#endif

	SettingEntry* setting = new SettingEntry();
	setting->valueType = ValueType::INT_T;
	setting->value = reinterpret_cast<SettingValue*>(intPtr);  // Actual Value

	// Default Value
	SettingValue* defaultVal = new SettingValue();
	defaultVal->_int = defaultValue;
	setting->defaultValue = defaultVal;

	// Min Value
	SettingValue* minVal = new SettingValue();
	minVal->_int = minValue;
	setting->minValue = minVal;

	// Max Value
	SettingValue* maxVal = new SettingValue();
	maxVal->_int = maxValue;
	setting->maxValue = maxVal;

	// Name
	strcpy_s(setting->name, sizeof(setting->name), name.c_str());

	settings.push_back(setting);  // Add to list
	return setting;
}

SettingEntry* IModule::registerBoolSetting(std::string name, bool* boolPtr, bool defaultValue) {
	SettingEntry* setting = new SettingEntry();
	setting->valueType = ValueType::BOOL_T;

	setting->value = reinterpret_cast<SettingValue*>(boolPtr);  // Actual value

	SettingValue* defaultVal = new SettingValue();  // Default Value
	defaultVal->_bool = defaultValue;
	setting->defaultValue = defaultVal;

	strcpy_s(setting->name, sizeof(setting->name), name.c_str());  // Name

	settings.push_back(setting);  // Add to list
	return setting;
}

SettingEntry* IModule::registerButtonSetting(std::string name, bool* boolPtr) {
	SettingEntry* setting = new SettingEntry();
	setting->valueType = ValueType::BUTTON_T;
	setting->value = reinterpret_cast<SettingValue*>(boolPtr);

	SettingValue* defaultVal = new SettingValue();
	defaultVal->_bool = false;
	setting->defaultValue = defaultVal;

	strcpy_s(setting->name, sizeof(setting->name), name.c_str());
	settings.push_back(setting);
	return setting;
}

void IModule::registerSeparatorSetting(std::string name) {
	SettingEntry* setting = new SettingEntry();
	setting->valueType = ValueType::SEPARATOR_T;
	strcpy_s(setting->name, sizeof(setting->name), name.c_str());
	settings.push_back(setting);
}

SettingEntry* IModule::registerModeSetting(std::string name, int* intPtr, const char* const* labels, int count, int defaultValue) {
	if (labels == nullptr || count <= 0)
		return nullptr;
	if (count > 4)
		count = 4;

	SettingEntry* setting = new SettingEntry();
	setting->valueType = ValueType::MODE_T;
	setting->value = reinterpret_cast<SettingValue*>(intPtr);

	SettingValue* defaultVal = new SettingValue();
	defaultVal->_int = defaultValue;
	setting->defaultValue = defaultVal;

	SettingValue* minVal = new SettingValue();
	minVal->_int = 0;
	setting->minValue = minVal;

	SettingValue* maxVal = new SettingValue();
	maxVal->_int = count - 1;
	setting->maxValue = maxVal;

	setting->modeCount = count;
	for (int i = 0; i < count; i++)
		setting->modeLabels[i] = labels[i];

	strcpy_s(setting->name, sizeof(setting->name), name.c_str());
	settings.push_back(setting);
	return setting;
}

SettingEntry* IModule::registerTextSetting(std::string name, std::string* textPtr, const std::string& defaultValue) {
	SettingEntry* setting = new SettingEntry();
	setting->valueType = ValueType::TEXT_T;

	// Unlike the numeric settings, the value is not a pointer to the module field:
	// SettingValue::text is a std::string* stored inside a heap SettingValue.
	SettingValue* value = new SettingValue();
	value->text = textPtr;
	setting->value = value;

	SettingValue* defaultVal = new SettingValue();
	defaultVal->text = new std::string(defaultValue);
	setting->defaultValue = defaultVal;

	strcpy_s(setting->name, sizeof(setting->name), name.c_str());

	settings.push_back(setting);
	return setting;
}

IModule::~IModule() {
	for (auto it = this->settings.begin(); it != this->settings.end(); it++) {
		SettingEntry* setting = *it;
		// Numeric settings point at the module's own fields; only text settings own
		// their SettingValue and default string.
		if (setting->valueType == ValueType::TEXT_T) {
			if (setting->defaultValue != nullptr) {
				delete setting->defaultValue->text;
				delete setting->defaultValue;
			}
			delete setting->value;
		} else {
			delete setting->defaultValue;
		}
		delete setting->minValue;
		delete setting->maxValue;
		delete setting;
	}
	this->settings.clear();
}

const char* IModule::getModuleName() {
	return "Module";
}

const char* IModule::getRawModuleName() {
	return getModuleName();
}

int IModule::getKeybind() {
	return this->keybind;
}

int IModule::getKeybindMods() {
	return this->keybindMods;
}

void IModule::setKeybind(int key) {
	this->setKeybind(key, 0);
}

void IModule::setKeybind(int key, int modifiers) {
	this->keybind = key;
	this->keybindMods = modifiers & KEYBIND_MOD_ALL;
}

std::string IModule::getKeybindDisplayName() {
	return Utils::getKeybindDisplayName(this->keybind, this->keybindMods);
}

bool IModule::keybindModifiersMatch() {
	int modifiers = 0;
	if (GameData::isKeyDown(VK_CONTROL))
		modifiers |= KEYBIND_MOD_CTRL;
	if (GameData::isKeyDown(VK_SHIFT))
		modifiers |= KEYBIND_MOD_SHIFT;
	if (GameData::isKeyDown(VK_MENU))
		modifiers |= KEYBIND_MOD_ALT;

	// A legacy .bind to Ctrl/Shift/Alt alone is still a valid keybind. The main
	// key itself is held in that case, so include its modifier bit in the match.
	int required = this->keybindMods;
	if (this->keybind == VK_CONTROL)
		required |= KEYBIND_MOD_CTRL;
	else if (this->keybind == VK_SHIFT)
		required |= KEYBIND_MOD_SHIFT;
	else if (this->keybind == VK_MENU)
		required |= KEYBIND_MOD_ALT;

	return modifiers == required;
}

bool IModule::allowAutoStart() {
	return true;
}

void IModule::onTick(C_GameMode*) {
}

void IModule::onKeyUpdate(int key, bool isDown) {
	if (key == 0 || key != getKeybind())
		return;
	if (!keybindModifiersMatch())
		return;

	if (isFlashMode())
		setEnabled(isDown);
	else if (isDown)
		toggle();
}

void IModule::onEnable() {
}

void IModule::onDisable() {
}

void IModule::onPreRender(C_MinecraftUIRenderContext* renderCtx) {
}

void IModule::onPostRender(C_MinecraftUIRenderContext* renderCtx) {
}

void IModule::onSendPacket(C_Packet*) {
}

void IModule::onLoadConfig(void* confVoid) {
	json* conf = reinterpret_cast<json*>(confVoid);
	if (conf->contains(this->getRawModuleName())) {
		auto obj = conf->at(this->getRawModuleName());
		if (obj.is_null())
			return;
		for (auto it = this->settings.begin(); it != this->settings.end(); ++it) {
			SettingEntry* sett = *it;
			if (obj.contains(sett->name)) {
				auto value = obj.at(sett->name);
				if (value.is_null())
					continue;
				try {
					switch (sett->valueType) {
					case ValueType::FLOAT_T:
						sett->value->_float = value.get<float>();
						break;
					case ValueType::DOUBLE_T:
						sett->value->_double = value.get<double>();
						break;
					case ValueType::INT64_T:
						sett->value->int64 = value.get<__int64>();
						break;
					case ValueType::INT_T:
						sett->value->_int = value.get<int>();
						break;
					case ValueType::MODE_T:
						sett->value->_int = value.get<int>();
						break;
					case ValueType::BOOL_T:
						sett->value->_bool = value.get<bool>();
						break;
					case ValueType::TEXT_T:
						if (sett->value->text != nullptr)
							*sett->value->text = value.get<std::string>();
						break;
					// UI-only entries carry no persisted value.
					case ValueType::BUTTON_T:
					case ValueType::SEPARATOR_T:
						break;
					}
					sett->makeSureTheValueIsAGoodBoiAndTheUserHasntScrewedWithIt();
					continue;
				} catch (std::exception e) {
					logF("Config Load Error (%s): %s", this->getRawModuleName(), e.what());
				}
			}
		}
		if (this->enabled)
			this->onEnable();
	}
}

#pragma warning(push)
#pragma warning(disable : 26444)
void IModule::onSaveConfig(void* confVoid) {
	json* conf = reinterpret_cast<json*>(confVoid);
	std::string modName = getRawModuleName();
	if (conf->contains(modName.c_str()))
		conf->erase(modName.c_str());

	json obj = {};
	//auto obj = conf->at(modName);
	for (auto sett : this->settings) {
		switch (sett->valueType) {
		case ValueType::FLOAT_T:
			obj.emplace(sett->name, sett->value->_float);
			break;
		case ValueType::DOUBLE_T:
			obj.emplace(sett->name, sett->value->_double);
			break;
		case ValueType::INT64_T:
			obj.emplace(sett->name, sett->value->int64);
			break;
		case ValueType::INT_T:
			obj.emplace(sett->name, sett->value->_int);
			break;
		case ValueType::MODE_T:
			obj.emplace(sett->name, sett->value->_int);
			break;
		case ValueType::BOOL_T:
			obj.emplace(sett->name, sett->value->_bool);
			break;
		case ValueType::TEXT_T:
			obj.emplace(sett->name, *sett->value->text);
			break;
		// Buttons are one-shot actions and separators have no state.
		case ValueType::BUTTON_T:
		case ValueType::SEPARATOR_T:
			break;
		}
	}

	conf->emplace(modName.c_str(), obj);
}

#pragma warning(pop)

bool IModule::isFlashMode() {
	return false;
}

void IModule::setEnabled(bool enabled) {
	if (this->enabled != enabled) {
		this->enabled = enabled;
#ifndef _DEBUG
		if (!isFlashMode())  // Only print jetpack stuff in debug mode
#endif
			logF("%s %s", enabled ? "Enabled" : "Disabled", this->getModuleName());

		if (enabled)
			this->onEnable();
		else
			this->onDisable();
	}
}

void IModule::toggle() {
	setEnabled(!this->enabled);
}

bool IModule::isEnabled() {
	return this->enabled;
}

const char* IModule::getTooltip() {
	return this->tooltip;
}
void IModule::onAttack(C_Entity*) {
}
bool IModule::callWhenDisabled() {
	return false;
}
void IModule::onMove(C_MoveInputHandler*) {
}
void IModule::onLevelRender() {
}
void IModule::clientMessageF(const char* fmt, ...) {
	va_list arg;
	va_start(arg, fmt);

	char message[300];
	vsprintf_s(message, 300, fmt, arg);

	GameData::log("[%s]: %s", this->getModuleName(), message);

	va_end(arg);
}

void SettingEntry::makeSureTheValueIsAGoodBoiAndTheUserHasntScrewedWithIt() {
	switch (valueType) {
		case ValueType::TEXT_T:
		case ValueType::BOOL_T:
		case ValueType::BUTTON_T:
		case ValueType::SEPARATOR_T:
			break;
		case ValueType::INT64_T:
			value->int64 = std::max(minValue->int64, std::min(maxValue->int64, value->int64));
			break;
		case ValueType::DOUBLE_T:
			value->_double = std::max(minValue->_double, std::min(maxValue->_double, value->_double));
			break;
		case ValueType::FLOAT_T:
			value->_float = std::max(minValue->_float, std::min(maxValue->_float, value->_float));
			break;
		case ValueType::INT_T:
		case ValueType::MODE_T:
			value->_int = std::max(minValue->_int, std::min(maxValue->_int, value->_int));
			break;
		default:
			logF("unrecognized value %i", valueType);
	}
}
