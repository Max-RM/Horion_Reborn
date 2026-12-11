#pragma once
#include "Module.h"
class PaintingGuard : public IModule {
public:
	PaintingGuard();
	~PaintingGuard();

	// Inherited via IModule
	virtual const char* getModuleName() override;
};