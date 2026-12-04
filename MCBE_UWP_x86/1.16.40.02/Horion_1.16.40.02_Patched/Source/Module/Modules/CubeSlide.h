#pragma once
#include "Module.h"
class CubeSlide : public IModule {
private:
	float speed = 1.5f;
	int gameTick = 0;

public:
	CubeSlide();
	~CubeSlide();

	// Inherited via IModule
	virtual const char* getModuleName() override;
	virtual bool isFlashMode() override;
	virtual void onEnable() override;
	virtual void onTick(C_GameMode* gm) override;
	virtual void onDisable() override;
};
