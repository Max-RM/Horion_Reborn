#pragma once

#include <functional>

#include "../../../Memory/GameData.h"
#include "../../FriendList/FriendList.h"
//#include "../../DrawUtils.h"
#include "../../../Utils/keys.h"

enum class Category {
	COMBAT = 0,
	VISUAL = 1,
	MOVEMENT = 2,
	PLAYER = 3,
	WORLD = 4,
	MISC = 5,
	CUSTOM = 6
};

enum class ValueType {
	FLOAT_T,
	DOUBLE_T,
	INT64_T,
	INT_T,
	BOOL_T,
	TEXT_T,
	BUTTON_T,     // one-shot bool drawn as a button (Import, Undo, ...)
	SEPARATOR_T,  // non-interactive section divider
	MODE_T        // segmented switch backed by an int
};

struct SettingValue {
	union {
		float _float;
		double _double;
		__int64 int64;
		int _int;
		bool _bool;
		std::string* text;
	};
};

struct SettingEntry {
	char name[0x20] = "";
	ValueType valueType;
	SettingValue* value = nullptr;
	SettingValue* defaultValue = nullptr;
	SettingValue* minValue = nullptr;
	SettingValue* maxValue = nullptr;

	// ClickGui Data
	bool isDragging = false;  // This is incredibly hacky and i wanted to avoid this as much as possible but i want to get this clickgui done
	float buttonPress = 0.f;  // 1.0 right after a BUTTON_T click, fades back to 0
	const char* modeLabels[4] = {nullptr, nullptr, nullptr, nullptr};
	int modeCount = 0;

	// Optional per-entry visibility. Empty means "always visible". Used to show
	// only the settings that belong to the currently selected mode.
	std::function<bool()> visibleWhen;
	// Called right after a BOOL_T value is toggled from the ClickGui. Used by
	// AutoCords to keep its mode checkboxes mutually exclusive even while the
	// module itself is disabled.
	std::function<void()> onChange;
	// For TEXT_T: draw "name:" to the left of the input on the same row
	// (compact X/Y/Z coordinate fields) instead of above it.
	bool inlineLabel = false;

	void makeSureTheValueIsAGoodBoiAndTheUserHasntScrewedWithIt();
};

// Bit mask stored next to the key code so a module can use Ctrl/Shift/Alt
// combinations. Keep the values stable: they are written to the config.
enum KeybindModifier : int {
	KEYBIND_MOD_CTRL = 1,
	KEYBIND_MOD_SHIFT = 2,
	KEYBIND_MOD_ALT = 4,
	KEYBIND_MOD_ALL = KEYBIND_MOD_CTRL | KEYBIND_MOD_SHIFT | KEYBIND_MOD_ALT
};

class IModule {
private:
	bool enabled = false;
	int keybind = 0x0;
	int keybindMods = 0;
	bool extended = false;
	vec2_t ModulePos;
private:
	Category category;
	const char* tooltip;

	std::vector<SettingEntry*> settings;

protected:
	IModule(int key, Category c, const char* tooltip);

	SettingEntry* registerFloatSetting(std::string name, float* floatPtr, float defaultValue, float minValue, float maxValue);
	SettingEntry* registerIntSetting(std::string name, int* intpTr, int defaultValue, int minValue, int maxValue);
	SettingEntry* registerBoolSetting(std::string name, bool* boolPtr, bool defaultValue);
	// One-shot action. Clicking the button sets the bool to true; the module's
	// tick handler consumes and resets it.
	SettingEntry* registerButtonSetting(std::string name, bool* boolPtr);
	// Non-interactive blue divider with a section title.
	void registerSeparatorSetting(std::string name);
	// Segmented mode switch. `labels` must outlive the module (string literals).
	SettingEntry* registerModeSetting(std::string name, int* intPtr, const char* const* labels, int count, int defaultValue = 0);
	// Text settings keep the pointer to the module's std::string, so config load/save
	// writes straight into it instead of replacing the pointer. The returned entry
	// can be further tuned (visibleWhen / inlineLabel); it may be null when the
	// registration is invalid.
	SettingEntry* registerTextSetting(std::string name, std::string* textPtr, const std::string& defaultValue = "");

	void clientMessageF(const char* fmt, ...);

public:
	virtual ~IModule();

	const Category getCategory() { return category; };

	inline vec2_t* getPos() { return &ModulePos; };

	inline std::vector<SettingEntry*>* getSettings() { return &settings; };

	virtual const char* getModuleName() = 0;
	virtual const char* getRawModuleName();
	virtual int getKeybind();
	virtual int getKeybindMods();
	virtual void setKeybind(int key);
	virtual void setKeybind(int key, int modifiers);
	virtual std::string getKeybindDisplayName();
	bool keybindModifiersMatch();
	virtual bool allowAutoStart();

	virtual void onTick(C_GameMode*);
	virtual void onKeyUpdate(int key, bool isDown);
	virtual void onEnable();
	virtual void onDisable();
	virtual void onAttack(C_Entity*);
	virtual void onPreRender(C_MinecraftUIRenderContext* renderCtx);
	virtual void onPostRender(C_MinecraftUIRenderContext* renderCtx);
	virtual void onLevelRender();
	virtual void onMove(C_MoveInputHandler*);
	virtual void onLoadConfig(void* conf);
	virtual void onSaveConfig(void* conf);
	virtual bool isFlashMode();
	virtual void setEnabled(bool enabled);
	virtual void toggle();
	virtual bool isEnabled();
	virtual void onSendPacket(C_Packet*);
	virtual bool callWhenDisabled();
	const char* getTooltip();
};
