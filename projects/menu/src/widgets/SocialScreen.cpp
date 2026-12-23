#include "SocialScreen.hpp"
#include "ProfileDrawing.hpp"

#include <switchu/control_cache.hpp>

#include <nxui/core/I18n.hpp>
#include <nxui/core/ImageDecode.hpp>
#include <nxui/core/Renderer.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>

namespace {
// CardsNX's Social panel, on a 1280x720 canvas.
constexpr float kPanelW = 1120.f;
constexpr float kPanelTop = 30.f;
constexpr float kBottomPad = 64.f; // HOME's hint bar under the panel
constexpr float kHeaderH = 84.f;
constexpr float kRowH = 66.f;
constexpr float kHistRowH = 62.f;
const nxui::Color kOnline{0.20f, 0.78f, 0.35f, 1.f};
const nxui::Color kPlaying{0.04f, 0.52f, 1.00f, 1.f};
const nxui::Color kGold{1.00f, 0.78f, 0.18f, 1.f};

std::string ago(std::int64_t when) {
    auto& i18n = nxui::I18n::instance();
    const std::int64_t s = static_cast<std::int64_t>(std::time(nullptr)) - when;
    if (s < 60) return i18n.tr("social.just_now", "just now");
    char buf[64];
    if (s < 3600)
        std::snprintf(buf, sizeof(buf), i18n.tr("social.min_ago", "%d min ago").c_str(), (int)(s / 60));
    else if (s < 86400)
        std::snprintf(buf, sizeof(buf), i18n.tr("social.hours_ago", "%d h ago").c_str(), (int)(s / 3600));
    else
        std::snprintf(buf, sizeof(buf), i18n.tr("social.days_ago", "%d days ago").c_str(), (int)(s / 86400));
    return buf;
}

std::string dateOf(std::int64_t when) {
    TimeCalendarTime at{};
    TimeCalendarAdditionalInfo info{};
    if (R_FAILED(timeToCalendarTimeWithMyRule(static_cast<u64>(when), &at, &info))) return {};
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%02d/%02d/%d  %02d:%02d", at.day, at.month, at.year, at.hour, at.minute);
    return buf;
}

// Game icons, decoded off the UI thread (64 px is all a row shows).
template <class Pixels>
Pixels decodeIcon(std::uint64_t titleId) {
    Pixels out;
    const std::string path = switchu::control_cache::iconPath(titleId);
    if (std::uint8_t* rgba = nxui::image::decodeFile(path.c_str(), 64, out.w, out.h)) {
        out.rgba.assign(rgba, rgba + static_cast<std::size_t>(out.w) * out.h * 4);
        std::free(rgba);
    }
    return out;
}

std::string hoursText(std::uint64_t minutes) {
    char buf[48];
    const unsigned h = static_cast<unsigned>(minutes / 60), m = static_cast<unsigned>(minutes % 60);
    if (h == 0) std::snprintf(buf, sizeof(buf), "%u min", m);
    else if (h < 10 && m != 0) std::snprintf(buf, sizeof(buf), "%u h %u min", h, m);
    else std::snprintf(buf, sizeof(buf), "%u h", h);
    return buf;
}
} // namespace

SocialScreen::SocialScreen() {
    setTag("social");
    setFrameworkTouchEnabled(false);
    setVisible(false);
    setFocusable(true);
    setLiquidGlassEnabled(false);
    setBlurEnabled(false);
    setRect({0.f, 0.f, m_canvasW, m_canvasH});
}

void SocialScreen::setCanvasSize(float width, float height) {
    m_canvasW = width > 1.f ? width : 1280.f;
    m_canvasH = height > 1.f ? height : 720.f;
    setRect({0.f, 0.f, m_canvasW, m_canvasH});
}

void SocialScreen::show(AccountUid uid, std::string name, std::shared_ptr<nxui::Texture> avatar) {
    if (isOpen()) return;
    m_active = true;
    m_animatingOut = false;
    m_uid = uid;
    m_myName = std::move(name);
    m_myAvatar = std::move(avatar);
    m_friendCode.clear();
    m_friends.clear(); // freed here, long after their last frame was drawn
    m_icons.clear();
    m_iconQueue.clear();
    m_names.clear();
    m_unnamed.clear();
    m_infoAsked.clear(); // try again: the console may be online now
    m_histories.clear();
    m_friendsLoaded = false;
    m_sel = 0;
    m_listScroll = 0.f;
    m_inHistory = false;
    m_historyTop = m_historySel = 0;
    m_add = Add::Idle;
    // Read again each time: who is online changes. (One still reading for the
    // same user, after a quick close and reopen, is used: replacing it waits.)
    const bool sameReader = m_friendsJob.valid() && m_friendsJobUid.uid[0] == uid.uid[0]
                         && m_friendsJobUid.uid[1] == uid.uid[1];
    m_friendsJobUid = uid;
    if (!sameReader)
        m_friendsJob = std::async(std::launch::async, [uid]() {
            Result rc = 0;
            std::vector<Person> people;
            for (auto& f : loadFriends(uid, rc)) {
                Person p;
                if (std::uint8_t* rgba = nxui::image::decodeMemory(f.avatar.data(), f.avatar.size(), 128,
                                                                   p.face.w, p.face.h)) {
                    p.face.rgba.assign(rgba, rgba + static_cast<std::size_t>(p.face.w) * p.face.h * 4);
                    std::free(rgba);
                }
                f.avatar.clear();
                p.data = std::move(f);
                people.push_back(std::move(p));
            }
            return people;
        });
    m_alpha.setImmediate(0.f);
    m_alpha.set(1.f, 0.22f, nxui::Easing::outCubic);
    setVisible(true);

    clearActions();
    const auto vertical = [this](int d) {
        if (!isOpen() || m_add != Add::Idle) return;
        if (m_inHistory) scrollHistory(d);
        else select(m_sel + d);
    };
    addDirectionAction(nxui::FocusDirection::UP, [vertical]() { vertical(-1); });
    addDirectionAction(nxui::FocusDirection::DOWN, [vertical]() { vertical(1); });
    addDirectionAction(nxui::FocusDirection::RIGHT, [this]() {
        if (m_add == Add::Idle) enterHistory();
    });
    addAction(static_cast<uint64_t>(nxui::Button::A), [this]() {
        if (m_add != Add::Idle) confirmAddFriend();
        else enterHistory();
    });
    addDirectionAction(nxui::FocusDirection::LEFT, [this]() {
        if (!isOpen() || !m_inHistory || m_add != Add::Idle) return;
        m_inHistory = false;
        if (m_navSfxCb) m_navSfxCb();
    });
    addAction(static_cast<uint64_t>(nxui::Button::B), [this]() {
        if (!isOpen() || m_add == Add::Looking || m_add == Add::Sending) return;
        if (m_add != Add::Idle) {
            m_add = Add::Idle;
            if (m_navSfxCb) m_navSfxCb();
            return;
        }
        if (m_inHistory) {
            m_inHistory = false;
            if (m_navSfxCb) m_navSfxCb();
            return;
        }
        hide();
    });
}

void SocialScreen::hide() {
    if (!m_active || m_animatingOut) return;
    m_animatingOut = true;
    if (m_closeSfxCb) m_closeSfxCb();
    m_alpha.set(0.f, 0.18f, nxui::Easing::outCubic);
    clearActions();
}

std::uint64_t SocialScreen::keyOf(int index) const {
    if (index <= 0 || index > static_cast<int>(m_friends.size())) return 0;
    return m_friends[static_cast<std::size_t>(index - 1)].data.networkId;
}

void SocialScreen::select(int index) {
    index = std::clamp(index, 0, personCount() - 1);
    if (index == m_sel) return;
    m_sel = index;
    m_historyTop = m_historySel = 0;
    if (m_navSfxCb) m_navSfxCb();
}

void SocialScreen::showAddFriend() {
    if (!isOpen() || !m_enterText) return;
    auto& i18n = nxui::I18n::instance();
    m_enterText(i18n.tr("social.add_title", "Add friend"),
                i18n.tr("social.code_guide", "Their friend code, like SW-1234-5678-9012"),
                [this](const std::string& typed) {
        if (typed.empty() || !isOpen() || m_addJob.valid()) return;
        m_addCode = typed;
        m_addName.clear();
        m_addRc = 0;
        m_add = Add::Looking;
        m_inHistory = false;
        const AccountUid uid = m_uid;
        m_addJob = std::async(std::launch::async, [uid, typed]() {
            AddResult r;
            r.rc = findByFriendCode(uid, typed, r.networkId, r.name);
            return r;
        });
    });
}

// A on the Add friend card: send to whoever was found, or close the answer.
void SocialScreen::confirmAddFriend() {
    if (m_add == Add::Sent || m_add == Add::Failed) {
        m_add = Add::Idle;
        if (m_navSfxCb) m_navSfxCb();
        return;
    }
    if (m_add != Add::Found || m_addJob.valid()) return;
    m_add = Add::Sending;
    if (m_navSfxCb) m_navSfxCb();
    const AccountUid uid = m_uid;
    const std::uint64_t id = m_addId;
    m_addJob = std::async(std::launch::async, [uid, id]() {
        AddResult r;
        r.rc = sendFriendRequest(uid, id);
        return r;
    });
}

// Into the play history, when there is one to scroll (as CardsNX).
void SocialScreen::enterHistory() {
    if (!isOpen() || m_inHistory) return;
    const auto it = m_histories.find(keyOf(m_sel));
    if (it == m_histories.end() || it->second.records.empty()) return;
    m_inHistory = true;
    m_historySel = m_historyTop;
    if (m_navSfxCb) m_navSfxCb();
}

// Up/Down in the history: the selector moves, the list follows it.
void SocialScreen::scrollHistory(int rows) {
    const auto it = m_histories.find(keyOf(m_sel));
    const int count = it == m_histories.end() ? 0 : static_cast<int>(it->second.records.size());
    const int sel = std::clamp(m_historySel + rows, 0, std::max(0, count - 1));
    if (sel == m_historySel) return;
    m_historySel = sel;
    if (sel < m_historyTop) m_historyTop = sel;
    if (sel >= m_historyTop + m_historyRows) m_historyTop = sel - m_historyRows + 1;
    if (m_navSfxCb) m_navSfxCb();
}

void SocialScreen::pollJobs() {
    using namespace std::chrono_literals;
    if (m_friendsJob.valid() && m_friendsJob.wait_for(0s) == std::future_status::ready) {
        m_friends = m_friendsJob.get();
        m_friendsLoaded = true;
    }
    if (m_addJob.valid() && m_addJob.wait_for(0s) == std::future_status::ready) {
        const AddResult r = m_addJob.get();
        m_addRc = r.rc;
        if (m_add == Add::Looking && R_SUCCEEDED(r.rc) && r.networkId != 0) {
            m_add = Add::Found;
            m_addId = r.networkId;
            m_addName = r.name.empty() ? m_addCode : r.name;
        } else if (m_add == Add::Looking || m_add == Add::Sending) {
            m_add = R_SUCCEEDED(r.rc) && m_add == Add::Sending ? Add::Sent : Add::Failed;
        }
    }
    if (m_infoJob.valid() && m_infoJob.wait_for(0s) == std::future_status::ready) {
        InfoResult r = m_infoJob.get();
        for (const auto id : r.ids) { // look again: name and icon may be there now
            m_unnamed.erase(id);
            m_infoPending.erase(id);
        }
        for (auto& icon : r.icons) m_iconQueue.push_back(std::move(icon));
    }
    if (m_historyJob.valid() && m_historyJob.wait_for(0s) == std::future_status::ready) {
        auto result = m_historyJob.get();
        if (m_historyJobUid.uid[0] == m_uid.uid[0] && m_historyJobUid.uid[1] == m_uid.uid[1]) {
            if (m_historyJobKey == 0) m_friendCode = std::move(result.friendCode);
            m_histories[m_historyJobKey] = std::move(result.history);
            for (auto& icon : result.icons) m_iconQueue.push_back(std::move(icon));
        }
    }
}

void SocialScreen::ensureHistory() {
    // Friends' wait for the list (both talk to the friends service).
    if (m_historyJob.valid() || (m_sel > 0 && !m_friendsLoaded)) return;
    const std::uint64_t key = keyOf(m_sel);
    if (m_histories.count(key)) return;
    const AccountUid uid = m_uid;
    m_historyJobKey = key;
    m_historyJobUid = uid;
    std::set<std::uint64_t> have;
    for (const auto& icon : m_icons) have.insert(icon.first);
    for (const auto& icon : m_iconQueue) have.insert(icon.first);
    m_historyJob = std::async(std::launch::async, [uid, key, installed = m_installed, have]() {
        HistoryResult out;
        if (key == 0) {
            out.friendCode = loadFriendCode(uid).value_or("");
            out.history.records = loadMyPlayHistory(uid, installed);
        } else {
            out.history.records = loadFriendPlayLog(uid, key, out.history.rc);
        }
        out.history.loaded = true;
        for (const auto& rec : out.history.records) {
            if (have.count(rec.titleId)) continue;
            Pixels px = decodeIcon<Pixels>(rec.titleId);
            if (!px.rgba.empty()) out.icons.emplace_back(rec.titleId, std::move(px));
        }
        return out;
    });
}

std::string SocialScreen::titleName(std::uint64_t titleId) {
    if (const auto it = m_names.find(titleId); it != m_names.end()) return it->second;
    if (!m_unnamed.count(titleId)) { // looked up once, not every frame
        std::string name = m_titleName ? m_titleName(titleId) : std::string();
        char hex[17];
        std::snprintf(hex, sizeof(hex), "%016llX", static_cast<unsigned long long>(titleId));
        if (!name.empty() && name != hex) return m_names.emplace(titleId, std::move(name)).first->second;
        m_unnamed.insert(titleId);
    }
    // Not on this console: being downloaded, or not to be had.
    auto& i18n = nxui::I18n::instance();
    return m_infoPending.count(titleId) ? i18n.tr("social.loading_game", "Loading...")
                                        : i18n.tr("social.unknown_game", "A game not on this console");
}

// The selected history's games this console knows nothing about: download
// their name and icon (Nintendo's user page does the same for friends' play).
void SocialScreen::fetchMissingTitles() {
    if (m_infoJob.valid()) return;
    const auto it = m_histories.find(keyOf(m_sel));
    if (it == m_histories.end()) return;
    std::vector<std::uint64_t> missing;
    for (const auto& rec : it->second.records) {
        if (!m_infoAsked.insert(rec.titleId).second) continue;
        switchu::control_cache::Meta meta{};
        if (!switchu::control_cache::readMeta(rec.titleId, meta)) missing.push_back(rec.titleId);
    }
    if (missing.empty()) return;
    m_infoPending.insert(missing.begin(), missing.end()); // "Loading..." meanwhile
    m_infoJob = std::async(std::launch::async, [missing]() {
        InfoResult r;
        r.ids = missing;
        if (downloadTitleInfo(missing) > 0)
            for (const auto id : missing) {
                Pixels px = decodeIcon<Pixels>(id);
                if (!px.rgba.empty()) r.icons.emplace_back(id, std::move(px));
            }
        return r;
    });
}

const nxui::Texture* SocialScreen::titleIcon(std::uint64_t titleId) {
    const auto it = m_icons.find(titleId);
    return it != m_icons.end() && it->second->valid() ? it->second.get() : nullptr;
}

void SocialScreen::handleTouch(nxui::Input& input) {
    if (!isOpen() || !input.touchUp()) return;
    const float x = input.touchX(), y = input.touchY();
    if (!panelRect().contains(x, y)) { // a tap outside closes it
        hide();
        return;
    }
    const nxui::Rect list = listRect();
    if (list.contains(x, y)) {
        m_inHistory = false;
        select(static_cast<int>((y - list.y + m_listScroll) / kRowH));
    } else if (detailRect().contains(x, y)) {
        enterHistory();
    }
}

void SocialScreen::update(float dt) {
    if (!isActive()) return;
    m_alpha.update(dt);
    pollJobs();
    ensureHistory();
    fetchMissingTitles();
    // Pictures were decoded on workers; uploading a few a frame keeps it smooth.
    int budget = 6;
    for (auto& p : m_friends) {
        if (budget == 0 || !m_gpu || !m_ren) break;
        if (p.face.rgba.empty()) continue;
        p.avatar = std::make_unique<nxui::Texture>();
        p.avatar->loadFromPixels(*m_gpu, *m_ren, p.face.rgba.data(), p.face.w, p.face.h);
        p.face = {};
        --budget;
    }
    while (budget > 0 && !m_iconQueue.empty() && m_gpu && m_ren) {
        auto& [id, px] = m_iconQueue.back();
        auto tex = std::make_unique<nxui::Texture>();
        tex->loadFromPixels(*m_gpu, *m_ren, px.rgba.data(), px.w, px.h);
        m_icons.emplace(id, std::move(tex)); // (one already shown stays: it may be drawing)
        m_iconQueue.pop_back();
        --budget;
    }
    // Keep the selected row in view.
    const nxui::Rect list = listRect();
    const float rowY = m_sel * kRowH;
    if (rowY < m_listScroll) m_listScroll = rowY;
    if (rowY + kRowH > m_listScroll + list.height) m_listScroll = rowY + kRowH - list.height;
    if (m_animatingOut && m_alpha.value() <= 0.01f) {
        m_active = false;
        m_animatingOut = false;
        setVisible(false);
        if (m_closedCb) m_closedCb();
    }
}

nxui::Rect SocialScreen::panelRect() const {
    const float w = std::min(kPanelW, m_canvasW - 40.f);
    const float slide = (1.f - m_alpha.value()) * 24.f;
    return {(m_canvasW - w) * 0.5f, kPanelTop + slide, w, m_canvasH - kPanelTop - kBottomPad};
}

nxui::Rect SocialScreen::listRect() const {
    const nxui::Rect p = panelRect();
    const float top = p.y + kHeaderH + 46.f;
    return {p.x + 20.f, top, p.width * 0.42f + 16.f, p.bottom() - 18.f - top};
}

nxui::Rect SocialScreen::detailRect() const {
    const nxui::Rect p = panelRect();
    const float x = p.x + 28.f + p.width * 0.42f + 28.f;
    return {x, p.y + kHeaderH + 10.f, p.right() - 28.f - x, p.bottom() - 18.f - (p.y + kHeaderH + 10.f)};
}

std::string SocialScreen::fit(nxui::Font* font, const std::string& text, float maxW, float scale) const {
    if (!font || font->measure(text).x * scale <= maxW) return text;
    std::string t = text;
    while (!t.empty()) {
        t.pop_back();
        while (!t.empty() && (static_cast<unsigned char>(t.back()) & 0xC0) == 0x80) t.pop_back();
        if (font->measure(t + "...").x * scale <= maxW) return t + "...";
    }
    return "...";
}

std::string SocialScreen::statusLine(const FriendEntry& f) const {
    auto& i18n = nxui::I18n::instance();
    if (f.status == 2) return i18n.tr("social.playing", "Playing online");
    if (f.status == 1) return i18n.tr("social.online", "Online");
    if (f.lastOnline > 0) return i18n.tr("social.last_online", "Last online") + " " + ago(f.lastOnline);
    return i18n.tr("social.offline", "Offline");
}

nxui::Color SocialScreen::statusColor(const FriendEntry& f, float a) const {
    if (f.status == 2) return kPlaying.withAlpha(a);
    if (f.status == 1) return kOnline.withAlpha(a);
    return m_theme->textSecondary.withAlpha(a);
}

void SocialScreen::drawAvatar(nxui::Renderer& ren, const nxui::Texture* tex, const std::string& name,
                              const nxui::Rect& r, float a) {
    if (tex && tex->valid()) {
        ren.drawTextureRounded(tex, r, r.width * 0.5f, nxui::Color::white().withAlpha(a));
        return;
    }
    static const nxui::Color kColors[] = {{0.36f, 0.55f, 0.95f, 1.f}, {0.95f, 0.55f, 0.25f, 1.f},
                                          {0.30f, 0.72f, 0.50f, 1.f}, {0.80f, 0.40f, 0.75f, 1.f}};
    ren.drawCircle({r.x + r.width * 0.5f, r.y + r.height * 0.5f}, r.width * 0.5f,
                   kColors[std::hash<std::string>{}(name) % 4].withAlpha(a), 40);
    switchu::ui::drawProfileSilhouette(ren, r.shrunk(r.width * 0.18f), nxui::Color::white().withAlpha(0.85f * a));
}

void SocialScreen::drawStar(nxui::Renderer& ren, nxui::Vec2 c, float a) { // best friends
    nxui::Vec2 pts[10];
    for (int k = 0; k < 10; ++k) {
        const float ang = -1.5707963f + k * 0.6283185f, rad = (k % 2) ? 4.2f : 10.f;
        pts[k] = {c.x + std::cos(ang) * rad, c.y + std::sin(ang) * rad};
    }
    for (int k = 0; k < 10; ++k) ren.drawTriangle(c, pts[k], pts[(k + 1) % 10], kGold.withAlpha(a));
}

void SocialScreen::render(nxui::Renderer& ren) {
    if (!isActive() || !m_theme || !m_font) return;
    auto& i18n = nxui::I18n::instance();
    nxui::Font* small = m_smallFont ? m_smallFont : m_font;
    const float a = m_alpha.value();
    const nxui::Color text = m_theme->textPrimary.withAlpha(a);
    const nxui::Color muted = m_theme->textSecondary.withAlpha(a);

    ren.drawRect({0.f, 0.f, m_canvasW, m_canvasH}, nxui::Color(0.f, 0.f, 0.f, 0.5f * a));
    const nxui::Rect p = panelRect();
    ren.drawRoundedRect(p, m_theme->panelBase.withAlpha(0.98f * a), 28.f);
    ren.drawGradientRect({p.x + 2.f, p.y + 2.f, p.width - 4.f, 90.f}, nxui::Color(1.f, 1.f, 1.f, 0.05f * a),
                         nxui::Color(1.f, 1.f, 1.f, 0.f));
    ren.drawRoundedRectOutline(p, m_theme->panelBorder.withAlpha(a), 28.f, 1.5f);

    // Header: the title, and you in the corner.
    ren.drawText("Social", {p.x + 32.f, p.y + 22.f}, m_font, text, 1.15f);
    int online = 0;
    for (const auto& f : m_friends) online += f.data.status != 0;
    const std::string me = m_myName.empty() ? i18n.tr("social.you", "You") : m_myName;
    const float right = p.right() - 28.f;
    const float nameW = std::min(260.f, m_font->measure(me).x * 0.82f);
    drawAvatar(ren, m_myAvatar.get(), me, {right - 48.f, p.y + 18.f, 48.f, 48.f}, a);
    ren.drawText(fit(m_font, me, 260.f, 0.82f), {right - 60.f - nameW, p.y + 20.f}, m_font, text, 0.82f);
    const std::string sub = std::to_string(online) + " " + i18n.tr("social.friends_online", "friends online");
    ren.drawText(sub, {right - 60.f - small->measure(sub).x * 0.72f, p.y + 48.f}, small, muted, 0.72f);
    ren.drawRect({p.x + 28.f, p.y + kHeaderH - 6.f, p.width - 56.f, 1.f}, m_theme->panelBorder.withAlpha(a));

    drawList(ren, a);
    drawDetail(ren, a);
}

void SocialScreen::drawList(nxui::Renderer& ren, float a) {
    auto& i18n = nxui::I18n::instance();
    nxui::Font* small = m_smallFont ? m_smallFont : m_font;
    const nxui::Color text = m_theme->textPrimary.withAlpha(a);
    const nxui::Color muted = m_theme->textSecondary.withAlpha(a);
    const nxui::Color accent = m_theme->cursorNormal;
    const nxui::Color accentText = switchu::ui::accentText(*m_theme);
    const nxui::Rect list = listRect();

    int online = 0;
    for (const auto& f : m_friends) online += f.data.status != 0;
    std::string head = i18n.tr("social.friends", "Friends");
    if (!m_friends.empty())
        head += "  " + std::to_string(m_friends.size()) + "  \xC2\xB7  " + std::to_string(online) + " "
              + i18n.tr("social.online_lower", "online");
    ren.drawText(head, {list.x + 8.f, list.y - 34.f}, small, muted, 0.82f);

    ren.pushClipRect(list);
    for (int i = 0; i < personCount(); ++i) {
        const float y = list.y + i * kRowH - m_listScroll;
        if (y + kRowH < list.y || y > list.bottom()) continue;
        const nxui::Rect row{list.x, y + 2.f, list.width, kRowH - 4.f};
        const bool sel = i == m_sel;
        const nxui::Color rowBg = sel ? accent.withAlpha(0.16f * a) : m_theme->panelBase.withAlpha(a);
        if (sel) {
            ren.drawRoundedRect(row, rowBg, 16.f);
            ren.drawRoundedRectOutline(row, accent.withAlpha((m_inHistory ? 0.4f : 0.9f) * a), 16.f, 2.5f);
        }
        const nxui::Rect av{row.x + 10.f, row.y + (row.height - 46.f) * 0.5f, 46.f, 46.f};
        const float tx = av.right() + 14.f;
        if (i == 0) { // you
            const std::string name = m_myName.empty() ? i18n.tr("social.you", "You") : m_myName;
            drawAvatar(ren, m_myAvatar.get(), name, av, a);
            const float tw = row.right() - tx - 12.f;
            ren.drawText(fit(m_font, name, tw, 0.8f), {tx, row.y + 8.f}, m_font, text, 0.8f);
            const std::string line = i18n.tr("social.your_profile", "Your profile")
                + (m_friendCode.empty() ? std::string() : "  \xC2\xB7  " + m_friendCode);
            ren.drawText(fit(small, line, tw, 0.72f), {tx, row.y + 35.f}, small, accentText.withAlpha(a), 0.72f);
            continue;
        }
        const Person& f = m_friends[static_cast<std::size_t>(i - 1)];
        drawAvatar(ren, f.avatar.get(), f.data.nickname, av, a);
        const nxui::Vec2 dot{av.right() - 6.f, av.bottom() - 6.f};
        ren.drawCircle(dot, 9.f, sel ? m_theme->panelBase.withAlpha(a) : rowBg, 20);
        ren.drawCircle(dot, 6.5f, statusColor(f.data, a), 20);
        if (f.data.status == 0) ren.drawCircle(dot, 3.f, m_theme->panelBase.withAlpha(a), 16);
        const float tw = row.right() - tx - (f.data.favourite ? 40.f : 12.f);
        ren.drawText(fit(m_font, f.data.nickname, tw, 0.8f), {tx, row.y + 8.f}, m_font, text, 0.8f);
        ren.drawText(fit(small, statusLine(f.data), tw, 0.72f), {tx, row.y + 35.f}, small,
                     f.data.status != 0 ? statusColor(f.data, a) : muted, 0.72f);
        if (f.data.favourite) drawStar(ren, {row.right() - 22.f, row.y + row.height * 0.5f}, a);
    }
    ren.popClipRect();

    // Under you: what the list is waiting for.
    if (m_friends.empty()) {
        const std::string msg = !m_friendsLoaded ? i18n.tr("social.loading", "Loading friends...")
            : i18n.tr("social.no_friends", "No friends on this profile yet.");
        ren.drawText(fit(small, msg, list.width - 20.f, 0.82f), {list.x + 8.f, list.y + kRowH + 10.f},
                     small, muted, 0.82f);
    }
}

void SocialScreen::drawDetail(nxui::Renderer& ren, float a) {
    auto& i18n = nxui::I18n::instance();
    nxui::Font* small = m_smallFont ? m_smallFont : m_font;
    const nxui::Color text = m_theme->textPrimary.withAlpha(a);
    const nxui::Color muted = m_theme->textSecondary.withAlpha(a);
    const nxui::Rect r = detailRect();
    ren.drawRoundedRect(r, m_theme->textPrimary.withAlpha(0.045f * a), 24.f);
    if (m_add != Add::Idle) {
        drawAddFriend(ren, r, a);
        return;
    }

    const bool mine = m_sel == 0;
    const Person* f = mine ? nullptr : &m_friends[static_cast<std::size_t>(m_sel - 1)];
    const std::string name = f ? f->data.nickname : (m_myName.empty() ? i18n.tr("social.you", "You") : m_myName);
    const float x = r.x + 26.f;
    const nxui::Rect av{x, r.y + 24.f, 104.f, 104.f};
    drawAvatar(ren, f ? f->avatar.get() : m_myAvatar.get(), name, av, a);
    if (f) {
        const nxui::Vec2 dot{av.right() - 14.f, av.bottom() - 14.f};
        ren.drawCircle(dot, 15.f, m_theme->panelBase.withAlpha(a), 28);
        ren.drawCircle(dot, 11.f, statusColor(f->data, a), 28);
        if (f->data.status == 0) ren.drawCircle(dot, 5.f, m_theme->panelBase.withAlpha(a), 20);
    }
    const float tx = av.right() + 22.f;
    ren.drawText(fit(m_font, name, r.right() - 26.f - tx, 1.1f), {tx, av.y + 14.f}, m_font, text, 1.1f);
    float px = tx;
    const auto pill = [&](const std::string& s, const nxui::Color& c) {
        const float pw = small->measure(s).x * 0.78f + 26.f;
        ren.drawRoundedRect({px, av.y + 60.f, pw, 28.f}, c.withAlpha(0.18f * a), 14.f);
        ren.drawText(s, {px + 13.f, av.y + 64.f}, small, switchu::ui::readableOn(c, *m_theme).withAlpha(a), 0.78f);
        px += pw + 8.f;
    };
    std::string label, value;
    if (mine) {
        pill(i18n.tr("social.your_profile", "Your profile"), switchu::ui::accentText(*m_theme));
        label = i18n.tr("social.friend_code", "Friend code");
        value = m_friendCode.empty() ? i18n.tr("social.unknown", "Not known") : m_friendCode;
    } else {
        pill(f->data.status == 2 ? i18n.tr("social.playing", "Playing online")
             : f->data.status == 1 ? i18n.tr("social.online", "Online") : i18n.tr("social.offline", "Offline"),
             statusColor(f->data, 1.f));
        if (f->data.favourite) pill(i18n.tr("social.best_friend", "Best friend"), kGold);
        if (f->data.status != 0) {
            label = i18n.tr("social.now", "Right now");
            value = f->data.status == 2 ? i18n.tr("social.now_playing", "Online and playing a game")
                                        : i18n.tr("social.now_online", "Online on their console");
        } else {
            label = i18n.tr("social.last_online", "Last online");
            const std::string date = f->data.lastOnline > 0 ? dateOf(f->data.lastOnline) : std::string();
            value = f->data.lastOnline <= 0 ? i18n.tr("social.unknown", "Not known")
                  : date.empty() ? ago(f->data.lastOnline) : date + "  (" + ago(f->data.lastOnline) + ")";
        }
    }
    float y = av.bottom() + 16.f;
    ren.drawText(label, {x, y}, small, muted, 0.76f);
    ren.drawText(fit(m_font, value, r.width - 52.f, 0.8f), {x, y + 22.f}, m_font, text, 0.8f);
    y += 64.f;
    drawHistory(ren, {r.x + 12.f, y, r.width - 24.f, r.bottom() - 12.f - y}, a);
}

void SocialScreen::drawAddFriend(nxui::Renderer& ren, const nxui::Rect& r, float a) {
    auto& i18n = nxui::I18n::instance();
    nxui::Font* small = m_smallFont ? m_smallFont : m_font;
    const nxui::Color text = m_theme->textPrimary.withAlpha(a);
    const float x = r.x + 30.f, w = r.width - 60.f;
    // Words onto lines that fit.
    const auto para = [&](const std::string& body, float y, nxui::Font* font, float scale, const nxui::Color& c) {
        std::string line;
        std::size_t i = 0;
        while (i <= body.size()) {
            const std::size_t sp = body.find(' ', i);
            const std::string word = body.substr(i, sp == std::string::npos ? std::string::npos : sp - i);
            const std::string next = line.empty() ? word : line + " " + word;
            if (!line.empty() && font->measure(next).x * scale > w) {
                ren.drawText(line, {x, y}, font, c, scale);
                y += 32.f;
                line = word;
            } else {
                line = next;
            }
            if (sp == std::string::npos) break;
            i = sp + 1;
        }
        if (!line.empty()) ren.drawText(fit(font, line, w, scale), {x, y}, font, c, scale);
        return y + 32.f;
    };
    if (m_add == Add::Found || m_add == Add::Sending) {
        const nxui::Rect av{x, r.y + 30.f, 120.f, 120.f};
        drawAvatar(ren, nullptr, m_addName, av, a);
        const float tx = av.right() + 24.f;
        ren.drawText(fit(m_font, m_addName, r.right() - 30.f - tx, 1.1f), {tx, av.y + 26.f}, m_font, text, 1.1f);
        ren.drawText(m_addCode, {tx, av.y + 72.f}, small, m_theme->textSecondary.withAlpha(a), 0.8f);
        const float y = para(m_add == Add::Found
                                 ? i18n.tr("social.send_to", "Send a friend request to") + " " + m_addName + "?"
                                 : i18n.tr("social.sending", "Sending your friend request..."),
                             av.bottom() + 36.f, m_font, 0.86f, text);
        if (m_add == Add::Found)
            ren.drawText(i18n.tr("social.send_hint", "A  Send request      B  Cancel"), {x, y + 10.f}, m_font,
                         switchu::ui::accentText(*m_theme).withAlpha(a), 0.86f);
        return;
    }
    std::string body;
    if (m_add == Add::Looking) {
        body = i18n.tr("social.looking_up", "Looking up") + " " + m_addCode + "...";
    } else if (m_add == Add::Sent) {
        body = i18n.tr("social.sent", "Friend request sent to") + " " + m_addName + ". "
             + i18n.tr("social.sent_more", "They'll show up in your friends once they accept.");
    } else if (m_addRc == MAKERESULT(Module_Libnx, LibnxError_BadInput)) {
        body = i18n.tr("social.bad_code", "That isn't a friend code. Friend codes have 12 numbers, like SW-1234-5678-9012.");
    } else if (m_addRc == MAKERESULT(Module_Libnx, LibnxError_NotFound)) {
        body = i18n.tr("social.no_such_code", "Nobody has that friend code.");
    } else {
        char code[32];
        std::snprintf(code, sizeof(code), "  (%04u-%04u)", 2000 + R_MODULE(m_addRc), R_DESCRIPTION(m_addRc));
        body = i18n.tr("social.add_failed", "That didn't work. Check the code and that the console is online.") + code;
    }
    ren.drawText(i18n.tr("social.add_title", "Add friend"), {x, r.y + 30.f}, m_font, text, 1.1f);
    const float y = para(body, r.y + 92.f, m_font, 0.82f, text);
    if (m_add == Add::Sent || m_add == Add::Failed)
        ren.drawText(i18n.tr("social.ok_hint", "A  OK"), {x, y + 10.f}, m_font, switchu::ui::accentText(*m_theme).withAlpha(a), 0.86f);
}

void SocialScreen::drawHistory(nxui::Renderer& ren, const nxui::Rect& r, float a) {
    auto& i18n = nxui::I18n::instance();
    nxui::Font* small = m_smallFont ? m_smallFont : m_font;
    const bool mine = m_sel == 0;
    const nxui::Color text = m_theme->textPrimary.withAlpha(a);
    const nxui::Color muted = m_theme->textSecondary.withAlpha(a);
    const auto it = m_histories.find(keyOf(m_sel));
    const History* h = it == m_histories.end() ? nullptr : &it->second;

    std::string head = mine ? i18n.tr("social.play_history", "Play history")
                            : i18n.tr("social.play_activity", "Play activity");
    if (h && !h->records.empty()) {
        std::uint64_t total = 0;
        for (const auto& rec : h->records) total += rec.minutes;
        head += "  \xC2\xB7  " + std::to_string(h->records.size()) + " "
              + nxui::I18n::instance().tr("profile.games", "games");
        if (total > 0) head += "  \xC2\xB7  " + hoursText(total);
    }
    ren.drawText(fit(small, head, r.width - 28.f, 0.8f), {r.x + 14.f, r.y}, small, muted, 0.8f);
    const nxui::Rect box{r.x, r.y + 32.f, r.width, r.height - 32.f};
    m_historyRows = std::max(1, static_cast<int>(box.height / kHistRowH));

    if (!h) {
        ren.drawText(i18n.tr("social.loading_history", "Loading..."), {box.x + 14.f, box.y + 8.f}, small, muted, 0.82f);
        return;
    }
    if (h->records.empty()) {
        const std::string msg = mine
            ? i18n.tr("social.no_history", "No games played on this profile yet.")
            : i18n.tr("social.no_activity", "Nothing to show. They may keep their play activity private.");
        ren.drawText(fit(small, msg, box.width - 28.f, 0.8f), {box.x + 14.f, box.y + 8.f}, small, muted, 0.8f);
        return;
    }
    ren.pushClipRect(box);
    for (std::size_t i = static_cast<std::size_t>(m_historyTop); i < h->records.size(); ++i) {
        const float y = box.y + (static_cast<float>(i) - m_historyTop) * kHistRowH;
        if (y > box.bottom()) break;
        const PlayRecord& rec = h->records[i];
        const nxui::Rect row{box.x, y + 2.f, box.width, kHistRowH - 4.f};
        if (m_inHistory && static_cast<int>(i) == m_historySel) { // the selector, as in the list
            ren.drawRoundedRect(row, m_theme->cursorNormal.withAlpha(0.16f * a), 12.f);
            ren.drawRoundedRectOutline(row, m_theme->cursorNormal.withAlpha(0.9f * a), 12.f, 2.5f);
        } else if (i % 2 == 0) {
            ren.drawRoundedRect(row, m_theme->textPrimary.withAlpha(0.035f * a), 12.f);
        }
        const nxui::Rect ic{row.x + 8.f, row.y + (row.height - 44.f) * 0.5f, 44.f, 44.f};
        const nxui::Texture* tex = titleIcon(rec.titleId);
        if (tex) ren.drawTextureRounded(tex, ic, 8.f, nxui::Color::white().withAlpha(a));
        else ren.drawRoundedRect(ic, m_theme->textPrimary.withAlpha(0.1f * a), 8.f);

        const std::string when = rec.lastPlayed > 0 ? ago(rec.lastPlayed) : std::string();
        const float whenW = when.empty() ? 0.f : small->measure(when).x * 0.68f + 12.f;
        const float tx = ic.right() + 12.f;
        const std::string name = titleName(rec.titleId);
        ren.drawText(fit(m_font, name, row.right() - tx - whenW - 8.f, 0.72f), {tx, row.y + 4.f}, m_font, text, 0.72f);
        std::string sub = rec.haveTime ? hoursText(rec.minutes) : std::string();
        if (rec.launches > 0) {
            char buf[64];
            std::snprintf(buf, sizeof(buf), i18n.tr("social.launches", "Played %u times").c_str(),
                          static_cast<unsigned>(rec.launches));
            sub += (sub.empty() ? "" : "  \xC2\xB7  ") + std::string(buf);
        }
        ren.drawText(fit(small, sub, row.right() - tx - 8.f, 0.66f), {tx, row.y + 32.f}, small, muted, 0.66f);
        if (!when.empty())
            ren.drawText(when, {row.right() - 8.f - small->measure(when).x * 0.68f, row.y + 8.f}, small, muted, 0.68f);
    }
    ren.popClipRect();
}
