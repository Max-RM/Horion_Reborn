#include "ClickGuiMod.h"
#include "../../Menu/ClickGui.h"
#include "AutoBuilder.h"

ClickGuiMod::ClickGuiMod() : IModule(VK_INSERT, Category::VISUAL, "The clickgui - toggle everything by just clicking on it!") {
	registerBoolSetting("Show Tooltips", &this->showTooltips, this->showTooltips);
}

ClickGuiMod::~ClickGuiMod() {
}

const char* ClickGuiMod::getModuleName() {
	return ("ClickGui");
}

void ClickGuiMod::onEnable() {
	savedHotbarSlot = -1;
	lockHotbarSlot();
	g_Data.getClientInstance()->releaseMouse();
}

bool ClickGuiMod::allowAutoStart() {
	return false;
}

// Keep the selected hotbar slot fixed while the GUI is open. The game can still
// react to a digit key before the ClickGui consumes it, so instead of relying on
// swallowing the key we restore the slot. onTick covers game logic and
// onPreRender guarantees the hotbar is drawn with the saved slot.
void ClickGuiMod::lockHotbarSlot() {
	auto lp = g_Data.getLocalPlayer();
	if (lp == nullptr)
		return;
	auto supplies = lp->getSupplies();
	if (supplies == nullptr)
		return;

	const int slot = supplies->selectedHotbarSlot;
	if (slot < 0 || slot > 8)
		return;

	if (savedHotbarSlot < 0 || savedHotbarSlot > 8) {
		savedHotbarSlot = slot;
		return;
	}

	if (slot != savedHotbarSlot)
		supplies->selectedHotbarSlot = savedHotbarSlot;
}

void ClickGuiMod::onTick(C_GameMode* gm) {
	(void)gm;
	lockHotbarSlot();
}

void ClickGuiMod::onPreRender(C_MinecraftUIRenderContext* renderCtx) {
	(void)renderCtx;
	lockHotbarSlot();
}

void ClickGuiMod::onDisable() {
	// Hiding the menu also cancels the modal schematic browser.
	abCloseSchematicBrowser();
	ClickGui::onClose();
	savedHotbarSlot = -1;
	g_Data.getClientInstance()->grabMouse();
}

void ClickGuiMod::onPostRender(C_MinecraftUIRenderContext* renderCtx) {
	if (GameData::canUseMoveKeys())
		g_Data.getClientInstance()->releaseMouse();
}
void ClickGuiMod::onLoadConfig(void* conf) {
	IModule::onLoadConfig(conf);
	ClickGui::onLoadConfig(conf);
}
void ClickGuiMod::onSaveConfig(void* conf) {
	IModule::onSaveConfig(conf);
	ClickGui::onSaveConfig(conf);
}
