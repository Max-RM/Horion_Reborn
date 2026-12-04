#pragma once
#include "Module.h"
class QuickEat : public IModule {
public:
	QuickEat();
	~QuickEat();

	// Inherited via IModule
	virtual const char* getModuleName() override;
	virtual void onTick(C_GameMode* gm) override;
	virtual void onDisable() override;
};
