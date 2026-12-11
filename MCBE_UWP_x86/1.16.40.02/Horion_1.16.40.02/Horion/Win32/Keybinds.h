#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <string>

namespace Horion::Win32 {

enum KeyModifier : unsigned { Ctrl = 1, Shift = 2, Alt = 4 };
struct KeyChord { unsigned key = 0, mods = 0; };
using Keybinds = std::map<std::string, unsigned, std::less<>>;

inline unsigned normalizeKey(unsigned key) {
	if (key == 0xA0 || key == 0xA1) return 0x10;
	if (key == 0xA2 || key == 0xA3) return 0x11;
	if (key == 0xA4 || key == 0xA5) return 0x12;
	return key;
}

inline unsigned modifierKey(unsigned key) {
	switch (normalizeKey(key)) {
	case 0x10: return Shift;
	case 0x11: return Ctrl;
	case 0x12: return Alt;
	default: return 0;
	}
}

inline unsigned keyModifiers(const std::array<bool, 256>& keys) {
	return ((keys[0x11] || keys[0xA2] || keys[0xA3]) ? Ctrl : 0) |
	       ((keys[0x10] || keys[0xA0] || keys[0xA1]) ? Shift : 0) |
	       ((keys[0x12] || keys[0xA4] || keys[0xA5]) ? Alt : 0);
}

inline bool reserved(KeyChord chord) {
	return (chord.key == 'L' && (chord.mods & Ctrl)) || (chord.key == 0x73 && (chord.mods & Alt));
}

inline unsigned packedKey(KeyChord chord) { return (chord.mods << 8) | chord.key; }
inline KeyChord unpackedKey(unsigned value) { return {value & 0xff, (value >> 8) & 7}; }
std::string keybindLabel(unsigned binding);

}  // namespace Horion::Win32
