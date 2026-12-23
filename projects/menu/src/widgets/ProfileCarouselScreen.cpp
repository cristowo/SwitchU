#include "ProfileCarouselScreen.hpp"
#include "ProfileDrawing.hpp"
#include "social/FriendStore.hpp"

#include <nxui/core/I18n.hpp>
#include <nxui/core/Renderer.hpp>
#include <nxui/core/ThreadPool.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>

// Ported from CardsNX's profile card (GPL-3.0, like SwitchU): the same rows
// and sizes, in HOME's theme.
namespace {
constexpr float kBoxW = 980.f;
constexpr float kBoxH = 608.f;
constexpr float kHintBar = 64.f; // HOME's hints stay visible under the card

bool sameUid(const AccountUid& a, const AccountUid& b) {
    return a.uid[0] == b.uid[0] && a.uid[1] == b.uid[1];
}

const nxui::Color& tierColour(int tier) {
    static const nxui::Color kTier[3] = {{0.84f, 0.54f, 0.30f, 1.f}, {0.78f, 0.81f, 0.86f, 1.f},
                                         {1.00f, 0.80f, 0.27f, 1.f}};
    return kTier[std::clamp(tier, 0, 2)];
}

std::string playTime(std::uint64_t seconds) {
    const unsigned h = static_cast<unsigned>(seconds / 3600), m = static_cast<unsigned>(seconds / 60 % 60);
    char buf[32];
    if (h == 0) std::snprintf(buf, sizeof(buf), "%u min", m);
    else if (h < 10 && m) std::snprintf(buf, sizeof(buf), "%u h %u min", h, m);
    else std::snprintf(buf, sizeof(buf), "%u h", h);
    return buf;
}
} // namespace

ProfileCarouselScreen::ProfileCarouselScreen() {
    setTag("profileCarousel");
    setFrameworkTouchEnabled(false);
    setVisible(false);
    setFocusable(true);
    setLiquidGlassEnabled(false);
    setBlurEnabled(false);
    setRect({0.f, 0.f, m_canvasW, m_canvasH});
}

void ProfileCarouselScreen::setCanvasSize(float width, float height) {
    m_canvasW = width > 1.f ? width : 1280.f;
    m_canvasH = height > 1.f ? height : 720.f;
    setRect({0.f, 0.f, m_canvasW, m_canvasH});
}

void ProfileCarouselScreen::setProfiles(std::vector<HomeProfile> profiles, bool) {
    m_profiles = std::move(profiles);
    m_account = std::clamp(m_account, 0, std::max(0, static_cast<int>(m_profiles.size()) - 1));
}

std::optional<AccountUid> ProfileCarouselScreen::you() const {
    if (m_lockedUid) return m_lockedUid;
    return m_homeUser ? m_homeUser() : std::nullopt;
}

std::optional<AccountUid> ProfileCarouselScreen::focused() const {
    if (m_account < static_cast<int>(m_profiles.size())) return m_profiles[(size_t)m_account].uid;
    return you();
}

bool ProfileCarouselScreen::onPlayingAccount() const {
    const auto uid = focused();
    return m_row == 0 && m_lockedUid && uid && sameUid(*m_lockedUid, *uid);
}

const HomeProfile* ProfileCarouselScreen::shownProfile() const {
    if (!m_shown) return nullptr;
    for (const auto& p : m_profiles)
        if (sameUid(p.uid, *m_shown)) return &p;
    return nullptr;
}

void ProfileCarouselScreen::show() {
    if (isOpen()) return;
    m_active = true;
    m_animatingOut = false;
    m_row = m_profiles.empty() ? 1 : 0;
    m_button = 0;
    m_account = 0;
    if (const auto uid = you())
        for (int i = 0; i < static_cast<int>(m_profiles.size()); ++i)
            if (sameUid(m_profiles[(size_t)i].uid, *uid)) m_account = i;
    m_notice.clear();
    m_codeTries = 0;
    m_codeRetryIn = 0.f;
    // One without a code may have got it since.
    if (!m_codesJob.valid())
        std::erase_if(m_codes, [](const auto& code) { return code.second.empty(); });
    m_shown = focused();
    m_summary.reset(); // what was counted last time comes in at the first update
    m_swap.setImmediate(1.f);
    m_leaving = m_openAchievements = false;
    m_waited = 0.f;
    m_alpha.setImmediate(0.f);
    m_alpha.set(1.f, 0.22f, nxui::Easing::outCubic);
    setVisible(true);
    setupActions();
    announce();
}

void ProfileCarouselScreen::hide() {
    if (!m_active || m_animatingOut) return;
    m_animatingOut = true;
    m_openAchievements = false;
    clearActions();
    if (m_closeSfxCb) m_closeSfxCb();
    m_alpha.set(0.f, 0.18f, nxui::Easing::outCubic);
}

void ProfileCarouselScreen::notice(std::string text) {
    m_notice = std::move(text);
    m_noticeFor = 4.5f;
}

void ProfileCarouselScreen::setupActions() {
    clearActions();
    addDirectionAction(nxui::FocusDirection::UP, [this]() { move(0, -1); });
    addDirectionAction(nxui::FocusDirection::DOWN, [this]() { move(0, 1); });
    addDirectionAction(nxui::FocusDirection::LEFT, [this]() { move(-1, 0); });
    addDirectionAction(nxui::FocusDirection::RIGHT, [this]() { move(1, 0); });
    addAction(static_cast<uint64_t>(nxui::Button::A), [this]() { activateSelected(); });
    addAction(static_cast<uint64_t>(nxui::Button::B), [this]() { hide(); });
    addAction(static_cast<uint64_t>(nxui::Button::Plus), [this]() { hide(); });
}

void ProfileCarouselScreen::move(int dx, int dy) {
    if (!isOpen()) return;
    bool moved = false;
    if (dy < 0 && m_row == 1 && !m_profiles.empty()) {
        m_row = 0;
        moved = true;
    } else if (dy > 0 && m_row == 0) {
        m_row = 1;
        moved = true;
    } else if (dx != 0) {
        int& at = m_row == 0 ? m_account : m_button;
        const int n = m_row == 0 ? static_cast<int>(m_profiles.size()) : kButtonCount;
        const int next = std::clamp(at + dx, 0, std::max(0, n - 1));
        moved = next != at;
        if (m_row == 0) focusAccount(next);
        else at = next;
    }
    if (!moved) return;
    m_openAchievements = false;
    if (m_navSfxCb) m_navSfxCb();
    announce();
}

void ProfileCarouselScreen::activateSelected() {
    if (!isOpen()) return;
    if (m_row == 0) pickAccount(m_account);
    else pressButton(m_button);
}

// The ring on an account: the card turns to it.
void ProfileCarouselScreen::focusAccount(int i) {
    if (i == m_account) return;
    m_slideDir = i < m_account ? -1.f : 1.f;
    m_account = i;
}

// A on an account: games start as it from now on (HOME's profile lock); on
// the one they already start as, they ask again.
void ProfileCarouselScreen::pickAccount(int i) {
    if (i < 0 || i >= static_cast<int>(m_profiles.size())) return;
    const AccountUid uid = m_profiles[(size_t)i].uid; // copies: HOME sets the profiles again below
    const std::string name = m_profiles[(size_t)i].nickname;
    std::optional<AccountUid> lock;
    if (!m_lockedUid || !sameUid(*m_lockedUid, uid)) lock = uid;
    if (m_lockProfileCb) m_lockProfileCb(lock);
    m_lockedUid = lock;
    if (m_lockSfxCb) m_lockSfxCb();
    auto& i18n = nxui::I18n::instance();
    notice(lock ? i18n.tr("profile.games_start_as", "Games start as") + " " + name + "."
                : i18n.tr("profile.asks_each_time", "Games ask who's playing."));
    if (m_accessibilityCb) m_accessibilityCb(m_notice);
}

void ProfileCarouselScreen::pressButton(int i) {
    const auto uid = focused();
    if (!uid || !m_buttonCb) return;
    m_openAchievements = i == kAchievements && !(m_stats && m_stats(*uid));
    if (m_openAchievements) // still counting: it opens by itself when done
        notice(nxui::I18n::instance().tr("profile.reading", "Reading..."));
    else
        m_buttonCb(*uid, i);
}

void ProfileCarouselScreen::announce() {
    if (!m_accessibilityCb) return;
    auto& i18n = nxui::I18n::instance();
    static const char* const kKeys[kButtonCount][2] = {
        {"profile.achievements", "Achievements"}, {"profile.add_friend", "Add friend"},
        {"profile.manage_users", "Manage users"}, {"profile.social", "Social"}};
    if (m_row == 1) m_accessibilityCb(i18n.tr(kKeys[m_button][0], kKeys[m_button][1]));
    else if (m_account < static_cast<int>(m_profiles.size()))
        m_accessibilityCb(m_profiles[(size_t)m_account].nickname);
}

nxui::Rect ProfileCarouselScreen::boxRect() const {
    const float w = std::min(kBoxW, m_canvasW - 40.f);
    const float y = std::max(16.f, (m_canvasH - kHintBar - kBoxH) * 0.5f);
    const float s = 0.95f + 0.05f * m_alpha.value(); // grows in, as CardsNX's
    return {(m_canvasW - w * s) * 0.5f, y + kBoxH * (1.f - s) * 0.5f, w * s, kBoxH * s};
}

nxui::Rect ProfileCarouselScreen::accountRect(int i) const { // the console's accounts, in a row
    const nxui::Rect b = boxRect();
    const int n = std::max(1, static_cast<int>(m_profiles.size()));
    const float gap = 12.f, room = b.width - 100.f;
    const float w = std::min(214.f, (room - gap * (n - 1)) / n);
    return {b.x + 50.f + (w + gap) * i, b.y + 444.f, w, 76.f};
}

nxui::Rect ProfileCarouselScreen::buttonRect(int i) const { // along the bottom, centred
    const nxui::Rect b = boxRect();
    const float gap = 14.f;
    const float w = std::min(230.f, (b.width - 100.f - gap * (kButtonCount - 1)) / kButtonCount);
    const float total = w * kButtonCount + gap * (kButtonCount - 1);
    return {b.x + (b.width - total) * 0.5f + (w + gap) * i, b.y + 538.f, w, 50.f};
}

void ProfileCarouselScreen::handleTouch(nxui::Input& input) {
    if (!isOpen() || !input.touchUp()) return;
    const float x = input.touchX(), y = input.touchY();
    for (int i = 0; i < static_cast<int>(m_profiles.size()); ++i)
        if (accountRect(i).contains(x, y)) { // a tap looks, one more is A
            if (m_row == 0 && i == m_account) {
                pickAccount(i);
                return;
            }
            m_row = 0;
            m_openAchievements = false;
            focusAccount(i);
            if (m_navSfxCb) m_navSfxCb();
            announce();
            return;
        }
    for (int i = 0; i < kButtonCount; ++i)
        if (buttonRect(i).contains(x, y)) {
            m_row = 1;
            m_button = i;
            pressButton(i);
            return;
        }
    if (!boxRect().contains(x, y)) hide(); // a tap beside it closes it
}

void ProfileCarouselScreen::update(float dt) {
    if (!isActive()) return;
    m_alpha.update(dt);
    m_time += dt;
    if (m_noticeFor > 0.f) m_noticeFor -= dt;
    updateCodes(dt);
    updateShown(dt);
    if (m_animatingOut && m_alpha.value() <= 0.01f) {
        m_active = false;
        m_animatingOut = false;
        setVisible(false);
        if (m_closedCb) m_closedCb();
    }
}

void ProfileCarouselScreen::updateCodes(float dt) {
    using namespace std::chrono_literals;
    if (m_codesJob.valid()) {
        if (m_codesJob.wait_for(0s) != std::future_status::ready) return;
        for (auto& code : m_codesJob.get()) m_codes.push_back(std::move(code));
        ++m_codeTries;
        m_codeRetryIn = 1.5f;
    }
    m_codeRetryIn -= dt;
    if (m_codeTries >= 3 || m_codeRetryIn > 0.f) return;
    std::vector<AccountUid> missing;
    for (const auto& p : m_profiles)
        if (std::none_of(m_codes.begin(), m_codes.end(), [&p](const auto& c) { return sameUid(c.first, p.uid); }))
            missing.push_back(p.uid);
    if (missing.empty()) return;
    m_codesJob = std::async(std::launch::async, [missing]() {
        nxui::moveToWorkerCores();
        std::vector<std::pair<AccountUid, std::string>> codes;
        for (const AccountUid& uid : missing)
            if (auto code = loadFriendCode(uid)) codes.emplace_back(uid, std::move(*code));
        return codes;
    });
}

void ProfileCarouselScreen::updateShown(float dt) {
    m_swap.update(dt);
    m_count.update(dt);
    const auto want = focused();
    const Stats stats = want && m_stats ? m_stats(*want) : nullptr;
    const bool same = want.has_value() == m_shown.has_value() && (!want || sameUid(*want, *m_shown));
    if (!same) {
        if (!m_leaving) {
            m_leaving = true;
            m_waited = 0.f;
            m_swap.set(0.f, 0.14f, nxui::Easing::outCubic);
        }
        m_waited += dt;
        if (m_swap.value() > 0.01f || (!stats && m_waited < 0.6f)) return;
        m_shown = want;
        m_summary.reset();
        m_waited = 0.f;
    }
    if (m_leaving) { // the new one, or the same again before it had left
        m_leaving = false;
        m_swap.set(1.f, 0.26f, nxui::Easing::outCubic);
    }
    if (!stats) {
        m_waited += dt;
        return;
    }
    if (stats != m_summary) {
        const bool first = !m_summary; // counted again meanwhile: just the new numbers
        m_summary = stats;
        buildShelf();
        if (first) {
            m_count.setImmediate(0.f);
            m_count.set(1.f, 0.6f, nxui::Easing::outCubic);
        }
    }
    if (m_openAchievements && isOpen()) {
        m_openAchievements = false;
        m_noticeFor = 0.f;
        if (m_buttonCb) m_buttonCb(*want, kAchievements);
    }
}

// The shelf: every medal earned, best first (a game's best one, with its name).
void ProfileCarouselScreen::buildShelf() {
    using namespace switchu::medals;
    auto& i18n = nxui::I18n::instance();
    const Summary& s = *m_summary;
    m_shelf.clear();
    for (const Medal& m : kOverall)
        if (s.progress(m) >= m.goal)
            m_shelf.push_back({i18n.tr(std::string("medals.") + m.key, m.name), {}, static_cast<int>(m.tier)});
    for (const GameTime& g : s.games)
        for (auto m = kPerGame.rbegin(); m != kPerGame.rend(); ++m)
            if (s.progress(*m, g.seconds) >= m->goal) {
                m_shelf.push_back({i18n.tr(std::string("medals.") + m->key, m->name),
                                   m_gameName ? m_gameName(g.titleId) : std::string(), static_cast<int>(m->tier)});
                break;
            }
    std::stable_sort(m_shelf.begin(), m_shelf.end(),
                     [](const ShelfMedal& a, const ShelfMedal& b) { return a.tier > b.tier; });
    if (m_shelf.size() > 6) m_shelf.resize(6);
    m_topGame = s.games.empty() || !m_gameName ? std::string() : m_gameName(s.games.front().titleId);
}

void ProfileCarouselScreen::textMid(nxui::Renderer& ren, nxui::Font* font, const std::string& s, float x,
                                    float yMid, const nxui::Color& c, float scale) {
    if (!font || s.empty()) return;
    ren.drawText(s, {x, yMid - font->measure(s).y * scale * 0.5f}, font, c, scale);
}

std::string ProfileCarouselScreen::fit(nxui::Font* font, const std::string& text, float maxW, float scale) const {
    if (!font || font->measure(text).x * scale <= maxW) return text;
    std::string t = text;
    while (!t.empty()) {
        t.pop_back();
        while (!t.empty() && (static_cast<unsigned char>(t.back()) & 0xC0) == 0x80) t.pop_back();
        if (font->measure(t + "...").x * scale <= maxW) return t + "...";
    }
    return "...";
}

void ProfileCarouselScreen::drawAvatar(nxui::Renderer& ren, const nxui::Texture* tex, nxui::Vec2 c, float radius,
                                       float a) {
    const nxui::Rect r{c.x - radius, c.y - radius, radius * 2.f, radius * 2.f};
    if (tex && tex->valid()) {
        ren.drawTextureRounded(tex, r, radius, nxui::Color::white().withAlpha(a));
        return;
    }
    ren.drawCircle(c, radius, m_theme->textPrimary.withAlpha(0.12f * a), 48);
    switchu::ui::drawProfileSilhouette(ren, r.shrunk(radius * 0.3f), m_theme->textPrimary.withAlpha(0.6f * a));
}

void ProfileCarouselScreen::drawCoin(nxui::Renderer& ren, nxui::Vec2 c, float radius, int tier, float a) {
    const nxui::Color& col = tierColour(tier);
    ren.drawCircle(c, radius, col.withAlpha(a), 40);
    ren.drawCircle(c, radius * 0.72f, nxui::Color(1.f, 1.f, 1.f, 0.28f * a), 32);
    ren.drawCircle(c, radius * 0.6f, col.withAlpha(a), 32);
    nxui::Vec2 pts[10]; // a star on the coin
    for (int k = 0; k < 10; ++k) {
        const float ang = -1.5707963f + k * 0.6283185f, rad = radius * ((k % 2) ? 0.2f : 0.46f);
        pts[k] = {c.x + std::cos(ang) * rad, c.y + std::sin(ang) * rad};
    }
    const nxui::Color star(0.1f, 0.08f, 0.05f, 0.75f * a);
    for (int k = 0; k < 10; ++k) ren.drawTriangle(c, pts[k], pts[(k + 1) % 10], star);
}

void ProfileCarouselScreen::drawGlyph(nxui::Renderer& ren, int button, nxui::Vec2 c, const nxui::Color& col) {
    const nxui::Rect r{c.x - 12.f, c.y - 12.f, 24.f, 24.f};
    switch (button) {
        case kAchievements: drawCoin(ren, c, 11.f, 2, col.a); break;
        case kAddFriend:
            switchu::ui::drawProfileSilhouette(ren, r, col);
            ren.drawCircle({r.right() - 2.f, r.bottom() - 4.f}, 7.f, col, 16);
            ren.drawRect({r.right() - 6.f, r.bottom() - 5.f, 8.f, 2.f}, nxui::Color(0.f, 0.f, 0.f, 0.6f * col.a));
            ren.drawRect({r.right() - 3.f, r.bottom() - 8.f, 2.f, 8.f}, nxui::Color(0.f, 0.f, 0.f, 0.6f * col.a));
            break;
        case kManageUsers: switchu::ui::drawProfileSilhouette(ren, r, col); break;
        default: // Social: two people
            switchu::ui::drawProfileSilhouette(ren, {r.x - 6.f, r.y, 24.f, 24.f}, col.withAlpha(0.6f * col.a));
            switchu::ui::drawProfileSilhouette(ren, {r.x + 6.f, r.y + 2.f, 24.f, 24.f}, col);
            break;
    }
}

std::string ProfileCarouselScreen::codeText(const AccountUid& uid) const {
    auto& i18n = nxui::I18n::instance();
    bool known = m_codeTries >= 3;
    for (const auto& [owner, code] : m_codes)
        if (sameUid(owner, uid)) {
            if (!code.empty()) return code;
            known = true;
        }
    return known ? i18n.tr("profile.no_friend_code", "No friend code") : i18n.tr("profile.reading", "Reading...");
}

// The account: picture, name, code, level, medals, shelf and play.
void ProfileCarouselScreen::renderYou(nxui::Renderer& ren, const nxui::Rect& box, float a) {
    auto& i18n = nxui::I18n::instance();
    nxui::Font* small = m_smallFont ? m_smallFont : m_font;
    const nxui::Color ink = m_theme->textPrimary, quiet = m_theme->textSecondary, hue = m_theme->cursorNormal;
    const nxui::Color hueText = switchu::ui::accentText(*m_theme);
    const nxui::Color tile = m_theme->textPrimary.withAlpha(0.07f);
    const float x0 = box.x + 50.f, y0 = box.y, room = box.width - 100.f;
    const HomeProfile* me = shownProfile();
    const switchu::medals::Summary* stats = m_summary.get();
    const float grown = m_count.value();
    const auto upTo = [grown](auto n) { return static_cast<std::uint64_t>(static_cast<double>(n) * grown + 0.5); };
    const float breath = 0.6f + 0.4f * std::sin(m_time * 4.f); // what is still being read

    // You: your picture in a ring, your name, friend code and level.
    const float ax = x0 + 66.f, ay = y0 + 96.f;
    ren.drawCircle({ax, ay}, 72.f, hue.withAlpha(0.9f * a), 64);
    drawAvatar(ren, me && me->avatar ? me->avatar.get() : nullptr, {ax, ay}, 64.f, a);
    const float tx = ax + 100.f;
    const std::string name = me ? me->nickname : i18n.tr("social.you", "You");
    textMid(ren, m_font, fit(m_font, name, room - 380.f, 1.25f), tx, ay - 40.f, ink.withAlpha(a), 1.25f);
    if (me) textMid(ren, small, codeText(me->uid), tx, ay - 4.f, quiet.withAlpha(a), 0.85f);
    if (stats) {
        const auto points = upTo(stats->points);
        const std::string lv = i18n.tr("profile.level", "Level") + " " + std::to_string(1 + points / 100)
                             + "  \xC2\xB7  " + std::to_string(points) + " " + i18n.tr("medals.points", "points");
        const nxui::Rect chip{tx, ay + 20.f, small->measure(lv).x * 0.85f + 36.f, 38.f};
        ren.drawRoundedRect(chip, hue.withAlpha(0.85f * a), 19.f);
        textMid(ren, small, lv, chip.x + 18.f, chip.y + 19.f, switchu::ui::inkOn(hue, a), 0.85f);
    } else {
        ren.drawRoundedRect({tx, ay + 20.f, 210.f, 38.f}, hue.withAlpha(0.35f * breath * a), 19.f);
    }
    for (int t = 2, at = 0; t >= 0; --t, ++at) { // your medals: gold, silver, bronze
        const float mx = box.right() - 70.f - 84.f * at;
        drawCoin(ren, {mx, ay - 20.f}, 24.f, t, a);
        const std::string n = stats ? std::to_string(upTo(stats->medals[(size_t)t])) : std::string("-");
        textMid(ren, m_font, n, mx - m_font->measure(n).x * 0.4f, ay + 24.f, ink.withAlpha(a), 0.8f);
    }

    // The shelf: your best medals.
    textMid(ren, small, i18n.tr("profile.shelf", "Shelf"), x0, y0 + 196.f, hueText.withAlpha(a), 0.9f);
    const float sw = (room - 5.f * 12.f) / 6.f;
    if (!stats) {
        for (int i = 0; i < 6; ++i)
            ren.drawRoundedRect({x0 + (sw + 12.f) * i, y0 + 214.f, sw, 92.f}, tile.withAlpha(tile.a * breath * a), 20.f);
        if (m_waited > 6.f) // it keeps trying
            textMid(ren, small, i18n.tr("profile.read_slow", "The console isn't answering yet. Still trying..."),
                    x0 + 18.f, y0 + 260.f, quiet.withAlpha(a), 0.9f);
    } else if (m_shelf.empty())
        textMid(ren, small, i18n.tr("profile.shelf_empty", "Earn achievements to fill your shelf"), x0, y0 + 260.f,
                quiet.withAlpha(a), 0.9f);
    for (size_t i = 0; stats && i < m_shelf.size(); ++i) {
        const nxui::Rect t{x0 + (sw + 12.f) * i, y0 + 214.f, sw, 92.f};
        ren.drawRoundedRect(t, tile.withAlpha(tile.a * a), 20.f);
        const ShelfMedal& s = m_shelf[i];
        drawCoin(ren, {t.x + t.width * 0.5f, t.y + 30.f}, 20.f, s.tier, a);
        const std::string label = fit(small, s.name, sw - 14.f, 0.72f);
        textMid(ren, small, label, t.x + (t.width - small->measure(label).x * 0.72f) * 0.5f, t.y + 62.f,
                ink.withAlpha(a), 0.72f);
        if (!s.game.empty()) {
            const std::string game = fit(small, s.game, sw - 14.f, 0.6f);
            textMid(ren, small, game, t.x + (t.width - small->measure(game).x * 0.6f) * 0.5f, t.y + 80.f,
                    quiet.withAlpha(a), 0.6f);
        }
    }

    // Your play.
    const float stw = (room - 2.f * 12.f) / 3.f;
    const std::string facts[3][2] = {
        {i18n.tr("profile.played", "Played"), stats ? playTime(upTo(stats->totalSeconds)) : std::string()},
        {i18n.tr("profile.games_played", "Games"), stats ? std::to_string(upTo(stats->games.size())) : std::string()},
        {i18n.tr("profile.most_played", "Most played"),
         !stats ? std::string() : stats->games.empty() ? std::string("-")
             : (m_topGame.empty() ? std::string() : m_topGame + "  ") + playTime(upTo(stats->games.front().seconds))},
    };
    for (int i = 0; i < 3; ++i) {
        const nxui::Rect t{x0 + (stw + 12.f) * i, y0 + 322.f, stw, 70.f};
        ren.drawRoundedRect(t, tile.withAlpha(tile.a * a), 20.f);
        textMid(ren, small, facts[i][0], t.x + 18.f, t.y + 21.f, quiet.withAlpha(a), 0.8f);
        if (!stats) ren.drawRoundedRect({t.x + 18.f, t.y + 40.f, 90.f, 16.f}, tile.withAlpha(0.14f * breath * a), 8.f);
        textMid(ren, m_font, fit(m_font, facts[i][1], t.width - 36.f, 0.78f), t.x + 18.f, t.y + 48.f,
                ink.withAlpha(a), 0.78f);
    }
}

void ProfileCarouselScreen::render(nxui::Renderer& ren) {
    if (!isActive() || !m_theme || !m_font) return;
    auto& i18n = nxui::I18n::instance();
    nxui::Font* small = m_smallFont ? m_smallFont : m_font;
    const float a = m_alpha.value();
    const nxui::Color ink = m_theme->textPrimary, quiet = m_theme->textSecondary, hue = m_theme->cursorNormal;
    const nxui::Color hueText = switchu::ui::accentText(*m_theme); // headings: readable on any theme
    const nxui::Color tile = m_theme->textPrimary.withAlpha(0.07f);
    const float ring = 0.8f + 0.2f * std::sin(m_time * 5.f);

    ren.drawRect({0.f, 0.f, m_canvasW, m_canvasH}, nxui::Color(0.f, 0.f, 0.f, 0.5f * a));
    const nxui::Rect box = boxRect();
    const bool dark = m_theme->mode == nxui::ThemeMode::Dark;
    ren.drawFrostedInset(box, m_theme->panelBase.withAlpha(dark ? 0.95f : 0.92f),
                         m_theme->panelBorder.withAlpha(0.5f), m_theme->panelHighlight.withAlpha(0.22f), 34.f, a);
    const float x0 = box.x + 50.f, y0 = box.y, room = box.width - 100.f;

    // The card slides out and in when the ring moves to another account.
    const float swap = m_swap.value();
    nxui::Rect mine = box;
    mine.x += (m_leaving ? -1.f : 1.f) * m_slideDir * 28.f * (1.f - swap);
    renderYou(ren, mine, a * swap);

    // The console's accounts: picture, name and, with room to read it, friend
    // code (the card above has it too); who games start as filled.
    textMid(ren, small, i18n.tr("profile.accounts", "Accounts"), x0, y0 + 426.f, hueText.withAlpha(a), 0.9f);
    if (m_noticeFor > 0.f && !m_notice.empty()) {
        const float na = a * std::min(1.f, m_noticeFor);
        const std::string n = fit(small, m_notice, room * 0.7f, 0.8f);
        textMid(ren, small, n, box.right() - 50.f - small->measure(n).x * 0.8f, y0 + 426.f, ink.withAlpha(na), 0.8f);
    }
    for (int i = 0; i < static_cast<int>(m_profiles.size()); ++i) {
        const HomeProfile& p = m_profiles[(size_t)i];
        const nxui::Rect t = accountRect(i);
        const bool playing = m_lockedUid && sameUid(*m_lockedUid, p.uid);
        ren.drawRoundedRect(t, playing ? hue.withAlpha(0.85f * a) : tile.withAlpha(tile.a * a), 22.f);
        const nxui::Color pInk = playing ? switchu::ui::inkOn(hue, a) : ink.withAlpha(a);
        const nxui::Color pQuiet = playing ? switchu::ui::inkOn(hue, 0.8f * a) : quiet.withAlpha(0.9f * a);
        if (m_row == 0 && i == m_account)
            ren.drawRoundedRectOutline(t.expanded(3.f), hue.withAlpha(ring * a), 25.f, 3.f);
        const float px = t.x + 34.f, py = t.y + t.height * 0.5f;
        drawAvatar(ren, p.avatar.get(), {px, py}, 23.f, a);
        const float text = t.width - 76.f;
        const bool withCode = t.width >= 200.f; // up to four accounts
        textMid(ren, small, fit(small, p.nickname, text, 0.85f), px + 32.f, withCode ? py - 12.f : py, pInk, 0.85f);
        if (!withCode) continue;
        const std::string c = codeText(p.uid);
        const float cs = std::clamp(text / std::max(1.f, small->measure(c).x), 0.5f, 0.68f);
        textMid(ren, small, fit(small, c, text, cs), px + 32.f, py + 14.f, pQuiet, cs);
    }

    // What to do from here: each opens its own screen in HOME.
    static const char* const kKeys[kButtonCount][2] = {
        {"profile.achievements", "Achievements"}, {"profile.add_friend", "Add friend"},
        {"profile.manage_users", "Manage users"}, {"profile.social", "Social"}};
    for (int i = 0; i < kButtonCount; ++i) {
        const nxui::Rect b = buttonRect(i);
        const bool on = m_row == 1 && i == m_button;
        ren.drawRoundedRect(b, on ? hue.withAlpha(0.85f * a) : tile.withAlpha(0.12f * a), 25.f);
        if (on) ren.drawRoundedRectOutline(b.expanded(3.f), hue.withAlpha(ring * a), 28.f, 3.f);
        const nxui::Color fg = on ? switchu::ui::inkOn(hue, a) : ink.withAlpha(a);
        const std::string label = fit(small, i18n.tr(kKeys[i][0], kKeys[i][1]), b.width - 64.f, 0.82f);
        const float lw = 34.f + small->measure(label).x * 0.82f;
        const float lx = b.x + (b.width - lw) * 0.5f;
        drawGlyph(ren, i, {lx + 12.f, b.y + 25.f}, fg);
        textMid(ren, small, label, lx + 34.f, b.y + 25.f, fg, 0.82f);
    }
}
