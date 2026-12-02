#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// Inflate a gzip member, a zlib wrapper, or return the buffer unchanged when it
// already looks like an uncompressed NBT compound (first byte 0x0A).
// Throws std::runtime_error on a truncated or corrupt stream.
// Uncompressed output is capped at kMaxUncompressedBytes.

std::vector<uint8_t> decompressContainer(const uint8_t* data, size_t size);

uint32_t crc32IEEE(const uint8_t* data, size_t size);

constexpr size_t kMaxUncompressedBytes = 1024ull * 1024ull * 1024ull;
