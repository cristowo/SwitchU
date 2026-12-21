#include "widgets/IconPickerScreen.hpp"
#include "widgets/AdaptiveIconLoad.hpp"

#include <nxui/core/GpuDevice.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/Renderer.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace {
constexpr float kPanelW = 1000.f;
constexpr float kTop = 36.f;
constexpr float kBottomPad = 64.f;
constexpr float kHeaderH = 76.f;
constexpr float kFooterH = 44.f;
constexpr float kTile = 104.f;
constexpr float kGap = 14.f;
constexpr float kSectionH = 34.f; // a section's title above its first row

bool isPicture(const std::filesystem::path& p) {
    std::string ext = p.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return std::tolower(c); });
    return (ext == ".png" || ext == ".jpg" || ext == ".jpeg") && p.stem() != "preview";
}

// icons/*.png first, then each pack folder's, by name.
std::vector<std::filesystem::path> listPictures(const std::string& dir) {
    namespace fs = std::filesystem;
    std::vector<fs::path> loose, packs, out;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(dir, ec)) {
        if (e.is_directory(ec)) packs.push_back(e.path());
        else if (isPicture(e.path())) loose.push_back(e.path());
    }
    std::sort(loose.begin(), loose.end());
    std::sort(packs.begin(), packs.end());
    out = loose;
    for (const auto& pack : packs) {
        std::vector<fs::path> files;
        for (const auto& e : fs::directory_iterator(pack, ec))
            if (!e.is_directory(ec) && isPicture(e.path())) files.push_back(e.path());
        std::sort(files.begin(), files.end());
        out.insert(out.end(), files.begin(), files.end());
    }
    return out;
}
} // namespace

IconPickerScreen::IconPickerScreen() {
    setTag("icon_picker");
    setFrameworkTouchEnabled(false);
    setVisible(false);
    setFocusable(true);
    setLiquidGlassEnabled(false);
    setBlurEnabled(false);
    setRect({0.f, 0.f, m_canvasW, m_canvasH});
}

void IconPickerScreen::setCanvasSize(float width, float height) {
    m_canvasW = width > 1.f ? width : 1280.f;
    m_canvasH = height > 1.f ? height : 720.f;
    setRect({0.f, 0.f, m_canvasW, m_canvasH});
}

void IconPickerScreen::show(std::string title, const std::string& iconsDir, const std::string& current) {
    open(std::move(title), current, [iconsDir]() {
        std::vector<Entry> out;
        for (const auto& path : listPictures(iconsDir)) {
            switchu::icons::DecodedAdaptiveIcon icon;
            if (!switchu::icons::decodeMaybeAdaptiveIcon(path.string(), icon, 96)) continue;
            Entry e;
            e.path = path.string();
            const std::string pack = path.parent_path().filename().string();
            e.label = (pack == "icons" ? std::string() : pack + " \xC2\xB7 ") + path.stem().string();
            e.w = icon.w;
            e.h = icon.h;
            e.adaptive = icon.adaptive;
            e.rgba = std::move(icon.rgba);
            out.push_back(std::move(e));
        }
        return out;
    });
}

void IconPickerScreen::showChoices(std::string title, std::vector<Choice> choices,
                                   const std::string& currentKey) {
    open(std::move(title), currentKey, [choices = std::move(choices)]() {
        std::vector<Entry> out;
        for (const auto& c : choices) {
            Entry e;
            e.path = c.path;
            e.label = c.label;
            e.key = c.key;
            e.section = c.section;
            switchu::icons::DecodedAdaptiveIcon icon;
            if (!c.path.empty() && switchu::icons::decodeMaybeAdaptiveIcon(c.path, icon, 96)) {
                e.w = icon.w;
                e.h = icon.h;
                e.adaptive = icon.adaptive;
                e.rgba = std::move(icon.rgba);
            }
            out.push_back(std::move(e));
        }
        return out;
    });
}

void IconPickerScreen::open(std::string title, std::string current,
                            std::function<std::vector<Entry>()> list) {
    if (isOpen()) return;
    m_active = true;
    m_animatingOut = false;
    m_title = std::move(title);
    m_current = std::move(current);
    m_sel = 0;
    m_scroll = 0.f;
    m_followSel = true;
    m_touchSeen = m_dragging = false;
    // Listed again each time (packs and their manifests change); a listing
    // still running from the last open is finished and dropped first.
    if (m_job.valid()) m_job.get();
    m_loaded = false;
    if (!m_entries.empty() && m_gpu) m_gpu->waitIdle(); // reopened mid fade: last frame drew them
    m_entries.clear();
    m_job = std::async(std::launch::async, std::move(list));
    m_alpha.setImmediate(0.f);
    m_alpha.set(1.f, 0.22f, nxui::Easing::outCubic);
    setVisible(true);

    clearActions();
    addDirectionAction(nxui::FocusDirection::LEFT, [this]() { select(m_sel - 1); });
    addDirectionAction(nxui::FocusDirection::RIGHT, [this]() { select(m_sel + 1); });
    addDirectionAction(nxui::FocusDirection::UP, [this]() { moveVertical(-1); });
    addDirectionAction(nxui::FocusDirection::DOWN, [this]() { moveVertical(+1); });
    addAction(static_cast<uint64_t>(nxui::Button::A), [this]() { pick(); });
    addAction(static_cast<uint64_t>(nxui::Button::B), [this]() { hide(); });
}

void IconPickerScreen::hide() {
    if (!m_active || m_animatingOut) return;
    m_animatingOut = true;
    if (m_closeSfxCb) m_closeSfxCb();
    m_alpha.set(0.f, 0.18f, nxui::Easing::outCubic);
    clearActions();
}

void IconPickerScreen::select(int index) {
    if (!isOpen() || m_entries.empty()) return;
    index = std::clamp(index, 0, static_cast<int>(m_entries.size()) - 1);
    m_followSel = true;
    if (index == m_sel) return;
    m_sel = index;
    if (m_navSfxCb) m_navSfxCb();
}

void IconPickerScreen::pick() {
    if (!isOpen() || m_sel < 0 || m_sel >= static_cast<int>(m_entries.size())) return;
    const std::string picked = value(m_entries[(size_t)m_sel]);
    hide();
    if (m_pickedCb) m_pickedCb(picked);
}

nxui::Rect IconPickerScreen::panelRect() const {
    const float w = std::min(kPanelW, m_canvasW - 40.f);
    const float slide = (1.f - m_alpha.value()) * 24.f;
    return {(m_canvasW - w) * 0.5f, kTop + slide, w, m_canvasH - kTop - kBottomPad};
}

nxui::Rect IconPickerScreen::gridRect() const {
    const nxui::Rect p = panelRect();
    const float w = columns() * (kTile + kGap) - kGap;
    return {p.x + (p.width - w) * 0.5f, p.y + kHeaderH, w, p.height - kHeaderH - kFooterH};
}

float IconPickerScreen::maxScroll() const {
    if (m_entries.empty()) return 0.f;
    const float bottom = cell(static_cast<int>(m_entries.size()) - 1).y + kTile;
    return std::max(0.f, bottom - gridRect().height);
}

IconPickerScreen::Cell IconPickerScreen::cell(int index) const {
    const int cols = columns();
    Cell c{-1, cols, -(kTile + kGap), false};
    for (int i = 0; i <= index && i < static_cast<int>(m_entries.size()); ++i) {
        const std::string& s = m_entries[(size_t)i].section;
        const bool newSection = i == 0 || s != m_entries[(size_t)i - 1].section;
        if (newSection || c.col + 1 >= cols) {
            ++c.row;
            c.col = 0;
            c.y += kTile + kGap + (newSection && !s.empty() ? kSectionH : 0.f);
            c.sectionRow = newSection && !s.empty();
        } else {
            ++c.col;
        }
    }
    return c;
}

// Up / down: the tile in the row above or below nearest the same column.
void IconPickerScreen::moveVertical(int dir) {
    if (m_entries.empty()) return;
    const Cell from = cell(m_sel);
    int best = -1;
    for (int i = 0; i < static_cast<int>(m_entries.size()); ++i) {
        const Cell c = cell(i);
        if (c.row != from.row + dir) continue;
        if (best < 0 || std::abs(c.col - from.col) < std::abs(cell(best).col - from.col)) best = i;
    }
    if (best >= 0) select(best);
}

int IconPickerScreen::columns() const {
    const float inner = std::min(kPanelW, m_canvasW - 40.f) - 48.f;
    return std::max(1, static_cast<int>((inner + kGap) / (kTile + kGap)));
}

nxui::Rect IconPickerScreen::tileRect(int index) const {
    const nxui::Rect g = gridRect();
    const Cell c = cell(index);
    return {g.x + c.col * (kTile + kGap), g.y + c.y - m_scroll, kTile, kTile};
}

// A tap chooses the picture under it, a drag scrolls, a tap outside closes.
void IconPickerScreen::handleTouch(nxui::Input& input) {
    if (!isOpen()) return;
    if (input.touchDown()) {
        m_touchSeen = true;
        m_dragging = false;
        m_dragFrom = m_scroll;
    }
    if (!m_touchSeen) return; // the touch that opened it (the menu's item)
    const float dx = input.touchDeltaX(), dy = input.touchDeltaY();
    if (input.isTouching() && !m_dragging && std::abs(dy) > 14.f && std::abs(dy) > std::abs(dx))
        m_dragging = true;
    if (input.isTouching() && m_dragging) {
        m_followSel = false;
        m_scroll = std::clamp(m_dragFrom - dy, 0.f, maxScroll());
    }
    if (!input.touchUp()) return;
    m_touchSeen = false;
    if (m_dragging || dx * dx + dy * dy > 400.f) {
        m_dragging = false;
        return;
    }
    const float x = input.touchX(), y = input.touchY();
    if (!panelRect().contains(x, y)) {
        hide();
        return;
    }
    if (!gridRect().contains(x, y)) return;
    for (int i = 0; i < static_cast<int>(m_entries.size()); ++i)
        if (tileRect(i).contains(x, y)) {
            m_sel = i;
            pick();
            return;
        }
}

void IconPickerScreen::update(float dt) {
    if (!isActive()) return;
    m_alpha.update(dt);
    using namespace std::chrono_literals;
    if (m_job.valid() && m_job.wait_for(0s) == std::future_status::ready) {
        m_entries = m_job.get();
        m_loaded = true;
        for (int i = 0; i < static_cast<int>(m_entries.size()); ++i)
            if (value(m_entries[(size_t)i]) == m_current) m_sel = i;
    }
    int budget = 6; // uploads a frame
    for (auto& e : m_entries) {
        if (budget == 0 || !m_gpu || !m_ren) break;
        if (e.rgba.empty()) continue;
        e.tex = std::make_unique<nxui::Texture>();
        e.tex->loadFromPixels(*m_gpu, *m_ren, e.rgba.data(), e.w, e.h);
        e.rgba = {};
        --budget;
    }
    // Keep the selected row in view (not while the finger scrolls).
    // Not while the list is still being read: there is nothing to follow.
    if (m_followSel && m_sel >= 0 && m_sel < static_cast<int>(m_entries.size())) {
        const nxui::Rect g = gridRect();
        const Cell sel = cell(m_sel);
        float rowY = sel.y;
        // The first row of a section brings its title into view too.
        for (int i = m_sel; i >= 0 && cell(i).row == sel.row; --i)
            if (i == 0 || m_entries[(size_t)i].section != m_entries[(size_t)i - 1].section) {
                if (!m_entries[(size_t)i].section.empty()) rowY -= kSectionH;
                break;
            }
        if (rowY < m_scroll) m_scroll = rowY;
        if (sel.y + kTile > m_scroll + g.height) m_scroll = sel.y + kTile - g.height;
    }
    m_scroll = std::clamp(m_scroll, 0.f, maxScroll());
    if (m_animatingOut && m_alpha.value() <= 0.01f) {
        m_active = false;
        m_animatingOut = false;
        setVisible(false);
        if (m_closedCb) m_closedCb();
    }
}

void IconPickerScreen::render(nxui::Renderer& ren) {
    if (!isActive() || !m_theme || !m_font) return;
    auto& i18n = nxui::I18n::instance();
    nxui::Font* small = m_smallFont ? m_smallFont : m_font;
    const float a = m_alpha.value();
    const nxui::Color text = m_theme->textPrimary.withAlpha(a);
    const nxui::Color muted = m_theme->textSecondary.withAlpha(a);

    ren.drawRect({0.f, 0.f, m_canvasW, m_canvasH}, nxui::Color(0.f, 0.f, 0.f, 0.5f * a));
    const nxui::Rect p = panelRect();
    ren.drawRoundedRect(p, m_theme->panelBase.withAlpha(0.98f * a), 28.f);
    ren.drawRoundedRectOutline(p, m_theme->panelBorder.withAlpha(a), 28.f, 1.5f);
    ren.drawText(m_title, {p.x + 32.f, p.y + 22.f}, m_font, text, 1.05f);

    const nxui::Rect g = gridRect();
    if (m_entries.empty()) {
        const std::string msg = m_loaded ? i18n.tr("sidebar.no_pictures", "No pictures in the icons folder.")
                                         : i18n.tr("profile.reading", "Reading...");
        ren.drawText(msg, {g.x + 8.f, g.y + 16.f}, small, muted);
        return;
    }
    ren.pushClipRect(g);
    for (int i = 0; i < static_cast<int>(m_entries.size()); ++i) {
        const nxui::Rect t = tileRect(i);
        const Entry& e = m_entries[(size_t)i];
        if (!e.section.empty() && (i == 0 || e.section != m_entries[(size_t)i - 1].section)
            && t.y - kSectionH < g.bottom() && t.y > g.y - kTile) {
            ren.drawText(e.section, {g.x + 4.f, t.y - kSectionH + 4.f}, small, muted, 0.95f);
            ren.drawLine({g.x, t.y - 8.f}, {g.right(), t.y - 8.f},
                         m_theme->textSecondary.withAlpha(0.18f * a), 1.f);
        }
        if (t.bottom() < g.y || t.y > g.bottom()) continue;
        const bool sel = i == m_sel;
        ren.drawRoundedRect(t, m_theme->textPrimary.withAlpha((sel ? 0.10f : 0.05f) * a), 18.f);
        if (e.key.empty() && e.path == m_current)
            ren.drawRoundedRectOutline(t, m_theme->textSecondary.withAlpha(0.6f * a), 18.f, 1.5f);
        if (e.tex && e.tex->valid()) {
            const float side = kTile - 28.f;
            const float s = side / static_cast<float>(std::max(e.tex->width(), e.tex->height()));
            const float w = e.tex->width() * s, h = e.tex->height() * s;
            ren.drawTexture(e.tex.get(), {t.x + (kTile - w) * 0.5f, t.y + (kTile - h) * 0.5f, w, h},
                            e.adaptive ? text : nxui::Color(1.f, 1.f, 1.f, a));
        } else if (m_loaded && e.rgba.empty()) { // a choice with no picture yet
            const nxui::Vec2 sz = small->measure("+");
            ren.drawText("+", {t.x + (kTile - sz.x * 1.6f) * 0.5f, t.y + (kTile - sz.y * 1.6f) * 0.5f},
                         small, muted, 1.6f);
        }
        if (sel) ren.drawRoundedRectOutline(t, m_theme->cursorNormal.withAlpha(0.95f * a), 18.f, 3.f);
    }
    ren.popClipRect();
    if (m_sel >= 0 && m_sel < static_cast<int>(m_entries.size()))
        ren.drawText(m_entries[(size_t)m_sel].label, {p.x + 32.f, p.bottom() - kFooterH + 6.f}, small, muted);
}
