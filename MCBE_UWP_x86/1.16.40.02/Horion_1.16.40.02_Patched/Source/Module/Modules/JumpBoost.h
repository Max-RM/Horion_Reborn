#pragma once
#include "../ModuleManager.h"
#include "Module.h"
class JumpBoost : public IModule {
private:
	int hasJumped = 0;
	bool legacyMode = false;

public:
	JumpBoost();
	~JumpBoost();

	virtual const char* getModuleName() override;
	virtual void onTick(C_GameMode* gm) override;
};
