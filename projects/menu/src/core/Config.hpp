#pragma once
#include "core/AppLayoutMode.hpp"
#include "core/HomeOrientation.hpp"
#include <array>
#include <cstdint>
#include <cmath>
#include <unordered_map>
#include <limits>
#include <map>
#include <string>
#include <utility>
#include <vector>

inline constexpr int kMusicSourceSongs = 1;
inline constexpr int kMusicSourceSpotify = 2;
inline constexpr int kMusicSourceYouTube = 4;
inline constexpr int kMusicSourceAll = 7;

// Writes `text` beside `path` and swaps it in; the outgoing file becomes `backup`.
bool writeFileSwapped(const char* path, const char* backup, const std::string& text);

struct AppConfig {
    bool  musicEnabled = true;
    float musicVolume  = 0.4f;
    // 0 = songs on the SD card, 1 = Spotify through Switify.
    int   musicSource  = 0;
    float sfxVolume    = 0.7f;
    int   musicTrackIndex = 0;
    // Stable id ("track.mp3" or "Album/track.mp3"). Preferred over musicTrackIndex
    // when users add/remove/reorder files between boots.
    std::string musicTrackKey;
    float musicPositionSeconds = 0.f;
    // Theme Shop → Sounds: resume mid-track after HOME / reboot when safe.
    // Off always restarts from 0 (OGG/etc still cheap; MP3 hard-seeks skip).
    bool  musicResumePosition = true;
    bool  musicShuffle = false;
    int   musicRepeatMode = 1; // MusicRepeatMode::All
    std::vector<std::string> musicPlaylistOrder;
    int   gridColumns  = 5;
    int   gridRows     = 3;
    int   cartridgeColumns = 6; // the shelves have their own
    int   cartridgeRows    = 4;
    AppLayoutMode appLayoutMode = AppLayoutMode::Grid;
    // Flip-Grip / TATE: NWindow transform for HOME (UI stays 1280x720).
    HomeOrientation homeOrientation = HomeOrientation::Landscape0;
    // Show a Change-View sibling that cycles homeOrientationCycle.
    bool homeOrientationButton = false;
    // Bitmask of HomeOrientation values the HOME button may visit (default all).
    std::uint8_t homeOrientationCycle = kHomeOrientationCycleAll;
    // When false, portrait HOME is a dense projection of the landscape layout
    // (landscape slots stay untouched). When true, portrait keeps its own slots.
    bool separatePortraitLayout = false;
    std::string actionHintStyle = "capsules";
    // 0 = animated translation, 1 = immediate jump.
    int cursorMotionMode = 0;
    // 0 = pages slide sideways, 1 = the icons pop in, 2 = fade in, 3 = no animation,
    // 4 = fall in.
    int pageTransitionMode = 0;
    bool endlessScroll = false; // after the last page or game, the first
    bool rowSidesLow = false; // one row: the sides below the focused one, as with the logo
    std::string uiLanguageOverride = "auto";
    std::string soundPreset = "wiiu";
    bool  defaultProfileEnabled = false;
    std::string defaultProfileUid;
    // Who started the last game: HOME shows their picture when no profile is locked.
    std::string lastUserUid;
    // The side panel's buttons, top to bottom per side: the built-in ones by
    // name, software by title ID in hex (SidebarManager::arrange). Empty: the
    // usual six.
    std::vector<std::string> sidebarLeft;
    std::vector<std::string> sidebarRight;
    // Software on the panel shown with a picture of the icon packs instead of
    // its own: title ID in hex -> the picture's path.
    std::map<std::string, std::string> sidebarIcons;
    // Software kept off HOME: the views it is hidden from (homeViewBit).
    std::map<std::uint64_t, unsigned> hiddenApps;
    bool  tutorialCompleted = false;
    bool  clockUse12Hour = false;
    // Show the lock screen when the console wakes from sleep.
    bool  lockScreenEnabled = true;
    // A once instead of the same button three times.
    bool  lockSinglePress = false;
    // How the icons come back on unlock: 0 none (the lock frosts HOME as it is),
    // 1 fall in, 2 pop in, 3 fade in. With one, the lock frosts only the theme.
    int   unlockAnimation = 0;
    // Music keeps playing on the lock screen, with a card and controls.
    // Per source: bit 0 HOME's own songs, bit 1 Spotify, bit 2 YouTube (kMusicSource*).
    int   lockMusicSources = 0;
    // The theme's moving shapes, sharp over the lock screen's frost.
    bool  lockShapes = false;
    // Sleep requests only turn the backlight off while music plays.
    int   screenOffMusicSources = 0;
    bool  musicKeepsAwake = true; // no auto-sleep while music plays
    int   lockAlbumSources = 0;   // the album lock screen: cover, spinning record
    int   lockMusicModel = 2;     // what it shows: widgets::MusicStyle, but the cover alone
    // Plays on the lock screen and shows nothing of the song. A source has this
    // or the two that show it (lockMusicSources, lockAlbumSources), never both.
    int   lockHiddenSources = 0;
    // The song tile next to the profile in HOME (it was always shown).
    int   musicChipSources = kMusicSourceAll;
    // Music in space: a turntable in its menu, and what the lock screen and the
    // widgets show of it.
    bool  turntable3d = false;
    // Off: frosted panels without the shader glass or blur.
    bool  glassEffects = true;
    // Lock screen picture; empty means what is on screen, frosted.
    std::string lockPicturePath;
    // R3 "Info" toggle: show/hide the controller-button legend (Info stays).
    bool  actionHintsVisible = true;
    // HOME page chevrons beside the grid. ZL/ZR and swipe still page when off;
    // the add-page (+) and delete-page affordances stay visible.
    bool  showPageArrows = true;
    // One-row view's side buttons (switchu::sidebar::StripRow / StripAlign).
    int   homeStripRow = 0;
    int   homeStripAlign = 0;
    // One-row view's covers. Themes -> Interface.
    RowShape rowShape = RowShape::Tall;
    // The colour of each shell (kShellOwnColor and those after it).
    std::array<int, kRowShapes> shellColors = [] {
        std::array<int, kRowShapes> own;
        own.fill(kShellOwnColor);
        return own;
    }();
    // Everything with a colour takes the theme's (switchu::tones); those chosen wait.
    bool themeColors = false;
    // The player's own, of the palette: free ones (FolderPalette.hpp).
    std::vector<int> myColors;
    // RowShape::Mixed: the shell a game has, and the games with another or a colour of their own.
    RowShape usualShell = RowShape::Cartridge;
    struct GameShell { RowShape shell = RowShape::Cartridge; int color = kShellSameColor; };
    std::map<std::uint64_t, GameShell> gameShells;
    // Theme Shop → Interface: wrap newly installed titles as 3DS-style gifts.
    // On by default; only titles seen after the first catalog seed are wrapped.
    bool  giftWrapNewInstalls = true;
    // Alternate to Nintendo auto clock correction: HTTPS Date sync on boot.
    bool  webClockSyncEnabled = false;
    bool  accessibilityEnabled = true;
    bool  accessibilitySpeakHints = true;
    bool  accessibilitySpeakContextEveryFocus = false;
    bool  accessibilitySpeakPosition = true;
    int   accessibilitySpeechRate = 190;
    bool  steamGridDbEnabled = true;
    // Sub-toggles used when steamGridDbEnabled is on. Defaults keep prior
    // behaviour (artwork everywhere the focused title allows).
    bool  steamGridDbShowInGrid = true;
    bool  steamGridDbShowInDynamicLine = true;
    bool  steamGridDbShowInFolders = true;
    // Logo overlay above / beside the single-row carousel.
    bool  steamGridDbShowLogoInDynamicLine = true;
    // Fullscreen hero GPU canvas. Tiles/posters are unchanged.
    // 0 = Off (no backdrop; skip new hero downloads), 1 = Low 320×180,
    // 2 = Medium 640×360, 3 = High 1280×720. Default Medium.
    int   steamGridDbHeroQuality = 2;
    // Decode-time blur on the fullscreen hero, 0–10. 0 = off; 10 matches
    // the music-player / leave-splash frost. Default off.
    int   steamGridDbHeroBlur = 0;
    // Missing-art scan kind checklist (Settings → SteamGridDB).
    bool  steamGridDbScanHeroes = true;
    bool  steamGridDbScanLogos = true;
    bool  steamGridDbScanPosters = true;
    int   steamGridDbScanSquare = 0; // bits: 1 square cover, 2 replacement icon
    int   steamGridDbScanWide = 1;   // bits: 1 wide cover, 2 background with the logo
    bool  steamGridDbScanAll = false; // also games that already have one
    std::string steamGridDbApiKey;

    // 0 keeps the hand-made layout. The other modes are display-only
    // projections and never overwrite layout.json.
    int sortMode = 0;
    // A-Z / Recent also reorder applications that use a larger tile size.
    bool sortLargeTiles = true;
    // Colour HOME chrome icons follow single-row hero light/dark chrome when on
    // (Theme > Options). Default on — matches pre-PoloNX enjoyment.
    bool iconContrastAdapt = true;
    // Battery Saver = user-forced lite HOME path (same reclaim as Frame Tap
    // coexistence). Quick Settings + Theme Shop → Interface, synced.
    bool batterySaver = false;
    // (PoloNX's Lock view options below are unused: the fork keeps its own
    // lock screen, whose switch is lockScreenEnabled above.)
    // Hardware power short-press when Lock Screen is enabled:
    // 0 = Sleep (stock; still presents Lock before sleep when enabled)
    // 1 = Lock only (stay awake)
    // 2 = Lock then Sleep (handoff then sleep)
    int powerButtonAction = 0;
    // Sign-in on Lock: 0 Off, 1 PIN, 2 Password, 3 Pattern, 4 Combo.
    int lockAuthMode = 0;
    // Require current Sign-in secret before changing Sign-in settings.
    bool lockAuthGuardSettings = true;
    // Lock clock face id (see LockClockFonts.hpp). Empty / "theme" = theme regular.
    std::string lockScreenClockFont;
    // Lock enter/exit motion: 0 = Curtain, 1 = Dissolve, 2 = Zoom, 3 = Wipe.
    int lockScreenTransition = 0;
    // Zoom: 0 = Out (grow away), 1 = In (shrink in).
    int lockScreenZoomDir = 0;
    // Wipe exit direction: 0 = Up, 1 = Right, 2 = Down, 3 = Left.
    int lockScreenWipeDir = 1;
    // Theme Shop → Lock Screen: applying a theme with fonts may set clock face.
    bool themeLockClockFontOverride = true;
    // Theme Shop → Interface: applying a theme with icons may switch icon pack.
    bool themeIconPackOverride = true;
    // Theme Shop → Sounds: applying a theme with bundled music.
    // Override on = replace the current playlist (legacy). Off = keep the
    // user's library; optionally append theme tracks and/or start them.
    bool themeMusicOverride = true;
    bool themeMusicAddToPlaylist = true;
    bool themeMusicPlayOnApply = true;
    // Per-pack Photoshop-style HSL adjust (0.5 pivots = leave original) plus
    // Solid / Grayscale presentation toggles. matchTheme keeps pivots synced
    // to the active theme accent until the user edits HSL or turns it off.
    struct IconPackTint {
        bool enabled = false;
        bool flatten = false;
        bool grayscale = false;
        bool matchTheme = false;
        float hue = 0.5f;
        float sat = 0.5f;
        float light = 0.5f;
        int color = 0; // chosen in the palette, that those three come from; 0, none yet
    };
    std::unordered_map<std::string, IconPackTint> iconPackTints;

    IconPackTint iconPackTintFor(const std::string& packId) const {
        auto it = iconPackTints.find(packId.empty() ? "default" : packId);
        if (it != iconPackTints.end())
            return it->second;
        return {};
    }
    void setIconPackTint(const std::string& packId, const IconPackTint& tint) {
        const std::string id = packId.empty() ? "default" : packId;
        if (!tint.enabled && !tint.flatten && !tint.grayscale && !tint.matchTheme
            && std::fabs(tint.hue - 0.5f) < 0.0005f
            && std::fabs(tint.sat - 0.5f) < 0.0005f
            && std::fabs(tint.light - 0.5f) < 0.0005f) {
            iconPackTints.erase(id);
            return;
        }
        iconPackTints[id] = tint;
    }
    std::vector<std::pair<std::uint64_t, std::uint64_t>> lastOpened;
    std::uint64_t lastOpenedSequence = 0;

    std::uint64_t lastOpenedAt(std::uint64_t titleId) const {
        for (const auto& entry : lastOpened)
            if (entry.first == titleId) return entry.second;
        return 0;
    }
    void noteOpened(std::uint64_t titleId) {
        for (const auto& entry : lastOpened)
            lastOpenedSequence = std::max(lastOpenedSequence, entry.second);
        if (lastOpenedSequence != std::numeric_limits<std::uint64_t>::max())
            ++lastOpenedSequence;
        for (auto& entry : lastOpened) {
            if (entry.first == titleId) {
                entry.second = lastOpenedSequence;
                return;
            }
        }
        lastOpened.emplace_back(titleId, lastOpenedSequence);
    }

    std::string themePreset = "Default Light";
    // HOME sidebar glyph pack under romfs:/icons/<id>/.
    // Missing files fall back to the "default" pack.
    std::string iconPack = "default";
    // See switchu::folders::kFolderStyle*. Applies to every folder tile.
    int folderStyle = 0;
    // First-game icon overlay. Ignored by Classic (the mosaic is the cover).
    bool folderShowCover = false;
    // Card case only: an open folder is the case, open, on its grid; and the
    // borders of its games there (folderShell()).
    bool folderCaseOpen = true;
    int  folderCaseShell = 1;
    // Layout when opening a folder: 0 = Auto (keep current), 1 = Grid,
    // 2 = Single-row. Does not change the HOME layout preference on its own.
    int folderDefaultView = 0;

    // Automatic day/night theme switching.
    std::string autoThemeMode = "off";       // "off" | "manual" | "geo" | "random" | "schedule"
    // The rotation ("random", "schedule"): preset ids, each with the hour it
    // starts at (by the hour), and what is left of the random round.
    std::vector<std::string> autoThemeRotation;
    std::vector<int>         autoThemeRotationHours;
    std::vector<std::string> autoThemeRotationBag;
    std::string autoThemeDayPreset;          // preset id/name used during the day
    std::string autoThemeNightPreset;        // preset id/name used during the night
    int         autoThemeDayStartHour = 7;   // manual boundary [0..23]
    int         autoThemeNightStartHour = 19;// manual boundary [0..23]
    // Cached IP-geolocated position for the geolocation mode.
    bool        autoThemeGeoResolved = false;
    double      autoThemeGeoLat = 0.0;       // degrees, north positive
    double      autoThemeGeoLon = 0.0;       // degrees, east positive
    std::string autoThemeGeoCity;            // human-readable resolved location

    bool load();

    bool save() const;

    static constexpr const char* kConfigDir  = "sdmc:/config/SwitchU";
    static constexpr const char* kConfigPath = "sdmc:/config/SwitchU/settings.json";
    // The copy that was current before the last save. Read only when the live
    // settings file is missing or does not parse.
    static constexpr const char* kBackupPath = "sdmc:/config/SwitchU/settings.json.bak";
};
