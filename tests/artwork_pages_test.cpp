#include "settings/ArtworkPages.hpp"
#include <cassert>

int main() {
    // 5 x 2 a page, 23 images: 10, 10 and 3.
    const auto go = [](int at, int dx, int dy) { return stepImage(at, 23, 5, 2, dx, dy); };
    assert(go(0, 1, 0).index == 1);
    assert(go(4, 1, 0).index == 10);  // the last of a line: the next page, same line
    assert(go(9, 1, 0).index == 15);
    assert(go(19, 1, 0).index == 22); // a shorter page
    assert(go(10, -1, 0).index == 4);
    assert(go(15, -1, 0).index == 9);
    assert(go(0, -1, 0).index == 0 && !go(0, -1, 0).more);
    assert(go(22, 1, 0).index == 22 && go(22, 1, 0).more);
    assert(go(2, 0, 1).index == 7);
    assert(go(7, 0, 1).index == 7);
    assert(go(21, 0, 1).index == 21); // no second line there
    assert(go(7, 0, -1).index == 2 && !go(7, 0, -1).styles);
    assert(go(12, 0, -1).styles);
    assert(stepImage(3, 8, 5, 2, 0, 1).index == 7); // the line below is shorter
}
