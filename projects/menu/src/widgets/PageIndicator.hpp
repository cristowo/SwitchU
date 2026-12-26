#pragma once
#include <nxui/widgets/GlassWidget.hpp>
#include <nxui/Theme.hpp>
#include <nxui/core/Font.hpp>

#include <cstdint>
#include <string>
#include <vector>

class PageIndicator : public nxui::GlassWidget {
public:
    PageIndicator();

    void setTheme(const nxui::Theme* theme) { m_theme = theme; }
    void setFont(nxui::Font* font) { m_font = font; }
    // Before the dots, or alone with one page: the group of HOME on screen.
    void setLabel(const std::string& label);
    void setPageCount(int total);
    void setCurrentPage(int page);
    // Keep the glass pill sized to the dots; only the canvas width / Y move.
    // Calling setRect() with a full-width strip stretches the pill until the
    // next setPageCount — orientation reflow must use this instead.
    void placeOnCanvas(float canvasWidth, float y);

    // Folder view tints the active dot with the folder colour.
    void setActiveColor(const nxui::Color& c) { m_activeColor = c; m_hasActiveColor = true; }
    void clearActiveColor() { m_hasActiveColor = false; }
    // A tile on a page map, in cells of the HOME grid.
    struct MiniTile {
        std::uint8_t column = 0, row = 0, columns = 1, rows = 1;
        bool folder = false, widget = false;
    };
    // A page being moved: the dots become a strip of page maps (tile shapes
    // only: far pages have no covers loaded), the moved one lit and breathing
    // with an arrow either side. The pill grows upward; its bottom stays.
    void setEditing(bool editing);
    void setPageMaps(int columns, int rows, std::vector<std::vector<MiniTile>> pages);

protected:
    void onContentRender(nxui::Renderer& ren) override;
    void onUpdate(float dt) override;
    nxui::Vec2 computeContentSize() const override;

private:
    void updateGeometryFromContent();
    bool showingMaps() const { return m_editing && !m_maps.empty(); }
    float miniWidth() const;
    float labelWidth() const;
    void renderMaps(nxui::Renderer& ren);

    // Soft pop on the newly active dot when the page changes, so the pill
    // echoes the sliding page instead of silently re-colouring.
    static constexpr float kDotPopDuration = 0.30f;
    float m_popT = kDotPopDuration;
    bool m_editing = false;
    int m_previous = 0; // the dot glides from here to m_current
    float m_editT = 0.f;

    int m_total   = 1;
    int m_current = 0;
    nxui::Color m_activeColor{};
    bool m_hasActiveColor = false;
    float m_layoutWidth = 1280.f;
    bool m_geometryReady = false;
    const nxui::Theme* m_theme = nullptr;
    nxui::Font* m_font = nullptr;
    std::string m_label;
    std::vector<std::vector<MiniTile>> m_maps;
    int m_mapColumns = 1;
    int m_mapRows = 1;

    static constexpr float kMiniMaxW = 64.f;   // 16:9 like HOME
    static constexpr float kMiniMinW = 26.f;
    static constexpr float kMiniGap = 8.f;
    static constexpr float kStripMaxW = 900.f;
    static constexpr float kLabelScale = 0.72f;
    static constexpr float kLabelMaxW = 180.f;
    static constexpr float kLabelGap = 14.f; // to the dots
};
