#pragma once
#include <nxui/Activity.hpp>
#include <nxui/Application.hpp>
#include <nxui/core/Font.hpp>
#include <nxui/core/Texture.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/Theme.hpp>
#include "widgets/IconGrid.hpp"
#include "widgets/GlossyIcon.hpp"
#include "core/GridModel.hpp"
#include "core/HomeOrder.hpp"
#include "widgets/SelectionCursor.hpp"
#include "widgets/WaraWaraBackground.hpp"
#include "widgets/DateTimeWidget.hpp"
#include "widgets/LayoutFlipButton.hpp"
#include "widgets/OrientationButton.hpp"
#include "widgets/BatteryWidget.hpp"
#include "widgets/TitlePillWidget.hpp"
#include "core/AudioManager.hpp"
#include "core/SpectrumAnalyzer.hpp"
#include "core/AccessibilityManager.hpp"
#include "widgets/LaunchAnimation.hpp"
#include "widgets/OverlayDialog.hpp"
#include "widgets/QuickSettingsOverlay.hpp"
#include "widgets/ContextMenu.hpp"
#include "widgets/ProgressDialog.hpp"
#include "widgets/AppletButton.hpp"
#include "widgets/PageIndicator.hpp"
#include "widgets/ProfileCarouselScreen.hpp"
#include "widgets/ProfileLockButton.hpp"
#include "widgets/MusicChipButton.hpp"
#include "widgets/FolderBackdrop.hpp"
#include "widgets/SteamGridDbBackdrop.hpp"
#include "widgets/FolderZoom.hpp"
#include "steamgriddb/SteamGridDbManager.hpp"
#include "steamgriddb/ArtworkCache.hpp"
#include "settings/SettingsScreen.hpp"
#include "settings/GameOptionsScreen.hpp"
#include "settings/SteamGridDbPickerScreen.hpp"
#include "settings/HeroCustomizeScreen.hpp"
#include "settings/FolderOptionsScreen.hpp"
#include "settings/WidgetEditScreen.hpp"
#include "settings/AutoThemeScreen.hpp"
#include "settings/AchievementsScreen.hpp"
#include "widgets/SocialScreen.hpp"
#include "widgets/IconPickerScreen.hpp"
#include "settings/ControllerTestScreen.hpp"
#include "settings/TextEntryScreen.hpp"
#include "themeshop/ThemeShopScreen.hpp"
#include "core/Config.hpp"
#include "core/ConfigBackup.hpp"
#include "core/FrameHealth.hpp"
#include "core/HomeLayoutMetrics.hpp"
#include "core/FolderStore.hpp"
#include "core/SwitifyClient.hpp"
#include "core/YtPlaylists.hpp"
#include "core/LockPressCounter.hpp"
#include "core/LockPasswordEntry.hpp"
#include "core/ThumbnailAtlas.hpp"
#include "core/GiftWrapStore.hpp"
#include "core/FolderPeekComposite.hpp"
#include "core/WidgetStore.hpp"
#include "core/ThemePreset.hpp"
#include "core/LeaveFrameCache.hpp"
#include "sidebar/SidebarManager.hpp"
#include "launcher/AppletLauncher.hpp"
#include "launcher/AppListLoader.hpp"
#include "launcher/IconStreamer.hpp"
#include "core/SystemMessages.hpp"
#include "navigation/MenuNavigator.hpp"
#include "services/ClockService.hpp"
#include "services/AutoThemeService.hpp"
#include "services/FrameTapStatus.hpp"
#ifdef SWITCHU_DEBUG_UI
#include "debug/DebugImGuiOverlay.hpp"
#endif
#include <nxui/widgets/Background.hpp>
#include <nxui/widgets/Box.hpp>
#include <nxui/widgets/GlassPanel.hpp>
#include <nxui/widgets/Label.hpp>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>
#include <mutex>
#include <atomic>
#include <cstdlib>
#include <future>
#include <map>
#include <utility>
#include <functional>
#include <unordered_map>
#include <unordered_set>
#include <switch.h>
/* Common SMI types (ParentalAuthMode, …). Needed for Lock/PlayGuard decls in
 * homebrew builds too — those still compile requestParentalUnlock (stub body). */
#include <switchu/smi_protocol.hpp>
#include <switchu/network_hold.hpp>


#ifdef SWITCHU_HOMEBREW
static constexpr const char* SD_ASSETS = "romfs:";
#else
static constexpr const char* SD_ASSETS = "sdmc:/switch/SwitchU";
#endif

class WiiUMenuApp : public nxui::Activity {
public:
    WiiUMenuApp();
    ~WiiUMenuApp();

    void setTutorialStartupFade(bool enabled);

#ifdef SWITCHU_MENU
    // Opened to build the lock in the dark before a sleep: black until the wake.
    void setSleepPrepare(bool on) { m_sleepPrepare = on; }
    void setStartupStatus(const switchu::smi::SystemStatus& status, bool fastReturn = false,
                          bool lockScreen = false, bool consoleBoot = false);
#endif

    bool onCreate() override;
    void onDestroy() override;
    void onUpdate(float dt) override;
    void onRender(nxui::Renderer& ren) override;
    bool treeCovered() const override;
    bool presentInitialFrame(nxui::Renderer& ren) override;
    void onAfterPresent(nxui::Renderer& ren) override;

    nxui::Widget* focusRoot() override;
    bool allowDpadFocusNavigation(nxui::Button button) override;
    bool rightStickNavigates() override;

private:
    struct GridLayoutMetrics {
        float cellW = 150.f;
        float cellH = 150.f;
        float padX = 20.f;
        float padY = 16.f;
    };

    void loadResources();
    void loadStaticTextures();
    GridLayoutMetrics computeGridLayoutMetrics() const;
    GridLayoutMetrics computeGridLayoutMetrics(int columns, int rows) const;
    // How large the whole grid can be.
    nxui::Vec2 gridRoom() const;
    // Those of the view that is open: HOME, or a folder.
    GridLayoutMetrics viewLayoutMetrics(int columns, int rows) const;
    std::pair<int, int> folderGridDimensions(std::uint32_t folderId) const;
    std::string folderGridLabel(const switchu::folders::Folder& folder) const;
    void refreshFolderOptions(std::uint32_t folderId);
    void refreshGameOptionsArt(std::uint64_t titleId);
    /// Portrait display dims for an open folder (storage dims stay landscape).
    std::pair<int, int> folderViewDimensions(std::uint32_t folderId) const;
    void reflowHomeGrid();
    void reflowHomeShell();
    int activeGridColumns() const;
    int activeGridRows() const;
    int landscapeGridColumns() const;
    int landscapeGridRows() const;
    /// Portrait with separatePortraitLayout off — view-only dense projection.
    bool portraitLayoutDerived() const;
    const std::vector<std::uint64_t>& viewLayoutSlots() const;
    /// Landscape slots, or portrait slots (auto-enables separate on first edit).
    std::vector<std::uint64_t>& mutableLayoutSlots();
    void refreshDerivedPortraitLayout();
    void ensurePortraitLayoutEditable();
    void setSeparatePortraitLayout(bool enabled);
    std::vector<std::uint64_t> packDenseLayout(
        const std::vector<std::uint64_t>& source,
        int sourceCols, int sourceRows,
        int destCols, int destRows) const;
    nxui::Rect homeGridRect() const;
    void buildGrid();
    void loadProfiles(bool loadImmediately = true);
    void loadNextProfile();
    void finishProfileLoading();
    void refreshProfileLockButton();
    void wireProfileLockNavigation();
    void placeMusicChip();
    void focusHomeGridFallback();
    void ensureHomeTitleFocus(std::uint64_t preferredTitleId = 0);
    std::uint64_t mostRecentlyOpenedTitleId() const;
    void createProfileCarousel();
    void openProfileCarousel();
    void setLockedProfile(std::optional<AccountUid> uid);
    void composeRootPending(std::vector<PendingApp>& apps);
    GridModel buildRootFolderModel();
    AppEntry appEntry(const AppEntry& app) const; // as HOME shows it, with its size there
    AppEntry folderEntry(const switchu::folders::Folder& folder);
    std::uint64_t lastOpenedAt(const AppEntry& entry) const; // a folder, as its last game

    // Groups (WiiUMenuAppGroups.cpp): HOME with only what the player chose, in
    // an order of their own, whatever the view. R goes through them.
    int m_group = -1;           // on screen; -1: all of HOME
    bool m_groupsDirty = false; // changed; settleGroups() shows it
    bool m_touchGroup = false;
    const AppConfig::Group* shownGroup() const;
    std::string groupName(int group) const;
    std::string freeGroupName(const std::string& text, int own) const; // `own`: the one it is for; -1, new
    std::vector<AppEntry> groupEntries(const AppConfig::Group& group); // what there is of it, in its order
    GridModel buildGroupModel(const AppConfig::Group& group);
    void setGroup(int group);
    void nextGroup();
    bool groupSwitchAvailable();
    bool groupShows(std::uint64_t id) const;
    // Of the group on screen: its folders, or its games with those in its folders.
    std::vector<std::uint64_t> groupTitles(bool folders) const;
    int tileAnchorAt(int cell) const; // the cell of the tile that covers this one; -1, none
    std::vector<settings::shells::GroupTick> groupTicks(std::uint64_t id) const;
    void setInGroup(std::uint64_t id, int group, bool in);
    void joinShownGroup(std::uint64_t id); // made from it
    void leaveGroups(std::uint64_t id);    // gone for good
    void pruneGroups();
    void settleGroups();
    bool placeInGroup(int target);         // the tile in hand
    void showGroupsMenu(int selected = 0);
    void showGroupMenu(int group, int selected = 0);
    void showGroupApps(int group, int selected = 0);
    void showMenuBesideGrid(std::string title, std::vector<ContextMenu::Item> items, int selected,
                            std::function<void()> onCancel);
    void createGroup();
    void askDeleteGroup(int group);
    // The one-row view of HOME's entries: no gaps, in the order chosen with −.
    GridModel homeRowModel(const GridModel& source);
    GridModel buildOpenFolderModel(std::uint32_t folderId) const;
    void applyDisplayModel(GridModel model, std::uint64_t focusId, bool animate,
                           const IconAppearOptions& appear = {},
                           bool instantFocus = false,
                           bool morphLayout = false);
    // Shared tail of applyDisplayModel (reconcile → setup → focus). Used by the
    // one-shot path and by the chunked single-row commit after icons are built.
    void completeDisplayModelApply(std::vector<std::shared_ptr<GlossyIcon>> icons,
                                   std::vector<std::uint64_t> titleIds,
                                   std::uint64_t focusId, bool animate,
                                   const IconAppearOptions& appear,
                                   bool instantFocus, bool morphLayout);
    void prepareRetainedImagePins(const GridModel& newModel);
    std::shared_ptr<GlossyIcon> makeDisplayIcon(const AppEntry& entry);
    nxui::Rect folderTileRect(std::uint32_t folderId) const;
    void snapCursorToFocus();
    void syncEditJiggle();
    void syncPageIndicator();
    void flipPageFromEdge(int dir);
    int pageTowards(int dir) const; // -1: none that way
    void applyLoops();
    void requestOpenFolder(std::uint32_t folderId, std::uint64_t focusTitleId = 0);
    void openCapturedFolder();
    // Applies folderDefaultView without writing appLayoutMode to config.
    void applyFolderDefaultViewOnOpen();
    // Restores HOME layout from config if open forced a temporary mode.
    void restoreHomeLayoutAfterFolder();
    // `animated` plays the mirrored close (icons fly back into the tile, then
    // the root grid is rebuilt); otherwise the root grid is rebuilt right away.
    void closeFolder(bool preserveEditMode = false, bool animated = false);
    void finishCloseFolder(std::uint32_t oldId, bool preserveEditMode);
    // 3DS-style gift wrap for newly installed titles (Theme Shop → Interface).
    void syncGiftWrapFromCatalog(const std::vector<std::uint64_t>& titleIds);
    void applyGiftPresentation(GlossyIcon& icon, std::uint64_t titleId,
                               const std::string& realTitle);
    void unwrapGift(std::uint64_t titleId, GlossyIcon* icon);
    void finishUnwrapGift(std::uint64_t titleId, GlossyIcon* icon);
    void unwrapAllGifts();
    void showGiftOptionsDialog(GlossyIcon* icon);
    // Soft-land streamer + paced hero preload after focus dumps back onto the
    // poster shelf (folder / keyboard / SGDB / settings leave).
    void paceShelfAfterOverlayClose();
    nxui::Rect folderPanelRect() const;
    // The open folder is an open card case, and the shell of its games on the grid.
    int folderStyle(std::uint32_t folderId) const; // its own or, without it, that of Customize
    bool folderCaseShown() const;
    RowShape gridShell() const; // of the games on the grid
    nxui::Color shelfColor() const;
    void syncEditGhostSpan();
    void syncFolderCase(const nxui::Rect& panel);
    void changeFolderCase(bool open, int shell);
    void relayoutOpenFolder(); // its games again, the page and the focus kept
    void dressOpenFolder();    // its colour and its case, as they are now
    // Re-anchor open-folder glass + title after leave-splash / layout settles.
    void refreshOpenFolderChrome();
    void placeFolderHeader(const nxui::Rect& panel);
    void syncSteamGridDbLogoArea();
    void syncFolderHeader();
    // -1 as the slot (here and for the widgets): wherever there is room.
    void createFolder(int targetSlot = -1);
    // Widgets (WiiUMenuAppWidgets.cpp). Where a tile goes in "My order".
    std::vector<bool> homeCellsTaken(std::uint64_t ignoringTitleId,
                                     const std::vector<std::uint64_t>& slots) const;
    std::vector<std::uint64_t> m_widgetPlanSlots; // HOME as the widget screen previews it
    int homeSlotFor(int slot, switchu::widgets::WidgetSize size, std::uint64_t ignoringTitleId) const;
    int reserveHomeSlot(switchu::widgets::WidgetSize size, int slot = -1);
    // What each one is, shows and does.
    AppEntry widgetEntry(const switchu::widgets::Widget& widget) const; // in the view on screen
    std::string widgetTitle(const switchu::widgets::Widget& widget) const;
    std::string widgetActionLabel(const switchu::widgets::Widget& widget) const; // A; empty: nothing
    std::string widgetHint(const switchu::widgets::Widget& widget) const;
    AppEntry* installedApp(std::uint64_t titleId) const;
    GlossyIcon* widgetIcon(std::uint32_t id) const;
    int photoShape(switchu::widgets::WidgetSize size) const; // 0 square, 1 wide, 2 tall
    GameOptionsScreen::ArtworkKind photoArtKind(const switchu::widgets::Widget& widget) const;
    AppEntry* widgetGame(const switchu::widgets::Widget& widget) const; // what A starts
    std::pair<std::string, std::string> widgetPicturePaths(const switchu::widgets::Widget& widget) const;
    std::array<float, 3> themeAccentHsl() const;
    void syncThemeTones();
    static nxui::Color folderTint(const switchu::folders::Folder& folder);
    switchu::widgets::WidgetFace widgetFaceFor(const switchu::widgets::Widget& widget) const;
    void configureWidgetIcon(GlossyIcon& icon, const AppEntry& entry);
    void refreshWidgetIcon(std::uint32_t id);
    void reloadWidgetPicture(std::uint32_t id);
    void activateWidget(std::uint32_t id);
    void showWidgetOptionsMenu(std::uint32_t widgetId, const nxui::Rect& anchor);
    std::uint32_t createWidget(int slot, switchu::widgets::Widget widget);
    void removeWidget(std::uint32_t widgetId, bool byItself = false);
    void applyWidgetLook(const switchu::widgets::Widget& chosen);
    void changeWidget(const switchu::widgets::Widget& changed, bool save);
    // The screen that adds and changes them. Id 0: a new one, at m_widgetSlot.
    void createWidgetEditScreen();
    void showWidgetScreen(std::uint32_t widgetId = 0, bool atContent = false, bool photo = false);
    void askWidget(WidgetEditScreen::Ask ask, const switchu::widgets::Widget& widget);
    void openWidgetAssetPicker(bool forPins, const std::string& now,
                               std::function<void(const std::string&)> chosen, std::function<void()> closed);
    void addPin(switchu::widgets::Widget pin); // where m_widgetSlot says
    void openWidgetArtPicker(const switchu::widgets::Widget& widget, GameOptionsScreen::ArtworkKind kind);
    void widgetArtArrived(std::uint32_t id, SteamGridDbManager::ArtworkKind kind);
    void startWidgetPhoto(switchu::widgets::Widget widget, std::string text, std::uint64_t gameId,
                          std::string assetRef);
    nxui::Texture* widgetPreviewArt(const std::string& path, int side, bool* loading);
    const std::pair<std::string, std::string>& widgetPreviewPaths(const switchu::widgets::Widget& widget);
    switchu::widgets::WidgetFace widgetPreviewFace(const switchu::widgets::Widget& widget);
    // Which game?
    void rollRandomGame();
    void offerRandomGame();
    // What they show, kept up to date.
    bool widgetWanted(switchu::widgets::WidgetType type) const;
    bool widgetOnScreen(switchu::widgets::WidgetType type) const;
    void updateWidgetLive(float dt);
    void syncRecentLive();
    void loadRecentWidgetArt(std::vector<std::uint64_t> ids);
    void forgetRecentWidgetArt(std::uint64_t titleId);
    void syncProfileLive();
    void syncStorageLive();
    void syncPlaylistLive();
    void pollPlaylistCover();
    void loadLargeFont();
    bool saveWidgetsOrReport(const char* operation);
    void normalizeWidgetPlacements();
    std::vector<std::pair<std::string, std::string>> listWidgetAssets(bool forPins) const; // (label, reference)
    std::string resolveWidgetAssetRef(const std::string& assetRef) const;
    void syncWidgetPageAssets();
    std::string widgetDurationLabel(std::uint64_t seconds) const;
    void refreshRecentActivityDuration();
    void askRecentPlaytime(); // the console's count of the last game, without waiting for it
    void pollRecentWidgetAssets();
    // Music sources (WiiUMenuAppMusic.cpp): SD songs or Spotify via Switify.
    struct NowPlayingView {
        std::string header;
        std::string primary;
        std::string secondary;
        std::string coverKey;
        bool playing = false;
        bool hasTrack = false; // a song to show, playing or paused
        float progress = -1.f; // 0-1; below 0 when unknown
        std::string time;      // "1:23 / 4:50"
        bool operator==(const NowPlayingView&) const = default;
    };
    // The Spotify playlists widget: your library's playlists, one at a time.
    // Playing one walks Switify's browser (library, playlist, first track)
    // a page per poll.
    // What the per-frame showFocusedSteamGridDbArtwork() call reads.
    struct BackdropSyncKey {
        const void*   focus = nullptr;
        int           focusIndex = -1;
        std::uint64_t held = 0;
        int           layout = -1;
        int           modelCount = -1;
        bool          edit = false;
        bool          deferPreload = false;
        bool          allowed = false;
        bool          heroShown = false;
        bool operator==(const BackdropSyncKey&) const = default;
    };
    BackdropSyncKey m_lastBackdropSync{};
    bool            m_backdropSyncValid = false;
    float           m_backdropSyncSec = 0.f;

    struct PlaylistShelf {
        enum class Step { Idle, Listing, OpeningLibrary, OpeningList };
        bool walking() const { return step == Step::OpeningLibrary || step == Step::OpeningList; }
        std::vector<std::string> names;
        std::vector<std::string> details;
        std::vector<std::string> uris; // per name; empty with the official Switify
        std::vector<std::string> images; // their pictures' addresses
        std::array<std::vector<std::string>, 4> pages; // the four of them while they arrive
        int index = 0;
        Step step = Step::Idle;
        std::string target;
        float waited = 0.f;
        bool listed = false; // asked once; Plus can ask again
        bool whole = false;  // every playlist of the account is in it
        float again = 0.f;   // seconds to read it once more: one of the pins was not there
        std::uint64_t openedFrom = 0; // the page the playlist was opened from
    };
    // Switify's library opens on its sections; the playlists are inside the
    // first. True once `page` is the list; from the root, asks for it.
    bool spotifyLibraryList(const switchu::switify::BrowsePage& page);
    void pollPlaylistShelf();
    void playPlaylistShelf();
    void stepPlaylistShelf(int delta);
    // musicSource: 0 songs, 1 Spotify (Switify), 2 YouTube Music (our module).
    // The last two are "remote": a background service plays them, and the
    // same client and pages serve both.
    bool spotifySource() const { return m_config.musicSource == 1; }
    bool youtubeSource() const { return m_config.musicSource == 2; }
    bool remoteSource() const { return m_config.musicSource != 0; }
    switchu::switify::Client& remote() { return youtubeSource() ? m_youtube : m_switify; }
    const switchu::switify::Client& remote() const { return youtubeSource() ? m_youtube : m_switify; }
    bool remotePlaying() const { return m_switify.status().playing || m_youtube.status().playing; }
    // HOME's own songs start by themselves only when Spotify is not the music:
    // never two sources at once. (Spotify started from the overlay during a game
    // used to have HOME open with its songs decoding underneath.)
    bool localMusicWanted() const {
        return m_config.musicEnabled && !remoteSource() && !remotePlaying();
    }
    void setMusicSource(int source);
    void toggleActiveMusic();
    void stepActiveMusic(bool next);
    void pauseSpotifyForLocal();
    void pauseLocalForSpotify();
    void requestSwitifyPlayback();
    // A Spotify or YouTube playlist pinned on HOME. It is an image widget: its
    // picture is the playlist's (widgets/assets/pins/<key>.jpg) and a text file
    // beside it holds what plays it.
    struct PlaylistPin {
        std::string uri; // Spotify's, or "youtube:" and its key (playlist_key.hpp)
        std::string name;
        std::string imageUrl;
        bool gone = false; // Spotify no longer has it for this account
    };
    static bool isYouTubeList(const std::string& uri) { return uri.rfind("youtube:", 0) == 0; }
    switchu::switify::Client& clientOf(const std::string& uri) { return isYouTubeList(uri) ? m_youtube : m_switify; }
    // It is what its source has on (playing or paused).
    bool playlistCurrent(const std::string& uri) const;
    void playPlaylist(const std::string& uri, const std::string& name);
    std::string playlistUri(const switchu::widgets::Widget& widget) const; // the one it shows
    void setPlaylistState(const switchu::widgets::Widget& widget, switchu::widgets::WidgetFace& face) const;
    void refreshPlayingPlaylists(); // their records come out, or go back in
    static bool isPlaylistPinRef(const std::string& assetRef);
    bool loadPlaylistPin(const std::string& assetRef, PlaylistPin& pin) const;
    void savePlaylistPin(const std::string& assetRef, const PlaylistPin& pin);
    void refreshPlaylistPinWidgets();
    // The playlist this widget keeps from now on.
    void startPlaylistPinPicker(std::uint32_t widgetId, const nxui::Rect& anchor);
    void startSpotifyPinPicker(std::uint32_t widgetId, const nxui::Rect& anchor);
    void showPlaylistPinPickerLoading();
    void pollPlaylistPinPicker();
    static std::string playlistPinRef(const std::string& uri);
    std::string preparePlaylistPin(const PlaylistPin& pin); // its files; the assetRef
    void showYouTubePinPicker(std::uint32_t widgetId, const nxui::Rect& anchor);
    void changePlaylistPin(std::uint32_t widgetId, const PlaylistPin& pin);
    void requestPlaylistPinPicture(const std::string& assetRef, const PlaylistPin& pin, bool again);
    void playPlaylistPin(std::uint32_t widgetId);
    // Its name and cover, read again where the playlist lives.
    void refreshPlaylistPin(std::uint32_t widgetId);
    void endPinRefresh(bool read);
    void startPlaylistPin(std::uint32_t widgetId);
    void pollPlaylistPins();
    // Playlists deleted where they live: their widgets go too.
    void pollYouTubePins();
    void checkSpotifyPins();
    void playlistsMissing(const std::vector<std::string>& uris, bool youtube);
    void removeGonePlaylists();
    void pollMusicLink(float dt);
    // HOME's songs stay off over a suspended title; Spotify is not HOME's.
    int activeMusicSource() const {
        return youtubeSource() ? kMusicSourceYouTube : remoteSource() ? kMusicSourceSpotify : kMusicSourceSongs;
    }
    bool lockMusicFor(int source) const {
        return ((m_config.lockMusicSources | m_config.lockHiddenSources | m_config.screenOffMusicSources) & source) != 0;
    }
    // It plays, but the lock screen shows nothing of the song.
    bool lockMusicHidden() const { return (m_config.lockHiddenSources & activeMusicSource()) != 0; }
    bool lockMusicOn() const { return lockMusicFor(activeMusicSource()); }
    bool lockAllowsLocalMusic() const { return lockMusicFor(kMusicSourceSongs) && !m_lockGameBackdrop; }
    bool screenOffMusicOn() const { return (m_config.screenOffMusicSources & activeMusicSource()) != 0; }
    // Battery Saver prefers real sleep to music in the dark, unless told not to.
    bool saverPausesMusic() const { return m_config.batterySaver && m_config.saverPausesMusic; }
    void updateLockMusic();
    void resumeSpotifyAfterSleep();
    bool spotifyWaking() const;
    // Measures the music only while bars are on screen (lock or widget).
    void updateMusicBars(float dt);
    // album: the cover in the middle with a record behind it (lockAlbumSources).
    void renderLockMusic(nxui::Renderer& ren, float y, float a, bool album, bool overGame = false);
    bool lockAlbumStyle() const;
    bool lockMusic3d() const; // what the right stick moves there
    void enterScreenOff();
    void leaveScreenOff();
    // Thumbnail atlases (WiiUMenuAppThumbs.cpp).
    void pollThumbnailAtlases(float dt);
    void applyThumbnailsToIcon(GlossyIcon& icon) const;
    void syncThumbnailsToIcons(std::uint64_t onlyTitleId);
    void markThumbnailsStale(std::uint64_t titleId);
    void releaseThumbnailAtlases(const char* reason);
    NowPlayingView currentNowPlayingView() const;
    void computeDiscColours();
    void refreshNowPlayingWidgets(const NowPlayingView& view);
    QuickSettingsOverlay::MusicUiState spotifyMusicState();
    void activateSpotifyRow(int index);
    bool spotifyBrowseBack();
    void setSpotifyVolume(float volume);
    void setMusicVolume(float volume);
    float musicVolume();
    static std::string musicSourceName(int source);
    void openMusicSearch(bool playlists = false); // the streaming source's search (keyboard)
    // Y on a YouTube page: save a playlist found or open; edit one of yours.
    void musicRowAction(int index);
    // The player's tabs only look: the source that plays (m_config.musicSource)
    // changes when a song from another tab starts, and the other one stops then.
    void setMusicView(int source);
    int musicView() const { return m_musicView >= 0 ? m_musicView : m_config.musicSource; }
    // True when row index of that source's list starts a song (not a page).
    bool musicRowStartsSong(int source, int index);
    void fillPlayingFields(QuickSettingsOverlay::MusicUiState& state);
    // ponytail: the list and browse code reads m_config.musicSource, so the tab
    // borrows it for the call; a source parameter through them if that grows.
    template <class F> auto withMusicSource(int source, F&& fn) -> decltype(fn()) {
        struct Restore {
            int& slot; int keep;
            ~Restore() { slot = keep; }
        } restore{m_config.musicSource, m_config.musicSource};
        m_config.musicSource = source;
        return fn();
    }
    void ensureGameArtwork(std::uint64_t titleId);
    // Forgets a title's wide/tall art: off the icons that draw it first, and
    // a decode still running for the old choice does not land.
    void dropGameArtwork(std::uint64_t titleId);
    // Its art changed (another file, or another choice): the tile reads it again.
    void reloadTileArtwork(std::uint64_t titleId, SteamGridDbManager::ArtworkKind kind);
    // The same for the many games a download for all of them changed.
    void reloadTilesArtwork(const std::vector<std::uint64_t>& titleIds);
    SteamGridDbManager::ScrapeKinds steamGridDbScanKinds() const;
    void startNextGameArtworkDecode();
    void startGameArtworkDecodeJob();
    void pollGameArtworkAssets();
    void syncGameArtworkTextures(std::uint64_t titleId);
    // The grid on screen (HOME's, or the open folder's) is the one of cartridges.
    bool cartridgeGrid() const;
    // HOME changes between that grid and the plain one: each has its own places.
    void setHomeCartridges(bool on);
    bool restoreGridView(); // the places and sizes saved for the grid as it is now, if any
    void clearStaleSlots();
    // A game changed its shell for one of other cells: once its options close.
    void settleShellCells();
    void repackShelves(); // many of them did
    // The size its wide or tall art goes by; a cartridge has its own.
    switchu::widgets::WidgetSize gameFaceSize(std::uint64_t titleId) const;
    switchu::widgets::WidgetSize gameGridSize(std::uint64_t titleId,
                                               AppLayoutMode mode) const;
    // Footprint a title occupies in the grid layout. Widgets carry their own
    // size; games may be configured as 2x1, 4x2, 2x2, or 2x3 tiles.
    switchu::widgets::WidgetSize layoutSlotSpan(std::uint64_t titleId, int columns,
                                                int rows) const;
    // After a tile changed size: finds it room (see resizeTile). Returns the
    // (previous, new) cells of the tiles on screen that stepped aside.
    std::vector<std::pair<int, int>> settleResizedTile(std::uint64_t titleId);
#ifdef SWITCHU_MENU
    void activateApplication(GlossyIcon* source, AppEntry* entry,
                             std::uint64_t titleId,
                             const std::string& launchTitle,
                             bool replaceConfirmed = false);
    // How it leaves HOME, if `source` is in a shell there (none, as a tile).
    std::optional<LaunchAnimation::ShellLook> launchShell(GlossyIcon& source);
    // The tile of a game in a shell is gone while it is in the middle of the screen.
    void hideLaunched(std::uint64_t titleId);
    std::uint64_t m_launchedTitleId = 0;
    BoxInside boxInside(std::uint64_t titleId) const {
        const auto known = m_config.boxInside.find(titleId);
        return known == m_config.boxInside.end() ? m_config.usualInside : known->second;
    }
    void setBoxInside(const std::vector<std::uint64_t>& titleIds, BoxInside inside); // (none: every game)
    void askBoxInsideForAll(std::uint64_t titleId);
    nxui::Texture m_launchIconTex; // on what comes out of a box
    void resumeSuspendedApplication(std::uint64_t titleId,
                                    const std::string& launchTitle);
#endif
    void scheduleLeaveCapture(std::function<void()> afterCapture,
                              std::uint64_t previewSuspendedTitleId = 0);
    // A system applet (controllers, Wi-Fi, Album...): HOME fades to black, then it opens.
    void leaveToNative(std::function<void()> launch);
    bool hasActiveLeaveCaptureOverlay() const;
    bool hasActiveMenuOverlay() const;
    /// Settings / Theme Shop / Game·Folder Options and related tabbed windows.
    bool settingsLikeWindowActive() const;
    /// Active TabbedOverlayScreen window, else nullptr (non-tabbed keep screen legend).
    const TabbedOverlayScreen* activeTabbedWindow() const;
    void pollDeferredLeaveCapture();
    /// Visual-only suspended outline for leave-frame capture (no focus move).
    void setSuspendedIconVisuals(std::uint64_t titleId);
    /// Align green pulse + blue cursor + leave-session focus to the launching
    /// title before the splash frame is captured (does not open folders).
    void previewLeaveCaptureTitle(std::uint64_t titleId);
    LeaveFrameSession captureLeaveSession() const;
    /// Hash of on-screen tile order / sizes / sort — resume misses when HOME moved.
    std::uint64_t leaveLayoutFingerprint() const;
    bool saveLeaveFrame(nxui::Renderer& ren);
    void restoreLeaveSession();
    void setLeaveMotionFrozen(bool frozen);
    void updateLeaveSplashHandoff(float dt);
    void settleLeaveSplashHandoff();
    bool leaveSplashActive() const;
    void renameFolder(std::uint32_t folderId);
    void showFolderContextMenu(std::uint32_t folderId);
    bool saveFoldersOrReport(const char* operation);
    void createTextEntry();
    void requestTextEntry(const std::string& title, const std::string& guide,
                          const std::string& initial, int maxLength, bool password,
                          std::function<void(const std::string&)> onAccept);
    void syncArtworkSettings(); // what Themes > Artwork shows
    void editSteamGridDbApiKey();
    void startSteamGridDbScrape();
    void cancelSteamGridDbScrape();
    void confirmSteamGridDbClearDecodeCaches();
    void confirmSteamGridDbClearUnused();
    void confirmSteamGridDbClearAll();
    void openSteamGridDbPicker(std::uint64_t titleId, GameOptionsScreen::ArtworkKind kind);
    void openSteamGridDbPickerForTitle(std::uint64_t titleId,
                                       const std::string& title,
                                       GameOptionsScreen::ArtworkKind kind,
                                       const std::string& query = std::string());
    void openHeroCustomize(std::uint64_t titleId = 0,
                           const std::string& titleName = {});
    void clearSteamGridDbArtwork(std::uint64_t titleId,
                                 GameOptionsScreen::ArtworkKind kind);
    void editSteamGridDbPickerQuery();
    void removeChosenArtwork(SteamGridDbManager::ArtworkKind kind);
    void browseSteamGridDb(const SteamGridDbPickerScreen::Ask& ask);
    nxui::Color gameShellColor(std::uint64_t titleId, RowShape shell, int color, int coverColor) const;
    void applySteamGridDbCandidate(const SteamGridDbManager::BrowseResult& browse,
                                   const SteamGridDbManager::Candidate& candidate,
                                   std::optional<RowShape> shell);
    void syncSteamGridDb();
    void showFocusedSteamGridDbArtwork(bool forceReload = false);
    bool steamGridDbArtworkAllowedHere() const;
    void applySteamGridDbHeroPresentation();
    // Layout the user still sees (grid stays up during poster prefetch).
    AppLayoutMode presentationLayoutMode() const;
    void applyTheme();
    // Recolor HOME chrome (HUD / sidebars / hints) from m_homeChrome.
    void applyHomeChrome();
    // When full-opacity heroes fight the active theme, temporarily flip chrome
    // contrast (light theme + dark hero → dark chrome, and vice versa).
    void updateHeroAwareChrome(bool force = false);
    void syncHeroBackdropPresentation();
    void applyThemeResources(const ThemePreset& preset);
    void retryPendingBackgroundImage();
    void applyUiLanguage();
    void rebuildThemeFromColors();
    ThemePreset buildEffectiveThemePreset();
    std::string resolveThemeAssetPath(const ThemePreset& preset, const std::string& rawPath) const;
    ThemePreset* findPresetPtr(const std::string& name);
    void deletePreset(const std::string& presetId);
    void startSoftwareDeletion(uint64_t titleId, const std::string& title,
                               bool closeGameOptionsOnSuccess);
    void syncSoftwareDeletion();
    // Drop a title from the local HOME model immediately after uninstall so the
    // tile does not linger until the daemon catalog rebuild finishes.
    void forgetUninstalledTitle(std::uint64_t titleId);
    void updateCursor();
    struct ActionHint {
        std::string icon;
        std::string label;
    };
    std::vector<ActionHint> buildActionHints();
    std::vector<ActionHint> buildScreenActionHints();

    struct HintCapsule {
        std::string icon;
        std::string label;
        std::string outgoing;              // label fading out during a swap
        float width = 0.f;
        float widthFrom = 0.f, widthTo = 0.f;
        float widthT = 1.f;                // 0..1
        float swapT  = 1.f;                // 0..1
    };
    std::vector<HintCapsule> m_hintCapsules;
    void  syncHintCapsules(float dt);
    float hintCapsuleWidth(const std::string& icon, const std::string& label);
    void renderActionHintBar(nxui::Renderer& ren);
    void renderActionHintPanel(nxui::Renderer& ren);
    void renderPageArrows(nxui::Renderer& ren);
    void renderDeletePageButton(nxui::Renderer& ren);
    bool pagingAvailable();

    struct PageArrowAnim {
        float show  = 0.f;   // 0..1
        float press = 0.f;   // 1 -> 0
    };
    PageArrowAnim m_arrowAnimLeft, m_arrowAnimRight;
    bool m_touchArrowLeft = false, m_touchArrowRight = false;
    bool m_touchBattery = false;
    bool m_touchNetwork = false;
    bool m_touchLayoutFlip = false;
    bool m_touchOrientationBtn = false;

    nxui::Rect pageArrowRect(bool left);
    nxui::Rect deletePageButtonRect() const;
    void kickPageArrow(int dir);
    bool flipPage(int dir);
    // Single-row: jump by grid page size (same local cell when possible).
    bool flipDynamicLinePage(int dir);
    bool addPageAvailable();
    bool currentPageEmpty() const;
    bool deletePageAvailable() const;
    // + on HOME, in both views; inside a folder, the folder's own menu.
    bool pageMenuAvailable() const;
    std::vector<switchu::widgets::WidgetSize> gameTileSizesForGrid() const;
    void showPageMenu(int selected = 0);
    void showPageMenuChoice(std::string title, const std::vector<std::string>& names, int now,
                            std::function<void(int)> choose);
    int m_pageMenuRow = 0; // where B goes back to from one of its lists
    enum class ThemeShopBack { Panel, Tile, Settings }; // where B leaves you
    void openThemeShop(ThemeShopBack back = ThemeShopBack::Panel, int tab = -1); // -1: the last one
    ThemeShopBack m_themeShopBack = ThemeShopBack::Panel;
    void openSettings();
    void changeRowShape(RowShape shape);
    void movePage(int delta);
    void fillPage();
    void undoPageFill();
    void showPageAfterLayoutChange(int page, const std::vector<std::uint64_t>& resized);
    std::vector<std::uint64_t> m_pageMoveOriginal; // to put back on B
    int m_pageMoveStartPage = 0;
    // Moving a page: the input goes to m_pageMoveKeys (out of the widget tree,
    // so HOME's own L, R, ZL and ZR do not also fire).
    bool m_pageMoveMode = false;
    std::shared_ptr<nxui::Widget> m_pageMoveKeys;
    void enterPageMoveMode();
    bool swapHomePages(int a, int b); // model, streamer, grid, layout; false: rebuild
    bool m_plusArmed = false;        // + down on HOME: its menu, unless Minus joins
    float m_plusHeldSeconds = 0.f;
    void openGridPicker();
    void openFolderGridPicker(std::uint32_t folderId);
    void refreshPageMoveMaps();
    void setGridSize(int columns, int rows);
    void finishPageMove(bool keep);
    struct PageFillUndo {
        int page = -1;
        std::vector<std::uint64_t> slots;
        std::unordered_map<std::uint64_t, switchu::widgets::WidgetSize> sizes;
    };
    PageFillUndo m_pageFillUndo;
    void createPage();
    void showDeletePageDialog();
    void deleteCurrentPage();
    void deleteAllUnusedPages();
    float m_addPageHold = 0.f;
    bool  m_addPageMode = false;
    bool  m_addPageTouchHold = false;
    bool  m_loopOnRelease = false; // ZR on the last page: held it adds one, tapped it goes round
    float m_deletePageShow = 0.f;
    float m_deletePageHold = 0.f;
    bool  m_touchDeletePage = false;
    bool  m_deletePageMinusArmed = false; // Minus pressed while empty-page delete is available
    int findTitleIndex(uint64_t titleId) const;
    bool focusTitle(uint64_t titleId, bool instantFocus = false);
    void focusInsertedCard(std::uint64_t titleId);
    float m_sinceInput = 0.f; // seconds without a press or a touch
    void markSuspendedIcon(uint64_t titleId);
    void closeActiveOverlays(bool closeFolders = true);
    void handleTouch();
    std::shared_ptr<GlossyIcon> makeIcon(const AppEntry& entry);
    nxui::Texture* folderCoverTexture(std::uint64_t titleId, bool preferPoster = false,
                                      bool allowColdLoad = true);
    /// Small square icon for folder peek stacks (never loads posters).
    /// When allowBorrow is true, may return a live IconStreamer/grid texture
    /// (tracked in m_folderPeekBorrowed) to avoid sync decode on morph commit.
    // Async by default: a miss queues a worker decode and returns nullptr with
    // *pending set; sync is only for promoting borrowed GPU slots.
    nxui::Texture* folderPeekTexture(std::uint64_t titleId, bool allowBorrow = true,
                                     bool sync = false, bool* pending = nullptr);
    /// GPU texture already resident on an Application tile, if any.
    nxui::Texture* findResidentAppTexture(std::uint64_t titleId) const;
    // Folder's SteamGridDB logo when it opted in to a logo face, else null.
    nxui::Texture* folderLogoTexture(std::uint32_t folderId);
    void refreshFolderLogo(std::uint32_t folderId);
    /// Decode borrowed peeks into m_folderPeekCache (budgeted) so streamer
    /// poster swaps cannot overwrite folder stacks mid-display.
    int promoteBorrowedFolderPeeks(int maxPromotions);
    // A folder with its own wide cover, in the row of wide ones.
    bool hasWideRowFace(std::uint64_t titleId) const;
    std::uint64_t resolveFolderCoverTitleId(const switchu::folders::Folder& folder,
                                            bool preferPoster) const;
    RowShape rowShape() const { return rowShapeForMode(m_appLayoutMode); }
    // What the art is loaded as: that of the row's covers or, on the grid, of
    // the cartridges of an open card case. Mixed: each game its own (gameArt).
    RowShape artShapeForMode(AppLayoutMode mode) const;
    RowShape artShape() const { return artShapeForMode(m_appLayoutMode); }
    RowShape gameArt(std::uint64_t titleId) const;
    AppConfig::GameShell gameShell(std::uint64_t titleId) const;
    void setGameShell(std::uint64_t titleId, AppConfig::GameShell shell);
    AppConfig::GameShell usualShell() const { return {m_config.usualShell, kShellSameColor}; }
    void dressIcons(std::uint64_t titleId = 0); // in the shell each has now; 0, all of them
    // Folders and widgets are as tall as the covers of the row.
    bool preferSingleRowPosters() const {
        return m_appLayoutMode == AppLayoutMode::DynamicLine && isPosterRow(rowShape())
            && artShape() == RowShape::Tall;
    }
    bool rowPosterFrame(const GlossyIcon& icon) const; // it is drawn as a tall cover
    // Its focused tile stands out of the row (and of a folder's plate).
    bool rowTileRises() const {
        return preferSingleRowPosters() || isShell(rowShape()) || (m_grid && m_grid->lineAllRise());
    }
    // centerIndex < 0 or radius < 0 → all folders; otherwise only nearby slots
    // (used by slim layout morph so commit stays cheap).
    // allowColdLoad == false keeps SD-card reads and GPU uploads off the frame:
    // tiles whose art is not cached already stay queued for the incremental
    // one-folder-per-frame fill instead of stalling the view toggle.
    void applyFolderCoversToIcons(int centerIndex = -1, int radius = -1,
                                  bool allowColdLoad = true);
    // FT light / Battery Saver: drop peeks/composites/covers on folder tiles.
    void clearFolderCoversForFrameTapLight();
    bool folderTileNeedsArt(int index) const;
    void markFolderCoverFilled(int index);
    void ensureFolderCoverFillDoneSize();
    /// Sync-fill the focused folder (and optional neighbours) when peeks are empty.
    void warmFolderPeeksAroundFocus(int radius = 0);
    /// At splash handoff: disk-attach nearby composites, queue-bake the rest.
    void warmFolderCompositesEarly();
    /// Cap peeks/composites/covers; drip-destroy far-from-focus entries.
    void trimFolderArtCachesDrip();
    int nextFolderCoverFillIndex(int focus) const;
    /// Start worker decodes for the nearest unfilled custom-poster folders.
    void prefetchFolderCoverDecodes(int focus, int maxInFlight);
    /// Grid: on first/last page, ZL/ZR snaps to start/end of the current row.
    bool snapGridRowEdge(int dir);
    nxui::Texture* folderPeekCompositeTexture(std::uint32_t folderId,
                                              bool allowColdLoad = true);
    void requestFolderPeekCompositeBake(std::uint32_t folderId);
    void pumpFolderPeekComposites();
    void invalidateFolderPeekComposite(std::uint32_t folderId);
    void invalidateFolderPeekCompositesForTitle(std::uint64_t titleId);
    /// Drop cache and re-queue bake/attach for one folder tile.
    void refreshFolderPeekComposite(std::uint32_t folderId);
    void attachFolderPeekComposite(GlossyIcon& icon, std::uint32_t folderId,
                                   nxui::Texture* composite);
    void wireFocusCallback();
    void wireGlobalActions();
    // HOME button shortcuts arm on press. Shoulder/face actions fire only as
    // clean taps (press+release under kHomeChordTapMaxSec) so holding L/R/A/…
    // for Sphaira / Ultrahand / HOS overlays does not open Quick Settings etc.
    // R+A is Atmosphere title override (hbmenu, full RAM) — Activate still
    // launches while R is held. D-pad settles after a short grace while held.
    enum class HomeChordShortcut : std::uint8_t {
        QuickSettings = 0, // L
        QuickLook,         // R
        EditMove,          // Y
        Activate,          // A
        PagePrev,          // ZL
        PageNext,          // ZR
        Properties,        // Plus
        ChangeView,        // Minus
        Orientation,       // L3 — Flip-Grip cycle (chord-grace like shoulders)
        NavLeft,           // D-pad Left
        NavRight,          // D-pad Right
        NavUp,             // D-pad Up
        NavDown,           // D-pad Down
        Count
    };
    void armHomeChordShortcut(HomeChordShortcut which);
    void cancelHomeChordShortcuts();
    void tickHomeChordShortcutGuards(float dt);
    void tryActivateFocusedHomeIcon();
    void openFocusedSelectionProperties(); // X
    // R held: how the focused one looks, at a glance: the shell of a game, where
    // each shows its own; the colour of a folder; the style and colour of a widget.
    bool ownShellsShown() const;
    int quickLookIndex(); // of the focused one, in the model; -1, it has nothing to choose
    void openQuickLook();
    // A context menu, or Artwork (it opens over HOME from that window).
    bool menuOverHome() const {
        return (m_contextMenu && m_contextMenu->isActive())
            || (m_steamGridDbPicker && m_steamGridDbPicker->isActive());
    }
    // The same window over a game's options; `shown`: what it comes with.
    void openGameLook(std::uint64_t titleId, AppConfig::GameShell shown);
    void showLook(ColorPalette::Request ask, std::function<void(int shape, int color)> keep);
    // Its Y: Artwork, and back to the window with what was chosen so far.
    // Of a game or a folder: a shell or a style, and which it had.
    struct LookBack { std::uint64_t titleId; int shape, color, own; std::vector<std::uint64_t> only = {}; };
    std::optional<LookBack> m_lookBack;
    void returnToLook();
    bool focusUnderLook(std::uint64_t titleId); // the game, on HOME or in its options
    static std::string lookName(const LookBack& look); // its shape and its colour
    void askWhichGetLook(); // in a group: only what is in it (LookBack::only), or all
    void askLookForAll(); // the one of m_lookBack, for every game
    void applyLookToAll(bool shape, bool color);
    int coverColorOf(std::uint64_t titleId) const;
    void drawGameShell(nxui::Renderer& ren, const nxui::Rect& area, std::uint64_t titleId, AppConfig::GameShell shell,
                       float turn, float opacity);
    ColorPalette::Request gameLook(std::uint64_t titleId);
    ColorPalette::Request folderLook(std::uint32_t folderId);
    void openFolderLook(std::uint32_t folderId, int style, int color);
    // As HOME shows it, or a small square one for a row; `turn` is only for the card case.
    void drawFolderFace(nxui::Renderer& ren, const nxui::Rect& area, std::uint32_t folderId, int style, int color,
                        bool whole, float turn, float opacity, float open = 1.f);
    ColorPalette::Request widgetLook(std::uint32_t widgetId);
    void setFolderLook(std::uint32_t folderId, int style, int color);
    void dressFolders(); // those on HOME, as they are now
    void folderArtChanged(std::uint32_t folderId);
    void clearFolderArt(std::uint32_t folderId, GameOptionsScreen::ArtworkKind kind);
    void confirmCloseSoftware(const std::string& title, nxui::Widget* returnFocus,
                              std::function<void()> onSettings = {}); // adds a Settings button
    void toggleAccessibilitySpeech();
    bool handleAccessibilityToggleCombo();
    bool isCurrentFocusableWidget(nxui::Widget* w) const;
    std::string accessibilityPositionFor(nxui::Widget* w) const;
    void createSettings();
    void createQuickSettings();
    void openQuickSettings(bool player = false);
    void startRebootToHekate(); // Quick Settings' Hekate tile, after its dialog
    void persistMusicPlaybackState(bool updateEnabledFlag = false);
    void queueConfigSave(); // written by a worker (pumpSaves, each frame)
    void pumpSaves();
    void flushSaves();
    std::function<void()> takeSaves();
    std::function<void()> menuLayoutWriter() const;
    void resumeMenuMusicAfterReturn();
    // Console sleep: the daemon announces the sleep before the system goes
    // under, because an applet left running keeps presenting frames, playing
    // music and doing its frame work for the whole sleep.
    void enterSystemSleep();
    void leaveSystemSleep();
    void pollSleepNotifications();
    void onUpdateAwake(float dt);
    void tickFrameTapLightPath(float dt);
    // Soft-land back to lite browse radius after NeedHeadroom focus-only.
    void restoreFrameTapLightBrowse(const char* reason);
    void enterFrameTapLightPath(const char* reason);
    void leaveFrameTapLightPath(const char* reason);
    // WaraWara shapes off while lite; theme wallpaper stays.
    void applyFrameTapLiteBackground(bool lite);
    // Persist + sync QS/Theme Shop; enter/leave lite when FT viewer is not holding it.
    void applyBatterySaver(bool enabled);
    void applyConsoleBatteryStatus(int percent, bool charging);
    void tickControllerBatteries(float dt);
    void tickDisplayMode();
    void logFrameTapLightSoak(const char* tag);
    // Free GPU icon/poster memory before resume/launch so FT can remount.
    void reclaimForFrameTapLaunch(const char* reason);
    // Clamp GpuDevice refuse headroom to free − UI reserve (never brick chrome).
    void applyFrameTapLightHeadroom(bool preferHigherTarget);
    // Temporary soak inventory — gated by sdmc:/config/SwitchU/mem_inventory.
    void tickMemInventory(float dt);
    // Slow-frame log — gated by sdmc:/config/SwitchU/frame_log (checked once).
    void installFrameLog();
    void logMemInventory(const char* tag);
    void releaseLeaveSplashGpu(const char* reason);
    // Wake lock screen ("press the same button three times"). Blocks all
    // input while shown; resumeOnUnlock returns straight to the suspended title.
    void showLockScreen(bool resumeOnUnlock);
    // Enabled, and not on the TV unless a password is set (docking would get around it).
    bool lockScreenApplies() const;
    enum class LockTask { Unlock, MakePassword, RemovePassword, Preview };
    void beginLockTask(LockTask task);
    bool usingLockPassword() const;
    std::string lockPromptText() const;
    void updateLockPassword();
    void setLockPasswordFlag(bool set);
    // Names given in the game's options (title id -> name), over the real ones.
    void loadCustomNames();
    void saveCustomNames() const;
    void updateLockScreen(float dt);
    void unlockLockScreen();
    void registerLockPress(std::uint64_t input);
    void renderLockScreen(nxui::Renderer& ren);
    void refreshLockClock();
    // Last frame of the suspended title (AM capture): lock backdrop and the
    // first frame of the game -> HOME transition, so neither starts with a jump.
    bool loadGameFrame(nxui::Renderer& ren);
    void closeQuickSettings();
    void createThemeShop();
    void createGameOptions();
    void createFolderOptions();
    void createAutoThemeScreen();
    void openAutoThemeSettings();
    void refreshAutoThemeSummary();
    void pushGeoDisplayToScreen();
    void createControllerTest();
    void reloadThemePresets();
    // rebuildTab=false: update selection/tints without rebuildCurrentTab (Apply path).
    // forceEntries=false (Theme Shop open path) skips the SD-heavy theme / icon-pack
    // entry scans when nothing they depend on has changed since the last build.
    void refreshThemeShopState(bool rebuildTab = true, bool forceEntries = true);
    void refreshThemeShopIconPackEntries();
    void warmThemeShopScan();
    std::string m_themeShopEntriesSig;
    std::vector<ThemeShopScreen::ThemeShopEntry> buildThemeShopEntries();
    std::vector<ThemeShopScreen::ThemeShopEntry> buildIconPackEntries();
    std::string resolvedIconPackId() const;
    std::string m_contrastPackKey, m_contrastPackId; // syncColourIconContrast cache
    std::string iconsDirectoryForPack(const std::string& packId) const;
    void applyIconPack(const std::string& packId);
    void syncColourIconContrast();
    // Apply rematched Match-theme HSL to sidebar state before reloadAssets.
    void applyActivePackHslToSidebar();
    // Recompute HSL pivots for packs with Match theme when accent colours change.
    // syncSidebar=false: config/shop only (Activate rematches before one sidebar bake).
    void rematchIconPackTintsToTheme(bool syncSidebar = true);
    void reloadSidebarIcons();
    std::string resolveActiveIconGlyphPath(const char* fileName) const;
    void startThemePackageTransfer(const ThemeCatalogClient::Entry& entry, bool installMode);
    void syncThemePackageTransfer();
    // Icon shop: installs a catalog pack (reusing the theme transfer slot).
    void startIconPackTransfer(const ThemeCatalogClient::IconEntry& entry, bool applyAfter);
    const ThemeCatalogClient::IconEntry* findCatalogIconEntry(const std::string& packId) const;
    void removeIconPack(const std::string& packId);
    // Older theme packages ship assets/icons; move them into the shared icon
    // directory so they behave exactly like a downloaded pack.
    void extractThemeIconPack(const std::string& packId, const std::string& themeRoot);
    void activateThemePreset(ThemePreset* preset, bool applyBundledSound);
    void applyAutoThemeConfig();
    void evaluateAutoTheme(bool force);
    void maybeFetchGeoLocation();
    void pollGeoLocationFetch();
    std::string resolveSoundPresetId(const std::string& preset) const;
    void loadSoundPreset(const std::string& preset, bool sfx = true, bool music = true);
    void changeSoundPreset(const std::string& preset);
    void loadMenuLayout();
    void saveMenuLayout();
    bool quiesceWritersForPowerAction();
    void applyMenuLayoutToPending(std::vector<PendingApp>& apps);
    void startEditGhost(GlossyIcon* sourceIcon);
    nxui::Texture* adoptEditGhostTexture(GlossyIcon* sourceIcon);
    void detachEditSourceIcon();
    void reattachEditSourceIcon();
    void stopEditGhost();
    void updateEditGhost(float dt);
    // Re-anchor move-mode placement after the grid model changes (folder
    // open/close, rebuild). preferEmptySlot picks a free cell on the *current*
    // page only — never yank the user onto a later blank page when page 0 is full.
    void syncEditPlacementAfterModelChange(bool preferEmptySlot);
    bool commitEditModePlacement();
    bool activateEditModeTarget();
    // Multi-cell folders only store Folder at the top-left; other cells are
    // WidgetContinuation. Resolve any cell inside the footprint to that anchor
    // so drop / hover-open / cursor highlight work across the whole folder.
    int resolveEditFolderDropAnchor(int cell) const;
    bool moveFocusedIcon(nxui::FocusDirection dir);
    void enterEditMode();
    void exitEditMode();
    void bindEditActions(GlossyIcon* icon);
    void unbindEditActions();
    bool isEditableIcon(nxui::Widget* w) const;
    void announceFocusedWidget(nxui::Widget* w);
    std::string accessibilityContextFor(nxui::Widget* w) const;
    std::string accessibilityActionsFor(nxui::Widget* w) const;

    void toggleAppLayoutMode();
    HomeView shownView() const; // the open folder's, with one
    HomeView nextView() const;  // the same one: there is no other to go to
    void setAppLayoutMode(AppLayoutMode mode, bool cartridges);
    // Keeps the Change View button's three-way hint in sync with the view.
    void syncLayoutFlipState();
    // Apply NWindow transform + Input remap + HOME shell reflow.
    void applyHomeOrientationState(bool saveConfig = false);
    void cycleHomeOrientation();
    void syncOrientationButtonState();
    void placeOrientationButton();
    void placeNetworkPill();
    bool placeBarCorners(float dt);
    float m_barEdge = switchu::sidebar::kBarMargin; // as they are on screen now
    float m_barGap = switchu::sidebar::kBarGap;
    void wireNetworkPillNavigation();
    void wireStripNavigation();
    void placeTitlePill();
    void wireOrientationButtonNavigation();
    // Tall Poster tiles + icon loader preference for single-row only.
    void syncSingleRowPosterPresentation(bool forceReloadIcons = false);
    // What the tiles show in that view: Square in the grid, and in lite mode.
    RowShape rowShapeForMode(AppLayoutMode mode) const;
    // Posters / heroes down: Battery Saver, or Frame Tap mapping its capture
    // memory. A viewer merely watching HOME keeps the art.
    bool frameTapArtSuppressed() const;
    // NeedHeadroom that free memory already covers (logs when true).
    bool frameTapHeadroomCoveredWithoutReclaim(std::uint32_t needMb) const;
    // Present at start: a connected viewer always gets the hard reclaim again.
    static constexpr const char* kFtViewerReclaimFlag =
        "sdmc:/config/SwitchU/ft_viewer_reclaim";
    bool m_ftViewerReclaimForced = false;
    void beginLayoutArtPrefetch();
    void beginVisibleArtWait();
    void commitPendingLayoutVisuals();
    // Grid→single-row slim morph: reuse icons, no completeDisplayModelApply /
    // neighbor art burst. False → full rebuild (edit / line→grid / mismatch).
    bool tryCommitInPlaceLayoutMorph(std::uint64_t focused);
    void updateLayoutTransition(float dt);
    void layoutPrefetchWindow(int& page, int& pageSize) const;
    void configureDynamicLineNavigation(bool animateSidebar = true);
    // HOME's own view, also while a folder shows another one.
    bool homeSingleRow() const;
    switchu::sidebar::StripSetup stripSetup() const;
    void cycleSortMode();
    std::string sortModeLabel() const;
    AppLayoutMode appLayoutMode() const { return m_appLayoutMode; }

#ifdef SWITCHU_MENU
    void refreshAppList();
    void finalizeRefresh();
    void handleSystemAction(SysAction a);
    void showGameContextMenu(GlossyIcon* icon);
    void showHiddenAppsMenu();
    // Play medals (core/PlayMedals.hpp): each profile's, counted off the UI
    // thread when the profile view asks (null until then, tried again if the
    // console didn't answer). Counted again, the old ones stay until it's done.
    using PlayStats = std::shared_ptr<const switchu::medals::Summary>;
    PlayStats playStatsFor(AccountUid uid);
    std::optional<AccountUid> homeUser() const; // whose avatar HOME shows
    std::optional<std::uint64_t> homeUserPlaySeconds(std::uint64_t titleId) const;
    std::string softwareName(std::uint64_t titleId) const;
    void openAchievements(AccountUid uid);
    struct PlayStatsJob {
        std::future<PlayStats> job;
        PlayStats ready;
        bool stale = true;
        std::chrono::steady_clock::time_point retryAt{};
    };
    std::map<std::pair<std::uint64_t, std::uint64_t>, PlayStatsJob> m_playStats;
    std::shared_ptr<AchievementsScreen> m_achievements;
    void openSocial(AccountUid uid);
    std::vector<std::uint64_t> installedTitleIds() const;
    void showManageUsers();
#ifdef SWITCHU_MENU
    void showRemoveUser();
    void removeUser(AccountUid uid, const std::string& name);
#endif
    std::shared_ptr<SocialScreen> m_social;
    std::shared_ptr<IconPickerScreen> m_iconPicker;
    void showSidebarMenu(AppletButton* button);
    void openIconPicker(const std::string& titleHex);
    IconPickerScreen& iconPicker(); // made on first use, brought to the front
    // Theme Shop's quick icon editor for an SD pack: the glyph list, then a
    // picture of the pack for the chosen one, written to its pack.json.
    void openPackIconEditor(const std::string& packId);
    void showPackIconSlots(const std::string& selectFile);
    std::string m_packEditId, m_packEditDir; // empty: not editing
    std::string m_packEditSlot;              // the glyph whose picture is being chosen
    HomeView homeView() const;  // the one HOME is in, also behind an open folder
    HomeView slotsView() const; // the grid m_layoutSlots are of, also under the one-row view
    bool isHiddenApp(std::uint64_t titleId, HomeView view) const;
    bool isHiddenApp(std::uint64_t titleId) const { return isHiddenApp(titleId, homeView()); }
    std::vector<std::uint64_t> hiddenAppsHere() const;
    void setHiddenViews(const std::map<std::uint64_t, unsigned>& hidden);
    std::map<std::uint64_t, unsigned> m_pendingHiddenViews; // chosen in the options that are open
    // What was chosen in the options that close: the views and the groups.
    void settleHiddenViews() {
        setHiddenViews(std::exchange(m_pendingHiddenViews, {}));
        settleGroups();
    }
    // The software chosen for the side panel (Config::sidebarApps): their buttons.
    // relayout: HOME is up (re-add them to the columns and wire navigation).
    void refreshSidebarApps(bool relayout = true);
    void launchFromSidebar(std::uint64_t titleId, AppletButton* button);
    void syncSidebarColumns(bool animate);
    void startSidebarMove(AppletButton* button);
    // refocus false: something else took focus (lock screen, a system dialog); it keeps it.
    void finishSidebarMove(bool keep, bool refocus = true);
    std::shared_ptr<GlossyIcon> m_sidebarLaunchIcon; // the zoom's start on the panel
    AppletButton* m_sidebarMoving = nullptr;          // Y: being carried along the panel
    std::shared_ptr<nxui::Widget> m_sidebarMoveKeys;  // input root while carrying
    std::pair<std::vector<std::string>, std::vector<std::string>> m_sidebarMoveOriginal;
#endif

    nxui::Font  m_fontNormal;
    nxui::Font  m_fontSmall;
    nxui::Texture m_lockGameIcon;       // the suspended title's icon, middle of the lock
    std::uint64_t m_lockGameIconId = 0;
    std::string m_lockGameName;
    nxui::Font  m_fontIcons;
    nxui::Font  m_fontLock; // large clock, loaded on first lock screen
    nxui::Font  m_fontMaterial;   // Material Icons (Settings / Theme Shop tabs)

    GridModel    m_model;
    nxui::Theme  m_theme;
    // HUD / sidebar / hint colors — usually mirrors m_theme, but may swap to
    // Theme::dark()/light() while a full-opacity hero needs contrast.
    nxui::Theme  m_homeChrome;
    enum class HeroChromeAdapt : std::uint8_t { Off, ForceDark, ForceLight };
    HeroChromeAdapt m_heroChromeAdapt = HeroChromeAdapt::Off;
    switchu::services::ClockService m_clockService;
    switchu::services::AutoThemeService m_autoTheme;
    switchu::services::FrameTapStatus m_frameTapStatus;
    bool                     m_frameTapLightActive = false;
    // Focus ±4 while a viewer is connected: every card the single row shows
    // (pitch 158 px on 1280) has its art; ~8 posters of 600 KB extra.
    static constexpr int     kFrameTapLightBrowseRadius = 4;
    // Delay leave-light on brief viewer drops so soft-land cannot refill
    // past FT remount needs (soak: LEAVE→img 34MB→free 8KB).
    float                    m_frameTapViewerGoneSec = 0.f;
    std::future<void>        m_ftFlagPoll;      // FrameTapStatus::pollSdFlags on the pool
    float                    m_ftFlagPollSec = 0.f;
    static constexpr float   kFrameTapViewerGoneLeaveSec = 4.f;
    // After NeedHeadroom reclaim+ACK, hold focus-only and skip re-reclaim so
    // restore→reload→hard-release does not flash icons (soak: 659 ACKs).
    // Matches FT anti-thrash re-ask interval (~30 s).
    bool                     m_ftHeadroomHoldActive = false;
    float                    m_ftHeadroomHoldSec = 0.f;
    static constexpr float   kFtHeadroomHoldSec = 30.f;
    // Keep focus-only only long enough for FT donor map; full 30s hold stays
    // ACK-only (no re-reclaim). Soak: 30s at cap=0 → empty until visited then dump.
    static constexpr float   kFtRemountBrowseGraceSec = 2.5f;
    // After Applet-heap shrink, wait longer before ±3 refill so the donor map
    // isn't racing icon uploads (stuck-spinner soak).
    static constexpr float   kFtDonorMapBrowseGraceSec = 6.f;
    bool                     m_ftRemountBrowseRestored = false;
    // Boot only: window often opens before FT's vi mitm. Arm when FT is absent
    // at first probe; skip on HOME return (process restart with mitm already up).
    // See GpuDevice::remountDisplayForCaptureMitm.
    bool                     m_ftCaptureRemountProbed = false;
    bool                     m_ftCaptureRemountNeeded = false;
    bool                     m_ftCaptureRemountDone = false;
    // Normal-path idle: drip-destroy unbound streamer MemBlocks.
    float                    m_streamerIdleSec = 0.f;
    int                      m_streamerIdleLastPage = -1;
    int                      m_streamerIdleLastFocus = -1;
    static constexpr float   kStreamerIdleReleaseSec = 8.f;
    // Presence of this file enables periodic [mem] inventory lines (delete to stop).
    static constexpr const char* kMemInventoryFlag =
        "sdmc:/config/SwitchU/mem_inventory";
    float                    m_memInventoryAccumSec = 0.f;
    bool                     m_memInventoryEnabled = false;
    static constexpr float   kMemInventoryIntervalSec = 15.f;
    float                    m_autoThemeCheckTimer = 0.f;

    struct GeoFetchResult {
        bool ok = false;
        double lat = 0.0;
        double lon = 0.0;
        std::string city;
    };
    std::future<void>        m_geoFetchFuture;
    std::shared_ptr<GeoFetchResult> m_geoFetchResult;
    bool                     m_geoFetchInFlight = false;

    std::string              m_activePresetName = "Default Light";
    ThemeColorSet            m_activeColors;
    nxui::ThemeMode          m_activeMode = nxui::ThemeMode::Light;
    std::vector<ThemePreset> m_allPresets;
    // Installed themes read on a worker as HOME starts over a title; the
    // first reloadThemePresets() takes them (~95 ms of SD reads off the UI).
    std::future<void> m_presetsPrefetch;
    bool m_saveWidgetsWhenShown = false;
#ifdef SWITCHU_MENU
    Event m_notifyEvent{};
    bool m_notifyEventReady = false;
#endif
    std::vector<ThemePreset> m_prefetchedUserPresets;
    std::vector<ThemePreset> m_prefetchedPackages;
    ThemePreset              m_effectivePreset;

    std::shared_ptr<WaraWaraBackground> m_background;
    std::shared_ptr<IconGrid>          m_grid;
    std::shared_ptr<SelectionCursor>   m_cursor;
    std::shared_ptr<DateTimeWidget>    m_clock;
    std::shared_ptr<LayoutFlipButton>  m_layoutFlip;
    std::shared_ptr<OrientationButton> m_orientationBtn;
    std::shared_ptr<BatteryWidget>     m_battery;
    std::shared_ptr<NetworkWidget>     m_network; // Wi-Fi's own pill, left of the battery
    int m_netBars = -2;
    std::shared_ptr<TitlePillWidget>   m_titlePill;
    std::shared_ptr<PageIndicator>     m_pageIndicator;
    std::shared_ptr<LaunchAnimation>   m_launchAnim;
    std::shared_ptr<OverlayDialog>     m_userSelect;
    std::shared_ptr<OverlayDialog>     m_dialog;
    std::shared_ptr<QuickSettingsOverlay> m_quickSettings;
    std::shared_ptr<ContextMenu>       m_contextMenu;
    std::shared_ptr<ProgressDialog>    m_progressDialog;
    std::shared_ptr<SettingsScreen>    m_settings;
    std::shared_ptr<ThemeShopScreen>   m_themeShop;
    std::shared_ptr<GameOptionsScreen> m_gameOptions;
    std::shared_ptr<SteamGridDbPickerScreen> m_steamGridDbPicker;
    std::shared_ptr<HeroCustomizeScreen> m_heroCustomize;
    std::shared_ptr<FolderOptionsScreen> m_folderOptions;
    std::shared_ptr<AutoThemeScreen>   m_autoThemeScreen;
    std::shared_ptr<ControllerTestScreen> m_controllerTest;
    std::shared_ptr<ProfileCarouselScreen> m_profileCarousel;
    float m_sleepHoldSec = 0.f;
    std::shared_ptr<TextEntryScreen>      m_textEntry;

    nxui::Texture m_gameCardTex;
    nxui::Texture m_giftTex;
    nxui::Texture m_arrowTexLeft;
    nxui::Texture m_arrowTexRight;
    nxui::Texture m_batteryConsoleTex;
    nxui::Texture m_batteryJoyconLeftTex;
    nxui::Texture m_batteryJoyconRightTex;
    nxui::Texture m_batteryProTex;
    nxui::AnimatedFloat m_arrowCenterY;
    bool m_arrowCenterInit = false;

    std::shared_ptr<nxui::Box> m_bgLayer;
    std::shared_ptr<nxui::Box> m_contentLayer;
    std::shared_ptr<nxui::Box> m_overlayLayer;
    std::shared_ptr<nxui::Box> m_topHud;
    std::shared_ptr<nxui::Box> m_leftSidebar;
    std::shared_ptr<nxui::Box> m_rightSidebar;
    std::shared_ptr<ProfileLockButton> m_profileLock;
    // Beside the profile tile: what is playing; opens Quick Settings.
    std::shared_ptr<MusicChipButton> m_musicChip;
    bool m_touchMusicChip = false;
    std::shared_ptr<FolderBackdrop> m_folderBackdrop;
    std::shared_ptr<SteamGridDbBackdrop> m_steamGridDbBackdrop;
    std::shared_ptr<FolderZoom>     m_folderZoom;
    nxui::Rect                      m_folderZoomOriginRect{};
    std::shared_ptr<nxui::GlassPanel> m_folderHeader;
    std::shared_ptr<nxui::Label> m_folderHeaderLabel;
    std::vector<HomeProfile> m_profiles;
    bool m_profilesComplete = false;
    nxui::AnimatedFloat m_folderHeaderAnim{0.f};
    nxui::Rect m_folderHeaderRest{410.f, 78.f, 460.f, 58.f};

    AudioManager m_audio;
    // ponytail: a preset change while this still runs could race it; chain it
    // through m_audioFuture if that ever shows up.
    std::future<void> m_sfxLoad; // startup sound effects, beside the music
    AccessibilityManager m_accessibility;
    std::future<void>    m_audioFuture;
    std::future<void>    m_saveFuture; // settings and layout, one write at a time
    bool                 m_configSaveWanted = false;
    bool                 m_layoutSaveWanted = false;
    std::future<void>    m_trashFuture; // switchu::discard
    std::atomic<bool>    m_stopEmptyingTrash{false};
    void emptyTrash();
    bool                 m_audioStarted = false;
    bool  m_audioPlaybackRestorePending = false;
    bool  m_audioSeekAfterHoldoff = false;
    int   m_audioPlaybackRestoreDelayFrames = 0;
    bool                 m_musicFadeActive = false;
    bool                 m_presetChangePending = false;
    std::string          m_loadedSoundPreset;
    std::string          m_pendingSoundPreset;
    // After a theme sound swap / merge, delay Mix_PlayMusic off the Apply frame.
    bool                 m_themeMusicStartPending = false;
    int                  m_themeMusicStartDelayFrames = 0;
    int                  m_themeMusicStartTrackIndex = 0;
    bool                 m_themeMusicMergePending = false;
    bool                 m_themeMusicMergePlay = false;
    int                  m_themeMusicMergeFirstIndex = 0;

    struct ThemePackageTransferShared {
        std::mutex mutex;
        ThemeTransferState state;
        std::string themeId;
        bool installMode = false;
        bool isIconPack = false;
        std::string destinationPath;
        std::uint64_t revision = 0;
    };

    struct SteamGridDbApplyProgressShared {
        std::mutex mutex;
        std::atomic<bool> cancelRequested{false};
        std::string message;
        float progress01 = 0.f;
        std::uint64_t revision = 0;
    };

    void raiseProgressDialogAboveOverlays();
    void cancelSteamGridDbApply();

    nxui::ThreadPool m_threadPool{3};
    SidebarManager  m_sidebar;
    HomeLayoutMetrics m_homeLayout;
    AppletLauncher  m_launcher;
    AppListLoader   m_appLoader;
    IconStreamer    m_iconStreamer;
    FrameHealth     m_frameHealth;
    SystemMessages  m_sysMsg;
    switchu::navigation::MenuNavigator m_navigator;

    bool m_showDebugOverlay  = false;
#ifdef SWITCHU_DEBUG_UI
    std::unique_ptr<DebugImGuiOverlay> m_debugOverlay;
#endif
    bool m_showWireframe     = false;
    // Console sleep: set by the daemon's sleep notification, cleared on wake.
    bool m_systemAsleep      = false;
    bool m_musicWasPlayingBeforeSleep = false;
    // After recreateSwapchain, underscan / music / cursor run over a few frames
    // so a hang in any of them still leaves "console awake" + step logs.
    int  m_wakePostSwapchainFrames = 0;
    bool m_lockScreenActive = false;
    bool m_lockScreenOnStart = false;
    bool m_lockResumeOnUnlock = false;
    // Locked over a suspended title: keep its frame (or black) behind the
    // overlay until the title is back, HOME must never show in between.
    bool m_lockGameBackdrop = false;
    bool m_lockResumePending = false;
    // Sleep requested on HOME: present the lock frame once, then stop.
    bool m_sleepAfterPresent = false;
    bool m_startFromGame = false;
    bool m_appletReturn = false; // back from Album, controllers, Wi-Fi...
    bool m_consoleBoot = false;
    bool m_lockPasswordSet = false;
    LockTask m_lockTask = LockTask::Unlock;
    LockPasswordEntry m_lockPassword;
    float m_lockClockShake = 0.f;
    nxui::Texture m_lockPicture;
    nxui::Texture m_gameFrameTex;
    std::unordered_map<std::uint64_t, std::string> m_customNames;
    float m_lockFade = 0.f;
    unsigned m_lockHiddenFrames = 0; // drawn with nothing of HOME showing
    bool lockHidesHome() const;
    float m_lockClockTimer = 0.f;
    float m_lockIdleTimer = 0.f;
    std::uint32_t m_lockFrost = 0; // Renderer::captures() when its background was blurred
    bool m_lockMusicShown = false;
    bool m_lockMusicPlaying = false;
    bool m_lockMusicKeep = false; // paused from the lock: its controls must stay
    std::array<float, SpectrumAnalyzer::kBands> m_musicBars{};
    PlaylistShelf m_playlistShelf;
    struct PinPicker {
        bool waiting = false; // for the library's page
        float waited = 0.f;
        nxui::Rect anchor{};
        std::uint32_t widgetId = 0;
    };
    PinPicker m_pinPicker;
    struct PinPlay {
        std::uint32_t widgetId = 0;
        std::string uri;
        float waited = 0.f;
        bool waitingForService = false; // Switify was asked to start first
        bool active = false;            // PlayUri sent, its answer awaited
    };
    PinPlay m_pinPlay;
    // The YouTube playlists on the SD, read on a worker: now and then while they
    // may be changing (its pages are open), and once when HOME starts.
    struct YtRead {
        std::vector<switchu::ytlists::Playlist> items;
        bool whole = false;
        std::atomic<bool> done{false};
    };
    std::shared_ptr<YtRead> m_ytReading;
    float m_ytReadIn = 0.f;
    int m_ytCoverTries = 10; // readings that wait for a cover our module was asked for
    std::unordered_set<std::string> m_ytCoversAsked;            // keys, once a session
    std::unordered_map<std::string, std::string> m_ytRenames;   // a queue's key, before and after
    std::unordered_set<std::string> m_playlistsMissing;         // URIs not there the last time
    std::unordered_set<std::string> m_playlistsGone;            // nor the time before: to be taken off
    // What each pin's text file says, read once (none: it could not be).
    mutable std::unordered_map<std::string, std::optional<PlaylistPin>> m_pinFiles;
    std::map<std::string, std::string> m_pinTexts;             // by file, waiting to be written
    std::unordered_set<std::string> m_pinPicturesAsked;        // URLs, once a session
    std::unordered_set<std::string> m_pinsRefreshing;          // URIs, asked for by hand
    bool m_pinPicturesChecked = false;
    nxui::Vec2 m_lockMusicLean; // how the right stick holds it
    float m_lockDiscAngle = 0.f; // the album lock screen's record, turning
    // A song change, any source: the record goes into its sleeve (lock) and the
    // loading dots turn (lock, player) until the new song plays with its cover.
    bool m_musicChanging = false;
    bool m_musicAudioPending = false; // the new song not audible yet: its time shows 0
    bool m_musicAwaitTrack = false;   // a skip sent to Spotify/YouTube, its new song not reported yet
    bool m_musicAudioHeard = false;   // Spotify's new song made a sound (latched until the next change)
    float m_musicLoad = 0.f;     // m_musicChanging, eased 0..1
    float m_musicLoadSpin = 0.f;
    float m_musicChangeAge = 99.f;
    std::string m_musicTrackKey;
    // Its look for the song on: the label's colour (the cover's, else one of
    // its own) and how its grooves fall. Set once per song.
    nxui::Color m_lockDiscColor{0.9f, 0.3f, 0.3f, 1.f};  // the album's main colour
    nxui::Color m_lockDiscColor2{0.3f, 0.3f, 0.9f, 1.f}; // and its second
    bool m_discColoursKnown = true; // false: only the made-up ones so far
    float m_discSpeed = 0.f;        // HOME's records speed up and slow down
    std::uint32_t m_lockDiscSeed = 0;
    // Backlight off, console awake, music playing (daemon: enterScreenOff).
    bool m_screenOff = false;
    float m_screenOffSilence = 0.f;
    int m_screenOffWantedSent = -1;
    bool m_autoSleepDisabled = false;
    bool m_spotifyPausedForSleep = false;
    // After a wake, until sound is heard: the wait is Wi-Fi returning, and with no
    // sign of it the song looks dead.
    float m_spotifyReconnecting = 0.f;
    // After a wake: what the lock showed before the sleep stays until Switify
    // plays again (or this runs out).
    float m_spotifyWakeHold = 0.f;
    // YouTube paused for a sleep: after the wake it waits for the network, then
    // opens the song again where it was (its stream did not survive).
    bool m_youtubePausedForSleep = false;
    float m_youtubeResumeWait = 0.f;
    float m_youtubeResumePoll = 0.f;
    bool m_sleepPrepare = false;
    // Switify starts paused: asked to start, keep asking for Play until it plays.
    bool m_switifyAutoPlay = false;
    float m_switifyAutoPlayElapsed = 0.f;
    float m_switifyAutoPlayRetry = 0.f;
    bool m_lockAnnouncePending = false;
    LockPressCounter m_lockPresses;
    // Ids for the inputs that are not nxui::Button bits.
    static constexpr std::uint64_t kLockPressHome = 1ull << 62;
    static constexpr std::uint64_t kLockPressTouch = 1ull << 63;
    std::string m_lockTimeStr;
    std::string m_lockDateStr;
    // Mix_PlayMusic on the wake frame soft-locks the UI thread (Lock frozen).
    // Count down after unlock (or after wake when Lock is off), then restore.
    int  m_wakeMusicResumeFrames = 0;
    bool m_editMode          = false;
    // Same-frame A after edit place: icon action exits edit, then bubbled root
    // A would arm Activate and open/launch the tile — suppress that press.
    bool m_editPlacementConsumedA = false;
    int  m_editSourceIndex   = -1;
    int  m_editTargetIndex   = -1;
    int  m_editOriginFolderIndex = -1;
    std::uint32_t m_editOriginFolderId = 0;
    std::uint64_t m_editHeldTitleId = 0;
    std::string m_editHeldTitle;
    GlossyIcon* m_editBoundIcon = nullptr;
    GlossyIcon* m_editSourceIcon = nullptr;
    std::shared_ptr<GlossyIcon> m_editGhostIcon;
    std::unique_ptr<nxui::Texture> m_editGhostTexture;
    // The ghost's owned art decodes on a worker; until it lands the ghost
    // borrows the source tile's texture (the paths that already handle
    // !m_editGhostTexture keep that borrow valid).
    struct EditGhostDecode {
        std::atomic<bool> done{false};
        std::vector<std::uint8_t> rgba;
        int w = 0;
        int h = 0;
    };
    std::shared_ptr<EditGhostDecode> m_editGhostDecode;
    void pollEditGhostDecode();
    nxui::Rect m_editGhostTargetRect {0.f, 0.f, 0.f, 0.f};
    nxui::AnimatedRect m_editGhostRect;
    bool m_editGhostRectInit = false;
    float m_editGhostPulse = 0.f;
    // Touch drag: the ghost follows the finger instead of snapping to slots.
    bool m_editGhostTouchFollow = false;
    nxui::Vec2 m_editGhostTouchPos {0.f, 0.f};
    // Dragging past the grid edge flips pages; holding keeps flipping.
    float m_editDragEdgeHold = 0.f;
    int   m_editDragEdgeDir = 0;
    // Dragging a game over a folder tile opens it after a short hover.
    float m_editDragFolderHold = 0.f;
    // Countdown while the hover-opened folder swaps in.
    float m_editDragFolderOpenWait = 0.f;
    std::vector<uint64_t> m_layoutSlots;          // canonical landscape
    // "My order" of each other "CxR" grid size: its landscape slots and its
    // own tile sizes. m_layoutSlots / m_gameSizes are the current size's.
    struct GridView {
        std::vector<uint64_t> slots;
        std::unordered_map<std::uint64_t, switchu::widgets::WidgetSize> sizes;
    };
    std::unordered_map<std::string, GridView> m_gridViews;
    // HOME's grid is the one of cartridges (saved with its layout). It may stay
    // on under the one-row view.
    bool m_homeCartridges = false;
    bool m_folderCartridges = false; // the same of the open folder, while it is
    std::vector<std::uint64_t> m_otherPortraitSlots; // the separate portrait order of the other of the two
    std::uint64_t m_shellCellsTitleId = 0; // settleShellCells
    std::vector<uint64_t> m_rowOrder;             // the one-row view's own "My order"
    std::vector<uint64_t> m_portraitLayoutSlots;  // when separatePortraitLayout
    std::vector<uint64_t> m_derivedPortraitSlots; // ephemeral dense projection
    // The A-Z / Recent grid as shown (empty when the personal layout is shown).
    std::vector<uint64_t> m_lastProjectedSlots;
    std::unordered_map<std::uint64_t, switchu::widgets::WidgetSize> m_gameSizes;
    bool m_layoutDirty = false;
    bool m_applyingDisplayModel = false;
    struct FolderCoverCacheEntry {
        std::unique_ptr<nxui::Texture> texture;
        bool preferPoster = false;
    };
    std::unordered_map<std::uint64_t, FolderCoverCacheEntry> m_folderCoverCache;
    // ponytail: a handful of 384px logos, never evicted; null caches "none".
    std::unordered_map<std::uint32_t, std::unique_ptr<nxui::Texture>> m_folderLogos;
    // Logos decoded by loadStartupData's worker; folderLogoTexture only uploads.
    struct DecodedLogo { std::uint8_t* rgba = nullptr; int w = 0, h = 0; };
    std::unordered_map<std::uint32_t, DecodedLogo> m_folderLogoPixels;
    // Custom folder posters decoded on a worker so the one-folder-per-frame
    // fill only has the GPU upload left to do on the main thread.
    struct FolderCoverPrefetch {
        std::atomic<bool> done{false};
        bool poster = false;  // poster-sized (512) vs square cover/icon (192)
        std::uint8_t* pixels = nullptr;
        int w = 0;
        int h = 0;
        int color = -1; // of a game's icon (switchu::coverColor)
        nxui::Color one = switchu::widgets::FaceLive{}.listOne, two = switchu::widgets::FaceLive{}.listTwo; // a playlist's
        ~FolderCoverPrefetch() { if (pixels) std::free(pixels); }
    };
    std::unordered_map<std::uint64_t, std::shared_ptr<FolderCoverPrefetch>>
        m_folderCoverPrefetch;
    std::unordered_map<std::uint64_t, std::unique_ptr<nxui::Texture>> m_folderPeekCache;
    std::unordered_map<std::uint64_t, int> m_folderPeekColor;
    switchu::folders::FolderStyleDrawArgs::Shell shellInCase(std::uint64_t titleId) const;
    // Worker decodes for folder peek icons (128 px), keyed by game titleId. A
    // finished entry without pixels is a failed read and is not retried until
    // the peek caches are cleared.
    std::unordered_map<std::uint64_t, std::shared_ptr<FolderCoverPrefetch>>
        m_folderPeekPrefetch;
    // Baked 2×3 folder mosaics (GPU), keyed by folderId.
    std::unordered_map<std::uint32_t, std::unique_ptr<nxui::Texture>> m_folderPeekCompositeCache;
    struct FolderPeekCompositeBakeState {
        std::uint32_t folderId = 0;
        switchu::folders::Folder folderSnapshot{};
        switchu::folders::peek_composite::BakedImage image;
        std::atomic<bool> cancelled{false};
        bool failed = false;
        long elapsedMs = 0;
    };
    struct PendingFolderPeekCompositeBake {
        std::shared_ptr<FolderPeekCompositeBakeState> state;
        std::future<void> future;
    };
    std::vector<PendingFolderPeekCompositeBake> m_pendingFolderPeekComposites;
    std::unordered_set<std::uint32_t> m_folderPeekCompositeBakeQueued;
    // titleIds whose peek pointers currently alias a streamer/grid Texture
    // (not owned by m_folderPeekCache). Must be promoted before art swaps.
    std::unordered_set<std::uint64_t> m_folderPeekBorrowed;
    switchu::folders::FolderStore m_folderStore;
    switchu::gifts::GiftWrapStore m_giftStore;
    switchu::widgets::WidgetStore m_widgetStore;
    // What the widgets show right now. Its textures are owned by the members
    // around it, which change both at once.
    switchu::widgets::FaceLive m_faceLive;
    std::time_t m_widgetSecond = 0; // the last one kept up; 0: at once
    std::shared_ptr<nxui::Texture> m_faceAvatar;
    std::vector<std::uint64_t> m_recentWidgetIds; // the last game, then the ones before
    std::unique_ptr<nxui::Texture> m_recentWidgetHero;
    std::unique_ptr<nxui::Texture> m_recentWidgetLogo;
    std::unique_ptr<nxui::Texture> m_recentWidgetIcon;
    std::vector<std::unique_ptr<nxui::Texture>> m_recentPastIcons;
    std::future<std::array<std::uint64_t, 4>> m_storageJob;
    std::chrono::steady_clock::time_point m_storageAgainAt{};
    std::uint32_t m_diceWidget = 0;
    std::uint64_t m_diceGame = 0; // the last one offered
    float m_diceWait = 0.f;       // the die still turns
    std::shared_ptr<WidgetEditScreen> m_widgetEdit;
    int m_widgetSlot = -1;            // where the new one goes
    std::uint32_t m_widgetEditId = 0; // the one on the screen, or just added
    bool m_widgetEditDirty = false;   // changed, not on the SD yet
    bool m_widgetArtNext = false;     // a game chosen: its art comes next
    std::optional<switchu::widgets::Widget> m_widgetPreviewOf;
    std::pair<std::string, std::string> m_widgetPreviewFiles; // its picture and logo
    switchu::switify::Client m_switify;
    switchu::switify::Client m_youtube{switchu::switify::kYouTubeTarget};
    NowPlayingView m_nowPlayingView;
    std::unique_ptr<nxui::Texture> m_nowPlayingCover;
    std::string m_nowPlayingCoverKey;
    float m_musicLinkPollIn = 0.f;
    // The HOME menu asks for the network, as the console's own does: without
    // it the Wi-Fi drops when nothing else wants it, and is not taken back.
    NetworkHold m_networkHold;
    float m_networkPollIn = 0.f; // the battery pill's Wi-Fi bars
    struct NetPollResult {
        bool ok = false;
        NifmInternetConnectionType type{};
        NifmInternetConnectionStatus status{};
        u32 strength = 0;
    };
    std::future<void> m_netPoll;
    std::future<void> m_powerJob; // AM power/link calls, off the UI thread
    NetPollResult m_netPollResult;
    // nifm can say Connected while nothing gets through (seen after the screen
    // went off: Spotify and YouTube failing DNS and connects). A real connect,
    // now and then, tells; two misses and the pill shows no connection.
    std::future<void> m_netProbe;
    std::shared_ptr<std::atomic<int>> m_netProbeResult; // -1 running, 0 failed, 1 ok, 2 could not test
    float m_netProbeIn = 0.f;
    int m_netProbeMisses = 0;
    bool m_spotifyWasPlaying = false;
    bool m_youtubeWasPlaying = false;
    bool m_musicChipSong = false; // the top bar's chip shows the song, not the note
    float m_fakeBarsClock = 0.f;
    bool m_spotifyBrowseRoot = true; // of the source the player's tab shows
    // The row each page was opened from, one per level below the menu: back
    // puts the cursor on it again (m_musicFocusRow till the page shows).
    std::vector<int> m_musicOpenedRows;
    int m_musicFocusRow = -1;
    std::chrono::steady_clock::time_point m_ytSavedAt{}; // a playlist was saved: say so a moment
    std::uint64_t m_ytSavedPage = 0; // the open playlist (its page) already saved: Y offers nothing more
    int m_musicView = -1;            // the player's tab; -1 the source that plays
    std::int64_t m_quickSettingsPlaylistRevision = -1;
    float m_spotifyPendingVolume = -1.f;
    std::chrono::steady_clock::time_point m_spotifyPendingVolumeAt{};
    struct RecentWidgetAssetDecodeState {
        std::vector<std::uint64_t> ids;
        steamgriddb::artwork::DecodedImage hero;
        steamgriddb::artwork::DecodedImage logo;
        std::vector<IconStreamer::DecodedIcon> icons;
        std::atomic<bool> cancelled{false};
        std::int64_t elapsedMs = 0;
    };
    std::shared_ptr<RecentWidgetAssetDecodeState> m_recentWidgetAssetDecode;
    std::shared_ptr<RecentWidgetAssetDecodeState> m_recentWidgetAssetReady;
    std::future<void> m_recentWidgetAssetFuture;
    int m_recentWidgetAssetUploadStage = 0;
    struct GameArtworkTextures {
        std::unique_ptr<nxui::Texture> hero;
        std::unique_ptr<nxui::Texture> logo;
        std::unique_ptr<nxui::Texture> poster;
    };
    std::unordered_map<std::uint64_t, GameArtworkTextures> m_gameArtwork;
    // Automatic themes change only in the dark: after the sleep's last (black)
    // frame, and on waking before the first one. The theme's song comes along.
    bool switchThemeInTheDark(const char* when, bool rotate);
    std::string themeSoundFor(const ThemePreset& preset) const;
    void useThemeSound(const ThemePreset& preset, bool loadNow);
    bool m_quietThemeApply = false; // no "theme changed" sound
    // The tile-size preview in a game's options: each cover is read the first
    // time it is shown, whatever size the tile has now.
    void prepareSizePreview();
    nxui::Texture* sizePreviewArt(std::uint64_t titleId, GameOptionsScreen::ArtworkKind kind);
    std::uint64_t m_sizePreviewTitleId = 0;
    std::uint64_t m_quickLookTitleId = 0; // of the game whose look is up
    struct SizePreviewArt {
        std::shared_ptr<FolderCoverPrefetch> decode;
        std::unique_ptr<nxui::Texture> texture;
    };
    std::unordered_map<int, SizePreviewArt> m_sizePreviewArt; // by ArtworkKind
    std::unordered_map<std::string, SizePreviewArt> m_widgetPreviewArt; // by file and side
    SizePreviewArt m_playlistCover;  // the playlist on show
    std::string m_playlistCoverPath;
    struct GameArtworkDecodeState {
        std::uint64_t titleId = 0;
        bool wantWide = false;
        bool wantTall = false;
        steamgriddb::artwork::DecodedImage hero;
        steamgriddb::artwork::DecodedImage logo;
        steamgriddb::artwork::DecodedImage poster;
        std::atomic<bool> cancelled{false};
        std::int64_t elapsedMs = 0;
    };
    std::vector<std::uint64_t> m_gameArtworkDecodeQueue;
    // Decodes run ahead of the one-texture-per-frame upload: one at a time left
    // a HOME return page half-empty for ~1 s (9 serial pool round-trips).
    struct GameArtworkJob {
        std::shared_ptr<GameArtworkDecodeState> state;
        std::future<void> future;
    };
    static constexpr std::size_t kGameArtworkParallelDecodes = 2; // pool has 3
    std::vector<GameArtworkJob> m_gameArtworkJobs;
    std::shared_ptr<GameArtworkDecodeState> m_gameArtworkReady;
    GameArtworkTextures m_gameArtworkUploadTextures;
    bool m_gameArtworkKeepNeighbours = true;
    // 64 px squares (256 titles, 4 MiB) and 2:1 wide cards (64 titles, 2 MiB).
    ThumbnailAtlas m_iconThumbs{"sdmc:/config/SwitchU/cache/icon_thumbs.bin", {64, 64, 16, 16}};
    ThumbnailAtlas m_wideThumbs{"sdmc:/config/SwitchU/cache/wide_thumbs.bin", {128, 64, 8, 8}};
    struct ThumbFillJob;
    std::shared_ptr<ThumbFillJob> m_thumbFillJob;
    std::unordered_set<std::uint64_t> m_thumbFillSkipped;
    std::size_t m_thumbFillCursor = 0;
    float m_thumbIdleSeconds = 0.f;
    float m_thumbWideCheckIn = 0.f;
    int m_gameArtworkUploadStage = 0;
    std::unordered_map<std::uint64_t, std::shared_ptr<GlossyIcon>> m_retainedImagePins;
    int m_widgetAssetPage = -1;
    bool m_widgetAssetsWereSliding = false;
    std::vector<std::uint8_t> m_widgetAssetCurrentScratch;
    std::vector<std::uint8_t> m_widgetAssetKeepScratch;
    int m_consoleBatteryPercent = 0;
    bool m_consoleBatteryCharging = false;
    bool m_consoleBatteryKnown = false;
    float m_controllerBatteryAge = 8.f;
    int m_lastOperationMode = -1;
    std::vector<AppEntry> m_allApps;
    std::uint32_t m_openFolderId = 0;
    std::uint32_t m_requestedFolderId = 0;
    // Last page the user was on inside a given folder (restored on reopen).
    std::uint32_t m_folderResumePageId = 0;
    int m_folderResumePage = 0;
    std::uint64_t m_folderOpenFocusTitleId = 0;
    /// Leave-splash folder restore deferred until HUD/layers exist (frosted capture).
    std::uint32_t m_leaveRestoreFolderId = 0;
    std::uint64_t m_leaveRestoreFolderFocus = 0;
    bool m_folderCaptureRequested = false;
    bool m_folderCaptureReady = false;
    bool m_folderClosing = false;
    bool m_folderOriginStale = false;
    bool m_gridSliding = false;

    // Prefetch correct icon/poster art, then morph (or reveal).
    enum class LayoutTransitionKind : std::uint8_t {
        Idle,
        PrefetchThenMorph,
        WaitForVisibleArt,
    };
    struct LayoutTransitionState {
        LayoutTransitionKind kind = LayoutTransitionKind::Idle;
        AppLayoutMode visualMode = AppLayoutMode::Grid;
        std::uint64_t focusId = 0;
        bool editing = false;
        float elapsed = 0.f;
        // Prefetch finished / fit-cache armed — ready to morph.
        bool commitNextFrame = false;
    };
    LayoutTransitionState m_layoutTransition{};
    // Focused title only — neighbours lazy-load after the morph.
    static constexpr float kLayoutArtPrefetchTimeout = 0.70f;
    bool m_pendingNeighborArtBurst = false;
    // Spread remaining folder peek/cover decodes across frames after morph.
    bool m_pendingFolderCoverFill = false;
    int m_pendingFolderCoverNext = 0; // legacy linear cursor (unused by outward fill)
    // Folders within this radius of focus were already warmed; fill skips them.
    // Negative = warm nothing yet (fill every folder, including focus).
    int m_pendingFolderCoverSkipRadius = 4;
    // Per-slot "already applied" so outward fill + focus-warm do not redo work
    // (including empty folders that legitimately have zero peeks).
    std::vector<std::uint8_t> m_folderCoverFillDone;
    int m_lastFolderPeekWarmFocus = -1;
    // Fast-return: arm folder peek fill after leave-splash handoff, not in buildGrid.
    bool m_armFolderCoverFillAfterSplash = false;
    // Extra frames after splash before peeks start (keeps first input frames free).
    int m_folderCoverFillDelayFrames = 0;
    // Keep D-pad/touch focus on the flip control across a view toggle.
    bool m_retainLayoutFlipFocus = false;
    void placeLayoutFlipButton();
    void wireLayoutFlipNavigation();
    // True while a view toggle started from the Change View button must leave
    // focus on it: the grid rebuild must not hand focus to a tile and drag the
    // ring off the button and back.
    bool keepLayoutFlipFocus() const;
    void restoreLayoutFlipFocusIfNeeded();
    // Cursor snap when a layout morph just finished (index remap safety).
    bool m_wasLayoutMorphing = false;
    /// One-shot: next updateCursor places instantly (folder close / leave restore).
    bool m_snapHomeFocus = false;
    /// Hold instant cursor from leave preview until framebuffer capture finishes.
    bool m_leaveCaptureLockCursor = false;
    /// Temporarily force Teleport regardless of Theme Shop Cursor movement.
    bool m_forceCursorTeleport = false;
    bool m_savedCursorInstantMotion = false;

    void beginForcedCursorTeleport();
    void endForcedCursorTeleport();
    // Suppress neighbour hero/logo preload until morph + a beat of input settle.
    float m_deferBackdropPreloadSec = 0.f;
    // After HOME return: keep paced hero prefetch for a few seconds past defer.
    float m_returnPreloadPaceSec = 0.f;

    int  m_touchHitIndex     = -1;
    bool m_touchOnFocused    = false;
    bool m_touchEditDragActive = false;
    bool m_touchProfileLock = false;
    bool m_touchProfileLockWasFocused = false;
    int  m_deferredRefreshFrames = 0;
    bool m_refreshQueued         = false;
    int  m_refreshCooldownFrames = 0;
    bool m_asyncRefreshPending   = false;
    int  m_refreshPrevPage       = 0;
    std::uint64_t m_refreshPrevFocusTitleId = 0;

    AppConfig m_config;
    SteamGridDbManager m_steamGridDb;
    std::future<std::vector<std::uint64_t>> m_steamGridDbClear; // deleting every cover
    std::future<SteamGridDbManager::BrowseResult> m_steamGridDbBrowseFuture;
    std::optional<RowShape> m_steamGridDbShell; // the game takes it with the image on its way
    std::vector<std::future<SteamGridDbManager::BrowseResult>> m_steamGridDbRetiredBrowses;
    std::uint64_t m_steamGridDbBrowseGeneration = 0;
    std::uint64_t m_steamGridDbBrowseFutureGeneration = 0;
    std::future<SteamGridDbManager::ApplyResult> m_steamGridDbApplyFuture;
    std::shared_ptr<SteamGridDbApplyProgressShared> m_steamGridDbApplyProgress;
    std::uint64_t m_steamGridDbApplyProgressUiRevision = 0;
    std::uint64_t m_steamGridDbUiRevision = 0;
    std::uint64_t m_steamGridDbLastCompletedTitleId = 0;
    bool m_steamGridDbWasRunning = false;
    AppLayoutMode m_appLayoutMode = AppLayoutMode::Grid;
    bool m_settingsNeedRefresh        = false;
    std::string m_loadedRegularFontPath;
    std::string m_loadedSmallFontPath;
    std::string m_loadedGameCardPath;
    std::string m_loadedBackgroundImagePath;
    bool m_backgroundImageLoaded      = false;
    std::string m_pendingBackgroundImagePath;
    int m_backgroundImageRetryFrames = 0;
    int m_backgroundImageRetryAttempts = 0;
    bool m_forceThemeResourceReload   = false;
    std::uint64_t m_gameOptionsTitleId = 0;
    // Its size, read on a worker (ns takes up to ~0.4 s for a big game).
    std::future<void> m_gameSizeFuture;
    struct RecentPlayed { std::uint64_t titleId; std::optional<std::uint64_t> seconds; };
    std::shared_ptr<RecentPlayed> m_recentPlayed;
    std::future<void> m_recentPlayedFuture;
    std::shared_ptr<std::uint64_t> m_gameSizeBytes;
    std::uint64_t m_gameSizeTitleId = 0;
    std::uint32_t m_folderOptionsId = 0;
    nxui::Widget* m_contextMenuReturnFocus = nullptr;
    nxui::Widget* m_dialogReturnFocus = nullptr;
    bool m_dialogWasActive            = false;
    bool m_suppressNextNavigateSfx    = false;
    bool m_pendingNetConnect          = false;
    int  m_deferredInitialAssetFrames = 0;
    bool m_settingsPreloadStarted = false;
    int  m_settingsPreloadDelayFrames = 0;
    bool m_posterPresenceWarmStarted  = false;
    bool m_themeShopScanWarmStarted   = false;
    int  m_themeShopScanWarmDelay     = 150;
    // Orientation (1=portrait, 0=landscape) the theme wallpaper/resources were
    // last applied for; -1 until the first applyThemeResources(). Lets
    // reflowHomeShell() skip a redundant full re-apply when nothing flipped.
    int  m_themeResourcesPortrait = -1;
    bool m_webClockBootSyncStarted = false;
    int  m_webClockBootSyncDelayFrames = 0;
    int  m_webClockBootSyncFailures = 0;
    bool m_deferredStaticTextures = false;
    int  m_deferredProfileFrames = 0;
    struct DeferredProfileList {
        std::vector<AccountUid> uids;
        Result result = 0;
    };
    std::shared_ptr<DeferredProfileList> m_deferredProfileList;
    std::future<void> m_deferredProfileListFuture;
    // The theme's background, decoded on a worker while the title's frame
    // shrinks away (nothing else can load then). The path is the last one used.
    static constexpr const char* kBackgroundMemoPath = "sdmc:/config/SwitchU/cache/last_background.txt";
    std::future<void> m_bgPreloadFuture;
    // The sidebar's icons, decoded while the first frame is built.
    std::future<void> m_sidebarPredecode;
    // The fonts, opened and their letters drawn once on a worker while the
    // title's frame shrinks away: regular 24, small 18, icons 24.
    std::future<void> m_fontPreload;
    std::future<void> m_fontPreload2;
    std::mutex m_fontOpenMutex; // FreeType: faces are opened one at a time
    TTF_Font* m_preFonts[3] = {};
    // The sidebar's icons (for the pack and adjust of last time) and the small
    // fixed pictures, decoded on a worker from the very start.
    static constexpr const char* kSidebarMemoPath = "sdmc:/config/SwitchU/cache/last_sidebar.txt";
    struct PreTexture {
        std::string path;
        int w = 0;
        int h = 0;
        std::vector<std::uint8_t> rgba;
    };
    std::shared_future<void> m_earlyAssets;
    std::future<void> m_glyphPredecode; // the pack's glyphs for HOME's bars, likewise
    std::vector<PreTexture> m_preTextures;
    std::string m_sidebarMemoText;
    bool loadStaticTexture(nxui::Texture& texture, const std::string& path);
    bool saveSidebarMemo(const std::string& packId);
    float m_leaveSplashFillWait = 0.f;
    // Diagnostic: when the splash gave up on icons, how much later they all landed.
    std::chrono::steady_clock::time_point m_leaveIconsLateSince{};
    bool m_leaveIconsLateWatch = false;
    // Settings, layout, widgets and language: files and parsing only, so they
    // are read on a worker while the title's frame shrinks away.
    void loadStartupData();
    std::future<void> m_startupData;
    bool m_startupDataLoaded = false;
    // The letters the last starts drew in their first frames, per font
    // (regular, small): the workers draw those ahead, not the whole alphabet
    // (3-4 ms a letter). The rest comes one a frame once HOME is up.
    static constexpr const char* kGlyphMemoPath = "sdmc:/config/SwitchU/cache/startup_glyphs.txt";
    std::string m_glyphMemo[2];
    std::size_t m_idleWarmNext = 0;
    void saveStartupGlyphs();
    // A wide tile on the page shown still without its logo/hero.
    bool visibleGameArtworkPending() const;
    void warmNextGlyph();
    std::uint64_t m_profTtfMicros = 0;
    unsigned m_profTextCount = 0;
    std::uint64_t m_profTextMicros = 0;
    std::string m_bgMemoPath;
    std::string m_bgPreloadPath;
    std::vector<std::uint8_t> m_bgPreloadRgba;
    int m_bgPreloadW = 0;
    int m_bgPreloadH = 0;
    std::uint64_t m_profUpdateEndTick = 0;
    int m_profFrames = 0;
    // Slow-frame log: this frame's slowest update stage, and what the laps
    // did not cover (onUpdate's tail; the widget tree is updateMs minus all).
    const char* m_frameTopStage = "-";
    float m_frameTopMs = 0.f;
    float m_frameLapsMs = 0.f;
    float m_frameOnUpdateMs = 0.f;
    std::vector<AccountUid> m_pendingProfileUids;
    std::size_t m_pendingProfileIndex = 0;
    int m_profileRetries = 0;
    std::future<void> m_accessibilityFuture;
    bool m_accessibilityReady = false;
    std::uint64_t m_fastReturnStartupTick = 0;

    bool m_leaveCapturePending = false;
    std::function<void()> m_leaveCaptureAfter;
    bool m_leaveCaptureDeferred = false;
    std::function<void()> m_leaveCaptureDeferredAfter;
    std::uint64_t m_leaveCaptureDeferredSuspendedTitleId = 0;
    std::uint64_t m_leaveCaptureFocusTitleId = 0;
    LeaveFrameSession m_leaveSession;
    std::uint64_t m_sidebarLaunchTitle = 0; // the last launch was from its panel button
    std::uint64_t m_sidebarReturnTitle = 0; // back from it: focus lands on that button
    bool m_sidebarRingRiding = false;        // the ring follows a gliding panel button
    AppletButton* m_touchPanel = nullptr;    // the panel button under the finger
    bool m_touchPanelHeld = false;           // its long press already opened the menu
    bool m_touchMoveSeen = false;            // carrying: the press began in move mode
    AppletButton* panelButtonAt(float x, float y) const;
    void handleSidebarMoveTouch();
    nxui::Texture m_leaveSplashTex;
    /// Poster uploaded for launch zoom when the grid tile shows icon/wide art.
    nxui::Texture m_launchPosterTex;
    enum class LeaveSplashPhase { None, Hold, Fade };
    LeaveSplashPhase m_leaveSplashPhase = LeaveSplashPhase::None;
    float m_leaveSplashHoldRemaining = 0.f;
    float m_leaveSplashFade = 0.f;
    bool m_leaveSplashDrawn = false;
    bool m_leaveMotionFrozen = false;
    bool m_leaveMotionFreezePending = false;
    static constexpr float kLeaveSplashHoldDur = 0.06f;
    // Frosted capture -> sharp HOME: at 0.15 s the swap read as a jump.
    static constexpr float kLeaveSplashFadeDur = 0.28f;
    static constexpr float kGameFrameRevealDur = 0.32f;

    bool  m_audioInitPending = false;
    bool  m_audioHeldLogged  = false;
    bool m_fastReturnRequested = false;
    void requestParentalUnlock(switchu::smi::ParentalAuthMode mode,
                               std::uint64_t titleId = 0,
                               AccountUid uid = {});
    std::future<void> m_themePackageTransferFuture;
    std::future<void> m_softwareDeleteFuture;
    Result m_softwareDeleteResult = 0;
    std::uint64_t m_softwareDeleteTitleId = 0;
    std::uint64_t m_softwareDeleteStartTick = 0;
    std::string m_softwareDeleteTitle;
    bool m_softwareDeleteClosesGameOptions = false;
    // Titles deleted locally while the daemon catalog may still list them.
    // Filtered out of composeRootPending until a refresh no longer reports them.
    std::unordered_set<std::uint64_t> m_pendingUninstalledIds;
    std::shared_ptr<ThemePackageTransferShared> m_themePackageTransfer;
    std::uint64_t m_themePackageTransferUiRevision = 0;
    std::uint64_t m_themePackageTransferHandledRevision = 0;
#ifdef SWITCHU_MENU
    switchu::smi::OperationOutcome m_startupFailure{};
#endif
    int m_themeRenderDebugFrames = 0;

    float m_returnFadeTimer = 0.f;
    float m_nativeLeaveT = -1.f; // <0: not leaving
    std::function<void()> m_nativeLaunch;
    // The leave frame's SD write: ~0.5 s that stalled the fade, so a native
    // leave runs it once the screen is black.
    std::function<void()> m_leaveSaveJob;
    static constexpr float kNativeLeaveDur = 0.45f;
    float m_tutorialStartupFadeTimer = 0.f;
    std::uint64_t m_tutorialStartupFadeDeadlineTick = 0;
    bool  m_tutorialStartupFade = false;
    bool m_hintPanelInitialized = false;
    bool m_hintCapsulesInitialized = false;
    bool m_accessibilityToggleComboHeld = false;
    bool m_plusExitPending = false;
    float m_plusExitPendingTimer = 0.f;
    // >=0 while an armed HOME shortcut is pending; <0 idle.
    float m_pendingHomeChordSec[static_cast<std::size_t>(HomeChordShortcut::Count)] = {
        -1.f, -1.f, -1.f, -1.f, -1.f, -1.f, -1.f, -1.f,
        -1.f, -1.f, -1.f, -1.f, -1.f
    };
    // D-pad: fire after this grace while held, then Application repeats.
    // ponytail: 0 = same frame; held L/R/ZL/ZR/face buttons still swallow the
    // step, only a modifier pressed a few frames after the D-pad slips through.
    static constexpr float kHomeChordGraceSec = 0.f;
    // L/R/Y/A/ZL/ZR/Plus/Minus: release under this = tap; hold longer = modifier.
    static constexpr float kHomeChordTapMaxSec = 0.35f;
    static constexpr float kQuickLookHoldSec = 0.45f;
    static constexpr float kMinusViewHoldSec = 0.5f; // Minus held: switch view
    nxui::AnimatedFloat m_hintPanelW{0.f};
    nxui::AnimatedFloat m_hintPanelH{0.f};
    nxui::AnimatedFloat m_hintContentReveal{1.f};
    std::string m_hintSignature;
    static constexpr float kReturnFadeInDur = 0.22f;
    static constexpr float kTutorialStartupFadeDur = 0.34f;
};

