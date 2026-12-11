#pragma once
#include "Module.h"

class TotemSwap : public IModule {
public:
	TotemSwap();
	~TotemSwap();

	virtual const char* getModuleName() override;
	virtual void onTick(C_GameMode* gm) override;
};
