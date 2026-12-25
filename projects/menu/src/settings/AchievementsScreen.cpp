#include "AchievementsScreen.hpp"
#include "../widgets/MedalArt.hpp"

#include <nxui/core/I18n.hpp>
#include <nxui/core/Renderer.hpp>

namespace {
using namespace switchu::medals;

std::string tierName(Tier tier) {
    auto& i18n = nxui::I18n::instance();
    switch (tier) {
        case Tier::Gold: return i18n.tr("medals.gold", "Gold");
        case Tier::Silver: return i18n.tr("medals.silver", "Silver");
        case Tier::Bronze: break;
    }
    return i18n.tr("medals.bronze", "Bronze");
}

std::string unit(const Medal& medal) {
    return medal.counts == Counts::GamesPlayed
        ? " " + nxui::I18n::instance().tr("profile.games", "games")
        : std::string(" h");
}
} // namespace

AchievementsScreen::AchievementsScreen()
    : TabbedOverlayScreen(ScreenMode::FolderOptions) {}

void AchievementsScreen::setProfile(std::string name, std::shared_ptr<nxui::Texture> avatar,
                                    Summary summary,
                                    std::function<std::string(std::uint64_t)> gameName) {
    m_name = std::move(name);
    m_avatar = std::move(avatar);
    m_summary = std::move(summary);
    m_gameName = std::move(gameName);
    m_tabs.clear();
    warmup();
}

TabbedOverlayScreen::SettingItem AchievementsScreen::medalRow(const Medal& medal,
                                                             std::uint64_t progress) {
    auto& i18n = nxui::I18n::instance();
    const std::string key = std::string("medals.") + medal.key;
    SettingItem it;
    it.type = ItemType::Info;
    it.label = i18n.tr(key, medal.name) + "  (" + tierName(medal.tier) + ")";
    it.description = i18n.tr(key + "_desc", medal.about);
    it.infoText = progress >= medal.goal
        ? i18n.tr("medals.earned", "Earned")
        : std::to_string(progress) + " / " + std::to_string(medal.goal) + unit(medal);
    it.picture = switchu::medals::medalPicture(medal.tier, progress >= medal.goal);
    return it;
}

void AchievementsScreen::buildTabs() {
    auto& i18n = nxui::I18n::instance();
    m_tabs.clear();

    Tab overall;
    overall.name = i18n.tr("medals.tab_overall", "Medals");
    overall.glyph = TabGlyph::Medals;
    for (const auto& medal : kOverall)
        overall.items.push_back(medalRow(medal, m_summary.progress(medal)));
    m_tabs.push_back(std::move(overall));

    Tab games;
    games.name = i18n.tr("medals.tab_games", "Games");
    games.glyph = TabGlyph::Game;
    for (const auto& game : m_summary.games) {
        int earned = 0;
        const Medal* next = nullptr;
        Tier best = Tier::Bronze;
        for (const auto& medal : kPerGame) {
            if (hours(game.seconds) >= medal.goal) {
                ++earned;
                best = medal.tier;
            } else if (!next) {
                next = &medal;
            }
        }
        SettingItem it;
        it.type = ItemType::Info;
        it.label = m_gameName ? m_gameName(game.titleId) : std::string();
        it.infoText = std::to_string(hours(game.seconds)) + " h  \xC2\xB7  " + std::to_string(earned)
            + "/" + std::to_string(kPerGame.size());
        it.description = next
            ? i18n.tr("medals.next", "Next:") + " " + i18n.tr(std::string("medals.") + next->key, next->name)
                + " (" + std::to_string(next->goal) + " h)"
            : i18n.tr("medals.all_game", "Every medal of this game.");
        it.picture = switchu::medals::medalPicture(best, earned > 0);
        games.items.push_back(std::move(it));
    }
    if (games.items.empty()) {
        SettingItem it;
        it.type = ItemType::Info;
        it.label = i18n.tr("medals.no_games", "No play counted yet.");
        games.items.push_back(std::move(it));
    }
    m_tabs.push_back(std::move(games));
}

void AchievementsScreen::drawOverlayHeader(nxui::Renderer& ren, const nxui::Rect& panel,
                                           float opacity) {
    if (!m_theme || !m_font)
        return;
    auto& i18n = nxui::I18n::instance();
    const nxui::Rect avatar{panel.x + 30.f, panel.y + 24.f, 70.f, 70.f};
    if (m_avatar && m_avatar->valid())
        ren.drawTextureRounded(m_avatar.get(), avatar, 14.f, nxui::Color::white().withAlpha(opacity));
    const float textX = avatar.right() + 20.f;
    ren.drawText(m_name, {textX, panel.y + 26.f}, m_font,
                 m_theme->textPrimary.withAlpha(opacity), 1.f);
    if (m_smallFont) {
        const std::string line = i18n.tr("profile.level", "Level") + " "
            + std::to_string(m_summary.level()) + "  \xC2\xB7  "
            + std::to_string(m_summary.points) + " " + i18n.tr("medals.points", "points")
            + "  \xC2\xB7  " + std::to_string(m_summary.medals[2]) + " " + tierName(Tier::Gold)
            + ", " + std::to_string(m_summary.medals[1]) + " " + tierName(Tier::Silver)
            + ", " + std::to_string(m_summary.medals[0]) + " " + tierName(Tier::Bronze);
        ren.drawText(line, {textX, panel.y + 66.f}, m_smallFont,
                     m_theme->textSecondary.withAlpha(opacity), 0.82f);
    }
}
