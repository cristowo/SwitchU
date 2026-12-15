#include "sidebar/PanelOrder.hpp"

#include <cassert>
#include <string>
#include <vector>

using switchu::sidebar::stepInLine;
using Line = std::vector<std::string>;

static std::size_t indexOf(const Line& line, const std::string& id) {
    for (std::size_t i = 0; i < line.size(); ++i)
        if (line[i] == id) return i;
    return line.size();
}

int main() {
    // Full panel, 5 a side: the bottom of the left trades with the top of the right.
    Line line{"L0", "L1", "L2", "L3", "L4", "R0", "R1", "R2", "R3", "R4"};
    std::size_t left = 5;
    const Line full = line;
    assert(stepInLine(line, left, 4, +1, 5));
    assert(left == 5 && line[4] == "R0" && line[5] == "L4");
    // And back the same way: the original order (what B restores too).
    assert(stepInLine(line, left, indexOf(line, "L4"), -1, 5));
    assert(line == full && left == 5);
    // The top of the right trades upward with the bottom of the left.
    assert(stepInLine(line, left, 5, -1, 5));
    assert(line[4] == "R0" && line[5] == "L4" && left == 5);
    line = full;

    // Room on the right: it changes side alone, and comes back alone.
    line = {"L0", "L1", "L2", "R0", "R1", "R2"};
    left = 3;
    const Line roomy = line;
    assert(stepInLine(line, left, 2, +1, 5));
    assert(left == 2 && line == roomy); // same line, now the right's top
    assert(stepInLine(line, left, 2, -1, 5));
    assert(left == 3 && line == roomy);

    // Inside a side: a plain swap.
    assert(stepInLine(line, left, 0, +1, 5));
    assert(line[0] == "L1" && line[1] == "L0" && left == 3);

    // The ends of the line: nowhere to go.
    line = roomy;
    left = 3;
    assert(!stepInLine(line, left, 0, -1, 5));
    assert(!stepInLine(line, left, 5, +1, 5));
    assert(line == roomy && left == 3);

    // A side is never emptied: the only one on the left trades instead.
    line = {"L0", "R0", "R1"};
    left = 1;
    assert(stepInLine(line, left, 0, +1, 5));
    assert(left == 1 && line[0] == "R0" && line[1] == "L0");
    line = {"L0", "L1", "R0"};
    left = 2;
    assert(stepInLine(line, left, 2, -1, 5));
    assert(left == 2 && line[1] == "R0" && line[2] == "L1");

    // A walk over the whole full line and back restores it exactly.
    line = full;
    left = 5;
    for (int i = 0; i < 9; ++i) assert(stepInLine(line, left, indexOf(line, "L0"), +1, 5));
    assert(indexOf(line, "L0") == 9 && left == 5);
    for (int i = 0; i < 9; ++i) assert(stepInLine(line, left, indexOf(line, "L0"), -1, 5));
    assert(line == full && left == 5);

    // Bad input is refused, not read past.
    assert(!stepInLine(line, left, 10, +1, 5));
    assert(!stepInLine(line, left, 3, 0, 5));
    return 0;
}
