#pragma once
#include "Module.h"
class AutoBridge : public IModule {
private:
	bool spoof = false;
	bool tryPlaceBlock(vec3_t blockBelow);
	bool findBlock();

public:
	AutoBridge();
	~AutoBridge();

	// Inherited via IModule
	virtual const char* getModuleName() override;
	virtual void onTick(C_GameMode* gm) override;
	virtual void onDisable() override;
};
