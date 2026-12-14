#pragma once
#include "core/WidgetStore.hpp"
#include <functional>

#include "TabbedOverlayScreen.hpp"
#include <nxui/core/Texture.hpp>
#include <cstdint>
#include <optional>

class GameOptionsScreen final : public TabbedOverlayScreen {
public:
    enum class ArtworkKind { Hero, Logo, Icon, Poster, PosterWide, SquareCover };
    struct GameInfo {
        std::uint64_t titleId = 0;
        std::string name;
        std::string version;
        std::string publisher;
        std::string size;                   // empty: not known (yet) or a forwarder
        nxui::Texture* icon = nullptr;
        bool gameCard = false;
        bool suspended = false;
        bool canMove = true;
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
    };

    // What the size preview draws with; looked up each frame (null: not
    // loaded yet, or there is none).
    struct PreviewArt {
        nxui::Texture* icon = nullptr;
        nxui::Texture* hero = nullptr;
        nxui::Texture* logo = nullptr;
        nxui::Texture* poster = nullptr;
    };
    void setPreviewArt(std::function<PreviewArt()> provider) { m_previewArt = std::move(provider); }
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
    void onRename(VoidCb cb) { m_renameCb = std::move(cb); }
    void onToggleSidebar(VoidCb cb) { m_toggleSidebarCb = std::move(cb); }
    void onHide(VoidCb cb) { m_hideCb = std::move(cb); }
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
    // Wide enough for "Data Management" beside its tab icon without shrinking the label.
    float overlayTabWidth() const override { return 282.f; }
    void drawOverlayHeader(nxui::Renderer& ren, const nxui::Rect& panel, float opacity) override;
    bool usesCustomContentLayout() const override { return m_sizeTab >= 0 && m_tabIndex == m_sizeTab; }
    void drawCustomContent(nxui::Renderer& ren, const nxui::Rect& panel, const nxui::Rect& content,
                           float opacity) override;
    // The base calls these on every tab: only the size tab may take them.
    bool handleCustomPressA() override;
    bool handleCustomPressX() override;
    bool handleCustomNavLeft() override { return usesCustomContentLayout() && stepSize(-1); }
    bool handleCustomNavRight() override;
    bool handleCustomNavUp() override { return usesCustomContentLayout() && jumpSizeGroup(-1); }
    bool handleCustomNavDown() override { return usesCustomContentLayout() && jumpSizeGroup(+1); }

private:
    bool stepSize(int delta);
    bool jumpSizeGroup(int delta);
    int m_sizeTab = -1;
    int m_sizeHover = 0;
    std::function<PreviewArt()> m_previewArt;
    GameInfo m_game;
    VoidCb m_moveCb;
    VoidCb m_renameCb;
    VoidCb m_toggleSidebarCb;
    VoidCb m_hideCb;
    IntCb m_resizeCb;
    VoidCb m_closeSoftwareCb;
    VoidCb m_deleteSoftwareCb;
    std::function<void(ArtworkKind)> m_selectArtworkCb;
    std::function<void(ArtworkKind)> m_clearArtworkCb;
    VoidCb m_customizeHeroCb;
    VoidCb m_clearHeroPresentationCb;
};
