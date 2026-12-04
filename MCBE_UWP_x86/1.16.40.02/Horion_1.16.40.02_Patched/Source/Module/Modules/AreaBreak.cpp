#include "AreaBreak.h"

AreaBreak::AreaBreak() : IModule(VK_NUMPAD5, Category::WORLD, "Breaks blocks in an area") {
	this->registerIntSetting("radius", &this->areaRadius, this->areaRadius, 1, 10);
	this->registerBoolSetting("veinminer", &this->veinMiner, this->veinMiner);
	this->registerBoolSetting("auto destroy", &this->autodestroy, this->autodestroy);
}

AreaBreak::~AreaBreak() {
}

const char* AreaBreak::getModuleName() {
	return ("AreaBreak");
}

void AreaBreak::onTick(C_GameMode* gm) {
	if (!autodestroy) return;
	vec3_ti tempPos = *gm->player->getPos();
	for (int x = -areaRadius; x < areaRadius; x++) {
		for (int y = -areaRadius; y < areaRadius; y++) {
			for (int z = -areaRadius; z < areaRadius; z++) {
				tempPos.x = (int)gm->player->getPos()->x + x;
				tempPos.y = (int)gm->player->getPos()->y + y;
				tempPos.z = (int)gm->player->getPos()->z + z;
				if (tempPos.y > 0 && gm->player->region->getBlock(tempPos)->toLegacy()->material->isSolid) {
					gm->destroyBlock(&tempPos, 1);
				}
			}
		}
	}
}
