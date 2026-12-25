#pragma once
// HOME chrome and Settings glyphs an icon pack may bring. Each slot is
// <file> in the pack folder, or whatever pack.json maps it to:
//   "slots": { "wifi": "wifi.png", "charging": "power.png" }
// A slot the pack doesn't bring keeps the built-in drawing.

#include <nxui/core/Texture.hpp>
#include <nxui/core/Types.hpp>
#include "widgets/AdaptiveIconLoad.hpp"
#include <functional>
#include <string>

namespace nxui { class GpuDevice; class Renderer; }

namespace switchu::icons {

enum class PackSlot {
    Music, Spotify, YouTube, Wifi, Battery, Charging,
    ViewGrid,  // Change View while in the cartridges: back to the grid
    ViewCover, // Change View while in the grid: to single-row covers
    ViewCartridges, // Change View while single-row: to the shelves of cartridges
    SettingsSystem, SettingsAccessibility, SettingsStorage, SettingsAudio,
    SettingsDisplay, SettingsInternet, SettingsSteamGridDb, SettingsControllers,
    SettingsBluetooth, SettingsSleep, SettingsAbout,
    // The tabs of Customize, and those of the options of a game, a folder or a widget.
    CustomizeThemes, CustomizeShop, CustomizeIcons, CustomizeChange, CustomizeEffects,
    CustomizeHome, CustomizeRow, CustomizeFolders, CustomizeLock,
    OptionsGame, OptionsSize, OptionsMedals, OptionsWidget, OptionsFrame,
    // The battery by charge: 100 for 75-100 %, 75 for 40-75, 50 for 15-40,
    // 25 for 5-15, 0 below 5. Each shows its own level, so none is filled.
    Battery100, Battery75, Battery50, Battery25, Battery0,
    Count,
};

// Canonical file name, also the pack.json "slots" key without ".png".
const char* packSlotFile(PackSlot slot);

struct PackGlyph {
    nxui::Texture texture;
    nxui::Texture tinted;  // the pack's tint baked in: HOME's bars only (see kChromeTint)
    bool adaptive = false; // one-colour glyph: drawn in the caller's ink
};

// Null when the active pack doesn't bring it.
const PackGlyph* packGlyph(PackSlot slot);

// HOME's glyphs decoded ahead on a worker (no GPU); loadPackGlyphs then only
// uploads them, if it asks for the same pack and tint.
void predecodePackGlyphs(const std::string& assetsBase, const std::string& packId,
                         const HslAdjust& tint);

// Loads what HOME draws of the active pack; a no-op while pack and tint are
// the same. The Settings tabs and the menus' plain copies follow: run the task
// on a worker (empty: none) and call uploadPackGlyphs every frame.
// The tint (the panel's icon colour) is baked into the copies HOME's bars
// draw: music, Wi-Fi, Change View. Menus and the battery keep the artwork.
void loadPackGlyphs(nxui::GpuDevice& gpu, nxui::Renderer& ren,
                    const std::string& assetsBase, const std::string& packId,
                    const HslAdjust& tint);

std::function<void()> takePackGlyphsTask();
void uploadPackGlyphs(nxui::GpuDevice& gpu, nxui::Renderer& ren);

// The next loadPackGlyphs reloads even for the same pack (its pack.json changed).
void forgetPackGlyphs();

// Fitted into `box` keeping its shape; colour artwork keeps its colours.
// chromeTint: HOME's bars, drawn with the pack's tint when it has one.
void drawPackGlyph(nxui::Renderer& ren, const PackGlyph& glyph,
                   const nxui::Rect& box, const nxui::Color& ink, bool chromeTint = false);

} // namespace switchu::icons
