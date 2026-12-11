#pragma once
#include "Module.h"

class AreaBreak : public IModule {
private:
	int delay = 0;
	int areaRadius = 4;
	bool veinMiner = false;
	bool autodestroy = true;

public:
	AreaBreak();
	~AreaBreak();

	inline bool isAutoMode() { return autodestroy; };
	int getAreaRadius() { return areaRadius; };

	inline bool isVeinMiner() { return veinMiner; };
	// Inherited via IModule
	virtual const char* getModuleName() override;
	virtual void onTick(C_GameMode* gm) override;
};
