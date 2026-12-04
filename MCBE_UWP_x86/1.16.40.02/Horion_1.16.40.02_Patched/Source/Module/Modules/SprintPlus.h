#pragma once
#include "Module.h"

class SprintPlus : public IModule {
private:
	float origSpeed = 0;
	float speed = 1.6f;

public:
	SprintPlus();
	~SprintPlus();

	// Inherited via IModule
	virtual const char* getModuleName() override;
	virtual void onTick(C_GameMode* gm) override;
	virtual void onEnable() override;
	virtual void onDisable() override;
};
