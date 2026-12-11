#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Big-endian NBT (Named Binary Tag) reader. Enough for classic schematic files
// and reusable for any uncompressed NBT compound. Throws std::runtime_error.

enum class NbtType : uint8_t {
    End = 0,
    Byte = 1,
    Short = 2,
    Int = 3,
    Long = 4,
    Float = 5,
    Double = 6,
    ByteArray = 7,
    String = 8,
    List = 9,
    Compound = 10,
    IntArray = 11,
    LongArray = 12
};

struct NbtTag {
    NbtType type = NbtType::End;
    std::string name;
    int64_t number = 0;
    double real = 0;
    std::string text;
    std::vector<uint8_t> bytes;
    std::vector<int32_t> ints;
    std::vector<int64_t> longs;
    std::vector<NbtTag> children;
    NbtType listType = NbtType::End;
};

NbtTag readNbt(const uint8_t* data, size_t size);

const NbtTag* nbtFind(const NbtTag& compound, const char* name);
int64_t nbtInt(const NbtTag& compound, const char* name, bool required);
const std::vector<uint8_t>* nbtBytes(const NbtTag& compound, const char* name, bool required);
const std::string* nbtString(const NbtTag& compound, const char* name);
