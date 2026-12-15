#pragma once
// Social: you and your friends (picture, online or when last seen) and the
// play history of whoever is selected. Read only, from what the console
// already keeps (social/FriendStore.hpp); everything is read off the UI
// thread so the screen opens straight away. CardsNX's Social panel, without
// the parts that go online (Miis, requests, add by code, Discord).

#include "social/FriendStore.hpp"

#include <nxui/Theme.hpp>
#include <nxui/core/Animation.hpp>
#include <nxui/core/Font.hpp>
#include <nxui/core/Input.hpp>
#include <nxui/core/Texture.hpp>
#include <nxui/widgets/GlassWidget.hpp>

#include <functional>
#include <future>
#include <map>
#include <set>
#include <memory>
#include <string>
#include <vector>

namespace nxui { class GpuDevice; class Renderer; }

class SocialScreen final : public nxui::GlassWidget {
public:
    using VoidCb = std::function<void()>;

    SocialScreen();
    void setFont(nxui::Font* font) { m_font = font; }
    void setSmallFont(nxui::Font* font) { m_smallFont = font; }
    void setTheme(const nxui::Theme* theme) { m_theme = theme; }
    void setGpu(nxui::GpuDevice* gpu, nxui::Renderer* ren) { m_gpu = gpu; m_ren = ren; }
    void setCanvasSize(float width, float height);
    void setTitleNames(std::function<std::string(std::uint64_t)> fn) { m_titleName = std::move(fn); }
    void onClosed(VoidCb cb) { m_closedCb = std::move(cb); }
    void onNavigateSfx(VoidCb cb) { m_navSfxCb = std::move(cb); }
    void onCloseSfx(VoidCb cb) { m_closeSfxCb = std::move(cb); }
    // HOME's keyboard: title, guide, then the text typed (empty if cancelled).
    using TextCb = std::function<void(const std::string&, const std::string&,
                                      std::function<void(const std::string&)>)>;
    void onEnterText(TextCb cb) { m_enterText = std::move(cb); }
    // The software on this console: your play is counted from these.
    void setInstalledTitles(std::vector<std::uint64_t> ids) { m_installed = std::move(ids); }

    void show(AccountUid uid, std::string name, std::shared_ptr<nxui::Texture> avatar);
    void hide();
    bool isActive() const { return m_active || m_animatingOut; }
    bool isOpen() const { return m_active && !m_animatingOut; }
    bool inHistory() const { return m_inHistory; }
    // Profile > Add friend (as CardsNX): type a friend code, see who has it,
    // send them a request. After show().
    void showAddFriend();
    bool addingFriend() const { return m_add != Add::Idle; }
    void handleTouch(nxui::Input& input);

    void update(float dt) override;
    void render(nxui::Renderer& ren) override;

private:
    enum class Add { Idle, Looking, Found, Sending, Sent, Failed };
    struct AddResult {
        Result rc = 0;
        std::uint64_t networkId = 0;
        std::string name;
    };
    // A picture decoded on a worker; only the upload is left for the UI thread.
    struct Pixels {
        int w = 0, h = 0;
        std::vector<std::uint8_t> rgba;
    };
    using Icons = std::vector<std::pair<std::uint64_t, Pixels>>;
    struct Person {
        FriendEntry data;                       // empty for you
        Pixels face;                            // until uploaded
        std::unique_ptr<nxui::Texture> avatar;
    };
    struct History {
        bool loaded = false;
        Result rc = 0;
        std::vector<PlayRecord> records;
    };

    int personCount() const { return 1 + static_cast<int>(m_friends.size()); }
    std::uint64_t keyOf(int index) const; // 0: you, else the friend's network id
    void select(int index);
    void scrollHistory(int rows);
    void enterHistory();
    void pollJobs();
    void ensureHistory();
    const nxui::Texture* titleIcon(std::uint64_t titleId);
    std::string titleName(std::uint64_t titleId);
    void fetchMissingTitles();

    nxui::Rect panelRect() const;
    nxui::Rect listRect() const;
    nxui::Rect detailRect() const;
    void drawAvatar(nxui::Renderer& ren, const nxui::Texture* tex, const std::string& name,
                    const nxui::Rect& r, float a);
    void drawList(nxui::Renderer& ren, float a);
    void drawDetail(nxui::Renderer& ren, float a);
    void drawStar(nxui::Renderer& ren, nxui::Vec2 c, float a);
    void drawHistory(nxui::Renderer& ren, const nxui::Rect& r, float a);
    void drawAddFriend(nxui::Renderer& ren, const nxui::Rect& r, float a);
    void confirmAddFriend();
    std::string statusLine(const FriendEntry& f) const;
    nxui::Color statusColor(const FriendEntry& f, float a) const;
    std::string fit(nxui::Font* font, const std::string& text, float maxW, float scale) const;

    nxui::Font* m_font = nullptr;
    nxui::Font* m_smallFont = nullptr;
    const nxui::Theme* m_theme = nullptr;
    nxui::GpuDevice* m_gpu = nullptr;
    nxui::Renderer* m_ren = nullptr;
    std::function<std::string(std::uint64_t)> m_titleName;
    VoidCb m_closedCb, m_navSfxCb, m_closeSfxCb;
    TextCb m_enterText;
    Add m_add = Add::Idle;
    std::future<AddResult> m_addJob;
    std::string m_addCode, m_addName;
    std::uint64_t m_addId = 0;
    Result m_addRc = 0;
    float m_canvasW = 1280.f, m_canvasH = 720.f;

    bool m_active = false;
    bool m_animatingOut = false;
    nxui::AnimatedFloat m_alpha;
    AccountUid m_uid{};
    std::string m_myName;
    std::shared_ptr<nxui::Texture> m_myAvatar;
    std::string m_friendCode;

    std::future<std::vector<Person>> m_friendsJob;
    AccountUid m_friendsJobUid{};
    bool m_friendsLoaded = false;
    std::vector<Person> m_friends;

    // One history read at a time (they share the friends service).
    struct HistoryResult { History history; std::string friendCode; Icons icons; };
    std::future<HistoryResult> m_historyJob;
    std::uint64_t m_historyJobKey = 0;
    AccountUid m_historyJobUid{}; // whose: a reopen for someone else drops it
    std::map<std::uint64_t, History> m_histories;
    std::map<std::uint64_t, std::unique_ptr<nxui::Texture>> m_icons;
    std::map<std::uint64_t, std::string> m_names; // real names only
    std::set<std::uint64_t> m_unnamed;           // no name on this console (yet)
    Icons m_iconQueue;                            // decoded, waiting to upload
    std::vector<std::uint64_t> m_installed;
    // Games not on this console: their name and icon, downloaded one batch at a time.
    struct InfoResult { std::vector<std::uint64_t> ids; Icons icons; };
    std::future<InfoResult> m_infoJob;
    std::set<std::uint64_t> m_infoAsked, m_infoPending;

    int m_sel = 0;
    float m_listScroll = 0.f;
    bool m_inHistory = false;  // Right: the history scrolls with up/down
    int m_historyTop = 0;      // first row shown
    int m_historySel = 0;      // the row the selector is on
    int m_historyRows = 1;     // rows that fit, from the last frame
};
