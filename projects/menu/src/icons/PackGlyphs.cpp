#include "PackGlyphs.hpp"
#include "IconPackManager.hpp"
#include "core/DebugLog.hpp"
#include "widgets/AdaptiveIconLoad.hpp"

#include <nxui/core/GpuDevice.hpp>
#include <nxui/core/Renderer.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <mutex>
#include <utility>
#include <vector>

namespace switchu::icons {
namespace {
constexpr int kCount = static_cast<int>(PackSlot::Count);
constexpr const char* kFiles[kCount] = {
    "music.png", "spotify.png", "youtube.png", "wifi.png", "battery.png", "charging.png",
    "change_view_grid.png", "change_view_cover.png", "change_view_cartridges.png",
    "settings_system.png", "settings_accessibility.png", "settings_storage.png",
    "settings_audio.png", "settings_display.png", "settings_internet.png",
    "settings_steamgriddb.png", "settings_controllers.png", "settings_bluetooth.png",
    "settings_sleep.png", "settings_about.png",
    "customize_themes.png", "customize_shop.png", "customize_icons.png", "customize_change.png",
    "customize_effects.png", "customize_home.png", "customize_row.png", "customize_folders.png",
    "customize_lock.png",
    "options_game.png", "options_size.png", "options_medals.png",
    "options_widget.png", "options_frame.png",
    "battery100.png", "battery75.png", "battery50.png", "battery25.png", "battery0.png",
};
static_assert(sizeof(kFiles) / sizeof(kFiles[0]) == kCount);

struct Decoded {
    int slot = 0;
    bool tinted = false;
    DecodedAdaptiveIcon icon;
};

struct Store {
    std::array<PackGlyph, kCount> glyphs;
    std::array<bool, kCount> loaded{};
    std::string key; // pack + tint last loaded
    bool any = false;
    // What HOME doesn't show (Settings, the player's untinted marks) comes
    // after it: decoded on a worker, uploaded a couple a frame.
    std::function<void()> restTask;
    std::vector<Decoded> restUpload;

    std::mutex mutex; // the rest: shared with the workers
    std::string aheadKey;
    std::vector<Decoded> ahead;
    unsigned generation = 0;
    std::vector<Decoded> rest;
    std::atomic<bool> restReady{false};
};
// ponytail: leaked on purpose, so no texture outlives the GPU at exit.
Store& store() {
    static Store* s = new Store();
    return *s;
}

std::string glyphKey(const std::string& packId, const HslAdjust& tint) {
    char tintKey[96];
    std::snprintf(tintKey, sizeof(tintKey), "|%d %.4f %.4f %.4f %d %d", tint.enabled ? 1 : 0,
                  tint.hue, tint.sat, tint.light, tint.flatten ? 1 : 0, tint.grayscale ? 1 : 0);
    return packId + tintKey;
}

// CPU and SD only: runs on a worker too. home: what HOME's bars draw; else the rest.
std::vector<Decoded> decodeGlyphs(const std::string& assetsBase, const std::string& packId,
                                  const HslAdjust& tint, bool home) {
    std::vector<Decoded> out;
    std::vector<std::string> files;
    for (int i = 0; i < kCount; ++i) {
        const auto slot = static_cast<PackSlot>(i);
        const bool chrome = slot == PackSlot::Music || slot == PackSlot::Spotify
            || slot == PackSlot::YouTube || slot == PackSlot::Wifi
            || slot == PackSlot::ViewGrid || slot == PackSlot::ViewCover
            || slot == PackSlot::ViewCartridges;
        const bool settings = slot >= PackSlot::SettingsSystem && slot <= PackSlot::OptionsFrame;
        const bool tinted = chrome && tint.enabled; // HOME's copy; menus draw the plain one
        if (home ? settings : !(settings || tinted)) continue;
        out.push_back({i, home && tinted, {}});
        files.push_back(kFiles[i]);
    }
    const auto paths = resolveGlyphPaths(assetsBase, packId, files);
    for (std::size_t i = 0; i < out.size(); ++i)
        if (paths[i].empty() || !decodeMaybeAdaptiveIcon(paths[i], out[i].icon, 128,
                                                         out[i].tinted ? &tint : nullptr))
            out[i].icon.rgba.clear();
    std::erase_if(out, [](const Decoded& d) { return d.icon.rgba.empty(); });
    return out;
}

void upload(Store& s, nxui::GpuDevice& gpu, nxui::Renderer& ren, const Decoded& d) {
    PackGlyph& glyph = s.glyphs[d.slot];
    if (!(d.tinted ? glyph.tinted : glyph.texture)
             .loadFromPixels(gpu, ren, d.icon.rgba.data(), d.icon.w, d.icon.h))
        return;
    if (!d.tinted) glyph.adaptive = d.icon.adaptive;
    s.loaded[d.slot] = true;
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

void predecodePackGlyphs(const std::string& assetsBase, const std::string& packId,
                         const HslAdjust& tint) {
    auto decoded = decodeGlyphs(assetsBase, packId, tint, true);
    Store& s = store();
    std::lock_guard lock(s.mutex);
    s.ahead = std::move(decoded);
    s.aheadKey = glyphKey(packId, tint);
}

void loadPackGlyphs(nxui::GpuDevice& gpu, nxui::Renderer& ren,
                    const std::string& assetsBase, const std::string& packId,
                    const HslAdjust& tint) {
    Store& s = store();
    const std::string key = glyphKey(packId, tint);
    if (s.any && s.key == key) return;
    gpu.waitIdle(); // the old textures may still be in a frame in flight
    s.key = key;
    s.any = true;
    s.glyphs = {};
    s.loaded = {};
    s.restUpload.clear();

    std::vector<Decoded> home;
    bool ahead = false;
    unsigned generation = 0;
    {
        std::lock_guard lock(s.mutex);
        ahead = s.aheadKey == key;
        if (ahead) home = std::move(s.ahead);
        s.ahead.clear(); // used once: the pack's files may change later
        s.aheadKey.clear();
        generation = ++s.generation;
        s.rest.clear();
        s.restReady = false;
    }
    if (!ahead) home = decodeGlyphs(assetsBase, packId, tint, true);
    for (const auto& d : home) upload(s, gpu, ren, d);
    s.restTask = [assetsBase, packId, tint, generation]() {
        auto rest = decodeGlyphs(assetsBase, packId, tint, false);
        Store& st = store();
        std::lock_guard lock(st.mutex);
        if (st.generation != generation) return; // another pack or tint since
        st.rest = std::move(rest);
        st.restReady = true;
    };
    DebugLog::log("[icon-pack] chrome glyphs pack=%s home=%zu ahead=%d",
                  packId.c_str(), home.size(), ahead ? 1 : 0);
}

std::function<void()> takePackGlyphsTask() {
    return std::exchange(store().restTask, nullptr);
}

void uploadPackGlyphs(nxui::GpuDevice& gpu, nxui::Renderer& ren) {
    Store& s = store();
    if (s.restReady.exchange(false)) {
        std::lock_guard lock(s.mutex);
        s.restUpload = std::move(s.rest);
        s.rest.clear();
    }
    for (int n = 0; n < 2 && !s.restUpload.empty(); ++n) {
        upload(s, gpu, ren, s.restUpload.back());
        s.restUpload.pop_back();
    }
}

void forgetPackGlyphs() {
    store().any = false;
}

void drawPackGlyph(nxui::Renderer& ren, const PackGlyph& glyph,
                   const nxui::Rect& box, const nxui::Color& ink, bool chromeTint) {
    // The plain copy of a tinted one comes a moment later: the tinted until then.
    const nxui::Texture& t = glyph.tinted.valid() && (chromeTint || !glyph.texture.valid())
        ? glyph.tinted : glyph.texture;
    if (!t.valid() || t.width() <= 0 || t.height() <= 0) return;
    const float k = std::min(box.width / t.width(), box.height / t.height());
    const float w = t.width() * k, h = t.height() * k;
    const nxui::Color tint = glyph.adaptive ? ink : nxui::Color::white().withAlpha(ink.a);
    ren.drawTexture(&t, {box.x + (box.width - w) * 0.5f, box.y + (box.height - h) * 0.5f, w, h},
                    tint);
}

} // namespace switchu::icons
