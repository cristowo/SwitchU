#include "GameOptionsScreen.hpp"
#include "tabs/TabBuilders.hpp"
#include "AchievementsScreen.hpp"
#include "SettingItemWidgets.hpp"
#include "ShellRows.hpp"
#include "widgets/GlossyIcon.hpp"
#include "widgets/ThemeTone.hpp"
#include "steamgriddb/SteamGridDbManager.hpp"
#include <nxui/core/Input.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/Renderer.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {

using settings::widgets::tileFace;
using Kind = GameOptionsScreen::ArtworkKind;

// The covers each shape can show, in the order Y goes through them.
const std::vector<Kind>& coversOf(int face) {
    static const std::vector<Kind> kCovers[] = {
        {Kind::SquareCover, Kind::Icon, Kind::None}, {Kind::PosterWide, Kind::Hero}, {Kind::Poster}};
    return kCovers[face];
}

nxui::Rect coverSource(const nxui::Texture& texture, const nxui::Rect& destination) {
    const float w = static_cast<float>(texture.width());
    const float h = static_cast<float>(texture.height());
    if (w <= 0.f || h <= 0.f || destination.width <= 0.f || destination.height <= 0.f)
        return {0.f, 0.f, w, h};
    const float target = destination.width / destination.height;
    if (w / h > target)
        return {(w - h * target) * 0.5f, 0.f, h * target, h};
    return {0.f, (h - w / target) * 0.5f, w, w / target};
}

std::string ellipsize(nxui::Font* font, const std::string& text, float maxWidth, float scale) {
    return settings::widgets::fitTextToWidth(font, text, scale, maxWidth);
}
}

GameOptionsScreen::GameOptionsScreen()
    : TabbedOverlayScreen(ScreenMode::GameOptions) {}

void GameOptionsScreen::setGame(const GameInfo& info) {
    m_game = info;
    m_sizeHover = m_game.sizeIndex;
    resetPreviewKinds();
    m_tabs.clear();
    warmup();
}

void GameOptionsScreen::refreshArtworkPresence(bool hasHero, bool hasLogo, bool hasIcon,
                                               bool hasPoster, bool hasPosterWide,
                                               bool hasHeroPresentation,
                                               bool hasSquareCover) {
    m_game.hasHeroArt = hasHero;
    m_game.hasLogoArt = hasLogo;
    m_game.hasIconArt = hasIcon;
    m_game.hasPosterArt = hasPoster;
    m_game.hasPosterWideArt = hasPosterWide;
    m_game.hasHeroPresentation = hasHeroPresentation;
    m_game.hasSquareCoverArt = hasSquareCover;
    resetPreviewKinds();
    if (!m_active && !m_animating)
        return;
    const int tab = m_tabIndex;
    const int content = m_contentIdx;
    const FocusArea area = m_focusArea;
    buildTabs();
    if (tab >= 0 && tab < (int)m_tabs.size())
        m_tabIndex = tab;
    ensureTabLoaded(m_tabIndex);
    rebuildContentItems();
    const int focusables = focusableCount();
    m_contentIdx = focusables > 0 ? std::clamp(content, 0, focusables - 1) : 0;
    m_focusArea = area;
}

GameOptionsScreen::ArtworkKind GameOptionsScreen::faceOf(std::uint64_t titleId, RowShape art) {
    if (art == RowShape::Wide) {
        const auto wide = SteamGridDbManager::wideFace(titleId);
        return wide == SteamGridDbManager::ArtworkKind::Hero ? Kind::Hero
             : wide == SteamGridDbManager::ArtworkKind::GridWide ? Kind::PosterWide : Kind::None;
    }
    const auto square = SteamGridDbManager::squareFace(titleId);
    return square == SteamGridDbManager::ArtworkKind::GridSquare ? Kind::SquareCover
         : square == SteamGridDbManager::ArtworkKind::Icon ? Kind::Icon : Kind::None;
}

void GameOptionsScreen::resetPreviewKinds() {
    m_previewKind = {squareKind(),
                     SteamGridDbManager::wideFace(m_game.titleId)
                             == SteamGridDbManager::ArtworkKind::Hero
                         ? Kind::Hero : Kind::PosterWide,
                     Kind::Poster};
}

GameOptionsScreen::ArtworkKind GameOptionsScreen::usedKind(int face) const {
    if (face == 1) {
        if (const auto wide = faceOf(m_game.titleId, RowShape::Wide); wide != Kind::None) return wide;
    } else if (face == 2 && m_game.hasPosterArt) {
        return Kind::Poster;
    }
    return squareKind(); // a wide or tall tile without its own shows this
}

nxui::Texture* GameOptionsScreen::artOf(ArtworkKind kind) const {
    auto* texture = m_previewArt && hasArt(kind) ? m_previewArt(kind) : nullptr;
    return texture && texture->valid() ? texture : nullptr;
}

bool GameOptionsScreen::hasArt(ArtworkKind kind) const {
    switch (kind) {
        case Kind::Hero: return m_game.hasHeroArt;
        case Kind::Logo: return m_game.hasLogoArt;
        case Kind::Icon: return m_game.hasIconArt;
        case Kind::Poster: return m_game.hasPosterArt;
        case Kind::PosterWide: return m_game.hasPosterWideArt;
        case Kind::SquareCover: return m_game.hasSquareCoverArt;
        case Kind::None: return true;
    }
    return false;
}

void GameOptionsScreen::buildTabs() {
    auto& i18n = nxui::I18n::instance();
    // buildTabs() is also called when translations are refreshed. Rebuild
    // from a clean snapshot instead of appending to the previous language's
    // tabs, otherwise every language change duplicates the rail.
    m_tabs.clear();

    Tab data;
    data.name = i18n.tr("game.tab_game", "Game");
    data.glyph = TabGlyph::Game;

    if (m_game.suspended) {
        SettingItem close;
        close.label = i18n.tr("game.close_title", "Close software");
        close.buttonLabel = i18n.tr("button.close", "Close");
        close.description = i18n.tr("game.close_desc", "Close the running software. Unsaved progress may be lost.");
        close.type = ItemType::Action;
        close.onChange = [this](SettingItem&) { if (m_closeSoftwareCb) m_closeSoftwareCb(); };
        data.items.push_back(std::move(close));
    }

    settings::tabs::addSection(data, i18n.tr("game.on_home", "On HOME"));
    {
        SettingItem rename;
        rename.label = i18n.tr("game.rename_title", "Rename");
        rename.buttonLabel = i18n.tr("button.rename", "Rename");
        rename.description = i18n.tr("game.rename_desc", "Give this software another name on the HOME menu.");
        rename.type = ItemType::Action;
        rename.onChange = [this](SettingItem&) { if (m_renameCb) m_renameCb(); };
        data.items.push_back(std::move(rename));
    }

    if (m_game.canMove) {
        SettingItem move;
        move.label = i18n.tr("game.move_title", "Move software");
        move.buttonLabel = i18n.tr("button.move", "Move");
        move.description = i18n.tr("game.move_desc", "Move software grid position.");
        move.type = ItemType::Action;
        move.onChange = [this](SettingItem&) { if (m_moveCb) m_moveCb(); };
        data.items.push_back(std::move(move));
    }

    if (m_game.canMove) {
        data.items.push_back(settings::shells::homeViewsRow(!m_game.groups.empty()
            ? i18n.tr("groups.show_in_desc", "Unticked, it leaves that view (+ there brings it back). In its groups it is always seen.")
            : i18n.tr("game.show_in_desc",
                "Untick one and it leaves it, still installed. To bring it back: here, or with + in that view."),
            m_game.hiddenViews, true, [this](unsigned hidden) {
                m_game.hiddenViews = hidden;
                if (m_hiddenViewsCb) m_hiddenViewsCb(static_cast<int>(hidden));
            }));
    }

    {
        SettingItem panel;
        panel.label = m_game.onSidebar ? i18n.tr("game.sidebar_remove_title", "Remove from the panel")
                                       : i18n.tr("game.sidebar_add_title", "Put on the panel");
        panel.description = m_game.onSidebar
            ? i18n.tr("game.sidebar_remove_desc", "Take its button off the side panel.")
            : m_game.sidebarFull
                ? i18n.tr("game.sidebar_full_desc", "The panel holds four. Remove one first.")
                : i18n.tr("game.sidebar_add_desc", "A button for it on the side panel, under the others.");
        panel.buttonLabel = m_game.onSidebar ? i18n.tr("button.remove", "Remove") : i18n.tr("button.add", "Add");
        panel.type = (!m_game.onSidebar && m_game.sidebarFull) ? ItemType::Info : ItemType::Action;
        panel.onChange = [this](SettingItem&) { if (m_toggleSidebarCb) m_toggleSidebarCb(); };
        data.items.push_back(std::move(panel));
    }

    settings::shells::addGroupRows(data, m_game.groups, [this](int group, bool in) {
        m_game.groups[static_cast<std::size_t>(group)].in = in;
        if (m_groupCb) m_groupCb(group, in);
    });

    settings::tabs::addSection(data, i18n.tr("game.danger_zone", "Remove"));
    SettingItem erase;
    erase.label = i18n.tr("game.delete_software", "Delete Software");
    erase.buttonLabel = i18n.tr("button.uninstall", "Uninstall");
    erase.description = m_game.gameCard
        ? i18n.tr("game.delete_gamecard_unavailable", "Game card software cannot be deleted from the console.")
        : i18n.tr("game.delete_software_desc", "Delete software from the console.");
    erase.type = m_game.gameCard ? ItemType::Info : ItemType::Action;
    erase.destructive = !m_game.gameCard;
    erase.onChange = [this](SettingItem&) { if (m_deleteSoftwareCb) m_deleteSoftwareCb(); };
    data.items.push_back(std::move(erase));
    m_tabs.push_back(std::move(data));

    m_sizeTab = -1;
    if (m_game.canResize && m_game.sizes.size() > 1) {
        Tab size;
        size.name = i18n.tr("game.tile_size", "Tile size");
        size.glyph = TabGlyph::TileSize;
        m_sizeTab = static_cast<int>(m_tabs.size());
        m_tabs.push_back(std::move(size));
    }

    Tab artwork;
    artwork.name = i18n.tr("themeshop.tabs.artwork", "Artwork"); // SteamGridDB's
    artwork.glyph = TabGlyph::SteamGridDb;
    if (m_game.drawLook) { // its cartridge, its box... : R's window
        SettingItem look;
        look.type = ItemType::Action;
        look.label = i18n.tr("palette.game_look", "Look of the game");
        look.picture = m_game.drawLook;
        look.extraHeight = 40.f;
        const auto reset = [this](SettingItem&) { if (m_resetLookCb) m_resetLookCb(); };
        look.pencilAndBin(reset);
        look.onChange = [this](SettingItem&) { if (m_openLookCb) m_openLookCb(); };
        artwork.items.push_back(std::move(look));

        SettingItem show;
        show.type = ItemType::Action;
        show.label = i18n.tr("game.own_shells", "Show each game's cartridge");
        show.description = i18n.tr("game.own_shells_desc",
            "The one-row view shows the same one for every game now. This changes it to \"Per game\".");
        show.buttonLabel = i18n.tr("game.own_shells_button", "Turn on");
        show.indentLevel = 3;
        show.onChange = [this](SettingItem&) {
            m_game.ownShellsShown = true;
            if (m_showOwnShellsCb) m_showOwnShellsCb();
        };
        artwork.items.push_back(std::move(show));

        SettingItem inside;
        inside.type = ItemType::Selector;
        inside.label = i18n.tr("launch.inside", "Inside the box");
        inside.description = i18n.tr("launch.inside_desc", "As the game starts, the box can open and show it.");
        inside.options = {i18n.tr("launch.inside_cartridge", "A cartridge"), i18n.tr("launch.inside_disc", "A disc")};
        inside.onChange = [this](SettingItem& self) {
            if (m_boxInsideCb) m_boxInsideCb(self.intVal == 1 ? BoxInside::Disc : BoxInside::Cartridge);
        };
        artwork.items.push_back(std::move(inside));

        SettingItem all;
        all.type = ItemType::Action;
        all.label = i18n.tr("palette.apply_all", "Apply to all");
        all.buttonLabel = i18n.tr("palette.apply", "Apply");
        all.indentLevel = 3;
        all.onChange = [this](SettingItem&) { if (m_insideForAllCb) m_insideForAllCb(); };
        artwork.items.push_back(std::move(all));
        artwork.onUpdate = [this, reset](Tab& tab, TabbedOverlayScreen&) {
            auto& look = tab.items[0];
            look.description = m_game.lookName();
            if (const bool own = m_game.hasOwnLook(); own != static_cast<bool>(look.onSecondary)) {
                look.onSecondary = own ? std::function<void(SettingItem&)>(reset) : nullptr;
                look.actionButtonFocus = 0;
            }
            tab.items[1].hidden = m_game.ownShellsShown;
            tab.items[2].hidden = !m_game.isBox();
            tab.items[2].intVal = m_game.boxInside() == BoxInside::Disc ? 1 : 0;
            tab.items[3].hidden = tab.items[2].hidden || !m_game.insideDiffers();
        };
        artwork.onUpdate(artwork, *this);
    }
    auto addArtworkActions = [this, &artwork, &i18n](const char* labelKey,
                                                     const char* label,
                                                     const char* descriptionKey,
                                                     const char* description,
                                                     ArtworkKind kind,
                                                     bool hasArt) {
        SettingItem row;
        row.label = i18n.tr(labelKey, label);
        row.pencilAndBin(!hasArt ? nullptr : std::function<void(SettingItem&)>([this, kind](SettingItem&) {
            if (m_clearArtworkCb) m_clearArtworkCb(kind);
        }));
        row.description = i18n.tr(descriptionKey, description);
        row.type = ItemType::Action;
        row.thumb = [this, kind]() { return artOf(kind); };
        row.onChange = [this, kind](SettingItem&) {
            if (m_selectArtworkCb) m_selectArtworkCb(kind);
        };
        artwork.items.push_back(std::move(row));
    };
    addArtworkActions("game.steamgriddb.hero", "Background",
                      "game.steamgriddb.hero_desc",
                      "Behind the menu.",
                      ArtworkKind::Hero, m_game.hasHeroArt);
    {
        SettingItem background;
        background.type = ItemType::Toggle;
        background.label = i18n.tr("game.steamgriddb.background", "Show on HOME");
        background.description = i18n.tr("game.steamgriddb.background_desc",
            "Off: only on its tile.");
        background.indentLevel = 3; // under the hero's text
        background.enabled = m_game.hasHeroArt;
        background.boolVal = SteamGridDbManager::backgroundAllowed(m_game.titleId);
        background.anim01 = background.boolVal ? 1.f : 0.f;
        background.onChange = [this](SettingItem& self) {
            if (m_backgroundCb) m_backgroundCb(self.boolVal);
        };
        artwork.items.push_back(std::move(background));
    }
    {
        SettingItem customize;
        customize.type = ItemType::Action;
        customize.label = i18n.tr("game.steamgriddb.customize_hero", "Crop");
        customize.pencilAndBin(!m_game.hasHeroPresentation ? nullptr : std::function<void(SettingItem&)>([this](SettingItem&) {
            if (m_clearHeroPresentationCb) m_clearHeroPresentationCb();
        }));
        customize.description = i18n.tr("game.steamgriddb.customize_hero_desc",
            "Zoom and position.");
        customize.indentLevel = 3;
        customize.enabled = m_game.hasHeroArt;
        customize.onChange = [this](SettingItem&) {
            if (m_customizeHeroCb) m_customizeHeroCb();
        };
        artwork.items.push_back(std::move(customize));
    }
    addArtworkActions("game.steamgriddb.logo", "Logo",
                      "game.steamgriddb.logo_desc",
                      "Over the background.",
                      ArtworkKind::Logo, m_game.hasLogoArt);
    addArtworkActions("game.steamgriddb.poster", "Tall",
                      "game.steamgriddb.poster_desc",
                      "2x3 and one row.",
                      ArtworkKind::Poster, m_game.hasPosterArt);
    // Always list Poster wide so it can be set before/after resizing;
    // art still applies on 2x1 / 4x2 faces.
    addArtworkActions("game.steamgriddb.poster_wide", "Wide",
                      "game.steamgriddb.poster_wide_desc",
                      "2x1 and 4x2.",
                      ArtworkKind::PosterWide, m_game.hasPosterWideArt);
    addArtworkActions("game.steamgriddb.icon", "Icon",
                      "game.steamgriddb.icon_desc",
                      "1x1, 2x2 and 3x3.",
                      ArtworkKind::Icon, m_game.hasIconArt);
    addArtworkActions("game.steamgriddb.square_cover", "Square",
                      "game.steamgriddb.square_cover_desc",
                      "1x1, 2x2 and 3x3.",
                      ArtworkKind::SquareCover, m_game.hasSquareCoverArt);
    m_tabs.push_back(std::move(artwork));

    Tab info;
    info.name = i18n.tr("game.information", "Information");
    info.glyph = TabGlyph::About;
    SettingItem version;
    version.label = i18n.tr("game.version", "Version");
    version.type = ItemType::Info;
    version.infoText = m_game.version;
    info.items.push_back(std::move(version));
    if (!m_game.size.empty()) {
        SettingItem size;
        size.label = i18n.tr("game.size", "Size");
        size.type = ItemType::Info;
        size.infoText = m_game.size;
        info.items.push_back(std::move(size));
    }

    char id[17]{};
    std::snprintf(id, sizeof(id), "%016lX", static_cast<unsigned long>(m_game.titleId));
    SettingItem titleId;
    titleId.label = i18n.tr("game.title_id", "Title ID");
    titleId.type = ItemType::Info;
    titleId.infoText = id;
    info.items.push_back(std::move(titleId));
    m_tabs.push_back(std::move(info));

    if (m_game.playSeconds) { // the HOME user's time in it, from the console
        Tab medals;
        medals.name = i18n.tr("medals.tab_overall", "Medals");
        medals.glyph = TabGlyph::Medals;
        SettingItem played;
        played.type = ItemType::Info;
        played.label = i18n.tr("medals.played", "Time played");
        played.infoText = std::to_string(*m_game.playSeconds / 3600) + " h "
            + std::to_string(*m_game.playSeconds / 60 % 60) + " min";
        medals.items.push_back(std::move(played));
        for (const auto& medal : switchu::medals::kPerGame)
            medals.items.push_back(AchievementsScreen::medalRow(
                medal, switchu::medals::hours(*m_game.playSeconds)));
        m_tabs.push_back(std::move(medals));
    }

    rebuildTabBar();
    rebuildContentItems();
}

bool GameOptionsScreen::stepSize(int delta) {
    if (m_focusArea != FocusArea::Content)
        return false;
    const int count = static_cast<int>(m_game.sizes.size());
    const int next = std::clamp(m_sizeHover + delta, 0, count - 1);
    if (next != m_sizeHover) {
        m_sizeHover = next;
        if (m_navSfxCb) m_navSfxCb();
    }
    return true;
}

bool GameOptionsScreen::jumpSizeGroup(int delta) {
    if (m_focusArea != FocusArea::Content)
        return false;
    const int count = static_cast<int>(m_game.sizes.size());
    const int face = tileFace(m_game.sizes[static_cast<std::size_t>(m_sizeHover)]);
    for (int i = delta > 0 ? 0 : count - 1; i >= 0 && i < count; i += delta > 0 ? 1 : -1) {
        const int other = tileFace(m_game.sizes[static_cast<std::size_t>(i)]);
        if (delta > 0 ? other > face : other < face) {
            // The first size of the next group, or the last of the previous.
            int target = i;
            if (delta < 0)
                while (target > 0 &&
                       tileFace(m_game.sizes[static_cast<std::size_t>(target - 1)]) == other)
                    --target;
            m_sizeHover = target;
            if (m_navSfxCb) m_navSfxCb();
            return true;
        }
    }
    return true; // stay in the preview at the first or last group
}

bool GameOptionsScreen::handleCustomNavRight() {
    if (!usesCustomContentLayout())
        return false;
    if (m_focusArea == FocusArea::Tabs) {
        m_focusArea = FocusArea::Content;
        m_sizeHover = m_game.sizeIndex;
        if (m_navSfxCb) m_navSfxCb();
        return true;
    }
    return stepSize(+1);
}

bool GameOptionsScreen::handleCustomPressA() {
    if (!usesCustomContentLayout())
        return false;
    if (m_focusArea == FocusArea::Tabs)
        return handleCustomNavRight();
    if (m_sizeHover == m_game.sizeIndex)
        return true;
    if (m_activateSfxCb) m_activateSfxCb();
    m_game.sizeIndex = m_sizeHover;
    if (m_resizeCb) m_resizeCb(m_sizeHover);
    return true;
}

bool GameOptionsScreen::handleCustomPressX() {
    if (!usesCustomContentLayout())
        return false;
    if (m_focusArea != FocusArea::Content || !m_selectArtworkCb)
        return false;
    // The kind on show; the game's own icon has nothing to look for.
    const Kind kind = m_previewKind[tileFace(m_game.sizes[static_cast<std::size_t>(m_sizeHover)])];
    m_selectArtworkCb(kind == Kind::None ? Kind::SquareCover : kind);
    return true;
}

bool GameOptionsScreen::handleCustomPressY() {
    if (m_focusArea != FocusArea::Content)
        return false;
    const int face = tileFace(m_game.sizes[static_cast<std::size_t>(m_sizeHover)]);
    const auto& covers = coversOf(face);
    if (covers.size() < 2)
        return true;
    auto at = std::find(covers.begin(), covers.end(), m_previewKind[face]);
    if (at == covers.end() || ++at == covers.end())
        at = covers.begin();
    previewCover(face, *at);
    return true;
}

void GameOptionsScreen::previewCover(int face, ArtworkKind kind) {
    m_previewKind[face] = kind;
    if (m_navSfxCb) m_navSfxCb();
    // One the game has is used from now on; the others only offer X.
    if (hasArt(kind) && m_chooseCoverCb)
        m_chooseCoverCb(kind);
}

bool GameOptionsScreen::handleCustomTouch(nxui::Input& input, const nxui::Rect&, const nxui::Rect&,
                                          const nxui::Rect& content) {
    if (!content.contains(input.touchX(), input.touchY()))
        return false; // the tabs keep their own
    if (!input.touchUp() || std::fabs(input.touchDeltaX()) > 20.f || std::fabs(input.touchDeltaY()) > 20.f)
        return true;
    for (std::size_t i = 0; i < m_sizeChips.size(); ++i) {
        if (!m_sizeChips[i].contains(input.touchX(), input.touchY()))
            continue;
        const bool again = m_focusArea == FocusArea::Content && static_cast<int>(i) == m_sizeHover;
        m_focusArea = FocusArea::Content;
        m_sizeHover = static_cast<int>(i);
        if (again) handleCustomPressA(); // a second tap uses it
        else if (m_navSfxCb) m_navSfxCb();
        return true;
    }
    // ponytail: only the size on show has pills, so the hovered one is always
    // theirs.
    for (std::size_t i = 0; i < m_coverPills.size(); ++i) {
        if (!m_coverPills[i].contains(input.touchX(), input.touchY()))
            continue;
        if (m_focusArea != FocusArea::Content) handleCustomNavRight();
        const int face = tileFace(m_game.sizes[static_cast<std::size_t>(m_sizeHover)]);
        const auto& covers = coversOf(face);
        if (covers.size() > 1 && i < covers.size()) previewCover(face, covers[i]);
        return true;
    }
    for (const auto& [area, button] : m_sizeActions) {
        if (!area.contains(input.touchX(), input.touchY()))
            continue;
        if (button == nxui::Button::A) handleCustomPressA();
        else if (button == nxui::Button::Y) handleCustomPressY();
        else handleCustomPressX();
        return true;
    }
    if (m_previewTile.contains(input.touchX(), input.touchY())) {
        if (m_focusArea != FocusArea::Content) handleCustomNavRight();
        handleCustomPressY(); // tapping the cover goes to the next one
    }
    return true;
}

void GameOptionsScreen::drawCustomContent(nxui::Renderer& ren, const nxui::Rect&,
                                          const nxui::Rect& cr, float opacity) {
    if (!m_theme || !m_font || !m_smallFont || m_game.sizes.empty())
        return;
    auto& i18n = nxui::I18n::instance();
    const bool inContent = m_focusArea == FocusArea::Content;
    m_sizeHover = std::clamp(m_sizeHover, 0, static_cast<int>(m_game.sizes.size()) - 1);
    const auto shown = m_game.sizes[static_cast<std::size_t>(inContent ? m_sizeHover
                                                                       : m_game.sizeIndex)];
    const int face = tileFace(shown);
    const auto text = m_theme->textPrimary;
    const auto soft = m_theme->textSecondary;
    const auto accent = m_theme->cursorNormal;

    settings::widgets::drawTileSizeChips(ren, cr, m_game.sizes, inContent ? m_sizeHover : m_game.sizeIndex, m_game.sizeIndex, inContent,
                                         *m_theme, m_smallFont, opacity, m_sizeChips);
    constexpr float kChipH = 36.f;
    const float chipY = cr.y + 40.f;

    // The page in small, and the tile on it at this size.
    const int columns = std::max(1, m_game.gridColumns);
    const int rows = std::max(1, m_game.gridRows);
    const nxui::Rect area{cr.x + 24.f, chipY + kChipH + 22.f, cr.width - 48.f,
                          cr.bottom() - (chipY + kChipH + 22.f) - 152.f}; // cover box + two lines
    const float gapRatio = 0.12f;
    const float cell = std::min(area.width / (columns + (columns - 1) * gapRatio),
                                area.height / (rows + (rows - 1) * gapRatio));
    const float gap = cell * gapRatio;
    const float gridW = columns * cell + (columns - 1) * gap;
    const float gridH = rows * cell + (rows - 1) * gap;
    const float gx = area.x + (area.width - gridW) * 0.5f;
    const float gy = area.y + (area.height - gridH) * 0.5f;
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < columns; ++c)
            ren.drawRoundedRect({gx + c * (cell + gap), gy + r * (cell + gap), cell, cell},
                                m_theme->panelBorder.withAlpha(0.16f * opacity), cell * 0.16f);

    const nxui::Rect tile{gx, gy, shown.columns * cell + (shown.columns - 1) * gap,
                          shown.rows * cell + (shown.rows - 1) * gap};
    const float radius = cell * 0.16f;
    m_previewTile = tile;
    const Kind kind = m_previewKind[face];
    const bool missing = !hasArt(kind);
    nxui::Texture* picture = artOf(kind);
    if (!picture) // none, or on its way: what the tile shows without it
        picture = artOf(squareKind());
    if (!picture)
        picture = m_game.icon;
    nxui::Texture* const logoArt = kind == Kind::Hero && !missing ? artOf(Kind::Logo) : nullptr;
    const auto white = nxui::Color::white().withAlpha(opacity);
    ren.drawRoundedRect(tile.shrunk(-4.f), accent.withAlpha(0.85f * opacity), radius + 4.f);
    if (picture && picture->valid())
        ren.drawTextureSubRounded(picture, coverSource(*picture, tile), tile, radius, white);
    else
        ren.drawRoundedRect(tile, m_theme->panelBorder.withAlpha(0.4f * opacity), radius);
    if (logoArt) {
        const nxui::Rect logoArea{tile.x + tile.width * 0.05f, tile.y + tile.height * 0.58f,
                                  tile.width * 0.58f, tile.height * 0.32f};
        const float aspect = static_cast<float>(logoArt->width()) /
                             std::max(1.f, static_cast<float>(logoArt->height()));
        nxui::Rect logo = logoArea;
        if (aspect > logoArea.width / logoArea.height) {
            logo.height = logoArea.width / aspect;
            logo.y += (logoArea.height - logo.height) * 0.5f;
        } else {
            logo.width = logoArea.height * aspect;
        }
        ren.drawTexture(logoArt, logo, white);
    }

    // Which cover it is, whether HOME's background changes, and the buttons.
    struct CoverText { const char* key; const char* name; };
    const auto nameOf = [&i18n](Kind which) {
        const CoverText text = which == Kind::SquareCover ? CoverText{"game.cover_square", "Square cover"}
            : which == Kind::Icon ? CoverText{"game.cover_icon", "Icon"}
            : which == Kind::PosterWide ? CoverText{"game.cover_wide", "Wide cover"}
            : which == Kind::Hero ? CoverText{"game.cover_hero", "Background with the logo"}
            : which == Kind::Poster ? CoverText{"game.cover_tall", "Vertical cover"}
                                    : CoverText{"game.cover_own", "Own icon"};
        return i18n.tr(text.key, text.name);
    };
    const auto& covers = coversOf(face);
    const Kind used = usedKind(face);
    drawCoverBox(ren, {cr.x + 24.f, cr.bottom() - 138.f, cr.width - 48.f, 68.f}, face, used, nameOf, opacity);
    const float y = cr.bottom() - 86.f;

    // The hero does it, whatever the tile shows.
    const bool changes = m_game.hasHeroArt && SteamGridDbManager::backgroundAllowed(m_game.titleId);
    const std::string background = kind == Kind::Hero && missing
        ? i18n.tr("game.background_would", "It would also change HOME's background.")
        : changes ? i18n.tr("game.background_yes", "This game changes HOME's background.")
                  : i18n.tr("game.background_no", "HOME's background does not change.");
    const std::string gridLabel = i18n.tr("game.tile_grid", "Your grid") + " " +
        std::to_string(columns) + "x" + std::to_string(rows);
    const float gridLabelW = m_smallFont->measure(gridLabel).x * 0.66f;
    ren.drawText(gridLabel, {cr.right() - 24.f - gridLabelW, y + 26.f},
                 m_smallFont, soft.withAlpha(0.8f * opacity), 0.66f);
    ren.drawText(ellipsize(m_smallFont, background, cr.width - 64.f - gridLabelW, 0.72f), {cr.x + 24.f, y + 25.f},
                 m_smallFont, (changes ? accent : soft).withAlpha(opacity), 0.72f);

    m_sizeActions.clear();
    if (!inContent) {
        ren.drawText(ellipsize(m_smallFont, i18n.tr("game.tile_enter", "Press right to try other sizes"),
                               cr.width - 48.f, 0.72f), {cr.x + 24.f, y + 50.f},
                     m_smallFont, soft.withAlpha(0.9f * opacity), 0.72f);
        return;
    }
    // Buttons too, for the touch screen: narrower text before they do not fit.
    std::vector<std::pair<nxui::Button, std::string>> actions;
    if (m_sizeHover != m_game.sizeIndex)
        actions.emplace_back(nxui::Button::A, i18n.tr("game.tile_apply", "A: use this size"));
    if (covers.size() > 1)
        actions.emplace_back(nxui::Button::Y, i18n.tr("game.cover_next", "Y: another cover"));
    actions.emplace_back(nxui::Button::X, i18n.tr("game.cover_search", "X: look for one"));
    constexpr float kActionH = 30.f, kActionPad = 14.f, kActionGap = 8.f;
    const float count = static_cast<float>(actions.size());
    float words = 0.f;
    for (const auto& [button, label] : actions) words += m_smallFont->measure(label).x;
    const float textScale = std::min(0.72f, (cr.width - 48.f - count * kActionPad * 2.f - (count - 1.f) * kActionGap) / words);
    float x = cr.x + 24.f;
    for (const auto& [button, label] : actions) {
        const auto size = m_smallFont->measure(label);
        const nxui::Rect area{x, y + 46.f, size.x * textScale + kActionPad * 2.f, kActionH};
        const bool first = button == nxui::Button::A; // what is new to accept
        ren.drawRoundedRect(area, first ? accent.withAlpha(0.92f * opacity) : m_theme->panelBorder.withAlpha(0.24f * opacity),
                            kActionH * 0.5f);
        ren.drawText(label, {area.x + kActionPad, area.y + (kActionH - size.y * textScale) * 0.5f}, m_smallFont,
                     (first ? nxui::Color::white() : text).withAlpha(opacity), textScale);
        m_sizeActions.emplace_back(area, button);
        x = area.right() + kActionGap;
    }
}

// Under the page: what the tile shows for this shape, and its covers side by
// side, all the same width, with the one in use marked.
void GameOptionsScreen::drawCoverBox(nxui::Renderer& ren, const nxui::Rect& box, int face, ArtworkKind used,
                                     const std::function<std::string(ArtworkKind)>& nameOf,
                                     float opacity) {
    auto& i18n = nxui::I18n::instance();
    const auto& covers = coversOf(face);
    const Kind kind = m_previewKind[face];
    const bool missing = !hasArt(kind);
    const auto accent = m_theme->cursorNormal;
    const auto ink = m_theme->textPrimary;
    constexpr float kPad = 14.f, kGap = 8.f, kPillH = 28.f, kDot = 6.f, kDotGap = 6.f, kTextScale = 0.7f;

    ren.drawRoundedRect(box, m_theme->panelBorder.withAlpha(0.12f * opacity), 16.f);
    const std::string label = i18n.tr("game.cover_label", "Cover");
    const float labelW = m_smallFont->measure(label).x * kTextScale;
    ren.drawText(label, {box.x + kPad, box.y + 8.f}, m_smallFont,
                 m_theme->textSecondary.withAlpha(opacity), kTextScale);
    std::string state = i18n.tr("game.cover_in_use", "In use on this shape");
    if (missing || kind != used) {
        state = i18n.tr("game.cover_instead", "The tile shows:") + " " + nameOf(used);
        if (missing)
            state = i18n.tr("game.cover_missing", "You don't have it yet.") + " " + state;
    }
    state = ellipsize(m_smallFont, state, box.width - kPad * 3.f - labelW, kTextScale);
    ren.drawText(state, {box.right() - kPad - m_smallFont->measure(state).x * kTextScale, box.y + 8.f},
                 m_smallFont, (missing ? accent : ink).withAlpha(opacity), kTextScale);

    m_coverPills.clear();
    const float count = static_cast<float>(covers.size());
    const float pillW = (box.width - kPad * 2.f - (count - 1.f) * kGap) / count;
    const float textRoom = pillW - 20.f - kDot - kDotGap;
    // One text size for all of them: the longest name's, before cutting any.
    float scale = kTextScale;
    for (const Kind which : covers)
        scale = std::min(scale, textRoom / std::max(1.f, m_smallFont->measure(nameOf(which)).x));
    scale = std::max(scale, 0.54f);
    for (const Kind which : covers) {
        const bool shown = which == kind;
        const nxui::Rect pill{box.x + kPad + m_coverPills.size() * (pillW + kGap),
                              box.bottom() - 8.f - kPillH, pillW, kPillH};
        m_coverPills.push_back(pill);
        ren.drawRoundedRect(pill, shown ? accent.withAlpha(0.92f * opacity)
                                        : m_theme->panelBorder.withAlpha(0.24f * opacity), kPillH * 0.5f);
        const auto color = shown ? nxui::Color::white().withAlpha(opacity)
                                 : ink.withAlpha(opacity * (hasArt(which) ? 1.f : 0.5f));
        const std::string name = ellipsize(m_smallFont, nameOf(which), textRoom, scale);
        const auto size = m_smallFont->measure(name);
        const float x = pill.x + (pillW - size.x * scale - kDot - kDotGap) * 0.5f;
        // The one in use has its dot filled.
        const nxui::Rect dot{x, pill.y + (kPillH - kDot) * 0.5f, kDot, kDot};
        if (which == used) ren.drawRoundedRect(dot.shrunk(-1.f), color, kDot);
        else ren.drawRoundedRectOutline(dot, color, kDot * 0.5f, 1.f);
        ren.drawText(name, {dot.right() + kDotGap, pill.y + (kPillH - size.y * scale) * 0.5f},
                     m_smallFont, color, scale);
    }
}

void GameOptionsScreen::drawOverlayHeader(nxui::Renderer& ren, const nxui::Rect& panel, float opacity) {
    if (!m_theme || !m_font || !m_smallFont)
        return;

    const float pad = 30.f;
    const float iconSize = 92.f;
    nxui::Rect iconRect{panel.x + pad, panel.y + pad, iconSize, iconSize};
    auto* icon = artOf(squareKind());
    if (!icon) icon = m_game.icon;
    if (icon && icon->valid()) {
        ren.drawTextureRounded(icon, iconRect, 18.f, nxui::Color::white().withAlpha(opacity));
    } else {
        ren.drawRoundedRect(iconRect, m_theme->panelBorder.withAlpha(0.38f * opacity), 18.f);
    }

    float textX = iconRect.right() + 24.f;
    float textW = std::max(0.f, panel.right() - pad - textX);
    ren.drawText(ellipsize(m_font, m_game.name, textW, 1.f),
                 {textX, panel.y + 34.f}, m_font, m_theme->textPrimary.withAlpha(opacity), 1.f);

    std::string version = nxui::I18n::instance().tr("game.version", "Version") + " " + m_game.version;
    if (!m_game.size.empty())
        version += "  \u00B7  " + m_game.size;
    ren.drawText(ellipsize(m_smallFont, version, textW, 0.78f),
                 {textX, panel.y + 78.f}, m_smallFont, m_theme->textSecondary.withAlpha(opacity), 0.78f);
    ren.drawText(ellipsize(m_smallFont, m_game.publisher, textW, 0.78f),
                 {textX, panel.y + 103.f}, m_smallFont, m_theme->textSecondary.withAlpha(0.92f * opacity), 0.78f);

    float dividerY = panel.y + pad + overlayHeaderHeight() - 14.f;
    ren.drawRoundedRect({panel.x + pad, dividerY, panel.width - pad * 2.f, 1.5f},
                        m_theme->panelBorder.withAlpha(0.25f * opacity), 0.75f);
}
