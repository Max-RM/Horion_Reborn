#pragma once

#include "Module.h"

class NamePlates : public IModule {
public:
	std::set<std::string> nameTags;
	bool displayArmor = true;
	NamePlates();
	~NamePlates();

	// Inherited via IModule
	virtual const char* getModuleName() override;
	virtual void onPreRender(C_MinecraftUIRenderContext* renderCtx) override;
};
