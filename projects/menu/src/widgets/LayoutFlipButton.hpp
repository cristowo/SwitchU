#pragma once

#include "AdaptiveIconLoad.hpp"

#include <nxui/widgets/GlassWidget.hpp>
#include <nxui/core/Font.hpp>
#include <nxui/core/GpuDevice.hpp>
#include <nxui/core/Texture.hpp>
#include <nxui/Theme.hpp>
#include <cstdint>
#include <string>

namespace nxui { class Renderer; }
class DateTimeWidget;

// Goes through the views of HOME. It covers the clock's pill and draws only its icon,
// beside the time (DateTimeWidget::iconRect): one pill, one focus ring.
class LayoutFlipButton : public nxui::GlassWidget {
public:
    LayoutFlipButton();

    void setTheme(const nxui::Theme* theme) { m_theme = theme; }
    void setClock(const DateTimeWidget* clock) { m_clock = clock; }
    enum class View { Grid, Row, Cartridges }; // in the order it goes through them
    void setView(View view, bool hasCartridges); // (a card case has no grid of them)
    /// Load icon from disk. Mono glyphs adapt to chrome; colour icons stay as-is
    /// unless colour-contrast adapt forces a black/white silhouette.
    void ensureIcon(nxui::GpuDevice& gpu, nxui::Renderer& ren, const std::string& path);
    /// Force a reload (icon pack switch).
    void reloadIcon(nxui::GpuDevice& gpu, nxui::Renderer& ren, const std::string& path);
    void setColourIconContrast(bool enabled);
    void setIconHslAdjust(const switchu::icons::HslAdjust& adj);
    // Prefer Material Icons over PNG when set (HOME chrome).
    void setIconFont(nxui::Font* font) { m_iconFont = font; }
    void setMaterialCodepoint(std::uint32_t cp) { m_materialCp = cp; }

protected:
    void onRender(nxui::Renderer& ren) override; // no glass of its own
    void onUpdate(float dt) override;

private:
    View next() const { // where it goes from here
        return m_view == View::Grid ? View::Row
             : m_view == View::Row && m_hasCartridges ? View::Cartridges : View::Grid;
    }
    void refreshAccessibility();
    void drawFallbackIcon(nxui::Renderer& ren, const nxui::Color& ink, float scale);
    void resolveDrawStyle(nxui::Color& ink, const nxui::Texture*& tex) const;

    // Short glyph pulse when the view actually flips, mirroring the tile morph.
    static constexpr float kPulseDuration = 0.34f;
    float m_pulseT = kPulseDuration;
    bool  m_pulseArmed = false;

    const nxui::Theme* m_theme = nullptr;
    const DateTimeWidget* m_clock = nullptr;
    nxui::Font* m_iconFont = nullptr;
    std::uint32_t m_materialCp = 0;
    View m_view = View::Grid;
    bool m_hasCartridges = true;
    nxui::Texture m_icon;
    nxui::Texture m_iconContrastMask;
    float m_iconMeanLuma = 0.5f;
    std::string m_iconPath;
    bool m_iconLoadAttempted = false;
    bool m_iconAdaptive = false;
    bool m_colourContrastAdapt = true;
    switchu::icons::HslAdjust m_hslAdjust;
};
