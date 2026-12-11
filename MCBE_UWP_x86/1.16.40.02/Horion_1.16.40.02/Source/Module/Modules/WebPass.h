#pragma once
#include "Module.h"
class WebPass : public IModule {
public:
	WebPass();
	~WebPass();

	// Inherited via IModule
	virtual const char* getModuleName() override;
	virtual void onTick(C_GameMode* gm) override;
};
