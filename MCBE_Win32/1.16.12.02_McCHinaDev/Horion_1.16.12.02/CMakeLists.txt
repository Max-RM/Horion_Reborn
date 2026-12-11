cmake_minimum_required(VERSION 3.15)
project(HorionMcChinaDev LANGUAGES CXX)

if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR "Configure HorionMcChinaDev as a Win32/x86 project.")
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
set_source_files_properties(${schematic_sources} Horion/Common/Construction.cpp Horion/Common/SchematicImport.cpp
    PROPERTIES COMPILE_OPTIONS "/utf-8")
add_library(HorionMcChinaDev SHARED
    ${schematic_sources}
    Horion/Common/SchematicImport.cpp
    Horion/Common/SchematicImport.h
    Horion/McChinaDev/GameHooks.cpp
    Horion/McChinaDev/GameProfile.h
    Horion/McChinaDev/NativeBuildReach.cpp
    Horion/McChinaDev/NativeBuildReach.h
    Horion/McChinaDev/NativeCamera.cpp
    Horion/McChinaDev/NativeCamera.h
    Horion/McChinaDev/NativeClickGui.cpp
    Horion/McChinaDev/NativeClickGui.h
    Horion/McChinaDev/NativeCombat.cpp
    Horion/McChinaDev/NativeCombat.h
    Horion/McChinaDev/NativeConstruction.cpp
    Horion/McChinaDev/NativeConstruction.h
    Horion/McChinaDev/NativeGame.h
    Horion/McChinaDev/NativeInventory.cpp
    Horion/McChinaDev/NativeInventory.h
    Horion/McChinaDev/NativeLocalView.cpp
    Horion/McChinaDev/NativeLocalView.h
    Horion/McChinaDev/NativeMisc.cpp
    Horion/McChinaDev/NativeMisc.h
    Horion/McChinaDev/NativeMovement.cpp
    Horion/McChinaDev/NativeMovement.h
    Horion/McChinaDev/NativePlayerTools.cpp
    Horion/McChinaDev/NativePlayerTools.h
    Horion/McChinaDev/NativeTime.cpp
    Horion/McChinaDev/NativeTime.h
    Horion/McChinaDev/NativeVisual.cpp
    Horion/McChinaDev/NativeVisual.h
    Horion/McChinaDev/NativeWorldTools.cpp
    Horion/McChinaDev/NativeWorldTools.h
    Horion/Common/BuildCommands.h
    Horion/Common/ClickGui.cpp
    Horion/Common/ClickGui.h
    Horion/Common/Combat.cpp
    Horion/Common/Combat.h
    Horion/Common/Compass.cpp
    Horion/Common/Compass.h
    Horion/Common/Construction.cpp
    Horion/Common/Construction.h
    Horion/Common/DesktopClipboard.h
    Horion/Common/Diagnostics.cpp
    Horion/Common/Diagnostics.h
    Horion/Common/HookLifetime.cpp
    Horion/Common/HookLifetime.h
    Horion/Common/Hud.cpp
    Horion/Common/Hud.h
    Horion/Common/ItemSnbt.cpp
    Horion/Common/ItemSnbt.h
    Horion/Common/LocalView.h
    Horion/Common/Movement.cpp
    Horion/Common/Movement.h
    Horion/Common/NativeTypes.h
    Horion/McChinaDev/NativeModManager.cpp
    Horion/McChinaDev/NativeModManager.h
    Horion/Common/PlayerTools.cpp
    Horion/Common/PlayerTools.h
    Horion/Common/Settings.cpp
    Horion/Common/Settings.h
    Horion/Common/Visual.cpp
    Horion/Common/Visual.h
    Horion/Common/Waypoints.cpp
    Horion/Common/WorldTools.cpp
    Horion/Common/WorldTools.h)
target_compile_definitions(HorionMcChinaDev PRIVATE HORION_MCCHINADEV WIN32_LEAN_AND_MEAN NOMINMAX)
set_property(TARGET HorionMcChinaDev PROPERTY MSVC_RUNTIME_LIBRARY MultiThreadedDLL)
target_link_libraries(HorionMcChinaDev PRIVATE "${minhook_x86}" user32 ole32)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    include(CTest)
    if(BUILD_TESTING)
        add_executable(ClickGuiTest tests/ClickGuiTest.cpp Horion/Common/ClickGui.cpp Horion/Common/Construction.cpp Horion/Common/Hud.cpp)
        target_compile_definitions(ClickGuiTest PRIVATE NOMINMAX)
        add_test(NAME Win32ClickGui COMMAND ClickGuiTest)
        add_executable(CombatMiscTest tests/CombatMiscTest.cpp Horion/Common/Combat.cpp)
        target_compile_definitions(CombatMiscTest PRIVATE NOMINMAX)
        add_test(NAME Win32CombatMisc COMMAND CombatMiscTest)
        add_executable(CompassTest tests/CompassTest.cpp Horion/Common/Compass.cpp)
        target_compile_definitions(CompassTest PRIVATE NOMINMAX)
        add_test(NAME Win32Compass COMMAND CompassTest)
        add_executable(ConstructionTest tests/ConstructionTest.cpp Horion/Common/Construction.cpp Horion/Common/ItemSnbt.cpp)
        target_compile_definitions(ConstructionTest PRIVATE NOMINMAX)
        add_test(NAME Win32Construction COMMAND ConstructionTest)
        add_executable(WorldToolsTest tests/WorldToolsTest.cpp Horion/Common/WorldTools.cpp)
        target_compile_definitions(WorldToolsTest PRIVATE NOMINMAX)
        add_test(NAME Win32WorldTools COMMAND WorldToolsTest)
        add_executable(MovementTest tests/MovementTest.cpp Horion/Common/Movement.cpp Horion/Common/WorldTools.cpp)
        target_compile_definitions(MovementTest PRIVATE NOMINMAX)
        add_test(NAME Win32Movement COMMAND MovementTest)
        add_executable(PlayerToolsTest tests/PlayerToolsTest.cpp Horion/Common/PlayerTools.cpp)
        add_test(NAME Win32PlayerTools COMMAND PlayerToolsTest)
        add_executable(VisualTest tests/VisualTest.cpp Horion/Common/Visual.cpp Horion/Common/Waypoints.cpp Horion/Common/Hud.cpp
                       Horion/Common/Construction.cpp Horion/Common/WorldTools.cpp)
        target_compile_definitions(VisualTest PRIVATE NOMINMAX)
        add_test(NAME Win32Visual COMMAND VisualTest)
        add_executable(LocalViewTest tests/LocalViewTest.cpp)
        target_compile_definitions(LocalViewTest PRIVATE NOMINMAX)
        add_test(NAME Win32LocalView COMMAND LocalViewTest)
        add_executable(HookLifetimeTest tests/HookLifetimeTest.cpp Horion/Common/HookLifetime.cpp)
        target_compile_definitions(HookLifetimeTest PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
        target_link_libraries(HookLifetimeTest PRIVATE "${minhook_x86}")
        add_test(NAME Win32HookLifetime COMMAND HookLifetimeTest)
        add_executable(ItemSnbtTest tests/ItemSnbtTest.cpp Horion/Common/ItemSnbt.cpp)
        add_test(NAME Win32ItemSnbt COMMAND ItemSnbtTest)
        add_executable(Win32SettingsTest tests/Win32SettingsTest.cpp Horion/Common/Settings.cpp Horion/Common/Diagnostics.cpp)
        target_compile_definitions(Win32SettingsTest PRIVATE HORION_MCCHINADEV WIN32_LEAN_AND_MEAN NOMINMAX)
        file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/settings-smoke")
        add_test(NAME Win32Settings COMMAND Win32SettingsTest "${CMAKE_CURRENT_BINARY_DIR}/settings-smoke")
    endif()
endif()
