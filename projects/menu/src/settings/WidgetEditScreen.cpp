#include "WidgetEditScreen.hpp"
#include "SettingItemWidgets.hpp"
#include "ShellRows.hpp"
#include "tabs/TabBuilders.hpp"
#include "icons/PackGlyphs.hpp"
#include <nxui/core/I18n.hpp>
#include <nxui/core/Renderer.hpp>
#include <algorithm>
#include <cmath>
#include <utility>

using namespace switchu::widgets;

namespace {

std::string tr(const char* key, const char* fallback) {
    return nxui::I18n::instance().tr(key, fallback);
}

struct TypeText {
    const char* name;  // i18n: widget.<key>
    const char* title;
    const char* about; // i18n: widget.about_<typeKey>
    std::uint32_t glyph;
};

TypeText textOf(WidgetType type) {
    switch (type) {
        case WidgetType::Clock: return {"widget.clock", "Clock", "The time, in three styles", 0xE8B5};
        case WidgetType::RecentlyPlayed: return {"widget.recently_played", "Keep playing", "Your last game, one press away", 0xE889};
        case WidgetType::ImagePin: return {"widget.image_pin", "Photo", "Game art or a picture of yours", 0xE3F4};
        case WidgetType::Batteries: return {"widget.batteries", "Batteries", "The console and its controllers", 0xE1A4};
        case WidgetType::NowPlaying: return {"widget.now_playing", "Music", "What is playing, with its controls", 0xE405};
        case WidgetType::Calendar: return {"widget.calendar", "Calendar", "The day, the week or the month", 0xE935};
        case WidgetType::SpotifyPlaylists: return {"widget.spotify_playlists", "Playlist", "Your Spotify and YouTube playlists", 0xE03D};
        case WidgetType::Profile: return {"widget.profile", "My profile", "Your level and your next medal", 0xE7FD};
        case WidgetType::RandomGame: return {"widget.random", "Which game?", "A die that chooses for you", 0xEB40};
        case WidgetType::Storage: return {"widget.storage", "Storage", "Free space on the console and the microSD", 0xE1DB};
        case WidgetType::Note: return {"widget.note", "Note", "A text of yours, always in sight", 0xE06F};
        case WidgetType::Countdown: return {"widget.countdown", "Countdown", "Days left until a date", 0xE88B};
        case WidgetType::Pin: return {"widget.pin", "Pin", "A PNG cut out along its shape, with a border", 0xF10D};
    }
    return {"widget.title", "Widget", "", 0xE1BD};
}

std::string sizeText(WidgetSize size) {
    return std::to_string(size.columns) + "x" + std::to_string(size.rows);
}

} // namespace

std::string WidgetEditScreen::typeName(WidgetType type) {
    const auto text = textOf(type);
    return tr(text.name, text.title);
}

std::uint32_t WidgetEditScreen::typeGlyph(WidgetType type) { return textOf(type).glyph; }

bool WidgetEditScreen::isPinned(const Widget& widget) {
    return widget.type == WidgetType::ImagePin && widget.assetRef.rfind("widget:pins/", 0) == 0;
}

WidgetEditScreen::WidgetEditScreen() : TabbedOverlayScreen(ScreenMode::GameOptions) {}

void WidgetEditScreen::openToAdd() {
    m_adding = true;
    m_photo = m_stale = false;
    m_keepsTab = false;
    m_draftTab = -1;
    m_row = 0;
    m_types.clear();
    for (const WidgetType type : kWidgetTypes)
        if (!supportedSizes(type, m_mode).empty()) m_types.push_back(type);
    m_tabs.clear();
    warmup();
    show();
}

void WidgetEditScreen::openToEdit(const Widget& widget, bool atContent) {
    m_adding = false;
    m_photo = m_stale = false;
    m_widget = widget;
    m_row = 0;
    m_sizeIndex = 0;
    loadChoices();
    m_tabs.clear();
    // From adding it the panel is already up: it only turns the page. One with
    // nothing to choose but its look starts there.
    Tab own;
    addContent(own);
    m_tabIndex = own.items.empty() ? m_lookTab : 0;
    m_keepsTab = true;
    m_tabScrollY = m_tabScrollTarget = 0.f;
    m_contentIdx = 0;
    m_scrollY = m_scrollTarget = 0.f;
    warmup();
    show();
    if (atContent) m_focusArea = FocusArea::Content;
}

void WidgetEditScreen::openPhoto(const Widget& widget) {
    openToEdit(widget, false);
    m_photo = true;
}

// Asked for by a row of the list itself: rebuilding it right away would pull
// the row from under its own press.
void WidgetEditScreen::refresh(const Widget& widget) {
    if (m_adding || widget.id != m_widget.id) return;
    m_widget = widget;
    loadChoices();
    m_stale = true;
}

void WidgetEditScreen::onContentUpdate(float dt) {
    if (std::exchange(m_stale, false)) {
        const int tab = m_tabIndex, content = m_contentIdx;
        buildTabs();
        m_tabIndex = std::clamp(tab, 0, static_cast<int>(m_tabs.size()) - 1);
        rebuildContentItems();
        m_contentIdx = std::clamp(content, 0, std::max(0, focusableCount() - 1));
        if (!usesCustomContentLayout()) scrollToFocused();
    }
    TabbedOverlayScreen::onContentUpdate(dt);
}

void WidgetEditScreen::render(nxui::Renderer& ren) {
    if (!m_photo) {
        TabbedOverlayScreen::render(ren);
        return;
    }
    if (!isVisible() || !isActive()) return;
    const float opacity = visibilityProgress();
    const nxui::Rect screen{0.f, 0.f, m_canvasW, m_canvasH};
    ren.drawRect(screen, nxui::Color(0.f, 0.f, 0.f, 0.94f * opacity));
    const auto* picture = m_host.photo ? m_host.photo() : nullptr;
    if (!picture || picture->width() <= 0 || picture->height() <= 0) return;
    const float width = static_cast<float>(picture->width()), height = static_cast<float>(picture->height());
    const float scale = std::min(screen.width / width, screen.height / height);
    ren.drawTexture(picture, {(screen.width - width * scale) * 0.5f, (screen.height - height * scale) * 0.5f,
                              width * scale, height * scale}, nxui::Color::white().withAlpha(opacity));
}

void WidgetEditScreen::syncDraft() {
    if (!m_adding || m_draftTab == m_tabIndex || m_types.empty()) return;
    m_draftTab = std::clamp(m_tabIndex, 0, static_cast<int>(m_types.size()) - 1);
    m_widget = {};
    m_widget.type = m_types[static_cast<std::size_t>(m_draftTab)];
    m_widget.fill = true; // a new photo covers its tile
    if (m_widget.type == WidgetType::ImagePin) m_widget.border = kFrameWood;
    m_widget.size = {0, 0};
    m_row = 0;
    loadChoices();
}

void WidgetEditScreen::loadChoices() {
    // A pinned playlist is a playlist: those sizes, not a photo's.
    m_sizes = supportedSizes(isPinned(m_widget) && m_mode == AppLayoutMode::Grid
                                 ? WidgetType::SpotifyPlaylists : m_widget.type, m_mode);
    const auto usual = m_sizes.empty() ? Size{1, 1} : m_sizes.front();
    if (m_mode == AppLayoutMode::Grid)
        std::erase_if(m_sizes, [this](Size size) { return size.columns > m_columns || size.rows > m_rows; });
    if (m_sizes.empty()) m_sizes.push_back({1, 1});
    std::stable_sort(m_sizes.begin(), m_sizes.end(), [](Size a, Size b) {
        const int fa = settings::widgets::tileFace(a), fb = settings::widgets::tileFace(b);
        return fa != fb ? fa < fb : a.columns * a.rows < b.columns * b.rows;
    });
    const auto indexOf = [this](Size size) {
        const auto found = std::find(m_sizes.begin(), m_sizes.end(), size);
        return found == m_sizes.end() ? -1 : static_cast<int>(found - m_sizes.begin());
    };
    const int own = indexOf(m_widget.size);
    m_savedSize = m_adding ? -1 : own;
    m_sizeIndex = std::max(0, own >= 0 ? own : indexOf(usual));
}

std::vector<std::string> WidgetEditScreen::stylesOf(const Widget& widget, bool framed) {
    switch (widget.type) {
        case WidgetType::Clock:
            return {tr("widget.style_digital", "Digital"), tr("widget.style_analog", "Hands"),
                    tr("widget.style_flip", "Flip clock")};
        case WidgetType::RecentlyPlayed:
            return {tr("widget.style_banner", "Artwork"), tr("widget.style_card", "Card")};
        case WidgetType::NowPlaying:
            return {tr("widget.style_cover", "Cover"), tr("widget.style_turntable", "Turntable"),
                    tr("widget.style_sleeve", "Sleeve"), tr("widget.style_cassette", "Cassette")};
        case WidgetType::SpotifyPlaylists:
            return {tr("widget.style_record", "Record"), tr("widget.style_cover", "Cover")};
        case WidgetType::ImagePin:
            if (isPinned(widget))
                return {tr("widget.style_cover", "Cover"), tr("widget.style_record", "Record")};
            if (framed)
                return {tr("widget.no_frame", "Without frame"), tr("widget.with_frame", "With frame")};
            break;
        default: break;
    }
    return {};
}

ColorPalette::Choices WidgetEditScreen::borderChoices(const Widget& widget) {
    if (widget.type == WidgetType::Pin) return {{kPinNoBorder, tr("widget.pin_no_border", "Without border")}};
    if (widget.type == WidgetType::ImagePin && !isPinned(widget)) return {{kFrameWood, tr("widget.frame_wood", "Wood")}};
    return {};
}

// ── The choices ──

void WidgetEditScreen::announceChoice() {
    if (m_navSfxCb) m_navSfxCb();
    if (!m_accessibilityCb) return;
    const auto names = styleNames();
    m_accessibilityCb(m_row == 1 && m_widget.style < static_cast<int>(names.size())
        ? names[static_cast<std::size_t>(m_widget.style)]
        : sizeText(m_sizes[static_cast<std::size_t>(m_sizeIndex)]));
}

void WidgetEditScreen::pickSize(int index) {
    index = std::clamp(index, 0, static_cast<int>(m_sizes.size()) - 1);
    if (index == m_sizeIndex) return;
    m_sizeIndex = index;
    announceChoice();
}

void WidgetEditScreen::pickStyle(int index) {
    const int count = static_cast<int>(styleNames().size());
    index = std::clamp(index, 0, std::max(0, count - 1));
    if (index == m_widget.style) return;
    m_widget.style = index;
    announceChoice();
}

bool WidgetEditScreen::step(int delta) {
    if (m_photo) return true;
    if (m_focusArea != FocusArea::Content) return false;
    if (m_row == 1) {
        if (delta < 0 && m_widget.style == 0) { // off the first one: to the list
            m_focusArea = FocusArea::Tabs;
            if (m_navSfxCb) m_navSfxCb();
            return true;
        }
        pickStyle(m_widget.style + delta);
        return true;
    }
    if (delta < 0 && m_sizeIndex == 0) {
        m_focusArea = FocusArea::Tabs;
        if (m_navSfxCb) m_navSfxCb();
        return true;
    }
    pickSize(m_sizeIndex + delta);
    return true;
}

bool WidgetEditScreen::changeRow(int row) {
    if (m_photo) return true;
    if (m_focusArea != FocusArea::Content) return false;
    if (row != m_row && !styleNames().empty()) {
        m_row = row;
        announceChoice();
    }
    return true;
}

bool WidgetEditScreen::handleCustomNavRight() {
    if (!usesCustomContentLayout()) return false;
    if (m_photo) return true;
    syncDraft();
    if (m_focusArea != FocusArea::Tabs) return step(+1);
    m_focusArea = FocusArea::Content;
    m_row = 0;
    if (m_navSfxCb) m_navSfxCb();
    return true;
}

bool WidgetEditScreen::handleCustomPressB() {
    if (m_photo) hide();
    return m_photo;
}

bool WidgetEditScreen::handleCustomPressA() {
    if (handleCustomPressB()) return true;
    syncDraft();
    if (m_focusArea == FocusArea::Tabs) return handleCustomNavRight();
    if (m_activateSfxCb) m_activateSfxCb();
    m_widget.size = m_sizes[static_cast<std::size_t>(m_sizeIndex)];
    const Widget chosen = m_widget; // the menu may change what this shows
    if (m_adding) {
        if (m_host.add) m_host.add(chosen);
    } else if (m_host.look) {
        m_host.look(chosen);
    }
    return true;
}

bool WidgetEditScreen::handleCustomTouch(nxui::Input& input, const nxui::Rect&, const nxui::Rect&,
                                         const nxui::Rect& content) {
    if (m_photo) {
        if (input.touchUp()) hide();
        return true;
    }
    if (!content.contains(input.touchX(), input.touchY())) return false; // the list keeps its own
    if (!input.touchUp() || std::fabs(input.touchDeltaX()) > 20.f || std::fabs(input.touchDeltaY()) > 20.f)
        return true;
    const auto hit = [&input](const std::vector<nxui::Rect>& rects) {
        for (std::size_t i = 0; i < rects.size(); ++i)
            if (rects[i].expanded(4.f).contains(input.touchX(), input.touchY())) return static_cast<int>(i);
        return -1;
    };
    if (const int size = hit(m_sizeChips); size >= 0) {
        m_focusArea = FocusArea::Content;
        m_row = 0;
        pickSize(size);
    } else if (const int style = hit(m_stylePills); style >= 0) {
        m_focusArea = FocusArea::Content;
        m_row = 1;
        pickStyle(style);
    } else if (m_tile.contains(input.touchX(), input.touchY())) {
        m_focusArea = FocusArea::Content;
        handleCustomPressA(); // tapping the widget itself takes it
    }
    return true;
}

// ── Drawing ──

nxui::Rect WidgetEditScreen::drawWidget(nxui::Renderer& ren, const Widget& widget, const WidgetFace& face,
                                        const FaceLive& live, const nxui::Rect& area, bool centred,
                                        const nxui::Theme& theme, float opacity) {
    const float aspect = static_cast<float>(widget.size.columns) / std::max(1, widget.size.rows);
    const float height = std::min(area.height, area.width / aspect);
    const nxui::Rect box{centred ? area.center().x - height * aspect * 0.5f : area.x, area.center().y - height * 0.5f,
                         height * aspect, height};
    const float radius = std::min(16.f, height * 0.16f);
    if (widget.type != WidgetType::Pin && !isBare(face, live)) // (those have no card)
        ren.drawRoundedRect(box, theme.panelBorder.withAlpha(0.3f * opacity), radius);
    drawWidgetFace(ren, face, live, box, radius, opacity);
    return box;
}

ColorPalette::Request WidgetEditScreen::askBorder(std::string title) {
    ColorPalette::Request ask;
    ask.title = std::move(title);
    ask.first = borderChoices(m_widget);
    ask.set = [this](int color) {
        m_widget.border = color;
        if (m_host.change) m_host.change(m_widget);
    };
    ask.preview = [this](nxui::Renderer& ren, const nxui::Rect& area, const nxui::Theme& theme, float opacity) {
        if (m_host.face && m_host.live)
            drawWidget(ren, m_widget, m_host.face(m_widget), *m_host.live, area, true, theme, opacity);
    };
    return ask;
}

void WidgetEditScreen::drawOverlayHeader(nxui::Renderer& ren, const nxui::Rect& panel, float opacity) {
    if (!m_theme || !m_font || !m_smallFont) return;
    syncDraft();
    constexpr float kPad = 30.f, kBox = 88.f;
    nxui::Rect box{panel.x + kPad, panel.y + kPad, kBox, kBox};
    const bool playlist = isPinned(m_widget);
    const WidgetType type = playlist ? WidgetType::SpotifyPlaylists : m_widget.type;
    if (usesCustomContentLayout() || !m_host.face || !m_host.live) {
        ren.drawRoundedRect(box, m_theme->panelBorder.withAlpha(0.22f * opacity), 18.f);
        drawTabGlyph(ren, static_cast<TabGlyph>(typeGlyph(type)), box.center(),
                     m_theme->cursorNormal.withAlpha(opacity), 1.7f, m_iconFont);
    } else {
        // The widget itself, always in sight while its content changes.
        box = drawWidget(ren, m_widget, m_host.face(m_widget), *m_host.live, {box.x, box.y, 210.f, kBox}, false, *m_theme, opacity);
    }
    const float textX = box.right() + 24.f;
    const float textW = std::max(0.f, panel.right() - kPad - textX);
    ren.drawText(settings::widgets::fitTextToWidth(m_font, typeName(type), 1.f, textW),
                 {textX, panel.y + kPad + 14.f}, m_font, m_theme->textPrimary.withAlpha(opacity), 1.f);
    const std::string aboutKey = std::string("widget.about_") + typeKey(type);
    ren.drawText(settings::widgets::fitTextToWidth(m_smallFont, tr(aboutKey.c_str(), textOf(type).about), 0.82f, textW),
                 {textX, panel.y + kPad + 52.f}, m_smallFont, m_theme->textSecondary.withAlpha(opacity), 0.82f);
    ren.drawRoundedRect({panel.x + kPad, panel.y + kPad + overlayHeaderHeight() - 14.f,
                         panel.width - kPad * 2.f, 1.5f},
                        m_theme->panelBorder.withAlpha(0.25f * opacity), 0.75f);
}

void WidgetEditScreen::drawCustomContent(nxui::Renderer& ren, const nxui::Rect&, const nxui::Rect& cr,
                                         float opacity) {
    if (!m_theme || !m_font || !m_smallFont || !m_host.face || !m_host.live) return;
    syncDraft();
    if (m_sizes.empty()) return;
    const bool inContent = m_focusArea == FocusArea::Content;
    const auto accent = m_theme->cursorNormal;
    const auto soft = m_theme->textSecondary;

    settings::widgets::drawTileSizeChips(ren, cr, m_sizes, m_sizeIndex, m_savedSize,
                                         inContent && m_row == 0, *m_theme, m_smallFont, opacity, m_sizeChips);

    // Its styles, as pills in one row.
    float top = cr.y + 90.f;
    m_stylePills.clear();
    if (const auto names = styleNames(); !names.empty()) {
        constexpr float kPillH = 30.f, kPillGap = 8.f, kPillPad = 14.f;
        float scale = 0.76f, total = 0.f;
        const auto widthOf = [&] {
            total = kPillGap * (static_cast<float>(names.size()) - 1.f);
            for (const auto& name : names) total += m_smallFont->measure(name).x * scale + kPillPad * 2.f;
        };
        for (widthOf(); total > cr.width - 48.f && scale > 0.5f; widthOf()) scale -= 0.04f;
        float x = cr.x + 24.f;
        for (std::size_t i = 0; i < names.size(); ++i) {
            const auto size = m_smallFont->measure(names[i]);
            const nxui::Rect pill{x, top, size.x * scale + kPillPad * 2.f, kPillH};
            const bool on = static_cast<int>(i) == m_widget.style;
            const bool focused = on && inContent && m_row == 1;
            ren.drawRoundedRect(pill, (focused ? accent : m_theme->panelBorder)
                                          .withAlpha((focused ? 0.95f : on ? 0.34f : 0.14f) * opacity), kPillH * 0.5f);
            if (on && !focused)
                ren.drawRoundedRectOutline(pill, accent.withAlpha(0.8f * opacity), kPillH * 0.5f, 1.5f);
            ren.drawText(names[i], {pill.x + kPillPad, pill.y + (kPillH - size.y * scale) * 0.5f}, m_smallFont,
                         (focused ? nxui::Color::white() : on ? m_theme->textPrimary : soft).withAlpha(opacity), scale);
            m_stylePills.push_back(pill);
            x = pill.right() + kPillGap;
        }
        top += kPillH + 16.f;
    }

    Widget shown = m_widget;
    shown.size = m_sizes[static_cast<std::size_t>(m_sizeIndex)];
    auto face = m_host.face(shown);
    const nxui::Rect area{cr.x + 24.f, top, cr.width - 48.f, cr.bottom() - top - 62.f};
    std::string where;
    const auto drawCard = [&](float outerRadius, float innerRadius) {
        if (shown.type == WidgetType::Pin || isBare(face, *m_host.live)) { // no card: only where it goes
            ren.drawRoundedRectOutline(m_tile.expanded(4.f), accent.withAlpha(0.85f * opacity), outerRadius, 2.5f);
            return;
        }
        ren.drawRoundedRect(m_tile.expanded(4.f), accent.withAlpha(0.85f * opacity), outerRadius);
        ren.drawRoundedRect(m_tile, m_theme->panelBase.withAlpha(opacity), innerRadius);
    };

    if (m_mode == AppLayoutMode::Grid) {
        // The user's own page, what is on it, and the widget where it goes.
        const Place place = m_host.place ? m_host.place(shown) : Place{};
        const auto taken = m_host.taken ? m_host.taken(place.page, m_widget.id) : std::vector<bool>{};
        constexpr float kGapRatio = 0.12f;
        const float cell = std::min(area.width / (m_columns + (m_columns - 1) * kGapRatio),
                                    area.height / (m_rows + (m_rows - 1) * kGapRatio));
        const float gap = cell * kGapRatio, radius = cell * 0.16f;
        const float gx = area.x + (area.width - (m_columns * cell + (m_columns - 1) * gap)) * 0.5f;
        const float gy = area.y + (area.height - (m_rows * cell + (m_rows - 1) * gap)) * 0.5f;
        for (int i = 0; i < m_columns * m_rows; ++i) {
            const bool busy = i < static_cast<int>(taken.size()) && taken[static_cast<std::size_t>(i)];
            ren.drawRoundedRect({gx + (i % m_columns) * (cell + gap), gy + (i / m_columns) * (cell + gap), cell, cell},
                                m_theme->panelBorder.withAlpha((busy ? 0.42f : 0.14f) * opacity), radius);
        }
        m_tile = {gx + (place.cell % m_columns) * (cell + gap), gy + (place.cell / m_columns) * (cell + gap),
                  shown.size.columns * cell + (shown.size.columns - 1) * gap,
                  shown.size.rows * cell + (shown.size.rows - 1) * gap};
        drawCard(radius + 4.f, radius);
        drawWidgetFace(ren, face, *m_host.live, m_tile, radius, opacity);
        where = tr("widget.page", "Page") + " " + std::to_string(place.page + 1);
        if (place.moved)
            where = tr("widget.moved_place", "It does not fit there: it goes to the first free gap") + " · " + where;
    } else {
        // One row: a single tile, as tall as that view shows them.
        const float height = std::min({area.height, 250.f, area.width / m_rowAspect});
        const float width = height * m_rowAspect;
        m_tile = {area.x + (area.width - width) * 0.5f, area.y + (area.height - height) * 0.5f, width, height};
        drawCard(22.f, 18.f);
        drawWidgetFace(ren, face, *m_host.live, m_tile, 18.f, opacity);
    }

    const float line = cr.width - 48.f;
    if (!where.empty())
        ren.drawText(settings::widgets::fitTextToWidth(m_smallFont, where, 0.72f, line),
                     {cr.x + 24.f, cr.bottom() - 50.f}, m_smallFont, soft.withAlpha(0.9f * opacity), 0.72f);
    const std::string hint = !inContent ? tr("widget.enter_look", "Press right to choose its size and style")
        : m_adding ? tr("widget.add_hint", "A: add it to HOME") : tr("widget.use_hint", "A: use it like this");
    ren.drawText(settings::widgets::fitTextToWidth(m_smallFont, hint, 0.72f, line),
                 {cr.x + 24.f, cr.bottom() - 26.f}, m_smallFont, soft.withAlpha(0.9f * opacity), 0.72f);
}

// ── The list on the left ──

void WidgetEditScreen::buildTabs() {
    m_tabs.clear();
    if (m_adding) {
        for (const WidgetType type : m_types) {
            Tab tab;
            tab.name = typeName(type);
            tab.glyph = static_cast<TabGlyph>(typeGlyph(type));
            m_tabs.push_back(std::move(tab));
        }
    } else {
        m_tabs.push_back(mainTab());
        Tab look;
        // A photo's, like a game's, has only sizes.
        look.name = isPlainPhoto() ? tr("game.tile_size", "Tile size") : tr("widget.tab_look", "Look");
        look.glyph = TabGlyph::TileSize;
        m_lookTab = static_cast<int>(m_tabs.size());
        m_tabs.push_back(std::move(look));
        if (isPlainPhoto()) {
            m_tabs.push_back(frameTab());
            if (!m_widget.text.empty()) m_tabs.push_back(artworkTab());
        }
    }
    rebuildTabBar();
    rebuildContentItems();
}

TabbedOverlayScreen::SettingItem WidgetEditScreen::askRow(const std::string& label, const std::string& description,
                                                          const std::string& button, Ask ask) {
    SettingItem item;
    item.type = ItemType::Action;
    item.label = label;
    item.description = description;
    item.buttonLabel = button;
    item.onChange = [this, ask](SettingItem&) {
        if (m_host.ask) m_host.ask(ask, Widget(m_widget));
    };
    return item;
}

int WidgetEditScreen::shape() const {
    if (m_mode == AppLayoutMode::Grid) return settings::widgets::tileFace(m_widget.size);
    return m_rowAspect > 1.1f ? 1 : m_rowAspect < 0.9f ? 2 : 0;
}

// What it is, how it is on HOME and taking it away: a game's options begin so too.
TabbedOverlayScreen::Tab WidgetEditScreen::mainTab() {
    using settings::tabs::addSection;
    Tab tab;
    const WidgetType type = isPinned(m_widget) ? WidgetType::SpotifyPlaylists : m_widget.type;
    tab.name = typeName(type);
    // Its own, unless the icon pack dresses the tabs beside it.
    tab.glyph = switchu::icons::packGlyph(switchu::icons::PackSlot::OptionsWidget)
        ? TabGlyph::Widget : static_cast<TabGlyph>(typeGlyph(type));
    addSection(tab, isPlainPhoto() ? tr("widget.photo_picture", "Picture") : tr("widget.tab_content", "Content"));
    addContent(tab);
    if (tab.items.size() == 1) tab.items.clear();
    addSection(tab, tr("game.on_home", "On HOME"));
    addOnHome(tab);
    addSection(tab, tr("game.danger_zone", "Remove"));
    auto remove = askRow(tr("widget.delete", "Delete widget"), {}, tr("widget.remove", "Remove"), Ask::Remove);
    remove.destructive = true;
    tab.items.push_back(std::move(remove));
    return tab;
}

void WidgetEditScreen::addContent(Tab& tab) {
    const std::string choose = tr("widget.choose", "Choose");
    if (isPinned(m_widget) || m_widget.type == WidgetType::SpotifyPlaylists) {
        const bool pinned = isPinned(m_widget);
        tab.items.push_back(askRow(pinned ? tr("widget.pin_change", "Change playlist")
                                          : tr("widget.pin_one", "Always the same playlist"),
                                   tr("widget.pin_one_desc", "Choose one from Spotify or YouTube"), choose, Ask::FixPlaylist));
        if (pinned) {
            tab.items.push_back(askRow(tr("widget.pin_refresh", "Refresh playlist"),
                                       tr("widget.pin_refresh_desc", "Reads its name and cover again"),
                                       tr("widget.pin_refresh_button", "Refresh"), Ask::RefreshPlaylist));
            tab.items.push_back(askRow(tr("widget.pin_all", "Go through all of them"),
                                       tr("widget.pin_all_desc", "X on the widget goes to the next one"),
                                       tr("widget.use", "Use"), Ask::AllPlaylists));
        }
        return;
    }
    switch (m_widget.type) {
        case WidgetType::Note:
            tab.items.push_back(askRow(tr("widget.note_text", "Text"), m_widget.text,
                                       tr("widget.write", "Write"), Ask::Write));
            break;
        case WidgetType::Countdown:
            tab.items.push_back(askRow(tr("widget.countdown_name", "Name"), m_widget.text,
                                       tr("widget.write", "Write"), Ask::Name));
            tab.items.push_back(askRow(tr("widget.countdown_date", "Date"),
                m_widget.date == 0 ? std::string()
                    : dayAndMonth(m_widget.date / 100 % 100 - 1, m_widget.date % 100, m_widget.date / 10000),
                choose, Ask::Date));
            break;
        case WidgetType::Pin: {
            tab.items.push_back(askRow(tr("widget.photo_picture", "Picture"),
                                       tr("widget.pin_picture_desc", "Yours: PNG with a see-through background, up to 2048 px, in config/SwitchU/widgets/assets"),
                                       choose, Ask::SdPicture));
            const auto sync = settings::shells::addColorRow(tab, *this,
                tr("widget.pin_border_desc", "It goes around the shape of the picture"),
                askBorder(tr("widget.pin_border", "Border")),
                [this]() { return m_widget.border; });
            tab.onUpdate = [sync](Tab& t, TabbedOverlayScreen&) { sync(t, false); };
            break;
        }
        case WidgetType::ImagePin: {
            tab.items.push_back(askRow(tr("widget.photo_game", "Art of one of your games"),
                                       m_widget.gameId != 0 ? m_widget.text : std::string("SteamGridDB"),
                                       choose, Ask::InstalledGame));
            tab.items.push_back(askRow(tr("widget.photo_search", "Art of any other game"),
                                       m_widget.gameId == 0 && !m_widget.text.empty()
                                           ? m_widget.text : tr("widget.photo_search_desc", "Search SteamGridDB by name"),
                                       tr("widget.search", "Search"), Ask::SearchName));
            tab.items.push_back(askRow(tr("widget.photo_sd", "A picture of yours"),
                                       tr("widget.photo_sd_desc", "From config/SwitchU/widgets/assets"),
                                       choose, Ask::SdPicture));
            break;
        }
        default: break;
    }
}

void WidgetEditScreen::addOnHome(Tab& tab) {
    const bool pin = m_widget.type == WidgetType::Pin;
    const bool photo = pin || (m_widget.type == WidgetType::ImagePin && !isPinned(m_widget));
    if (photo || m_widget.type == WidgetType::RecentlyPlayed) {
        const std::string game = photo && m_host.gameTitle
            ? m_host.gameTitle(m_widget.launchId != 0 ? m_widget.launchId : m_widget.gameId) : std::string();
        SettingItem launch;
        launch.type = ItemType::Toggle;
        launch.label = tr("widget.launch", "A starts the game");
        launch.description = photo && !pin ? tr("widget.launch_photo_desc", "Off: A shows the picture full screen")
                                   : tr("widget.launch_recent_desc", "Off: the widget only shows it");
        launch.enabled = !photo || !game.empty();
        launch.boolVal = m_widget.launch && launch.enabled;
        launch.anim01 = launch.boolVal ? 1.f : 0.f;
        launch.onChange = [this](SettingItem& item) {
            m_widget.launch = item.boolVal;
            if (m_host.change) m_host.change(m_widget);
        };
        tab.items.push_back(std::move(launch));
        if (photo)
            tab.items.push_back(askRow(tr("widget.launch_game", "Which game it starts"),
                                       game.empty() ? tr("widget.launch_none", "None yet") : game,
                                       tr("widget.choose", "Choose"), Ask::LaunchGame));
    }
    if (m_mode == AppLayoutMode::Grid)
        tab.items.push_back(askRow(tr("widget.move", "Move"),
                                   tr("widget.move_desc", "The same as Y on the widget"),
                                   tr("widget.move", "Move"), Ask::Move));
    if (m_host.hiddenViews)
        tab.items.push_back(settings::shells::homeViewsRow(
            m_host.groups && !m_host.groups(m_widget).empty()
                ? tr("groups.show_in_desc", "Unticked, it leaves that view (+ there brings it back). In its groups it is always seen.")
                : tr("widget.show_in_desc", "Untick one and it leaves it. To bring it back: here, or with + in that view."),
            m_host.hiddenViews(m_widget), !supportedSizes(m_widget.type, AppLayoutMode::DynamicLine).empty(),
            [this](unsigned hidden) { if (m_host.hide) m_host.hide(m_widget, hidden); }));
    if (m_host.groups)
        settings::shells::addGroupRows(tab, m_host.groups(m_widget),
            [this](int group, bool in) { if (m_host.setGroup) m_host.setGroup(m_widget, group, in); });
}

TabbedOverlayScreen::Tab WidgetEditScreen::frameTab() {
    using settings::tabs::addSection;
    Tab tab;
    tab.name = tr("widget.frame", "Frame");
    tab.glyph = TabGlyph::Frame;
    const auto changed = [this] { if (m_host.change) m_host.change(m_widget); };
    addSection(tab, tr("widget.frame", "Frame"));
    SettingItem on;
    on.type = ItemType::Toggle;
    on.label = tr("widget.frame_on", "Photo frame");
    on.description = tr("widget.frame_on_desc", "In 3D: it moves with the right stick");
    on.boolVal = m_widget.style == 1;
    on.anim01 = on.boolVal ? 1.f : 0.f;
    on.onChange = [this, changed](SettingItem& item) {
        m_widget.style = item.boolVal ? 1 : 0;
        changed();
    };
    tab.items.push_back(std::move(on));
    const auto sync = settings::shells::addColorRow(tab, *this, {},
        askBorder(tr("widget.frame_color", "Its color")),
        [this]() { return m_widget.border; });
    tab.onUpdate = [this, sync](Tab& t, TabbedOverlayScreen&) { sync(t, m_widget.style != 1); };
    addSection(tab, tr("widget.photo_frame", "Framing"));
    SettingItem fill;
    fill.type = ItemType::Toggle;
    fill.label = tr("widget.photo_fill", "Fill the tile");
    fill.boolVal = m_widget.fill;
    fill.anim01 = m_widget.fill ? 1.f : 0.f;
    fill.onChange = [this, changed, after = tab.items.size() + 1](SettingItem& item) {
        m_widget.fill = item.boolVal;
        changed();
        auto& rows = m_tabs[static_cast<std::size_t>(m_tabIndex)].items;
        for (std::size_t i = after; i < rows.size(); ++i) rows[i].enabled = m_widget.fill;
    };
    tab.items.push_back(std::move(fill));
    const auto slider = [&](const std::string& label, float value, auto set) {
        SettingItem item;
        item.type = ItemType::Slider;
        item.label = label;
        item.floatVal = item.anim01 = value;
        item.enabled = m_widget.fill;
        item.onChange = [set, changed](SettingItem& moved) {
            set(moved.floatVal);
            changed();
        };
        tab.items.push_back(std::move(item));
    };
    slider(tr("widget.photo_zoom", "Zoom"), (m_widget.zoom - 1.f) * 0.5f,
           [this](float v) { m_widget.zoom = 1.f + v * 2.f; });
    slider(tr("widget.photo_x", "Left and right"), m_widget.focusX,
           [this](float v) { m_widget.focusX = v; });
    slider(tr("widget.photo_y", "Up and down"), m_widget.focusY,
           [this](float v) { m_widget.focusY = v; });
    return tab;
}

// Any of its pictures on any shape, not only the one that fits it.
TabbedOverlayScreen::Tab WidgetEditScreen::artworkTab() {
    Tab tab;
    tab.name = tr("themeshop.tabs.artwork", "Artwork"); // SteamGridDB's, as a game's
    tab.glyph = TabGlyph::SteamGridDb;
    if (!m_host.art) return tab;
    const std::string choose = tr("button.select", "Select");
    const auto artRow = [&](const std::string& name, Format format, Ask ask) {
        const Art art = m_host.art(m_widget, format);
        auto row = askRow(name, art.inUse ? tr("game.cover_in_use", "In use on this shape") : std::string(), choose, ask);
        if (!art.path.empty() && m_host.picture)
            row.thumb = [this, path = art.path]() { return m_host.picture(path); };
        row.pencilAndBin(!art.own ? nullptr : std::function<void(SettingItem&)>([this, format](SettingItem&) {
            if (m_host.clearArt) m_host.clearArt(Widget(m_widget), format);
        }));
        if (format) {
            const bool use = !art.path.empty() && !art.inUse; // there already: only shown
            if (use) {
                row.buttonLabel = tr("widget.use", "Use");
                row.buttonGlyph = 0xE5CA; // check
            }
            row.onChange = [this, use, format, at = static_cast<std::size_t>(shape())](SettingItem&) {
                Widget wanted = m_widget;
                wanted.art[at] = *format;
                if (!use) { // saved once a picture arrives
                    if (m_host.ask) m_host.ask(Ask::OtherPicture, wanted);
                    return;
                }
                m_widget = wanted;
                if (m_host.change) m_host.change(m_widget);
                m_stale = true;
            };
        }
        tab.items.push_back(std::move(row));
    };
    artRow(tr("game.steamgriddb.square_cover", "Square"), PhotoArt::Square, Ask::OtherPicture);
    artRow(tr("widget.format_icon", "Icon"), PhotoArt::Icon, Ask::OtherPicture);
    artRow(tr("game.steamgriddb.poster_wide", "Wide"), PhotoArt::Wide, Ask::OtherPicture);
    artRow(tr("widget.format_hero", "Background"), PhotoArt::Hero, Ask::OtherPicture);
    artRow(tr("game.steamgriddb.poster", "Tall"), PhotoArt::Poster, Ask::OtherPicture);
    artRow(tr("widget.photo_logo", "Logo"), std::nullopt, Ask::Logo);
    SettingItem logo;
    logo.type = ItemType::Toggle;
    logo.label = tr("widget.photo_logo_on", "The game's logo over it");
    logo.indentLevel = 3; // under the logo
    logo.boolVal = m_widget.logo;
    logo.anim01 = m_widget.logo ? 1.f : 0.f;
    logo.onChange = [this](SettingItem& item) {
        m_widget.logo = item.boolVal;
        if (m_host.change) m_host.change(m_widget);
    };
    tab.items.push_back(std::move(logo));
    return tab;
}
