#include "../Horion/Common/ItemSnbt.h"

#include <cstdlib>
#include <iostream>

using namespace Horion::Win32;

namespace {
void check(bool condition, const char* description) {
	if (!condition) {
		std::cerr << description << '\n';
		std::exit(EXIT_FAILURE);
	}
}
}  // namespace

int main() {
	std::string error;
	const auto simple = encodeItemSnbt("{Count:1b,Damage:0s,Name:'minecraft:stone'}", error);
	constexpr char expected[] = "\x01\x05\x00" "Count\x01\x02\x06\x00" "Damage\x00\x00\x08\x04\x00"
	                            "Name\x0f\x00" "minecraft:stone\x00";
	check(simple && *simple == std::string_view(expected, sizeof(expected) - 1), "Match the native little-endian CompoundTag payload");

	const auto gateway = encodeItemSnbt(R"({Block:{name:"minecraft:end_gateway",states:{},version:17825808},Count:64b,Damage:0s,Name:"minecraft:end_gateway",WasPickedUp:0b,tag:{BlockEntityTag:{Age:137,ExitPortal:[896,70,-20],id:"EndGateway",isMovable:1b}}})", error);
	check(gateway.has_value(), "Parse the End Gateway's nested Bedrock stack and its ExitPortal list");
	const auto gatewayText = decodeItemSnbt(*gateway, error);
	check(gatewayText && gatewayText->find("[896,70,-20]") != std::string::npos && encodeItemSnbt(*gatewayText, error) == gateway,
	      "Keep the gateway data and number types through export and import");
	const auto tagOnly = decodeItemSnbt(*gateway, error, NbtExport::ItemUserTag);
	check(tagOnly && tagOnly->find("BlockEntityTag") != std::string::npos && tagOnly->find("Name") == std::string::npos &&
	      tagOnly->find("Count") == std::string::npos, "Tag-only export copies the tag compound, not the stack envelope");
	check(!decodeItemSnbt(*simple, error, NbtExport::ItemUserTag) && error.find(".nbt save") != std::string::npos,
	      "A plain stack has no tag-only export; direct the user to the explicit full export");
	const auto typed = encodeItemSnbt(R"({Name:minecraft:filled_map,Count:1b,tag:{map_uuid:-9223372036854775808l,I:[I;0,-2147483648],B:[B;-128b,127b,128b,255b],Lore:["a\"b","back\\slash"],Float:100f,Double:-1.25e2,Flag:true}})", error);
	check(typed.has_value(), "Support signed map IDs, typed arrays, escaped strings and numeric suffixes");
	const auto typedText = decodeItemSnbt(*typed, error);
	check(typedText && encodeItemSnbt(*typedText, error) == typed, "Round-trip the native array and scalar types");

	const std::string fireworks = R"({Count:64b,Damage:0s,Name:"minecraft:fireworks",WasPickedUp:0b,tag:{Fireworks:{Explosions:[],Flight:255b}}})";
	const auto unsignedFlight = encodeItemSnbt(fireworks, error);
	std::string signedFireworks = fireworks;
	signedFireworks.replace(signedFireworks.find("255b"), 4, "-1b");
	constexpr char flightByte[] = "\x01\x06\x00" "Flight\xFF";
	check(unsignedFlight && encodeItemSnbt(signedFireworks, error) == unsignedFlight &&
	      unsignedFlight->find(std::string_view(flightByte, sizeof(flightByte) - 1)) != std::string::npos,
	      "The legacy 255b and signed -1b fireworks tags both encode a Byte containing 0xFF");
	const auto fireworksText = decodeItemSnbt(*unsignedFlight, error);
	check(fireworksText && encodeItemSnbt(*fireworksText, error) == unsignedFlight, "Round-trip the imported fireworks stack");

	for (const auto invalid : {"[]", "{Name:air,Count:1b}", "{Count:1}", "{Name:stone,Count:128b}",
	                          "{Name:stone,Count:255b}", "{Name:stone,Count:1b,tag:{x:256b}}", "{Name:stone,Count:1b,tag:{x:-129b}}",
	                          "{Name:stone,Count:65b}", "{Name:stone,Count:1b,Name:air}", "{Name:stone,Count:1b,tag:8}",
	                          "{Name:stone,Count:1b,tag:{a:[1,2b]}}", "{Name:stone,Count:1b,tag:{a:[L;1l]}}",
	                          "{Name:stone,Count:1b,Block:{name:stone,states:9,version:17825808}}", "{Name:stone,Count:1b} extra"})
		check(!encodeItemSnbt(invalid, error) && !error.empty(), "Reject invalid SNBT before calling native code");
	const std::string deep = "{Name:stone,Count:1b,tag:" + std::string(32, '[') + '0' + std::string(32, ']') + '}';
	check(!encodeItemSnbt(deep, error), "Bound recursion on user input");
	check(!decodeItemSnbt(std::string_view(simple->data(), simple->size() - 1), error), "Reject truncated native data");
}
