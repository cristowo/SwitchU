#include "ShellRows.hpp"
#include "widgets/FolderPalette.hpp"
#include "widgets/GlossyIcon.hpp"

#include <nxui/core/I18n.hpp>
#include <algorithm>
#include <array>
#include <bit>
#include <memory>

namespace settings::shells {

using ItemType = TabbedOverlayScreen::ItemType;
namespace colors = switchu::folders;

void drawShell(nxui::Renderer& ren, const nxui::Rect& body, float turn, RowShape shell, const nxui::Color& base,
               const nxui::Color& art, const nxui::Texture* cover, float opacity) {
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
        const bool round = shell == RowShape::Disc; // it cuts the cover itself
        if (!round && (whole.width < label.width * 0.85f || whole.height < label.height * 0.85f))
            ren.drawTextureSubRounded(cover, part, label, corner, {0.34f, 0.34f, 0.34f, opacity});
        if (round)
            ren.drawTextureSubRounded(cover, part, label, corner, nxui::Color::white().withAlpha(opacity));
        else
            ren.drawTextureRounded(cover, whole, std::min({whole.width * 0.07f, whole.height * 0.07f, corner}),
                                   nxui::Color::white().withAlpha(opacity));
    } else {
        ren.drawRoundedRect(label, art, corner);
    }
    GlossyIcon::drawOverArt(ren, shell, body, base, 1.f, opacity);
    ren.endTilt();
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

ColorChoices withNamedColors(ColorChoices choices) {
    auto& i18n = nxui::I18n::instance();
    // Two of real cases and cartridges, that no slider gives exactly.
    constexpr int kWhite = colors::kCustomColorFlag | 0xECECEF, kBlack = colors::kCustomColorFlag | 0x1C1C1F;
    const char* const names[][2] = {{"folder.color_blue", "Blue"}, {"folder.color_green", "Green"},
                                    {"folder.color_yellow", "Yellow"}, {"folder.color_orange", "Orange"},
                                    {"folder.color_red", "Red"}, {"folder.color_pink", "Pink"},
                                    {"folder.color_purple", "Purple"}, {"folder.color_gray", "Gray"}};
    for (int i = 0; i < colors::kFolderColorCount; ++i) choices.emplace_back(i, i18n.tr(names[i][0], names[i][1]));
    choices.emplace_back(kWhite, i18n.tr("folder.color_white", "White"));
    choices.emplace_back(kBlack, i18n.tr("folder.color_black", "Black"));
    constexpr int kVivid[kVividColors] = {0x0062FF, 0x00C424, 0xFFD400, 0xFF6200, 0xEB0014, 0xFF0A8C, 0x7A0DFF};
    for (int i = 0; i < kVividColors; ++i) // of the same names
        choices.emplace_back(colors::kCustomColorFlag | kVivid[i], i18n.tr(names[i][0], names[i][1]) + " "
                             + i18n.tr("folder.color_vivid", "(vivid)"));
    return choices;
}

SyncColor addColorRows(Tab& tab, std::string label, std::string description, const ColorChoices& first,
                       std::function<int()> get, std::function<void(int)> set) {
    auto& i18n = nxui::I18n::instance();
    std::vector<int> choices; // the last option, the free colour, is none of them
    Item it;
    it.label = std::move(label);
    it.description = std::move(description);
    it.type = ItemType::Selector;
    for (const auto& [choice, name] : withNamedColors(first)) {
        choices.push_back(choice);
        it.options.push_back(name);
    }
    it.options.push_back(i18n.tr("folder.color_custom", "Custom"));

    // Where the sliders are: a colour alone forgets the hue when it is a grey.
    const auto hsv = std::make_shared<std::array<float, 3>>(std::array{0.58f, 0.65f, 0.75f});
    const auto free = [hsv]() { return colors::packCustomColor(colors::hsvToColor((*hsv)[0], (*hsv)[1], (*hsv)[2])); };
    it.onChange = [choices, set, free](Item& self) {
        const auto index = static_cast<std::size_t>(std::max(0, self.intVal));
        set(index < choices.size() ? choices[index] : free());
    };
    const std::size_t row = tab.items.size();
    tab.items.push_back(std::move(it));
    const char* const sliders[3][2] = {{"folder.color_hue", "Hue"},
                                       {"folder.color_saturation", "Saturation"},
                                       {"folder.color_brightness", "Brightness"}};
    for (std::size_t i = 0; i < 3; ++i) {
        Item slider;
        slider.label = i18n.tr(sliders[i][0], sliders[i][1]);
        slider.type = ItemType::Slider;
        slider.indentLevel = 1;
        slider.sliderSteps = i == 0 ? 36 : 20;
        slider.onChange = [hsv, i, set, free](Item& self) {
            (*hsv)[i] = std::clamp(self.floatVal, 0.f, 1.f);
            set(free());
        };
        tab.items.push_back(std::move(slider));
    }
    SyncColor sync = [row, choices, get = std::move(get), hsv, free](Tab& t, bool hidden) {
        const int choice = get();
        const auto at = std::find(choices.begin(), choices.end(), choice);
        t.items[row].intVal = static_cast<int>(at - choices.begin());
        t.items[row].hidden = hidden;
        const bool isFree = at == choices.end();
        if (isFree && free() != choice) // set elsewhere
            colors::colorToHsv(colors::colorForIndex(choice), (*hsv)[0], (*hsv)[1], (*hsv)[2]);
        for (std::size_t i = 0; i < 3; ++i) {
            Item& slider = t.items[row + 1 + i];
            slider.hidden = hidden || !isFree;
            if (slider.floatVal != (*hsv)[i]) slider.floatVal = slider.anim01 = (*hsv)[i];
        }
    };
    sync(tab, false);
    return sync;
}

} // namespace settings::shells
