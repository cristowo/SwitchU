#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace switchu::widgets {

/// A pin: a picture cut out along its own shape. `picture` is it without its
/// empty margins; `outline`, a white one its shape grown by the border, to be
/// drawn under it in any colour. Both RGBA, w x h. Empty: nothing in it.
struct PinArt {
    int w = 0, h = 0;
    std::vector<std::uint8_t> picture, outline;
};

inline PinArt makePin(const std::uint8_t* rgba, int width, int height, int maxSide) {
    PinArt pin;
    int left = width, top = height, right = 0, bottom = 0; // what is not see-through
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            if (rgba[(static_cast<std::size_t>(y) * width + x) * 4 + 3] > 8) {
                left = std::min(left, x), right = std::max(right, x + 1);
                top = std::min(top, y), bottom = std::max(bottom, y + 1);
            }
    if (left >= right) return pin;

    const int sw = right - left, sh = bottom - top;
    // The border is one 28th of its larger side; a pixel more keeps it soft.
    const auto borderOf = [](int side) { return std::max(1.5f, side / 28.f); };
    const int room = std::max(1, maxSide - 2 * (static_cast<int>(std::ceil(borderOf(maxSide))) + 2));
    const float scale = std::min(1.f, static_cast<float>(room) / std::max(sw, sh));
    const int w = std::max(1, static_cast<int>(sw * scale)), h = std::max(1, static_cast<int>(sh * scale));
    const float border = borderOf(std::max(w, h));
    const int pad = static_cast<int>(std::ceil(border)) + 2;
    pin.w = w + pad * 2, pin.h = h + pad * 2;
    const std::size_t count = static_cast<std::size_t>(pin.w) * pin.h;
    pin.picture.assign(count * 4, 0);
    pin.outline.assign(count * 4, 255);

    // Every pixel, the mean of those it covers.
    for (int y = 0; y < h; ++y) {
        const int y0 = top + static_cast<int>(static_cast<long long>(y) * sh / h);
        const int y1 = std::max(y0 + 1, top + static_cast<int>(static_cast<long long>(y + 1) * sh / h));
        for (int x = 0; x < w; ++x) {
            const int x0 = left + static_cast<int>(static_cast<long long>(x) * sw / w);
            const int x1 = std::max(x0 + 1, left + static_cast<int>(static_cast<long long>(x + 1) * sw / w));
            std::uint64_t sum[4]{};
            for (int sy = y0; sy < y1; ++sy)
                for (int sx = x0; sx < x1; ++sx) {
                    const auto* from = rgba + (static_cast<std::size_t>(sy) * width + sx) * 4;
                    for (int c = 0; c < 3; ++c) sum[c] += static_cast<std::uint64_t>(from[c]) * from[3];
                    sum[3] += from[3];
                }
            auto* to = &pin.picture[(static_cast<std::size_t>(y + pad) * pin.w + x + pad) * 4];
            if (sum[3] > 0)
                for (int c = 0; c < 3; ++c) to[c] = static_cast<std::uint8_t>(sum[c] / sum[3]);
            to[3] = static_cast<std::uint8_t>(sum[3] / (static_cast<std::uint64_t>(y1 - y0) * (x1 - x0)));
        }
    }

    // How far the shape is along each row, then the nearest of the rows about.
    const int reach = pad;
    std::vector<int> along(count, reach + 1);
    const auto solid = [&](int x, int y) { return pin.picture[(static_cast<std::size_t>(y) * pin.w + x) * 4 + 3] >= 128; };
    for (int y = 0; y < pin.h; ++y) {
        int* row = &along[static_cast<std::size_t>(y) * pin.w];
        for (int x = 0, far = reach + 1; x < pin.w; ++x)
            row[x] = far = solid(x, y) ? 0 : std::min(far + 1, reach + 1);
        for (int x = pin.w - 1, far = reach + 1; x >= 0; --x)
            row[x] = far = std::min(row[x], std::min(far + 1, reach + 1));
    }
    for (int y = 0; y < pin.h; ++y)
        for (int x = 0; x < pin.w; ++x) {
            int nearest = (reach + 1) * (reach + 1);
            for (int d = -std::min(reach, y); d <= std::min(reach, pin.h - 1 - y); ++d) {
                const int side = along[static_cast<std::size_t>(y + d) * pin.w + x];
                nearest = std::min(nearest, side * side + d * d);
            }
            const float inside = border + 0.5f - std::sqrt(static_cast<float>(nearest));
            pin.outline[(static_cast<std::size_t>(y) * pin.w + x) * 4 + 3] =
                static_cast<std::uint8_t>(std::clamp(inside, 0.f, 1.f) * 255.f + 0.5f);
        }

    // The see-through pixels beside the picture take its colour: stretched on
    // screen its edge mixes with them, and would go dark.
    const auto drawn = pin.picture;
    for (int y = 1; y < pin.h - 1; ++y)
        for (int x = 1; x < pin.w - 1; ++x) {
            const std::size_t at = (static_cast<std::size_t>(y) * pin.w + x) * 4;
            if (drawn[at + 3] != 0) continue;
            int sum[3]{}, n = 0;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    const auto* by = &drawn[at + (static_cast<std::ptrdiff_t>(dy) * pin.w + dx) * 4];
                    if (by[3] == 0) continue;
                    for (int c = 0; c < 3; ++c) sum[c] += by[c];
                    ++n;
                }
            for (int c = 0; n > 0 && c < 3; ++c) pin.picture[at + static_cast<std::size_t>(c)] = static_cast<std::uint8_t>(sum[c] / n);
        }
    return pin;
}

} // namespace switchu::widgets
