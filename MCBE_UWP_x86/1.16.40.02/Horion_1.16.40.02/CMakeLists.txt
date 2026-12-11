cmake_minimum_required(VERSION 3.15)
project(HorionUwp LANGUAGES CXX)

if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR "Configure HorionUwp as a Win32/x86 project.")
endif()
set(CMAKE_CXX_STANDARD 17)

set(minhook_x86 "${CMAKE_CURRENT_SOURCE_DIR}/minhook/MinHook.x86.lib")
if(NOT EXISTS "${minhook_x86}")
    message(FATAL_ERROR "Missing minhook/MinHook.x86.lib. See minhook/README.md.")
endif()
set(schematic_sources
    Horion/Schematic/blocks.cpp
    Horion/Schematic/convert.cpp
    Horion/Schematic/i18n.cpp
    Horion/Schematic/inflate.cpp
    Horion/Schematic/nbt.cpp
    Horion/Schematic/schematic.cpp)
set_source_files_properties(${schematic_sources} Horion/Win32/Construction.cpp Horion/Win32/SchematicImport.cpp
    PROPERTIES COMPILE_OPTIONS "/utf-8")
add_library(Horion SHARED
    ${schematic_sources}
    Horion/Win32/SchematicImport.cpp
    Horion/Win32/SchematicImport.h
    Horion/Win32/BuildCommands.cpp
    Horion/Win32/BuildCommands.h
    Horion/Win32/Clipboard.cpp
    Horion/Win32/Clipboard.h
    Horion/Win32/ClickGui.cpp
    Horion/Win32/ClickGui.h
    Horion/Win32/Combat.cpp
    Horion/Win32/Combat.h
    Horion/Win32/Compass.cpp
    Horion/Win32/Compass.h
    Horion/Win32/Construction.cpp
    Horion/Win32/Construction.h
    Horion/Win32/CursorLimitBridge.cpp
    Horion/Win32/CursorLimitBridge.h
    Horion/Win32/DesktopClipboard.h
    Horion/Win32/Diagnostics.cpp
    Horion/Win32/Diagnostics.h
    Horion/Win32/GameHooks.cpp
    Horion/Win32/GameProfile.h
    Horion/Win32/HookLifetime.cpp
    Horion/Win32/HookLifetime.h
    Horion/Win32/Hud.cpp
    Horion/Win32/Hud.h
    Horion/Win32/ItemNbt.cpp
    Horion/Win32/ItemNbt.h
    Horion/Win32/ItemSnbt.cpp
    Horion/Win32/ItemSnbt.h
    Horion/Win32/LocalView.h
    Horion/Win32/MiscTools.h
    Horion/Win32/Movement.cpp
    Horion/Win32/Movement.h
    Horion/Win32/NativeAbi.h
    Horion/Win32/NativeTypes.h
    Horion/Win32/NativeCombat.cpp
    Horion/Win32/NativeCombat.h
    Horion/Win32/NativeMisc.cpp
    Horion/Win32/NativeMisc.h
    Horion/Win32/NativeModManager.cpp
    Horion/Win32/NativeModManager.h
    Horion/Win32/NativeMovement.cpp
    Horion/Win32/NativeMovement.h
    Horion/Win32/NativePlayerTools.cpp
    Horion/Win32/NativePlayerTools.h
    Horion/Win32/NativeVisual.cpp
    Horion/Win32/NativeVisual.h
    Horion/Win32/NativeWorldTools.cpp
    Horion/Win32/NativeWorldTools.h
    Horion/Win32/PlayerTools.cpp
    Horion/Win32/PlayerTools.h
    Horion/Win32/Settings.cpp
    Horion/Win32/Settings.h
    Horion/Win32/Visual.cpp
    Horion/Win32/Visual.h
    Horion/Win32/Waypoints.cpp
    Horion/Win32/WorldTools.cpp
    Horion/Win32/WorldTools.h)
target_compile_definitions(Horion PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
set_property(TARGET Horion PROPERTY MSVC_RUNTIME_LIBRARY MultiThreadedDLL)
target_link_libraries(Horion PRIVATE "${minhook_x86}" runtimeobject ole32 user32)

include(CTest)
if(BUILD_TESTING)
    add_executable(BuildCommandsTest tests/BuildCommandsTest.cpp Horion/Win32/BuildCommands.cpp)
    target_compile_definitions(BuildCommandsTest PRIVATE NOMINMAX)
    add_test(NAME Win32BuildCommands COMMAND BuildCommandsTest)
    add_executable(ClickGuiTest tests/ClickGuiTest.cpp Horion/Win32/ClickGui.cpp Horion/Win32/Construction.cpp Horion/Win32/Hud.cpp)
    target_compile_definitions(ClickGuiTest PRIVATE NOMINMAX)
    add_test(NAME Win32ClickGui COMMAND ClickGuiTest)
    add_executable(CombatMiscTest tests/CombatMiscTest.cpp Horion/Win32/Combat.cpp)
    target_compile_definitions(CombatMiscTest PRIVATE NOMINMAX)
    add_test(NAME Win32CombatMisc COMMAND CombatMiscTest)
    add_executable(CompassTest tests/CompassTest.cpp Horion/Win32/Compass.cpp)
    target_compile_definitions(CompassTest PRIVATE NOMINMAX)
    add_test(NAME Win32Compass COMMAND CompassTest)
    add_executable(ConstructionTest tests/ConstructionTest.cpp Horion/Win32/Construction.cpp Horion/Win32/ItemSnbt.cpp)
    target_compile_definitions(ConstructionTest PRIVATE NOMINMAX)
    add_test(NAME Win32Construction COMMAND ConstructionTest)
    add_executable(WorldToolsTest tests/WorldToolsTest.cpp Horion/Win32/WorldTools.cpp)
    target_compile_definitions(WorldToolsTest PRIVATE NOMINMAX)
    add_test(NAME Win32WorldTools COMMAND WorldToolsTest)
    add_executable(MovementTest tests/MovementTest.cpp Horion/Win32/Movement.cpp Horion/Win32/WorldTools.cpp)
    target_compile_definitions(MovementTest PRIVATE NOMINMAX)
    add_test(NAME Win32Movement COMMAND MovementTest)
    add_executable(PlayerToolsTest tests/PlayerToolsTest.cpp Horion/Win32/PlayerTools.cpp)
    add_test(NAME Win32PlayerTools COMMAND PlayerToolsTest)
    add_executable(VisualTest tests/VisualTest.cpp Horion/Win32/Visual.cpp Horion/Win32/Waypoints.cpp Horion/Win32/Hud.cpp
                   Horion/Win32/Construction.cpp Horion/Win32/WorldTools.cpp)
    target_compile_definitions(VisualTest PRIVATE NOMINMAX)
    add_test(NAME Win32Visual COMMAND VisualTest)
    add_executable(LocalViewTest tests/LocalViewTest.cpp)
    target_compile_definitions(LocalViewTest PRIVATE NOMINMAX)
    add_test(NAME Win32LocalView COMMAND LocalViewTest)
    add_executable(CursorLimitBridgeTest tests/CursorLimitBridgeTest.cpp Horion/Win32/CursorLimitBridge.cpp Horion/Win32/HookLifetime.cpp)
    target_compile_definitions(CursorLimitBridgeTest PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(CursorLimitBridgeTest PRIVATE "${minhook_x86}")
    add_test(NAME Win32CursorLimitBridge COMMAND CursorLimitBridgeTest)
    add_executable(HookLifetimeTest tests/HookLifetimeTest.cpp Horion/Win32/HookLifetime.cpp)
    target_compile_definitions(HookLifetimeTest PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(HookLifetimeTest PRIVATE "${minhook_x86}")
    add_test(NAME Win32HookLifetime COMMAND HookLifetimeTest)
    add_executable(ItemSnbtTest tests/ItemSnbtTest.cpp Horion/Win32/ItemSnbt.cpp)
    add_test(NAME Win32ItemSnbt COMMAND ItemSnbtTest)
    add_executable(Win32LoadTest tests/Win32LoadTest.cpp)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/dll-load-smoke")
    add_test(NAME Win32DllLoad COMMAND Win32LoadTest $<TARGET_FILE:Horion> "${CMAKE_CURRENT_BINARY_DIR}/dll-load-smoke")
    add_executable(Win32DiagnosticsTest tests/Win32DiagnosticsTest.cpp Horion/Win32/Diagnostics.cpp)
    target_compile_definitions(Win32DiagnosticsTest PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(Win32DiagnosticsTest PRIVATE runtimeobject)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/diagnostics-smoke")
    add_test(NAME Win32Diagnostics COMMAND Win32DiagnosticsTest "${CMAKE_CURRENT_BINARY_DIR}/diagnostics-smoke")
    add_executable(Win32SettingsTest tests/Win32SettingsTest.cpp Horion/Win32/Settings.cpp Horion/Win32/Diagnostics.cpp)
    target_compile_definitions(Win32SettingsTest PRIVATE HORION_MCCHINADEV WIN32_LEAN_AND_MEAN NOMINMAX)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/settings-smoke")
    add_test(NAME Win32Settings COMMAND Win32SettingsTest "${CMAKE_CURRENT_BINARY_DIR}/settings-smoke")
endif()
