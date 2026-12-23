#pragma once

#include <algorithm>
#include <cctype>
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
