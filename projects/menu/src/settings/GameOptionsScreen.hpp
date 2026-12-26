#pragma once
#include "ShellRows.hpp"
#include "core/AppLayoutMode.hpp"
#include "core/WidgetStore.hpp"
#include "widgets/LaunchMotion.hpp"
#include <functional>

#include "TabbedOverlayScreen.hpp"
#include <nxui/core/Texture.hpp>
#include <array>
#include <cstdint>
#include <optional>

class GameOptionsScreen final : public TabbedOverlayScreen {
public:
    // None: the game's own icon.
    enum class ArtworkKind { Hero, Logo, Icon, Poster, PosterWide, SquareCover, None };
    struct GameInfo {
        std::uint64_t titleId = 0;
        std::string name;
        std::string version;
        std::string publisher;
        std::string size;                   // empty: not known (yet) or a forwarder
        nxui::Texture* icon = nullptr;
        bool gameCard = false;
        bool suspended = false;
        bool canMove = true;                // on HOME, not in a folder
        unsigned hiddenViews = 0;           // of HOME's views (homeViewBit), those it is hidden from
        std::vector<settings::shells::GroupTick> groups; // HOME's
        bool canResize = true;
        bool onSidebar = false;             // one of the side panel's buttons
        bool sidebarFull = false;           // the panel has no room for another
        std::optional<std::uint64_t> playSeconds; // the HOME user's (no tab without)
        int sizeIndex = 0;                  // into sizes: the current one
        std::vector<switchu::widgets::WidgetSize> sizes{{1, 1}}; // what fits the grid
        int gridColumns = 5;
        int gridRows = 3;
        bool wideTile = false;              // its size shows the hero
        bool hasHeroArt = false;
        bool hasHeroPresentation = false;
        bool hasLogoArt = false;
        bool hasIconArt = false;
        bool hasPosterArt = false;
        bool hasPosterWideArt = false;
        bool hasSquareCoverArt = false;
        // Its cartridge, or box: as it is now, and its name.
        std::function<void(nxui::Renderer&, const nxui::Rect&, float opacity)> drawLook;
        std::function<std::string()> lookName;
        std::function<bool()> hasOwnLook; // not the usual one
        bool ownShellsShown = false; // HOME's view shows each game's
        std::function<bool()> isBox; // HOME shows it in one, or would
        std::function<BoxInside()> boxInside;
        std::function<bool()> insideDiffers; // not all of the games have the same
    };

    /// The one of its covers that its square tiles, or (Wide) the wide ones, show;
    /// None among the wide ones: there is not any.
    static ArtworkKind faceOf(std::uint64_t titleId, RowShape art);
    // What the size preview draws with; looked up each frame (null: not
    // loaded yet, or there is none).
    void setPreviewArt(std::function<nxui::Texture*(ArtworkKind)> provider) {
        m_previewArt = std::move(provider);
    }
    /// The player picked another of the covers this shape has.
    void onChooseCover(std::function<void(ArtworkKind)> cb) { m_chooseCoverCb = std::move(cb); }
    /// HOME's background changes (or not) with this game.
    void onBackgroundToggle(BoolCb cb) { m_backgroundCb = std::move(cb); }
    bool sizePreviewShown() const { return m_active && m_sizeTab >= 0 && m_tabIndex == m_sizeTab; }

    GameOptionsScreen();

    void setGame(const GameInfo& info);
    void setGameIcon(nxui::Texture* icon) { m_game.icon = icon; }
    /// The size arrives from a worker after the menu opens.
    void setGameSize(const std::string& size) {
        m_game.size = size;
        refreshArtworkPresence(m_game.hasHeroArt, m_game.hasLogoArt, m_game.hasIconArt,
                               m_game.hasPosterArt, m_game.hasPosterWideArt,
                               m_game.hasHeroPresentation, m_game.hasSquareCoverArt);
    }
    /// Rebuild SteamGridDB rows so × only appears when that kind has art.
    void refreshArtworkPresence(bool hasHero, bool hasLogo, bool hasIcon,
                                bool hasPoster, bool hasPosterWide,
                                bool hasHeroPresentation = false,
                                bool hasSquareCover = false);
    void onMove(VoidCb cb) { m_moveCb = std::move(cb); }
    /// The window that chooses its cartridge, and back to the usual one.
    void onOpenLook(VoidCb cb) { m_openLookCb = std::move(cb); }
    void onBoxInsideChange(std::function<void(BoxInside)> cb) { m_boxInsideCb = std::move(cb); }
    void onBoxInsideForAll(VoidCb cb) { m_insideForAllCb = std::move(cb); }
    void onResetLook(VoidCb cb) { m_resetLookCb = std::move(cb); }
    void onShowOwnShells(VoidCb cb) { m_showOwnShellsCb = std::move(cb); }
    void onRename(VoidCb cb) { m_renameCb = std::move(cb); }
    void onToggleSidebar(VoidCb cb) { m_toggleSidebarCb = std::move(cb); }
    void onHiddenViewsChange(IntCb cb) { m_hiddenViewsCb = std::move(cb); }
    void onGroupChange(std::function<void(int group, bool in)> cb) { m_groupCb = std::move(cb); }
    void onResize(IntCb cb) { m_resizeCb = std::move(cb); }
    void onCloseSoftware(VoidCb cb) { m_closeSoftwareCb = std::move(cb); }
    void onDeleteSoftware(VoidCb cb) { m_deleteSoftwareCb = std::move(cb); }
    void onSelectArtwork(std::function<void(ArtworkKind)> cb) {
        m_selectArtworkCb = std::move(cb);
    }
    void onClearArtwork(std::function<void(ArtworkKind)> cb) {
        m_clearArtworkCb = std::move(cb);
    }
    void onCustomizeHero(VoidCb cb) { m_customizeHeroCb = std::move(cb); }
    void onClearHeroPresentation(VoidCb cb) {
        m_clearHeroPresentationCb = std::move(cb);
    }

protected:
    void buildTabs() override;
    float overlayHeaderHeight() const override { return 132.f; }
    // Wide enough for the longest tab name of any language beside its icon.
    float overlayTabWidth() const override { return 282.f; }
    void drawOverlayHeader(nxui::Renderer& ren, const nxui::Rect& panel, float opacity) override;
    bool usesCustomContentLayout() const override { return m_sizeTab >= 0 && m_tabIndex == m_sizeTab; }
    void drawCustomContent(nxui::Renderer& ren, const nxui::Rect& panel, const nxui::Rect& content,
                           float opacity) override;
    // The base calls these on every tab: only the size tab may take them.
    bool handleCustomPressA() override;
    bool handleCustomPressX() override;
    bool handleCustomPressY() override;
    bool handleCustomTouch(nxui::Input& input, const nxui::Rect& panel, const nxui::Rect& tabs,
                           const nxui::Rect& content) override;
    bool handleCustomNavLeft() override { return usesCustomContentLayout() && stepSize(-1); }
    bool handleCustomNavRight() override;
    bool handleCustomNavUp() override { return usesCustomContentLayout() && jumpSizeGroup(-1); }
    bool handleCustomNavDown() override { return usesCustomContentLayout() && jumpSizeGroup(+1); }

private:
    VoidCb m_openLookCb;
    VoidCb m_resetLookCb;
    std::function<void(BoxInside)> m_boxInsideCb;
    VoidCb m_insideForAllCb;
    VoidCb m_showOwnShellsCb;
    bool stepSize(int delta);
    bool jumpSizeGroup(int delta);
    int m_sizeTab = -1;
    int m_sizeHover = 0;
    // The cover shown for each shape (square, wide, tall); it may be one the
    // game does not have yet, for X to look for it.
    std::array<ArtworkKind, 3> m_previewKind{};
    void resetPreviewKinds();
    ArtworkKind squareKind() const { return faceOf(m_game.titleId, RowShape::Square); } // (and the header)
    nxui::Texture* artOf(ArtworkKind kind) const;
    bool hasArt(ArtworkKind kind) const;
    // The cover the tiles of a shape really show; None: the game's own icon.
    ArtworkKind usedKind(int face) const;
    void previewCover(int face, ArtworkKind kind);
    void drawCoverBox(nxui::Renderer& ren, const nxui::Rect& box, int face, ArtworkKind used,
                      const std::function<std::string(ArtworkKind)>& nameOf, float opacity);
    std::vector<nxui::Rect> m_sizeChips; // as drawn, for the touch screen
    std::vector<nxui::Rect> m_coverPills; // the cover box's, same order as coversOf()
    std::vector<std::pair<nxui::Rect, nxui::Button>> m_sizeActions; // the buttons under it all
    nxui::Rect m_previewTile{};
    std::function<nxui::Texture*(ArtworkKind)> m_previewArt;
    std::function<void(ArtworkKind)> m_chooseCoverCb;
    BoolCb m_backgroundCb;
    GameInfo m_game;
    VoidCb m_moveCb;
    VoidCb m_renameCb;
    VoidCb m_toggleSidebarCb;
    IntCb m_hiddenViewsCb;
    std::function<void(int, bool)> m_groupCb;
    IntCb m_resizeCb;
    VoidCb m_closeSoftwareCb;
    VoidCb m_deleteSoftwareCb;
    std::function<void(ArtworkKind)> m_selectArtworkCb;
    std::function<void(ArtworkKind)> m_clearArtworkCb;
    VoidCb m_customizeHeroCb;
    VoidCb m_clearHeroPresentationCb;
};
