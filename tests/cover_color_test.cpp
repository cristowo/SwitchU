#include "core/CoverColor.hpp"

#include <cassert>
#include <vector>

using namespace switchu;

static std::vector<std::uint8_t> picture(int w, int h, auto&& at) {
    std::vector<std::uint8_t> out;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            for (const int c : at(x, y)) out.push_back(static_cast<std::uint8_t>(c));
    return out;
}

static float hueOf(int packed) {
    assert(folders::isCustomColor(packed));
    float h, s, v;
    folders::colorToHsv(folders::colorForIndex(packed), h, s, v);
    assert(s >= 0.34f && v >= 0.41f && v <= 0.87f);
    return h;
}

int main() {
    using P = std::array<int, 4>;
    // Mostly white and black, a third blue: blue, whatever the size.
    for (const int n : {7, 48, 256, 480}) {
        const auto blue = picture(n, n, [n](int x, int) {
            return x < n / 3 ? P{255, 255, 255, 255} : x < n * 2 / 3 ? P{0, 0, 0, 255} : P{20, 60, 220, 255};
        });
        const float h = hueOf(coverColor(blue.data(), n, n));
        assert(h > 0.58f && h < 0.70f);
    }
    // The larger of two colours, and red on both ends of the circle of hues.
    const auto red = picture(96, 96, [](int x, int y) {
        return x < 30 ? P{30, 200, 60, 255} : y % 2 ? P{220, 20, 40, 255} : P{220, 40, 20, 255};
    });
    const float h = hueOf(coverColor(red.data(), 96, 96));
    assert(h < 0.05f || h > 0.95f);
    // What cannot be seen does not count; greys and nothing give no colour.
    const auto hidden = picture(64, 64, [](int x, int) { return x < 60 ? P{255, 0, 0, 0} : P{0, 200, 0, 255}; });
    const float green = hueOf(coverColor(hidden.data(), 64, 64));
    assert(green > 0.28f && green < 0.38f);
    const auto grey = picture(64, 64, [](int x, int) { return P{x * 4, x * 4, x * 4, 255}; });
    assert(coverColor(grey.data(), 64, 64) == -1);
    assert(coverColor(nullptr, 64, 64) == -1 && coverColor(grey.data(), 0, 0) == -1);
    return 0;
}
