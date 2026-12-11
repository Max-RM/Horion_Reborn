#pragma once

// Legacy numeric block ids from classic .schematic files.
// Pocket uses Bedrock Edition ids. Alpha uses Java Edition ids (pre-1.13)
// and translates them to a Bedrock command name plus Bedrock data value.

const char* pocketBlockName(int blockId);

// Writes the Bedrock command name (no minecraft: prefix) and the data value
// that should be passed to /setblock or /fill. Returns false if the id is unmapped.
bool mapAlphaBlock(int blockId, int data, const char** name, int* outData);

bool isAirBlockId(int blockId);
bool isWaterBlockId(int blockId);
bool isLavaBlockId(int blockId);
bool isStructureVoidBlockId(int blockId);
