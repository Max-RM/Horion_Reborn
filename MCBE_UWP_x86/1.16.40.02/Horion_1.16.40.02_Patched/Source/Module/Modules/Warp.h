#pragma once
#include "Module.h"
class Warp : public IModule {
private:
	bool hasClicked = false;
	bool onlyHand = false;
	bool bypass = false;
	bool shouldTP = false;
	vec3_t tpPos;

public:
	Warp();
	~Warp();

	// Inherited via IModule
	virtual void onTick(C_GameMode* gm) override;
	virtual const char* getModuleName() override;
};
