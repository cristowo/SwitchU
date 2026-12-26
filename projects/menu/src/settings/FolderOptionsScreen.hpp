#pragma once

#include "ShellRows.hpp"
#include "GameOptionsScreen.hpp"
#include "TabbedOverlayScreen.hpp"
#include <nxui/core/Texture.hpp>
#include <cstdint>

class FolderOptionsScreen final : public TabbedOverlayScreen {
public:
    struct FolderInfo {
        std::uint32_t id = 0;
        std::string name;
        int itemCount = 0;
        bool onHome = true; // not from inside it
        // Its style and colour: a small picture of them, their names, whether
        // the style is its own.
        std::function<void(nxui::Renderer&, const nxui::Rect&, float opacity)> drawLook;
        std::function<std::string()> lookName;
        std::function<bool()> hasOwnLook;
        std::vector<settings::shells::GroupTick> groups; // HOME's
        // HOME grid span: 0=1x1, 1=2x1, 2=4x2, 3=2x2, 4=2x3 (same as games).
        int tileSizeIndex = 0;
        bool hasCustomIcon = false;
        bool hasCustomSquareCover = false;
        bool hasCustomPoster = false;
        bool hasCustomPosterWide = false;
        bool hasCustomLogo = false;
        bool hasCustomHero = false;
        bool hasHeroPresentation = false;
        bool overrideTitleHeroes = false;
        bool logoFace = false;
    };

    FolderOptionsScreen();

    void setFolder(const FolderInfo& info);
    void onOpen(VoidCb cb) { m_openCb = std::move(cb); }
    void onRename(VoidCb cb) { m_renameCb = std::move(cb); }
    void onMove(VoidCb cb) { m_moveCb = std::move(cb); }
    void onDelete(VoidCb cb) { m_deleteCb = std::move(cb); }
    void onOpenLook(VoidCb cb) { m_openLookCb = std::move(cb); }
    void onResetLook(VoidCb cb) { m_resetLookCb = std::move(cb); }
    void onGroupChange(std::function<void(int group, bool in)> cb) { m_groupCb = std::move(cb); }
    void onTileSizeChange(IntCb cb) { m_tileSizeCb = std::move(cb); }
    using ArtCb = std::function<void(GameOptionsScreen::ArtworkKind)>;
    void onSelectArtwork(ArtCb cb) { m_selectArtworkCb = std::move(cb); }
    void onClearArtwork(ArtCb cb) { m_clearArtworkCb = std::move(cb); }
    void onCustomizeHero(VoidCb cb) { m_customizeHeroCb = std::move(cb); }
    void onClearHeroPresentation(VoidCb cb) { m_clearHeroPresentationCb = std::move(cb); }
    void onOverrideTitleHeroesChange(BoolCb cb) { m_overrideTitleHeroesCb = std::move(cb); }
    void onLogoFaceChange(BoolCb cb) { m_logoFaceCb = std::move(cb); }
    /// Its own art, for the list; null while it loads. Looked up each frame.
    void setPreviewArt(std::function<nxui::Texture*(GameOptionsScreen::ArtworkKind)> provider) {
        m_previewArt = std::move(provider);
    }

protected:
    void buildTabs() override;
    // Matches top/bottom panel padding (~24–30): preview sits at y+24 (92 tall),
    // content starts at kInnerPad + headerH. 110 leaves ~24px under the preview.
    float overlayHeaderHeight() const override { return 110.f; }
    float overlayTabWidth() const override { return 250.f; }
    void drawOverlayHeader(nxui::Renderer& ren, const nxui::Rect& panel,
                           float opacity) override;

private:
    FolderInfo m_folder;
    VoidCb m_openCb;
    VoidCb m_renameCb;
    VoidCb m_moveCb;
    VoidCb m_deleteCb;
    VoidCb m_openLookCb;
    VoidCb m_resetLookCb;
    IntCb m_tileSizeCb;
    std::function<void(int, bool)> m_groupCb;
    ArtCb m_selectArtworkCb;
    ArtCb m_clearArtworkCb;
    VoidCb m_customizeHeroCb;
    VoidCb m_clearHeroPresentationCb;
    BoolCb m_overrideTitleHeroesCb;
    BoolCb m_logoFaceCb;
    std::function<nxui::Texture*(GameOptionsScreen::ArtworkKind)> m_previewArt;
};
