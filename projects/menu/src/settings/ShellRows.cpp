#include "ShellRows.hpp"
#include "tabs/TabBuilders.hpp"
#include "widgets/FolderPalette.hpp"
#include "widgets/GlossyIcon.hpp"
#include "widgets/ThemeTone.hpp"

#include <nxui/core/I18n.hpp>
#include <algorithm>
#include <bit>

namespace settings::shells {

std::string shapeName(RowShape shape) {
    auto& i18n = nxui::I18n::instance();
    const std::string name = i18n.tr(rowShapeName(shape).key, rowShapeName(shape).name);
    if (versionsOf(shape).empty()) return name;
    return shapeVersionName(shape).key[0] ? name + " \xC2\xB7 " + versionName(shape) : versionName(shape);
}

std::string versionName(RowShape version) {
    return nxui::I18n::instance().tr(shapeVersionName(version).key, shapeVersionName(version).name);
}

std::string folderShellName(int choice) {
    const RowShape shell = folderShell(choice);
    return isShell(shell) ? shapeName(shell) : nxui::I18n::instance().tr("folder.case_no_border", "None");
}

std::vector<RowShape> listed(int from, int to, RowShape now) {
    std::vector<RowShape> shapes;
    for (int i = from; i < to; ++i)
        if (const RowShape shape = kRowShapeOrder[i]; listedShape(shape) == shape)
            shapes.push_back(shape == listedShape(now) ? now : shape);
    return shapes;
}

using ItemType = TabbedOverlayScreen::ItemType;

void drawShell(nxui::Renderer& ren, const nxui::Rect& body, float turn, RowShape shell, const nxui::Color& base,
               const nxui::Color& art, const nxui::Texture* cover, float opacity, float shine) {
    const float radius = GlossyIcon::shellRadius(shell, 20.f, body.width);
    if (turn != 0.f) {
        ren.beginTilt({body.center(), {turn, 0.f}});
        GlossyIcon::drawShellSides(ren, shell, body, radius, body.width * shellDepth(shell), base.withAlpha(opacity));
    }
    GlossyIcon::drawShell(ren, shell, body, base, radius, 1.f, opacity);
    const nxui::Rect label = GlossyIcon::cartridgeLabel(shell, body);
    const float corner = GlossyIcon::labelRadius(shell, label);
    if (cover && cover->valid()) { // whole, on a dark one of itself where it does not reach
        const float w = static_cast<float>(cover->width()), h = static_cast<float>(cover->height());
        const float fill = std::min(w / label.width, h / label.height);
        const nxui::Rect part{(w - label.width * fill) * 0.5f, (h - label.height * fill) * 0.5f,
                              label.width * fill, label.height * fill};
        const float fit = std::min(label.width / w, label.height / h);
        const nxui::Rect whole{label.center().x - w * fit * 0.5f, label.center().y - h * fit * 0.5f, w * fit, h * fit};
        const bool fills = shell == RowShape::Disc || (shell == RowShape::CardSwitchTall && h > w); // cut, as on HOME
        if (!fills && (whole.width < label.width * 0.85f || whole.height < label.height * 0.85f))
            ren.drawTextureSubRounded(cover, part, label, corner, {0.34f, 0.34f, 0.34f, opacity});
        if (fills)
            ren.drawTextureSubRounded(cover, part, label, corner, nxui::Color::white().withAlpha(opacity));
        else
            ren.drawTextureRounded(cover, whole, std::min({whole.width * 0.07f, whole.height * 0.07f, corner}),
                                   nxui::Color::white().withAlpha(opacity));
    } else {
        ren.drawRoundedRect(label, art, corner);
    }
    GlossyIcon::drawShine(ren, shell, body, {turn, 0.f}, shine * opacity);
    GlossyIcon::drawOverArt(ren, shell, body, base, 1.f, opacity);
    if (turn != 0.f) ren.endTilt(); // (it may be on something that is turned)
}

nxui::Rect shellIn(const nxui::Rect& area, RowShape shell) {
    const float aspect = folderShellAspect(shell);
    const float width = std::min(area.width, area.height / aspect);
    return {area.center().x - width * 0.5f, area.center().y - width * aspect * 0.5f, width, width * aspect};
}

Item shapeCards(std::string label, std::string description, std::vector<RowShape> shapes, int columns,
                RowShape chosen, std::function<void(RowShape)> choose, DrawShape draw) {
    auto& i18n = nxui::I18n::instance();
    Item it;
    it.label = std::move(label);
    it.description = std::move(description);
    it.type = ItemType::Toggle;
    for (const RowShape shape : shapes) {
        const auto name = rowShapeName(shape);
        it.options.push_back(i18n.tr(name.key, name.name));
    }
    it.checkGlyphs.resize(it.options.size()); // their pictures instead
    it.checkColumns = columns;
    it.extraHeight = 160.f * static_cast<float>(it.linesOfChecks());
    syncShapeCards(it, shapes, chosen);
    it.drawCard = [shapes, draw = std::move(draw)](nxui::Renderer& ren, const nxui::Rect& area, int index, bool on,
                                                   const nxui::Theme& theme, float opacity) {
        draw(ren, area, shapes[static_cast<std::size_t>(index)], on, theme, opacity);
    };
    it.onChange = [shapes, choose = std::move(choose)](Item& self) {
        const auto index = static_cast<std::size_t>(std::countr_zero(static_cast<unsigned>(self.intVal)));
        if (index < shapes.size()) choose(shapes[index]);
    };
    return it;
}

void syncShapeCards(Item& cards, const std::vector<RowShape>& shapes, RowShape chosen) {
    const auto at = std::find(shapes.begin(), shapes.end(), chosen);
    cards.intVal = at == shapes.end() ? 0 : 1 << static_cast<int>(at - shapes.begin());
}

ColorChoices shellColorChoices(bool ofOneGame) {
    auto& i18n = nxui::I18n::instance();
    ColorChoices choices{{kShellOwnColor, i18n.tr("game.color_original", "Original")},
                         {kShellCoverColor, i18n.tr("game.color_cover", "From the cover")}};
    if (ofOneGame) choices.insert(choices.begin(), {kShellSameColor, i18n.tr("game.color_same", "Like the others")});
    return choices;
}

Item homeViewsRow(std::string description, unsigned hidden, bool row, std::function<void(unsigned)> change) {
    auto& i18n = nxui::I18n::instance();
    struct View { HomeView view; const char* key; const char* name; std::uint32_t glyph; }; // the view button's
    constexpr View kViews[] = {{HomeView::Grid, "page_tools.view_grid", "Grid", 0xE8F0},
                               {HomeView::Row, "page_tools.view_row", "One row", 0xE3F4},
                               {HomeView::Cartridges, "game.view_cartridges", "Shelf", 0xE623}};
    Item it;
    it.type = ItemType::Toggle;
    it.label = i18n.tr("game.show_in", "Views it is in");
    it.description = std::move(description);
    it.extraHeight = 54.f;
    it.intVal = 0;
    std::vector<unsigned> bits;
    for (const auto& view : kViews) {
        if (view.view == HomeView::Row && !row) continue;
        const unsigned bit = homeViewBit(view.view);
        if (!(hidden & bit)) it.intVal |= 1 << bits.size();
        bits.push_back(bit);
        it.options.push_back(i18n.tr(view.key, view.name));
        it.checkGlyphs.push_back(view.glyph);
    }
    it.onChange = [bits, change = std::move(change)](Item& self) {
        unsigned out = 0;
        for (std::size_t i = 0; i < bits.size(); ++i)
            if (!(self.intVal >> i & 1)) out |= bits[i];
        change(out);
    };
    return it;
}

void addGroupRows(Tab& tab, const std::vector<GroupTick>& groups, std::function<void(int, bool)> change) {
    if (groups.empty()) return;
    settings::tabs::addSection(tab, nxui::I18n::instance().tr("groups.title", "Groups"));
    for (int i = 0; i < static_cast<int>(groups.size()); ++i) {
        const GroupTick& group = groups[static_cast<std::size_t>(i)];
        Item it;
        it.type = ItemType::Toggle;
        it.label = group.name;
        it.boolVal = group.in;
        it.anim01 = group.in ? 1.f : 0.f;
        it.onChange = [i, change](Item& self) { change(i, self.boolVal); };
        tab.items.push_back(std::move(it));
    }
}

SyncColor addColorRow(Tab& tab, TabbedOverlayScreen& screen, std::string description, ColorPalette::Request ask,
                      std::function<int()> get) {
    auto& i18n = nxui::I18n::instance();
    Item it;
    it.label = ask.title;
    it.type = ItemType::Action;
    it.swatch = [ask, get]() {
        const int value = get();
        return value >= 0 ? switchu::folders::colorForIndex(value)
            : ask.colorOf ? ask.colorOf(value) : nxui::Color(0.f, 0.f, 0.f, 0.f);
    };
    it.onChange = [ask, get, &screen](Item&) {
        ColorPalette::Request now = ask;
        now.value = get();
        screen.openPalette(std::move(now));
    };
    const std::size_t row = tab.items.size();
    tab.items.push_back(std::move(it));
    SyncColor sync = [row, first = std::move(ask.first), get = std::move(get), description = std::move(description),
                      byTheme = i18n.tr("palette.by_theme", "The theme gives them now: \"Theme colors\", in Customize > HOME menu.")]
                     (Tab& t, bool hidden) {
        Item& self = t.items[row];
        self.hidden = hidden;
        self.enabled = !switchu::tones::s_on;
        self.description = self.enabled ? description : byTheme;
        self.buttonLabel = ColorPalette::nameOf(first, get());
    };
    sync(tab, false);
    return sync;
}

} // namespace settings::shells
