#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <string>
#include <vector>

// The automatic orders of HOME (Config::sortMode): 1 A-Z, 2 most recent.

// ponytail: bytes, so an accented first letter goes after Z.
inline bool titleLess(const std::string& left, const std::string& right) {
    return std::lexicographical_compare(left.begin(), left.end(), right.begin(), right.end(),
        [](unsigned char a, unsigned char b) { return std::tolower(a) < std::tolower(b); });
}

// The one-row view has no cells to stay in: the folders take their place among
// the games too, and the widgets go last. openedAt(entry): higher is later, 0 never.
template <typename Entry, typename OpenedAt>
void sortHomeRow(std::vector<Entry>& row, int mode, OpenedAt openedAt) {
    if (mode == 0) return;
    std::stable_sort(row.begin(), row.end(), [&](const Entry& left, const Entry& right) {
        if (left.isWidget() || right.isWidget()) return !left.isWidget() && right.isWidget();
        return mode == 2 ? openedAt(left) > openedAt(right) : titleLess(left.title, right.title);
    });
}

// The one-row view keeps its own "My order", apart from the grid's: ids in
// their order. What it does not know yet goes last, in the order of `layout`;
// true if there was any.
// ponytail: an id is never dropped (a hidden or uninstalled game comes back to
// its place), so the list grows by 8 bytes per game ever seen.
inline bool learnRowOrder(std::vector<std::uint64_t>& order,
                          const std::vector<std::uint64_t>& layout) {
    const std::size_t known = order.size();
    for (const auto id : layout)
        if (id != 0 && std::find(order.begin(), order.end(), id) == order.end())
            order.push_back(id);
    return order.size() != known;
}

template <typename Entry>
void applyRowOrder(std::vector<Entry>& row, const std::vector<std::uint64_t>& order) {
    const auto place = [&](const Entry& entry) {
        return std::find(order.begin(), order.end(), entry.titleId);
    };
    std::stable_sort(row.begin(), row.end(), [&](const Entry& left, const Entry& right) {
        return place(left) < place(right);
    });
}

// The row as it was left on screen, back into its order; the ids not on
// screen keep their places. False: something shown is not in the order.
inline bool storeRowOrder(std::vector<std::uint64_t>& order,
                          const std::vector<std::uint64_t>& shown) {
    std::vector<std::size_t> places;
    for (std::size_t i = 0; i < order.size(); ++i)
        if (std::find(shown.begin(), shown.end(), order[i]) != shown.end())
            places.push_back(i);
    if (places.size() != shown.size()) return false;
    for (std::size_t i = 0; i < places.size(); ++i) order[places[i]] = shown[i];
    return true;
}
