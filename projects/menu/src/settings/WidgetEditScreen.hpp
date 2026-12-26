#pragma once
// Adding a HOME widget and changing one: the same screen. Adding lists the
// kinds on the left; one that exists has there what a game has: what it is and
// how it is on HOME, its size and, a photo, its frame and its artwork.

#include "ShellRows.hpp"
#include "TabbedOverlayScreen.hpp"
#include "widgets/WidgetFace.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

class WidgetEditScreen final : public TabbedOverlayScreen {
public:
    using Widget = switchu::widgets::Widget;
    using Size = switchu::widgets::WidgetSize;

    /// Where a widget goes: its page (from 0) and top left cell there.
    struct Place {
        int page = 0, cell = 0;
        bool moved = false; // no room where it was asked
    };
    enum class Ask {
        InstalledGame, SearchName, SdPicture, OtherPicture, Logo, // photo
        LaunchGame,
        FixPlaylist, RefreshPlaylist, AllPlaylists,
        Write, Name, Date, // note, countdown
        Move, Remove,
    };
    /// A picture a photo has for one of its formats, or its logo (none given).
    struct Art {
        std::string path;    // empty: none yet
        bool own = false;    // chosen for this photo; if not, its game's
        bool inUse = false;
    };
    using Format = std::optional<switchu::widgets::PhotoArt>;
    /// What the menu does for the screen.
    struct Host {
        const switchu::widgets::FaceLive* live = nullptr;
        std::function<switchu::widgets::WidgetFace(const Widget&)> face; // with its pictures
        std::function<Place(const Widget&)> place;
        std::function<std::vector<bool>(int page, std::uint32_t ignoring)> taken;
        std::function<void(const Widget&)> add;    // the new one, chosen
        std::function<void(const Widget&)> look;   // its size and style, chosen
        std::function<void(const Widget&)> change; // how its photo sits, as it moves
        std::function<void(Ask, const Widget&)> ask;
        std::function<std::string(std::uint64_t)> gameTitle; // empty: not installed
        std::function<nxui::Texture*()> photo;     // the open photo, large; null: not yet
        std::function<Art(const Widget&, Format)> art;
        std::function<nxui::Texture*(const std::string&)> picture; // small; null: not yet
        std::function<void(const Widget&, Format)> clearArt;
        std::function<unsigned(const Widget&)> hiddenViews; // homeViewBit()
        std::function<void(const Widget&, unsigned)> hide;
        std::function<std::vector<settings::shells::GroupTick>(const Widget&)> groups;
        std::function<void(const Widget&, int group, bool in)> setGroup;
    };

    WidgetEditScreen();
    void setHost(Host host) { m_host = std::move(host); }
    /// The grid of the view on screen; one row has only one size, of `rowAspect`.
    void setGrid(int columns, int rows, AppLayoutMode mode, float rowAspect) {
        m_columns = columns;
        m_rows = rows;
        m_mode = mode;
        m_rowAspect = rowAspect;
    }
    void openToAdd();
    void openToEdit(const Widget& widget, bool atContent);
    /// Just its picture, the whole screen; any button goes back.
    void openPhoto(const Widget& widget);
    void render(nxui::Renderer& ren) override;
    /// The one being edited changed (a picture chosen, a text written).
    void refresh(const Widget& widget);
    std::uint32_t widgetId() const { return m_adding ? 0 : m_widget.id; }

    static std::string typeName(switchu::widgets::WidgetType type);
    static std::uint32_t typeGlyph(switchu::widgets::WidgetType type);
    /// A playlist is either kind: one of yours pinned, or going through them.
    static bool isPinned(const Widget& widget);
    /// The names of its styles (none: it has one), a photo's frame among them if
    /// `framed`; and what its border or frame can be besides a colour (none: it has no colour).
    static std::vector<std::string> stylesOf(const Widget& widget, bool framed);
    static ColorPalette::Choices borderChoices(const Widget& widget);
    /// One as large as it fits there; where it was drawn.
    static nxui::Rect drawWidget(nxui::Renderer& ren, const Widget& widget, const switchu::widgets::WidgetFace& face,
                                 const switchu::widgets::FaceLive& live, const nxui::Rect& area, bool centred,
                                 const nxui::Theme& theme, float opacity);

protected:
    void buildTabs() override;
    float overlayHeaderHeight() const override { return 124.f; }
    float overlayTabWidth() const override { return 282.f; }
    void drawOverlayHeader(nxui::Renderer& ren, const nxui::Rect& panel, float opacity) override;
    ColorPalette::Request askBorder(std::string title);
    bool usesCustomContentLayout() const override { return m_photo || m_adding || m_tabIndex == m_lookTab; }
    void drawCustomContent(nxui::Renderer& ren, const nxui::Rect& panel, const nxui::Rect& content,
                           float opacity) override;
    void onContentUpdate(float dt) override;
    bool handleCustomPressA() override;
    bool handleCustomPressB() override;
    bool handleCustomTouch(nxui::Input& input, const nxui::Rect& panel, const nxui::Rect& tabs,
                           const nxui::Rect& content) override;
    bool handleCustomNavLeft() override { return usesCustomContentLayout() && step(-1); }
    bool handleCustomNavRight() override;
    bool handleCustomNavUp() override { return usesCustomContentLayout() && changeRow(0); }
    bool handleCustomNavDown() override { return usesCustomContentLayout() && changeRow(1); }

private:
    void syncDraft();   // adding: the kind on the left is the one drawn
    void loadChoices(); // the sizes and styles of m_widget
    bool step(int delta);
    bool changeRow(int row);
    void pickSize(int index);
    void pickStyle(int index);
    void announceChoice();
    std::vector<std::string> styleNames() const { return stylesOf(m_widget, m_adding); } // (then it has a page of its own)
    int shape() const;  // of the tile: 0 square, 1 wide, 2 tall
    bool isPlainPhoto() const { return m_widget.type == switchu::widgets::WidgetType::ImagePin && !isPinned(m_widget); }
    Tab mainTab();
    void addContent(Tab& tab);
    void addOnHome(Tab& tab);
    Tab frameTab();
    Tab artworkTab();
    SettingItem askRow(const std::string& label, const std::string& description,
                       const std::string& button, Ask ask);

    Host m_host;
    Widget m_widget;
    bool m_adding = true;
    bool m_photo = false;
    bool m_stale = false; // its rows are built again on the next frame
    int m_draftTab = -1;
    int m_lookTab = 1; // editing: the one of its size and style
    std::vector<switchu::widgets::WidgetType> m_types; // adding: one per tab
    std::vector<Size> m_sizes;
    int m_sizeIndex = 0;
    int m_savedSize = -1; // the one it has on HOME; -1 adding
    int m_row = 0;        // 0 sizes, 1 styles
    int m_columns = 5, m_rows = 3;
    AppLayoutMode m_mode = AppLayoutMode::Grid;
    float m_rowAspect = 1.f;
    std::vector<nxui::Rect> m_sizeChips, m_stylePills; // as drawn, for touch
    nxui::Rect m_tile{};
};
