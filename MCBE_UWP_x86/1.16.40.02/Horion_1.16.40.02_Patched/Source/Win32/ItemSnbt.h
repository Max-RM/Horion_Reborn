#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace BuildHelper::Win32 {

inline constexpr std::size_t itemSnbtLimit = 32768;
inline constexpr std::size_t itemNbtLimit = 65536;

enum class NbtExport { FullCompound, ItemUserTag };

// The native CompoundTag methods use little-endian NBT without a root name/type.
// Conversion and validation happen before any live inventory is touched.
std::optional<std::string> encodeItemSnbt(std::string_view text, std::string& error);
std::optional<std::string> decodeItemSnbt(std::string_view payload, std::string& error,
                                         NbtExport mode = NbtExport::FullCompound);

}  // namespace BuildHelper::Win32
