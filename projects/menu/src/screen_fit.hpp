#pragma once
#include "core/HomeOrientation.hpp"
#include <cstdint>

namespace switchu::menu {

// Size SwitchU's managed display layer for the current operation mode: 1920x1080
// docked, 1280x720 handheld.
//
// initScreenFitLayer stores the layer created in __appInit and applies once.
// applyScreenUnderscan does it again (wake, and live dock/undock).

// Returns true when the layer was initialized successfully.
bool initScreenFitLayer(std::uint64_t managedLayerId);

// Returns true on success, or when there is nothing to adjust (homebrew / no
// layer). operationMode: <0 = last daemon-known mode, else appletGetOperationMode();
// >=0 = AppletOperationMode (prefer the mode the daemon forwarded, menu libnx
// cache is often stale).
bool applyScreenUnderscan(int operationMode = -1);

// By the mode the daemon forwarded.
bool isConsoleDocked();

// The console keeps "Adjust Screen Size" as what is taken off: 0 (all of the
// screen) to 20 (80%). Older versions of this menu saved the size itself, 80..100.
constexpr std::uint32_t kMaxTvUnderscan = 20;
constexpr std::uint32_t validTvUnderscan(std::uint32_t saved) {
    if (saved <= kMaxTvUnderscan) return saved;
    return saved >= 80 && saved <= 100 ? 100 - saved : 0;
}
static_assert(validTvUnderscan(0) == 0 && validTvUnderscan(20) == 20);
static_assert(validTvUnderscan(100) == 0 && validTvUnderscan(80) == 20 && validTvUnderscan(95) == 5);
static_assert(validTvUnderscan(50) == 0);

std::uint32_t readTvUnderscan();
// Make the TV take the settings just saved, a moment after the last call.
void requestTvOutputRefresh();
void updateTvOutput(); // once a frame

// Rotate the default NWindow for Flip-Grip / TATE. UI framebuffer stays
// 1280×720; pair with Input::setDisplayOrientation so touch/sticks match.
bool applyHomeOrientation(HomeOrientation orientation);

} // namespace switchu::menu
