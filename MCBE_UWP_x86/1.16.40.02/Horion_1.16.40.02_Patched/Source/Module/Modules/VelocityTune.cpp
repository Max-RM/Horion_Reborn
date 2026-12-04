#include "VelocityTune.h"

VelocityTune::VelocityTune() : IModule(0, Category::MOVEMENT, "Adjusts knockback response") {
	this->registerFloatSetting("Linear Modifier", &this->xModifier, this->xModifier, 0.f, 1.f);
	this->registerFloatSetting("Height Modifier", &this->yModifier, this->yModifier, 0.f, 1.f);
}

VelocityTune::~VelocityTune() {
}

const char* VelocityTune::getModuleName() {
	return ("VelocityTune");
}
