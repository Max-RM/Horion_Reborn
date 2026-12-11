#pragma once

#include "GameProfile.h"
#include "NativeTypes.h"

namespace Horion::Win32 {

using SceneLookup = const void*(__thiscall*)(const void*);

inline void* topScreenController(const std::uint8_t* base, const void* client,
                                SceneLookup clientStack, SceneLookup mainStack, SceneLookup topScene) {
	// Vanilla checks the client stack first; a modal can cover the container.
	const auto* stack = clientStack(client);
	if (!hasNativeVtable(base, stack, Profile::sceneStackVtable)) return nullptr;
	if (field<const void*>(stack, Profile::sceneStackBeginOffset) == field<const void*>(stack, Profile::sceneStackEndOffset)) {
		stack = mainStack(client);
		if (!hasNativeVtable(base, stack, Profile::sceneStackVtable)) return nullptr;
	}
	const auto* scene = topScene(stack);
	if (!hasNativeVtable(base, scene, Profile::uiSceneVtable)) return nullptr;
	const auto* view = field<const void*>(scene, Profile::uiSceneViewOffset);
	return view ? field<void*>(view, Profile::uiViewControllerOffset) : nullptr;
}

// Call while the client still owns the verified ServerInstance. The returned
// Level identifies the integrated world, not a connection to a remote server.
inline const void* hostedLevel(const std::uint8_t* base, const void* server) noexcept {
	if (!hasNativeVtable(base, server, Profile::serverInstanceVtable))
		return nullptr;
	const auto* minecraft = field<const void*>(server, Profile::serverMinecraftOffset);
	if (!hasNativeVtable(base, minecraft, Profile::serverMinecraftVtable))
		return nullptr;
	const auto* handle = field<const void*>(minecraft, Profile::minecraftLevelHandleOffset);
	const auto* level = handle ? field<const void*>(handle, Profile::levelHandleLevelOffset) : nullptr;
	return hasNativeVtable(base, level, Profile::serverLevelVtable) ? level : nullptr;
}

}  // namespace Horion::Win32
