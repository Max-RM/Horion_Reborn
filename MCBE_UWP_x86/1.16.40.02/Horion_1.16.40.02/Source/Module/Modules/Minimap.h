#pragma once
#include "Module.h"
#include "../../DrawUtils.h"
class Minimap : public IModule {
public:
	Minimap();
	~Minimap();

	// Inherited via IModule
	virtual const char* getModuleName() override;
	virtual void onPreRender(C_MinecraftUIRenderContext* renderCtx) override;
};
