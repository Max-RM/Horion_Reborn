#pragma once
#include "Module.h"
#include "../ModuleManager.h"

class CrystalAssist : public IModule {
private:
	int delay = 0;
	bool autoplace = true;

public:
	CrystalAssist();
	~CrystalAssist();

	// Inherited via IModule
	virtual const char* getModuleName() override;
	virtual void onTick(C_GameMode* gm) override;
	virtual void onEnable() override;
	virtual void onDisable() override;
	int range = 5;
};
