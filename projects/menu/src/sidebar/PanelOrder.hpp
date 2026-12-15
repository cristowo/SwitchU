#pragma once
// The side panel's buttons as one line: left top..bottom, then right
// top..bottom; leftCount of them are on the left. Pure, so it is tested on
// the host (tests/panel_order_test.cpp).

#include <cstddef>
#include <utility>
#include <vector>

namespace switchu::sidebar {

// One step of the item at `at` along the line (step < 0 up, > 0 down).
// Across the sides it changes side alone while the other side has room and
// its own keeps one; otherwise it trades places with its neighbour there
// (the bottom of the left with the top of the right). False at either end.
template <class T>
bool stepInLine(std::vector<T>& line, std::size_t& leftCount, std::size_t at, int step,
                std::size_t maxPerSide) {
    if (at >= line.size() || step == 0 || leftCount > line.size()) return false;
    const std::size_t rightCount = line.size() - leftCount;
    const bool down = step > 0;
    if (down && at + 1 == leftCount && rightCount < maxPerSide && leftCount > 1) {
        --leftCount; // to the top of the right side
        return true;
    }
    if (!down && at == leftCount && at > 0 && leftCount < maxPerSide && rightCount > 1) {
        ++leftCount; // to the bottom of the left side
        return true;
    }
    if (down ? at + 1 >= line.size() : at == 0) return false;
    std::swap(line[at], line[down ? at + 1 : at - 1]);
    return true;
}

} // namespace switchu::sidebar
