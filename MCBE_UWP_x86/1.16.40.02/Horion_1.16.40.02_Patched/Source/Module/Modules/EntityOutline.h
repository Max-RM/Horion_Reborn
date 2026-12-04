#pragma once

#include "Module.h"
#include "../ModuleManager.h"

class EntityOutline : public IModule {
public:
	bool isMobOutline = false;
	bool doRainbow = true;
	bool is2d = false;
	EntityOutline();
	~EntityOutline();

	// Inherited via IModule
	virtual const char* getModuleName() override;
	virtual void onPreRender(C_MinecraftUIRenderContext* renderCtx) override;
};
