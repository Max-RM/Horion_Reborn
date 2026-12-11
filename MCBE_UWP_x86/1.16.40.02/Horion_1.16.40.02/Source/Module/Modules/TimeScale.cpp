#include "TimeScale.h"

TimeScale::TimeScale() : IModule(0, Category::MISC, "Adjusts client tick rate") {
	this->registerIntSetting("ticks per second", &this->timer, this->timer, 0, 500);
}

TimeScale::~TimeScale() {
}

const char* TimeScale::getModuleName() {
	return ("TimeScale");
}

void TimeScale::onTick(C_GameMode* gm) {
	*g_Data.getClientInstance()->minecraft->timer = static_cast<float>(this->timer);
}

void TimeScale::onDisable() {
	*g_Data.getClientInstance()->minecraft->timer = 20.f;
}
