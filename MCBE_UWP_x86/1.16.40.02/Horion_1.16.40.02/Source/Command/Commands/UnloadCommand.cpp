#include "UnloadCommand.h"

UnloadCommand::UnloadCommand() : IMCCommand("unload", "Unloads BuildHelper from the game.", "") {
	registerAlias("detach");
}

UnloadCommand::~UnloadCommand() {
}

bool UnloadCommand::execute(std::vector<std::string>* args) {
	GameData::terminate();
	return true;
}
