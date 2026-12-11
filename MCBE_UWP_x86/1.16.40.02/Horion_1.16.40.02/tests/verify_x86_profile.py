"""Check the Win32 profile against a local Minecraft EXE without loading it."""

import argparse
import mmap
from pathlib import Path
import re
import struct
from profile_signatures import signature_hits


def verify(exe):
    print(f"Host executable: {exe.name}")
    # Keep the executable file-backed rather than copying it and .text into RAM.
    with exe.open("rb") as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as data:
        verify_mapped(data)


def verify_mapped(data):
    profile_path = Path(__file__).resolve().parents[1] / "Source" / "Win32" / "GameProfile.h"
    profile = profile_path.read_text(encoding="utf-8")

    def u16(offset):
        return struct.unpack_from("<H", data, offset)[0]

    def u32(offset):
        return struct.unpack_from("<I", data, offset)[0]

    def constant(name):
        match = re.search(rf"\b{name} = (0x[0-9A-Fa-f]+);", profile)
        if not match:
            raise ValueError(f"missing profile constant: {name}")
        return int(match[1], 16)

    pe = u32(0x3C)
    if data[:2] != b"MZ" or data[pe:pe + 4] != b"PE\0\0" or u16(pe + 4) != 0x14C or u16(pe + 24) != 0x10B:
        raise ValueError("expected a PE32 x86 executable")
    timestamp, image_size = u32(pe + 8), u32(pe + 24 + 56)
    print(f"Host PE32/x86: timestamp={timestamp:#010x}; SizeOfImage={image_size:#010x}")

    problems = []
    expected_timestamp = constant("timestamp")
    if timestamp != expected_timestamp:
        problems.append(f"PE timestamp mismatch: expected {expected_timestamp:#010x} for Minecraft 1.16.40.02 x86")
    data_end = constant("nativeEmptyStack") + constant("itemStackSize")
    if image_size < data_end:
        problems.append(f"host PE does not cover the profile's data RVAs through {data_end - 1:#010x}")

    sections = pe + 24 + u16(pe + 20)
    ranges = []
    text_range = None
    for offset in range(sections, sections + 40 * u16(pe + 6), 40):
        size, section_rva, raw_size, raw = struct.unpack_from("<IIII", data, offset + 8)
        ranges.append((section_rva, raw, raw_size))
        if data[offset:offset + 8] == b".text\0\0\0":
            rva = section_rva
            text_size, text_rva = constant("textSize"), constant("textRva")
            if (size != text_size or rva != text_rva or
                    size > raw_size or raw + size > len(data) or not u32(offset + 36) & 0x20000000):
                problems.append(f"PE .text mismatch: RVA={rva:#010x}, virtual size={size:#010x}; "
                                f"expected executable .text at {text_rva:#010x}, size {text_size:#010x}")
            text_range = (raw, raw + size)
    if text_range is None:
        problems.append("host PE has no .text section")
    if problems:
        raise ValueError("\n".join(problems))
    text_start, text_end = text_range

    def at_rva(address, size):
        for start, raw, raw_size in ranges:
            if start <= address and address + size <= start + raw_size:
                offset = raw + address - start
                if offset + size <= len(data):
                    return data[offset:offset + size]
        raise ValueError(f"RVA outside the file: {address:#x}")

    image_base = u32(pe + 24 + 28)

    def rtti_locator(table):
        locator, = struct.unpack("<I", at_rva(constant(table) - 4, 4))
        return struct.unpack("<IIIII", at_rva(locator - image_base, 20))

    def vtable_target(table, slot):
        index = constant(slot) if isinstance(slot, str) else slot
        target, = struct.unpack("<I", at_rva(constant(table) + 4 * index, 4))
        return target - image_base

    def direct_call_target(address):
        opcode, displacement = struct.unpack("<Bi", at_rva(address, 5))
        if opcode != 0xE8:
            raise ValueError(f"expected a direct CALL at {address:#x}")
        return address + 5 + displacement

    def direct_jump_target(address):
        opcode, displacement = struct.unpack("<Bi", at_rva(address, 5))
        if opcode != 0xE9:
            raise ValueError(f"expected a direct JMP at {address:#x}")
        return address + 5 + displacement

    game = rtti_locator("minecraftGameVtable")
    game_interface = rtti_locator("minecraftGameInterfaceVtable")
    interface_offset = constant("minecraftGameInterfaceOffset")
    if game[1] != 0 or game_interface[1] != interface_offset or game[3:] != game_interface[3:]:
        raise ValueError("MinecraftGame RTTI does not describe the expected IMinecraftGame base")
    instruction = b"\x8D\x46" + bytes([interface_offset]) + b"\x8D\x77\x10\x50\x8B\xCE\xE8"
    if at_rva(constant("clientFactoryGameArg"), len(instruction)) != instruction:
        raise ValueError("ClientInstance factory does not pass the expected IMinecraftGame base")
    print(f"ClientInstance receives IMinecraftGame at MinecraftGame+{interface_offset:#x} (RTTI and factory verified)")

    signatures = re.findall(r'Signature (\w+)\{(0x[0-9A-F]+),\s*((?:"[0-9A-F? ]+"\s*)+)\};', profile)
    if not signatures or len(signatures) != len(re.findall(r"constexpr Signature \w+\{", profile)):
        raise ValueError("could not read all code signatures from the profile")
    targets = {}
    for name, expected_rva, literals in signatures:
        tokens = "".join(re.findall(r'"([^"]+)"', literals)).split()
        matches = [rva + position - text_start for position in signature_hits(data, tokens, text_start, text_end)]
        expected = int(expected_rva, 16)
        if matches != [expected]:
            raise ValueError(f"{name}: expected one hit at {expected_rva}; got {[hex(hit) for hit in matches]}")
        targets[name] = expected
        print(f"{name}: {expected:#010x} (unique)")

    instruction = b"\xFF\x70" + bytes([constant("actorRenderScreenContextOffset")])
    if at_rva(targets["selectionScreenContextLoad"] + 7, len(instruction)) != instruction:
        raise ValueError("selection renderer does not unwrap the expected ScreenContext field")
    print("Selection renderer ScreenContext indirection verified")

    scene_menu = targets["uiSceneShowingMenu"]
    if (vtable_target("uiSceneVtable", "uiSceneShowingMenuSlot") != scene_menu or
            at_rva(scene_menu, 3) != b"\x8B\x49" + bytes([constant("uiSceneViewOffset")])):
        raise ValueError("unexpected UIScene menu predicate used by the Win32Craft cursor check")
    print("ClickGUI: Win32Craft cursor menu predicate and UIScene view load verified")

    pick_frame = targets["playScreenPickFrame"]
    instruction = b"\x8B\x8F" + struct.pack("<I", constant("playScreenClientOffset"))
    if vtable_target("playScreenVtable", "playScreenPickSlot") != pick_frame or at_rva(pick_frame + 0x32, len(instruction)) != instruction:
        raise ValueError("unexpected play-screen pick frame or ClientInstance field")
    for name in ("playScreenSolidRayCall", "playScreenLiquidRayCall"):
        if direct_call_target(targets[name]) != targets["regionClip"]:
            raise ValueError(f"{name} does not call BlockSource::clip")
    print("Build Reach pick-frame slot, client field and both block-ray call targets verified")

    hit_offset = struct.pack("<I", constant("levelBlockHitOffset"))
    if at_rva(targets["playScreenSolidRayCall"] + 9, 6) != b"\x8D\x89" + hit_offset:
        raise ValueError("play-screen solid ray does not feed the expected Level HitResult")
    limit_rva = targets["playScreenCursorLimit"]
    stack_load = b"\xF3\x0F\x10\x44\x24" + bytes([constant("cursorLimitStackOffset")])
    if at_rva(limit_rva, len(stack_load)) != stack_load:
        raise ValueError("unexpected stack source for the final cursor limit")
    branch = limit_rva + 13
    displacement, = struct.unpack("<i", at_rva(branch + 2, 4))
    miss_rva = targets["playScreenCursorMiss"]
    miss_write = b"\xC7\x86" + struct.pack("<II", constant("hitTypeOffset"), 3)
    if at_rva(branch, 2) != b"\x0F\x87" or branch + 6 + displacement != miss_rva or at_rva(miss_rva, len(miss_write)) != miss_write:
        raise ValueError("unexpected final cursor distance check or Level hit register")
    print("Build Reach final cursor limit and ESI Level register verified")

    if vtable_target("itemUseBlockTransactionVtable", "validateBlockActionSlot") != targets["validateBlockAction"]:
        raise ValueError("unexpected native block-action validator")
    inputs = targets["blockActionDistanceInputs"]
    kind = b"\x83\x7E" + bytes([constant("blockActionKindOffset"), 1])
    position = b"\xF3\x0F\x2A\x46" + bytes([constant("blockActionPositionOffset")])
    player = b"\xF3\x0F\x10\x93" + struct.pack("<I", constant("playerPositionOffset"))
    if at_rva(inputs, len(kind)) != kind or at_rva(inputs + 17, len(position)) != position or at_rva(inputs + 6, len(player)) != player:
        raise ValueError("unexpected Player or ItemUseInventoryTransaction input to the distance check")
    # sqrtss xmm0,xmm3; comiss xmm0,xmm4. These are the two saved XMM values the bridge reads.
    compare = b"\xF3\x0F\x51" + bytes([0xC0 + constant("blockActionDistanceRegister")])
    compare += b"\x0F\x2F" + bytes([0xC0 + constant("blockActionLimitRegister")])
    if at_rva(targets["blockActionDistanceLimit"], len(compare)) != compare:
        raise ValueError("unexpected registers for the block-action distance comparison")
    stock = targets["blockActionStockRange"]
    limits = []
    for displacement in (8, 18):
        address, = struct.unpack("<I", at_rva(stock + displacement, 4))
        value, = struct.unpack("<f", at_rva(address - image_base, 4))
        limits.append(value)
    if limits != [12.5, 7.5]:
        raise ValueError(f"unexpected stock block-action caps: {limits}")
    print("Build Reach local block-action validator, input registers and 12.5/7.5 stock caps verified")

    gamma_offset = constant("lightDataGammaOffset")
    store = b"\x8B\x06\xF3\x0F\x11\x40" + bytes([gamma_offset])
    for table, builder, call in (("baseLightBuilderVtable", "buildBaseLightData", "baseLightGammaStore"),
                                 ("netherLightBuilderVtable", "buildNetherLightData", "netherLightGammaStore")):
        if vtable_target(table, "lightDataBuilderSlot") != targets[builder]:
            raise ValueError(f"{table} does not point to {builder}")
        address = targets[call]
        if direct_call_target(address) != constant("optionsGetGamma") or at_rva(address + 5, len(store)) != store:
            raise ValueError(f"{builder} does not store the native gamma in the expected field")
        print(f"{builder}: vtable slot and gamma store at BaseLightData+{gamma_offset:#x} verified")

    if vtable_target("overworldDimensionVtable", "overworldFogSlot") != targets["overworldFogColor"]:
        raise ValueError("unexpected Overworld fog virtual slot")
    dimension_store = b"\x89\x46" + bytes([constant("dimensionLevelOffset")])
    skylight_store = b"\x8B\x06\xF3\x0F\x11\x40" + bytes([constant("lightDataSkylightOffset")])
    if (at_rva(targets["dimensionLevelStore"] + 3, len(dimension_store)) != dimension_store or
            at_rva(targets["dimensionClockLevelLoad"] + 9, 3) != b"\x8B\x7B" + bytes([constant("dimensionLevelOffset")]) or
            at_rva(targets["baseLightSkylightStore"] + 5, len(skylight_store)) != skylight_store):
        raise ValueError("unexpected local Dimension or lightmap skylight field")
    print("NightMode/RainbowSky: Overworld fog slot, Dimension level and lightmap skylight verified")

    camera_disp = bytes([-constant("cameraClientFrameOffset") & 0xFF])
    camera_call = targets["cameraFovCall"] + 26
    fov = constant("rendererGetFov")
    if (at_rva(targets["cameraClientStore"] + 13, 3) != b"\x89\x7D" + camera_disp or
            at_rva(targets["cameraFovCall"], 3) != b"\x8B\x4D" + camera_disp or
            direct_call_target(camera_call) != fov or direct_call_target(constant("handFovCall")) != fov or
            camera_call + 5 != targets["cameraFovResult"]):
        raise ValueError("unexpected ClientInstance frame slot or separate world/hand FOV call sites")
    radians_va, = struct.unpack("<I", at_rva(targets["cameraFovResult"] + 4, 4))
    radians, = struct.unpack("<f", at_rva(radians_va - image_base, 4))
    if abs(radians - 0.0174532925) > 1e-8:
        raise ValueError("camera bridge does not precede the degrees-to-radians conversion")
    print("Zoom: camera ClientInstance field and XMM0 FOV result precede the radians conversion; hand path is separate")

    timer_advance = constant("advanceTimer")
    for name, offsets in (("clientTimerCalls", (25, 44)), ("serverTimerCalls", (9, 20))):
        if any(direct_call_target(targets[name] + offset) != timer_advance for offset in offsets):
            raise ValueError(f"{name} does not advance both native timers")
    game_timer = bytes([constant("minecraftTimerOffset")])
    server_timer = bytes([constant("serverTimerOffset")])
    if (at_rva(targets["serverTimerCalls"], 3) != b"\x8B\x4F" + server_timer or
            at_rva(targets["getClientLevel"], 3) != b"\x8B\x41" + bytes([constant("clientMinecraftOffset")]) or
            at_rva(targets["minecraftTimerStore"] + 13, 3) != b"\x89\x47" + game_timer or
            at_rva(targets["clientTimerUse"] + 17, 3) != b"\x8B\x40" + game_timer or
            at_rva(timer_advance, 7) != b"\x55\x8B\xEC\x51\x56\x8B\xF1" or
            at_rva(targets["timerTickInput"] + 9, 4) != b"\xF3\x0F\x59\x0E" or
            targets["timerTickInput"] + 13 != targets["timerTickRemainder"]):
        raise ValueError("unexpected Timer owner, ESI register or scaled XMM1 tick input")
    print("Timer: Minecraft timer fields and shared client/host elapsed-tick calculation verified")

    server_load = b"\x8B\x40" + bytes([constant("serverMinecraftOffset")])
    handle_load = b"\x8B\x48" + bytes([constant("minecraftLevelHandleOffset")])
    level_load = b"\x8B\x49" + bytes([constant("levelHandleLevelOffset")])
    level_chain = server_load + handle_load + b"\x85\xC9\x74\x05" + level_load
    if at_rva(targets["serverLevelIndirection"] + 3, len(level_chain)) != level_chain:
        raise ValueError("unexpected ServerInstance -> Minecraft -> ServerLevel layout")

    storage_use = targets["serverLevelStorageUse"]
    snapshot = targets["dbStorageSnapshot"]
    path_read = targets["dbStoragePathRead"]
    path_offset = constant("dbStoragePathOffset")
    db_name = b".?AVDBStorage@@\x00"
    if (vtable_target("serverLevelVtable", "serverLevelStorageSlot") != storage_use or
            at_rva(storage_use + 0x12, 6) != b"\x8B\x8E" + struct.pack("<I", constant("serverLevelStorageOffset")) or
            at_rva(rtti_locator("dbStorageVtable")[3] - image_base + 8, len(db_name)) != db_name or
            vtable_target("dbStorageVtable", "dbStorageSnapshotSlot") != snapshot or path_read != snapshot + 0xE0 or
            at_rva(path_read, 3) != b"\x8D\x4E" + bytes([path_offset]) or
            at_rva(path_read + 0x15, 7) != b"\x83\xBE" + struct.pack("<I", path_offset + 20) + b"\x10" or
            at_rva(path_read + 0x32, 6) != b"\xFF\xB6" + struct.pack("<I", path_offset + 16)):
        raise ValueError("Waypoints: unexpected ServerLevel storage or DBStorage path layout")
    print("Waypoints: integrated ServerLevel storage and native save path string verified")

    item_slots = (
        ("serverPlayerVtable", "serverTickSlot", "serverPlayerTick"),
        ("serverPlayerVtable", "creativePlayerSlot", "isCreativePlayer"),
        ("serverPlayerVtable", "commandPermissionSlot", "getCommandPermission"),
        ("serverPlayerVtable", "syncInventorySlot", "syncPlayerInventory"),
        ("inventoryVtable", "getInventoryItemSlot", "getInventoryItem"),
        ("inventoryVtable", "setInventoryItemSlot", "setInventoryItem"),
        ("inventoryVtable", "getInventorySizeSlot", "getInventorySize"),
        ("itemStackVtable", 0, "stackDestroy"),
        ("compoundTagVtable", "tagLoadSlot", "loadCompoundTag"),
        ("compoundTagVtable", "tagWriteSlot", "writeCompoundTag"),
        ("stringByteInputVtable", "stringByteRawSlot", "stringByteRead"),
        ("stringByteOutputVtable", "stringByteRawSlot", "stringByteWrite"),
    )
    for table, slot, name in item_slots:
        if vtable_target(table, slot) != targets[name]:
            raise ValueError(f"{table} does not point to {name}")
    print("Item NBT: local ServerLevel chain and native inventory/tag virtual slots verified")

    hit = targets["makeEntityHit"]
    kind = constant("hitTypeOffset") - constant("levelBlockHitOffset")
    actor = constant("hitActorOffset") - constant("levelBlockHitOffset")
    if (at_rva(hit + 41, 7) != b"\xC7\x41" + bytes([kind]) + struct.pack("<I", 1) or
            at_rva(hit + 91, 3) != b"\x89\x41" + bytes([actor]) or
            any(vtable_target(table, "actorSaveSlot") != targets["actorSaveNbt"] for table in ("actorVtable", "pigVtable"))):
        raise ValueError("unexpected entity HitResult layout or Actor::save slot")
    print("Mob NBT: entity hit kind, Actor pointer, and pig/base Actor::save virtual slot verified")

    world_slots = (
        ("gameModeVtable", "gameModeStartMiningSlot", "gameModeStartMining"),
        ("survivalModeVtable", "gameModeStartMiningSlot", "survivalStartMining"),
        ("gameModeVtable", "gameModeBuildSlot", "gameModeBuild"),
        ("survivalModeVtable", "gameModeBuildSlot", "survivalBuild"),
        ("gameModeVtable", "gameModeContinueMiningSlot", "gameModeContinueMining"),
        ("survivalModeVtable", "gameModeContinueMiningSlot", "gameModeContinueMining"),
        ("localPlayerVtable", "creativePlayerSlot", "isCreativePlayer"),
        ("localPlayerVtable", "actorSetMotionSlot", "actorSetMotion"),
        ("blockLegacyVtable", "blockMayReplaceSlot", "baseBlockMayReplace"),
        ("airBlockVtable", "blockMayReplaceSlot", "baseBlockMayReplace"),
    )
    for table, slot, name in world_slots:
        if vtable_target(table, slot) != targets[name]:
            raise ValueError(f"{table} does not point to {name}")
    if (direct_call_target(targets["survivalStartMining"] + 0x30) != targets["gameModeStartMining"] or
            direct_jump_target(targets["survivalBuild"] + 0x1C) != targets["gameModeBuild"] or
            at_rva(targets["gameModeOwner"] + 9, 3) != b"\x89\x41" + bytes([constant("gameModePlayerOffset")]) or
            at_rva(targets["playerGameModeSlotStore"], 6) != b"\x8D\x87" + struct.pack("<I", constant("playerGameModeOffset"))):
        raise ValueError("unexpected player/GameMode ownership or SurvivalMode wrapper")
    for i in range(3):
        if at_rva(targets["actorSetMotion"] + 8 + 9 * i, 6) != b"\x89\x81" + struct.pack("<I", constant("playerMotionOffset") + 4 * i):
            raise ValueError("unexpected Actor motion field")
    print("World: GameMode ownership, native build/mining slots, and all three Actor motion stores verified")

    material_load = b"\x8B\x81" + struct.pack("<I", constant("blockMaterialOffset"))
    if (direct_call_target(targets["regionGetBlock"] + 0x34) != targets["regionLoadedChunk"] or
            at_rva(targets["regionGetBlock"] + 0x14, 4) != b"\x0F\xBF\x41" + bytes([constant("blockSourceHeightOffset")]) or
            direct_call_target(targets["blockPlacementTarget"] + 0x15) != targets["regionGetBlock"] or
            at_rva(targets["blockPlacementTarget"] + 0x38, 6) != b"\x8B\x80" + struct.pack("<I", constant("blockMayReplaceSlot") * 4) or
            at_rva(targets["blockSolidMaterial"], 10) != material_load + b"\x80\x78" + bytes([constant("materialBlocksMotionOffset"), 0]) or
            at_rva(targets["blockUseLiquidTest"] + 5, 9) != material_load + b"\x8A\x40" + bytes([constant("materialLiquidOffset")])):
        raise ValueError("unexpected chunk, block replaceability, or material fields")
    progress = b"\xF3\x0F\x58\x4F" + bytes([constant("gameModeMiningProgressOffset")])
    if (direct_call_target(targets["miningRateCall"]) != targets["blockHardnessRead"] or
            at_rva(targets["blockHardnessRead"] + 30, 7) != b"\x0F\x2F\x80" + struct.pack("<I", constant("blockLegacyHardnessOffset")) or
            targets["miningRateCall"] + 24 != targets["miningProgressAdd"] or
            at_rva(targets["miningProgressAdd"], len(progress)) != progress):
        raise ValueError("unexpected block hardness or XMM1/EDI mining progress input")
    print("World: loaded-chunk path, placement target, material and native mining progress verified")
    if (direct_call_target(targets["regionLoadedChunk"] + 0x6C) != targets["constructionAvailableChunk"] or
            at_rva(targets["constructionDimensionSource"] + 5, 6) != b"\x8B\xB2" + struct.pack("<I", constant("constructionDimensionSourceOffset")) or
            at_rva(targets["constructionDimensionIdRead"], 6) != b"\x8B\x87" + struct.pack("<I", constant("constructionDimensionIdOffset")) or
            at_rva(0x01517AC8, 3) != b"\xC2\x08\x00" or
            at_rva(targets["constructionChunkStateCheck"] + 7, 5) !=
            bytes((0x8A, 0x40, constant("constructionChunkStateOffset"), 0x3C, constant("constructionReadyChunkState")))):
        raise ValueError("AutoBuilder: unexpected dimension ChunkSource, ready state, or native reference return")
    print("AutoBuilder: verified the dimension-owned ChunkSource and LevelChunk reference ABI")

    hotbar_store = targets["selectHotbarStore"]
    if (direct_call_target(targets["selectHotbarButton"] + 11) != targets["selectHotbar"] or
            at_rva(hotbar_store + 10, 6) != b"\x8B\x80" + struct.pack("<I", constant("playerInventoryOffset")) or
            at_rva(hotbar_store + 21, 3) != b"\x89\x48" + bytes([constant("selectedSlotOffset")])):
        raise ValueError("unexpected native hotbar callback or selected inventory field")
    print("Scaffold Spoof: button.slot1 invokes the native 1-based hotbar selector")

    visual_slots = (
        ("actorVtable", "actorNameSlot", "actorVisualName"),
        ("actorVtable", "actorInvisibleSlot", "actorVisualInvisible"),
        ("localPlayerVtable", "actorAliveSlot", "mobVisualAlive"),
        ("localPlayerVtable", "actorArmorSlot", "actorVisualArmor"),
        ("overworldDimensionVtable", "overworldTimeSlot", "overworldTime"),
    )
    for table, slot, name in visual_slots:
        if vtable_target(table, slot) != targets[name]:
            raise ValueError(f"{table} does not point to {name}")
    if (direct_call_target(targets["pickActorSpanCall"] + 56) != targets["regionActorSpan"] or
            at_rva(targets["regionActorSpan"] + 0x489, 3) != b"\xC2\x14\x00" or
            at_rva(targets["actorVisualArmor"] + 3, 6) != b"\x8B\x89" + struct.pack("<I", constant("actorArmorContainerOffset")) or
            at_rva(targets["actorVisualBounds"] + 2, 6) != b"\x8D\x81" + struct.pack("<I", constant("actorBoundsOffset")) or
            at_rva(targets["blockVisualNameStore"], 4) != b"\x0F\x11\x46" + bytes([constant("blockVisualNameOffset")])):
        raise ValueError("unexpected actor span ABI, bounds, armor or block name layout")
    print("Visual: native actor query, names, armor, block identifiers and client time slot verified")

    if (direct_call_target(targets["localCameraSyncCall"] + 14) != targets["localCameraSync"] or
            direct_call_target(targets["localCameraSync"] + 0x4F) != targets["cameraEuler"] or
            at_rva(targets["cameraEuler"] + 0x28, 8) != b"\xF3\x0F\x10\xAE" + struct.pack("<I", constant("cameraQuaternionOffset")) or
            at_rva(targets["cameraFovCall"] + 5, 6) != b"\x8B\x80" + struct.pack("<I", constant("clientLevelRendererSlot") * 4) or
            at_rva(targets["cameraFovCall"] + 20, 6) != b"\x8D\x88" + struct.pack("<I", constant("levelRendererPlayerOffset"))):
        raise ValueError("unexpected camera sync, quaternion or camera origin source")
    print("Visual: camera-to-player sync, quaternion slot and LevelRendererPlayer FOV path verified")

    common_move_slots = (
        ("actorSetMotionSlot", "actorSetMotion"), ("mobJumpPowerSlot", "mobJumpPower"),
        ("mobLadderSlot", "mobAscendLadder"),
    )
    local_move_slots = common_move_slots + (
        ("localPlayerTickSlot", "localPlayerTick"), ("actorMoveSlot", "localActorMove"),
        ("actorSetPositionSlot", "setLocalPlayerPosition"), ("actorWaterSlot", "actorInWater"),
        ("actorLavaSlot", "actorInLava"), ("playerSleepingSlot", "playerSleeping"),
        ("actorSneakingSlot", "actorSneaking"), ("actorSetSneakingSlot", "localSetSneaking"),
        ("mobSprintingSlot", "mobSprinting"), ("mobSetSprintingSlot", "localSetSprinting"),
        ("playerGroundJumpSlot", "localJumpFromGround"), ("playerItemUseSlot", "playerItemUseTime"),
        ("actorFallDamageSlot", "localCauseFallDamage"), ("mobKnockbackSlot", "mobKnockback"),
    )
    server_move_slots = common_move_slots + (
        ("actorMoveSlot", "playerActorMove"), ("actorFallDamageSlot", "mobCauseFallDamage"),
        ("mobKnockbackSlot", "serverKnockback"),
    )
    for table, slots in (("localPlayerVtable", local_move_slots), ("serverPlayerVtable", server_move_slots),
                         ("actorVtable", (("actorMoveSlot", "actorMove"),)),
                         ("webBlockVtable", (("webEntityInsideSlot", "webEntityInside"),))):
        for slot, name in slots:
            if vtable_target(table, slot) != targets[name]:
                raise ValueError(f"Movement: {table} does not point to {name}")

    if (targets["localActorMove"] + 0x93 != targets["localMoveCall"] or
            targets["playerActorMove"] + 0xB != targets["serverMoveCall"] or
            direct_call_target(targets["localMoveCall"]) != targets["actorMove"] or
            direct_call_target(targets["serverMoveCall"]) != targets["actorMove"] or
            targets["serverKnockback"] + 0x6B != targets["serverKnockbackCall"] or
            direct_call_target(targets["serverKnockbackCall"]) != targets["mobKnockback"] or
            at_rva(targets["serverKnockbackCall"] + 11, 8) != b"\xF3\x0F\x7E\x86" + struct.pack("<I", constant("playerMotionOffset"))):
        raise ValueError("Movement: unexpected native move callers or server knockback velocity handoff")

    movement_returns = (
        ("actorMove", 0x1669, 4), ("localActorMove", 0xDF, 4), ("playerActorMove", 0x36, 4),
        ("setLocalPlayerPosition", 0x53, 4), ("localSetSneaking", 0xDC, 4), ("localSetSprinting", 0xA3, 4),
        ("localJumpFromGround", 0x48, 0), ("mobAscendLadder", 0xA, 0),
        ("localCauseFallDamage", 0x2AB, 4), ("mobCauseFallDamage", 0x1A4, 4),
        ("mobKnockback", 0x18E, 0x1C), ("serverKnockback", 0x130, 0x1C), ("webEntityInside", 0x50, 0xC),
    )
    for method, offset, stack_bytes in movement_returns:
        instruction = b"\xC2" + struct.pack("<H", stack_bytes) if stack_bytes else b"\xC3"
        if at_rva(targets[method] + offset, len(instruction)) != instruction:
            raise ValueError(f"Movement: unexpected stack cleanup for {method}")
    jump_motion = targets["mobJumpMotion"]
    motion_y = struct.pack("<I", constant("playerMotionOffset") + 4)
    if (at_rva(jump_motion, 12) != b"\x8B\x80" + struct.pack("<I", constant("mobJumpPowerSlot") * 4) + b"\xFF\xD0\xD8\x4C\x24\x10" or
            at_rva(jump_motion + 23, 4) != b"\xD9\x5C\x24\x14" or
            at_rva(jump_motion + 33, 8) != b"\xF3\x0F\x11\x8F" + motion_y or
            at_rva(targets["mobAscendLadder"], 10) != b"\xC7\x81" + motion_y + struct.pack("<f", 0.2)):
        raise ValueError("Movement: jump power is not an x87 result or vertical motion layout differs")
    if (at_rva(targets["actorOnGroundWrite"] + 6, 6) != b"\x88\x8F" + struct.pack("<I", constant("actorOnGroundOffset")) or
            at_rva(targets["actorStepHeightRead"], 8) != b"\xF3\x0F\x10\x87" + struct.pack("<I", constant("actorStepHeightOffset")) or
            at_rva(targets["actorFallDistanceClear"], 10) != b"\xC7\x86" + struct.pack("<II", constant("actorFallDistanceOffset"), 0) or
            at_rva(targets["setLocalPlayerPosition"] + 0x31, 6) != b"\x8B\x86" + struct.pack("<I", constant("actorLevelOffset"))):
        raise ValueError("Movement: Actor ground, step, fall-distance or Level field differs")
    branch = targets["actorCollisionBranch"]
    flag = targets["actorCollisionFlag"]
    pos = struct.pack("<I", constant("playerPositionOffset"))
    if (b"\x8B\xF9\x89\xBD\x20\xFF\xFF\xFF" not in at_rva(targets["actorMove"], 64) or
            at_rva(flag, 10) != b"\x6A\x2F\x8D\x8F\x18\x01\x00\x00\x6A\x00" or
            direct_call_target(flag + 10) != 0x010D57E0 or flag + 15 != branch or
            at_rva(branch, 4) != b"\x84\xC0\x75\x73" or at_rva(branch + 0x5A, 8) != b"\xF3\x0F\x11\x9F" + pos or
            direct_jump_target(branch + 0x72) != 0x010BC03F or at_rva(branch + 4 + 0x73, 8) != b"\xF3\x0F\x10\xA7" + pos):
        raise ValueError("Movement: collision flag must be AL with Actor in EDI and zero taking the direct-move path")
    print("Movement: local/host virtuals, x86 stack cleanup, native physics fields, x87 jump and AL/EDI collision branch verified")

    screen_effect = targets["fullScreenEffectRender"]
    overlay_draw = targets["insideBlockOverlayDraw"]
    overlay_done = targets["insideBlockOverlayDone"]
    if (direct_call_target(targets["fullScreenEffectCall"] + 0x17) != screen_effect or
            at_rva(screen_effect, 3) != b"\x55\x8B\xEC" or
            at_rva(screen_effect + 0x32, 3) != b"\x8B\x7D" + bytes((constant("insideBlockOverlayActorOffset"),)) or
            at_rva(screen_effect + 0x48, 6) != b"\x8B\x87" + struct.pack("<I", constant("playerRegionOffset")) or
            at_rva(overlay_draw - 4, 4) != b"\x84\xC0\x74" + struct.pack("<b", overlay_done - overlay_draw) or
            direct_call_target(overlay_draw + 0x25) != 0x009590C0 or overlay_draw + 0x2A != overlay_done or
            at_rva(0x00959135, 12) != bytes.fromhex("B8 A0 02 00 00 75 05 B8 98 02 00 00") or
            at_rva(0x00959191, 3) != at_rva(overlay_done + 0x1A, 3) or at_rva(0x00959191, 3) != b"\xC2\x10\x00"):
        raise ValueError("Spectator: unexpected fullscreen renderer argument, inside-block draw, or no-draw exit")
    print("Spectator: verified the fullscreen renderer's actor argument and separate inside-block draw path")

    fill = targets["modFillCheck"]
    ticking = targets["modTickingCheck"]
    nether = targets["modNetherHeight"]
    if (vtable_target("modFillVtable", 1) != constant("modFillExecute") or
            fill + 12 + struct.unpack("<i", at_rva(fill + 8, 4))[0] != targets["modFillContinue"] or
            vtable_target("modPlayerOriginTable", 5) != 0x008C1A00 or at_rva(0x008C1A00, 4) != b"\x8B\x41\x20\xC3" or
            vtable_target("modServerOriginTable", 5) != 0x00E13AC0 or at_rva(0x00E13AC0, 4) != b"\x8B\x41\x18\xC3" or
            vtable_target("modVirtualOriginTable", 5) != 0x00F7E480 or at_rva(0x00F7E480, 8) != b"\x8B\x49\x24\x8B\x01\xFF\x60\x14" or
            ticking + 0x1F != constant("modTickingContinue") or at_rva(ticking + 0x17, 1) != b"\x07" or
            at_rva(targets["modPistonCheck"] + 5, 4) != b"\x5F\x5E\xB0\x01" or
            at_rva(targets["modPistonPlanCheck"] + 6, 3) != b"\x5F\x5E\x5B" or
            at_rva(targets["modRegionDimension"] + 6, 3) != b"\x89\x57" + bytes((constant("modBlockSourceDimension"),)) or
            at_rva(nether + 5, 4) != b"\x56\xFF\x75\x08" or direct_call_target(nether + 9) != 0x01543DF0):
        raise ValueError("ModManager: unexpected command owner, movement frame or native limit continuation")
    print("ModManager: native /fill, /tickingarea, piston and Nether argument frames verified")

    for table, typename in (("modPistonActorVtable", b"PistonBlockActor"),
                            ("modPistonRendererVtable", b"PistonBlockActorRenderer"),
                            ("modMovingActorVtable", b"MovingBlockActor"),
                            ("modMovingRendererVtable", b"MovingBlockActorRenderer"),
                            ("modLiquidVtable", b"LiquidBlockDynamic")):
        name = b".?AV" + typename + b"@@\0"
        locator = rtti_locator(table)
        if locator[1] != 0 or at_rva(locator[3] - image_base + 8, len(name)) != name:
            raise ValueError(f"ModManager: unexpected primary RTTI for {table}")

    piston_render = constant("modPistonRenderer")
    moving_render = constant("modMovingRenderer")
    progress = targets["modPistonRenderProgress"]
    moving_call = targets["modMovingRenderOffsetCall"]
    clamp, = struct.unpack("<I", at_rva(progress + 4, 4))
    if (vtable_target("modPistonRendererVtable", 2) != piston_render or
            vtable_target("modMovingRendererVtable", 2) != moving_render or
            at_rva(piston_render + 0x36, 3) != b"\x8B\x75\x0C" or
            at_rva(moving_render + 0x36, 3) != b"\x8B\x7D\x0C" or
            at_rva(0x00932683, 11) != bytes.fromhex("8B 55 BC F3 0F 10 A2 B4 00 00 00") or
            at_rva(clamp - image_base, 4) != struct.pack("<f", 1.0) or
            at_rva(progress + 8, 4) != b"\xF3\x0F\x59\xE1" or
            targets["modMovingRenderOffsetArgs"] + 0x17 != moving_call or
            direct_call_target(moving_call) != constant("modMovingOffset") or
            at_rva(targets["modMovingOffsetReturn"] + 0x1F, 3) != b"\xC2\x08\x00"):
        raise ValueError("ModManager: unexpected piston interpolation frame or moving-block render offset ABI")
    print("ModManager: both piston and moving-block render paths verified")

    spread_frame = targets["modLiquidSpreadFrame"]
    spread_tail = targets["modLiquidSpreadCall"]
    spread_depth = targets["modLiquidSpreadDepth"]
    liquid_tick = constant("modLiquidTick")
    if (vtable_target("modLiquidVtable", 1) != liquid_tick or direct_call_target(liquid_tick + 0xE) != 0x01465200 or
            not all(direct_call_target(call) == spread_frame for call in (0x014658AE, 0x014658D9, 0x01465903, 0x0146592D)) or
            direct_call_target(spread_frame + 0x19) != 0x01465A10 or
            spread_frame + 0x26 + struct.unpack("<i", at_rva(spread_frame + 0x22, 4))[0] != spread_tail + 0x10 or
            direct_call_target(spread_tail + 0xB) != spread_depth or
            direct_call_target(spread_depth + 0x1A) != 0x0099E9D0 or
            direct_call_target(spread_depth + 0x34) != 0x0150B290 or
            direct_call_target(spread_depth + 0x95) != 0x01509870):
        raise ValueError("ModManager: unexpected liquid tick, spread eligibility, depth selection or native update")
    print("ModManager: native liquid depth, spread permission and scheduled update verified")

    max_players = targets["modMaxPlayersCheck"]
    sponge = targets["modSpongeFrame"]
    if (vtable_target("modMaxPlayersTable", 1) != constant("modMaxPlayersExecute") or
            direct_call_target(targets["modMaxPlayersCall"]) != constant("modMaxPlayersSetter") or
            at_rva(max_players - 5, 5) != b"\x8B\x4D\x08\x33\xF6" or
            max_players + 22 != constant("modMaxPlayersContinue") or
            at_rva(sponge, 3) != b"\x8B\x7B\x08" or direct_call_target(0x014CAE1A) != 0x014CAE90 or
            tuple(at_rva(targets[key] + n, 2) for key, n in
                  (("modSpongeDepth1", 9), ("modSpongeDepth2", 5), ("modSpongeDepth3", 5), ("modSpongeCount", 5))) !=
            (b"\x8D\x48", b"\x8D\x48", b"\x8D\x48", b"\x8B\x55")):
        raise ValueError("ModManager: max-player frame or sponge traversal continuation changed")
    print("ModManager: verified /setmaxplayers and all four sponge traversal checks")

    for table, slot, name in (("clientInstanceVtable", "clientTopScreenNameSlot", "clientTopScreenName"),
                               ("clientInstanceVtable", "clientMainSceneStackSlot", "clientMainSceneStack"),
                               ("clientInstanceVtable", "clientSceneStackSlot", "clientSceneStack"),
                               ("sceneStackVtable", "sceneStackTopSlot", "sceneStackTop")):
        if vtable_target(table, slot) != targets[name]:
            raise ValueError(f"InventoryMove: {table} does not point to {name}")
    top = targets["clientTopScreenName"]
    begin, end = (bytes([constant(name)]) for name in ("sceneStackBeginOffset", "sceneStackEndOffset"))
    if (at_rva(top + 15, 6) != b"\xFF\x90" + struct.pack("<I", constant("clientSceneStackSlot") * 4) or
            at_rva(top + 27, 6) != b"\xFF\x92" + struct.pack("<I", constant("clientMainSceneStackSlot") * 4) or
            at_rva(top + 33, 16) != bytes.fromhex("89 74 24 0C 8D 4C 24 08 8B 75 08 56 89 44 24 0C") or
            direct_call_target(top + 0x31) + 0x47 != targets["sceneStackPriority"] or
            at_rva(targets["sceneStackPriority"], 11) != b"\x8B\x42\x04\x8B\x48" + end + b"\x39\x48" + begin + b"\x74\x3A" or
            at_rva(targets["sceneStackTop"], 6) != b"\x8B\x41" + begin + b"\x3B\x41" + end):
        raise ValueError("InventoryMove: unexpected active SceneStack selection order or top layout")
    for table, store, name in (("craftingControllerVtable", "craftingControllerStore", b"CraftingScreenController"),
                                 ("chestControllerVtable", "chestControllerStore", b"ChestScreenController")):
        rtti_name = b".?AV" + name + b"@@\0"
        if (at_rva(targets[store], 6) != b"\xC7\x06" + struct.pack("<I", image_base + constant(table)) or
                at_rva(rtti_locator(table)[3] - image_base + 8, len(rtti_name)) != rtti_name):
            raise ValueError(f"InventoryMove: unexpected {table} constructor or RTTI")
    print("InventoryMove: top client-first scene stacks and native crafting/chest controller identities verified")

    player_slots = (
        ("gameModeVtable", "gameModeAttackSlot", "gameModeAttack"),
        ("survivalModeVtable", "gameModeAttackSlot", "survivalAttack"),
        ("localPlayerVtable", "mobAttackAnimationSlot", "mobAttackAnimation"),
        ("localPlayerVtable", "commandPermissionSlot", "getCommandPermission"),
        ("remotePlayerVtable", "actorNameSlot", "actorVisualName"),
        ("serverPlayerVtable", "actorArmorSlot", "actorVisualArmor"),
        ("serverPlayerVtable", "setArmorSlot", "serverSetArmor"),
        ("serverPlayerVtable", "setOffhandSlot", "serverSetOffhand"),
        ("serverPlayerVtable", "equippedTotemSlot", "playerEquippedTotem"),
        ("serverPlayerVtable", "playerDropStackSlot", "playerDropStack"),
        ("handContainerVtable", "getInventoryItemSlot", "handContainerGetStack"),
    )
    for table, slot, name in player_slots:
        if vtable_target(table, slot) != targets[name]:
            raise ValueError(f"Player: {table} does not point to {name}")
    for name, ret, stack_bytes in (("gameModeAttack", 0x132, 4), ("mobAttackAnimation", 0x45, 4),
                                    ("playerStartItemUse", 0xB7, 8), ("serverSetArmor", 0x1D, 8),
                                    ("serverSetOffhand", 0xA6, 4), ("handContainerGetStack", 0x3A, 4),
                                    ("playerDropStack", 0x150, 8), ("stackCopy", 0x6C, 4), ("stackCanMerge", 0xCA, 4)):
        if at_rva(targets[name] + ret, 3) != b"\xC2" + struct.pack("<H", stack_bytes):
            raise ValueError(f"Player: unexpected native return ABI for {name}")

    timer = struct.pack("<I", constant("playerItemUseTimerOffset"))
    swing = targets["mobAttackAnimation"]
    if (direct_jump_target(targets["survivalAttack"] + 0x1C) != targets["gameModeAttack"] or
            at_rva(swing + 0x39, 9) != bytes.fromhex("D9 45 FC D8 4D 08 D8 45 F8") or
            at_rva(targets["playerItemUseTime"], 7) != b"\x8B\x81" + timer + b"\xC3" or
            at_rva(targets["playerItemUseStore"] - 3, 9) != b"\x8B\x45\x0C\x89\x86" + timer):
        raise ValueError("Player: unexpected attack fallback, x87 animation or item-use timer argument")

    armor = targets["armorItemConstructor"]
    hand = struct.pack("<I", constant("actorHandContainerOffset"))
    if (at_rva(armor + 29, 6) != b"\x89\x86" + struct.pack("<I", constant("armorItemSlotOffset")) or
            at_rva(armor + 52, 6) != b"\x89\x86" + struct.pack("<I", constant("armorItemDefenseOffset")) or
            at_rva(armor + 35, 6) != b"\xC7\x06" + struct.pack("<I", image_base + constant("armorItemVtable")) or
            at_rva(targets["actorHandsStore"], 6) != b"\x8D\x8F" + hand or
            direct_call_target(targets["actorHandsStore"] + 10) != 0x010D3810 or direct_call_target(0x010D38BA) != 0x01663420 or
            at_rva(targets["playerEquippedTotem"] + 5, 13) != b"\x6A\x01\x8B\x8F" + hand + b"\x8B\x01\xFF\x50\x14" or
            at_rva(targets["handContainerConstructorStore"], 6) != b"\xC7\x06" + struct.pack("<I", image_base + constant("handContainerVtable"))):
        raise ValueError("Player: unexpected ArmorItem or native offhand layout")

    copy = targets["stackCopy"]
    if (direct_call_target(copy + 0x2E) != 0x013390C0 or direct_call_target(copy + 0x55) != 0x012CB3A0 or
            at_rva(copy + 0x3D, 6) != b"\xC7\x07" + struct.pack("<I", image_base + constant("itemStackVtable")) or
            at_rva(targets["playerSelectedItem"] + 24, 5) != b"\xB8" + struct.pack("<I", image_base + constant("nativeEmptyStack")) or
            at_rva(targets["stackCanMerge"] + 0x75, 3) != b"\x8B\x47" + bytes([constant("stackUserTagOffset")]) or
            at_rva(targets["chestBlockConstructorStore"], 6) != b"\xC7\x06" + struct.pack("<I", image_base + constant("chestBlockVtable"))):
        raise ValueError("Player: unexpected stack copy, empty-stack singleton, or chest block layout")
    print("Player: native attack/animation, item use, armor and offhand layouts, stack operations and chest identity verified")

    if (targets["webActorTypeCall"] != targets["webEntityInside"] + 11 or
            at_rva(targets["webActorTypeCall"], 6) != b"\xFF\x90" + struct.pack("<I", 4 * constant("actorTypeSlot")) or
            at_rva(targets["playScreenSolidRayCall"] + 0x1C, 2) != b"\x6A" + bytes([constant("hitResultSize")]) or
            at_rva(targets["makeEntityHit"] + 0x95, 3) != b"\xC2\x10\x00"):
        raise ValueError("Combat: unexpected actor type slot or entity hit-result ABI")
    swing = targets["localPlayerSwing"]
    if (vtable_target("localPlayerVtable", "localPlayerSwingSlot") != swing or
            at_rva(swing + 0x4C, 17) != b"\xC7\x86\x78\x05\x00\x00\xFF\xFF\xFF\xFF\xC6\x86\x74\x05\x00\x00\x01" or
            at_rva(swing + 0x12E, 1) != b"\xC3"):
        raise ValueError("Combat: unexpected LocalPlayer swing slot, animation fields or return ABI")
    print("Combat: native entity type and hit result, and local arm swing verified")

    remaining = (
        ("localPlayerVtable", "actorNameSlot", "actorVisualName"),
        ("localPlayerVtable", "playerItemUseSlot", "playerItemUseTime"),
        ("chestControllerVtable", "chestStackSlot", "chestStackRead"),
        ("chestControllerVtable", "chestCanInteractSlot", "chestCanInteract"),
        ("chestControllerVtable", "chestLeaveSlot", "chestLeave"),
        ("chestManagerVtable", "chestManagerStackSlot", "chestManagerStack"),
        ("levelContainerModelVtable", "containerModelStackSlot", "containerModelStack"),
        ("localPlayerVtable", "playerImmobileSlot", "playerImmobile"),
        ("paintingRendererVtable", "paintingRenderSlot", "paintingRender"),
        ("flyingItemRendererVtable", "flyingItemRenderSlot", "flyingItemRender"),
    )
    for table, slot, name in remaining:
        if vtable_target(table, slot) != targets[name]:
            raise ValueError(f"Additional port: {table} does not point to {name}")
    callback = targets["chestAutoPlaceCallback"]
    auto_place = targets["chestAutoPlace"]
    read = targets["chestStackRead"]
    if (direct_call_target(callback + 19) != targets["chestAutoPlace"] or
            at_rva(callback + 14, 5) != b"\x68\xFF\xFF\xFF\x7F" or
            at_rva(auto_place + 0x3E, 10) != b"\x8B\x80" + struct.pack("<I", 4 * constant("chestCanInteractSlot")) + b"\xFF\xD0\x84\xC0" or
            at_rva(auto_place + 0x2A3, 3) != b"\xC2\x0C\x00" or
            at_rva(read + 0x8A, 3) != b"\xC2\x08\x00" or
            at_rva(read + 0x39, 6) != b"\x8B\xB9" + struct.pack("<I", constant("chestManagerOffset")) or
            at_rva(targets["chestLeave"], 8) != b"\xC6\x81" + struct.pack("<I", constant("chestLeaveRequestedOffset")) + b"\x01\xC3"):
        raise ValueError("ChestStealer: unexpected native quick-move, stack getter or container manager ABI")
    print("ChestStealer: chest slot lookup, bounds-checked model, native quick-move and leave-screen bindings verified")

    lerp = targets["flyingItemElapsed"]
    constant_address, = struct.unpack("<I", at_rva(lerp + 3, 4))
    duration, = struct.unpack("<f", at_rva(constant_address - image_base, 4))
    if at_rva(lerp - 4, 7) != b"\x66\x0F\x5A\xC8\x0F\x2F\x0D" or abs(duration - .15) > 1e-6:
        raise ValueError("Vanilla+: unexpected animation age register or stock duration")
    if at_rva(targets["paintingRender"] + 0x1F7, 3) != b"\xC2\x08\x00":
        raise ValueError("NoPaintingCrash: unexpected render argument count")
    print("Misc: native immobility, painting rendering and flying-item interpolation verified")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path, help="path to a Minecraft Bedrock x86 executable")
    args = parser.parse_args()
    try:
        verify(args.exe)
    except (ValueError, OSError, struct.error) as error:
        parser.exit(1, f"{error}\n")
