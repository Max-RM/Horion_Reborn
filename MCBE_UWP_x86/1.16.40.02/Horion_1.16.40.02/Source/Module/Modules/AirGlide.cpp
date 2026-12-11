#include "AirGlide.h"

AirGlide::AirGlide() : IModule(0, Category::MOVEMENT, "Air movement control") {
}

AirGlide::~AirGlide() {
}

const char* AirGlide::getModuleName() {
	return ("AirGlide");
}

void AirGlide::onEnable() {
	if (g_Data.getLocalPlayer() == nullptr)
		return;
	g_Data.getLocalPlayer()->didEnterWaterBool = true;
	g_Data.getLocalPlayer()->startSwimming();
}

void AirGlide::onTick(C_GameMode* gm) {
	g_Data.getLocalPlayer()->didEnterWaterBool = true;
	g_Data.getLocalPlayer()->doWaterSplashEffect();
	g_Data.getLocalPlayer()->startSwimming();
}

void AirGlide::onDisable() {
	if (g_Data.getLocalPlayer() == nullptr)
		return;
	g_Data.getLocalPlayer()->didEnterWaterBool = false;
	g_Data.getLocalPlayer()->stopSwimming();
}