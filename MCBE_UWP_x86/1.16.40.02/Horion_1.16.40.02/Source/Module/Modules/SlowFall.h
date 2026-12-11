#pragma once
#include "Module.h"
class SlowFall : public IModule {
private:
	float glideMod = -0.01f;
	float glideModEffective = 0;

public:
	SlowFall();
	~SlowFall();

	// Inherited via IModule
	virtual const char* getModuleName() override;
	virtual void onTick(C_GameMode* gm) override;
	virtual const char* getRawModuleName() override;
};
