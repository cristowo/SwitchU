#include "ThemeShopTabBuilders.hpp"
#include "core/FolderStore.hpp"
#include "settings/ShellRows.hpp"
#include "settings/tabs/TabBuilders.hpp"
#include "widgets/FolderPalette.hpp"
#include "widgets/FolderStyleDraw.hpp"
#include "widgets/GlossyIcon.hpp"
#include "widgets/ThemeTone.hpp"

#include <nxui/core/I18n.hpp>
#include <algorithm>

namespace {

// A folder of that style as a small, a wide and a large tile. Of a case, the small
// one is as in the one-row view: that is all that tells the two apart.
void drawTilesPreview(nxui::Renderer& ren, const nxui::Rect& area, const nxui::Theme& theme, float opacity,
                      int style, bool showCover, int color, nxui::Font* font, const std::string& name) {
    const float gap = 26.f, h = std::min(area.height - 8.f, (area.width - gap * 2.f) / 4.f);
    float x = area.center().x - (h * 4.f + gap * 2.f) * 0.5f;
    for (const auto& [columns, rows] : {std::pair{1, 1}, {2, 1}, {2, 2}}) {
        switchu::folders::FolderStyleDrawArgs a;
        a.renderer = &ren;
        const bool tall = columns * rows == 1 && style == switchu::folders::kFolderStyleCase;
        a.bounds = {x, area.y, columns > rows ? h * 2.f : tall ? h * 0.7f : h, h};
        a.scale = h / 170.f;
        a.radius = 22.f * a.scale;
        a.opacity = opacity;
        a.styleIndex = style;
        a.accent = switchu::folders::colorForIndex(switchu::tones::apply(color, static_cast<std::uint64_t>(columns + rows)));
        a.themeMode = theme.mode;
        a.font = font;
        a.title = &name;
        a.showCover = showCover;
        a.schematicPlaceholder = true;
        a.tileColumns = columns;
        a.tileRows = rows;
        a.open = columns > 1 ? 1.f : 0.f; // a solid one, shut and open
        a.games = 6 * columns * rows;
        for (std::size_t i = 0; i < a.shells.size(); ++i) {
            constexpr RowShape kSome[] = {RowShape::CardSwitch, RowShape::Card3ds, RowShape::Gb, RowShape::Cartridge};
            a.shells[i] = {kSome[i % 4], GlossyIcon::shellColor(kSome[i % 4])};
        }
        switchu::folders::folderPeekGridForSpan(columns, rows, a.peekColumns, a.peekRows);
        switchu::folders::drawFolderStyle(a);
        x += a.bounds.width + gap;
    }
}

// That folder, open: the case with its games, or the usual glass.
void drawOpenPreview(nxui::Renderer& ren, const nxui::Rect& area, const nxui::Theme& theme, float opacity,
                     bool open, int choice, int color, int shellColor) {
    constexpr int kColumns = 4, kRows = 2;
    const RowShape shell = open ? folderShell(choice) : RowShape::Square;
    const float aspect = folderShellAspect(shell);
    const nxui::Vec2 pad{open ? 16.f : 11.f, 9.f}, margin{14.f, 13.f};
    const float cellH = (area.height - 8.f - margin.y * 2.f - pad.y * (kRows - 1)) / kRows, cellW = cellH / aspect;
    const float w = cellW * kColumns + pad.x * (kColumns - 1), h = cellH * kRows + pad.y * (kRows - 1);
    const nxui::Rect cells{area.center().x - w * 0.5f, area.y + margin.y, w, h};
    const nxui::Rect panel{cells.x - margin.x, area.y, w + margin.x * 2.f, h + margin.y * 2.f};
    const nxui::Color accent = switchu::folders::colorForIndex(switchu::tones::apply(color, 2));
    const float radius = isShell(shell) ? GlossyIcon::shellRadius(shell, 20.f, cellW) : 11.f;
    if (open) {
        switchu::folders::drawOpenCase(ren, {panel, cells, kColumns, kRows, cellW, cellH, radius},
                                       panel, 16.f, accent, opacity);
    } else {
        ren.drawRoundedRect(panel, accent.withAlpha(switchu::folders::kPlateTint * opacity), 16.f);
        ren.drawRoundedRectOutline(panel, accent.withAlpha(switchu::folders::kPlateEdge * opacity), 16.f, 1.5f);
    }
    for (int i = 0; i < kColumns * kRows - 1; ++i) {
        const nxui::Rect cell{cells.x + (i % kColumns) * (cellW + pad.x),
                              cells.y + (i / kColumns) * (cellH + pad.y), cellW, cellH};
        const nxui::Color art = switchu::folders::schematicGame(i, opacity);
        if (!isShell(shell)) {
            ren.drawRoundedRect(cell, art, radius);
            continue;
        }
        settings::shells::drawShell(ren, cell, 0.f, shell,
            GlossyIcon::shellColor(shell, switchu::tones::apply(shellColor, static_cast<std::uint64_t>(i)),
                                   switchu::folders::packCustomColor(art)), art, nullptr, opacity);
    }
}

} // namespace

ThemeShopScreen::Tab themeshop::tabs::FoldersTab::build(ThemeShopScreen& screen) {
    using Tab = ThemeShopScreen::Tab;
    using SettingItem = ThemeShopScreen::SettingItem;
    using ItemType = ThemeShopScreen::ItemType;
    auto& i18n = nxui::I18n::instance();

    Tab t;
    t.name = i18n.tr("themeshop.tabs.folders", "Folders");
    t.glyph = ThemeShopScreen::TabGlyph::Folders;

    settings::tabs::addSection(t, i18n.tr("game.on_home", "On HOME"));
    {
        SettingItem it;
        it.label = i18n.tr("folder.style", "Folder style");
        it.description = i18n.tr("folder.style_desc", "Those without one of their own (hold R on a folder).");
        it.type = ItemType::Selector;
        for (const auto& each : switchu::folders::kFolderStylesShown) it.options.push_back(i18n.tr(each.key, each.name));
        it.intVal = switchu::folders::folderStylePlace(screen.m_folderStyle);
        it.onChange = [&screen](SettingItem& self) {
            screen.m_folderStyle = switchu::folders::kFolderStylesShown[
                std::clamp(self.intVal, 0, switchu::folders::kFolderStyleCount - 1)].style;
            if (screen.m_folderStyleCb) screen.m_folderStyleCb(screen.m_folderStyle);
        };
        it.extraHeight = 168.f;
        it.drawExtra = [&screen, name = t.name](nxui::Renderer& ren, const nxui::Rect& area,
                                                const nxui::Theme& theme, float opacity) {
            drawTilesPreview(ren, area, theme, opacity, screen.m_folderStyle, screen.m_folderShowCover,
                             screen.m_folderColor, screen.m_font, name);
        };
        t.items.push_back(std::move(it));
    }

    {
        SettingItem it;
        it.label = i18n.tr("folder.show_cover", "Show cover");
        it.description = i18n.tr("folder.show_cover_desc", "Show first apps icon on folders.");
        it.type = ItemType::Toggle;
        it.boolVal = screen.m_folderShowCover;
        it.anim01 = it.boolVal ? 1.f : 0.f;
        it.onChange = [&screen](SettingItem& self) {
            screen.m_folderShowCover = self.boolVal;
            if (screen.m_folderCoverCb) screen.m_folderCoverCb(self.boolVal);
        };
        t.items.push_back(std::move(it));
    }

    settings::tabs::addSection(t, i18n.tr("folder.inside", "Inside"));
    {
        SettingItem it;
        it.label = i18n.tr("folder.default_view", "Default folder view");
        it.description = i18n.tr("folder.default_view_desc", "Layout used when any folder is opened.");
        it.type = ItemType::Selector;
        it.options = {
            i18n.tr("folder.default_view_auto", "Auto"),
            i18n.tr("folder.default_view_grid", "Grid"),
            i18n.tr("folder.default_view_line", "Single-row"),
            i18n.tr("game.view_cartridges", "Shelf"),
        };
        it.intVal = std::clamp(screen.m_folderView, 0, 3);
        it.onChange = [&screen](SettingItem& self) {
            screen.m_folderView = std::clamp(self.intVal, 0, 3);
            if (screen.m_folderViewCb) screen.m_folderViewCb(screen.m_folderView);
        };
        t.items.push_back(std::move(it));
    }

    // Only for the card case: how it looks inside.
    const std::size_t caseIndex = t.items.size();
    {
        SettingItem it;
        it.label = i18n.tr("folder.case_view", "Seen as the open case");
        it.description = i18n.tr("folder.case_view_desc",
                                 "Inside the folder, the games go in the case.");
        it.type = ItemType::Toggle;
        it.boolVal = screen.m_folderCaseOpen;
        it.anim01 = it.boolVal ? 1.f : 0.f;
        it.extraHeight = 206.f;
        it.drawExtra = [&screen](nxui::Renderer& ren, const nxui::Rect& area, const nxui::Theme& theme,
                                 float opacity) {
            drawOpenPreview(ren, area, theme, opacity, screen.m_folderCaseOpen, screen.m_folderCaseShell,
                            screen.m_folderColor,
                            screen.m_shellColors[static_cast<std::size_t>(folderShell(screen.m_folderCaseShell))]);
        };
        it.onChange = [&screen](SettingItem& self) {
            screen.m_folderCaseOpen = self.boolVal;
            if (screen.m_folderCaseCb) screen.m_folderCaseCb(screen.m_folderCaseOpen, screen.m_folderCaseShell);
        };
        t.items.push_back(std::move(it));
    }
    {
        SettingItem it;
        it.label = i18n.tr("folder.case_games", "Borders of the games");
        it.description = i18n.tr("folder.case_games_desc", "In the open case, in the grid view.");
        it.type = ItemType::Selector;
        for (const int choice : kFolderShellShown) it.options.push_back(settings::shells::folderShellName(choice));
        it.intVal = folderShellPlace(screen.m_folderCaseShell);
        it.onChange = [&screen](SettingItem& self) {
            screen.m_folderCaseShell = kFolderShellShown[std::clamp(self.intVal, 0, kFolderShells - 1)];
            if (screen.m_folderCaseCb) screen.m_folderCaseCb(screen.m_folderCaseOpen, screen.m_folderCaseShell);
        };
        t.items.push_back(std::move(it));
    }
    t.onUpdate = [&screen, caseIndex](Tab& tab, TabbedOverlayScreen&) {
        const bool isCase = switchu::folders::folderStyleIsCase(screen.m_folderStyle);
        tab.items[caseIndex].hidden = tab.items[caseIndex + 1].hidden = !isCase;
        tab.items[caseIndex + 1].enabled = screen.m_folderCaseOpen;
    };
    t.onUpdate(t, screen);

    return t;
}
