#include "../Source/Win32/LocalView.h"

#include <cstdlib>
#include <iostream>
#include <limits>

using namespace BuildHelper::Win32;

namespace {

void check(bool condition, const char* description) {
	if (!condition) {
		std::cerr << description << '\n';
		std::exit(EXIT_FAILURE);
	}
}

}  // namespace

int main() {
	LocalViewSettings settings;
	const float nan = std::numeric_limits<float>::quiet_NaN();
	const float infinity = std::numeric_limits<float>::infinity();
	check(!settings.fullBright && localBlockReach(settings, true) == 0.f, "Start with both modules disabled");
	settings.buildReach = true;
	settings.localReach = 32.f;
	check(localBlockReach(settings, true) == 32.f, "Use the configured reach in the local world");
	check(localBlockReach(settings, false) == 0.f, "Never extend reach outside the local world");
	settings.localReach = 1.f;
	check(localBlockReach(settings, true) == 7.f, "Clamp short settings to seven blocks");
	settings.localReach = 240.f;
	check(localBlockReach(settings, true) == 200.f, "Cap the reach at 200 blocks");
	settings.localReach = nan;
	check(localBlockReach(settings, true) == 0.f, "Ignore an invalid setting");
	check(readReachDistance("29.5") == 29.5f && readReachDistance("7") == 7.f && readReachDistance("200") == 200.f,
	      "Live tuning uses the same bounds as the GUI slider");
	check(!readReachDistance("") && !readReachDistance("6.9") && !readReachDistance("201") &&
	      !readReachDistance("32 extra") && !readReachDistance("nan"), "Reject invalid live settings without changing the distance");
	check(blockCursorLimit(5.7f, 32.f, true) == 32.f, "Raise the last block-cursor distance check for a confirmed extended hit");
	check(blockCursorLimit(5.7f, 32.f, false) == 5.7f && blockCursorLimit(5.7f, 0.f, true) == 5.7f &&
	      blockCursorLimit(12.f, 7.f, true) == 12.f && blockCursorLimit(5.7f, 201.f, true) == 5.7f,
	      "Do not alter unrelated or disabled hits, shorten the native limit, or exceed the verified range");

	int localLevel = 0, otherLevel = 0;
	const BlockActionActor host{&localLevel, 20, 0};
	check(isLocalBlockActor(host, host) && !isLocalBlockActor(host, {&localLevel, 21, 0}) &&
	      !isLocalBlockActor(host, {&otherLevel, 20, 0}) && !isLocalBlockActor(host, {&localLevel, 20, 1}) &&
	      !isLocalBlockActor({}, {}), "Match the host actor and dimension, not guests or a different world");
	check(blockActionLimit(12.5f, 32.f, true, int(BlockActionKind::UseOn)) == 32.f &&
	      blockActionLimit(7.5f, 32.f, true, int(BlockActionKind::Destroy)) == 32.f,
	      "Give the local host the chosen cap only for block use and destruction");
	check(blockActionLimit(12.5f, 32.f, true, 1) == 12.5f && blockActionLimit(12.5f, 32.f, true, 99) == 12.5f &&
	      blockActionLimit(12.5f, 32.f, false, int(BlockActionKind::UseOn)) == 12.5f &&
	      blockActionLimit(12.5f, 7.f, true, int(BlockActionKind::Destroy)) == 12.5f &&
	      blockActionLimit(9.f, 32.f, true, int(BlockActionKind::UseOn)) == 9.f,
	      "Leave use in air, other players, unexpected caps, and higher stock values untouched");

	const Position start{10.f, 64.f, -20.f};
	const Position vanillaEnd{7.f, 64.f, -16.f};
	const auto diagonal = extendBlockRay(start, vanillaEnd, 40.f);
	check(diagonal && diagonal->x == -14.f && diagonal->y == 64.f && diagonal->z == 12.f,
	      "Extend from the native start along the same ray, including negative components");
	const auto vertical = extendBlockRay(start, {10.f, 58.f, -20.f}, 200.f);
	check(vertical && vertical->x == 10.f && vertical->y == -136.f && vertical->z == -20.f,
	      "Allow a vertical extension to the full distance without clamping the aim to world height");
	check(!extendBlockRay(start, vanillaEnd, 0.f), "Preserve the original ray when the reach adapter is off");
	check(!extendBlockRay(start, vanillaEnd, 4.f) && !extendBlockRay(start, vanillaEnd, 5.f),
	      "Do not shorten or rewrite rays that already reach the requested distance");
	check(!extendBlockRay(start, vanillaEnd, 201.f) && !extendBlockRay(start, vanillaEnd, infinity),
	      "Reject ray requests outside the allowed distance");
	check(!extendBlockRay(start, start, 40.f) && !extendBlockRay(start, {nan, 64.f, -20.f}, 40.f) &&
	      !extendBlockRay({infinity, 64.f, -20.f}, vanillaEnd, 40.f), "Do not rewrite an invalid or degenerate native ray");

	check(localFullBrightGamma(.5f, false, true) == .5f, "Disabling FullBright returns the vanilla gamma");
	check(localFullBrightGamma(.5f, true, false) == .5f, "Keep vanilla gamma outside a local world");
	check(localFullBrightGamma(.5f, true, true) == 10.f, "Use gamma 10 for a normal local lightmap");
	check(localFullBrightGamma(12.f, true, true) == 12.f, "Preserve brighter rendering parameters");
	check(std::isnan(localFullBrightGamma(nan, true, true)) && localFullBrightGamma(infinity, true, true) == infinity,
	      "Preserve non-finite input rather than applying brightness to invalid data");
	check(localFogColor(SkyMode::Night, 0) == std::array{0.f, 0.f, .2f, 1.f} && localNightSkylight(1.f) == .2f &&
	      localNightSkylight(.1f) == .1f, "Night uses dark blue fog and never brightens the native skylight");
	check(localFogColor(SkyMode::Rainbow, 0) == localFogColor(SkyMode::Rainbow, 12000) &&
	      localFogColor(SkyMode::Rainbow, 0) != localFogColor(SkyMode::Rainbow, 4000), "Rainbow hue cycles by wall-clock time");
	check(zoomFov(70.f, 3.f) < 30.f && zoomFov(70.f, 1.f) == 70.f && zoomFov(70.f, nan) == 70.f,
	      "Camera magnification reduces the native FOV; off or invalid settings preserve it");
	ZoomTransition zoom;
	const float first = zoom.advance(3.f, true, 100);
	check(first > 1.f && first < 3.f && zoom.advance(3.f, true, 116) > first && zoom.advance(1.f, false, 132) == 1.f,
	      "Smooth zoom starts gradually and can switch back to an immediate vanilla view");
	settings.timeScale = true;
	settings.ticksPerSecond = 0;
	check(localTickRate(settings, true) == 1 && localTickRate(settings, false) == 0, "The local rate never freezes ticks or changes a remote world");
	settings.ticksPerSecond = 200;
	check(localTickRate(settings, true) == 100, "Cap the local tick rate at 100 TPS");
	check(scaledTickInput(.5f, 20.f, 5) == .125f && scaledTickInput(.5f, 20.f, 80) == 2.f &&
	      scaledTickInput(.5f, 20.f, 0) == .5f && scaledTickInput(.5f, nan, 80) == .5f,
	      "Scale only elapsed ticks at the requested rate, without changing the stored timer or its fractional remainder");
}
