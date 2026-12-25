#include "FolderOptionsScreen.hpp"
#include "SettingItemWidgets.hpp"
#include "ShellRows.hpp"
#include "tabs/TabBuilders.hpp"
#include "widgets/FolderPalette.hpp"
#include "widgets/FolderStyleDraw.hpp"
#include "widgets/ThemeTone.hpp"
#include "core/FolderStore.hpp"
#include "core/GridModel.hpp"
#include <nxui/core/I18n.hpp>
#include <nxui/core/Renderer.hpp>
#include <algorithm>

namespace {

std::string ellipsize(nxui::Font* font, const std::string& text, float maxWidth) {
    return settings::widgets::fitTextToWidth(font, text, 1.f, maxWidth);
}

} // namespace

FolderOptionsScreen::FolderOptionsScreen()
    : TabbedOverlayScreen(ScreenMode::FolderOptions) {
    constexpr float width = 920.f;
    setRect({(1280.f - width) * 0.5f, 32.f, width, 656.f});
}

void FolderOptionsScreen::setFolder(const FolderInfo& info) {
    m_folder = info;
    m_folder.colorIndex = switchu::folders::sanitizeColorIndex(m_folder.colorIndex);
    m_folder.tileSizeIndex = std::clamp(m_folder.tileSizeIndex, 0, 4);
    m_tabs.clear();
    warmup();
}

void FolderOptionsScreen::setGridLabel(const std::string& label) {
    m_folder.gridLabel = label;
    const std::string name = nxui::I18n::instance().tr("folder.size", "Folder grid");
    for (auto& tab : m_tabs)
        for (auto& item : tab.items)
            if (item.label == name)
                item.buttonLabel = label;
}

void FolderOptionsScreen::buildTabs() {
    auto& i18n = nxui::I18n::instance();
    m_tabs.clear();

    // What a game's options have, in the same order; its art, in the other tab.
    Tab main;
    main.name = i18n.tr("folder.tab", "Folder");
    main.glyph = TabGlyph::Folders;

    SettingItem open;
    open.label = i18n.tr("folder.open_title", "Open folder");
    open.buttonLabel = i18n.tr("button.open", "Open");
    open.type = ItemType::Action;
    open.onChange = [this](SettingItem&) { if (m_openCb) m_openCb(); };
    main.items.push_back(std::move(open));

    settings::tabs::addSection(main, i18n.tr("game.on_home", "On HOME"));
    SettingItem rename;
    rename.label = i18n.tr("folder.rename_title", "Folder name");
    rename.buttonLabel = i18n.tr("button.rename", "Rename");
    rename.type = ItemType::Action;
    rename.onChange = [this](SettingItem&) { if (m_renameCb) m_renameCb(); };
    main.items.push_back(std::move(rename));

    if (m_folder.canMove) {
        SettingItem move;
        move.label = i18n.tr("folder.move_title", "Move folder");
        move.buttonLabel = i18n.tr("button.move", "Move");
        move.type = ItemType::Action;
        move.onChange = [this](SettingItem&) { if (m_moveCb) m_moveCb(); };
        main.items.push_back(std::move(move));
    }

    ColorPalette::Request color;
    color.title = i18n.tr("folder.color", "Folder color");
    color.set = [this](int value) {
        m_folder.colorIndex = value;
        if (m_colorCb) m_colorCb(value);
    };
    color.preview = [this](nxui::Renderer& ren, const nxui::Rect& area, const nxui::Theme&, float opacity) {
        drawFolderIn(ren, area, m_folder.colorIndex, opacity);
    };
    const auto syncColor = settings::shells::addColorRow(main, *this,
        i18n.tr("folder.color_desc", "Choose the color used by this folder."), std::move(color),
        [this]() { return m_folder.colorIndex; });
    main.onUpdate = [syncColor](Tab& tab, TabbedOverlayScreen&) { syncColor(tab, false); };

    SettingItem tileSize;
    tileSize.label = i18n.tr("folder.tile_size", "Tile size");
    tileSize.description = i18n.tr(
        "folder.tile_size_desc",
        "Change folder tile size on HOME.");
    tileSize.type = ItemType::Selector;
    tileSize.options = {"1x1", "2x1", "4x2", "2x2", "2x3"};
    tileSize.intVal = m_folder.tileSizeIndex;
    tileSize.onChange = [this](SettingItem& self) {
        m_folder.tileSizeIndex = std::clamp(self.intVal, 0, 4);
        if (m_tileSizeCb) m_tileSizeCb(m_folder.tileSizeIndex);
    };
    main.items.push_back(std::move(tileSize));

    settings::tabs::addSection(main, i18n.tr("folder.inside", "Inside"));
    SettingItem size;
    size.label = i18n.tr("folder.size", "Folder size");
    size.description = i18n.tr(
        "folder.size_desc", "Changes the size and number of icons.");
    // Same picker as HOME's grid; setGridLabel keeps the button current.
    size.type = ItemType::Action;
    size.buttonLabel = m_folder.gridLabel;
    size.onChange = [this](SettingItem&) {
        if (m_gridPickCb) m_gridPickCb();
    };
    main.items.push_back(std::move(size));

    main.items.push_back(movedRow(
        i18n.tr("folder.all_folders", "Style, view and cover of every folder"), kFoldersTab));

    settings::tabs::addSection(main, i18n.tr("folder.danger_zone", "Remove"));
    SettingItem erase;
    erase.label = i18n.tr("folder.delete", "Delete folder");
    erase.buttonLabel = i18n.tr("button.delete", "Delete");
    erase.description = i18n.tr("folder.delete_desc", "Games inside will return to HOME.");
    erase.type = ItemType::Action;
    erase.destructive = true;
    erase.onChange = [this](SettingItem&) { if (m_deleteCb) m_deleteCb(); };
    main.items.push_back(std::move(erase));
    m_tabs.push_back(std::move(main));

    Tab artwork;
    artwork.name = i18n.tr("themeshop.tabs.artwork", "Artwork");
    artwork.glyph = TabGlyph::SteamGridDb;

    // Invoke member callbacks at click time — setFolder/buildTabs often runs
    // before showFolderContextMenu rebinds onCustom*Select, and capturing the
    // VoidCb by value left rows dead or wired to the previous folder (search leak).
    using ArtAction = GameOptionsScreen::ArtworkKind;
    auto addArtRow = [this, &artwork, &i18n](const char* labelKey,
                                             const char* label,
                                             const char* descKey,
                                             const char* desc,
                                             bool hasArt,
                                             ArtAction action) {
        SettingItem row;
        row.label = i18n.tr(labelKey, label);
        row.buttonLabel = i18n.tr("button.select", "Select");
        if (hasArt) {
            row.secondaryButtonLabel = i18n.tr("button.clear_x", "×");
            row.onSecondary = [this, action](SettingItem&) {
                switch (action) {
                    case ArtAction::Hero:
                        if (m_customHeroClearCb) m_customHeroClearCb();
                        break;
                    case ArtAction::Logo:
                        if (m_customLogoClearCb) m_customLogoClearCb();
                        break;
                    case ArtAction::Poster:
                        if (m_customPosterClearCb) m_customPosterClearCb();
                        break;
                    case ArtAction::PosterWide:
                        if (m_customPosterWideClearCb) m_customPosterWideClearCb();
                        break;
                    case ArtAction::Icon:
                        if (m_customIconClearCb) m_customIconClearCb();
                        break;
                    case ArtAction::SquareCover:
                        if (m_customSquareCoverClearCb) m_customSquareCoverClearCb();
                        break;
                    case ArtAction::None:
                        break;
                }
            };
        }
        row.description = i18n.tr(descKey, desc);
        row.type = ItemType::Action;
        row.thumb = [this, action, hasArt]() {
            return hasArt && m_previewArt ? m_previewArt(action) : nullptr;
        };
        row.onChange = [this, action](SettingItem&) {
            switch (action) {
                case ArtAction::Hero:
                    if (m_customHeroSelectCb) m_customHeroSelectCb();
                    break;
                case ArtAction::Logo:
                    if (m_customLogoSelectCb) m_customLogoSelectCb();
                    break;
                case ArtAction::Poster:
                    if (m_customPosterSelectCb) m_customPosterSelectCb();
                    break;
                case ArtAction::PosterWide:
                    if (m_customPosterWideSelectCb) m_customPosterWideSelectCb();
                    break;
                case ArtAction::Icon:
                    if (m_customIconSelectCb) m_customIconSelectCb();
                    break;
                case ArtAction::SquareCover:
                    if (m_customSquareCoverSelectCb) m_customSquareCoverSelectCb();
                    break;
                case ArtAction::None:
                    break;
            }
        };
        artwork.items.push_back(std::move(row));
    };

    addArtRow("game.steamgriddb.hero", "Hero",
              "game.steamgriddb.hero_desc", "Choose a hero image.",
              m_folder.hasCustomHero, ArtAction::Hero);

    SettingItem customizeHero;
    customizeHero.type = ItemType::Action;
    customizeHero.label = i18n.tr("game.steamgriddb.customize_hero", "Customize Hero");
    customizeHero.buttonLabel = i18n.tr("button.open", "Open");
    if (m_folder.hasHeroPresentation) {
        customizeHero.secondaryButtonLabel = i18n.tr("button.clear_x", "×");
        customizeHero.onSecondary = [this](SettingItem&) {
            if (m_clearHeroPresentationCb) m_clearHeroPresentationCb();
        };
    }
    customizeHero.description = i18n.tr(
        "folder.customize_hero_desc",
        "Crop and pan this folder's hero.");
    customizeHero.indentLevel = 3; // under the hero's text
    customizeHero.enabled = m_folder.hasCustomHero;
    customizeHero.onChange = [this](SettingItem&) {
        if (m_customizeHeroCb) m_customizeHeroCb();
    };
    artwork.items.push_back(std::move(customizeHero));

    SettingItem overrideHeroes;
    overrideHeroes.label = i18n.tr("folder.override_title_heroes", "Override Title Heroes");
    overrideHeroes.description = i18n.tr(
        "folder.override_title_heroes_desc",
        "Use folders hero for all folder items.");
    overrideHeroes.type = ItemType::Toggle;
    overrideHeroes.indentLevel = 3;
    overrideHeroes.boolVal = m_folder.overrideTitleHeroes;
    overrideHeroes.anim01 = overrideHeroes.boolVal ? 1.f : 0.f;
    overrideHeroes.enabled = m_folder.hasCustomHero;
    overrideHeroes.onChange = [this](SettingItem& self) {
        m_folder.overrideTitleHeroes = self.boolVal;
        if (m_overrideTitleHeroesCb) m_overrideTitleHeroesCb(m_folder.overrideTitleHeroes);
    };
    artwork.items.push_back(std::move(overrideHeroes));

    addArtRow("game.steamgriddb.logo", "Logo",
              "game.steamgriddb.logo_desc", "Choose a logo.",
              m_folder.hasCustomLogo, ArtAction::Logo);

    SettingItem logoFace;
    logoFace.label = i18n.tr("folder.logo_face", "Logo as folder face");
    logoFace.description = i18n.tr(
        "folder.logo_face_desc",
        "Shows the logo on the folder instead of its covers and name.");
    logoFace.type = ItemType::Toggle;
    logoFace.boolVal = m_folder.logoFace;
    logoFace.anim01 = logoFace.boolVal ? 1.f : 0.f;
    logoFace.indentLevel = 3;
    logoFace.enabled = m_folder.hasCustomLogo;
    logoFace.onChange = [this](SettingItem& self) {
        m_folder.logoFace = self.boolVal;
        if (m_logoFaceCb) m_logoFaceCb(m_folder.logoFace);
    };
    artwork.items.push_back(std::move(logoFace));
    addArtRow("game.steamgriddb.poster", "Poster",
              "game.steamgriddb.poster_desc", "Tall art in single-row and 2x3.",
              m_folder.hasCustomPoster, ArtAction::Poster);
    // Always list Poster wide (same as Square cover) so it can be set
    // before/after resizing; art still applies on 2x1 / 4x2 faces.
    addArtRow("game.steamgriddb.poster_wide", "Poster wide",
              "game.steamgriddb.poster_wide_desc",
              "Landscape grid art for 2x1 / 4x2 tiles.",
              m_folder.hasCustomPosterWide, ArtAction::PosterWide);
    addArtRow("game.steamgriddb.icon", "Replacement icon",
              "game.steamgriddb.icon_desc", "Applies to 1x1 and 2x2.",
              m_folder.hasCustomIcon, ArtAction::Icon);
    // Always list Square cover (same as titles) so it can be set before/after
    // resizing; art still applies on 1x1 / 2x2 faces.
    addArtRow("game.steamgriddb.square_cover", "Square cover",
              "game.steamgriddb.square_cover_desc",
              "Applies to 1x1 and 2x2.",
              m_folder.hasCustomSquareCover, ArtAction::SquareCover);
    m_tabs.push_back(std::move(artwork));

    rebuildTabBar();
    rebuildContentItems();
}

void FolderOptionsScreen::drawFolderIn(nxui::Renderer& ren, const nxui::Rect& area, int color, float opacity) const {
    const float side = std::min({area.width, area.height, 220.f});
    const nxui::Vec2 mid = area.center();
    const nxui::Rect shell{mid.x - side * 0.5f, mid.y - side * 0.5f, side, side};
    switchu::folders::FolderStyleDrawArgs preview;
    preview.renderer = &ren;
    preview.bounds = shell;
    preview.scale = shell.width / 92.f;
    preview.radius = 18.f * preview.scale;
    preview.opacity = opacity;
    preview.styleIndex = m_folder.styleIndex;
    preview.accent = switchu::folders::colorForIndex(
        switchu::tones::apply(color, folderTitleId(m_folder.id)));
    preview.themeMode = m_theme->mode;
    preview.drawName = false;
    preview.showCover = m_folder.showCover;
    preview.cover = (m_folder.cover && m_folder.cover->valid()) ? m_folder.cover : nullptr;
    preview.schematicPlaceholder = preview.cover == nullptr
        || m_folder.styleIndex == switchu::folders::kFolderStyleCase;
    switchu::folders::drawFolderStyle(preview);
}

void FolderOptionsScreen::drawOverlayHeader(nxui::Renderer& ren,
                                             const nxui::Rect& panel,
                                             float opacity) {
    if (!m_theme || !m_font || !m_smallFont)
        return;

    const nxui::Rect shell{panel.x + 30.f, panel.y + 24.f, 92.f, 92.f};
    drawFolderIn(ren, shell, m_folder.colorIndex, opacity);
    const float textX = shell.right() + 24.f;
    const float textW = std::max(0.f, panel.right() - 30.f - textX);
    ren.drawText(ellipsize(m_font, m_folder.name, textW),
                 {textX, panel.y + 38.f}, m_font,
                 m_theme->textPrimary.withAlpha(opacity), 1.f);
    const std::string count = std::to_string(m_folder.itemCount) + " " +
        nxui::I18n::instance().tr("folder.items", "items");
    ren.drawText(count, {textX, panel.y + 82.f}, m_smallFont,
                 m_theme->textSecondary.withAlpha(opacity), 0.82f);
}
