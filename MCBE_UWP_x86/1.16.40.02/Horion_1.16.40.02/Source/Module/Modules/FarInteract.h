#pragma once

#include "Module.h"
#include "../ModuleManager.h"

class FarInteract : public IModule {
private:
	int delay = 15;
	int Odelay = 0;
	bool isMulti = false;

public:
	float range = 15;
	FarInteract();
	~FarInteract();
	// Inherited via IModule
	virtual const char* getModuleName() override;
	virtual void onTick(C_GameMode* gm) override;
};
