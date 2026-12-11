#include "FallTestCommand.h"

#include "../../Module/ModuleManager.h"

FallTestCommand::FallTestCommand() : IMCCommand("falltest", "Applies fall damage for testing", "<amount>") {
	registerAlias("ft");
}

FallTestCommand::~FallTestCommand() {
}

bool FallTestCommand::execute(std::vector<std::string>* args) {
	assertTrue(g_Data.getLocalPlayer() != nullptr);
	float amount = assertFloat(args->at(1));
	if (amount < 1.f) {
		clientMessageF("%sPlease put a number bigger than 0", RED);
		return true;
	}
	auto fallGuardMod = moduleMgr->getModule<FallGuard>();

	if (fallGuardMod->isEnabled()) {
		fallGuardMod->setEnabled(false);
		g_Data.getLocalPlayer()->causeFallDamage(amount + 3.f);
		fallGuardMod->setEnabled(true);
	} else {
		g_Data.getLocalPlayer()->causeFallDamage(amount + 3.f);
	}
	return true;
}
