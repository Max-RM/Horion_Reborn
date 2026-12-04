#include "ModuleManager.h"
#include "../../Utils/Logger.h"
#include "../../Utils/Json.hpp"

using json = nlohmann::json;

ModuleManager::ModuleManager(GameData* gameData) {
	this->gameData = gameData;
}

ModuleManager::~ModuleManager() {
	initialized = false;
	auto lock = this->lockModuleListExclusive();
	this->moduleList.clear();
}

void ModuleManager::initModules() {
	logF("Initializing modules");
	{
		auto lock = this->lockModuleListExclusive();

		this->moduleList.push_back(std::shared_ptr<IModule>(new HudModule()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new MeleeAssist()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new EntityOutline()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new Thrust()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new TargetAssist()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new ClickAssist()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new ChestOutline()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new VelocityTune()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new RainbowSky()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new JumpBoost()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new Step()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new SlowFall()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new DeviceProfile()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new Spectator()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new DetachedCam()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new AutoSprint()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new PathLine()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new BowAssist()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new AutoBridge()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new FallGuard()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new PacketHold()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new AreaBreak()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new FastBreak()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new AutoBuilder()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new AutoCordsTest()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new PacketFilter()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new SprintPlus()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new OreHighlight()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new AutoBreak()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new SpeedKeep()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new TotemSwap()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new FarInteract()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new ClickGuiMod()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new AutoLoot()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new Hover()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new HitboxTune()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new ReachTune()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new Brightness()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new AirGlide()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new InvMove()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new JumpHeight()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new WebPass()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new QuickClimb()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new StackLimit()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new QuickEat()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new WaterWalk()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new AutoArmor()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new ExtendedBlockReach()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new AutoClicker()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new NamePlates()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new JumpCrit()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new HopAssist()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new AutoPillar()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new VoidGuard()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new MidClick()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new Warp()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new FriendFilter()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new ChatRepeat()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new ChestAssist()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new EntityFilter()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new InventoryCleaner()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new HeadRoll()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new PacketProbe()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new CrystalAssist()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new TimeScale()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new NightMode()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new SwingAnim()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new CubeSlide()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new AirFreeze()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new Zoom()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new Teams()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new Nbt()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new NbtReadFix()));
		//this->moduleList.push_back(std::shared_ptr<IModule>(new DamageGuard()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new Freelook()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new AutoSneak()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new ShakeControl()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new MoveGuard()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new	PaintingGuard()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new Waypoints()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new TimeChanger()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new	WallClimb()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new	Compass()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new	Minimap()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new VanillaPlus()));

		this->moduleList.push_back(std::shared_ptr<IModule>(new FollowPathModule()));

#ifdef _DEBUG
		this->moduleList.push_back(std::shared_ptr<IModule>(new PacketLogger()));
		this->moduleList.push_back(std::shared_ptr<IModule>(new TestModule()));
#endif

		// Sort modules alphabetically
		std::sort(moduleList.begin(), moduleList.end(), [](auto lhs, auto rhs) {
			auto current = lhs;
			auto other = rhs;
			return std::string{*current->getModuleName()} < std::string{*other->getModuleName()};
		});

		initialized = true;
	}
	
	this->getModule<HudModule>()->setEnabled(true);
	this->getModule<ClickGuiMod>()->setEnabled(false);
	this->getModule<EntityFilter>()->setEnabled(true);
}

void ModuleManager::disable() {
	auto lock = this->lockModuleList();
	for (auto& mod : this->moduleList) {
		if (mod->isEnabled())
			mod->setEnabled(false);
	}
}

void ModuleManager::onLoadConfig(void* confVoid) {
	auto conf = reinterpret_cast<json*>(confVoid);
	if (!isInitialized())
		return;
	auto lock = this->lockModuleList();
	for (auto& mod : this->moduleList) {
		mod->onLoadConfig(conf);
	}

	this->getModule<HudModule>()->setEnabled(true);
	this->getModule<ClickGuiMod>()->setEnabled(false);
	this->getModule<EntityFilter>()->setEnabled(true);
}

void ModuleManager::onSaveConfig(void* confVoid) {
	auto conf = reinterpret_cast<json*>(confVoid);
	if (!isInitialized())
		return;
	auto lock = this->lockModuleList();
	for (auto& mod : this->moduleList) {
		mod->onSaveConfig(conf);
	}
}

void ModuleManager::onTick(C_GameMode* gameMode) {
	if (!isInitialized())
		return;
	auto lock = this->lockModuleList();
	for (auto& mod : this->moduleList) {
		if (mod->isEnabled() || mod->callWhenDisabled())
			mod->onTick(gameMode);
	}
}

void ModuleManager::onAttack(C_Entity* attackEnt) {
	if (!isInitialized())
		return;

	auto lock = this->lockModuleList();
	for (auto& mod : this->moduleList) {
		if (mod->isEnabled() || mod->callWhenDisabled())
			mod->onAttack(attackEnt);
	}
}

void ModuleManager::onKeyUpdate(int key, bool isDown) {
	if (!isInitialized())
		return;
	auto lock = this->lockModuleList();
	for (auto& mod : this->moduleList) {
		mod->onKeyUpdate(key, isDown);
	}
}

void ModuleManager::onPreRender(C_MinecraftUIRenderContext* renderCtx) {
	if (!isInitialized())
		return;
	auto mutex = this->lockModuleList();

	for (auto& mod : this->moduleList) {
		if (mod->isEnabled() || mod->callWhenDisabled())
			mod->onPreRender(renderCtx);
	}
}

void ModuleManager::onPostRender(C_MinecraftUIRenderContext* renderCtx) {
	if (!isInitialized())
		return;
	auto mutex = this->lockModuleList();

	for (auto& mod : this->moduleList) {
		if (mod->isEnabled() || mod->callWhenDisabled())
			mod->onPostRender(renderCtx);
	}
}

void ModuleManager::onSendPacket(C_Packet* packet) {
	if (!isInitialized())
		return;
	auto lock = this->lockModuleList();
	for (auto& it : moduleList) {
		if (it->isEnabled() || it->callWhenDisabled())
			it->onSendPacket(packet);
	}
}

std::vector<std::shared_ptr<IModule>>* ModuleManager::getModuleList() {
	return &this->moduleList;
}

int ModuleManager::getModuleCount() {
	return (int)moduleList.size();
}

int ModuleManager::getEnabledModuleCount() {
	int i = 0;
	auto lock = this->lockModuleList();
	for (auto& it : moduleList) {
		if (it->isEnabled()) i++;
	}
	return i;
}
void ModuleManager::onMove(C_MoveInputHandler* hand) {
	if (!isInitialized())
		return;
	auto lock = this->lockModuleList();
	for (auto& it : moduleList) {
		if (it->isEnabled() || it->callWhenDisabled())
			it->onMove(hand);
	}
}
void ModuleManager::onLevelRender() {
	if (!isInitialized())
		return;
	auto lock = this->lockModuleList();
	for (auto& it : moduleList) {
		if (it->isEnabled() || it->callWhenDisabled())
			it->onLevelRender();
	}
}

ModuleManager* moduleMgr = new ModuleManager(&g_Data);
