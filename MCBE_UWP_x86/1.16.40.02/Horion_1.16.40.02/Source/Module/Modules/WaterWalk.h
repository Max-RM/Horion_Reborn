#pragma once
#include "Module.h"
class WaterWalk :
	public IModule
{
private:
	bool wasInWater = false;
public:
	WaterWalk();
	~WaterWalk();
	// Inherited via IModule
	virtual const char* getModuleName() override;
	virtual void onTick(C_GameMode* gm) override;
};

