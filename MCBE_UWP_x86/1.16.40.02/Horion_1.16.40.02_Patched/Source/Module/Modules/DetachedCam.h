#pragma once
#include "Module.h"
class DetachedCam : public IModule {
private:
	vec3_t oldPos;

public:
	DetachedCam();
	~DetachedCam();

	// Inherited via IModule
	virtual const char* getModuleName() override;
	virtual void onTick(C_GameMode* gm) override;
	virtual void onEnable() override;
	virtual void onDisable() override;
};
