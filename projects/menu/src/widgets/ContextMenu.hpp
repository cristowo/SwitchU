#pragma once

#include <nxui/widgets/GlassWidget.hpp>
#include <nxui/core/Animation.hpp>
#include <nxui/core/Font.hpp>
#include <nxui/core/Input.hpp>
#include <nxui/Theme.hpp>
#include "ColorPalette.hpp"
#include "core/AppLayoutMode.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

class ContextMenu final : public nxui::GlassWidget {
public:
    struct Item {
        std::string label;
        std::function<void()> onPress;
        bool enabled = true;
        std::string value = {};      // on the right: what it is set to now
        std::uint32_t glyph = 0;     // Material Icons, before the label
        bool newGroup = false;       // a line above it
        bool destructive = false;    // red: it deletes something
    };

    using VoidCallback = std::function<void()>;

    ContextMenu();

    void setFont(nxui::Font* font) { m_font = font; }
    void setSmallFont(nxui::Font* font) { m_smallFont = font; }
    void setIconFont(nxui::Font* font) { m_iconFont = font; }
    void setTheme(const nxui::Theme* theme) { m_theme = theme; }
    void setCanvasSize(float width, float height) {
        m_canvasW = width > 1.f ? width : 1280.f;
        m_canvasH = height > 1.f ? height : 720.f;
    }
    void onNavigate(VoidCallback callback) { m_onNavigate = std::move(callback); }
    void onActivate(VoidCallback callback) { m_onActivate = std::move(callback); }
    void onClose(VoidCallback callback) { m_onClose = std::move(callback); }

    // The same title while it is up refreshes the list in place.
    void show(const nxui::Rect& anchor, std::string title,
              std::vector<Item> items, int selected = 0,
              VoidCallback onCancel = {});
    // Grid size picker: the D-pad grows or shrinks a mini grid (left/right
    // columns, up/down rows); every step calls onChange. A keeps the size,
    // B puts back the one it opened with.
    void showGridPicker(const nxui::Rect& anchor, std::string title,
                        int columns, int rows,
                        std::function<void(int, int)> onChange);
    // After showGridPicker. Follow: − jumps back to the given grid and
    // reports 0×0 ("follow it"); `label` names that state on the picker.
    void setGridPickerFollow(int columns, int rows, bool following, std::string label);
    // After showGridPicker: sizes it rejects cannot be stepped to.
    void setGridPickerLimit(std::function<bool(int, int)> allowed) {
        m_pickAllowed = std::move(allowed);
    }
    bool isGridPicker() const { return m_active && m_gridPicker; }
    bool gridPickerCanFollow() const { return isGridPicker() && m_pickFollowColumns > 0; }
    // One game's shell and its colour (ContextMenuShells.cpp).
    struct ShellPicker {
        std::vector<std::pair<RowShape, std::string>> shells;
        // What it can be besides a colour (kShell...Color); none of them, it has no colour to choose.
        ColorPalette::Choices first;
        RowShape shell = RowShape::Cartridge;            // now
        int color = kShellSameColor;
        // The game in that shell, as large as it fits there.
        std::function<void(nxui::Renderer&, const nxui::Rect&, RowShape, int, float opacity)> draw;
        std::function<nxui::Color(RowShape, int)> colorOf;
        std::function<void(RowShape, int)> onChoose; // A, with this closed already
    };
    void showShellPicker(ShellPicker picker);
    bool isShellPicker() const { return m_active && m_shells.has_value(); }
    bool picksColors() const { return isShellPicker() && !m_shells->first.empty(); }
    const ColorPalette& palette() const { return m_palette; } // over it, for any other colour
    bool wantsFastNavRepeat() const override { return m_palette.onSlider(); }
    void hide(bool notify = true);
    bool isActive() const { return m_active; }
    int selectedIndex() const { return m_selected; }

    void handleTouch(nxui::Input& input);
    void update(float dt) override;
    void render(nxui::Renderer& renderer) override;

private:
    nxui::Rect itemRect(int visibleIndex) const;
    void moveSelection(int direction);
    void activateSelected();
    void cancel();
    void keepSelectedVisible();
    int firstEnabled(int preferred) const;
    void place(const nxui::Rect& anchor, float panelHeight, bool animate = true);
    void stepGrid(int columns, int rows);
    nxui::Rect gridScreenRect() const;
    void renderGridPicker(nxui::Renderer& renderer, float reveal);

    nxui::Font* m_font = nullptr;
    nxui::Font* m_smallFont = nullptr;
    nxui::Font* m_iconFont = nullptr;
    const nxui::Theme* m_theme = nullptr;
    std::string m_title;
    std::vector<Item> m_items;
    int m_selected = 0;
    int m_scroll = 0;
    int m_visibleItems = 0;
    bool m_active = false;
    int m_touchItem = -1;
    bool m_touchSeen = false; // the press began with the menu up
    bool m_touchWasSelected = false;
    VoidCallback m_onCancel;
    VoidCallback m_onNavigate;
    VoidCallback m_onActivate;
    VoidCallback m_onClose;
    nxui::AnimatedFloat m_reveal{0.f};
    bool m_gridPicker = false;
    int m_pickColumns = 1;
    int m_pickRows = 1;
    int m_pickStartColumns = 1;
    int m_pickStartRows = 1;
    std::function<void(int, int)> m_onGridChange;
    // Each size rebuilds HOME: the one the player stops at, not those on the way.
    float m_pickWait = 0.f; // until it is applied; 0, it is
    void applyPick();
    std::function<bool(int, int)> m_pickAllowed;
    int m_pickFollowColumns = 0;  // 0: no follow mode
    int m_pickFollowRows = 0;
    bool m_pickFollowing = false;
    bool m_pickStartFollowing = false;
    std::string m_pickFollowLabel;
    void followGrid();
    std::optional<ShellPicker> m_shells;
    // Its colours: `first`, those with a name (the last seven in a second line,
    // and after them the way to the palette) and one of the player's, if it has it.
    static constexpr int kMoreColors = -1000;
    ColorPalette::Choices m_colors;
    ColorPalette m_palette;
    void setShellColor(int color);
    void openShellPalette();
    void paletteDid(ColorPalette::Did did);
    int m_shellAt = 0, m_colorAt = 0; // chosen, of each list
    bool m_onColors = false;          // where the D-pad is
    int m_shellColumns = 10;
    int shellLines() const;
    bool colorIsLower(int index) const;
    int colorColumn(int index) const;
    std::string shellPickName() const;
    nxui::Rect shellCardRect(int index) const;
    nxui::Rect colorDotRect(int index) const;
    void stepShell(int columns, int rows);
    void keepShell();
    void tapShell(float x, float y);
    void renderShellPicker(nxui::Renderer& renderer, float reveal);
    float m_canvasW = 1280.f;
    float m_canvasH = 720.f;

    static constexpr float kPanelWidth = 312.f;
    static constexpr float kValuePanelWidth = 400.f; // with values on the right
    static constexpr float kPanelPadding = 14.f;
    static constexpr float kTitleHeight = 34.f;
    static constexpr float kItemHeight = 48.f;
    static constexpr float kItemGap = 6.f;
    static constexpr int kMaximumVisibleItems = 10;
    static constexpr int kPickMaxColumns = 8;
    static constexpr int kPickMaxRows = 5;
    static constexpr float kPickScreenW = 224.f;  // 16:9, like HOME
    static constexpr float kPickScreenH = 126.f;
    static constexpr float kPickGap = 5.f;
    static constexpr float kPickArrow = 20.f;   // band for each arrow
    static constexpr float kPickLabelHeight = 44.f;
};
