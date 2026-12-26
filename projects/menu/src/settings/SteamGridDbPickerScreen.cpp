#include "SteamGridDbPickerScreen.hpp"
#include "ShellRows.hpp"

#include "ArtworkPages.hpp"
#include "SettingItemWidgets.hpp"
#include "core/CoverColor.hpp"
#include "core/DebugLog.hpp"
#include "themeshop/ThemeHttp.hpp"

#include <nxui/core/I18n.hpp>
#include <nxui/core/ImageDecode.hpp>
#include <nxui/core/Renderer.hpp>
#include <nxui/third_party/stb/stb_image.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

namespace {
using Kind = SteamGridDbManager::ArtworkKind;
constexpr Kind kKinds[] = {Kind::GridSquare, Kind::Poster, Kind::GridWide, Kind::Hero, Kind::Logo, Kind::Icon};
constexpr float kGap = 14.f, kGameRow = 72.f;
constexpr float kText = 0.88f; // of the small font (18 px)
constexpr float kSlow = 8.f;   // seconds: from then on it says that it can be left

int indexOf(Kind kind) {
    return static_cast<int>(std::find(std::begin(kKinds), std::end(kKinds), kind) - std::begin(kKinds)) % 6;
}

// The tile of HOME that shows that kind.
RowShape shapeOf(Kind kind) {
    return kind == Kind::Poster ? RowShape::Tall
        : kind == Kind::GridWide || kind == Kind::Hero || kind == Kind::Logo ? RowShape::Wide : RowShape::Square;
}

nxui::Rect fitIn(const nxui::Rect& area, float aspect) {
    const float w = std::min(area.width, area.height * aspect);
    return {area.x + (area.width - w) * 0.5f, area.y + (area.height - w / aspect) * 0.5f, w, w / aspect};
}

// The part of a picture that fills `area` without stretching it.
nxui::Rect filling(const nxui::Texture& picture, const nxui::Rect& area) {
    const float w = static_cast<float>(picture.width()), h = static_cast<float>(picture.height());
    const float k = std::min(w / area.width, h / area.height);
    return {(w - area.width * k) * 0.5f, (h - area.height * k) * 0.5f, area.width * k, area.height * k};
}

void drawChevron(nxui::Renderer& ren, const nxui::Vec2& c, float dir, const nxui::Color& color) {
    ren.drawLine({c.x - 3.f * dir, c.y - 6.f}, {c.x + 3.f * dir, c.y}, color, 2.5f);
    ren.drawLine({c.x + 3.f * dir, c.y}, {c.x - 3.f * dir, c.y + 6.f}, color, 2.5f);
}

std::vector<std::string> wrapLines(nxui::Font* font, const std::string& text,
                                   float maxWidth, float scale) {
    std::vector<std::string> lines;
    if (!font || text.empty() || maxWidth <= 1.f) {
        if (!text.empty()) lines.push_back(text);
        return lines;
    }

    std::string word;
    std::string line;
    auto flushWord = [&]() {
        if (word.empty()) return;
        const std::string candidate = line.empty() ? word : (line + " " + word);
        if (font->measure(candidate).x * scale <= maxWidth || line.empty()) {
            line = candidate;
        } else {
            lines.push_back(line);
            line = word;
        }
        word.clear();
    };

    for (char ch : text) {
        if (ch == '\n') {
            flushWord();
            lines.push_back(line);
            line.clear();
            continue;
        }
        if (ch == ' ' || ch == '\t') {
            flushWord();
            continue;
        }
        word.push_back(ch);
    }
    flushWord();
    if (!line.empty() || lines.empty())
        lines.push_back(line);
    return lines;
}

} // namespace

SteamGridDbPickerScreen::SteamGridDbPickerScreen(nxui::GpuDevice& gpu,
                                                 nxui::Renderer& renderer,
                                                 nxui::ThreadPool& threadPool)
    : m_gpu(gpu), m_renderer(renderer), m_threadPool(threadPool) {
    setRect({0.f, 0.f, m_canvasW, m_canvasH});
    setVisible(false);
    setFocusable(true);
    setFrameworkTouchEnabled(false);

    const auto on = [this](nxui::Button button, std::function<void()> action) {
        addAction(static_cast<std::uint64_t>(button), std::move(action));
    };
    const auto move = [this, &on](nxui::Button pad, nxui::Button stick, int dx, int dy) {
        on(pad, [this, dx, dy]() { moveSelection(dx, dy); });
        on(stick, [this, dx, dy]() { moveSelection(dx, dy); });
    };
    move(nxui::Button::DLeft, nxui::Button::LStickL, -1, 0);
    move(nxui::Button::DRight, nxui::Button::LStickR, 1, 0);
    move(nxui::Button::DUp, nxui::Button::LStickU, 0, -1);
    move(nxui::Button::DDown, nxui::Button::LStickD, 0, 1);
    on(nxui::Button::A, [this]() { activateSelection(); });
    on(nxui::Button::B, [this]() { goBack(); });
    on(nxui::Button::X, [this]() { if (m_searchCb) m_searchCb(); });
    on(nxui::Button::Y, [this]() { remove(); });
    on(nxui::Button::L, [this]() { stepKind(-1); });
    on(nxui::Button::R, [this]() { stepKind(+1); });
    on(nxui::Button::ZL, [this]() { stepShell(-1); });
    on(nxui::Button::ZR, [this]() { stepShell(+1); });
}

void SteamGridDbPickerScreen::setCanvasSize(float width, float height) {
    m_canvasW = width > 1.f ? width : 1280.f;
    m_canvasH = height > 1.f ? height : 720.f;
    setRect({0.f, 0.f, m_canvasW, m_canvasH});
    m_hits.clear();
}

// ── What it shows ──

void SteamGridDbPickerScreen::open(std::uint64_t titleId, const std::string& title, const std::string& query,
                                   Kind kind, Look look) {
    m_result = {};
    m_result.titleId = titleId;
    m_result.title = title;
    m_result.kind = kind;
    m_searchQuery = query;
    m_look = std::move(look);
    m_shell = m_look.shell;
    m_gameMatches.clear();
    artChanged();
    m_changed = false;
    m_active = true;
    setVisible(true);
    load(0.f);
}

// The images of the kind and the style on show, from the first one.
void SteamGridDbPickerScreen::load(float after) {
    dropSlots();
    m_result.candidates.clear();
    m_result.page = m_result.total = 0;
    m_selected = 0;
    m_note.clear();
    stopAsking();
    m_loading = true;
    m_loadingSince = m_time;
    m_loadingMore = m_askedMore = m_aheadFailed = m_pickingGame = false;
    const auto choices = shellChoices();
    if (std::find(choices.begin(), choices.end(), m_shell) == choices.end()) m_shell = RowShape::Square;
    m_askIn = after;
}

void SteamGridDbPickerScreen::loadMore() {
    if (m_loading || m_loadingMore || !hasMore()) return;
    m_loadingMore = true;
    m_note.clear();
    if (std::exchange(m_askedMore, true)) return;
    ask(m_result.page + 1);
}

// The next images, listed before the player gets to them.
void SteamGridDbPickerScreen::askAhead() {
    if (m_askedMore || m_aheadFailed || !hasMore()
        || (m_selected / perPage() + 2) * perPage() <= imageCount()) return;
    m_askedMore = true;
    ask(m_result.page + 1);
}

void SteamGridDbPickerScreen::ask(int page) {
    stopAsking();
    m_job = std::make_shared<SteamGridDbManager::BrowseJob>();
    if (m_browseCb) m_browseCb({m_result.kind, m_result.gameId, m_result.gameName, m_result.style, page, m_job});
}

// Requests go one at a time: one nobody waits for would hold the next.
void SteamGridDbPickerScreen::stopAsking() {
    if (m_job) m_job->cancelled.store(true);
    m_job.reset();
}

void SteamGridDbPickerScreen::setResult(BrowseResult result) {
    if (result.kind != m_result.kind || result.style != m_result.style) return;
    if (result.page > 0) {
        if (!m_askedMore || result.gameId != m_result.gameId || result.page != m_result.page + 1) return;
        m_askedMore = false;
        const bool wanted = std::exchange(m_loadingMore, false);
        m_aheadFailed = !result.success;
        if (!result.success) {
            if (wanted) m_note = result.error;
            return;
        }
        const int first = imageCount();
        m_result.page = result.page;
        m_result.candidates.insert(m_result.candidates.end(), result.candidates.begin(), result.candidates.end());
        if (wanted && first < imageCount()) select(first);
        return;
    }
    if (!m_loading) return; // back to the list of games meanwhile
    if (m_result.gameId != 0 && result.gameId != m_result.gameId) return; // or in another one
    m_loading = false;
    if (!result.gameMatches.empty()) m_gameMatches = std::move(result.gameMatches);
    if (!result.success) {
        m_note = result.error.empty() ? nxui::I18n::instance().tr("settings.steamgriddb.search_failed",
            "Search failed. If HTTPS keeps failing, check the console clock in Settings > System.") : result.error;
        return;
    }
    result.titleId = m_result.titleId;
    result.title = m_result.title;
    result.query = m_searchQuery;
    m_result = std::move(result);
    m_pickingGame = m_result.gameId == 0;
}

void SteamGridDbPickerScreen::artChanged(std::optional<RowShape> shell) {
    for (std::size_t i = 0; i < m_chosen.size(); ++i)
        m_chosen[i] = SteamGridDbManager::chosenId(m_result.titleId, kKinds[i]);
    if (shell) m_look.shell = *shell;
    m_note.clear();
    m_changed = true;
}

void SteamGridDbPickerScreen::hide() {
    if (!m_active) return;
    m_active = m_loading = m_loadingMore = m_askedMore = m_pickingGame = m_inStyles = false;
    m_askIn = -1.f;
    m_gameMatches.clear();
    m_searchQuery.clear();
    m_result.candidates.clear();
    m_look = {};
    m_hits.clear();
    stopAsking();
    dropSlots();
    setVisible(false);
    if (m_closedCb) m_closedCb();
}

void SteamGridDbPickerScreen::wait() {
    stopAsking();
    dropSlots();
    if (m_fetch.valid()) m_fetch.wait();
}

bool SteamGridDbPickerScreen::hasMore() const {
    return m_result.gameId != 0 && (m_result.page + 1) * SteamGridDbManager::kPageOfImages < m_result.total;
}

SteamGridDbPickerScreen::Cells SteamGridDbPickerScreen::cells() const {
    const bool tall = portrait();
    switch (m_result.kind) {
    case Kind::Poster:   return {tall ? 4 : 5, 2, 2.f / 3.f};
    case Kind::GridWide: return {tall ? 2 : 3, 3, 460.f / 215.f};
    case Kind::Hero:     return {2, tall ? 4 : 3, 1920.f / 620.f};
    case Kind::Logo:     return {tall ? 2 : 3, 3, 2.f};
    default:             return {4, tall ? 3 : 2, 1.f};
    }
}

SteamGridDbPickerScreen::Frame SteamGridDbPickerScreen::frame() const {
    if (portrait())
        return {{16.f, 28.f, 688.f, 1224.f}, {44.f, 126.f, 632.f, 34.f}, {44.f, 176.f, 632.f, 384.f},
                {44.f, 578.f, 632.f, 32.f}, {44.f, 626.f, 632.f, 548.f}, {44.f, 1196.f, 632.f, 34.f}};
    return {{36.f, 28.f, 1208.f, 664.f}, {396.f, 58.f, 820.f, 34.f}, {64.f, 124.f, 380.f, 500.f},
            {472.f, 124.f, 744.f, 32.f}, {472.f, 172.f, 744.f, 452.f}, {64.f, 641.f, 1152.f, 34.f}};
}

int SteamGridDbPickerScreen::visibleGames() const {
    const Frame f = frame();
    return static_cast<int>((f.foot.y - f.preview.y - 8.f) / kGameRow);
}

// None, and the shells that take this kind of image.
std::vector<RowShape> SteamGridDbPickerScreen::shellChoices() const {
    std::vector<RowShape> choices{RowShape::Square};
    if (m_look.shells && m_result.kind != Kind::Logo && m_result.kind != Kind::Hero)
        for (int i = kFirstShell; i < kRowShapes; ++i)
            if (artShapeOf(kRowShapeOrder[i]) == shapeOf(m_result.kind)) choices.push_back(kRowShapeOrder[i]);
    return choices;
}

std::optional<RowShape> SteamGridDbPickerScreen::newShell() const {
    return isShell(m_shell) && m_shell != m_look.shell ? std::optional(m_shell) : std::nullopt;
}

std::string SteamGridDbPickerScreen::kindName(Kind kind) const {
    auto& i18n = nxui::I18n::instance();
    switch (kind) {
    case Kind::Poster:   return i18n.tr("game.tile_tall", "Tall");
    case Kind::GridWide: return i18n.tr("game.tile_wide", "Wide");
    case Kind::Hero:     return i18n.tr("artwork.background", "Background");
    case Kind::Logo:     return i18n.tr("game.steamgriddb.logo", "Logo");
    case Kind::Icon:     return i18n.tr("artwork.icon", "Icon");
    default:             return i18n.tr("game.tile_square", "Square");
    }
}

std::string SteamGridDbPickerScreen::styleName(const std::string& style) const {
    auto& i18n = nxui::I18n::instance();
    if (style == "alternate") return i18n.tr("artwork.style_alternate", "Alternate");
    if (style == "no_logo") return i18n.tr("artwork.style_no_logo", "No logo");
    if (style == "white_logo") return i18n.tr("artwork.style_white_logo", "White logo");
    if (style == "blurred") return i18n.tr("artwork.style_blurred", "Blurred");
    if (style == "material") return i18n.tr("artwork.style_material", "Material");
    if (style == "official") return i18n.tr("artwork.style_official", "Official");
    if (style == "white") return i18n.tr("artwork.style_white", "White");
    if (style == "black") return i18n.tr("artwork.style_black", "Black");
    if (style == "custom") return i18n.tr("artwork.style_custom", "Custom");
    return i18n.tr("artwork.style_all", "All");
}

std::vector<std::string> SteamGridDbPickerScreen::styles() const {
    auto all = SteamGridDbManager::stylesOf(m_result.kind);
    all.insert(all.begin(), std::string());
    return all;
}

// ── The pictures of the page ──

void SteamGridDbPickerScreen::dropSlots() {
    for (auto& slot : m_slots) {
        if (slot.state) slot.state->cancelled.store(true);
        slot = {};
    }
}

// The ones still on their way that are not in [from, to).
void SteamGridDbPickerScreen::dropUnfinished(int from, int to) {
    for (auto& slot : m_slots) {
        if (!slot.state || slot.state->done.load() || (slot.index >= from && slot.index < to)) continue;
        slot.state->cancelled.store(true);
        slot = {};
    }
}

void SteamGridDbPickerScreen::fetchPictures() {
    const int per = perPage(), start = m_selected / per * per, end = std::min(imageCount(), start + 2 * per);
    dropUnfinished(start, end);
    if (m_fetch.valid() && m_fetch.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    std::vector<std::string> urls;
    std::vector<std::shared_ptr<DecodeState>> states;
    for (int i = start; i < end; ++i) {
        if (i == start + per && !urls.empty()) break; // the next page, once this one is here
        Slot& slot = m_slots[static_cast<std::size_t>(i % kSlots)];
        if (slot.index == i) continue;
        slot = {};
        slot.index = i;
        slot.state = std::make_shared<DecodeState>();
        states.push_back(slot.state);
        // The small one SteamGridDB makes; the whole one, only once chosen.
        urls.push_back(m_result.candidates[static_cast<std::size_t>(i)].thumbnailUrl);
    }
    if (urls.empty()) { // all here: then the list goes on
        askAhead();
        return;
    }
    // Enough for the preview too, on a TV.
    const auto [w, h] = m_result.kind == Kind::Poster ? std::pair(260, 390)
        : m_result.kind == Kind::Hero ? std::pair(520, 200)
        : shapeOf(m_result.kind) == RowShape::Wide ? std::pair(400, 200) : std::pair(300, 300);
    // One worker for all of them: more saturated the shared ones and the music
    // cut out.
    m_fetch = m_threadPool.submit([urls = std::move(urls), states = std::move(states), w = w, h = h]() {
        const auto began = std::chrono::steady_clock::now();
        std::size_t arrived = 0;
        try {
            themeshop::http::getMany(urls, [&](std::size_t i, std::vector<std::uint8_t> bytes) {
                if (!bytes.empty()) {
                    states[i]->image = decode(bytes, w, h);
                    ++arrived;
                }
                states[i]->done.store(true);
            }, [&states](std::size_t i) { return states[i]->cancelled.load(); });
        } catch (...) { // no pictures
        }
        for (const auto& state : states) state->done.store(true);
        DebugLog::log("[steamgriddb] %zu of %zu pictures in %ldms", arrived, urls.size(),
                      static_cast<long>(std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::steady_clock::now() - began).count()));
    });
}

SteamGridDbPickerScreen::DecodedImage SteamGridDbPickerScreen::decode(const std::vector<std::uint8_t>& bytes,
                                                                      int maxW, int maxH) {
    DecodedImage out;
    int width = 0, height = 0, channels = 0;
    if (!nxui::image::checkSize(bytes.data(), bytes.size(), width, height)) return out;
    nxui::image::BigDecode one(width, height);
    stbi_uc* raw = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &width, &height, &channels, 4);
    if (!raw) return out;
    const float scale = std::min({1.f, static_cast<float>(maxW) / width, static_cast<float>(maxH) / height});
    out.width = std::max(1, static_cast<int>(width * scale));
    out.height = std::max(1, static_cast<int>(height * scale));
    out.rgba.resize(static_cast<std::size_t>(out.width) * out.height * 4);
    // Each point, the mean of the ones it stands for (by their alpha: a logo's
    // clear ones have no colour).
    std::uint8_t* to = out.rgba.data();
    for (int y = 0; y < out.height; ++y) {
        const int y0 = y * height / out.height, y1 = std::max(y0 + 1, (y + 1) * height / out.height);
        for (int x = 0; x < out.width; ++x, to += 4) {
            const int x0 = x * width / out.width, x1 = std::max(x0 + 1, (x + 1) * width / out.width);
            std::uint32_t sum[3] = {}, alpha = 0;
            for (int sy = y0; sy < y1; ++sy) {
                const stbi_uc* from = raw + (static_cast<std::size_t>(sy) * width + x0) * 4;
                for (int sx = x0; sx < x1; ++sx, from += 4) {
                    for (int c = 0; c < 3; ++c) sum[c] += from[c] * from[3];
                    alpha += from[3];
                }
            }
            for (int c = 0; c < 3; ++c) to[c] = static_cast<std::uint8_t>(alpha ? sum[c] / alpha : 0);
            to[3] = static_cast<std::uint8_t>(alpha / static_cast<std::uint32_t>((y1 - y0) * (x1 - x0)));
        }
    }
    stbi_image_free(raw);
    out.color = switchu::coverColor(out.rgba.data(), out.width, out.height);
    return out;
}

void SteamGridDbPickerScreen::onUpdate(float dt) {
    if (!m_active) return;
    m_time += dt;
    if (m_askIn >= 0.f && (m_askIn -= dt) < 0.f) ask(0);

    if (!showsImages()) return;

    // One picture uploaded a frame.
    for (auto& slot : m_slots) {
        if (!slot.state || !slot.state->done.load()) continue;
        auto& image = slot.state->image;
        slot.ready = !image.rgba.empty()
            && slot.texture.loadFromPixels(m_gpu, m_renderer, image.rgba.data(), image.width, image.height);
        slot.failed = !slot.ready;
        slot.color = image.color;
        slot.state.reset();
        break;
    }
    fetchPictures();
}

// ── What the player does ──

void SteamGridDbPickerScreen::setKind(int index) {
    if (kKinds[index] == m_result.kind) return;
    m_result.kind = kKinds[index];
    m_result.style.clear();
    m_styleHover = 0;
    m_inStyles = false;
    m_shell = m_look.shell;
    if (m_result.gameId == 0) m_gameMatches.clear(); // the ones with the other kind
    load(0.3f);
}

void SteamGridDbPickerScreen::stepKind(int delta) {
    const int to = indexOf(m_result.kind) + delta;
    if (to >= 0 && to < 6) setKind(to);
}

void SteamGridDbPickerScreen::setStyle(const std::string& style) {
    if (m_result.gameId == 0 || style == m_result.style) return;
    m_result.style = style;
    load(0.f);
}

void SteamGridDbPickerScreen::stepShell(int delta) {
    if (!showsImages()) return;
    const auto choices = shellChoices();
    const int count = static_cast<int>(choices.size());
    const int at = static_cast<int>(std::find(choices.begin(), choices.end(), m_shell) - choices.begin());
    m_shell = choices[static_cast<std::size_t>((at + delta + count) % count)];
}

void SteamGridDbPickerScreen::select(int index) {
    m_selected = index;
    m_note.clear();
}

void SteamGridDbPickerScreen::turnPage(int delta) {
    if (!showsImages()) return;
    const int start = (m_selected / perPage() + delta) * perPage();
    if (start >= imageCount()) loadMore();
    else if (start >= 0) select(start);
}

void SteamGridDbPickerScreen::moveSelection(int dx, int dy) {
    if (m_pickingGame) {
        select(std::clamp(m_selected + dx + dy, 0, static_cast<int>(m_gameMatches.size()) - 1));
        return;
    }
    if (m_result.gameId == 0) return;
    if (m_inStyles) {
        m_styleHover = std::clamp(m_styleHover + dx, 0, static_cast<int>(styles().size()) - 1);
        if (dy > 0 && showsImages()) m_inStyles = false;
        return;
    }
    if (!showsImages()) {
        m_inStyles = dy < 0 || dx != 0; // nothing else to go to
        return;
    }
    const Cells c = cells();
    const ImageStep step = stepImage(m_selected, imageCount(), c.columns, c.rows, dx, dy);
    if (step.styles) {
        const auto all = styles();
        m_styleHover = static_cast<int>(std::find(all.begin(), all.end(), m_result.style) - all.begin());
        m_inStyles = true;
    } else if (step.more) {
        loadMore();
    } else if (step.index != m_selected) {
        select(step.index);
    }
}

void SteamGridDbPickerScreen::activateSelection() {
    if (m_pickingGame) {
        if (m_selected >= static_cast<int>(m_gameMatches.size())) return;
        const GameMatch& match = m_gameMatches[static_cast<std::size_t>(m_selected)];
        m_result.gameId = match.id;
        m_result.gameName = match.name;
        load(0.f);
    } else if (m_inStyles) {
        const std::string style = styles()[static_cast<std::size_t>(m_styleHover)];
        if (style == m_result.style && showsImages()) m_inStyles = false;
        else setStyle(style);
    } else if (canRetry()) {
        load(0.f);
    } else {
        use();
    }
}

void SteamGridDbPickerScreen::use() {
    if (!showsImages() || !m_applyCb) return;
    dropUnfinished(0, 0); // the chosen one goes first
    m_applyCb(m_result, m_result.candidates[static_cast<std::size_t>(m_selected)], newShell());
}

void SteamGridDbPickerScreen::remove() {
    if (m_pickingGame || !m_look.removable || m_chosen[static_cast<std::size_t>(indexOf(m_result.kind))] == 0) return;
    if (m_clearCb) m_clearCb(m_result.kind);
}

// From the images of a game to the list it was in, unless one was chosen.
void SteamGridDbPickerScreen::goBack() {
    if (m_changed || m_pickingGame || m_gameMatches.empty()) {
        hide();
        return;
    }
    const auto from = std::find_if(m_gameMatches.begin(), m_gameMatches.end(),
                                   [this](const GameMatch& match) { return match.id == m_result.gameId; });
    dropSlots();
    m_result.candidates.clear();
    m_result.gameId = 0;
    m_result.gameName.clear();
    m_result.style.clear();
    m_styleHover = 0;
    stopAsking();
    m_loading = m_loadingMore = m_askedMore = m_inStyles = false;
    m_askIn = -1.f;
    m_pickingGame = true;
    select(from == m_gameMatches.end() ? 0 : static_cast<int>(from - m_gameMatches.begin()));
}

void SteamGridDbPickerScreen::act(const Hit& hit) {
    switch (hit.act) {
    case Act::Image: // the second tap uses it
        m_inStyles = false;
        if (hit.value == m_selected) use();
        else select(hit.value);
        break;
    case Act::Game:
        if (hit.value == m_selected) activateSelection();
        else select(hit.value);
        break;
    case Act::Kind: hit.value < 0 ? stepKind(-1) : hit.value > 5 ? stepKind(+1) : setKind(hit.value); break;
    case Act::Style:
        m_styleHover = hit.value;
        setStyle(styles()[static_cast<std::size_t>(hit.value)]);
        break;
    case Act::Shell: stepShell(hit.value); break;
    case Act::Page: turnPage(hit.value); break;
    case Act::Use: activateSelection(); break;
    case Act::Retry: load(0.f); break;
    case Act::Remove: remove(); break;
    case Act::Search: if (m_searchCb) m_searchCb(); break;
    case Act::Back: goBack(); break;
    }
}

void SteamGridDbPickerScreen::handleTouch(nxui::Input& input) {
    if (!m_active || !input.touchUp()) return;
    const float dx = input.touchDeltaX(), dy = input.touchDeltaY();
    if (std::fabs(dx) > 60.f && std::fabs(dx) > std::fabs(dy) * 1.5f) { // the next page, or the last one
        const Frame f = frame();
        if (f.images.contains(input.touchStartX(), input.touchStartY())) turnPage(dx < 0.f ? 1 : -1);
        else if (f.preview.contains(input.touchStartX(), input.touchStartY())) stepShell(dx < 0.f ? 1 : -1);
        return;
    }
    if (m_pickingGame && std::fabs(dy) > 30.f) {
        select(std::clamp(m_selected - static_cast<int>(std::round(dy / kGameRow)), 0,
                          static_cast<int>(m_gameMatches.size()) - 1));
        return;
    }
    if (std::fabs(dx) > 20.f || std::fabs(dy) > 20.f) return;
    for (const Hit& hit : m_hits)
        if (hit.area.contains(input.touchX(), input.touchY())) {
            const Hit now = hit; // (it may empty the list)
            act(now);
            return;
        }
}

// ── How it looks ──

void SteamGridDbPickerScreen::drawPill(nxui::Renderer& ren, const nxui::Rect& pill, const std::string& text, bool on,
                                       bool focused, float scale) {
    ren.drawRoundedRect(pill, on ? m_theme->cursorNormal.withAlpha(0.92f) : m_theme->panelBorder.withAlpha(0.22f),
                        pill.height * 0.5f);
    if (focused)
        ren.drawRoundedRectOutline(pill.expanded(3.f), m_theme->cursorNormal, pill.height * 0.5f + 3.f, 2.5f);
    const auto size = m_smallFont->measure(text);
    ren.drawText(text, {pill.center().x - size.x * scale * 0.5f, pill.center().y - size.y * scale * 0.5f}, m_smallFont,
                 on ? nxui::Color::white() : m_theme->textPrimary, scale);
}

// A button and what it does, centred in its pill; how wide that is.
float SteamGridDbPickerScreen::glyphText(nxui::Renderer& ren, const nxui::Rect& pill, nxui::Button button,
                                         const std::string& text, const nxui::Color& color, float scale, bool draw) {
    const std::string glyph = m_glyph ? m_glyph(button) : std::string();
    const auto icon = m_buttonFont ? m_buttonFont->measure(glyph) : nxui::Vec2{};
    const auto size = m_smallFont->measure(text);
    const float gap = text.empty() || icon.x <= 0.f ? 0.f : 8.f;
    const float width = icon.x * scale + gap + size.x * scale;
    if (!draw) return width;
    float x = pill.center().x - width * 0.5f;
    if (m_buttonFont) ren.drawText(glyph, {x, pill.center().y - icon.y * scale * 0.5f}, m_buttonFont, color, scale);
    x += icon.x * scale + gap;
    ren.drawText(text, {x, pill.center().y - size.y * scale * 0.5f}, m_smallFont, color, scale);
    return width;
}

void SteamGridDbPickerScreen::drawKinds(nxui::Renderer& ren, const nxui::Rect& row) {
    constexpr float kSide = 40.f, kSpace = 8.f;
    const float width = (row.width - 2.f * kSide - 7.f * kSpace) / 6.f;
    float widest = 1.f; // one size of text for all
    for (const Kind kind : kKinds) widest = std::max(widest, m_smallFont->measure(kindName(kind)).x);
    const float scale = std::min(kText, (width - 30.f) / widest);
    const nxui::Rect left{row.x, row.y, kSide, row.height}, right{row.right() - kSide, row.y, kSide, row.height};
    const int at = indexOf(m_result.kind);
    glyphText(ren, left, nxui::Button::L, "", m_theme->textPrimary.withAlpha(at > 0 ? 1.f : 0.35f), 1.1f, true);
    glyphText(ren, right, nxui::Button::R, "", m_theme->textPrimary.withAlpha(at < 5 ? 1.f : 0.35f), 1.1f, true);
    m_hits.push_back({left, Act::Kind, -1});
    m_hits.push_back({right, Act::Kind, 6});
    for (int i = 0; i < 6; ++i) {
        const nxui::Rect pill{left.right() + kSpace + i * (width + kSpace), row.y, width, row.height};
        drawPill(ren, pill, kindName(kKinds[i]), i == at, false, scale);
        if (m_chosen[static_cast<std::size_t>(i)] != 0) // the title has one
            ren.drawCircle({pill.right() - 10.f, pill.y + 10.f}, 3.5f,
                           i == at ? nxui::Color::white() : m_theme->cursorNormal, 20);
        m_hits.push_back({pill, Act::Kind, i});
    }
}

void SteamGridDbPickerScreen::drawStyles(nxui::Renderer& ren, const nxui::Rect& row) {
    // The pages, at the right.
    const int per = perPage(), pages = std::max(1, (std::max(imageCount(), hasMore() ? m_result.total : 0) + per - 1) / per);
    const int page = m_selected / per;
    const nxui::Rect next{row.right() - 32.f, row.y, 32.f, row.height}, last{row.right() - 132.f, row.y, 32.f, row.height};
    if (showsImages() && pages > 1) {
        for (const bool forward : {false, true}) {
            const nxui::Rect& button = forward ? next : last;
            const bool can = forward ? page + 1 < pages : page > 0;
            ren.drawRoundedRect(button, m_theme->panelBorder.withAlpha(can ? 0.24f : 0.10f), row.height * 0.5f);
            drawChevron(ren, button.center(), forward ? 1.f : -1.f, m_theme->textPrimary.withAlpha(can ? 1.f : 0.35f));
            m_hits.push_back({button, Act::Page, forward ? 1 : -1});
        }
        const std::string text = m_loadingMore ? "..." : std::to_string(page + 1) + " / " + std::to_string(pages);
        const auto size = m_smallFont->measure(text);
        ren.drawText(text, {(last.right() + next.x - size.x * kText) * 0.5f, row.center().y - size.y * kText * 0.5f},
                     m_smallFont, m_theme->textSecondary, kText);
    }

    constexpr float kPad = 14.f, kSpace = 6.f;
    const auto all = styles();
    float words = 0.f;
    for (const auto& style : all) words += m_smallFont->measure(styleName(style)).x;
    const float count = static_cast<float>(all.size());
    const float scale = std::min(kText, (row.width - 146.f - count * kPad * 2.f - (count - 1.f) * kSpace) / words);
    float x = row.x;
    for (std::size_t i = 0; i < all.size(); ++i) {
        const std::string name = styleName(all[i]);
        const nxui::Rect pill{x, row.y, m_smallFont->measure(name).x * scale + kPad * 2.f, row.height};
        drawPill(ren, pill, name, all[i] == m_result.style, m_inStyles && static_cast<int>(i) == m_styleHover, scale);
        m_hits.push_back({pill, Act::Style, static_cast<int>(i)});
        x = pill.right() + kSpace;
    }
}

// The image on the tile, or in the box, it is for.
void SteamGridDbPickerScreen::drawPreview(nxui::Renderer& ren, const nxui::Rect& box) {
    auto& i18n = nxui::I18n::instance();
    ren.drawRoundedRect(box, m_theme->panelBorder.withAlpha(0.12f), 22.f);
    const auto line = [&](const std::string& text, float y, const nxui::Color& color, float scale) {
        const std::string shown = settings::widgets::fitTextToWidth(m_smallFont, text, scale, box.width - 32.f);
        ren.drawText(shown, {box.center().x - m_smallFont->measure(shown).x * scale * 0.5f, y}, m_smallFont, color, scale);
    };
    line(i18n.tr("artwork.preview", "How it will look"), box.y + 14.f, m_theme->textSecondary, kText);

    const auto choices = shellChoices();
    const bool shells = choices.size() > 1;
    const nxui::Rect area{box.x + 24.f, box.y + 48.f, box.width - 48.f, box.height - 48.f - (shells ? 100.f : 58.f)};
    const Slot* slot = showsImages() ? &m_slots[static_cast<std::size_t>(m_selected % kSlots)] : nullptr;
    const nxui::Texture* image = slot && slot->index == m_selected && slot->ready ? &slot->texture : nullptr;
    const auto empty = m_theme->panelBorder.withAlpha(0.20f);
    const auto white = nxui::Color::white();
    const Kind kind = m_result.kind;
    if (isShell(m_shell) && m_look.draw) {
        const nxui::Rect stand{area.x + 10.f, area.y + 6.f, area.width - 20.f, area.height - 16.f};
        const float half = std::min(stand.height, stand.width * folderShellAspect(m_shell)) * 0.5f;
        ren.drawRoundedRect({box.center().x - 130.f, stand.center().y + half + 2.f, 260.f, 8.f}, // the shelf
                            m_theme->panelBorder.withAlpha(0.45f), 4.f);
        m_look.draw(ren, stand, m_shell, image, image ? slot->color : -1, m_time);
    } else if (kind == Kind::Hero || kind == Kind::Logo) { // behind HOME's tiles, or over that
        const nxui::Rect screen = fitIn(area, 16.f / 9.f);
        ren.drawRoundedRect(screen, empty, 14.f);
        if (image && kind == Kind::Logo) {
            ren.drawTexture(image, fitIn(screen.shrunk(screen.height * 0.16f),
                                         static_cast<float>(image->width()) / static_cast<float>(image->height())), white);
        } else if (kind == Kind::Hero) {
            if (image) ren.drawTextureSubRounded(image, filling(*image, screen), screen, 14.f, white);
            const float cell = screen.width * 0.15f, gap = screen.width * 0.03f;
            for (int i = 0; i < 5; ++i)
                ren.drawRoundedRect({screen.center().x - cell * 2.5f - gap * 2.f + i * (cell + gap),
                                     screen.bottom() - cell - gap * 1.5f, cell, cell}, white.withAlpha(0.30f), cell * 0.16f);
        }
    } else {
        const nxui::Rect tile = fitIn(kind == Kind::Poster ? area : area.shrunk(20.f), cells().aspect);
        const float radius = std::min(tile.width, tile.height) * 0.10f;
        if (image) ren.drawTextureSubRounded(image, filling(*image, tile), tile, radius, white);
        else ren.drawRoundedRect(tile, empty, radius);
    }

    if (shells) {
        const nxui::Rect row{box.x + 16.f, box.bottom() - 86.f, box.width - 32.f, 34.f};
        const nxui::Rect left{row.x, row.y, 48.f, row.height}, right{row.right() - 48.f, row.y, 48.f, row.height};
        ren.drawRoundedRect(row, m_theme->panelBorder.withAlpha(0.20f), 17.f);
        glyphText(ren, left, nxui::Button::ZL, "", m_theme->textPrimary, 1.1f, true);
        glyphText(ren, right, nxui::Button::ZR, "", m_theme->textPrimary, 1.1f, true);
        m_hits.push_back({left, Act::Shell, -1});
        m_hits.push_back({right, Act::Shell, 1});
        line(isShell(m_shell) ? settings::shells::shapeName(m_shell) : i18n.tr("artwork.no_shell", "No case"),
             row.center().y - m_smallFont->measure("A").y * kText * 0.5f, m_theme->textPrimary, kText);
    }
    if (!slot) return;
    const auto& candidate = m_result.candidates[static_cast<std::size_t>(m_selected)];
    const bool used = candidate.id == m_chosen[static_cast<std::size_t>(indexOf(kind))];
    std::string text = std::to_string(candidate.width) + "x" + std::to_string(candidate.height);
    if (used) text = i18n.tr("artwork.in_use", "In use") + "  ·  " + text;
    line(m_note.empty() ? text : m_note, box.bottom() - 38.f,
         used || !m_note.empty() ? m_theme->cursorNormal : m_theme->textSecondary, kText);
}

// What it is waiting for, and for how long.
void SteamGridDbPickerScreen::drawLoading(nxui::Renderer& ren, const nxui::Rect& area) {
    auto& i18n = nxui::I18n::instance();
    const bool search = m_result.gameId == 0, found = !search || (m_job && m_job->gameFound.load());
    const auto line = [&](const std::string& text, float y, const nxui::Color& color, float scale) {
        const std::string shown = settings::widgets::fitTextToWidth(m_smallFont, text, scale, area.width - 40.f);
        ren.drawText(shown, {area.center().x - m_smallFont->measure(shown).x * scale * 0.5f, y}, m_smallFont, color, scale);
    };
    const float y = area.center().y;
    const std::string step = search ? found ? "2/2  \xC2\xB7  " : "1/2  \xC2\xB7  " : "";
    line(step + (found ? i18n.tr("artwork.asking", "Asking for its images") : i18n.tr("artwork.finding", "Looking for the game")),
         y - 62.f, m_theme->textPrimary, 1.1f);
    line(m_result.gameName.empty() ? m_searchQuery.empty() ? m_result.title : m_searchQuery : m_result.gameName,
         y - 32.f, m_theme->textSecondary, kText);
    // One part of the bar for each step; a light goes along the one under way.
    const int steps = search ? 2 : 1, at = search && found ? 1 : 0;
    const float width = 320.f, part = (width - 8.f * (steps - 1)) / steps;
    for (int i = 0; i < steps; ++i) {
        const nxui::Rect bar{area.center().x - width * 0.5f + i * (part + 8.f), y + 4.f, part, 8.f};
        ren.drawRoundedRect(bar, i < at ? m_theme->cursorNormal : m_theme->panelBorder.withAlpha(0.28f), 4.f);
        if (i != at) continue;
        const float light = part * 0.35f, t = 0.5f - 0.5f * std::cos((m_time - m_loadingSince) * 2.6f);
        ren.drawRoundedRect({bar.x + (part - light) * t, bar.y, light, bar.height}, m_theme->cursorNormal, 4.f);
    }
    const int seconds = static_cast<int>(m_time - m_loadingSince);
    if (seconds >= 2) line(std::to_string(seconds) + " s", y + 26.f, m_theme->textSecondary, kText);
    if (static_cast<float>(seconds) >= kSlow)
        line(i18n.tr("artwork.slow", "SteamGridDB is slow to answer. You can wait, or leave with B."),
             y + 54.f, m_theme->textPrimary, kText);
}

// While the ones of this page arrive: how many it has.
std::string SteamGridDbPickerScreen::imagesLeft() const {
    if (!showsImages()) return {};
    auto& i18n = nxui::I18n::instance();
    if (m_loadingMore) return i18n.tr("artwork.loading", "Loading") + "...";
    const int start = m_selected / perPage() * perPage(), end = std::min(imageCount(), start + perPage());
    int done = 0;
    for (int i = start; i < end; ++i) {
        const Slot& slot = m_slots[static_cast<std::size_t>(i % kSlots)];
        done += slot.index == i && (slot.ready || slot.failed);
    }
    if (done == end - start) return {};
    return i18n.tr("artwork.loading", "Loading") + " " + std::to_string(done) + " / " + std::to_string(end - start);
}

void SteamGridDbPickerScreen::drawImages(nxui::Renderer& ren, const nxui::Rect& area) {
    if (m_loading) {
        drawLoading(ren, area);
        return;
    }
    if (imageCount() == 0) {
        const std::string text = m_note.empty()
            ? nxui::I18n::instance().tr("artwork.none", "No images of this kind here.") : m_note;
        const auto lines = wrapLines(m_smallFont, text, area.width - 80.f, 1.f);
        float y = area.center().y - 15.f * static_cast<float>(lines.size());
        for (const auto& words : lines) {
            ren.drawText(words, {area.center().x - m_smallFont->measure(words).x * 0.5f, y}, m_smallFont, m_theme->textPrimary);
            y += 30.f;
        }
        return;
    }
    const Cells c = cells();
    const float width = std::min((area.width - kGap * (c.columns - 1)) / c.columns,
                                 (area.height - kGap * (c.rows - 1)) / c.rows * c.aspect);
    const float height = width / c.aspect;
    const float left = area.x + (area.width - width * c.columns - kGap * (c.columns - 1)) * 0.5f;
    const int per = c.columns * c.rows, start = m_selected / per * per;
    const long long chosen = m_chosen[static_cast<std::size_t>(indexOf(m_result.kind))];
    const float radius = std::min(12.f, height * 0.12f);
    for (int i = start; i < std::min(imageCount(), start + per); ++i) {
        const int at = i - start;
        const nxui::Rect card{left + (at % c.columns) * (width + kGap), area.y + (at / c.columns) * (height + kGap),
                              width, height};
        const Slot& slot = m_slots[static_cast<std::size_t>(i % kSlots)];
        const bool ready = slot.index == i && slot.ready, failed = slot.index == i && slot.failed;
        if (!ready || m_result.kind == Kind::Logo || m_result.kind == Kind::Icon) // (some have clear parts)
            ren.drawRoundedRect(card, m_theme->panelBorder.withAlpha(
                ready || failed ? 0.18f : 0.22f + 0.10f * std::sin(m_time * 4.f - static_cast<float>(at) * 0.7f)), radius);
        if (failed) { // this one is not coming
            const nxui::Vec2 m = card.center();
            const auto ink = m_theme->textSecondary.withAlpha(0.6f);
            ren.drawLine({m.x - 9.f, m.y - 9.f}, {m.x + 9.f, m.y + 9.f}, ink, 3.f);
            ren.drawLine({m.x + 9.f, m.y - 9.f}, {m.x - 9.f, m.y + 9.f}, ink, 3.f);
        }
        if (ready && m_result.kind == Kind::Logo)
            ren.drawTexture(&slot.texture, fitIn(card.shrunk(10.f), static_cast<float>(slot.texture.width())
                                                                     / static_cast<float>(slot.texture.height())),
                            nxui::Color::white());
        else if (ready)
            ren.drawTextureSubRounded(&slot.texture, filling(slot.texture, card), card, radius, nxui::Color::white());
        if (i == m_selected)
            ren.drawRoundedRectOutline(card.expanded(4.f), m_theme->cursorNormal.withAlpha(m_inStyles ? 0.45f : 1.f),
                                       radius + 4.f, 3.5f);
        if (m_result.candidates[static_cast<std::size_t>(i)].id == chosen) {
            const nxui::Vec2 mark{card.right() - 17.f, card.y + 17.f};
            ren.drawCircle(mark, 12.f, m_theme->cursorNormal);
            ren.drawLine({mark.x - 5.f, mark.y}, {mark.x - 1.f, mark.y + 4.5f}, nxui::Color::white(), 2.5f);
            ren.drawLine({mark.x - 1.f, mark.y + 4.5f}, {mark.x + 6.f, mark.y - 4.5f}, nxui::Color::white(), 2.5f);
        }
        m_hits.push_back({card, Act::Image, i});
    }
}

void SteamGridDbPickerScreen::drawGames(nxui::Renderer& ren, const nxui::Rect& area) {
    const int count = static_cast<int>(m_gameMatches.size()), visible = visibleGames();
    const int first = std::clamp(m_selected - visible / 2, 0, std::max(0, count - visible));
    for (int i = first; i < std::min(count, first + visible); ++i) {
        const nxui::Rect row{area.x, area.y + (i - first) * kGameRow, area.width, kGameRow - 10.f};
        ren.drawRoundedRect(row, m_theme->panelBorder.withAlpha(i == m_selected ? 0.34f : 0.18f), 14.f);
        if (i == m_selected) ren.drawRoundedRectOutline(row.expanded(3.f), m_theme->cursorNormal, 16.f, 3.5f);
        const std::string name = settings::widgets::fitTextToWidth(
            m_smallFont, m_gameMatches[static_cast<std::size_t>(i)].name, 1.08f, row.width - 46.f);
        ren.drawText(name, {row.x + 23.f, row.center().y - m_smallFont->measure(name).y * 0.54f}, m_smallFont,
                     m_theme->textPrimary, 1.08f);
        m_hits.push_back({row, Act::Game, i});
    }
}

// The buttons, for the touch screen too.
void SteamGridDbPickerScreen::drawFoot(nxui::Renderer& ren, const nxui::Rect& row) {
    auto& i18n = nxui::I18n::instance();
    struct Button { nxui::Button button; Act act; std::string text; bool enabled = true; };
    std::vector<Button> buttons;
    if (m_pickingGame)
        buttons.push_back({nxui::Button::A, Act::Use, i18n.tr("hint.choose_game", "Choose game")});
    else if (m_inStyles)
        buttons.push_back({nxui::Button::A, Act::Use, i18n.tr("hint.select", "Select")});
    else if (canRetry())
        buttons.push_back({nxui::Button::A, Act::Retry, i18n.tr("artwork.retry", "Try again")});
    else // (it keeps its place while they load: a tap there must not find another)
        buttons.push_back({nxui::Button::A, Act::Use, newShell() ? i18n.tr("artwork.use_with_shell", "Use image and case")
                                                                 : i18n.tr("artwork.use", "Use this one"), showsImages()});
    if (!m_pickingGame && m_look.removable && m_chosen[static_cast<std::size_t>(indexOf(m_result.kind))] != 0)
        buttons.push_back({nxui::Button::Y, Act::Remove, i18n.tr("artwork.remove", "Remove mine")});
    buttons.push_back({nxui::Button::X, Act::Search, i18n.tr("hint.search", "Search")});
    buttons.push_back({nxui::Button::B, Act::Back, !m_changed && !m_pickingGame && !m_gameMatches.empty()
                                                      ? i18n.tr("hint.games", "Games") : i18n.tr("hint.back", "Back")});
    constexpr float kPad = 16.f, kSpace = 10.f;
    float words = 0.f;
    for (const auto& b : buttons) words += glyphText(ren, {}, b.button, b.text, {}, 1.f, false);
    const float count = static_cast<float>(buttons.size());
    const float scale = std::min(kText, (row.width - count * kPad * 2.f - (count - 1.f) * kSpace) / words);
    float x = row.x;
    for (const auto& b : buttons) {
        const nxui::Rect pill{x, row.y, glyphText(ren, {}, b.button, b.text, {}, scale, false) + kPad * 2.f, row.height};
        const bool first = (b.act == Act::Use || b.act == Act::Retry) && b.enabled;
        ren.drawRoundedRect(pill, first ? m_theme->cursorNormal.withAlpha(0.92f) : m_theme->panelBorder.withAlpha(0.22f),
                            row.height * 0.5f);
        glyphText(ren, pill, b.button, b.text, first ? nxui::Color::white() : m_theme->textPrimary.withAlpha(b.enabled ? 1.f : 0.35f), scale, true);
        if (b.enabled) m_hits.push_back({pill, b.act, 0});
        x = pill.right() + kSpace;
    }
}

void SteamGridDbPickerScreen::onRender(nxui::Renderer& ren) {
    if (!m_active || !m_theme || !m_font || !m_smallFont) return;
    m_hits.clear();
    const Frame f = frame();
    ren.drawRect(rect(), nxui::Color(0.f, 0.f, 0.f, 0.62f));
    ren.drawRoundedRect(f.panel, m_theme->panelBase.withAlpha(0.98f), 28.f);
    ren.drawRoundedRectOutline(f.panel, m_theme->panelBorder.withAlpha(0.45f), 28.f, 1.5f);

    ren.drawText("Artwork", {f.preview.x, 46.f}, m_font, m_theme->textPrimary);
    const std::string& name = m_result.gameName.empty() ? m_result.title : m_result.gameName;
    ren.drawText(settings::widgets::fitTextToWidth(m_smallFont, name, kText,
                                                   portrait() ? f.preview.width : f.kinds.x - f.preview.x - 20.f),
                 {f.preview.x, 82.f}, m_smallFont, m_theme->textSecondary, kText);
    if (const std::string left = imagesLeft(); !left.empty()) {
        const float from = f.preview.x + m_font->measure("Artwork").x + 16.f, to = portrait() ? f.preview.right() : f.kinds.x - 20.f;
        const std::string shown = settings::widgets::fitTextToWidth(m_smallFont, left, kText, to - from);
        ren.drawText(shown, {to - m_smallFont->measure(shown).x * kText, 52.f}, m_smallFont, m_theme->cursorNormal, kText);
    }
    drawKinds(ren, f.kinds);
    if (m_pickingGame) {
        drawGames(ren, {f.preview.x, f.preview.y, f.foot.width, f.foot.y - f.preview.y});
    } else {
        drawPreview(ren, f.preview);
        if (m_result.gameId != 0) drawStyles(ren, f.styles);
        drawImages(ren, f.images);
    }
    drawFoot(ren, f.foot);
}
