#pragma once
#include "..\ModuleManager.h"
#include "Module.h"

class HopAssist : public IModule {
private:
	float speed = 0.325f;

public:
	HopAssist();
	~HopAssist();

	// Inherited via IModule
	virtual const char* getModuleName() override;
	virtual void onMove(C_MoveInputHandler* input) override;
};
