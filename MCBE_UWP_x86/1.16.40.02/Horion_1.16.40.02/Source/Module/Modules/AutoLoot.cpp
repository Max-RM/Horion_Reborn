#include "AutoLoot.h"
#include "../ModuleManager.h"

AutoLoot::AutoLoot() : IModule(0, Category::PLAYER, "Collects items from containers") {
	registerIntSetting("Close Delay", &this->setDelay, this->setDelay, 0, 20);
	registerBoolSetting("enhanced", &this->enhanced, this->enhanced);
}

AutoLoot::~AutoLoot() {
}

const char* AutoLoot::getModuleName() {
	return ("AutoLoot");
}

void AutoLoot::chestScreenController_tick(C_ChestScreenController* c) {
	if (c != nullptr && !g_Data.getLocalPlayer()->canOpenContainerScreen()) {
		std::vector<int> items = {};
		auto invcleanerMod = moduleMgr->getModule<InventoryCleaner>();
		for (int i = 0; i < 54; i++) {
			C_ItemStack* stack = c->_getItemStack(TextHolder("container_items"), i);
			if (stack != nullptr && stack->item != NULL)
				if (!this->enhanced || invcleanerMod->stackIsUseful(stack))
					items.push_back(i);
		}
		if (!items.empty()) {
			for (int i : items) {
				c->handleAutoPlace(0x7FFFFFFF, "container_items", i);
			}
		} else  {
			delay++;
			if (delay > setDelay) {
				c->leaveScreen();
				delay = 0;
			}
		}
	}
}
