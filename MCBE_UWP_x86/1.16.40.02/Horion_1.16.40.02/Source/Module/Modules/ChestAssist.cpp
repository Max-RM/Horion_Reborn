#include "ChestAssist.h"

ChestAssist::ChestAssist() : IModule(0, Category::PLAYER, "Assists with nearby containers") {
	registerIntSetting("Range", &this->range, this->range, 1, 10);
}

ChestAssist::~ChestAssist() {
}

const char* ChestAssist::getModuleName() {
	return ("ChestAssist");
}

void ChestAssist::onTick(C_GameMode* gm) {
	if (g_Data.getLocalPlayer()->getSupplies()->inventory->isFull())
		return;

	vec3_t* pos = gm->player->getPos();
	for (int x = (int)pos->x - range; x < pos->x + range; x++) {
		for (int z = (int)pos->z - range; z < pos->z + range; z++) {
			for (int y = (int)pos->y - range; y < pos->y + range; y++) {
				vec3_ti pos = vec3_ti(x, y, z);
				C_Block* block = gm->player->region->getBlock(pos);
				if (block != nullptr && g_Data.canUseMoveKeys()) {
					if (block->toLegacy()->blockId == 54) {
						if (!(std::find(chestlist.begin(), chestlist.end(), pos) != chestlist.end())) {
							gm->buildBlock(&pos, 0);
							chestlist.push_back(pos);
							return;
						}
					}
				}
			}
		}
	}
}

void ChestAssist::onDisable() {
	this->chestlist.clear();  // this code should be changed later, the chestlist has to be cleared when loading into a new world
}
