#include "PackGlyphs.hpp"
#include "IconPackManager.hpp"
#include "core/DebugLog.hpp"
#include "widgets/AdaptiveIconLoad.hpp"

#include <nxui/core/GpuDevice.hpp>
#include <nxui/core/Renderer.hpp>

#include <algorithm>
#include <array>
#include <cstdio>

namespace switchu::icons {
namespace {
constexpr int kCount = static_cast<int>(PackSlot::Count);
constexpr const char* kFiles[kCount] = {
    "music.png", "spotify.png", "youtube.png", "wifi.png", "battery.png", "charging.png",
    "change_view_grid.png", "change_view_cover.png",
    "settings_system.png", "settings_accessibility.png", "settings_storage.png",
    "settings_audio.png", "settings_display.png", "settings_internet.png",
    "settings_steamgriddb.png", "settings_controllers.png", "settings_bluetooth.png",
    "settings_sleep.png", "settings_about.png",
    "battery100.png", "battery75.png", "battery50.png", "battery25.png", "battery0.png",
};
static_assert(sizeof(kFiles) / sizeof(kFiles[0]) == kCount);

struct Store {
    std::array<PackGlyph, kCount> glyphs;
    std::array<bool, kCount> loaded{};
    std::string key; // pack + tint last loaded
    bool any = false;
};
// ponytail: leaked on purpose, so no texture outlives the GPU at exit.
Store& store() {
    static Store* s = new Store();
    return *s;
}
} // namespace

const char* packSlotFile(PackSlot slot) {
    const int i = static_cast<int>(slot);
    return i >= 0 && i < kCount ? kFiles[i] : "";
}

const PackGlyph* packGlyph(PackSlot slot) {
    const int i = static_cast<int>(slot);
    if (i < 0 || i >= kCount || !store().loaded[i]) return nullptr;
    return &store().glyphs[i];
}

void loadPackGlyphs(nxui::GpuDevice& gpu, nxui::Renderer& ren,
                    const std::string& assetsBase, const std::string& packId,
                    const HslAdjust& tint) {
    Store& s = store();
    char tintKey[96];
    std::snprintf(tintKey, sizeof(tintKey), "|%d %.4f %.4f %.4f %d %d", tint.enabled ? 1 : 0,
                  tint.hue, tint.sat, tint.light, tint.flatten ? 1 : 0, tint.grayscale ? 1 : 0);
    const std::string key = packId + tintKey;
    if (s.any && s.key == key) return;
    gpu.waitIdle(); // the old textures may still be in a frame in flight
    s.key = key;
    s.any = true;
    int found = 0;
    for (int i = 0; i < kCount; ++i) {
        s.glyphs[i] = PackGlyph{};
        s.loaded[i] = false;
        const std::string path = resolveGlyphPath(assetsBase, packId, kFiles[i]);
        if (path.empty()) continue;
        s.loaded[i] = loadMaybeAdaptiveIcon(s.glyphs[i].texture, gpu, ren, path,
                                            &s.glyphs[i].adaptive, 128);
        found += s.loaded[i] ? 1 : 0;
        const auto slot = static_cast<PackSlot>(i);
        const bool chrome = slot == PackSlot::Music || slot == PackSlot::Spotify
            || slot == PackSlot::YouTube || slot == PackSlot::Wifi
            || slot == PackSlot::ViewGrid || slot == PackSlot::ViewCover;
        // One-colour glyphs follow the bar's ink instead.
        if (s.loaded[i] && chrome && tint.enabled && !s.glyphs[i].adaptive) {
            bool adaptive = false;
            loadMaybeAdaptiveIcon(s.glyphs[i].tinted, gpu, ren, path, &adaptive, 128,
                                  nullptr, nullptr, &tint);
        }
    }
    DebugLog::log("[icon-pack] chrome glyphs pack=%s found=%d", packId.c_str(), found);
}

void forgetPackGlyphs() {
    store().any = false;
}

void drawPackGlyph(nxui::Renderer& ren, const PackGlyph& glyph,
                   const nxui::Rect& box, const nxui::Color& ink, bool chromeTint) {
    const nxui::Texture& t = chromeTint && glyph.tinted.valid() ? glyph.tinted : glyph.texture;
    if (!t.valid() || t.width() <= 0 || t.height() <= 0) return;
    const float k = std::min(box.width / t.width(), box.height / t.height());
    const float w = t.width() * k, h = t.height() * k;
    const nxui::Color tint = glyph.adaptive ? ink : nxui::Color::white().withAlpha(ink.a);
    ren.drawTexture(&t, {box.x + (box.width - w) * 0.5f, box.y + (box.height - h) * 0.5f, w, h},
                    tint);
}

} // namespace switchu::icons
