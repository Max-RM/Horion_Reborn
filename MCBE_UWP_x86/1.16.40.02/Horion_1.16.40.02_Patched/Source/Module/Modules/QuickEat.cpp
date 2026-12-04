#include "QuickEat.h"

QuickEat::QuickEat() : IModule(0, Category::PLAYER, "Speeds up eating") {
}

QuickEat::~QuickEat() {
}

const char* QuickEat::getModuleName() {
	return ("QuickEat");
}

void QuickEat::onTick(C_GameMode* gm) {
	C_PlayerInventoryProxy* supplies = g_Data.getLocalPlayer()->getSupplies();
	C_Inventory* inv = supplies->inventory;
	for (int i = 0; i < 36; i++) {
		C_ItemStack* stack = inv->getItemStack(i);
		if (stack->item != NULL && (*stack->item)->itemId != 261 && (*stack->item)->duration == 32) {
			(*stack->item)->setMaxUseDuration(5);
		}
	}
}

void QuickEat::onDisable() {
	if (g_Data.getLocalPlayer() == nullptr)
		return;
	C_PlayerInventoryProxy* supplies = g_Data.getLocalPlayer()->getSupplies();
	C_Inventory* inv = supplies->inventory;
	for (int i = 0; i < 36; i++) {
		C_ItemStack* stack = inv->getItemStack(i);
		if (stack->item != NULL && (*stack->item)->itemId != 261 && (*stack->item)->duration == 5) {
			(*stack->item)->setMaxUseDuration(32);
		}
	}
}
