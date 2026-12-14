#include "GameOptionsScreen.hpp"
#include "AchievementsScreen.hpp"
#include <nxui/core/I18n.hpp>
#include <nxui/core/Renderer.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {

// 0 square (icon), 1 wide (hero + logo), 2 tall (poster).
int tileFace(switchu::widgets::WidgetSize size) {
    if (switchu::widgets::isLandscapeWideGameTile(size)) return 1;
    if (switchu::widgets::isTallPosterGameTile(size.columns, size.rows)) return 2;
    return 0;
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

std::string ellipsize(nxui::Font* font, std::string text, float maxWidth, float scale) {
    if (!font || font->measure(text).x * scale <= maxWidth)
        return text;
    while (!text.empty()) {
        text.pop_back();
        if (font->measure(text + "...").x * scale <= maxWidth)
            return text + "...";
    }
    return "...";
}
}

GameOptionsScreen::GameOptionsScreen()
    : TabbedOverlayScreen(ScreenMode::GameOptions) {
    constexpr float width = 920.f;
    setRect({(1280.f - width) * 0.5f, 32.f, width, 656.f});
}

void GameOptionsScreen::setGame(const GameInfo& info) {
    m_game = info;
    m_sizeHover = m_game.sizeIndex;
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

void GameOptionsScreen::buildTabs() {
    auto& i18n = nxui::I18n::instance();
    // buildTabs() is also called when translations are refreshed. Rebuild
    // from a clean snapshot instead of appending to the previous language's
    // tabs, otherwise every language change duplicates the rail.
    m_tabs.clear();

    Tab data;
    data.name = i18n.tr("game.data_management", "Data Management");
    data.glyph = TabGlyph::Storage;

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

    if (m_game.canMove) { // on HOME's pages, not in a folder
        SettingItem hide;
        hide.label = i18n.tr("game.hide_title", "Hide from HOME");
        hide.description = i18n.tr("game.hide_desc", "It leaves HOME, still installed. Hold + on HOME to bring it back.");
        hide.buttonLabel = i18n.tr("button.hide", "Hide");
        hide.type = ItemType::Action;
        hide.onChange = [this](SettingItem&) { if (m_hideCb) m_hideCb(); };
        data.items.push_back(std::move(hide));
    }

    if (m_game.suspended) {
        SettingItem close;
        close.label = i18n.tr("game.close_title", "Close software");
        close.buttonLabel = i18n.tr("button.close", "Close");
        close.description = i18n.tr("game.close_desc", "Close the running software. Unsaved progress may be lost.");
        close.type = ItemType::Action;
        close.onChange = [this](SettingItem&) { if (m_closeSoftwareCb) m_closeSoftwareCb(); };
        data.items.push_back(std::move(close));
    }

    if (!data.items.empty()) {
        SettingItem danger;
        danger.type = ItemType::Section;
        danger.label = i18n.tr("game.danger_zone", "Remove");
        data.items.push_back(std::move(danger));
    }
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
        m_sizeTab = static_cast<int>(m_tabs.size());
        m_tabs.push_back(std::move(size));
    }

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
        medals.glyph = TabGlyph::About;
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

    Tab artwork;
    artwork.name = "SteamGridDB";
    artwork.glyph = TabGlyph::SteamGridDb;
    auto addArtworkActions = [this, &artwork, &i18n](const char* labelKey,
                                                     const char* label,
                                                     const char* descriptionKey,
                                                     const char* description,
                                                     ArtworkKind kind,
                                                     bool hasArt) {
        SettingItem row;
        row.label = i18n.tr(labelKey, label);
        row.buttonLabel = i18n.tr("button.select", "Select");
        if (hasArt) {
            row.secondaryButtonLabel = i18n.tr("button.clear_x", "×");
            row.onSecondary = [this, kind](SettingItem&) {
                if (m_clearArtworkCb) m_clearArtworkCb(kind);
            };
        }
        row.description = i18n.tr(descriptionKey, description);
        row.type = ItemType::Action;
        row.onChange = [this, kind](SettingItem&) {
            if (m_selectArtworkCb) m_selectArtworkCb(kind);
        };
        artwork.items.push_back(std::move(row));
    };
    addArtworkActions("game.steamgriddb.hero", "Hero",
                      "game.steamgriddb.hero_desc",
                      "Choose a hero image.",
                      ArtworkKind::Hero, m_game.hasHeroArt);
    {
        SettingItem customize;
        customize.type = ItemType::Action;
        customize.label = i18n.tr("game.steamgriddb.customize_hero", "Customize Hero");
        customize.buttonLabel = i18n.tr("button.open", "Open");
        if (m_game.hasHeroPresentation) {
            customize.secondaryButtonLabel = i18n.tr("button.clear_x", "×");
            customize.onSecondary = [this](SettingItem&) {
                if (m_clearHeroPresentationCb) m_clearHeroPresentationCb();
            };
        }
        customize.description = i18n.tr("game.steamgriddb.customize_hero_desc",
            "Crop and pan this title's hero.");
        customize.indentLevel = 1;
        customize.enabled = m_game.hasHeroArt;
        customize.onChange = [this](SettingItem&) {
            if (m_customizeHeroCb) m_customizeHeroCb();
        };
        artwork.items.push_back(std::move(customize));
    }
    addArtworkActions("game.steamgriddb.logo", "Logo",
                      "game.steamgriddb.logo_desc",
                      "Choose a logo.",
                      ArtworkKind::Logo, m_game.hasLogoArt);
    addArtworkActions("game.steamgriddb.poster", "Poster",
                      "game.steamgriddb.poster_desc",
                      "Tall art in single-row and 2x3.",
                      ArtworkKind::Poster, m_game.hasPosterArt);
    // Always list Poster wide so it can be set before/after resizing;
    // art still applies on 2x1 / 4x2 faces.
    addArtworkActions("game.steamgriddb.poster_wide", "Poster wide",
                      "game.steamgriddb.poster_wide_desc",
                      "Landscape grid art for 2x1 / 4x2 tiles.",
                      ArtworkKind::PosterWide, m_game.hasPosterWideArt);
    addArtworkActions("game.steamgriddb.icon", "Replacement icon",
                      "game.steamgriddb.icon_desc",
                      "Applies to 1x1 and 2x2.",
                      ArtworkKind::Icon, m_game.hasIconArt);
    addArtworkActions("game.steamgriddb.square_cover", "Square cover",
                      "game.steamgriddb.square_cover_desc",
                      "Applies to 1x1 and 2x2.",
                      ArtworkKind::SquareCover, m_game.hasSquareCoverArt);
    m_tabs.push_back(std::move(artwork));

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
    static constexpr ArtworkKind kSearch[] = {
        ArtworkKind::Icon, ArtworkKind::Hero, ArtworkKind::Poster};
    m_selectArtworkCb(kSearch[tileFace(m_game.sizes[static_cast<std::size_t>(m_sizeHover)])]);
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

    // The sizes, by group: square, wide, tall.
    static const char* const kGroupKeys[] = {"game.tile_square", "game.tile_wide", "game.tile_tall"};
    static const char* const kGroupNames[] = {"Square", "Wide", "Tall"};
    constexpr float kChipH = 36.f, kChipGap = 8.f, kGroupGap = 22.f;
    // Each group as wide as its chips or its name; the chips narrow until the
    // whole row fits the panel (ten sizes at full width did not).
    int groupCount[3]{};
    for (const auto size : m_game.sizes)
        ++groupCount[tileFace(size)];
    float labelW[3]{};
    for (int g = 0; g < 3; ++g)
        if (groupCount[g] > 0)
            labelW[g] = m_smallFont->measure(i18n.tr(kGroupKeys[g], kGroupNames[g])).x * 0.66f;
    const auto groupWidth = [&](int g, float w) {
        return std::max(groupCount[g] * w + (groupCount[g] - 1) * kChipGap, labelW[g]);
    };
    const float room = cr.width - 48.f;
    float chipW = 58.f;
    for (; chipW > 40.f; chipW -= 2.f) { // ponytail: 40 px still holds "3x4"
        float total = -kGroupGap;
        for (int g = 0; g < 3; ++g)
            if (groupCount[g] > 0) total += groupWidth(g, chipW) + kGroupGap;
        if (total <= room) break;
    }
    float x = cr.x + 24.f;
    float groupEnd = x;
    const float labelY = cr.y + 16.f;
    const float chipY = cr.y + 40.f;
    int lastFace = -1;
    for (std::size_t i = 0; i < m_game.sizes.size(); ++i) {
        const auto size = m_game.sizes[i];
        const int group = tileFace(size);
        if (group != lastFace) {
            if (lastFace >= 0) x = groupEnd + kGroupGap;
            groupEnd = x + groupWidth(group, chipW);
            ren.drawText(i18n.tr(kGroupKeys[group], kGroupNames[group]), {x, labelY},
                         m_smallFont, soft.withAlpha(opacity), 0.66f);
            lastFace = group;
        }
        const nxui::Rect chip{x, chipY, chipW, kChipH};
        const bool hovered = inContent && static_cast<int>(i) == m_sizeHover;
        const bool current = static_cast<int>(i) == m_game.sizeIndex;
        ren.drawRoundedRect(chip, (hovered ? accent : m_theme->panelBorder)
                                      .withAlpha((hovered ? 0.95f : 0.22f) * opacity), 12.f);
        if (current && !hovered)
            ren.drawRoundedRect({chip.x + chip.width * 0.5f - 3.f, chip.bottom() - 7.f, 6.f, 3.f},
                                accent.withAlpha(opacity), 1.5f);
        const std::string label = std::to_string(size.columns) + "x" + std::to_string(size.rows);
        const auto measured = m_smallFont->measure(label);
        ren.drawText(label, {chip.x + (chip.width - measured.x * 0.8f) * 0.5f,
                             chip.y + (chip.height - measured.y * 0.8f) * 0.5f},
                     m_smallFont, (hovered ? nxui::Color::white() : text).withAlpha(opacity), 0.8f);
        x += chipW + kChipGap;
    }

    // The page in small, and the tile on it at this size.
    const int columns = std::max(1, m_game.gridColumns);
    const int rows = std::max(1, m_game.gridRows);
    const nxui::Rect area{cr.x + 24.f, chipY + kChipH + 22.f, cr.width - 48.f,
                          cr.bottom() - (chipY + kChipH + 22.f) - 96.f};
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

    const std::string gridLabel = i18n.tr("game.tile_grid", "Your grid") + " " +
        std::to_string(columns) + "x" + std::to_string(rows);
    ren.drawText(gridLabel, {gx + gridW - m_smallFont->measure(gridLabel).x * 0.66f,
                             gy + gridH + 6.f},
                 m_smallFont, soft.withAlpha(0.8f * opacity), 0.66f);

    const nxui::Rect tile{gx, gy, shown.columns * cell + (shown.columns - 1) * gap,
                          shown.rows * cell + (shown.rows - 1) * gap};
    const float radius = cell * 0.16f;
    const PreviewArt art = m_previewArt ? m_previewArt() : PreviewArt{};
    nxui::Texture* picture = nullptr;
    bool missing = false;
    if (face == 1) {
        picture = art.hero;
        missing = !picture || !picture->valid();
    } else if (face == 2) {
        picture = art.poster;
        missing = !picture || !picture->valid();
    }
    if (!picture || !picture->valid())
        picture = art.icon ? art.icon : m_game.icon;
    const auto white = nxui::Color::white().withAlpha(opacity);
    ren.drawRoundedRect(tile.shrunk(-4.f), accent.withAlpha(0.85f * opacity), radius + 4.f);
    if (picture && picture->valid())
        ren.drawTextureSubRounded(picture, coverSource(*picture, tile), tile, radius, white);
    else
        ren.drawRoundedRect(tile, m_theme->panelBorder.withAlpha(0.4f * opacity), radius);
    if (face == 1 && art.logo && art.logo->valid() && !missing) {
        const nxui::Rect logoArea{tile.x + tile.width * 0.05f, tile.y + tile.height * 0.58f,
                                  tile.width * 0.58f, tile.height * 0.32f};
        const float aspect = static_cast<float>(art.logo->width()) /
                             std::max(1.f, static_cast<float>(art.logo->height()));
        nxui::Rect logo = logoArea;
        if (aspect > logoArea.width / logoArea.height) {
            logo.height = logoArea.width / aspect;
            logo.y += (logoArea.height - logo.height) * 0.5f;
        } else {
            logo.width = logoArea.height * aspect;
        }
        ren.drawTexture(art.logo, logo, white);
    }

    // What it shows, and what X looks for.
    static const char* const kFaceKeys[] = {
        "game.tile_face_icon", "game.tile_face_hero", "game.tile_face_poster"};
    static const char* const kFaceText[] = {
        "Shows the game's icon.", "Shows the background with the logo.",
        "Shows the vertical cover."};
    static const char* const kMissingKeys[] = {
        "", "game.tile_no_hero", "game.tile_no_poster"};
    static const char* const kMissingText[] = {
        "", "No background yet: the icon stands in.", "No cover yet: the icon stands in."};
    float y = cr.bottom() - 64.f;
    const std::string line = missing ? i18n.tr(kMissingKeys[face], kMissingText[face])
                                     : i18n.tr(kFaceKeys[face], kFaceText[face]);
    ren.drawText(ellipsize(m_smallFont, line, cr.width - 48.f, 0.76f), {cr.x + 24.f, y},
                 m_smallFont, (missing ? accent : soft).withAlpha(opacity), 0.76f);
    if (inContent) {
        static const char* const kSearchKeys[] = {
            "game.tile_search_icon", "game.tile_search_hero", "game.tile_search_poster"};
        static const char* const kSearchText[] = {
            "X: look for an icon", "X: look for a background", "X: look for a cover"};
        const std::string hints = i18n.tr("game.tile_apply", "A: use this size") + "   " +
                                  i18n.tr(kSearchKeys[face], kSearchText[face]);
        ren.drawText(ellipsize(m_smallFont, hints, cr.width - 48.f, 0.72f),
                     {cr.x + 24.f, y + 26.f}, m_smallFont, soft.withAlpha(0.9f * opacity), 0.72f);
    } else {
        ren.drawText(i18n.tr("game.tile_enter", "Press right to try other sizes"),
                     {cr.x + 24.f, y + 26.f}, m_smallFont, soft.withAlpha(0.9f * opacity), 0.72f);
    }
}

void GameOptionsScreen::drawOverlayHeader(nxui::Renderer& ren, const nxui::Rect& panel, float opacity) {
    if (!m_theme || !m_font || !m_smallFont)
        return;

    const float pad = 30.f;
    const float iconSize = 92.f;
    nxui::Rect iconRect{panel.x + pad, panel.y + pad, iconSize, iconSize};
    if (m_game.icon && m_game.icon->valid()) {
        ren.drawTextureRounded(m_game.icon, iconRect, 18.f, nxui::Color::white().withAlpha(opacity));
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
