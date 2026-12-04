#include "EchoCommand.h"

EchoCommand::EchoCommand() : IMCCommand("echo", "Prints the given text back", "<text>") {
}

EchoCommand::~EchoCommand() {
}

bool EchoCommand::execute(std::vector<std::string>* args) {
	assertTrue(g_Data.getLocalPlayer() != nullptr);

	std::string out;
	for (int i = 1; i < args->size(); i++) {
		if (i > 1)
			out += ' ';
		out += args->at(i);
	}
	clientMessageF("%s%s", GREEN, out.c_str());
	return true;
}
