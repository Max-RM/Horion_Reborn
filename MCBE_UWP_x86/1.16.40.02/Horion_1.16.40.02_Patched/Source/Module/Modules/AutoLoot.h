#pragma once
#include "Module.h"
class AutoLoot : public IModule {
private:
	int delay = 0;
	int setDelay = 7;
	bool enhanced = true;

public:
	AutoLoot();
	~AutoLoot();

	// Inherited via IModule
	virtual void chestScreenController_tick(C_ChestScreenController* c);
	virtual const char* getModuleName() override;
};
