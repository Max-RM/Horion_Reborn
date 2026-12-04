#pragma once
#include "Module.h"

class MoveGuard : public IModule {
public:
	MoveGuard();
	~MoveGuard();

	const char* getModuleName() override;
};
