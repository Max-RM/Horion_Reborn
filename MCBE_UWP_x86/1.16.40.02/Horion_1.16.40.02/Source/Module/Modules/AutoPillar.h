#pragma once
#include "Module.h"

class AutoPillar : public IModule {
private:
	float motion = 0.5f;
	bool tryTower(vec3_t blockBelow);

public:
	AutoPillar();
	~AutoPillar();

	// Inherited via IModule
	virtual const char* getModuleName() override;
	virtual void onPostRender(C_MinecraftUIRenderContext* renderCtx) override;
};
