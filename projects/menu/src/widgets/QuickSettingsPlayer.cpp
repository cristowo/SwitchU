// The music player: CardsNX's layout (record, song, buttons, volume, list,
// bars) in Quick Settings' colours, cursor and icons. It is a mode of Quick
// Settings so it shares its input, focus and music callbacks; the music icon
// in the top bar opens it.
#include "QuickSettingsOverlay.hpp"
#include "MaterialIcon.hpp"

#include <nxui/core/I18n.hpp>
#include <nxui/core/Renderer.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {

constexpr float kCardW = 1060.f;
constexpr float kCardH = 628.f;
constexpr float kRecordR = 122.f;
constexpr float kLabelR = 56.f;
constexpr float kInfoX = 360.f, kInfoW = 340.f; // from the card's left
constexpr float kListX = 742.f, kListW = 290.f, kListTop = 120.f, kListBottom = 430.f;
constexpr float kRowH = 46.f;
constexpr int kBands = 32;
constexpr QuickSettingsOverlay::MusicControl kButtons[5] = {
    QuickSettingsOverlay::MusicControl::Shuffle, QuickSettingsOverlay::MusicControl::Prev,
    QuickSettingsOverlay::MusicControl::PlayPause, QuickSettingsOverlay::MusicControl::Next,
    QuickSettingsOverlay::MusicControl::Repeat};

float easeOut(float t) { return 1.f - (1.f - t) * (1.f - t) * (1.f - t); }

std::string clock(float seconds) {
    const int total = std::max(0, static_cast<int>(seconds + 0.5f));
    char text[16];
    std::snprintf(text, sizeof(text), "%d:%02d", total / 60, total % 60);
    return text;
}

// Cut to a width at whole UTF-8 characters, with "...".
std::string fit(nxui::Font* font, const std::string& text, float width, float scale) {
    if (!font || font->measure(text).x * scale <= width) return text;
    std::string out = text;
    while (!out.empty() && font->measure(out + "...").x * scale > width) {
        while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80)
            out.pop_back();
        if (!out.empty()) out.pop_back();
    }
    return out + "...";
}

// Text whose middle sits at y.
void textMid(nxui::Renderer& ren, nxui::Font* font, const std::string& text, float x, float y,
             const nxui::Color& color, float scale) {
    if (!font || text.empty()) return;
    ren.drawText(text, {x, y - font->measure("Ag").y * scale * 0.5f}, font, color, scale);
}

} // namespace

void QuickSettingsOverlay::drawLoadingComet(nxui::Renderer& ren, nxui::Vec2 c, float r, float angle,
                                            nxui::Color color) {
    constexpr int kDots = 12;
    for (int i = 0; i < kDots; ++i) {
        const float t = static_cast<float>(i) / (kDots - 1); // tail -> head
        const float th = angle - (1.f - t) * 2.4f;
        ren.drawCircle({c.x + std::cos(th) * r, c.y + std::sin(th) * r}, 2.f + 3.f * t,
                       color.withAlpha(color.a * (0.15f + 0.85f * t)), 16);
    }
}

void QuickSettingsOverlay::showPlayer() {
    m_player = true;
    m_playerDrag = PlayerDrag::None;
    m_playerZone = PlayerButtons;
    m_playerCol = 2;
    m_playerRow = std::max(0, m_music.currentIndex);
    m_playerScroll = 0.f;
    m_playerManualScroll = false;
    m_playerDrag = PlayerDrag::None;
    playerCursor(0.f);
}

nxui::Rect QuickSettingsOverlay::playerCard() const {
    // ponytail: landscape layout; portrait gets the same card, narrower.
    const float w = std::min(kCardW, m_canvasW - 40.f);
    const float h = std::min(kCardH, m_canvasH - 40.f);
    const float rise = (1.f - easeOut(m_animProgress)) * 24.f;
    return {(m_canvasW - w) * 0.5f, (m_canvasH - h) * 0.5f + rise, w, h};
}

nxui::Rect QuickSettingsOverlay::playerButtonRect(int col) const {
    const nxui::Rect card = playerCard();
    const float d = col == 2 ? 66.f : 48.f;
    const float cx = card.x + kInfoX + 34.f + 68.f * static_cast<float>(col);
    const float cy = card.y + 284.f;
    return {cx - d * 0.5f, cy - d * 0.5f, d, d};
}

nxui::Rect QuickSettingsOverlay::playerProgressRect() const {
    const nxui::Rect card = playerCard();
    return {card.x + kInfoX, card.y + 206.f, kInfoW, 6.f};
}

nxui::Rect QuickSettingsOverlay::playerVolumeRect() const {
    const nxui::Rect card = playerCard();
    return {card.x + kInfoX + 44.f, card.y + 356.f, kInfoW - 110.f, 8.f};
}

nxui::Rect QuickSettingsOverlay::playerListRect() const {
    const nxui::Rect card = playerCard();
    return {card.x + kListX, card.y + kListTop, kListW, kListBottom - kListTop};
}

nxui::Rect QuickSettingsOverlay::playerRowRect(int row) const {
    const nxui::Rect list = playerListRect();
    return {list.x, list.y + static_cast<float>(row) * kRowH - m_playerScroll, list.width, kRowH - 6.f};
}

nxui::Rect QuickSettingsOverlay::playerSourceRect(int segment) const {
    const nxui::Rect card = playerCard();
    const nxui::Rect whole{card.x + card.width - 32.f - 300.f, card.y + 28.f, 300.f, 36.f};
    if (segment < 0) return whole;
    const float third = whole.width / 3.f;
    return {whole.x + third * static_cast<float>(segment), whole.y, third, whole.height};
}

void QuickSettingsOverlay::playerCursor(float duration) {
    m_cursor.setVisible(true);
    switch (m_playerZone) {
        case PlayerButtons: {
            const nxui::Rect b = playerButtonRect(m_playerCol);
            m_cursor.moveTo({b.x - 5.f, b.y - 5.f, b.width + 10.f, b.height + 10.f},
                            b.width * 0.5f + 5.f, duration);
            return;
        }
        case PlayerVolume:
        case PlayerProgress: {
            const nxui::Rect bar = m_playerZone == PlayerVolume ? playerVolumeRect() : playerProgressRect();
            m_cursor.moveTo({bar.x - 12.f, bar.y - 14.f, bar.width + 24.f, bar.height + 28.f},
                            (bar.height + 28.f) * 0.5f, duration);
            return;
        }
        case PlayerList:
            m_cursor.moveTo(playerRowRect(m_playerRow), 12.f, duration);
            return;
        case PlayerSource:
            m_cursor.moveTo(playerSourceRect(m_music.source), 18.f, duration);
            return;
    }
}

void QuickSettingsOverlay::playerSetSource(int source) {
    if (source < 0 || source > 2 || source == m_music.source) return;
    setMusicSource(source);
    m_playerRow = std::max(0, m_music.currentIndex);
    m_playerScroll = 0.f;
    m_playerManualScroll = false;
    playerCursor(0.15f);
}

void QuickSettingsOverlay::playerNavigate(int dx, int dy) {
    const int rows = static_cast<int>(m_music.playlistTitles.size());
    const int before = m_playerZone * 1000 + m_playerCol * 100 + m_playerRow;
    switch (m_playerZone) {
        case PlayerButtons:
            if (dx > 0 && m_playerCol == 4 && rows > 0) {
                m_playerZone = PlayerList;
                m_playerRow = std::clamp(m_playerRow, 0, rows - 1);
                m_playerManualScroll = false;
            } else if (dx != 0) {
                m_playerCol = std::clamp(m_playerCol + dx, 0, 4);
            } else if (dy < 0) {
                m_playerZone = m_music.durationSeconds > 0.05f ? PlayerProgress : PlayerSource;
            } else {
                m_playerZone = PlayerVolume;
            }
            break;
        case PlayerVolume:
            if (dx != 0) {
                adjustSlider(ItemIndex::BgmVolume, 0.05f * static_cast<float>(dx));
                return; // (its own sound)
            }
            if (dy < 0) m_playerZone = PlayerButtons;
            break;
        case PlayerList:
            if (dx < 0) {
                m_playerZone = PlayerButtons;
                m_playerCol = 4;
            } else if (dy != 0 && rows > 0) {
                m_playerRow = std::clamp(m_playerRow + dy, 0, rows - 1);
                m_playerManualScroll = false;
            }
            break;
        case PlayerProgress:
            if (dx != 0) {
                const float to = std::clamp(m_music.positionSeconds + 10.f * static_cast<float>(dx),
                                            0.f, m_music.durationSeconds);
                m_music.positionSeconds = to;
                if (m_callbacks.onMusicSeek) m_callbacks.onMusicSeek(to);
                if (m_callbacks.onNavigateSfx) m_callbacks.onNavigateSfx();
                return;
            }
            m_playerZone = dy < 0 ? PlayerSource : PlayerButtons;
            break;
        case PlayerSource:
            if (dx != 0) {
                playerSetSource(m_music.source + dx);
                return;
            }
            if (dy > 0)
                m_playerZone = m_music.durationSeconds > 0.05f ? PlayerProgress : PlayerButtons;
            break;
    }
    if (m_playerZone * 1000 + m_playerCol * 100 + m_playerRow != before && m_callbacks.onNavigateSfx)
        m_callbacks.onNavigateSfx();
    playerCursor(0.15f);
}

void QuickSettingsOverlay::playerActivate() {
    switch (m_playerZone) {
        case PlayerButtons:
            m_nowPlayingFocused = false;
            m_selectedMusicControl = kButtons[m_playerCol];
            activateMusicControl();
            return;
        case PlayerList:
            if (m_playerRow < 0 || m_playerRow >= static_cast<int>(m_music.playlistTitles.size()))
                return;
            if (m_callbacks.onMusicSelectTrack) m_callbacks.onMusicSelectTrack(m_playerRow);
            if (m_callbacks.onActivateSfx) m_callbacks.onActivateSfx();
            syncMusicFromCallbacks();
            return;
        case PlayerSource:
            playerSetSource((m_music.source + 1) % 3);
            return;
        default:
            return;
    }
}

void QuickSettingsOverlay::playerUpdate(float dt) {
    if (m_music.playing) m_playerSpin = std::fmod(m_playerSpin + dt * 1.9f, 6.2831853f);
    m_playerLoad += ((m_music.loading ? 1.f : 0.f) - m_playerLoad) * std::min(1.f, dt * 8.f);
    m_playerPulse += dt;
    float bass = 0.f;
    if (const float* bars = m_callbacks.onMusicBars ? m_callbacks.onMusicBars() : nullptr)
        for (int i = 0; i < 8; ++i) bass += bars[i] / 8.f;
    m_playerBass += (bass - m_playerBass) * std::min(1.f, dt * 15.f);

    // The list follows the cursor, unless a finger moved it.
    const int rows = static_cast<int>(m_music.playlistTitles.size());
    const float listH = kListBottom - kListTop;
    const float maxScroll = std::max(0.f, rows * kRowH - listH);
    if (!m_playerManualScroll) {
        const float want = std::clamp(m_playerRow * kRowH - listH * 0.5f + kRowH * 0.5f, 0.f, maxScroll);
        m_playerScroll += (want - m_playerScroll) * std::min(1.f, dt * 15.f);
    }
    m_playerScroll = std::clamp(m_playerScroll, 0.f, maxScroll);
    if (m_playerZone == PlayerList) playerCursor(0.f);
}

void QuickSettingsOverlay::playerTouch(nxui::Input& input) {
    const float x = input.touchX(), y = input.touchY();
    const auto setVolume = [this](float tx) {
        const nxui::Rect vol = playerVolumeRect();
        m_bgmVolume = std::clamp((tx - vol.x) / vol.width, 0.f, 1.f);
        m_music.volume = m_bgmVolume;
        if (m_callbacks.onBgmVolumeChanged) m_callbacks.onBgmVolumeChanged(m_bgmVolume);
    };
    const auto padded = [](nxui::Rect r) { return nxui::Rect{r.x - 10.f, r.y - 16.f, r.width + 20.f, r.height + 32.f}; };
    // A drag whose release was missed (the keyboard took it) must not seek on the next tap.
    if (!input.touchDown() && !input.isTouching() && !input.touchUp()) m_playerDrag = PlayerDrag::None;

    if (input.touchDown()) {
        if (!playerCard().contains(x, y)) {
            if (m_callbacks.onClose) m_callbacks.onClose(); else hide();
            return;
        }
        for (int segment = 0; segment < 3; ++segment)
            if (playerSourceRect(segment).contains(x, y)) {
                m_playerZone = PlayerSource;
                playerSetSource(segment);
                playerCursor(0.15f);
                return;
            }
        for (int col = 0; col < 5; ++col)
            if (playerButtonRect(col).contains(x, y)) {
                m_playerZone = PlayerButtons;
                m_playerCol = col;
                playerActivate();
                return;
            }
        if (padded(playerProgressRect()).contains(x, y) && m_music.durationSeconds > 0.05f) {
            m_playerZone = PlayerProgress;
            m_playerDrag = PlayerDrag::Seek;
            seekFromProgressX(x, playerProgressRect());
            playerCursor(0.15f);
            return;
        }
        if (padded(playerVolumeRect()).contains(x, y)) {
            m_playerZone = PlayerVolume;
            m_playerDrag = PlayerDrag::Volume;
            setVolume(x);
            playerCursor(0.15f);
            return;
        }
        if (playerListRect().contains(x, y)) {
            m_playerDrag = PlayerDrag::List;
            m_playerDragScroll = m_playerScroll;
        }
        return;
    }

    if (input.isTouching()) {
        if (m_playerDrag == PlayerDrag::Seek) seekFromProgressX(x, playerProgressRect());
        else if (m_playerDrag == PlayerDrag::Volume) setVolume(x);
        else if (m_playerDrag == PlayerDrag::List && std::fabs(input.touchDeltaY()) > 12.f) {
            m_playerManualScroll = true;
            m_playerScroll = m_playerDragScroll - input.touchDeltaY();
        }
    }

    if (input.touchUp()) {
        // A tap on the list (not a drag): that row.
        if (m_playerDrag == PlayerDrag::List && std::fabs(input.touchDeltaY()) <= 12.f) {
            const nxui::Rect list = playerListRect();
            const int row = static_cast<int>((input.touchStartY() - list.y + m_playerScroll) / kRowH);
            if (row >= 0 && row < static_cast<int>(m_music.playlistTitles.size())) {
                m_playerZone = PlayerList;
                m_playerRow = row;
                playerActivate();
                playerCursor(0.15f);
            }
        }
        m_playerDrag = PlayerDrag::None;
    }
}

void QuickSettingsOverlay::renderPlayer(nxui::Renderer& ren) {
    auto& i18n = nxui::I18n::instance();
    const float a = easeOut(m_animProgress);
    const bool light = m_theme && m_theme->mode == nxui::ThemeMode::Light;
    const nxui::Color ink = m_theme ? m_theme->textPrimary.withAlpha(a) : nxui::Color(0.96f, 0.97f, 0.99f, a);
    const nxui::Color quiet = m_theme ? m_theme->textSecondary.withAlpha(0.85f * a)
                                      : nxui::Color(0.70f, 0.73f, 0.80f, 0.85f * a);
    const nxui::Color accent = m_theme ? m_theme->cursorNormal : nxui::Color(0.38f, 0.62f, 1.f, 1.f);
    const nxui::Color border = m_theme ? m_theme->panelBorder.withAlpha(m_theme->panelBorder.a * a)
                                       : nxui::Color(1.f, 1.f, 1.f, 0.14f * a);
    const nxui::Color tile = m_theme
        ? (light ? nxui::Color::white().withAlpha(0.86f * a) : m_theme->panelHighlight.withAlpha(0.10f * a))
        : nxui::Color(1.f, 1.f, 1.f, 0.07f * a);
    const nxui::Color track = light ? nxui::Color(0.f, 0.f, 0.f, 0.12f * a) : nxui::Color(1.f, 1.f, 1.f, 0.16f * a);
    const auto hue = [&](float alpha) { return accent.withAlpha(alpha); };

    // Dim the HOME behind, then the card.
    const float sw = ren.layoutWidth() > 1.f ? ren.layoutWidth() : m_canvasW;
    const float sh = ren.layoutHeight() > 1.f ? ren.layoutHeight() : m_canvasH;
    ren.drawRect({0.f, 0.f, sw, sh}, nxui::Color(0.f, 0.f, 0.f, (light ? 0.28f : 0.45f) * a));
    const nxui::Rect card = playerCard();
    const float radius = std::max(24.f, m_theme ? m_theme->panelCornerRadius : 18.f);
    ren.drawRoundedRect({card.x + 4.f, card.y + 8.f, card.width, card.height},
                        nxui::Color(0.f, 0.f, 0.f, 0.25f * a), radius);
    ren.drawRoundedRect(card, m_theme ? m_theme->panelBase.withAlpha((light ? 0.97f : 0.95f) * a)
                                      : nxui::Color(0.12f, 0.13f, 0.16f, 0.95f * a), radius);
    ren.drawRoundedRectOutline(card, border, radius, 1.2f);

    // The header: the note, "Music", the source.
    switchu::material::drawCentered(ren, m_iconFont, 0xE405, {card.x + 46.f, card.y + 46.f}, ink, 30.f);
    textMid(ren, m_font ? m_font : m_smallFont, i18n.tr("music.title", "Music"),
            card.x + 72.f, card.y + 46.f, ink, 0.9f);
    {
        const nxui::Rect whole = playerSourceRect(-1);
        ren.drawRoundedRect(whole, tile, whole.height * 0.5f);
        ren.drawRoundedRectOutline(whole, border, whole.height * 0.5f, 1.f);
        const nxui::Rect active = playerSourceRect(m_music.source).shrunk(3.f);
        ren.drawRoundedRect(active, hue(0.30f * a), active.height * 0.5f);
        const std::string labels[3] = {
            i18n.tr("quicksettings.source_local", "Songs"),
            i18n.tr("quicksettings.source_spotify", "Spotify"),
            i18n.tr("quicksettings.source_youtube", "YouTube"),
        };
        for (int segment = 0; segment < 3; ++segment) {
            const nxui::Rect r = playerSourceRect(segment);
            const std::string text = fit(m_smallFont, labels[segment], r.width - 12.f, 0.7f);
            const float w = m_smallFont ? m_smallFont->measure(text).x * 0.7f : 0.f;
            textMid(ren, m_smallFont, text, r.x + (r.width - w) * 0.5f, r.y + r.height * 0.5f,
                    segment == m_music.source ? ink : quiet, 0.7f);
        }
        textMid(ren, m_smallFont, "L / R", whole.x - 14.f - (m_smallFont ? m_smallFont->measure("L / R").x * 0.62f : 0.f),
                whole.y + whole.height * 0.5f, quiet, 0.62f);
    }

    // The record: it turns while the music plays, its glow beats with the bass.
    refreshCoverTexture(ren);
    const nxui::Vec2 c{card.x + 190.f, card.y + 216.f};
    ren.drawCircle(c, kRecordR + 10.f + 26.f * m_playerBass, hue((0.10f + 0.22f * m_playerBass) * a), 64);
    ren.drawCircle(c, kRecordR + 4.f, nxui::Color(1.f, 1.f, 1.f, 0.10f * a), 64);
    ren.drawCircle(c, kRecordR, nxui::Color(0.03f, 0.03f, 0.05f, 0.96f * a), 64);
    for (float g = kRecordR - 8.f; g > kLabelR + 3.f; g -= 9.f) // its grooves
        ren.drawRoundedRectOutline({c.x - g, c.y - g, g * 2.f, g * 2.f},
                                   nxui::Color(1.f, 1.f, 1.f, 0.05f * a), g, 1.f);
    for (int k = 0; k < 2; ++k) { // light on it, turning
        const float th = m_playerSpin + 3.14159265f * static_cast<float>(k);
        const float r = kRecordR - 6.f;
        ren.drawTriangle(c, {c.x + std::cos(th - 0.28f) * r, c.y + std::sin(th - 0.28f) * r},
                         {c.x + std::cos(th + 0.28f) * r, c.y + std::sin(th + 0.28f) * r},
                         nxui::Color(1.f, 1.f, 1.f, 0.07f * a));
    }
    ren.drawCircle(c, kLabelR, hue(a), 48);
    // No picture (yet): a blank sleeve in the theme's own grey, not a tinted one.
    const nxui::Color blank = light ? nxui::Color(0.86f, 0.87f, 0.89f, 1.f) : nxui::Color(0.17f, 0.18f, 0.20f, 1.f);
    const nxui::Color blankInk = light ? nxui::Color(0.45f, 0.47f, 0.52f, 1.f) : nxui::Color(0.78f, 0.80f, 0.84f, 1.f);
    if (m_coverTex.valid()) {
        ren.drawTextureCircle(&m_coverTex, c, kLabelR - 1.f, m_playerSpin, nxui::Color(1.f, 1.f, 1.f, a));
    } else {
        ren.drawCircle(c, kLabelR - 6.f, blank.withAlpha(a), 48);
        ren.drawCircle({c.x + std::cos(m_playerSpin) * 40.f, c.y + std::sin(m_playerSpin) * 40.f}, 5.f,
                       blankInk.withAlpha(0.6f * a), 16);
        switchu::material::drawCentered(ren, m_iconFont, 0xE405, c, blankInk.withAlpha(a), 46.f);
    }
    ren.drawCircle(c, 4.f, nxui::Color(0.03f, 0.03f, 0.05f, a), 16);
    // A song change (any source): dots turn round the record until it plays.
    if (m_playerLoad > 0.01f)
        drawLoadingComet(ren, c, kRecordR + 24.f, m_playerPulse * 6.f, hue(a * m_playerLoad));

    // The song.
    nxui::Font* big = m_font ? m_font : m_smallFont;
    const std::string title = m_music.title.empty() ? m_music.nowPlaying : m_music.title;
    if (big) {
        const float scale = std::clamp(kInfoW / std::max(1.f, big->measure(title).x), 0.7f, 0.95f);
        ren.drawText(fit(big, title, kInfoW, scale), {card.x + kInfoX, card.y + 104.f}, big, ink, scale);
    }
    if (m_smallFont)
        ren.drawText(fit(m_smallFont, m_music.subtitle, kInfoW, 0.8f), {card.x + kInfoX, card.y + 150.f},
                     m_smallFont, quiet, 0.8f);
    const nxui::Rect bar = playerProgressRect();
    const float length = m_music.durationSeconds;
    const float done = length > 0.05f ? std::clamp(m_music.positionSeconds / length, 0.f, 1.f) : 0.f;
    ren.drawRoundedRect(bar, track, 3.f);
    ren.drawRoundedRect({bar.x, bar.y, bar.width * done, bar.height}, hue(a), 3.f);
    if (length > 0.05f) ren.drawCircle({bar.x + bar.width * done, bar.y + 3.f}, 7.f, ink, 20);
    textMid(ren, m_smallFont, clock(m_music.positionSeconds), bar.x, card.y + 232.f, quiet, 0.66f);
    const std::string total = length > 0.05f ? clock(length) : std::string("-:--");
    textMid(ren, m_smallFont, total, bar.x + bar.width - (m_smallFont ? m_smallFont->measure(total).x * 0.66f : 0.f),
            card.y + 232.f, quiet, 0.66f);

    // Its buttons: Quick Settings' icons, the middle one filled.
    for (int col = 0; col < 5; ++col) {
        const nxui::Rect b = playerButtonRect(col);
        const nxui::Vec2 centre{b.x + b.width * 0.5f, b.y + b.height * 0.5f};
        const bool on = (col == 0 && m_music.shuffle) || (col == 4 && m_music.repeat != MusicRepeatMode::Off);
        ren.drawCircle(centre, b.width * 0.5f, col == 2 ? hue(a) : on ? hue(0.35f * a) : tile, 40);
        const nxui::Color glyph = col == 2 ? (light ? nxui::Color(1.f, 1.f, 1.f, a) : nxui::Color(0.04f, 0.05f, 0.07f, a)) : ink;
        drawMusicControlIcon(ren, kButtons[col], m_music, b.shrunk(col == 2 ? 10.f : 6.f), glyph);
        if (col == 4 && m_music.repeat == MusicRepeatMode::One)
            textMid(ren, m_smallFont, "1", b.x + b.width - 12.f, b.y + 12.f, hue(a), 0.55f);
    }

    // The volume.
    const nxui::Rect vol = playerVolumeRect();
    switchu::material::drawCentered(ren, m_iconFont, m_bgmVolume > 0.001f ? 0xE050 : 0xE04F,
                                    {card.x + kInfoX + 14.f, vol.y + 4.f}, ink, 24.f);
    ren.drawRoundedRect(vol, track, 4.f);
    ren.drawRoundedRect({vol.x, vol.y, vol.width * m_bgmVolume, vol.height}, hue(a), 4.f);
    ren.drawCircle({vol.x + vol.width * m_bgmVolume, vol.y + 4.f}, m_playerZone == PlayerVolume ? 11.f : 9.f, ink, 24);
    textMid(ren, m_smallFont, std::to_string(static_cast<int>(m_bgmVolume * 100.f + 0.5f)) + "%",
            vol.x + vol.width + 18.f, vol.y + 4.f, quiet, 0.7f);

    // The list beside it: the songs, or the streaming source's pages.
    const float* bars = m_callbacks.onMusicBars ? m_callbacks.onMusicBars() : nullptr;
    const nxui::Rect list = playerListRect();
    ren.drawRect({list.x - 22.f, card.y + 84.f, 1.f, kListBottom - 84.f}, border);
    switchu::material::drawCentered(ren, m_iconFont, 0xE03D, {list.x + 10.f, card.y + 96.f}, quiet, 22.f);
    const std::string heading = m_music.playlistHeader.empty()
        ? i18n.tr("quicksettings.playlist", "Playlist") : m_music.playlistHeader;
    textMid(ren, m_smallFont, fit(m_smallFont, heading, list.width - 120.f, 0.78f), list.x + 30.f,
            card.y + 96.f, ink, 0.78f);
    if (m_music.spotify) {
        const std::string search = i18n.tr("music.search_hint", "X Search");
        textMid(ren, m_smallFont, search, list.x + list.width - (m_smallFont ? m_smallFont->measure(search).x * 0.66f : 0.f),
                card.y + 96.f, hue(a), 0.66f);
    }
    const int rows = static_cast<int>(m_music.playlistTitles.size());
    if (rows == 0)
        textMid(ren, m_smallFont, fit(m_smallFont, m_music.spotify ? m_music.nowPlaying
                                          : i18n.tr("quicksettings.playlist_empty", "No tracks"), list.width, 0.7f),
                list.x + 8.f, list.y + 20.f, quiet, 0.7f);
    ren.pushClipRect({list.x - 6.f, list.y, list.width + 12.f, list.height});
    for (int i = 0; i < rows; ++i) {
        const nxui::Rect row = playerRowRect(i);
        if (row.y + row.height < list.y || row.y > list.bottom()) continue;
        const bool current = i == m_music.currentIndex;
        const bool chosen = m_playerZone == PlayerList && m_playerRow == i;
        if (current || chosen)
            ren.drawRoundedRect(row, light ? nxui::Color(0.f, 0.f, 0.f, (chosen ? 0.08f : 0.04f) * a)
                                           : nxui::Color(1.f, 1.f, 1.f, (chosen ? 0.12f : 0.06f) * a), 12.f);
        const float cy = row.y + row.height * 0.5f;
        textMid(ren, m_smallFont, std::to_string(i + 1), row.x + 8.f, cy, quiet.withAlpha(0.7f * a), 0.6f);
        textMid(ren, m_smallFont, fit(m_smallFont, m_music.playlistTitles[static_cast<std::size_t>(i)],
                                      row.width - (current ? 80.f : 50.f), 0.72f),
                row.x + 36.f, cy, current ? hue(a) : ink, 0.72f);
        if (current) // little bars that move with it
            for (int k = 0; k < 3; ++k) {
                const float level = bars && m_music.playing ? bars[4 + k * 9] : 0.15f;
                const float h = 6.f + 14.f * level;
                ren.drawRoundedRect({row.x + row.width - 34.f + k * 8.f, cy + 9.f - h, 5.f, h}, hue(a), 2.f);
            }
    }
    ren.popClipRect();

    // The music's bars, along the bottom (and their reflection).
    const float baseY = card.y + card.height - 44.f, left = card.x + 40.f;
    const float step = (card.width - 80.f) / kBands, bw = step - 6.f;
    for (int i = 0; i < kBands; ++i) {
        const float lv = bars ? std::clamp(bars[i], 0.f, 1.f) : 0.f;
        const float h = 4.f + 118.f * lv;
        const nxui::Rect b{left + i * step + 3.f, baseY - h, bw, h};
        const nxui::Color col = nxui::Color::lerp(accent, m_theme ? m_theme->textPrimary : nxui::Color::white(), lv * 0.45f);
        ren.drawRoundedRect(b, col.withAlpha((0.55f + 0.45f * lv) * a), std::min(bw * 0.5f, 5.f));
        ren.drawRoundedRect({b.x, baseY + 6.f, bw, h * 0.28f}, col.withAlpha(0.14f * a), std::min(bw * 0.5f, 4.f));
    }

    // The cursor last; on the list, only inside it.
    if (m_playerZone == PlayerList) ren.pushClipRect({list.x - 6.f, list.y - 4.f, list.width + 12.f, list.height + 8.f});
    if (m_active) m_cursor.render(ren);
    if (m_playerZone == PlayerList) ren.popClipRect();
}
