#include "core/PinArt.hpp"

#include <cassert>

using switchu::widgets::makePin;

int main() {
    // A red disc of radius 100, off centre, in a see-through 600x400.
    std::vector<std::uint8_t> disc(600 * 400 * 4, 0);
    for (int y = 0; y < 400; ++y)
        for (int x = 0; x < 600; ++x)
            if ((x - 400) * (x - 400) + (y - 150) * (y - 150) <= 100 * 100) {
                auto* p = &disc[static_cast<std::size_t>(y * 600 + x) * 4];
                p[0] = p[3] = 255;
            }
    for (const int side : {512, 128}) {
        const auto pin = makePin(disc.data(), 600, 400, side);
        assert(pin.w == pin.h && pin.w <= side && pin.w > side / 3);
        const auto alpha = [&](const std::vector<std::uint8_t>& of, int x, int y) {
            return of[static_cast<std::size_t>(y * pin.w + x) * 4 + 3];
        };
        const int mid = pin.w / 2;
        assert(alpha(pin.picture, mid, mid) == 255 && alpha(pin.outline, mid, mid) == 255);
        assert(alpha(pin.outline, 0, 0) == 0 && alpha(pin.outline, 0, mid) == 0);
        // The border: the same on every side, also in the diagonal.
        const auto widthAt = [&](int dx, int dy) {
            float n = 0.f;
            for (int i = 0; i < mid; ++i)
                n += alpha(pin.outline, mid + dx * i, mid + dy * i) / 255.f - alpha(pin.picture, mid + dx * i, mid + dy * i) / 255.f;
            return n * std::sqrt(static_cast<float>(dx * dx + dy * dy));
        };
        const float wanted = std::max(1.5f, pin.w / 28.f);
        for (const auto& [dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, 1}})
            assert(std::fabs(widthAt(dx, dy) - wanted) < 2.f);
        // No dark edge: beside the picture, its colour.
        for (int x = 1; x < pin.w - 1; ++x)
            if (alpha(pin.picture, x, mid) == 0 && alpha(pin.picture, x + 1, mid) != 0)
                assert(pin.picture[static_cast<std::size_t>(mid * pin.w + x) * 4] > 200);
    }
    // Nothing in it; a single pixel; a full rectangle, wide.
    assert(makePin(std::vector<std::uint8_t>(64, 0).data(), 4, 4, 512).w == 0);
    const std::uint8_t dot[4] = {1, 2, 3, 255};
    assert(makePin(dot, 1, 1, 512).w > 1);
    const auto wide = makePin(std::vector<std::uint8_t>(2000 * 100 * 4, 255).data(), 2000, 100, 512);
    assert(wide.w <= 512 && wide.h > 20 && wide.h < 80);
}
