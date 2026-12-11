#pragma once
#include "Module.h"

class StackLimit : public IModule {
public:
	StackLimit();
	~StackLimit();

	virtual const char* getModuleName() override;
	virtual void onTick(C_GameMode* gm) override;
};
