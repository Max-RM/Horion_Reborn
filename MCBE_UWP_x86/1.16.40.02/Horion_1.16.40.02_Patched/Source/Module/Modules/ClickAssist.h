#pragma once
#include "Module.h"
#include "../ModuleManager.h"

class ClickAssist : public IModule {
private:
	int delay = 0;
	int Odelay = 0;
	bool sword = true;

public:
	ClickAssist();
	~ClickAssist();

	// Inherited via IModule
	virtual const char* getModuleName() override;
	virtual void onTick(C_GameMode* gm) override;
};
