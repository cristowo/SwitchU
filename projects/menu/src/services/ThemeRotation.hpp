#pragma once

// Theme rotation: which of several themes is up, by the hour or at random.
// No Switch headers here, so tests/theme_rotation_test.cpp runs on a PC.

#include <algorithm>
#include <cstdint>
#include <random>
#include <string>
#include <vector>

namespace switchu::services {

struct RotationEntry {
    std::string preset;
    int startHour = 0; // by the hour: from this hour until the next theme's
};

// By the hour: each theme runs from its start hour until the next one starts,
// past midnight too (before the earliest start, it is still the latest one's
// turn). Two themes starting at the same hour: the first listed. Empty when
// there is none.
inline std::string scheduledTheme(const std::vector<RotationEntry>& entries, int hour) {
    const RotationEntry* current = nullptr;
    const RotationEntry* latest = nullptr;
    for (const auto& entry : entries) {
        if (entry.preset.empty())
            continue;
        if (!latest || entry.startHour > latest->startHour)
            latest = &entry;
        if (entry.startHour <= hour && (!current || entry.startHour > current->startHour))
            current = &entry;
    }
    if (current)
        return current->preset;
    return latest ? latest->preset : std::string();
}

// At random: every theme once before any repeats (the bag), and never the one
// that is up now. The bag is the caller's to keep, so it lasts across HOME
// restarts; themes no longer in the rotation drop out of it.
inline std::string nextFromBag(std::vector<std::string>& bag,
                               const std::vector<std::string>& themes,
                               const std::string& current, std::uint32_t seed) {
    bag.erase(std::remove_if(bag.begin(), bag.end(), [&themes](const std::string& id) {
                  return std::find(themes.begin(), themes.end(), id) == themes.end();
              }),
              bag.end());
    if (themes.empty())
        return {};
    if (themes.size() == 1) {
        bag.clear();
        return themes.front();
    }
    if (bag.empty()) {
        bag = themes;
        std::mt19937 rng(seed);
        std::shuffle(bag.begin(), bag.end(), rng);
    }
    // Taken from the back. The one up now goes to the far end instead.
    if (bag.back() == current && bag.size() > 1)
        std::rotate(bag.begin(), bag.end() - 1, bag.end());
    std::string next = bag.back();
    bag.pop_back();
    if (next == current) {
        // It was the only one left: start a new round without it in front.
        bag = themes;
        std::mt19937 rng(seed ^ 0x9E3779B9u);
        std::shuffle(bag.begin(), bag.end(), rng);
        if (bag.back() == current)
            std::rotate(bag.begin(), bag.end() - 1, bag.end());
        next = bag.back();
        bag.pop_back();
    }
    return next;
}

} // namespace switchu::services
