#include "NickNameCommand.h"

NickNameCommand::NickNameCommand() : IMCCommand("nickname", "Sets a display nickname for this session", "<name/reset> <name>") {
	registerAlias("nn");
	registerAlias("nick");
}

NickNameCommand::~NickNameCommand() {
}

bool NickNameCommand::execute(std::vector<std::string>* args) {
	if (args->at(1) == "name" && args->size() > 2) {
		std::ostringstream os;
		for (int i = 2; i < args->size(); i++) {
			if (i > 2)
				os << " ";
			os << args->at(i);
		}
		TextHolder* name = new TextHolder(os.str());
		g_Data.setFakeName(name);
		clientMessageF("[%sBuildHelper%s] %sSet nickname to %s%s%s, please reconnect!", GOLD, WHITE, GREEN, GRAY, name->getText(), GREEN);
		return true;
	} else if (args->at(1) == "reset") {
		g_Data.setFakeName(NULL);
		clientMessageF("[%sBuildHelper%s] %sReset nickname!", GOLD, WHITE, GREEN);
		return true;
	}
	return false;
}
