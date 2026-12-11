#include "StackLimit.h"

StackLimit::StackLimit() : IModule(0, Category::PLAYER, "Adjusts item stack limits") {
}

StackLimit::~StackLimit() {
}

const char* StackLimit::getModuleName() {
	return ("StackLimit");
}

void StackLimit::onTick(C_GameMode* gm) {
	C_PlayerInventoryProxy* supplies = g_Data.getLocalPlayer()->getSupplies();
	C_Inventory* a = supplies->inventory;
	for (int i = 0; i < 36; i++) {
		C_ItemStack* stack = a->getItemStack(i);
		if (stack->item != NULL) {
			C_Item* item = *stack->item;
			item->setStackedByData(true);
			item->setMaxStackSize(64);
		}
	}
}
