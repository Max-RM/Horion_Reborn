#include "WaterWalk.h"

WaterWalk::WaterWalk() : IModule(0, Category::MOVEMENT, "Movement on liquid surfaces") {
}

WaterWalk::~WaterWalk() {
}

const char* WaterWalk::getModuleName() {
	return "WaterWalk";
}

void WaterWalk::onTick(C_GameMode* gm) {
	if (gm->player->isSneaking()) return;

	if (gm->player->hasEnteredWater()) {
		gm->player->velocity.y = 0.06f;
		gm->player->onGround = true;
		wasInWater = true;
	} else if (gm->player->isInWater() || gm->player->isInLava()) {
		gm->player->velocity.y = 0.1f;
		gm->player->onGround = true;
		wasInWater = true;
	} else {
		if (wasInWater) {
			wasInWater = false;
			gm->player->velocity.x *= 1.2f;
			gm->player->velocity.x *= 1.2f;
		}
	}
}
