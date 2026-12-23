#include "core/HomeOrder.hpp"

#include <cassert>

struct Entry {
    std::uint64_t titleId = 0;
    std::string title;
    int opened = 0;
    bool widget = false;
    bool isWidget() const { return widget; }
};

static std::string sorted(int mode) {
    // My order: two never opened, a folder, a widget in the middle.
    std::vector<Entry> row{{1, "zelda", 3}, {2, "Mario", 0}, {3, "clock", 0, true},
                           {4, "Aventuras", 5}, {5, "mario 2", 0}, {6, "Abzu", 0}};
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

    // The row's own order: starts as the grid's, then goes its own way.
    using Ids = std::vector<std::uint64_t>;
    Ids order;
    assert(learnRowOrder(order, {0, 7, 8, 0, 9}) && order == Ids({7, 8, 9}));
    assert(!learnRowOrder(order, {9, 8, 7, 0})); // the grid moved: the row does not
    assert(learnRowOrder(order, {5, 9, 8, 7}) && order == Ids({7, 8, 9, 5})); // new: last
    // 8 is hidden while 5 goes first: it keeps its place.
    assert(storeRowOrder(order, {5, 7, 9}) && order == Ids({5, 8, 7, 9}));
    assert(!storeRowOrder(order, {5, 4}) && order == Ids({5, 8, 7, 9}));
    std::vector<Entry> row{{9, "c"}, {4, "new"}, {7, "b"}, {5, "a"}};
    applyRowOrder(row, order);
    assert(row[0].title == "a" && row[1].title == "b" && row[2].title == "c" && row[3].title == "new");
}
