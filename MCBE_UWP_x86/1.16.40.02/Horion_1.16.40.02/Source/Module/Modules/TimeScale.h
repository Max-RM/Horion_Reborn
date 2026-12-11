#pragma once
#include "Module.h"
class TimeScale : public IModule {
private:
	int timer = 50;

public:
	TimeScale();
	~TimeScale();

	// Inherited via IModule
	virtual const char* getModuleName() override;
	virtual void onDisable() override;
	virtual void onTick(C_GameMode* gm) override;
};
