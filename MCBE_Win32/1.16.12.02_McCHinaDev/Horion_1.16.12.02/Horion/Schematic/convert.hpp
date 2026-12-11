#pragma once

#include "schematic.hpp"

#include <cstdint>
#include <string>
#include <vector>

struct ConvertOptions {
    bool relative = true;
    int64_t originX = 0;
    int64_t originY = 0;
    int64_t originZ = 0;
    bool optimize = true;
    bool includeAir = false;
    bool includeWater = true;
    // Sea pickle data 0–3 is waterlogged. On by default, those become the dry values 4–7.
    bool dryWaterlogged = true;
    bool includeLava = true;
    bool includeStructureVoid = false;
    bool leadingSlash = true;
    int maxCommands = 262144;
};

struct ConvertResult {
    std::string text;
    int commands = 0;
    int placed = 0;
    int skippedAir = 0;
    int skippedWater = 0;
    int skippedLava = 0;
    int skippedVoid = 0;
    int skippedUnmapped = 0;
    std::vector<int> unmappedIds;
};

// One command per line, separated by '\n', with a trailing newline when non-empty.
ConvertResult convertSchematic(const Schematic& schematic, const ConvertOptions& options);

std::string formatStatusRu(const Schematic& schematic, const ConvertResult& result, const ConvertOptions& options);
