#include "DeviceProfile.h"

DeviceProfile::DeviceProfile() : IModule(0, Category::MISC, "Sets a device profile") {
}

DeviceProfile::~DeviceProfile() {
}

int DeviceProfile::getFakedEditon() {
	// static const char* gameEditons[] = { "Unknown", "Android", "iOS", "macOS", "FireOS", "GearVR", "HoloLens", "Windows 10 (PC)", "Windows", "Dedicated", "Orbis", "NX" };

	return 1;  // Android
}

const char* DeviceProfile::getModuleName() {
	return ("DeviceProfile");
}
