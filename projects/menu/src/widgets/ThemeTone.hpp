#pragma once

#include "FolderPalette.hpp"

#include <algorithm>
#include <cstdint>

// "Theme colors": everything that has a colour of its own takes the theme's,
// each a little different. What the player chose stays saved, for when it is off.
namespace switchu::tones {

inline bool s_on = false;
inline nxui::Color s_accent{0.22f, 0.68f, 0.86f, 1.f};

// The tone of the thing with that id: always the same for it.
inline int toneOf(const nxui::Color& accent, std::uint64_t id) {
    std::uint64_t mix = id + 0x9E3779B97F4A7C15ull; // splitmix64
    mix = (mix ^ (mix >> 30)) * 0xBF58476D1CE4E5B9ull;
    mix = (mix ^ (mix >> 27)) * 0x94D049BB133111EBull;
    mix ^= mix >> 31;
    const auto part = [mix](int at) { return static_cast<float>(mix >> at & 0xFFFF) / 65535.f * 2.f - 1.f; }; // -1..1
    float h = 0.f, s = 0.f, v = 0.f;
    folders::colorToHsv(accent, h, s, v);
    h += part(0) * 0.025f; // 9 degrees
    s = std::clamp(s * (1.f + part(16) * 0.16f), 0.f, 1.f); // (a grey stays one)
    v = std::clamp(v * (1.f + part(32) * 0.14f), 0.16f, 0.96f);
    return folders::packCustomColor(folders::hsvToColor(h, s, v));
}

inline int apply(int choice, std::uint64_t id) { return s_on ? toneOf(s_accent, id) : choice; }

} // namespace switchu::tones
