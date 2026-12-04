#pragma once
#include "Module.h"

class AirFreeze : public IModule {
public:
	AirFreeze();
	~AirFreeze();

	virtual const char* getModuleName() override;
	virtual void onTick(C_GameMode* gm) override;
};
