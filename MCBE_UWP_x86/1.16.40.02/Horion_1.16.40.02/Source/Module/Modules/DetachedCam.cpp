#include "DetachedCam.h"

DetachedCam::DetachedCam() : IModule('V', Category::MISC, "Detaches the camera from the player") {
}

DetachedCam::~DetachedCam() {
}

const char* DetachedCam::getModuleName() {
	return ("DetachedCam");
}

void DetachedCam::onTick(C_GameMode* gm) {
	gm->player->aabb.upper.y = gm->player->aabb.lower.y;
	gm->player->canFly = true;
	gm->player->fallDistance = 0.f;
}

void DetachedCam::onEnable() {
	if (g_Data.getLocalPlayer() != nullptr) {
		oldPos = *g_Data.getLocalPlayer()->getPos();
	}
}

void DetachedCam::onDisable() {
	if (g_Data.getLocalPlayer() != nullptr) {
		g_Data.getLocalPlayer()->setPos(oldPos);
		if (g_Data.getLocalPlayer()->gamemode != 1)
			g_Data.getLocalPlayer()->canFly = false;
	}
}
