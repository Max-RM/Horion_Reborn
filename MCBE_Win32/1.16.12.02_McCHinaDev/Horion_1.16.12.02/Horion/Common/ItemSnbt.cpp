#include "ItemSnbt.h"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Horion::Win32 {
namespace {

enum class Type : std::uint8_t { End, Byte, Short, Int, Long, Float, Double, ByteArray, String, List, Compound, IntArray };
constexpr unsigned depthLimit = 24;
constexpr unsigned nodeLimit = 4096;

struct Tag {
	Type type = Type::End, element = Type::End;
	std::uint64_t bits = 0;
	std::string key, text;
	std::vector<Tag> children;
};

struct Invalid {
	const char* detail;
};

void require(bool ok, const char* detail) {
	if (!ok)
		throw Invalid{detail};
}

template <typename T>
T scalar(const Tag& tag) {
	using Bits = std::conditional_t<sizeof(T) == 1, std::uint8_t, std::conditional_t<sizeof(T) == 2, std::uint16_t,
	             std::conditional_t<sizeof(T) == 4, std::uint32_t, std::uint64_t>>>;
	const Bits bits = static_cast<Bits>(tag.bits);
	T value;
	std::memcpy(&value, &bits, sizeof(value));
	return value;
}

template <typename T, typename U>
Tag floating(Type type, std::string_view token) {
	T value{};
	const auto end = token.data() + token.size();
	const auto result = std::from_chars(token.data(), end, value);
	require(result.ec == std::errc{} && result.ptr == end && std::isfinite(value), "Invalid floating-point number.");
	U bits;
	static_assert(sizeof(value) == sizeof(bits));
	std::memcpy(&bits, &value, sizeof(bits));
	return {type, Type::End, bits};
}

Tag atom(std::string_view token) {
	if (token == "true" || token == "false")
		return {Type::Byte, Type::End, token == "true" ? 1u : 0u};
	auto digits = token;
	if (digits.front() == '+' || digits.front() == '-')
		digits.remove_prefix(1);
	if (!digits.empty() && ((digits.front() >= '0' && digits.front() <= '9') ||
	    (digits.front() == '.' && digits.size() > 1 && digits[1] >= '0' && digits[1] <= '9'))) {
		// A word such as 123oak is still a string, not an invalid number.
		const auto trail = digits.find_first_not_of("0123456789.eE+-");
		if (trail == std::string_view::npos || (trail + 1 == digits.size() &&
		    std::string_view("bBsSlLfFdD").find(digits.back()) != std::string_view::npos)) {
			if (token.front() == '+')
				token.remove_prefix(1);
			if (trail != std::string_view::npos) {
				const char suffix = token.back();
				token.remove_suffix(1);
				if (suffix == 'f' || suffix == 'F')
					return floating<float, std::uint32_t>(Type::Float, token);
				if (suffix == 'd' || suffix == 'D')
					return floating<double, std::uint64_t>(Type::Double, token);
				std::int64_t number{};
				const auto end = token.data() + token.size();
				const auto parsed = std::from_chars(token.data(), end, number);
				require(parsed.ec == std::errc{} && parsed.ptr == end, "Invalid integer.");
				if (suffix == 'b' || suffix == 'B') {
					// Legacy Bedrock SNBT also spells byte patterns as unsigned values (255b == -1b).
					require(number >= INT8_MIN && number <= UINT8_MAX, "Byte out of range.");
					return {Type::Byte, Type::End, static_cast<std::uint8_t>(number)};
				}
				if (suffix == 's' || suffix == 'S') {
					require(number >= INT16_MIN && number <= INT16_MAX, "Short out of range.");
					return {Type::Short, Type::End, static_cast<std::uint64_t>(number)};
				}
				return {Type::Long, Type::End, static_cast<std::uint64_t>(number)};
			}
			if (token.find_first_of(".eE") != std::string_view::npos)
				return floating<double, std::uint64_t>(Type::Double, token);
			std::int32_t number{};
			const auto end = token.data() + token.size();
			const auto parsed = std::from_chars(token.data(), end, number);
			require(parsed.ec == std::errc{} && parsed.ptr == end, "Invalid int (use the l suffix for a long).");
			return {Type::Int, Type::End, static_cast<std::uint64_t>(number)};
		}
	}
	return {Type::String, Type::End, 0, {}, std::string(token)};
}

struct TextReader {
	std::string_view input;
	unsigned nodes = 0;

	char peek() {
		const auto pos = input.find_first_not_of(" \t\r\n");
		input.remove_prefix(pos == std::string_view::npos ? input.size() : pos);
		return input.empty() ? '\0' : input.front();
	}
	bool take(char c) {
		if (peek() != c)
			return false;
		input.remove_prefix(1);
		return true;
	}
	std::string quoted() {
		const char quote = input.front();
		input.remove_prefix(1);
		std::string text;
		while (!input.empty()) {
			char c = input.front();
			input.remove_prefix(1);
			if (c == quote)
				return text;
			require(static_cast<unsigned char>(c) >= 0x20, "Use escapes for control characters in quoted text.");
			if (c == '\\') {
				require(!input.empty(), "Incomplete string escape.");
				c = input.front();
				input.remove_prefix(1);
				switch (c) {
				case 'n': c = '\n'; break;
				case 'r': c = '\r'; break;
				case 't': c = '\t'; break;
				case '\\': case '"': case '\'': break;
				default: throw Invalid{"Unsupported string escape."};
				}
			}
			text.push_back(c);
		}
		throw Invalid{"Unclosed quoted string."};
	}
	std::string_view bare(bool key) {
		std::size_t n = 0;
		for (const unsigned char c : input) {
			if (c <= 0x20 || c == '"' || c == '\'' || c == '\\' || c == ',' || c == ';' ||
			    c == '}' || c == ']' || c == '{' || c == '[' || (key && c == ':'))
				break;
			++n;
		}
		require(n != 0, key ? "Expected a field name." : "Expected a tag value.");
		const auto word = input.substr(0, n);
		input.remove_prefix(n);
		return word;
	}
	Tag value(unsigned depth) {
		require(depth <= depthLimit && ++nodes <= nodeLimit, "SNBT is too deeply nested or has too many tags.");
		if (take('{')) {
			Tag tag{Type::Compound};
			std::unordered_set<std::string> keys;
			if (!take('}')) {
				do {
					const char c = peek();
					auto key = c == '"' || c == '\'' ? quoted() : std::string(bare(true));
					require(keys.emplace(key).second, "Duplicate compound field.");
					require(take(':'), "Expected ':' after the field name.");
					auto child = value(depth + 1);
					child.key = std::move(key);
					tag.children.push_back(std::move(child));
				} while (take(','));
				require(take('}'), "Expected ',' or '}' in a compound.");
			}
			return tag;
		}
		if (take('[')) {
			Tag tag{Type::List};
			if (peek() && input.size() >= 2 && input[1] == ';') {
				const char kind = input.front();
				input.remove_prefix(2);
				require(kind == 'B' || kind == 'I', "This Bedrock profile supports [B;...] and [I;...] arrays.");
				tag.type = kind == 'B' ? Type::ByteArray : Type::IntArray;
				tag.element = kind == 'B' ? Type::Byte : Type::Int;
			}
			if (!take(']')) {
				do {
					auto child = value(depth + 1);
					if (tag.element == Type::End)
						tag.element = child.type;
					require(child.type == tag.element, "List or array entries must all have the same tag type.");
					tag.children.push_back(std::move(child));
				} while (take(','));
				require(take(']'), "Expected ',' or ']' in a list.");
			}
			return tag;
		}
		const char c = peek();
		if (c == '"' || c == '\'')
			return {Type::String, Type::End, 0, {}, quoted()};
		return atom(bare(false));
	}
};

const Tag* child(const Tag& tag, std::string_view key) {
	for (const auto& entry : tag.children)
		if (entry.key == key)
			return &entry;
	return nullptr;
}

bool validName(std::string_view name) {
	return !name.empty() && name.size() <= 128 && name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_:.-") == std::string_view::npos;
}

void validateItem(const Tag& root) {
	require(root.type == Type::Compound, "An item must be a compound: {Name:...,Count:1b,...}.");
	const auto* name = child(root, "Name");
	require(name && name->type == Type::String && validName(name->text) && name->text != "minecraft:air" && name->text != "air",
	        "Name must be a non-air Bedrock item ID.");
	const auto* count = child(root, "Count");
	require(count && count->type == Type::Byte && scalar<std::int8_t>(*count) > 0 && scalar<std::int8_t>(*count) <= 64,
	        "Count must be a byte from 1b to 64b.");
	if (const auto* damage = child(root, "Damage"))
		require(damage->type == Type::Short && scalar<std::int16_t>(*damage) >= 0, "Damage must be a nonnegative short (e.g. 0s).");
	if (const auto* tag = child(root, "tag"))
		require(tag->type == Type::Compound, "The item tag field must be a compound.");
	if (const auto* block = child(root, "Block")) {
		const auto* id = child(*block, "name");
		const auto* states = child(*block, "states");
		const auto* version = child(*block, "version");
		require(block->type == Type::Compound && id && id->type == Type::String && validName(id->text) && states &&
		        states->type == Type::Compound && version && version->type == Type::Int, "Block must have name, states and version.");
		for (const auto& state : states->children)
			require(state.type == Type::Byte || state.type == Type::Int || state.type == Type::String, "Invalid vanilla block-state type.");
	}
}

void put(std::string& bytes, std::uint64_t value, unsigned size) {
	for (unsigned i = 0; i < size; ++i)
		bytes.push_back(static_cast<char>((value >> (i * 8)) & 0xff));
}

void putText(std::string& bytes, std::string_view text) {
	put(bytes, text.size(), 2);  // TextReader is limited to less than 64 KiB.
	bytes.append(text);
}

unsigned width(Type type) {
	switch (type) {
	case Type::Byte: return 1;
	case Type::Short: return 2;
	case Type::Int: case Type::Float: return 4;
	case Type::Long: case Type::Double: return 8;
	default: return 0;
	}
}

void encode(std::string& bytes, const Tag& tag) {
	if (const auto size = width(tag.type)) {
		put(bytes, tag.bits, size);
	} else if (tag.type == Type::String) {
		putText(bytes, tag.text);
	} else if (tag.type == Type::Compound) {
		for (const auto& entry : tag.children) {
			put(bytes, static_cast<unsigned>(entry.type), 1);
			putText(bytes, entry.key);
			encode(bytes, entry);
		}
		put(bytes, 0, 1);
	} else {
		if (tag.type == Type::List)
			put(bytes, static_cast<unsigned>(tag.element), 1);
		put(bytes, tag.children.size(), 4);
		for (const auto& entry : tag.children)
			encode(bytes, entry);
	}
}

struct BinaryReader {
	std::string_view input;
	unsigned nodes = 0;
	std::uint64_t take(unsigned size) {
		require(input.size() >= size, "Truncated native tag.");
		std::uint64_t bits = 0;
		for (unsigned i = 0; i < size; ++i)
			bits |= std::uint64_t(static_cast<unsigned char>(input[i])) << (8 * i);
		input.remove_prefix(size);
		return bits;
	}
	std::string text() {
		const auto size = static_cast<std::size_t>(take(2));
		require(input.size() >= size, "Truncated native string.");
		std::string value(input.substr(0, size));
		input.remove_prefix(size);
		return value;
	}
	Tag value(Type type, unsigned depth) {
		require(depth <= depthLimit && ++nodes <= nodeLimit, "Native tag exceeds the edit limit.");
		Tag tag{type};
		if (const auto size = width(type)) {
			tag.bits = take(size);
		} else if (type == Type::String) {
			tag.text = text();
		} else if (type == Type::Compound) {
			for (auto entryType = static_cast<Type>(take(1)); entryType != Type::End; entryType = static_cast<Type>(take(1))) {
				auto key = text();
				auto entry = value(entryType, depth + 1);
				entry.key = std::move(key);
				tag.children.push_back(std::move(entry));
			}
		} else {
			require(type == Type::List || type == Type::ByteArray || type == Type::IntArray, "Unsupported native tag type.");
			tag.element = type == Type::List ? static_cast<Type>(take(1)) : type == Type::ByteArray ? Type::Byte : Type::Int;
			const auto count = take(4);
			require(count <= nodeLimit - nodes && (!count || tag.element != Type::End), "Invalid or oversized native list.");
			for (std::uint64_t i = 0; i < count; ++i)
				tag.children.push_back(value(tag.element, depth + 1));
		}
		return tag;
	}
};

template <typename T>
void appendNumber(std::string& out, T value, char suffix = '\0') {
	if constexpr (std::is_floating_point_v<T>)
		require(std::isfinite(value), "Cannot export a non-finite number as SNBT.");
	char buffer[64];
	const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
	require(result.ec == std::errc{}, "Cannot format native number.");
	out.append(buffer, result.ptr);
	if (suffix)
		out.push_back(suffix);
}

std::string snbtQuote(std::string_view text);

void format(std::string& out, const Tag& tag) {
	switch (tag.type) {
	case Type::Byte: appendNumber(out, int(scalar<std::int8_t>(tag)), 'b'); break;
	case Type::Short: appendNumber(out, int(scalar<std::int16_t>(tag)), 's'); break;
	case Type::Int: appendNumber(out, scalar<std::int32_t>(tag)); break;
	case Type::Long: appendNumber(out, scalar<std::int64_t>(tag), 'l'); break;
	case Type::Float: appendNumber(out, scalar<float>(tag), 'f'); break;
	case Type::Double: appendNumber(out, scalar<double>(tag), 'd'); break;
	case Type::String: out += snbtQuote(tag.text); break;
	default:
		out += tag.type == Type::Compound ? "{" : tag.type == Type::ByteArray ? "[B;" : tag.type == Type::IntArray ? "[I;" : "[";
		for (const auto& entry : tag.children) {
			if (&entry != tag.children.data())
				out += ',';
			if (tag.type == Type::Compound) {
				out += snbtQuote(entry.key);
				out += ':';
			}
			format(out, entry);
		}
		out += tag.type == Type::Compound ? '}' : ']';
	}
}

std::string snbtQuote(std::string_view text) {
	std::string out = "\"";
	for (const unsigned char c : text) {
		switch (c) {
		case '\\': out += "\\\\"; break;
		case '"': out += "\\\""; break;
		case '\n': out += "\\n"; break;
		case '\r': out += "\\r"; break;
		case '\t': out += "\\t"; break;
		default:
			require(c >= 0x20, "Cannot export a control character as SNBT.");
			out.push_back(static_cast<char>(c));
		}
	}
	return out + '"';
}

}  // namespace

std::optional<std::string> encodeItemSnbt(std::string_view text, std::string& error) {
	error.clear();
	try {
		require(text.size() <= itemSnbtLimit && text.find('\0') == std::string_view::npos, "SNBT is too large or contains NUL.");
		TextReader reader{text};
		const auto root = reader.value(0);
		require(!reader.peek(), "Unexpected content after the item.");
		validateItem(root);
		std::string bytes;
		encode(bytes, root);
		require(bytes.size() <= itemNbtLimit, "Encoded item is too large.");
		return bytes;
	} catch (const Invalid& invalid) {
		error = invalid.detail;
		return std::nullopt;
	}
}

std::optional<std::string> decodeItemSnbt(std::string_view payload, std::string& error, NbtExport mode) {
	error.clear();
	try {
		require(payload.size() <= itemNbtLimit, "Native item is too large.");
		BinaryReader reader{payload};
		const auto root = reader.value(Type::Compound, 0);
		require(reader.input.empty(), "Unexpected content after the native tag.");
		const auto* selected = mode == NbtExport::ItemUserTag ? child(root, "tag") : &root;
		require(selected && selected->type == Type::Compound, "That stack has no custom tag. Use .nbt save for the full stack.");
		std::string text;
		format(text, *selected);
		require(text.size() <= itemSnbtLimit, "Exported SNBT is too large.");
		return text;
	} catch (const Invalid& invalid) {
		error = invalid.detail;
		return std::nullopt;
	}
}

}  // namespace Horion::Win32
