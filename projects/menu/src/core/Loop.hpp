#pragma once
// Endless scrolling: after the last page or game comes the first.

#include <cmath>
#include <cstdlib>

namespace switchu::loop {

// The row shows four at each side and a bit: with fewer than this, one would be
// needed at both ends at once. Those rows run back to the other end instead.
inline constexpr int kMinRow = 10;

inline int wrap(int index, int count) { return count > 0 ? (index % count + count) % count : 0; }

// The page a step away, or -1 where there is none.
inline int step(int page, int dir, int count, bool loops) {
    const int to = page + dir;
    if (to >= 0 && to < count) return to;
    return loops && count > 1 ? wrap(to, count) : -1;
}

// A distance along a ring of `count`, by its shortest way.
inline float shortest(float distance, int count) {
    return distance - static_cast<float>(count) * std::round(distance / static_cast<float>(count));
}
inline int apart(int a, int b, int count, bool ring) {
    const int straight = std::abs(a - b);
    return ring && straight > count - straight ? count - straight : straight;
}

// Where `index` is on a strip that repeats every `count`, seen from `from`: the
// nearest, or the first one towards `dir`.
inline float place(int index, float from, int count, int dir = 0) {
    const float turns = (from - static_cast<float>(index)) / static_cast<float>(count);
    return static_cast<float>(index) + static_cast<float>(count)
        * (dir > 0 ? std::ceil(turns) : dir < 0 ? std::floor(turns) : std::round(turns));
}

} // namespace switchu::loop
