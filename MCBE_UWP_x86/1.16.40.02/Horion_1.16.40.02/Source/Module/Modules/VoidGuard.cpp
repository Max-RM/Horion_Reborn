#include "VoidGuard.h"

VoidGuard::VoidGuard() : IModule(0, Category::MOVEMENT, "Prevents falling into the void") {
	registerIntSetting("distance", &this->distance, this->distance, 1, 20);
}

VoidGuard::~VoidGuard() {
}

const char* VoidGuard::getModuleName() {
	return ("VoidGuard");
}

void VoidGuard::onTick(C_GameMode* gm) {
	C_LocalPlayer* player = g_Data.getLocalPlayer();
	vec3_t blockBelow = player->eyePos0;
	blockBelow.y -= player->height;
	blockBelow.y -= 0.5f;

	if ((*(player->region->getBlock(blockBelow)->blockLegacy))->blockId != 0 && (*(player->region->getBlock(blockBelow)->blockLegacy))->material->isSolid) {
		savepos = blockBelow;
		savepos.y += player->height;
		savepos.y += 0.5f;
	}

	if (player->fallDistance >= distance) {
		player->setPos(savepos);
	}
}
