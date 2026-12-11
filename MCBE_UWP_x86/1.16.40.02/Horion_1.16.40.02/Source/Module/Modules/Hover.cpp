#include "Hover.h"

Hover::Hover() : IModule(0, Category::MOVEMENT, "Hover movement control") {
}

Hover::~Hover() {
}

const char* Hover::getModuleName() {
	return ("Hover");
}

void Hover::onTick(C_GameMode* gm) {
	gm->player->canFly = true;

}

void Hover::onDisable() {
	if (g_Data.getLocalPlayer() != nullptr)
		if (g_Data.getLocalPlayer()->gamemode != 1)
			g_Data.getLocalPlayer()->canFly = false;
}
