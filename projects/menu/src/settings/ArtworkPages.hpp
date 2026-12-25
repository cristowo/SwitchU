#pragma once

#include <algorithm>

// The pages of images of the Artwork screen, as the D-pad goes through them.
struct ImageStep {
    int index;           // the one it goes to
    bool more = false;   // past the last one: there may be more to load
    bool styles = false; // up from the first line: to the styles
};

constexpr ImageStep stepImage(int at, int count, int columns, int rows, int dx, int dy) {
    const int per = columns * rows;
    const int start = at / per * per, last = std::min(count, start + per) - 1;
    const int column = (at - start) % columns, line = (at - start) / columns;
    if (dy < 0) return line == 0 ? ImageStep{at, false, true} : ImageStep{at - columns};
    if (dy > 0) return {start + (line + 1) * columns > last ? at : std::min(at + columns, last)};
    if (dx > 0) {
        if (column < columns - 1 && at < last) return {at + 1};
        if (start + per >= count) return {at, true};
        return {std::min(start + per + line * columns, count - 1)};
    }
    if (dx < 0) {
        if (column > 0) return {at - 1};
        return {start == 0 ? at : at - per + columns - 1};
    }
    return {at};
}
