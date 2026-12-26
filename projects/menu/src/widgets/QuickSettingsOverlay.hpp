#pragma once

#include <nxui/widgets/Widget.hpp>
#include <nxui/core/Types.hpp>
#include <nxui/core/Font.hpp>
#include <nxui/core/Input.hpp>
#include <nxui/core/Texture.hpp>
#include <nxui/Theme.hpp>
#include "core/AudioManager.hpp"
#include "widgets/SelectionCursor.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>
#include <functional>
#include <cstdint>
#include <unordered_set>
#include <unordered_map>

namespace nxui {
class Renderer;
class ThreadPool;
}

class QuickSettingsOverlay : public nxui::Widget {
public:
    enum class ItemIndex {
        MusicSource = 0, // Songs / Spotify / YouTube selector in the title row
        BatterySaver,
        MusicTransport,
        MusicProgress,
        BgmVolume,
        SfxVolume,
        Brightness,
        AirplaneMode,
        Wifi,
        PowerActions,
        Count
    };

    enum class MusicControl {
        Prev = 0,
        PlayPause,
        Next,
        Repeat,
        Shuffle,
        Playlist,
        Count
    };

    // The bottom row, as CardsNX has it.
    enum class PowerAction {
        Sleep = 0,
        Reboot,
        Shutdown,
        Hekate,
        Count
    };

    struct MusicUiState {
        std::string nowPlaying;
        bool playing = false;
        bool shuffle = false;
        MusicRepeatMode repeat = MusicRepeatMode::All;
        float volume = 0.4f;
        float positionSeconds = 0.f;
        float durationSeconds = 0.f;
        bool loading = false; // the next song is on its way
        int currentIndex = 0;
        bool hasAlbumFolders = false;
        std::vector<std::string> playlistTitles;
        std::vector<std::string> playlistFilenames;
        std::vector<std::string> playlistOrderKeys;
        std::vector<std::string> playlistAlbumFolders; // parallel to titles
        bool spotify = false;        // a streaming source: its pages, not our playlist
        int source = 0;              // 0 songs, 1 Spotify, 2 YouTube Music (the player: its tab)
        int playingSource = 0;       // the one whose song plays (its colour on the record)
        std::string coverKey;        // changes when the cover changes (Spotify)
        std::string playlistHeader;  // replaces "Playlist" when non-empty
        std::string listStatus;      // a service with no pages yet: why (A starts it)
        std::string title, subtitle; // the song, or the source's state (player)
        bool canGoBack = false;      // a streaming source's page below its menu
        int focusRow = -1;           // back on a page: the row it was left from (-1: the usual)
        std::string rowAction;       // what Y does to the chosen row (YouTube), empty: nothing
        std::vector<bool> rowActionRows; // the rows it does it to; empty: the page (no row glyph)
        bool canMove = false;        // YouTube's queue: Y moves its songs
        // A streaming page's links to its neighbours ("Next ...", "Previous ..."):
        // the player hides them and turns the page past its ends. -1: none.
        int pagePrev = -1, pageNext = -1;
        std::string pageLabel; // which page of how many: "2/8", "3/4+" (more to come)
        // The playlist vectors were left empty because the list did not change.
        bool listUnchanged = false;
    };

    struct Callbacks {
        std::function<void(float)> onBrightnessChanged;
        std::function<void(float)> onBgmVolumeChanged;
        std::function<void(float)> onSfxVolumeChanged;
        std::function<void(bool)>  onAirplaneModeToggled;
        std::function<void(bool)>  onWifiToggled;
        std::function<void(bool)>  onBatterySaverToggled;
        std::function<void()>      onSleepRequested;
        std::function<void()>      onHekateRequested;
        std::function<void()>      onRebootRequested;
        std::function<void()>      onShutdownRequested;
        std::function<void()>      onClose;
        std::function<void()>      onNavigateSfx;
        std::function<void()>      onActivateSfx;
        std::function<void()>      onToggleOffSfx;
        std::function<void()>      onMusicPlayPause;
        std::function<void()>      onMusicPrev;
        std::function<void()>      onMusicNext;
        std::function<void()>      onMusicToggleShuffle;
        std::function<void()>      onMusicCycleRepeat;
        std::function<void(int)>   onMusicSelectTrack;
        std::function<void(int, int)> onMusicMoveTrack;
        std::function<void(float)> onMusicSeek;
        std::function<void(int source)> onMusicSetSource;
        /// B inside the playlist sheet. True when it navigated back instead of
        /// leaving (Spotify browser), so the sheet stays open.
        std::function<bool()> onMusicBrowseBack;
        std::function<MusicUiState()> onMusicQueryState;
        std::function<std::vector<uint8_t>()> onMusicQueryCoverArt;
        /// The player: X searches (streaming sources); the bars (32 levels).
        std::function<void()> onMusicSearch;
        std::function<void(int row)> onMusicRowAction; // Y, when rowAction says what
        // Something on top (the keyboard): its taps are not "outside the panel".
        std::function<bool()> isCovered;
        std::function<const float*()> onMusicBars;
        std::function<bool()> isTurntable3d; // the player's record on its turntable
        std::function<const std::vector<uint8_t>*(int)> onMusicQueryTrackCover;
        std::function<const std::vector<uint8_t>*(const std::string&)> onMusicQueryFolderCover;
        /// Draw the live HOME theme background (WaraWara / image) into the
        /// fullscreen cover player letterbox. Alpha is the overlay fade.
        std::function<void(nxui::Renderer&, float)> onRenderMenuBackground;
    };

    QuickSettingsOverlay();
    ~QuickSettingsOverlay() override;

    void setFont(nxui::Font* f)      { m_font = f; }
    void setSmallFont(nxui::Font* f) { m_smallFont = f; }
    void setIconFont(nxui::Font* f)  { m_iconFont = f; }
    void setButtonFont(nxui::Font* f) { m_buttonFont = f; }
    void setTheme(const nxui::Theme* t);
    // Logical canvas (1280×720 landscape, 720×1280 portrait). Panel slide
    // and cover-fs chrome key off these instead of FB dimensions.
    void setCanvasSize(float width, float height);
    void setInstantCursorMotion(bool instant) { m_cursor.setInstantMotion(instant); }
    void setInput(nxui::Input* input) { m_input = input; }
    void setThreadPool(nxui::ThreadPool* pool) { m_threadPool = pool; }
    void setCallbacks(const Callbacks& cb) { m_callbacks = cb; }
    // Resolve music transport glyphs from the active icon pack (fallback default).
    /// For a worker, once HOME is up: the icons the first frame draws.
    std::function<void()> predecodeIconsTask(std::string assetsBase, std::string packId);
    void setIconGlyphResolver(std::function<std::string(const char* fileName)> resolve) {
        m_iconGlyphResolve = std::move(resolve);
        invalidateMusicControlIcons();
    }
    void invalidateMusicControlIcons();

    void show();
    // After show(): the music player (CardsNX's layout) instead of the panel.
    void showPlayer();
    // A loading spinner: dots chasing round c (the player and the lock screen).
    static void drawLoadingComet(nxui::Renderer& ren, nxui::Vec2 c, float r, float angle, nxui::Color color);
    bool isPlayerMode() const { return m_player; }
    // Songs: X's search narrows the player's list to what matches (B clears it).
    void setPlayerFilter(const std::string& filter);
    void hide();
    bool isActive() const { return m_active || m_animating; }
    bool isFullyVisible() const { return m_active && !m_animating; }
    bool isPlaylistOpen() const { return m_playlistOpen; }
    bool isPlaylistReorderMode() const { return m_playlistReorderMode; }
    bool isCoverFullscreen() const { return m_coverFullscreen; }
    bool hasAlbumFolders() const { return m_music.hasAlbumFolders; }

    void setBatteryStatus(int percent, bool charging);
    void onBatterySampled(std::function<void(int, bool)> cb) {
        m_batterySampledCb = std::move(cb);
    }
    void setBatterySaver(bool enabled);
    bool batterySaver() const { return m_batterySaver; }
    // When Frame Tap's viewer holds lite, lock the Battery Saver row ON and
    // relabel it — preference underneath is unchanged.
    void setFrameTapLiteEngaged(bool engaged);
    bool frameTapLiteEngaged() const { return m_frameTapLiteEngaged; }
    void setInitialValues(float brightness, float bgmVolume, float sfxVolume,
                          bool airplaneMode, bool wifiEnabled);
    void refreshMusicState();

    void handleTouch(nxui::Input& input);
    void update(float dt) override;
    void render(nxui::Renderer& ren) override;
    bool wantsFastNavRepeat() const override;

private:
    void setupNavigationActions();
    // The music player (QuickSettingsPlayer.cpp). Zones: the five buttons,
    // the volume, the list, the progress bar, the source pill.
    enum PlayerZone { PlayerButtons, PlayerVolume, PlayerList, PlayerProgress, PlayerSource };
    // The list is the only focus: these are its rows (indices into the
    // playlist), all of them or the filter's matches.
    std::vector<int> playerRows() const;
    void playerPlayPause();
    void playerBack();
    bool playerRightStick() const; // the right stick is the volume, not a direction
    bool playerCanGoBack() const { return !m_playerFilter.empty() || m_music.canGoBack; }
    // A controller button's glyph, centred at c (beside the control it works).
    void drawButtonGlyph(nxui::Renderer& ren, std::uint32_t glyph, nxui::Vec2 c, float scale,
                         const nxui::Color& color) const;
    void drawSourceLogo(nxui::Renderer& ren, int source, nxui::Vec2 c, float size, float alpha) const;
    nxui::Color sourceColor(int source) const;
    std::string m_playerFilter;
    int m_playerPageTurn = 0; // 1 / -1: a page asked for from an end; where the cursor lands
    float m_playerTabWait = 0.f; // the list repeats fast; the tabs wait between steps
    bool m_playerFromPanel = false; // opened from the panel: B goes back to it
    bool m_playerMoving = false;    // Y: up/down carries the chosen song
    float m_playerMix = 0.f;      // 0 the panel, 1 the player: they cross over
    float m_playerTabSlide = 0.f; // a new tab's list slides in from its side (+1 right, -1 left)
    float m_playerTabPos = 0.f;   // the chosen tab's mark, sliding to it
    void renderPanel(nxui::Renderer& ren);
    // The panel's music opens the player (one player, one set of buttons).
    void openPlayerFromPanel(int source);
    bool playerCanMove() const;
    bool playerRowActs(int index) const; // Y does rowAction on this row
    void playerToggleMove();
    void playerNavigate(int dx, int dy);
    void playerActivate();
    void playerSetSource(int source);
    void playerUpdate(float dt);
    void playerTouch(nxui::Input& input);
    void playerCursor(float duration);
    void renderPlayer(nxui::Renderer& ren);
    nxui::Rect playerCard() const;
    nxui::Rect playerButtonRect(int col) const;
    nxui::Rect playerProgressRect() const;
    nxui::Rect playerVolumeRect() const;
    nxui::Rect playerListRect() const;
    nxui::Rect playerRowRect(int row) const;
    nxui::Rect playerSourceRect(int segment) const;
    bool m_player = false;
    int m_playerZone = PlayerButtons;
    int m_playerRow = 0;
    float m_playerScroll = 0.f;
    // The chosen row's title and how long the cursor has rested on it: a long
    // one scrolls after kMarqueeDelay (QuickSettingsPlayer.cpp).
    std::string m_playerMarqueeTitle;
    float m_playerMarqueeTime = 0.f;
    bool m_playerManualScroll = false;
    float m_playerSpin = 0.f;
    float m_playerLoad = 0.f; // 0..1: the record into its sleeve while a song loads
    float m_playerBass = 0.f;
    float m_playerArm = 0.f;      // the turntable's: 0 lifted, 1 on the record
    nxui::Vec2 m_playerDeckLean;  // how the right stick holds it
    bool playerTurntable() const { return m_callbacks.isTurntable3d && m_callbacks.isTurntable3d(); }
    float m_playerPulse = 0.f;
    enum class PlayerDrag { None, List, Seek, Volume } m_playerDrag = PlayerDrag::None;
    float m_playerDragScroll = 0.f;
    void refreshHardwareStatus();
    bool airplaneLocked() const;
    void adjustSlider(ItemIndex item, float delta, bool playSfx = true);
    void toggleItem(ItemIndex item);
    void triggerPowerAction(PowerAction action);
    void updateCursorTarget(bool instant = false);
    void activateMusicControl();
    void setMusicSource(int source);
    nxui::Rect computeSourceRect(int segment) const; // -1 whole, else the source
    void openPlaylist();
    void closePlaylist();
    void cycleMusicControl(int delta);
    void resetNowPlayingMarquee();
    void updateNowPlayingMarquee(float dt);
    void activateNowPlaying();
    void beginPlaylistReorder();
    void confirmPlaylistReorder();
    void cancelPlaylistReorder();
    void movePlaylistReorder(int delta);
    void ensurePlaylistFocusVisible();
    void centerPlaylistFocus();
    void syncPlaylistToPlayingTrack(bool center);
    void resetPlaylistMarquee();
    void updatePlaylistMarquee(float dt);
    void rebuildPlaylistRows();
    void syncFolderExpandToPlaying();
    void togglePlaylistFolder(const std::string& folder);
    void activatePlaylistRow();
    bool playlistReorderAllowed() const;
    int playlistVisibleCount() const;
    int playlistRowForTrack(int trackIndex) const;
    const nxui::Texture* playlistThumbTexture(nxui::Renderer& ren, const std::string& key,
                                              const std::vector<uint8_t>* bytes);
    void pollPlaylistThumbJob();
    void refreshCoverTexture(nxui::Renderer& ren);
    void seekFromProgressX(float x);
    void seekFromProgressX(float x, const nxui::Rect& track);
    void commitSeek(); // the song to m_music.positionSeconds; the bar holds there till it reports it
    void togglePlaylistArtVisible();
    void openCoverFullscreen();
    void closeCoverFullscreen();
    void cycleCoverFsControl(int delta);
    void activateCoverFsControl();
    void toggleCoverFsPlaylist();
    bool hasPlaylistCover() const;
    bool playlistArtFocusable() const;
    nxui::Rect computeProgressTrackRect() const;
    nxui::Rect computeCoverFsCardRect() const;
    nxui::Rect computeCoverFsControlRect(MusicControl control) const;
    nxui::Rect computeCoverFsProgressTrackRect() const;
    nxui::Rect computeCoverFsPlaylistRect() const;
    nxui::Rect computeCoverFsPlaylistListRect() const;
    nxui::Rect activePlaylistListRect() const;
    nxui::Rect computePlaylistArtRect() const;
    nxui::Rect computePlaylistEyeRect() const;
    float playlistHeaderHeight() const;
    float playlistArtHeight() const;
    nxui::Rect computePanelRect() const;
    nxui::Rect computePlaylistRect() const;
    nxui::Rect computeItemRect(ItemIndex item) const;
    nxui::Rect computePowerButtonRect(PowerAction action) const;
    int powerButtonSlotCount() const;
    int powerButtonSlotIndex(PowerAction action) const;
    PowerAction powerButtonAtSlot(int slot) const;
    nxui::Rect computeSliderTrackRect(ItemIndex item) const;
    nxui::Rect computeMusicControlRect(MusicControl control) const;
    nxui::Rect computeMusicCardRect() const;
    nxui::Rect computeNowPlayingRect() const;
    nxui::Rect computePlaylistRowRect(int index) const;
    nxui::Rect computePlaylistHandleRect(int index) const;
    nxui::Rect computePlaylistListRect() const;
    int playlistIndexAtPoint(float x, float y) const;
    float playlistMaxScroll() const;
    void syncMusicFromCallbacks();
    void loadIcon(nxui::Renderer& ren, nxui::Texture& tex, const char* file);
    void ensureModeIcons(nxui::Renderer& ren);
    void ensureMusicControlIcons(nxui::Renderer& ren);
    void ensureToggleIcons(nxui::Renderer& ren);
    const nxui::Texture* musicControlIcon(MusicControl control, bool playing) const;
    void drawMusicControlIcon(nxui::Renderer& ren, MusicControl control,
                              const MusicUiState& music, const nxui::Rect& btn,
                              const nxui::Color& color);
    bool drawToggleGlyph(nxui::Renderer& ren, ItemIndex idx, nxui::Vec2 center,
                         const nxui::Color& color, float edge) const;

    nxui::Font*        m_font = nullptr;
    nxui::Font*        m_smallFont = nullptr;
    nxui::Font*        m_iconFont = nullptr;
    nxui::Font*        m_buttonFont = nullptr; // A, B, L, R... (the hint bar's glyphs)
    const nxui::Theme* m_theme = nullptr;
    nxui::Input*       m_input = nullptr;
    Callbacks          m_callbacks;

    bool  m_active = false;
    bool  m_animating = false;
    float m_animProgress = 0.f;
    float m_canvasW = 1280.f;
    float m_canvasH = 720.f;

    ItemIndex   m_selectedItem = ItemIndex::MusicTransport;
    MusicControl m_selectedMusicControl = MusicControl::PlayPause;
    bool  m_nowPlayingFocused = false; // focus on the now-playing strip (above transport)
    float m_nowPlayingMarqueeOffset = 0.f;
    float m_nowPlayingMarqueeHold = 0.f;
    PowerAction m_selectedPower = PowerAction::Sleep;

    SelectionCursor m_cursor;

    float m_brightness = 0.5f;
    float m_bgmVolume = 0.5f;
    float m_sfxVolume = 0.5f;
    bool  m_airplaneMode = false;
    bool  m_wifiEnabled = true;
    bool  m_batterySaver = false;
    bool  m_frameTapLiteEngaged = false;

    MusicUiState m_music;

    enum class PlaylistRowKind { Folder, Track };
    struct PlaylistRow {
        PlaylistRowKind kind = PlaylistRowKind::Track;
        int trackIndex = -1;       // Track rows only
        int trackCount = 0;        // Folder rows: tracks in album
        std::string folder;        // album key (empty for root tracks)
        std::string label;
        bool indented = false;
    };

    struct PlaylistThumb {
        std::string key;
        nxui::Texture tex;
        uint32_t lastUse = 0;
    };

    bool  m_playlistOpen = false;
    bool  m_playlistFocusParked = false; // playlist stays open; focus is in QS panel
    bool  m_playlistEyeFocused = false;  // controller focus on cover eye toggle
    bool  m_playlistArtFocused = false;  // controller focus on cover art
    bool  m_playlistCenterPending = false;
    float m_playlistAnim = 0.f;
    int   m_playlistFocus = 0; // index into m_playlistRows
    float m_playlistScrollY = 0.f;
    int   m_playlistTouchIndex = -1;
    float m_playlistTouchStartY = 0.f;
    float m_playlistTouchStartScroll = 0.f;
    int   m_playlistDragIndex = -1;
    float m_playlistDragOffsetY = 0.f;
    bool  m_playlistDragging = false;
    bool  m_playlistScrolling = false;
    bool  m_playlistTouchOnHandle = false;
    bool  m_playlistReorderMode = false;
    int   m_playlistReorderOrigin = -1;
    int   m_playlistReorderCurrent = -1;
    int   m_playlistMarqueeIndex = -1;
    float m_playlistMarqueeOffset = 0.f;
    float m_playlistMarqueeHold = 0.f;
    std::vector<PlaylistRow> m_playlistRows;
    std::unordered_set<std::string> m_playlistExpanded;
    std::unordered_set<std::string> m_playlistUserExpanded;
    int   m_playlistExpandPlayingIndex = -2; // -2 = never synced
    std::vector<PlaylistThumb> m_playlistThumbs;
    uint32_t m_playlistThumbClock = 0;
    struct PlaylistThumbJob;
    std::shared_ptr<PlaylistThumbJob> m_playlistThumbJob; // one decode at a time
    nxui::ThreadPool* m_threadPool = nullptr;
    nxui::Renderer* m_lastRenderer = nullptr;

    nxui::Texture m_coverTex;
    std::vector<uint8_t> m_coverBytes;
    int   m_coverTrackIndex = -1;
    std::string m_coverKey;
    bool  m_coverLoadAttempted = false;
    bool  m_playlistArtVisible = true;
    bool  m_coverFullscreen = false;
    bool  m_coverFullscreenPending = false;
    bool  m_coverFsPlaylistOpen = false;
    bool  m_coverFsPlaylistFocused = false;
    float m_coverFsPlaylistAnim = 0.f;
    bool  m_coverFsBlurCached = false; // offscreen slot 2 holds cover blur while valid
    bool  m_draggingProgress = false;
    float m_seekTarget = -1.f;   // a seek sent, shown till the song reports it (or a moment passes)
    std::chrono::steady_clock::time_point m_seekSentAt{};

    // PNG transport icons (white+alpha masks — tinted per theme).
    nxui::Texture m_iconPrev;
    nxui::Texture m_iconNext;
    nxui::Texture m_iconPlay;
    nxui::Texture m_iconPause;
    nxui::Texture m_iconRepeat;
    nxui::Texture m_iconShuffle;
    nxui::Texture m_iconPlaylist;
    nxui::Texture m_iconLeaf;
    nxui::Texture m_iconAirplane;
    struct IconsAhead {
        struct Icon {
            std::unique_ptr<std::uint8_t, void (*)(void*)> pixels{nullptr, std::free};
            int w = 0, h = 0;
        };
        std::array<Icon, 4> icons;
        std::atomic<bool> done{false};
    };
    std::shared_ptr<IconsAhead> m_iconsAhead;
    bool  m_modeIconsLoadAttempted = false;
    bool  m_musicIconsLoadAttempted = false;
    bool  m_toggleIconsLoadAttempted = false;
    std::function<std::string(const char*)> m_iconGlyphResolve;

    int   m_batteryPercent = -1;
    bool  m_batteryCharging = false;
    std::function<void(int, bool)> m_batterySampledCb;
    float m_socTemp = -1.f;
    float m_pcbTemp = -1.f;
    bool  m_hasSocTemp = false;
    bool  m_hasPcbTemp = false;
    float m_statusPollTimer = 0.f;

    bool      m_draggingSlider = false;
    ItemIndex m_draggedSlider = ItemIndex::Brightness;
    // After we write brightness, ignore hardware polls briefly so we don't fight ourselves.
    float     m_brightnessEditCooldown = 0.f;
};
