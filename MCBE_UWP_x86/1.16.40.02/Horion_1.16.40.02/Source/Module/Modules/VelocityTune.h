#pragma once

#include "Module.h"

class VelocityTune : public IModule {
public:
	float xModifier = 0.f;
	float yModifier = 0.f;
	VelocityTune();
	~VelocityTune();

	// Inherited via IModule
	virtual const char* getModuleName() override;
};
