cmake_minimum_required(VERSION 3.15)
project(BuildHelper)

set(CMAKE_CXX_STANDARD 17)

if(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 4)
    set(minhook_x86 "${CMAKE_CURRENT_SOURCE_DIR}/minhook/MinHook.x86.lib")
    if(NOT EXISTS "${minhook_x86}")
        message(FATAL_ERROR "Missing minhook/MinHook.x86.lib. See minhook/README.md.")
    endif()
    add_library(BuildHelper SHARED
        Source/Win32/BuildCommands.cpp
        Source/Win32/BuildCommands.h
        Source/Win32/Clipboard.cpp
        Source/Win32/Clipboard.h
        Source/Win32/ClickGui.cpp
        Source/Win32/ClickGui.h
        Source/Win32/Compass.cpp
        Source/Win32/Compass.h
        Source/Win32/Construction.cpp
        Source/Win32/Construction.h
        Source/Win32/CursorLimitBridge.cpp
        Source/Win32/CursorLimitBridge.h
        Source/Win32/Diagnostics.cpp
        Source/Win32/Diagnostics.h
        Source/Win32/GameHooks.cpp
        Source/Win32/GameProfile.h
        Source/Win32/HookLifetime.cpp
        Source/Win32/HookLifetime.h
        Source/Win32/Hud.cpp
        Source/Win32/Hud.h
        Source/Win32/ItemNbt.cpp
        Source/Win32/ItemNbt.h
        Source/Win32/ItemSnbt.cpp
        Source/Win32/ItemSnbt.h
        Source/Win32/LocalView.h
        Source/Win32/Movement.cpp
        Source/Win32/Movement.h
        Source/Win32/NativeAbi.h
        Source/Win32/NativeMovement.cpp
        Source/Win32/NativeMovement.h
        Source/Win32/NativePlayerTools.cpp
        Source/Win32/NativePlayerTools.h
        Source/Win32/NativeVisual.cpp
        Source/Win32/NativeVisual.h
        Source/Win32/NativeWorldTools.cpp
        Source/Win32/NativeWorldTools.h
        Source/Win32/PlayerTools.cpp
        Source/Win32/PlayerTools.h
        Source/Win32/Visual.cpp
        Source/Win32/Visual.h
        Source/Win32/WorldTools.cpp
        Source/Win32/WorldTools.h)
    target_compile_definitions(BuildHelper PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    set_property(TARGET BuildHelper PROPERTY MSVC_RUNTIME_LIBRARY MultiThreadedDLL)
    target_link_libraries(BuildHelper PRIVATE "${minhook_x86}" runtimeobject ole32 user32)

    include(CTest)
    if(BUILD_TESTING)
        add_executable(BuildCommandsTest tests/BuildCommandsTest.cpp Source/Win32/BuildCommands.cpp)
        target_compile_definitions(BuildCommandsTest PRIVATE NOMINMAX)
        add_test(NAME Win32BuildCommands COMMAND BuildCommandsTest)
        add_executable(ClickGuiTest tests/ClickGuiTest.cpp Source/Win32/ClickGui.cpp Source/Win32/Construction.cpp)
        target_compile_definitions(ClickGuiTest PRIVATE NOMINMAX)
        add_test(NAME Win32ClickGui COMMAND ClickGuiTest)
        add_executable(CompassTest tests/CompassTest.cpp Source/Win32/Compass.cpp)
        target_compile_definitions(CompassTest PRIVATE NOMINMAX)
        add_test(NAME Win32Compass COMMAND CompassTest)
        add_executable(ConstructionTest tests/ConstructionTest.cpp Source/Win32/Construction.cpp Source/Win32/ItemSnbt.cpp)
        target_compile_definitions(ConstructionTest PRIVATE NOMINMAX)
        add_test(NAME Win32Construction COMMAND ConstructionTest)
        add_executable(WorldToolsTest tests/WorldToolsTest.cpp Source/Win32/WorldTools.cpp)
        target_compile_definitions(WorldToolsTest PRIVATE NOMINMAX)
        add_test(NAME Win32WorldTools COMMAND WorldToolsTest)
        add_executable(MovementTest tests/MovementTest.cpp Source/Win32/Movement.cpp Source/Win32/WorldTools.cpp)
        target_compile_definitions(MovementTest PRIVATE NOMINMAX)
        add_test(NAME Win32Movement COMMAND MovementTest)
        add_executable(PlayerToolsTest tests/PlayerToolsTest.cpp Source/Win32/PlayerTools.cpp)
        add_test(NAME Win32PlayerTools COMMAND PlayerToolsTest)
        add_executable(VisualTest tests/VisualTest.cpp Source/Win32/Visual.cpp Source/Win32/Hud.cpp
                       Source/Win32/Construction.cpp Source/Win32/WorldTools.cpp)
        target_compile_definitions(VisualTest PRIVATE NOMINMAX)
        add_test(NAME Win32Visual COMMAND VisualTest)
        add_executable(LocalViewTest tests/LocalViewTest.cpp)
        target_compile_definitions(LocalViewTest PRIVATE NOMINMAX)
        add_test(NAME Win32LocalView COMMAND LocalViewTest)
        add_executable(CursorLimitBridgeTest tests/CursorLimitBridgeTest.cpp Source/Win32/CursorLimitBridge.cpp Source/Win32/HookLifetime.cpp)
        target_compile_definitions(CursorLimitBridgeTest PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
        target_link_libraries(CursorLimitBridgeTest PRIVATE "${minhook_x86}")
        add_test(NAME Win32CursorLimitBridge COMMAND CursorLimitBridgeTest)
        add_executable(HookLifetimeTest tests/HookLifetimeTest.cpp Source/Win32/HookLifetime.cpp)
        target_compile_definitions(HookLifetimeTest PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
        target_link_libraries(HookLifetimeTest PRIVATE "${minhook_x86}")
        add_test(NAME Win32HookLifetime COMMAND HookLifetimeTest)
        add_executable(ItemSnbtTest tests/ItemSnbtTest.cpp Source/Win32/ItemSnbt.cpp)
        add_test(NAME Win32ItemSnbt COMMAND ItemSnbtTest)
        add_executable(Win32LoadTest tests/Win32LoadTest.cpp)
        add_test(NAME Win32DllLoad COMMAND Win32LoadTest $<TARGET_FILE:BuildHelper>)
        add_executable(Win32DiagnosticsTest tests/Win32DiagnosticsTest.cpp Source/Win32/Diagnostics.cpp)
        target_compile_definitions(Win32DiagnosticsTest PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
        target_link_libraries(Win32DiagnosticsTest PRIVATE runtimeobject)
        file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/diagnostics-smoke")
        add_test(NAME Win32Diagnostics COMMAND Win32DiagnosticsTest "${CMAKE_CURRENT_BINARY_DIR}/diagnostics-smoke")
    endif()
    return()
endif()

if (CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    add_compile_options(-Wno-dynamic-class-memaccess -Wno-microsoft-goto -Wno-delete-incomplete /EHsc /Ob1)
elseif (CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    add_compile_options(/MP /Ob1)
endif()

add_compile_definitions(WIN32_LEAN_AND_MEAN)
add_compile_definitions(NOMINMAX)
if(CMAKE_BUILD_TYPE MATCHES Release)

elseif(CMAKE_BUILD_TYPE MATCHES BetaConf)
    add_compile_definitions(_BETA)
endif()

include_directories(.)
include_directories(include)
include_directories(include/glm/)

link_directories(minhook)

add_library(BuildHelper SHARED

        resource.h SDK/TextHolder.cpp SDK/CChestBlockActor.cpp SDK/Tag.cpp Utils/keys.h SDK/CBlockLegacy.cpp SDK/CItem.cpp SDK/CInventory.cpp SDK/CInventoryTransaction.cpp SDK/CEntity.cpp SDK/CComplexInventoryTransaction.cpp SDK/CPacket.cpp SDK/CMinecraftUIRenderContext.cpp SDK/CClientInstance.cpp SDK/CMoveInputHandler.cpp SDK/CImageBuffer.h Source/Module/Modules/Freelook.cpp Source/Module/Modules/Freelook.h SDK/CCamera.h SDK/CCamera.cpp Source/Module/Modules/NoHurtcam.cpp Source/Module/Modules/NoHurtcam.h Source/Module/Modules/AntiImmobile.cpp Source/Module/Modules/AntiImmobile.h Source/path/JoePathFinder.cpp Source/path/JoePathFinder.h Source/path/JoePath.cpp Source/path/JoePath.h Source/path/JoeSegment.cpp Source/path/JoeSegment.h Source/path/JoeMovementController.cpp Source/path/JoeMovementController.h Source/path/goals/JoeGoal.cpp Source/path/goals/JoeGoal.h Source/path/goals/JoeGoalXYZ.cpp Source/path/goals/JoeGoalXYZ.h Source/path/goals/JoeGoalXZ.cpp Source/path/goals/JoeGoalXZ.h Source/path/JoeConstants.h Source/path/goals/JoeGoalY.cpp Source/path/goals/JoeGoalY.h Source/Module/Modules/FollowPathModule.cpp Source/Module/Modules/FollowPathModule.h Source/Command/Commands/PathCommand.cpp Source/Command/Commands/PathCommand.h Source/path/JoeConstants.cpp Source/Scripting/Functions/LevelFunctions.cpp Source/Scripting/Functions/LevelFunctions.h Source/Scripting/Functions/DrawFunctions.cpp Source/Scripting/Functions/DrawFunctions.h)
