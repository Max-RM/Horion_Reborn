#include "FriendFilter.h"

FriendFilter::FriendFilter() : IModule(0, Category::PLAYER, "Friend list handling") {
}

FriendFilter::~FriendFilter() {
}

const char* FriendFilter::getModuleName() {
	return ("FriendFilter");
}
