#pragma once

#include <nxui/widgets/GlassWidget.hpp>
#include <nxui/core/Animation.hpp>
#include <nxui/core/Font.hpp>
#include <nxui/core/Input.hpp>
#include <nxui/Theme.hpp>
#include "ColorPalette.hpp"

#include <cstdint>
#include <functional>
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
    // After show: the item the player stops at, to see it on HOME behind. B goes
    // back to the one it opened with.
    void onStop(std::function<void(int)> preview) {
        m_onStop = std::move(preview);
        m_stopFirst = m_selected;
    }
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
    // How one thing on HOME looks: the palette, with its Look. `keep` gets the shape
    // and the colour with A, this closed already.
    void showLook(ColorPalette::Request request, std::function<void(int shape, int color)> keep);
    bool isLook() const { return m_active && m_palette.isOpen(); }
    const ColorPalette& palette() const { return m_palette; }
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
    std::function<void(int)> m_onStop;
    int m_stopFirst = 0;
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
    ColorPalette m_palette;
    std::function<void(int, int)> m_keepLook;
    void paletteDid(ColorPalette::Did did);
    nxui::Rect lookRoom() const;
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
