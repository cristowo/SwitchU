#pragma once

#include <nxui/widgets/GlassWidget.hpp>
#include <nxui/core/Animation.hpp>
#include <nxui/core/Font.hpp>
#include <nxui/core/Input.hpp>
#include <nxui/core/Texture.hpp>
#include <nxui/Theme.hpp>
#include <switch.h>

#include "core/PlayMedals.hpp"

#include <array>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// One console account as shown on HOME.
struct HomeProfile {
    AccountUid uid{};
    std::string nickname;
    std::shared_ptr<nxui::Texture> avatar;
};

// HOME's avatar opens this: CardsNX's profile card. An account (picture,
// friend code, level and medals), its best medals (the shelf), its play, the
// console's accounts and four buttons that each open their own screen in
// HOME: Achievements, Add friend, Manage users and Social. The card and the
// buttons are about the account the ring is on; A there makes games start as
// it, and once more makes them ask. (The class keeps its old name: HOME
// wires it in many places.)
class ProfileCarouselScreen final : public nxui::GlassWidget {
public:
    using VoidCb = std::function<void()>;
    using StringCb = std::function<void(const std::string&)>;
    using LockCb = std::function<void(std::optional<AccountUid>)>;

    ProfileCarouselScreen();

    void setFont(nxui::Font* font) { m_font = font; }
    void setSmallFont(nxui::Font* font) { m_smallFont = font; }
    void setTheme(const nxui::Theme* theme) { m_theme = theme; }
    void setProfiles(std::vector<HomeProfile> profiles, bool addUserAvailable);
    void setLockedUid(std::optional<AccountUid> uid) { m_lockedUid = uid; }
    // Whose card this is (the locked profile, else the last player).
    void setHomeUser(std::function<std::optional<AccountUid>()> fn) { m_homeUser = std::move(fn); }
    // A profile's play: level, hours, medals (null while it is being counted).
    using Stats = std::shared_ptr<const switchu::medals::Summary>;
    void setStatsProvider(std::function<Stats(AccountUid)> fn) { m_stats = std::move(fn); }
    void setGameNames(std::function<std::string(std::uint64_t)> fn) { m_gameName = std::move(fn); }

    enum ProfileButton { kAchievements, kAddFriend, kManageUsers, kSocial, kButtonCount };
    void onProfileButton(std::function<void(AccountUid, int)> cb) { m_buttonCb = std::move(cb); }
    void onLockProfile(LockCb cb) { m_lockProfileCb = std::move(cb); }
    void onClosed(VoidCb cb) { m_closedCb = std::move(cb); }
    void onNavigateSfx(VoidCb cb) { m_navSfxCb = std::move(cb); }
    void onLockSfx(VoidCb cb) { m_lockSfxCb = std::move(cb); }
    void onCloseSfx(VoidCb cb) { m_closeSfxCb = std::move(cb); }
    void onAccessibilityAnnouncement(StringCb cb) { m_accessibilityCb = std::move(cb); }

    void show();
    void hide();
    bool isActive() const { return m_active || m_animatingOut; }
    bool isOpen() const { return m_active && !m_animatingOut; }
    // Logical canvas (1280×720 landscape, 720×1280 portrait).
    void setCanvasSize(float width, float height);
    bool onButtons() const { return m_row == 1; }
    bool onPlayingAccount() const; // games start as the one the ring is on
    // A short line under the accounts ("Games start as …"), a few seconds.
    void notice(std::string text);
    void handleTouch(nxui::Input& input);

    void update(float dt) override;
    void render(nxui::Renderer& ren) override;

private:
    struct ShelfMedal {
        std::string name, game;
        int tier = 0;
    };

    std::optional<AccountUid> you() const;     // who plays
    std::optional<AccountUid> focused() const; // the account the ring is on
    const HomeProfile* shownProfile() const;
    void updateShown(float dt);
    void updateCodes(float dt);
    nxui::Rect boxRect() const;
    nxui::Rect accountRect(int i) const;
    nxui::Rect buttonRect(int i) const;
    void setupActions();
    void move(int dx, int dy);
    void activateSelected();
    void focusAccount(int i);
    void pickAccount(int i);
    void pressButton(int i);
    void announce();
    void buildShelf();
    std::string codeText(const AccountUid& uid) const;
    void renderYou(nxui::Renderer& ren, const nxui::Rect& box, float a);

    void textMid(nxui::Renderer& ren, nxui::Font* font, const std::string& s, float x, float yMid,
                 const nxui::Color& c, float scale = 1.f);
    std::string fit(nxui::Font* font, const std::string& text, float maxW, float scale) const;
    void drawAvatar(nxui::Renderer& ren, const nxui::Texture* tex, nxui::Vec2 c, float radius, float a);
    void drawCoin(nxui::Renderer& ren, nxui::Vec2 c, float radius, int tier, float a);
    void drawGlyph(nxui::Renderer& ren, int button, nxui::Vec2 c, const nxui::Color& col);

    std::function<std::optional<AccountUid>()> m_homeUser;
    std::function<Stats(AccountUid)> m_stats;
    std::function<std::string(std::uint64_t)> m_gameName;
    std::function<void(AccountUid, int)> m_buttonCb;

    nxui::Font* m_font = nullptr;
    nxui::Font* m_smallFont = nullptr;
    const nxui::Theme* m_theme = nullptr;
    std::vector<HomeProfile> m_profiles;
    std::optional<AccountUid> m_lockedUid;

    // Every account's friend code (empty: it has none), read off the UI thread
    // when the card opens (a failed one again, a few times).
    std::future<std::vector<std::pair<AccountUid, std::string>>> m_codesJob;
    std::vector<std::pair<AccountUid, std::string>> m_codes;
    int m_codeTries = 0;
    float m_codeRetryIn = 0.f;

    // Whose play is on the card. Moving to another account fades this one out,
    // waits a moment for the other's numbers and brings it in counting up.
    std::optional<AccountUid> m_shown;
    Stats m_summary;              // null while it is being counted
    nxui::AnimatedFloat m_swap;   // 1 in place, 0 gone
    nxui::AnimatedFloat m_count;  // 0 to 1: the numbers' climb
    bool m_leaving = false;
    float m_slideDir = 1.f;
    float m_waited = 0.f;
    bool m_openAchievements = false; // asked for while still counting

    // Shelf and "most played", worked out once per summary.
    std::vector<ShelfMedal> m_shelf;
    std::string m_topGame;

    bool m_active = false;
    bool m_animatingOut = false;
    nxui::AnimatedFloat m_alpha;
    float m_time = 0.f;
    int m_row = 0;      // 0 accounts, 1 buttons
    int m_account = 0;
    int m_button = 0;
    std::string m_notice;
    float m_noticeFor = 0.f;

    LockCb m_lockProfileCb;
    VoidCb m_closedCb;
    VoidCb m_navSfxCb;
    VoidCb m_lockSfxCb;
    VoidCb m_closeSfxCb;
    StringCb m_accessibilityCb;
    float m_canvasW = 1280.f;
    float m_canvasH = 720.f;
};
