#include "core/Loop.hpp"

#include <cassert>

int main() {
    using namespace switchu::loop;
    // Pages: ends without it, goes round with it, and one page never moves.
    assert(step(0, -1, 3, false) == -1 && step(2, 1, 3, false) == -1);
    assert(step(0, -1, 3, true) == 2 && step(2, 1, 3, true) == 0);
    assert(step(1, 1, 3, true) == 2 && step(1, -1, 3, false) == 0);
    assert(step(0, 1, 1, true) == -1 && step(0, -1, 1, true) == -1);
    assert(wrap(-1, 10) == 9 && wrap(20, 10) == 0 && wrap(5, 0) == 0);
    // The last game is the first one's neighbour.
    assert(shortest(9.f, 10) == -1.f && shortest(-9.f, 10) == 1.f && shortest(3.f, 10) == 3.f);
    assert(apart(0, 9, 10, true) == 1 && apart(0, 9, 10, false) == 9 && apart(2, 6, 10, true) == 4);
    // From the last to the first the row goes on, it does not run back.
    assert(place(0, 9.f, 10) == 10.f && place(9, 0.f, 10) == -1.f && place(4, 13.f, 10) == 14.f);
    assert(place(7, 0.f, 10, 1) == 7.f && place(7, 0.f, 10, -1) == -3.f && place(0, 7.f, 10, 1) == 10.f);
    // What a row shows (4.5 at each side) and loads (4) never meets itself.
    static_assert(kMinRow >= 2 * 4 + 1 && kMinRow * 0.5f > 4.5f);
}
