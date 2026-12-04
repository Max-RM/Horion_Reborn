#pragma once
#include "Module.h"
class PathLine : public IModule {
public:
	PathLine();
	~PathLine();

	// Inherited via IModule
	virtual const char* getModuleName() override;
	void onLevelRender() override;
};
