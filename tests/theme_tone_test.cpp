// "Theme colors": the tones, and the trash that deleting a theme uses.
#undef NDEBUG
#include "core/Discard.hpp"
#include "widgets/ThemeTone.hpp"

#include <cassert>
#include <fstream>
#include <set>

namespace fs = std::filesystem;
namespace tones = switchu::tones;
using namespace switchu::folders;

int main() {
    const nxui::Color green{0.28f, 0.82f, 0.31f, 1.f};
    float h = 0.f, s = 0.f, v = 0.f, h2 = 0.f, s2 = 0.f, v2 = 0.f;
    colorToHsv(green, h, s, v);
    std::set<int> seen;
    for (std::uint64_t id = 0; id < 200; ++id) {
        const int tone = tones::toneOf(green, id);
        assert(tone == tones::toneOf(green, id) && isCustomColor(tone) && sanitizeColorIndex(tone) == tone);
        colorToHsv(colorForIndex(tone), h2, s2, v2);
        assert(std::abs(h2 - h) < 0.03f && std::abs(s2 - s) < 0.2f && std::abs(v2 - v) < 0.2f);
        seen.insert(tone);
    }
    assert(seen.size() > 150);
    colorToHsv(colorForIndex(tones::toneOf({0.5f, 0.5f, 0.5f, 1.f}, 7)), h2, s2, v2);
    assert(s2 < 0.02f); // a grey stays one

    assert(tones::apply(-1, 5) == -1); // off: what was chosen
    tones::s_on = true;
    tones::s_accent = green;
    assert(tones::apply(-1, 5) == tones::toneOf(green, 5));

    const fs::path root = fs::temp_directory_path() / "switchu_discard_test";
    fs::remove_all(root);
    const std::string trash = (root / ".trash").string();
    for (const char* theme : {"one", "two"}) {
        fs::create_directories(root / theme / "icons" / "deep");
        std::ofstream(root / theme / "icons" / "deep" / "a.png") << "x";
        std::ofstream(root / theme / "theme.json") << "x";
    }
    assert(switchu::discard::folder((root / "one").string(), trash) && !fs::exists(root / "one"));
    assert(switchu::discard::folder((root / "two").string(), trash) && !fs::exists(root / "two"));
    assert(!fs::is_empty(trash));
    std::atomic<bool> stop{true};
    switchu::discard::empty(stop, trash);
    assert(!fs::is_empty(trash));
    stop = false;
    switchu::discard::empty(stop, trash);
    assert(fs::is_empty(trash));
    switchu::discard::empty(stop, (root / "none").string());
    fs::remove_all(root);
}
