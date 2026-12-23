#include "core/HomeOrder.hpp"

#include <cassert>

struct Entry {
    std::string title;
    int opened = 0;
    bool widget = false;
    bool isWidget() const { return widget; }
};

static std::string sorted(int mode) {
    // My order: two never opened, a folder, a widget in the middle.
    std::vector<Entry> row{{"zelda", 3}, {"Mario", 0}, {"clock", 0, true},
                           {"Aventuras", 5}, {"mario 2", 0}, {"Abzu", 0}};
    sortHomeRow(row, mode, [](const Entry& e) { return e.opened; });
    std::string out;
    for (const auto& e : row) out += e.title + ",";
    return out;
}

int main() {
    assert(sorted(0) == "zelda,Mario,clock,Aventuras,mario 2,Abzu,");
    assert(sorted(1) == "Abzu,Aventuras,Mario,mario 2,zelda,clock,");
    // The never opened ones keep my order, behind the opened ones.
    assert(sorted(2) == "Aventuras,zelda,Mario,mario 2,Abzu,clock,");
    assert(!titleLess("Abzu", "abzu") && !titleLess("abzu", "Abzu"));
}
