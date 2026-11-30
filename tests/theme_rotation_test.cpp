#include "services/ThemeRotation.hpp"

#include <cassert>
#include <map>
#include <string>
#include <vector>

using switchu::services::RotationEntry;
using switchu::services::nextFromBag;
using switchu::services::scheduledTheme;

int main() {
    // By the hour, wrapping past midnight.
    const std::vector<RotationEntry> day{{"light", 7}, {"color", 12}, {"dark", 19}};
    assert(scheduledTheme(day, 7) == "light");
    assert(scheduledTheme(day, 11) == "light");
    assert(scheduledTheme(day, 12) == "color");
    assert(scheduledTheme(day, 18) == "color");
    assert(scheduledTheme(day, 19) == "dark");
    assert(scheduledTheme(day, 23) == "dark");
    assert(scheduledTheme(day, 0) == "dark");   // still the night's
    assert(scheduledTheme(day, 6) == "dark");
    assert(scheduledTheme({{"only", 9}}, 3) == "only");
    assert(scheduledTheme({}, 3).empty());
    assert(scheduledTheme({{"a", 8}, {"b", 8}}, 10) == "a");

    // At random: each theme once per round, never the current one twice.
    const std::vector<std::string> themes{"a", "b", "c", "d"};
    std::vector<std::string> bag;
    std::string current = "a";
    std::map<std::string, int> seen;
    for (int round = 0; round < 40; ++round) {
        const std::string next = nextFromBag(bag, themes, current, 1234u + round);
        assert(next != current);
        assert(std::find(themes.begin(), themes.end(), next) != themes.end());
        ++seen[next];
        current = next;
    }
    for (const auto& theme : themes)
        assert(seen[theme] >= 6); // spread out, not stuck on two of them

    // A round: four picks from a fresh bag are four different themes.
    bag.clear();
    current = "z";
    std::map<std::string, int> round;
    for (int i = 0; i < 4; ++i) {
        current = nextFromBag(bag, themes, current, 99u);
        ++round[current];
    }
    assert(round.size() == 4);

    // Themes taken out of the rotation leave the bag; one theme: always it.
    bag = {"gone", "a"};
    const std::string kept = nextFromBag(bag, {"a", "b"}, "b", 7u);
    assert(kept == "a");
    assert(nextFromBag(bag, {"solo"}, "solo", 7u) == "solo");
    assert(nextFromBag(bag, {}, "x", 7u).empty());
}
