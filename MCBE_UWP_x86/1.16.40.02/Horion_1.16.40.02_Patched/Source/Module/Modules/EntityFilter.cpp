#include "EntityFilter.h"

EntityFilter::EntityFilter() : IModule(0, Category::PLAYER, "Filters out non-player entities") {
	registerBoolSetting("Entity Check", &this->hitboxCheck, this->hitboxCheck);
	//registerBoolSetting("Name Check", &this->nameCheck, this->nameCheck);
	registerBoolSetting("Invisible Check", &this->invisibleCheck, this->invisibleCheck);
	registerBoolSetting("EntityID Check", &this->entityIdCheck, this->entityIdCheck);
	registerBoolSetting("Other Check", &this->otherCheck, this->otherCheck);
	registerBoolSetting("Extra Check", &this->extraCheck, this->extraCheck);
}

EntityFilter::~EntityFilter() {
}

const char* EntityFilter::getModuleName() {
	return ("EntityFilter");
}
