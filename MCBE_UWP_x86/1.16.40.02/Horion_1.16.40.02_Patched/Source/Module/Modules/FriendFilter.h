#pragma once

#include "../../DrawUtils.h"
#include "Module.h"

class FriendFilter : public IModule {
public:
	FriendFilter();
	~FriendFilter();

	// Inherited via IModule
	virtual const char* getModuleName() override;
};
