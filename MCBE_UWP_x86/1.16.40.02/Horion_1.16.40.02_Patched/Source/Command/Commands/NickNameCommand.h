#pragma once
#include "ICommand.h"
#include <sstream>

class NickNameCommand : public IMCCommand {
public:
	NickNameCommand();
	~NickNameCommand();

	// Inherited via IMCCommand
	virtual bool execute(std::vector<std::string>* args) override;
};
