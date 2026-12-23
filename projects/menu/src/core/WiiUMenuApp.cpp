#include <switchu/control_cache.hpp>
#include "WiiUMenuApp.hpp"
#include <nxui/third_party/stb/stb_image.h>
#include <switchu/operation_mode.hpp>
#include "UiMetrics.hpp"
#include "icons/IconPackManager.hpp"
#include "icons/PackGlyphs.hpp"
#include <switchu/sd_commit.hpp>
#include "widgets/GlossyIcon.hpp"
#include "widgets/FolderPalette.hpp"
#include "widgets/LockClockFonts.hpp"
#include "settings/tabs/TabBuilders.hpp" // formatBytes
#include "themeshop/ThemeHttp.hpp"
#include <nxui/core/Animation.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/SharedFonts.hpp>
#include "DebugLog.hpp"
#include "PerfProbe.hpp"
#include <nxui/core/ImageDecode.hpp>
#include "HeapControl.hpp"
#include "bluetooth/BluetoothManager.hpp"
#include "LeaveFrameCache.hpp"
#include "screen_fit.hpp"
#include <switch.h>
#ifdef SWITCHU_MENU
#include "smi_commands.hpp"
#include <switchu/pctl_honor.hpp>
#endif
#include "core/LockPasswordStore.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <string>
#include <chrono>
#include <vector>
#include <algorithm>
#include <cctype>
#include <unordered_map>
#include <unordered_set>
#include <fstream>
#include <sstream>
#include <filesystem>
#include <nlohmann/json.hpp>
#include <system_error>
#include <tuple>
#include <ctime>
#include <random>
#include <optional>
#include <limits>

#ifndef SWITCHU_HOMEBREW
extern "C" u64 __nx_vi_layer_id;
#endif

namespace {

// First empty slot not covered by a multi-cell tile anchored earlier (those
// cells also hold 0). Returns slots.size() when none is free.
template <typename SpanOf>
std::size_t firstFreeSlot(const std::vector<std::uint64_t>& slots, int columns,
                          int perPage, bool grid, SpanOf spanOf) {
    const int rows = std::max(1, perPage / std::max(1, columns));
    std::vector<bool> covered(slots.size(), false);
    if (grid) {
        for (std::size_t index = 0; index < slots.size(); ++index) {
            if (slots[index] == 0) continue;
            const auto [spanColumns, spanRows] = spanOf(slots[index]);
            if (spanColumns <= 1 && spanRows <= 1) continue;
            const int local = static_cast<int>(index) % perPage;
            if (local % columns + spanColumns > columns) continue;
            if (local / columns + spanRows > rows) continue;
            for (int dy = 0; dy < spanRows; ++dy)
                for (int dx = 0; dx < spanColumns; ++dx) {
                    const std::size_t cell = index + static_cast<std::size_t>(dy * columns + dx);
                    if (cell < covered.size()) covered[cell] = true;
                }
        }
    }
    for (std::size_t index = 0; index < slots.size(); ++index)
        if (slots[index] == 0 && !covered[index]) return index;
    return slots.size();
}

#ifdef SWITCHU_MENU
std::optional<std::uint64_t> queryApplicationPlaytimeSeconds(std::uint64_t titleId) {
    if (titleId == 0) return std::nullopt;
    PdmApplicationPlayStatistics statistics{};
    s32 total = 0;
    const u64 applicationId = titleId;
    const Result result = appletQueryApplicationPlayStatistics(
        &statistics, &applicationId, 1, &total);
    if (R_FAILED(result) || total <= 0 || statistics.application_id != titleId)
        return std::nullopt;
    constexpr std::uint64_t kNanosecondsPerSecond = 1000000000ULL;
    return statistics.playtime / kNanosecondsPerSecond;
}

// One user's time in one software (the console's count).
std::optional<std::uint64_t> queryUserPlaySeconds(std::uint64_t titleId, AccountUid uid) {
    std::optional<std::uint64_t> seconds;
    if (titleId == 0 || R_FAILED(pdmqryInitialize())) return seconds;
    PdmPlayStatistics stats{};
    if (R_SUCCEEDED(pdmqryQueryPlayStatisticsByApplicationIdAndUserAccountId(titleId, uid, false, &stats)))
        seconds = stats.playtime / 1000000000ULL;
    pdmqryExit();
    return seconds;
}

// Every software a user has played, with their time in it.
std::vector<switchu::medals::GameTime> queryUserPlay(AccountUid uid, const std::vector<std::uint64_t>& installed,
                                                     bool& read) {
    std::vector<switchu::medals::GameTime> out;
    for (const PlayRecord& r : loadMyPlayHistory(uid, installed, &read)) out.push_back({r.titleId, r.seconds});
    return out;
}
#endif

static constexpr const char* kLayoutPath = "sdmc:/config/SwitchU/layout.json";
static constexpr const char* kLayoutBackupPath = "sdmc:/config/SwitchU/layout.json.bak";
static constexpr int kMinHomePages = 1;
// HOME's own pages (ZR on the last one adds one). Not the folders' 8: a
// library spread over 10 pages already had no way to add a blank one.
static constexpr int kMaxHomePages = 20;
static constexpr const char* kBuiltInSoundPreset = "wiiu";

static constexpr float kGridRectX = 0.f;
static constexpr float kGridRectY = 90.f;
static constexpr float kGridRectW = 1280.f;
static constexpr float kGridRectH = 540.f;
// The profile tile keeps the clock / battery height but stays square, so the
// HUD row reads as one set of chips while the avatar is not stretched.
// HUD tiles match the side panel's buttons (70).
static constexpr float kProfileLockWidth = 70.f;
static constexpr float kProfileLockHeight = 70.f;

static const nxui::Rect kFolderGridRect{kGridRectX, 148.f, kGridRectW, 470.f};
static constexpr float kFolderPanelPadX = 22.f;
static constexpr float kFolderPanelPadY = 16.f;
// The title pill sits at y=630 below the folder grid.
static constexpr float kFolderPanelMaxBottom = 622.f;
// The folder title floats just above the panel; the top HUD is hidden then.
static constexpr float kFolderHeaderGap  = 10.f;
static constexpr float kFolderHeaderMinY = 14.f;
static constexpr float kFolderHeaderSlide = 14.f;

// Icons start once the panel has taken shape, and on close they are all back
// inside the tile by the time the panel has shrunk into it.
static constexpr float kFolderZoomCascadeDelay   = 0.12f;
static constexpr float kFolderZoomCascadeStagger = 0.20f;
static constexpr float kFolderCloseStagger       = 0.10f;

static constexpr float kGridBaseCellW = 150.f;
static constexpr float kGridBaseCellH = 150.f;
static constexpr float kGridBasePadX  = 20.f;
static constexpr float kGridBasePadY  = 16.f;

GridModel compactDynamicLineEntries(const GridModel& source) {
    GridModel compacted;
    for (const auto& entry : source.entries()) {
        if (entry.kind == GridEntryKind::Empty ||
            entry.kind == GridEntryKind::WidgetContinuation)
            continue;
        compacted.addEntry(entry);
    }
    // Single-row view: omit trailing empty pads (they stay useful in grid).
    return compacted;
}

bool isPackageSoundPreset(const std::string& preset) {
    return preset.rfind("package:", 0) == 0;
}

bool pathExists(const std::string& path) {
    std::error_code ec;
    return std::filesystem::exists(path, ec);
}

bool directoryExists(const std::string& path) {
    std::error_code ec;
    return std::filesystem::is_directory(path, ec);
}


bool isMp3Filename(const std::string& name) {
    if (name.size() < 4)
        return false;
    const auto ext = name.substr(name.size() - 4);
    return ext == ".mp3" || ext == ".MP3";
}

std::vector<uint8_t> readBinaryFileLimited(const std::string& path, size_t maxBytes = 2 * 1024 * 1024) {
    std::ifstream f(path, std::ios::binary);
    if (!f)
        return {};
    f.seekg(0, std::ios::end);
    const auto sz = static_cast<size_t>(f.tellg());
    if (sz == 0 || sz > maxBytes)
        return {};
    f.seekg(0, std::ios::beg);
    std::vector<uint8_t> bytes(sz);
    f.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(sz));
    if (!f)
        return {};
    return bytes;
}

std::vector<uint8_t> loadAlbumFolderCover(const std::string& albumDir) {
    static const char* kNames[] = {
        "cover.jpg", "cover.png", "folder.jpg", "folder.png",
        "AlbumArt.jpg", "AlbumArt.png", "albumart.jpg", "albumart.png"
    };
    for (const char* name : kNames) {
        auto bytes = readBinaryFileLimited(albumDir + "/" + name);
        if (!bytes.empty())
            return bytes;
    }
    return {};
}

void sortMusicTrackNames(std::vector<std::string>& names) {
    std::sort(names.begin(), names.end(), [](const std::string& left, const std::string& right) {
        const bool leftIsHome = (left == "home.mp3" || left == "home.MP3");
        const bool rightIsHome = (right == "home.mp3" || right == "home.MP3");
        if (leftIsHome != rightIsHome)
            return leftIsHome;
        return left < right;
    });
}

std::string resolveAudioOverridePath(const std::string& preferredBase,
                                    const std::string& fallbackBase,
                                    const char* relativePath) {
    if (!preferredBase.empty()) {
        const std::string preferredPath = preferredBase + "/" + relativePath;
        if (pathExists(preferredPath))
            return preferredPath;
    }
    return fallbackBase + "/" + relativePath;
}

std::string installedThemePathFromPackagePreset(const std::string& preset) {
    if (!isPackageSoundPreset(preset))
        return {};

    return ThemePreset::resolveInstalledThemePath(preset);
}

// Keep enough side/top clearance so large grids do not overlap HUD/side buttons.
static constexpr float kGridSafeSideMargin = 220.f;

// Contextual action capsules, bottom-right.
static constexpr float kHintIconScale = ui::fontScale(ui::kHintIconPx, ui::kIconFontPx);
static constexpr float kHintTextScale = ui::fontScale(ui::kCaptionPx, ui::kSmallFontPx);
static constexpr float kHintCapH      = 30.f;
static constexpr float kHintCapPadX   = 12.f;
static constexpr float kHintIconGap   = 6.f;
static constexpr float kHintCapGap    = 8.f;
static constexpr float kHintRowGap    = 4.f;
static constexpr float kHintEdgeX     = ui::kMargin;
static constexpr float kHintEdgeY     = ui::kMargin;
// Stop short of the page dots, centred and reaching x = 721 at eight pages.
static constexpr int   kHintMaxItems  = 8;
static constexpr float kHintWidthDur  = 0.22f;
static constexpr float kHintSwapDur   = 0.18f;

// Page arrows flanking the grid (~60% of the old triangle).
static constexpr float kPageArrowInset = 152.f;
static constexpr float kPageArrowW     = 32.f;
static constexpr float kPageArrowH     = 43.f;
static constexpr float kPageArrowFade  = 0.20f;
static constexpr float kPageArrowKick  = 0.32f;
static constexpr float kAddPageHoldDur = 1.0f;

static constexpr float kGridSafeTopBottomMargin = 20.f;

std::string titleIdToHex(uint64_t v) {
    char buf[17] = {};
    std::snprintf(buf, sizeof(buf), "%016llX", (unsigned long long)v);
    return std::string(buf);
}

bool hexToTitleId(const std::string& s, uint64_t& out) {
    if (s.empty()) {
        out = 0;
        return false;
    }
    char* end = nullptr;
    unsigned long long v = std::strtoull(s.c_str(), &end, 16);
    if (end == s.c_str() || *end != '\0') {
        out = 0;
        return false;
    }
    out = (uint64_t)v;
    return true;
}

int hexNibble(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

bool hexToAccountUid(const std::string& s, AccountUid& out) {
    if (s.size() != 32)
        return false;

    AccountUid uid{};
    for (int part = 0; part < 2; ++part) {
        uint64_t value = 0;
        for (int i = 0; i < 16; ++i) {
            int nibble = hexNibble(s[(size_t)(part * 16 + i)]);
            if (nibble < 0)
                return false;
            value = (value << 4) | (uint64_t)nibble;
        }
        uid.uid[part] = value;
    }

    if (!accountUidIsValid(&uid))
        return false;
    out = uid;
    return true;
}

std::string accountUidToHex(const AccountUid& uid) {
    char buf[33] = {};
    std::snprintf(buf, sizeof(buf), "%016llX%016llX",
                  (unsigned long long)uid.uid[0],
                  (unsigned long long)uid.uid[1]);
    return std::string(buf);
}

const char* safeTag(const nxui::Widget* widget) {
    if (!widget || widget->tag().empty())
        return "<none>";
    return widget->tag().c_str();
}

std::string utf8Codepoint(uint32_t cp) {
    std::string out;
    if (cp <= 0x7F) {
        out.push_back((char)cp);
    } else if (cp <= 0x7FF) {
        out.push_back((char)(0xC0 | (cp >> 6)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back((char)(0xE0 | (cp >> 12)));
        out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    } else {
        out.push_back((char)(0xF0 | (cp >> 18)));
        out.push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    }
    return out;
}

std::string buttonGlyph(nxui::Button button) {
    switch (button) {
        case nxui::Button::A: return utf8Codepoint(0xE0E0);
        case nxui::Button::B: return utf8Codepoint(0xE0E1);
        case nxui::Button::X: return utf8Codepoint(0xE0E2);
        case nxui::Button::Y: return utf8Codepoint(0xE0E3);
        case nxui::Button::L: return utf8Codepoint(0xE0E4);
        case nxui::Button::R: return utf8Codepoint(0xE0E5);
        case nxui::Button::ZL: return utf8Codepoint(0xE0E6);
        case nxui::Button::ZR: return utf8Codepoint(0xE0E7);
        case nxui::Button::Plus: return utf8Codepoint(0xE0F1);
        case nxui::Button::Minus: return utf8Codepoint(0xE0F2);
        case nxui::Button::LStick: return utf8Codepoint(0xE0C4);
        case nxui::Button::RStick: return utf8Codepoint(0xE0C5);
        default: return {};
    }
}

std::string dpadGlyph() {
    return utf8Codepoint(0xE0EA);
}

bool appEntriesRefreshEquivalent(const AppEntry& a, const AppEntry& b) {
    return a.id == b.id &&
           a.title == b.title &&
           a.titleId == b.titleId &&
           a.viewFlags == b.viewFlags &&
           a.userRequired == b.userRequired &&
           a.startupUserKnown == b.startupUserKnown &&
           a.startupUserAccount == b.startupUserAccount &&
           a.startupUserAccountOption == b.startupUserAccountOption &&
           a.kind == b.kind &&
           a.folderId == b.folderId &&
           a.folderPreviewCount == b.folderPreviewCount &&
           a.folderColorIndex == b.folderColorIndex &&
           a.folderCoverTitleId == b.folderCoverTitleId &&
           a.widgetId == b.widgetId &&
           a.widgetType == b.widgetType &&
           a.widgetColumns == b.widgetColumns &&
           a.widgetRows == b.widgetRows &&
           a.widgetAssetRef == b.widgetAssetRef;
}

// The same tile in the same place. What may still differ is what it says: a
// name, the view flags, who may start it.
bool appEntriesSameTile(const AppEntry& a, const AppEntry& b) {
    return a.id == b.id &&
           a.titleId == b.titleId &&
           a.kind == b.kind &&
           a.folderId == b.folderId &&
           a.folderPreviewCount == b.folderPreviewCount &&
           a.folderColorIndex == b.folderColorIndex &&
           a.folderCoverTitleId == b.folderCoverTitleId &&
           a.widgetId == b.widgetId &&
           a.widgetType == b.widgetType &&
           a.widgetColumns == b.widgetColumns &&
           a.widgetRows == b.widgetRows &&
           a.widgetAssetRef == b.widgetAssetRef;
}

bool gridModelsSameTiles(const GridModel& a, const GridModel& b) {
    if (a.count() != b.count())
        return false;
    for (int i = 0; i < a.count(); ++i) {
        if (!appEntriesSameTile(a.at(i), b.at(i)))
            return false;
    }
    return true;
}

bool gridModelsRefreshEquivalent(const GridModel& a, const GridModel& b) {
    if (a.count() != b.count())
        return false;
    for (int i = 0; i < a.count(); ++i) {
        if (!appEntriesRefreshEquivalent(a.at(i), b.at(i)))
            return false;
    }
    return true;
}

} // namespace

// Official user drop folder (not the bundled wiiu sound preset).
static constexpr const char* kUserMusicDir = "sdmc:/switch/SwitchU/music";

void ensureUserMusicDirectory() {
    std::error_code ec;
    std::filesystem::create_directories(kUserMusicDir, ec);
    if (ec)
        DebugLog::log("[audio] create user music dir failed: %s (%s)",
                      kUserMusicDir, ec.message().c_str());
}

// Shared with WiiUMenuAppSettings.cpp (theme Apply music merge). Kept outside
// the anonymous namespace so the Settings TU can link them.
size_t appendMp3TracksFromDir(AudioManager& audio,
                              const std::string& musicDir,
                              const std::string& albumFolder) {
    std::error_code ec;
    if (!std::filesystem::is_directory(musicDir, ec))
        return 0;
    std::vector<std::string> rootTracks;
    ec.clear();
    for (const auto& entry : std::filesystem::directory_iterator(musicDir, ec)) {
        if (ec)
            break;
        std::error_code entryEc;
        if (!entry.is_regular_file(entryEc))
            continue;
        const auto name = entry.path().filename().string();
        if (name.empty() || name[0] == '.' || !isMp3Filename(name))
            continue;
        rootTracks.push_back(name);
    }
    sortMusicTrackNames(rootTracks);
    size_t loaded = 0;
    for (const auto& t : rootTracks) {
        if (audio.loadTrack(musicDir + "/" + t, albumFolder))
            ++loaded;
    }
    return loaded;
}

// Root .mp3s + album subfolders (folder.jpg / embedded art). Used for the
// active sound-preset library and the user drop folder.
struct MusicLibraryLoadResult {
    size_t tracks = 0;
    size_t albums = 0;
};

MusicLibraryLoadResult loadMusicLibraryFromDir(AudioManager& audio,
                                               const std::string& musicDir) {
    MusicLibraryLoadResult result;
    std::error_code ec;
    if (!std::filesystem::is_directory(musicDir, ec))
        return result;

    std::vector<std::string> rootTracks;
    std::vector<std::string> albumFolders;
    ec.clear();
    for (const auto& entry : std::filesystem::directory_iterator(musicDir, ec)) {
        if (ec)
            break;
        const auto name = entry.path().filename().string();
        if (name.empty() || name[0] == '.')
            continue;
        std::error_code entryEc;
        if (entry.is_directory(entryEc)) {
            albumFolders.push_back(name);
        } else if (entry.is_regular_file(entryEc) && isMp3Filename(name)) {
            rootTracks.push_back(name);
        }
    }
    sortMusicTrackNames(rootTracks);
    std::sort(albumFolders.begin(), albumFolders.end());

    for (const auto& t : rootTracks) {
        if (audio.loadTrack(musicDir + "/" + t))
            ++result.tracks;
    }
    for (const auto& folder : albumFolders) {
        const std::string albumDir = musicDir + "/" + folder;
        std::vector<std::string> albumTracks;
        ec.clear();
        for (const auto& entry : std::filesystem::directory_iterator(albumDir, ec)) {
            if (ec)
                break;
            std::error_code entryEc;
            if (!entry.is_regular_file(entryEc))
                continue;
            const auto name = entry.path().filename().string();
            if (isMp3Filename(name))
                albumTracks.push_back(name);
        }
        if (albumTracks.empty())
            continue;
        sortMusicTrackNames(albumTracks);
        auto cover = loadAlbumFolderCover(albumDir);
        if (!cover.empty())
            audio.setFolderCover(folder, std::move(cover));
        size_t albumLoaded = 0;
        for (const auto& t : albumTracks) {
            if (audio.loadTrack(albumDir + "/" + t, folder))
                ++albumLoaded;
        }
        if (albumLoaded == 0)
            continue;
        result.tracks += albumLoaded;
        ++result.albums;
        // If no folder.jpg, reuse the first track APIC as the album thumb.
        if (!audio.folderCoverArt(folder)) {
            for (const auto& track : audio.tracks()) {
                if (track.albumFolder == folder && !track.coverArt.empty()) {
                    audio.setFolderCover(folder, track.coverArt);
                    break;
                }
            }
        }
    }
    return result;
}

std::string resolveThemeSoundBase(const std::string& installPath) {
    if (installPath.empty())
        return {};

    const std::string directSfx = installPath + "/sfx";
    const std::string directMusic = installPath + "/music";
    const std::string soundsRoot = installPath + "/sounds";

    const bool hasDirect = directoryExists(directSfx) || directoryExists(directMusic);
    if (hasDirect)
        return installPath;
    if (directoryExists(soundsRoot))
        return soundsRoot;
    return {};
}


WiiUMenuApp::WiiUMenuApp() {}
WiiUMenuApp::~WiiUMenuApp() {
    rootBox().clearChildren();
}

void WiiUMenuApp::setTutorialStartupFade(bool enabled) {
    m_tutorialStartupFade = enabled;
}

#ifdef SWITCHU_MENU
void WiiUMenuApp::setStartupStatus(const switchu::smi::SystemStatus& status, bool fastReturn,
                                   bool lockScreen, bool consoleBoot) {
    m_consoleBoot = consoleBoot;
    m_launcher.setStartupStatus(status.suspended_app_id, status.app_running);
    m_startupFailure = status.last_failure;
    m_fastReturnRequested = fastReturn || status.suspended_app_id != 0;
    m_lockScreenOnStart = lockScreen;
    // HOME (or wake) straight out of a title, not a return from Album & co.
    m_startFromGame = !fastReturn && status.suspended_app_id != 0;
    m_appletReturn = fastReturn;
    // Public HTTPS Date once per console boot (PoloNX). HOME restarts after
    // homebrew; the daemon keeps the session flag and the RTC keeps ticking.
    // A lock wake often has a dead time:s session: allow the sync then.
    if (!lockScreen && (status.web_clock_synced || !consoleBoot)) {
        m_webClockBootSyncStarted = true;
        DebugLog::log("[boot] skip public clock sync (synced=%u consoleBoot=%d)",
                      static_cast<unsigned>(status.web_clock_synced), consoleBoot ? 1 : 0);
    }
}
#endif

bool WiiUMenuApp::presentInitialFrame(nxui::Renderer& ren) {
#ifdef SWITCHU_MENU
    // Lock launch: solid plate only — no Lock leave splash (clock/hero always
    // drift from any capture). Live Lock paints as soon as init finishes.
    if (m_startLocked) {
        ren.drawRect({0.f, 0.f, 1280.f, 720.f}, nxui::Color(0.04f, 0.06f, 0.09f, 1.f));
        m_leaveSplashDrawn = true;
        m_leaveSplashPhase = LeaveSplashPhase::None;
        m_leaveSplashFade = 0.f;
        DebugLog::log("[leave] LockScreen — solid plate (no lock splash)");
        return true;
    }

    if (!m_fastReturnRequested)
        return false;

    m_bgPreloadFuture = m_threadPool.submit([this]() {
        std::ifstream memo(kBackgroundMemoPath);
        std::getline(memo, m_bgMemoPath);
        if (m_bgMemoPath.empty())
            return;
        int w = 0, h = 0, channels = 0;
        stbi_uc* pixels = stbi_load(m_bgMemoPath.c_str(), &w, &h, &channels, 4);
        if (!pixels)
            return;
        // Larger ones are scaled by the usual path.
        if (w > 0 && h > 0 && w <= 1280 && h <= 1280) {
            m_bgPreloadRgba.assign(pixels, pixels + static_cast<std::size_t>(w) * h * 4);
            m_bgPreloadW = w;
            m_bgPreloadH = h;
            m_bgPreloadPath = m_bgMemoPath;
        }
        stbi_image_free(pixels);
    });

    // Its own thread; the first frame's poll then finds the song and its cover.
    m_switify.start();
    m_youtube.start();
    // Ahead of the rest: onCreate() waits for this one first.
    m_startupData = m_threadPool.submit([this]() { loadStartupData(); });
    m_presetsPrefetch = m_threadPool.submit([this]() {
        m_prefetchedUserPresets = ThemePreset::loadUserPresets();
        m_prefetchedPackages = ThemePreset::loadInstalledPackages();
    });
    {
        std::ifstream memo(kGlyphMemoPath);
        std::getline(memo, m_glyphMemo[0]);
        std::getline(memo, m_glyphMemo[1]);
    }
    // Each size on its own worker. FreeType allows that for separate faces as
    // long as they are opened one at a time.
    const auto warmFont = [this](int slot, int size, bool icons) {
        const std::uint64_t started = armGetSystemTick();
        const std::string dir = std::string(SD_ASSETS) + "/fonts/";
        // What HOME's labels are made of. Each letter is slow the first time
        // it is drawn (DejaVu's hinting), and then cached in the font.
        static const char kWarm[] =
            " ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789"
            ".,:!?'()-/%áéíóúñ";
        TTF_Font* font = nullptr;
        {
            std::lock_guard lock(m_fontOpenMutex);
            font = TTF_OpenFont((dir + "DejaVuSans.ttf").c_str(), size);
            if (icons)
                m_preFonts[2] = TTF_OpenFont((dir + "switch_icons.ttf").c_str(), 24);
        }
        if (font) {
            // The letters the last starts needed; all of them the first time.
            const std::string& learned = m_glyphMemo[slot];
            if (SDL_Surface* drawn = TTF_RenderUTF8_Blended(
                    font, learned.empty() ? kWarm : learned.c_str(), SDL_Color{255, 255, 255, 255}))
                SDL_FreeSurface(drawn);
        }
        m_preFonts[slot] = font;
        DebugLog::log("[init] font %d opened and warmed on a worker in %lums", size,
                      static_cast<unsigned long>(
                          armTicksToNs(armGetSystemTick() - started) / 1'000'000ULL));
    };
    // HOME's text uses the console's shared fonts; DejaVu is only their
    // fallback when those fail. Warming DejaVu here cost ~1.1 s that
    // loadResources() waited on before closing it unused: open only the icons.
    if (nxui::shared_fonts::ensureLoaded()) {
        m_fontPreload = m_threadPool.submit([this]() {
            std::lock_guard lock(m_fontOpenMutex);
            m_preFonts[2] = TTF_OpenFont(
                (std::string(SD_ASSETS) + "/fonts/switch_icons.ttf").c_str(), 24);
        });
    } else {
        m_fontPreload = m_threadPool.submit([warmFont]() { warmFont(0, 24, true); });
        m_fontPreload2 = m_threadPool.submit([warmFont]() { warmFont(1, 18, false); });
    }

    {
        std::ifstream memo(kSidebarMemoPath);
        m_sidebarMemoText.assign(std::istreambuf_iterator<char>(memo), std::istreambuf_iterator<char>());
    }
    // Custom icons dir, the sidebar's pack, the adjust, the pack itself: a line
    // each, as buildGrid() writes them.
    std::string memoLines[4];
    {
        std::istringstream lines(m_sidebarMemoText);
        for (auto& line : memoLines)
            std::getline(lines, line);
    }
    switchu::icons::HslAdjust memoHsl;
    int enabled = 0, flatten = 0, grayscale = 0;
    const bool memoRead = std::sscanf(memoLines[2].c_str(), "%d %f %f %f %d %d", &enabled,
                                      &memoHsl.hue, &memoHsl.sat, &memoHsl.light,
                                      &flatten, &grayscale) == 6;
    memoHsl.enabled = enabled != 0;
    memoHsl.flatten = flatten != 0;
    memoHsl.grayscale = grayscale != 0;
    m_earlyAssets = m_threadPool.submit([this, memoRead, memoHsl, custom = memoLines[0],
                                         pack = memoLines[1]]() {
        const std::uint64_t started = armGetSystemTick();
        if (memoRead)
            m_sidebar.predecodeAssets(SD_ASSETS, custom, pack, memoHsl);
        static const char* const kFiles[] = {
            "gamecard.png", "page_arrow_left.png", "page_arrow_right.png",
            "widget_battery_switch.png", "widget_battery_joycon_left.png",
            "widget_battery_joycon_right.png", "widget_battery_pro.png", "gift.png",
        };
        for (const char* file : kFiles) {
            PreTexture pre;
            pre.path = std::string(SD_ASSETS) + "/icons/default/" + file;
            int channels = 0;
            if (stbi_uc* pixels = stbi_load(pre.path.c_str(), &pre.w, &pre.h, &channels, 4)) {
                if (pre.w > 0 && pre.h > 0) {
                    pre.rgba.assign(pixels, pixels + static_cast<std::size_t>(pre.w) * pre.h * 4);
                    m_preTextures.push_back(std::move(pre));
                }
                stbi_image_free(pixels);
            }
        }
        DebugLog::log("[init] sidebar icons and fixed pictures decoded on a worker in %lums",
                      static_cast<unsigned long>(
                          armTicksToNs(armGetSystemTick() - started) / 1'000'000ULL));
    }).share();
    if (memoRead && !memoLines[3].empty())
        m_glyphPredecode = m_threadPool.submit([memoHsl, pack = memoLines[3]]() {
            switchu::icons::predecodePackGlyphs(SD_ASSETS, pack, memoHsl);
        });

    LeaveFrameImage image;
    if (LeaveFrameCache::load(m_leaveSession, image) && image.valid()
        && m_leaveSplashTex.loadFromPixels(app().gpu(), ren,
                                           image.rgba.data(), image.width, image.height)) {
        // At HOME's own size: the live grid fades in under it 1:1. (A 1.02
        // punch easing to 1.0 during the crossfade made the tiles swell and
        // shrink against the live ones.)
        ren.drawTexture(&m_leaveSplashTex, {0.f, 0.f, 1280.f, 720.f});
        m_leaveSplashDrawn = true;
        m_leaveSplashPhase = LeaveSplashPhase::Hold;
        m_leaveSplashHoldRemaining = kLeaveSplashHoldDur;
        m_leaveSplashFade = 1.f;
        m_leaveMotionFreezePending = true;
        DebugLog::log("[leave] splash %dx%d page=%d folder=%u focus=%016lX",
                      image.width, image.height, m_leaveSession.page,
                      m_leaveSession.openFolderId,
                      static_cast<unsigned long>(m_leaveSession.focusTitleId));
    } else {
        // No cached frame — still avoid pure black while onCreate runs.
        ren.drawRect({0.f, 0.f, 1280.f, 720.f}, nxui::Color(0.07f, 0.12f, 0.18f, 1.f));
        m_leaveSplashDrawn = true;
        m_leaveSplashPhase = LeaveSplashPhase::None;
        m_leaveSplashFade = 0.f;
        releaseLeaveSplashGpu("fallback");
        DebugLog::log("[leave] splash fallback solid");
    }

    // Straight out of a title the screen still shows its last frame.
    if (m_startFromGame)
        loadGameFrame(ren);
    if (m_lockScreenOnStart) {
        // Waking: that frame as it was, the lock then comes in whole over it
        // (dimmed alone first, it read as a step of its own).
        if (m_gameFrameTex.valid() && !m_sleepPrepare)
            ren.drawTexture(&m_gameFrameTex, {0.f, 0.f, 1280.f, 720.f});
        else
            ren.drawRect({0.f, 0.f, 1280.f, 720.f}, nxui::Color(0.f, 0.f, 0.f, 1.f));
    } else if (m_gameFrameTex.valid()) {
        // Going to HOME: the title's frame shrinks away over the HOME snapshot.
        // These frames are presented here, before the menu starts loading,
        // because nothing can animate while it loads. (From HomeNX.)
        auto centered = [](float scale) {
            const float w = 1280.f * scale, h = 720.f * scale;
            return nxui::Rect{(1280.f - w) * 0.5f, (720.f - h) * 0.5f, w, h};
        };
        const nxui::Color base = m_leaveSplashTex.valid()
            ? nxui::Color(0.f, 0.f, 0.f, 1.f)
            : nxui::Color(0.07f, 0.12f, 0.18f, 1.f);
        const std::uint64_t start = armGetSystemTick();
        for (;;) {
            const float t = std::min(
                1.f, armTicksToNs(armGetSystemTick() - start) / 1e9f / kGameFrameRevealDur);
            const float e = nxui::Easing::outCubic(t);
            ren.drawRect({0.f, 0.f, 1280.f, 720.f}, base);
            // Settles at 1.0, the scale the splash holds and fades at.
            if (m_leaveSplashTex.valid())
                ren.drawTexture(&m_leaveSplashTex, centered(1.04f - 0.04f * e),
                                nxui::Color::white().withAlpha(e));
            if (t < 1.f)
                ren.drawTexture(&m_gameFrameTex, centered(1.f - 0.14f * e),
                                nxui::Color::white().withAlpha(1.f - e));
            if (t >= 1.f)
                break; // Application presents this last frame
            ren.endFrame();
            app().gpu().endFrame();
            app().gpu().beginFrame();
            ren.beginFrame();
        }
        m_gameFrameTex = nxui::Texture{};
    } else if (m_appletReturn && m_leaveSplashTex.valid()) {
        // Back from a system applet: HOME comes up out of the black it left in
        // (leaveToNative), the way back of the same fade.
        const std::uint64_t start = armGetSystemTick();
        for (;;) {
            const float t = std::min(
                1.f, armTicksToNs(armGetSystemTick() - start) / 1e9f / kNativeLeaveDur);
            ren.drawRect({0.f, 0.f, 1280.f, 720.f}, nxui::Color(0.f, 0.f, 0.f, 1.f));
            ren.drawTexture(&m_leaveSplashTex, {0.f, 0.f, 1280.f, 720.f},
                            nxui::Color::white().withAlpha(nxui::Easing::inOutQuad(t)));
            if (t >= 1.f)
                break; // Application presents this last frame
            ren.endFrame();
            app().gpu().endFrame();
            app().gpu().beginFrame();
            ren.beginFrame();
        }
    }
    return true;
#else
    (void)ren;
    return false;
#endif
}

void WiiUMenuApp::scheduleLeaveCapture(std::function<void()> afterCapture,
                                       std::uint64_t previewSuspendedTitleId) {
    // Title launch (not resume): lock green pulse, blue cursor, and session focus to
    // the launching title before this frame renders. Without that, a fast
    // Spharia↔MPO hop can capture the previous tile's focus while the green
    // outline already moved.
    if (previewSuspendedTitleId != 0)
        previewLeaveCaptureTitle(previewSuspendedTitleId);
    else
        m_leaveCaptureFocusTitleId = 0;

    // User/profile/settings overlays animate out. Capturing the next frame
    // immediately would persist the fading overlay instead of the HOME scene.
    if (hasActiveLeaveCaptureOverlay()) {
        m_leaveCaptureDeferred = true;
        if (previewSuspendedTitleId != 0)
            m_leaveCaptureDeferredSuspendedTitleId = previewSuspendedTitleId;
        if (afterCapture) {
            if (m_leaveCaptureDeferredAfter) {
                auto previous = std::move(m_leaveCaptureDeferredAfter);
                m_leaveCaptureDeferredAfter = [previous = std::move(previous),
                                               next = std::move(afterCapture)]() mutable {
                    if (previous) previous();
                    if (next) next();
                };
            } else {
                m_leaveCaptureDeferredAfter = std::move(afterCapture);
            }
        }
        return;
    }

    if (m_leaveCapturePending) {
        if (!afterCapture)
            return;
        if (m_leaveCaptureAfter) {
            auto prev = std::move(m_leaveCaptureAfter);
            m_leaveCaptureAfter = [prev = std::move(prev),
                                   next = std::move(afterCapture)]() mutable {
                if (prev) prev();
                if (next) next();
            };
        } else {
            m_leaveCaptureAfter = std::move(afterCapture);
        }
        return;
    }
    m_leaveCapturePending = true;
    m_leaveCaptureAfter = std::move(afterCapture);
}

void WiiUMenuApp::leaveToNative(std::function<void()> launch) {
    if (m_nativeLeaveT >= 0.f) return;
    m_audio.playSfx(Sfx::Activate);
    // The capture first (HOME as it is, for the way back), then the fade.
    scheduleLeaveCapture([this, launch = std::move(launch)]() mutable {
        m_nativeLaunch = std::move(launch);
        m_nativeLeaveT = 0.f;
    });
}

bool WiiUMenuApp::hasActiveLeaveCaptureOverlay() const {
    return m_lockScreenActive || m_lockFade > 0.f || m_lockGameBackdrop
        || hasActiveMenuOverlay();
}

bool WiiUMenuApp::hasActiveMenuOverlay() const {
    return (m_userSelect && m_userSelect->isActive())
        || (m_contextMenu && m_contextMenu->isActive())
        || (m_dialog && m_dialog->isActive())
        || (m_quickSettings && m_quickSettings->isActive())
        || (m_textEntry && m_textEntry->isActive())
        || (m_progressDialog && m_progressDialog->isActive())
        || m_lockViewActive
        || settingsLikeWindowActive();
}

bool WiiUMenuApp::settingsLikeWindowActive() const {
    return (m_settings && m_settings->isActive())
        || (m_themeShop && m_themeShop->isActive())
        || (m_gameOptions && m_gameOptions->isActive())
        || (m_folderOptions && m_folderOptions->isActive())
        || (m_profileCarousel && m_profileCarousel->isActive())
        || (m_steamGridDbPicker && m_steamGridDbPicker->isActive())
        || (m_controllerTest && m_controllerTest->isActive())
        || (m_heroCustomize && m_heroCustomize->isActive())
        || (m_textEntry && m_textEntry->isActive());
}

const TabbedOverlayScreen* WiiUMenuApp::activeTabbedWindow() const {
    if (m_settings && m_settings->isActive())
        return m_settings.get();
    if (m_themeShop && m_themeShop->isActive())
        return m_themeShop.get();
    if (m_gameOptions && m_gameOptions->isActive())
        return m_gameOptions.get();
    if (m_folderOptions && m_folderOptions->isActive())
        return m_folderOptions.get();
    return nullptr;
}

void WiiUMenuApp::pollDeferredLeaveCapture() {
    if (!m_leaveCaptureDeferred || hasActiveLeaveCaptureOverlay())
        return;

    auto afterCapture = std::move(m_leaveCaptureDeferredAfter);
    const std::uint64_t previewTitleId = m_leaveCaptureDeferredSuspendedTitleId;
    m_leaveCaptureDeferred = false;
    m_leaveCaptureDeferredAfter = {};
    m_leaveCaptureDeferredSuspendedTitleId = 0;
    scheduleLeaveCapture(std::move(afterCapture), previewTitleId);
}

void WiiUMenuApp::setSuspendedIconVisuals(std::uint64_t titleId) {
    if (!m_grid)
        return;
    for (auto& icon : m_grid->allIcons())
        icon->setSuspended(titleId != 0 && icon->titleId() == titleId);
}

void WiiUMenuApp::previewLeaveCaptureTitle(std::uint64_t titleId) {
    m_leaveCaptureFocusTitleId = titleId;
    setSuspendedIconVisuals(titleId);
    if (titleId == 0 || !m_grid)
        return;

    // Only retarget focus when the launching title is already on the current
    // grid (root page or open folder). Never open a folder here — that would
    // fight the splash composition.
    const int idx = findTitleIndex(titleId);
    if (idx < 0 || !m_grid->focusGlobalIndex(idx, /*instant=*/true))
        return;

    if (auto* cur = m_grid->focusManager().current()) {
        focusManager().setFocus(cur);
        // Always Teleport for leave-capture — Translate would bake a mid-journey
        // blue ring into the splash even when Cursor movement is Translate.
        beginForcedCursorTeleport();
        m_leaveCaptureLockCursor = true;
        m_snapHomeFocus = true;
        updateCursor();
    }
}

std::uint64_t WiiUMenuApp::leaveLayoutFingerprint() const {
    // FNV-1a 64 — cheap, order-sensitive. Covers rearrange, sort projection,
    // tile sizes, and open-folder interiors (m_model is what's on screen).
    auto mix = [](std::uint64_t hash, std::uint64_t value) {
        hash ^= value;
        hash *= 1099511628211ull;
        return hash;
    };

    std::uint64_t hash = 14695981039346656037ull;
    hash = mix(hash, static_cast<std::uint64_t>(m_config.sortMode));
    hash = mix(hash, m_config.sortLargeTiles ? 1ull : 0ull);
    hash = mix(hash, static_cast<std::uint64_t>(m_config.gridColumns));
    hash = mix(hash, static_cast<std::uint64_t>(m_config.gridRows));
    hash = mix(hash, m_config.separatePortraitLayout ? 1ull : 0ull);
    hash = mix(hash, static_cast<std::uint64_t>(m_openFolderId));
    hash = mix(hash, static_cast<std::uint64_t>(m_model.count()));
    // The theme too: one rotated while asleep made the splash show the old one.
    for (unsigned char c : m_activePresetName)
        hash = mix(hash, c);
    for (int i = 0; i < m_model.count(); ++i) {
        const auto& entry = m_model.at(i);
        hash = mix(hash, entry.titleId);
        hash = mix(hash, static_cast<std::uint64_t>(entry.kind));
        hash = mix(hash, static_cast<std::uint64_t>(std::max(1, entry.widgetColumns)));
        hash = mix(hash, static_cast<std::uint64_t>(std::max(1, entry.widgetRows)));
        hash = mix(hash, static_cast<std::uint64_t>(entry.folderId));
    }
    return hash;
}

LeaveFrameSession WiiUMenuApp::captureLeaveSession() const {
    LeaveFrameSession session;
    session.valid = true;
    session.openFolderId = m_openFolderId;
    session.page = m_grid ? m_grid->currentPage() : 0;
    session.focusTitleId = 0;
    session.appLayoutMode = static_cast<std::uint32_t>(m_appLayoutMode);
    session.homeOrientation = static_cast<std::uint32_t>(m_config.homeOrientation);
    session.layoutFingerprint = leaveLayoutFingerprint();

    // Prefer the launching title stamped by scheduleLeaveCapture — focusManager
    // can still briefly report the previous icon after a fast hop.
    if (m_leaveCaptureFocusTitleId != 0) {
        session.focusTitleId = m_leaveCaptureFocusTitleId;
        session.fromSidebar = m_sidebarLaunchTitle == session.focusTitleId;
        return session;
    }

    if (auto* cur = focusManager().current()) {
        if (cur->tag() == "glossy_icon")
            session.focusTitleId = static_cast<const GlossyIcon*>(cur)->titleId();
    }
    if (session.focusTitleId == 0 && m_grid) {
        const int idx = m_grid->focusedGlobalIndex();
        const auto& icons = m_grid->allIcons();
        if (idx >= 0 && idx < static_cast<int>(icons.size()) && icons[idx])
            session.focusTitleId = icons[idx]->titleId();
    }
    return session;
}

bool WiiUMenuApp::saveLeaveFrame(nxui::Renderer& ren) {
    std::vector<std::uint8_t> rgba;
    int width = 0;
    int height = 0;
    // Half-res (~640×360): ~4× smaller GPU/disk splash; stretch-draw is fine
    // for the brief leave crossfade (MEMORY_OPTIMIZATION_PLAN).
    if (!ren.downloadFramebufferRgba(rgba, width, height, true)) {
        DebugLog::log("[leave] framebuffer download failed");
        m_leaveCaptureFocusTitleId = 0;
        m_leaveCaptureLockCursor = false;
        endForcedCursorTeleport();
        return false;
    }

    const LeaveFrameSession session = captureLeaveSession();
    m_leaveCaptureFocusTitleId = 0;
    m_leaveCaptureLockCursor = false;
    // Keep forced teleport through leave-splash folder restore; splash handoff
    // clears it when HOME is interactive again.
    if (!leaveSplashActive())
        endForcedCursorTeleport();
    m_leaveSaveJob = [session, width, height, rgba = std::move(rgba)]() {
        if (!LeaveFrameCache::save(session, rgba.data(), width, height)) {
            DebugLog::log("[leave] cache write failed");
            return;
        }
        DebugLog::log("[leave] saved %dx%d page=%d folder=%u focus=%016lX",
                      width, height, session.page, session.openFolderId,
                      static_cast<unsigned long>(session.focusTitleId));
    };
    return true;
}

void WiiUMenuApp::onAfterPresent(nxui::Renderer& ren) {
    if (m_screenOff) {
        // The lock frame is what the screen comes back on; nothing to draw until then.
        app().setRenderEnabled(false);
        return;
    }
    if (m_sleepAfterPresent) {
        // The lock frame is on screen: now stop presenting for the sleep.
        m_sleepAfterPresent = false;
        // The screen is black: the next theme now, unseen.
        switchThemeInTheDark("sleep", true);
        app().setSleeping(true);
        return;
    }

    // Upload layout-prefetch textures after HOME has painted so GPU work
    // doesn't stall the first post-toggle frames.
    if (m_layoutTransition.kind == LayoutTransitionKind::PrefetchThenMorph) {
        m_iconStreamer.pumpShadowPrefetch(app().gpu(), ren);
    }

    if (!m_leaveCapturePending)
        return;

    m_leaveCapturePending = false;
    saveLeaveFrame(ren);
    if (m_leaveCaptureAfter) {
        auto after = std::move(m_leaveCaptureAfter);
        m_leaveCaptureAfter = {};
        after();
    }
    // Written from onUpdate (after the launch fade); a native leave at the launch.
}

void WiiUMenuApp::restoreLeaveSession() {
    if (!m_leaveSession.valid || !m_grid)
        return;

    const LeaveFrameSession session = m_leaveSession;
    m_leaveSession.valid = false;
    m_sidebarReturnTitle = session.fromSidebar ? session.focusTitleId : 0;

    if (session.openFolderId != 0 && m_folderStore.find(session.openFolderId)) {
        // Do NOT openCapturedFolder here — HUD/header/sidebars/offscreen blur
        // are not built yet. Defer through requestOpenFolder after layers exist
        // so the frosted root capture runs under the leave splash.
        // Do NOT focus the folder tile on root either — that plants the blue
        // ring on the HOME slot and forces a Translate into the open folder.
        m_leaveRestoreFolderId = session.openFolderId;
        m_leaveRestoreFolderFocus = session.focusTitleId;
        beginForcedCursorTeleport();
        DebugLog::log("[leave] deferred folder restore id=%u focus=%016lX",
                      session.openFolderId,
                      static_cast<unsigned long>(session.focusTitleId));
        return;
    }

    if (m_appLayoutMode == AppLayoutMode::Grid && session.page > 0)
        m_grid->setPage(session.page);

    // Ensure single-row is snapped (no leftover boot morph) before focus restore.
    m_grid->setLayoutMode(m_appLayoutMode, false);

    if (session.focusTitleId != 0) {
        const int idx = findTitleIndex(session.focusTitleId);
        const bool instant = m_appLayoutMode == AppLayoutMode::DynamicLine;
        if (idx >= 0 && m_grid->focusGlobalIndex(idx, instant)) {
            if (auto* focused = m_grid->focusManager().current())
                focusManager().setFocus(focused);
        }
    }

    DebugLog::log("[leave] restored page=%d focus=%016lX layout=%d",
                  session.page, static_cast<unsigned long>(session.focusTitleId),
                  static_cast<int>(m_appLayoutMode));
}

bool WiiUMenuApp::leaveSplashActive() const {
    return m_leaveSplashPhase != LeaveSplashPhase::None;
}

void WiiUMenuApp::setLeaveMotionFrozen(bool frozen) {
    if (m_leaveMotionFrozen == frozen)
        return;
    m_leaveMotionFrozen = frozen;

    if (m_background)
        m_background->setMotionPaused(frozen);
    if (m_cursor)
        m_cursor->setMotionPaused(frozen);
    if (m_grid) {
        for (auto& icon : m_grid->allIcons()) {
            if (icon)
                icon->setMotionPaused(frozen);
        }
    }
}

void WiiUMenuApp::settleLeaveSplashHandoff() {
    // Runs as the crossfade begins, while the frosted cover is still opaque:
    // every snap here (layout, focus pin, cursor, focus grow) lands unseen
    // instead of popping once the cover is gone.
    setLeaveMotionFrozen(false);
    if (m_lockViewActive || m_startLocked)
        return;
    // Leave-restore can open the folder before the grid has its final
    // content rect; re-anchor glass + title once HOME is interactive.
    refreshOpenFolderChrome();
    if (m_grid) {
        m_grid->setLayoutMode(m_appLayoutMode, false);
        // Snap sidebars — gliding on splash handoff reads as a fly-in.
        configureDynamicLineNavigation(false);
    }
    // Splash blocks focusRoot() the whole hold/fade. Re-pin a title
    // when input returns so D-pad isn't stranded on chrome/spatial.
    {
        std::uint64_t pin = 0;
        if (auto* cur = focusManager().current();
            cur && cur->tag() == "glossy_icon")
            pin = static_cast<GlossyIcon*>(cur)->titleId();
        if (pin == 0 && m_grid) {
            const int idx = m_grid->focusedGlobalIndex();
            if (idx >= 0 && idx < m_model.count())
                pin = m_model.at(idx).titleId;
        }
        ensureHomeTitleFocus(pin);
        m_sidebarReturnTitle = 0; // the return is over
        if (m_appLayoutMode == AppLayoutMode::DynamicLine && m_grid) {
            for (auto& icon : m_grid->allIcons()) {
                if (icon)
                    icon->forceVisible();
            }
        }
        beginForcedCursorTeleport();
        snapCursorToFocus();
        endForcedCursorTeleport();
        DebugLog::log("[focus] splash handoff pin=%016lX cur=%s gridIdx=%d",
                      static_cast<unsigned long>(pin),
                      focusManager().current()
                          ? focusManager().current()->tag().c_str()
                          : "<none>",
                      m_grid ? m_grid->focusedGlobalIndex() : -1);
    }
    if (m_grid) {
        for (auto& icon : m_grid->allIcons())
            if (icon)
                icon->settleFocus();
    }
}

void WiiUMenuApp::updateLeaveSplashHandoff(float dt) {
    if (m_leaveMotionFreezePending && m_background) {
        setLeaveMotionFrozen(true);
        m_leaveMotionFreezePending = false;
        // Snap the cursor so the live frame under the splash matches focus.
        // Skip when Lock is up — the ring would show through a settled Lock.
        if (m_cursor && focusManager().current() && !m_lockViewActive) {
            m_cursor->moveTo(focusManager().current()->focusRect().expanded(4.f), 0.f);
            m_cursor->setVisible(true);
        }
    }

    if (m_leaveSplashPhase == LeaveSplashPhase::Hold) {
        m_leaveSplashHoldRemaining -= dt;
        bool filling = m_deferredInitialAssetFrames > 0;
        if (!filling && m_grid) {
            const bool line = m_appLayoutMode == AppLayoutMode::DynamicLine;
            filling = m_iconStreamer.needsVisibleLoads(
                line ? std::max(0, m_grid->focusedGlobalIndex()) : m_grid->currentPage(),
                line ? 1 : std::max(1, m_grid->iconsPerPage()));
        }
        // A wide tile's logo too: it came in a moment after HOME showed.
        const bool artPending = visibleGameArtworkPending();
        const bool iconsPending = filling;
        // The splash hides any hitch: let the streamer queue 16 and upload
        // 4 a frame instead of 4 and 1.
        if (iconsPending)
            m_iconStreamer.startBurst(0.2f);
        filling = filling || artPending;
        // Only spent while the page is still filling; 0.35 s let the crossfade
        // start with cards missing. ponytail: tuning knob, measured on a 9-card page.
        constexpr float kFillPatience = 0.6f;
        if (m_leaveSplashHoldRemaining <= 0.f && filling && m_leaveSplashFillWait < kFillPatience) {
            m_leaveSplashFillWait += dt;
            return;
        }
        if (m_leaveSplashHoldRemaining <= 0.f) {
            DebugLog::log("[leave] splash waited %.2fs for the page's icons "
                          "(still filling=%d icons=%d art=%d)",
                          m_leaveSplashFillWait, filling ? 1 : 0,
                          iconsPending ? 1 : 0, artPending ? 1 : 0);
            if (iconsPending && m_deferredInitialAssetFrames == 0 && m_grid
                && m_appLayoutMode == AppLayoutMode::Grid) {
                m_iconStreamer.needsVisibleLoads(m_grid->currentPage(),
                                                 std::max(1, m_grid->iconsPerPage()), true);
                m_leaveIconsLateSince = std::chrono::steady_clock::now();
                m_leaveIconsLateWatch = true;
            }
            m_leaveSplashHoldRemaining = 0.f;
            m_leaveSplashPhase = LeaveSplashPhase::Fade;
            DebugLog::log("[leave] splash crossfade begin");
            settleLeaveSplashHandoff();
        }
        return;
    }

    if (m_leaveSplashPhase == LeaveSplashPhase::Fade) {
        m_leaveSplashFade = std::max(0.f, m_leaveSplashFade - dt / kLeaveSplashFadeDur);
        if (m_leaveSplashFade <= 0.f) {
            m_leaveSplashFade = 0.f;
            m_leaveSplashPhase = LeaveSplashPhase::None;
            releaseLeaveSplashGpu("fade-done");
            setLeaveMotionFrozen(false);
            if (m_lockViewActive || m_startLocked) {
                DebugLog::log("[leave] splash handoff skipped (lock view)");
                return;
            }
            // Soft-land then pace the deferred burst: tight streamer → widen →
            // paced hero preload → peeks last (logs showed all three dumping
            // together when the old 2s gate opened).
            paceShelfAfterOverlayClose();
            if (m_armFolderCoverFillAfterSplash) {
                m_armFolderCoverFillAfterSplash = false;
                m_pendingFolderCoverFill = false;
                m_folderCoverFillDelayFrames = 0;
                m_pendingFolderCoverNext = 0;
                m_pendingFolderCoverSkipRadius = -1;
                // FT light: skip folder covers entirely (user rule + inventory).
                m_frameTapStatus.probe(0.f, 0.f);
                if (m_frameTapLightActive || m_frameTapStatus.viewerConnected())
                    clearFolderCoversForFrameTapLight();
                else
                    warmFolderCompositesEarly();
            }
            // Splash is gone — stop treating later rebuilds as soft-return.
            m_fastReturnRequested = false;
            const auto handoffArt = std::chrono::steady_clock::now();
            // No-ops / clears heroes while lite (gated inside).
            showFocusedSteamGridDbArtwork();
            DebugLog::log("[leave] splash handoff complete art=%ldms fillDelay=%d softLand=2.00+1.75 pace=%.2f",
                          static_cast<long>(std::chrono::duration_cast<std::chrono::milliseconds>(
                              std::chrono::steady_clock::now() - handoffArt).count()),
                          m_folderCoverFillDelayFrames,
                          m_returnPreloadPaceSec);
        }
    }
}

void WiiUMenuApp::loadStartupData() {
    const std::uint64_t started = armGetSystemTick();
    m_config.load();
    m_appLayoutMode = m_config.appLayoutMode;
    loadMenuLayout();
    m_folderStore.setHomeGrid(m_config.gridColumns, m_config.gridRows);
    if (!m_folderStore.load())
        DebugLog::log("[folders] store unavailable; continuing with an empty folder list");
    // Decode logo faces here, off the UI thread (~80ms each on the return path).
    for (const auto& folder : m_folderStore.all()) {
        if (!folder.logoFace)
            continue;
        const std::string path = SteamGridDbManager::logoPath(folderTitleId(folder.id));
        std::error_code ec;
        if (!std::filesystem::is_regular_file(path, ec))
            continue;
        DecodedLogo logo;
        logo.rgba = nxui::image::decodeFile(path.c_str(), 384, logo.w, logo.h);
        if (logo.rgba)
            m_folderLogoPixels[folder.id] = logo;
    }
    if (!m_giftStore.load())
        DebugLog::log("[gifts] store unavailable; continuing with an empty gift list");
    if (!m_widgetStore.load())
        DebugLog::log("[widgets] store unavailable; continuing with an empty widget list");
    normalizeWidgetPlacements();
    if (m_widgetStore.recentActivity().titleId != 0) {
        refreshRecentActivityDuration();
        m_saveWidgetsWhenShown = true; // an SD write: not while HOME is loading
    }
    loadCustomNames();
    m_lockPasswordSet = switchu::lockpw::length() > 0;
    nxui::I18n::instance().initialize(std::string(SD_ASSETS) + "/i18n", "en-US");
    applyUiLanguage();
    m_startupDataLoaded = true;
    DebugLog::log("[init] settings, layout, widgets and language read in %lums",
                  static_cast<unsigned long>(
                      armTicksToNs(armGetSystemTick() - started) / 1'000'000ULL));
}

namespace {
std::u32string codepointsOf(const std::string& utf8) {
    std::u32string out;
    for (std::size_t i = 0; i < utf8.size();) {
        const unsigned char lead = static_cast<unsigned char>(utf8[i]);
        const int length = lead < 0x80 ? 1 : (lead >> 5) == 0x6 ? 2 : (lead >> 4) == 0xE ? 3
            : (lead >> 3) == 0x1E ? 4 : 0;
        if (length == 0 || i + length > utf8.size()) {
            ++i; // not the start of a character
            continue;
        }
        char32_t value = length == 1 ? lead : lead & (0xFF >> (length + 1));
        for (int k = 1; k < length; ++k)
            value = (value << 6) | (static_cast<unsigned char>(utf8[i + k]) & 0x3F);
        out.push_back(value);
        i += length;
    }
    return out;
}

std::string utf8Of(char32_t value) {
    std::string out;
    if (value < 0x80) {
        out += static_cast<char>(value);
    } else if (value < 0x800) {
        out += static_cast<char>(0xC0 | (value >> 6));
        out += static_cast<char>(0x80 | (value & 0x3F));
    } else if (value < 0x10000) {
        out += static_cast<char>(0xE0 | (value >> 12));
        out += static_cast<char>(0x80 | ((value >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (value & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (value >> 18));
        out += static_cast<char>(0x80 | ((value >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((value >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (value & 0x3F));
    }
    return out;
}
} // namespace

void WiiUMenuApp::saveStartupGlyphs() {
    nxui::Font* fonts[2] = {&m_fontNormal, &m_fontSmall};
    constexpr std::size_t kMemoCap = 480; // bytes a font; a start draws far fewer
    bool grew = false;
    for (int i = 0; i < 2; ++i) {
        // The digits always: the clock's differ from one start to the next.
        const std::string drawn = fonts[i]->takeRecorded() + "0123456789:";
        for (char32_t value : codepointsOf(drawn)) {
            if (value < 0x20)
                continue;
            const std::string one = utf8Of(value);
            if (m_glyphMemo[i].find(one) == std::string::npos
                && m_glyphMemo[i].size() + one.size() <= kMemoCap) {
                m_glyphMemo[i] += one;
                grew = true;
            }
        }
    }
    if (grew) {
        std::ofstream out(kGlyphMemoPath, std::ios::trunc);
        out << m_glyphMemo[0] << '\n' << m_glyphMemo[1] << '\n';
        DebugLog::log("[init] startup letters learned: regular=%zu small=%zu bytes",
                      m_glyphMemo[0].size(), m_glyphMemo[1].size());
    }
}

void WiiUMenuApp::warmNextGlyph() {
    static const std::u32string kLetters =
        U" ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789"
        U".,:;!?'\"()-+/%&áéíóúüñÁÉÍÓÚÜÑ¿¡";
    if (m_idleWarmNext >= kLetters.size() * 2)
        return;
    (m_idleWarmNext % 2 == 0 ? m_fontNormal : m_fontSmall)
        .warmGlyph(static_cast<std::uint32_t>(kLetters[m_idleWarmNext / 2]));
    ++m_idleWarmNext;
}

bool WiiUMenuApp::onCreate() {
    const std::uint64_t initStartTick = armGetSystemTick();
    auto initElapsedMs = [initStartTick]() -> unsigned long {
        return static_cast<unsigned long>(
            armTicksToNs(armGetSystemTick() - initStartTick) / 1'000'000ULL);
    };
    DebugLog::log("[init] onCreate enter");
    // FT's NeedHeadroom 2s window starts as soon as 100D is up — handshake
    // here before catalog/streamer fill so cold boot / first HOME can ACK.
    m_frameTapStatus.probe(0.f, 0.f);
    // Arm capture remount here (window already open via __nx_win_init):
    // cold boot → FT not up yet → need remount when viewer connects.
    // HOME return → FT already up → first window already through mitm → skip.
    // (Must NOT decide later in tickFrameTap — by then FT is always up.)
    // Opt-out for keeping art while a viewer streams (see
    // frameTapHeadroomCoveredWithoutReclaim): an empty file restores the reclaim.
    // Looked for once: every 5 s on this thread, it waited up to 125 ms behind
    // whatever else was reading the SD card.
    if (FILE* f = std::fopen(kMemInventoryFlag, "rb")) {
        std::fclose(f);
        m_memInventoryEnabled = true;
    }
    if (FILE* f = std::fopen(kFtViewerReclaimFlag, "rb")) {
        std::fclose(f);
        m_ftViewerReclaimForced = true;
    }
    DebugLog::log("[ft-light] viewer reclaim %s (%s)",
                  m_ftViewerReclaimForced ? "forced" : "only when memory is short",
                  kFtViewerReclaimFlag);
    m_ftCaptureRemountProbed = true;
    m_ftCaptureRemountNeeded = !m_frameTapStatus.available();
    DebugLog::log("[ft-light] capture remount %s (FT up at onCreate=%d)",
                  m_ftCaptureRemountNeeded ? "armed (boot-before-mitm)" : "not needed",
                  m_frameTapStatus.available() ? 1 : 0);
    // ponytail: no per-start ft_capture_remount.txt write (nothing reads it;
    // the line above logs the same). The rare "fired-*" write stays.
    if (m_frameTapStatus.needsHeadroom()) {
        const bool covered = frameTapHeadroomCoveredWithoutReclaim(
            m_frameTapStatus.headroomNeedMb());
        if (!covered)
            reclaimForFrameTapLaunch("need-headroom");
        // Return unused Applet-heap to the pool so FT's donor (~42 MB) can map.
        // No-op when FT is absent; normal SwitchU never takes this path.
        switchu::menu::tryShrinkHeapForFrameTapAggressive(m_frameTapStatus.headroomNeedMb());
        u32 freeKb = 0;
#ifdef NXUI_BACKEND_DEKO3D
        u64 total = 0, used = 0;
        if (R_SUCCEEDED(svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0)) &&
            R_SUCCEEDED(svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0)) &&
            total > used)
            freeKb = static_cast<u32>((total - used) / 1024ull);
#endif
        m_frameTapStatus.ackHeadroom(freeKb);
        m_ftHeadroomHoldActive = true;
        m_ftHeadroomHoldSec = 0.f;
        m_ftRemountBrowseRestored = covered;
        DebugLog::log("[ft-light] early-ACK free=%uKB (pre-fill) heapShrunk=%d",
                      freeKb, switchu::menu::heapShrunkForFrameTap() ? 1 : 0);
    } else if (m_frameTapStatus.viewerConnected()) {
        // FT often asks NeedHeadroom within 2.5s of 100D — shrink before fill
        // so the Applet pool already has donor room when the bit arrives.
        enterFrameTapLightPath("viewer-prefill");
        const std::uint32_t needMb = m_frameTapStatus.headroomNeedMb()
            ? m_frameTapStatus.headroomNeedMb() : 42u;
        const bool covered = frameTapHeadroomCoveredWithoutReclaim(needMb);
        if (!covered)
            reclaimForFrameTapLaunch("need-headroom");
        switchu::menu::tryShrinkHeapForFrameTapAggressive(needMb);
        m_ftHeadroomHoldActive = true;
        m_ftHeadroomHoldSec = 0.f;
        m_ftRemountBrowseRestored = covered;
        DebugLog::log("[ft-light] viewer-prefill heapShrunk=%d heap=%zuKB",
                      switchu::menu::heapShrunkForFrameTap() ? 1 : 0,
                      switchu::menu::currentHeapSizeBytes() / 1024u);
    }
    installFrameLog();
    m_iconStreamer.setThreadPool(&m_threadPool);
    // Per-title poster query (single-row / legacy). Grid 2x3 uses dedicated
    // game-artwork posters instead of the streamer fit budget.
    m_iconStreamer.setPreferPosterQuery([this](uint64_t titleId) {
        return preferPosterIconData(titleId);
    });
    // Read on a worker while the title's frame shrank away
    // (presentInitialFrame); here otherwise.
    if (m_startupData.valid()) {
        try { m_startupData.get(); } catch (...) {}
    }
    if (!m_startupDataLoaded)
        loadStartupData();
    nxui::GlassPanel::setEffectsEnabled(m_config.glassEffects);
    m_iconStreamer.setCarouselWarmFloor(m_appLayoutMode == AppLayoutMode::DynamicLine);
    m_appLoader.setPendingTransform([this](std::vector<PendingApp>& apps) {
        for (auto& pending : apps) {
            auto it = m_customNames.find(pending.titleId);
            if (it != m_customNames.end())
                pending.title = it->second;
        }
        applyMenuLayoutToPending(apps);
    });

    const bool fastReturn = m_fastReturnRequested || m_launcher.suspendedTitleId() != 0;
    m_fastReturnRequested = fastReturn;
    m_fastReturnStartupTick = fastReturn ? initStartTick : 0;
    // Console start with the lock up first: the grid is covered for a moment,
    // so its icons stream in under the lock instead of a prefetch before the
    // first frame (~1.6 s for 170 titles, PoloNX). Without the lock the eager
    // prefetch keeps posters from popping in. A cold grid must not fill at one
    // icon per frame either way.
    const bool lazyBootIcons = !fastReturn && m_consoleBoot && lockScreenApplies();
    m_appLoader.setPrefetchIcons(!fastReturn && !lazyBootIcons);
    m_iconStreamer.startBurst(1.5f);
    if (lazyBootIcons)
        DebugLog::log("[init] boot icons streamed lazily under the lock");

    const std::string accessibilityVoice = nxui::I18n::instance().activeLanguageTag();
    const int accessibilityRate = m_config.accessibilitySpeechRate;
    m_accessibility.configure(m_config.accessibilityEnabled, accessibilityVoice);
    m_accessibility.setSpeakHints(m_config.accessibilitySpeakHints);
    m_accessibility.setSpeakContextEveryFocus(m_config.accessibilitySpeakContextEveryFocus);
    m_accessibility.setSpeechRate(m_config.accessibilitySpeechRate);
    if (fastReturn) {
        m_accessibilityFuture = m_threadPool.submit([this, accessibilityVoice, accessibilityRate]() {
            m_accessibility.initializeConfigured(SD_ASSETS, accessibilityVoice,
                                                  accessibilityRate);
        });
        DebugLog::log("[init] accessibility deferred for fast return at %lums",
                      initElapsedMs());
    } else {
        m_accessibilityReady = m_accessibility.initializeConfigured(
            SD_ASSETS, accessibilityVoice, accessibilityRate);
    }

    // Opening the audio session here froze the console when a game was still
    // suspended. Hold it back until the menu has rendered and settled.
    m_audioInitPending = true;
    DebugLog::log("[init] Audio initialisation deferred past the first frames");

    DebugLog::log("[init] Bluetooth audio manager deferred until its Settings tab is opened");
    DebugLog::log("[init] Theme Shop HTTP runtime deferred until first request");

    // The console starts with HOME's own songs. Spotify paused them when it took
    // over (pauseLocalForSpotify), and its service is not running after a boot.
    if (m_consoleBoot && remoteSource()) {
        m_config.musicSource = 0;
        m_config.musicEnabled = true;
        queueConfigSave();
        DebugLog::log("[music] console boot: source=local");
    }

    DebugLog::log("[init] Config loaded (theme=%s, musicVol=%.2f, sfxVol=%.2f)",
                  m_config.themePreset.c_str(), m_config.musicVolume, m_config.sfxVolume);

    m_launcher.init({
        .playSfxModalHide = [this]() { m_audio.playSfx(Sfx::ModalHide); },
        .requestExit = [this]() { app().requestExit(); },
        .beforePowerAction = [this]() { return quiesceWritersForPowerAction(); },
    });


#ifdef SWITCHU_MENU
    // Waking over a title: Switify connects while the rest loads, so the song
    // is on the lock's first frame.
    const bool earlyLock = m_lockScreenOnStart && m_config.lockScreenEnabled
        && m_launcher.suspendedTitleId() != 0;
    if (earlyLock && remoteSource())
        remote().start();
#endif
    DebugLog::log("[init] loadResources...");
    loadResources();
    DebugLog::log("[init] loadResources done at %lums", initElapsedMs());
#ifdef SWITCHU_MENU
    // Waking over a title: the lock goes up now that the fonts are in, not
    // after the grid (about a second of the dimmed frame alone).
    if (earlyLock) {
        showLockScreen(true);
        refreshNowPlayingWidgets(currentNowPlayingView());
        updateLockMusic();
        auto& ren = app().renderer();
        app().gpu().beginFrame();
        ren.beginFrame();
        renderLockScreen(ren);
        ren.endFrame();
        app().gpu().endFrame();
        DebugLog::log("[init] early lock frame at %lums music=%d", initElapsedMs(),
                      m_lockMusicShown ? 1 : 0);
    }
#endif
    DebugLog::log("[init] buildGrid...");
    buildGrid();
    DebugLog::log("[init] buildGrid done at %lums", initElapsedMs());
    // The theme took the preloaded background, or has no use for it.
    if (m_bgPreloadFuture.valid()) {
        try { m_bgPreloadFuture.get(); } catch (...) {}
    }
    m_bgPreloadRgba = {};

#ifdef SWITCHU_MENU
    // ParentalAuthenticate cancel / soft failures must never alarm on boot.
    if (m_startupFailure.result != 0
        && m_startupFailure.command
            == static_cast<uint32_t>(switchu::smi::SystemMessage::ParentalAuthenticate)) {
        DebugLog::log("[pctl] suppressing ParentalAuthenticate startup failure 0x%X",
                      m_startupFailure.result);
        m_startupFailure = {};
    }
    if (m_startupFailure.result != 0 && m_dialog) {
        auto commandName = [](uint32_t command) -> const char* {
            using Message = switchu::smi::SystemMessage;
            switch (static_cast<Message>(command)) {
                case Message::LaunchAlbum: return "Album";
                case Message::LaunchMiiEditor: return "MiiEditor";
                case Message::LaunchControllers: return "Controllers";
                case Message::LaunchNetConnect: return "NetConnect";
                case Message::LaunchUserPage: return "UserPage";
                case Message::LaunchControllerRemapping: return "ControllerRemapping";
                case Message::LaunchUserCreator: return "UserCreator";
                case Message::ParentalAuthenticate: return "ParentalAuth";
                default: return "SystemAction";
            }
        };
        char details[240]{};
        std::snprintf(details, sizeof(details),
                      "%s failed.\nCommand: %u ┬╖ Request: %lu\nResult: 0x%X ┬╖ Module: %u ┬╖ Description: %u",
                      commandName(m_startupFailure.command),
                      m_startupFailure.command,
                      static_cast<unsigned long>(m_startupFailure.request_id),
                      m_startupFailure.result,
                      R_MODULE(m_startupFailure.result),
                      R_DESCRIPTION(m_startupFailure.result));
        m_dialog->show(nxui::I18n::instance().tr("error.operation_failed", "Operation failed"),
                       details,
                       {{nxui::I18n::instance().tr("button.ok", "OK"), {}, true}});
        focusManager().setFocus(m_dialog.get());
    }
#endif

#ifdef SWITCHU_DEBUG_UI
    m_debugOverlay = std::make_unique<DebugImGuiOverlay>();
    if (!m_debugOverlay->initialize(app().gpu(), app().renderer())) {
        DebugLog::log("[debug] ImGui overlay init failed");
        m_debugOverlay.reset();
    } else {
        DebugLog::log("[debug] ImGui overlay ready");
    }
#endif

#ifdef SWITCHU_MENU
    m_sysMsg.setCallback([this](SysAction a) { handleSystemAction(a); });
    DebugLog::log("[init] async notifications via AppletStorage only");
    {
        const std::uint64_t readyStartTick = armGetSystemTick();
        switchu::menu::smi_cmd::menuReady();
        DebugLog::log("[init] smi menuReady push=%lums tick_ms=%lu",
                      static_cast<unsigned long>(
                          armTicksToNs(armGetSystemTick() - readyStartTick) / 1'000'000ULL),
                      static_cast<unsigned long>(armTicksToNs(armGetSystemTick()) / 1'000'000ULL));
    }
    DebugLog::liveToDaemon().store(false);
    switchu::menu::smi_cmd::setLockScreen(m_config.lockScreenEnabled, m_lockPasswordSet);
    if (m_consoleBoot && lockScreenApplies())
        showLockScreen(false);
    if (m_lockScreenOnStart) {
        // The daemon opened us on wake instead of resuming the title.
        if (m_config.lockScreenEnabled) {
            showLockScreen(m_launcher.suspendedTitleId() != 0);
        } else if (m_launcher.suspendedTitleId() != 0) {
            // Out of sync with the daemon: keep the title's frame and go back.
            m_lockGameBackdrop = true;
            m_launcher.resumeApplication();
        }
    }
#endif

    DebugLog::log("[init] DONE total=%lums fastReturn=%d",
                  initElapsedMs(), fastReturn ? 1 : 0);

    // Frame timing in the log: what a stutter cost and which phase it was in.
    app().setFrameStatsSink([](const nxui::FrameStats& s) {
        if (s.slowFrame) {
            DebugLog::log("[perf] slow frame: update=%.1fms render=%.1fms interval=%.1fms",
                          s.maxUpdateMs, s.maxRenderMs, s.maxMs);
            return;
        }
        DebugLog::log("[perf] %u frames in %.1fs (%u idle, %u at 20 Hz): avg=%.1fms max=%.1fms "
                      "missed=%u maxUpdate=%.1fms maxRender=%.1fms",
                      s.frames, s.seconds, s.idleFrames, s.longIdleFrames, s.avgMs, s.maxMs,
                      s.missed, s.maxUpdateMs, s.maxRenderMs);
#ifdef __SWITCH__
        // Who has the CPU: this core's idle time and the menu's own thread over
        // the same window (the rest is other threads or processes on the core),
        // and the real clocks (sys-clk can change them behind apm's back).
        static u64 lastTick = 0, lastIdle = 0, lastThread = 0;
        static const bool clocks = R_SUCCEEDED(clkrstInitialize());
        const u64 tick = armGetSystemTick();
        u64 idle = 0, thread = 0;
        svcGetInfo(&idle, InfoType_IdleTickCount, INVALID_HANDLE, UINT64_MAX);
        svcGetInfo(&thread, InfoType_ThreadTickCount, CUR_THREAD_HANDLE, UINT64_MAX);
        if (lastTick != 0 && tick > lastTick) {
            const double span = static_cast<double>(tick - lastTick) / 100.0;
            const double idlePct = (idle - lastIdle) / span, menuPct = (thread - lastThread) / span;
            const auto mhz = [](PcvModuleId module) -> unsigned {
                ClkrstSession session{};
                u32 hz = 0;
                if (R_SUCCEEDED(clkrstOpenSession(&session, module, 3))) {
                    clkrstGetClockRate(&session, &hz);
                    clkrstCloseSession(&session);
                }
                return hz / 1000000;
            };
            DebugLog::log("[perf] cpu core=%d idle=%.0f%% menu=%.0f%% other=%.0f%% clocks cpu=%u gpu=%u mem=%u",
                          svcGetCurrentProcessorNumber(), idlePct, menuPct,
                          std::max(0.0, 100.0 - idlePct - menuPct),
                          clocks ? mhz(PcvModuleId_CpuBus) : 0, clocks ? mhz(PcvModuleId_GPU) : 0,
                          clocks ? mhz(PcvModuleId_EMC) : 0);
        }
        lastTick = tick;
        lastIdle = idle;
        lastThread = thread;
#endif
    });

#ifdef SWITCHU_MENU
    // (SetLockScreen already went out right after MenuReady, fire-and-forget.)
    if (m_startLocked) {
        enterLockView(true);
        if (!m_lockViewActive) {
            m_startLocked = false;
            m_launcher.resumeApplication();
        }
    } else if (m_config.lockScreenEnabled && !m_fastReturnRequested) {
        // Cold boot / StartupBoot with Lock enabled: greet at the Lock view.
        enterLockView(true);
    }
#endif
    return true;
}

bool WiiUMenuApp::quiesceWritersForPowerAction() {
    // Power actions do not destroy the activity first, so explicitly wait for
    // every SD writer owned by the menu. Keep the futures valid where normal
    // UI completion code still consumes their results.
    flushSaves();
    if (m_themeDeleteFuture.valid())
        m_themeDeleteFuture.wait();
    if (m_themePackageTransferFuture.valid())
        m_themePackageTransferFuture.wait();
    if (m_softwareDeleteFuture.valid())
        m_softwareDeleteFuture.wait();

    const bool committed = switchu::commitSdCard("power action");
    DebugLog::log("[power] writers quiesced; SD commit=%s",
                  committed ? "ok" : "failed");
    return committed;
}

void WiiUMenuApp::onDestroy() {
#ifdef SWITCHU_MENU
    // The title this menu closes for only starts once it has exited, so one stuck
    // worker below means a black screen until the console is restarted. Nothing
    // here is worth that: past the limit, leave anyway. (A normal exit is sooner
    // and ends this thread with the process.)
    // A libnx thread, not std::thread: detach() throws here and aborts the menu.
    static Thread shutdownWatchdog;
    if (R_SUCCEEDED(threadCreate(&shutdownWatchdog, [](void*) {
            constexpr u64 kShutdownLimitNs = 12'000'000'000ULL;
            svcSleepThread(kShutdownLimitNs);
            DebugLog::log("[shutdown] stuck: forcing exit");
            switchu::menu::smi_cmd::menuClosing();
            svcExitProcess();
        }, nullptr, nullptr, 0x10000, 0x2C, -2)))
        threadStart(&shutdownWatchdog);
#endif

    // All background jobs may reference services or members owned by this
    // activity. Drain them while the entire object graph is still alive, and
    // only then shut down HTTP, Bluetooth, accessibility and audio.
    m_iconStreamer.cancelPending();
    if (m_recentWidgetAssetDecode)
        m_recentWidgetAssetDecode->cancelled.store(true);
    for (auto& job : m_gameArtworkJobs)
        job.state->cancelled.store(true);
    m_threadPool.shutdown();
    flushSaves();
    DebugLog::log("[shutdown] workers done");

    if (m_accessibilityFuture.valid()) {
        try {
            m_accessibilityFuture.get();
        } catch (const std::exception& ex) {
            DebugLog::log("[shutdown] accessibility task failed: %s", ex.what());
        } catch (...) {
            DebugLog::log("[shutdown] accessibility task failed: unknown exception");
        }
    }

    if (m_audioFuture.valid()) {
        try {
            m_audioFuture.get();
        } catch (const std::exception& ex) {
            DebugLog::log("[shutdown] audio task failed: %s", ex.what());
        } catch (...) {
            DebugLog::log("[shutdown] audio task failed: unknown exception");
        }
    }
    if (m_themePackageTransferFuture.valid()) {
        try {
            m_themePackageTransferFuture.get();
        } catch (const std::exception& ex) {
            DebugLog::log("[shutdown] theme transfer failed: %s", ex.what());
        } catch (...) {
            DebugLog::log("[shutdown] theme transfer failed: unknown exception");
        }
    }

#ifdef SWITCHU_DEBUG_UI
    if (m_debugOverlay) {
        m_debugOverlay->shutdown(app().gpu());
        m_debugOverlay.reset();
    }
#endif

    stopEditGhost();

    m_steamGridDb.cancelAndWait();
    if (m_steamGridDbClear.valid()) m_steamGridDbClear.wait();
    if (m_steamGridDbBrowseFuture.valid()) m_steamGridDbBrowseFuture.wait();
    if (m_steamGridDbApplyFuture.valid()) m_steamGridDbApplyFuture.wait();
    if (m_steamGridDbPicker) m_steamGridDbPicker->wait();
    DebugLog::log("[shutdown] downloads done");
    // Its cover downloads use the same HTTP runtime.
    m_switify.stop();
    m_youtube.stop();
    DebugLog::log("[shutdown] switify done");
    themeshop::http::shutdown();

    bluetooth::Finalize();
    DebugLog::log("[shutdown] network done");

#ifdef SWITCHU_MENU
    switchu::menu::smi_cmd::menuClosing();
#endif
    m_accessibility.shutdown();
    m_audio.shutdown();
}

void WiiUMenuApp::loadResources() {
    // Opened ahead on a worker when HOME starts over a title (presentInitialFrame).
    if (m_fontPreload.valid()) {
        try { m_fontPreload.get(); } catch (...) {}
    }
    if (m_fontPreload2.valid()) {
        try { m_fontPreload2.get(); } catch (...) {}
    }
    DebugLog::log("[init] loadResources: regular font");
    auto& gpu = app().gpu();
    auto& ren = app().renderer();
    const std::string dejavuPath = std::string(SD_ASSETS) + "/fonts/DejaVuSans.ttf";
    // Prefer Nintendo shared fonts so Japanese / Chinese / Korean titles render
    // (PoloNX). DejaVu, opened ahead on a worker, stays the Latin fallback.
    if (nxui::shared_fonts::loadUiFont(m_fontNormal, gpu, ren, 24)) {
        m_loadedRegularFontPath = "pl:shared";
        DebugLog::log("[init] loadResources: regular font from shared fonts (%zu faces)",
                      nxui::shared_fonts::faceCount());
    } else if (m_preFonts[0] ? m_fontNormal.adopt(gpu, ren, std::exchange(m_preFonts[0], nullptr), 24)
                             : m_fontNormal.load(gpu, ren, dejavuPath, 24)) {
        m_loadedRegularFontPath = dejavuPath;
        DebugLog::log("[init] loadResources: regular font DejaVu fallback");
    }
    DebugLog::log("[init] loadResources: small font");
    if (nxui::shared_fonts::loadUiFont(m_fontSmall, gpu, ren, 18)) {
        m_loadedSmallFontPath = "pl:shared";
    } else if (m_preFonts[1] ? m_fontSmall.adopt(gpu, ren, std::exchange(m_preFonts[1], nullptr), 18)
                             : m_fontSmall.load(gpu, ren, dejavuPath, 18)) {
        m_loadedSmallFontPath = dejavuPath;
    }
    DebugLog::log("[init] loadResources: icon font");
    if (!m_preFonts[2] || !m_fontIcons.adopt(gpu, ren, m_preFonts[2], 24))
        m_fontIcons.load(gpu, ren, std::string(SD_ASSETS) + "/fonts/switch_icons.ttf", 24);
    // DejaVu faces opened ahead and not needed (the shared fonts loaded).
    for (int i = 0; i < 2; ++i)
        if (m_preFonts[i])
            TTF_CloseFont(m_preFonts[i]);
    m_preFonts[0] = m_preFonts[1] = m_preFonts[2] = nullptr;
    DebugLog::log("[init] loadResources: material icons font");
    m_fontMaterial.load(gpu, ren, std::string(SD_ASSETS) + "/fonts/MaterialIcons-Regular.ttf", 24);
    if (m_fastReturnRequested) {
        m_fontNormal.setRecordRendered(true);
        m_fontSmall.setRecordRendered(true);
    }

    if (m_fastReturnRequested) {
        m_deferredStaticTextures = true;
        DebugLog::log("[init] loadResources: static textures deferred past first frame");
    } else {
        loadStaticTextures();
    }

    DebugLog::log("[init] loadResources: application catalog");
    m_appLoader.load(m_model, m_iconStreamer);
    DebugLog::log("[init] loadResources: done");
}

bool WiiUMenuApp::loadStaticTexture(nxui::Texture& texture, const std::string& path) {
    for (PreTexture& pre : m_preTextures)
        if (pre.path == path && !pre.rgba.empty()) {
            const bool ok = texture.loadFromPixels(app().gpu(), app().renderer(),
                                                   pre.rgba.data(), pre.w, pre.h);
            pre.rgba = {};
            if (ok)
                return true;
        }
    return texture.loadFromFile(app().gpu(), app().renderer(), path);
}

void WiiUMenuApp::loadStaticTextures() {
    DebugLog::log("[init] loadResources: static textures");
    // Decoded ahead on a worker when HOME starts over a title.
    if (m_earlyAssets.valid()) {
        try { m_earlyAssets.get(); } catch (...) {}
    }
    const std::string base = std::string(SD_ASSETS) + "/icons/default/";
    std::string gameCardPath = base + "gamecard.png";
    if (loadStaticTexture(m_gameCardTex, gameCardPath))
        m_loadedGameCardPath = gameCardPath;

    loadStaticTexture(m_arrowTexLeft, base + "page_arrow_left.png");
    loadStaticTexture(m_arrowTexRight, base + "page_arrow_right.png");
    loadStaticTexture(m_giftTex, base + "gift.png");
    loadStaticTexture(m_batteryConsoleTex, base + "widget_battery_switch.png");
    loadStaticTexture(m_batteryJoyconLeftTex, base + "widget_battery_joycon_left.png");
    loadStaticTexture(m_batteryJoyconRightTex, base + "widget_battery_joycon_right.png");
    loadStaticTexture(m_batteryProTex, base + "widget_battery_pro.png");
    m_preTextures.clear();
}

void WiiUMenuApp::loadProfiles(bool loadImmediately) {
    m_profiles.clear();
    m_profilesComplete = false;
    m_pendingProfileUids.clear();
    m_pendingProfileIndex = 0;
    if (!loadImmediately && m_fastReturnRequested) {
        auto state = std::make_shared<DeferredProfileList>();
        m_deferredProfileList = state;
        m_deferredProfileListFuture = m_threadPool.submit([state]() {
            AccountUid uids[8] = {};
            s32 count = 0;
            state->result = accountListAllUsers(uids, 8, &count);
            if (R_SUCCEEDED(state->result) && count > 0)
                state->uids.assign(uids, uids + count);
        });
        DebugLog::log("[profiles] account enumeration deferred off fast-return path");
        return;
    }

    AccountUid uids[8] = {};
    s32 count = 0;
    Result rc = accountListAllUsers(uids, 8, &count);
    DebugLog::log("[profiles] accountListAllUsers rc=0x%X count=%d", rc, count);
    if (R_SUCCEEDED(rc) && count > 0)
        m_pendingProfileUids.assign(uids, uids + count);

    if (loadImmediately) {
        while (m_pendingProfileIndex < m_pendingProfileUids.size())
            loadNextProfile();
        finishProfileLoading();
    } else if (!m_pendingProfileUids.empty()) {
        m_deferredProfileFrames = 1;
        DebugLog::log("[profiles] %d avatars deferred until after first frame", count);
    } else {
        finishProfileLoading();
    }
}

void WiiUMenuApp::finishProfileLoading() {
    m_profilesComplete = true;
    refreshProfileLockButton();
    DebugLog::log("[profiles] loaded count=%d", static_cast<int>(m_profiles.size()));
}

void WiiUMenuApp::refreshProfileLockButton() {
    std::optional<AccountUid> locked;
    AccountUid lockedUid{};
    if (m_config.defaultProfileEnabled &&
        hexToAccountUid(m_config.defaultProfileUid, lockedUid))
        locked = lockedUid;

    if (m_profileLock) {
        const HomeProfile* match = nullptr;
        if (locked) {
            for (const auto& profile : m_profiles) {
                if (profile.uid.uid[0] == locked->uid[0] &&
                    profile.uid.uid[1] == locked->uid[1]) {
                    match = &profile;
                    break;
                }
            }
        }
        // A locked profile that was deleted from System Settings falls back
        // to the "ask" state without rewriting the user's config.
        if (match)
            m_profileLock->setLockedProfile(match->avatar, match->nickname);
        else
            m_profileLock->clearLockedProfile();
        // Not locked: the picture of whoever started the last game, else the
        // console's first user (the silhouette only before profiles load).
        AccountUid lastUid{};
        const HomeProfile* shown = m_profiles.empty() ? nullptr : &m_profiles.front();
        if (hexToAccountUid(m_config.lastUserUid, lastUid))
            for (const auto& profile : m_profiles)
                if (profile.uid.uid[0] == lastUid.uid[0] && profile.uid.uid[1] == lastUid.uid[1])
                    shown = &profile;
        m_profileLock->setFallbackAvatar(shown ? shown->avatar : nullptr);
    }

    if (m_profileCarousel) {
        m_profileCarousel->setProfiles(m_profiles,
                                       m_profilesComplete && m_profiles.size() < 8);
        m_profileCarousel->setLockedUid(locked);
    }
}

void WiiUMenuApp::setLockedProfile(std::optional<AccountUid> uid) {
    m_config.defaultProfileEnabled = uid.has_value();
    m_config.defaultProfileUid = uid ? accountUidToHex(*uid) : std::string();
    queueConfigSave();
    refreshProfileLockButton();
    DebugLog::log("[profiles] launch profile %s", uid ? "locked" : "cleared");
}

void WiiUMenuApp::placeLayoutFlipButton() {
    if (!m_layoutFlip || !m_clock)
        return;
    // Change View is the clock's pill: its icon sits beside the time.
    m_layoutFlip->setRect(m_clock->rect());
    // Visible on HOME and inside folders (touch + controller Change View).
    m_layoutFlip->setVisible(m_topHud && m_topHud->isVisible());
    placeMusicChip();
    placeOrientationButton();
    placeNetworkPill();
}

// The top bar's corner pairs follow the side icons in it (StripPlace), at
// their pace; `dt` below 0 puts them there at once. True while they move.
bool WiiUMenuApp::placeBarCorners(float dt) {
    if (!m_topHud || !m_profileLock || !m_battery)
        return false;
    const auto place = homeSingleRow() ? placeStrip(stripSetup()) : switchu::sidebar::StripPlace{};
    if (m_barEdge == place.barEdge && m_barGap == place.barGap)
        return false;
    const float k = dt < 0.f ? 1.f : 1.f - std::exp(-dt * 12.f);
    const auto step = [k](float& value, float to) {
        value += (to - value) * k;
        if (std::abs(to - value) < 0.1f) value = to;
    };
    step(m_barEdge, place.barEdge);
    step(m_barGap, place.barGap);
    m_profileLock->setMarginLeft(m_barEdge);
    m_battery->setMarginRight(m_barEdge);
    m_topHud->layout();
    placeLayoutFlipButton();
    return true;
}

void WiiUMenuApp::placeNetworkPill() {
    if (!m_network || !m_battery)
        return;
    const nxui::Rect bat = m_battery->rect();
    m_network->setRect({bat.x - m_barGap - bat.height, bat.y, bat.height, bat.height});
    m_network->setNetwork(m_netBars);
    const bool show = m_topHud && m_topHud->isVisible();
    if (show == m_network->isVisible())
        return;
    if (!show && focusManager().current() == m_network.get())
        focusManager().setFocus(m_battery.get());
    m_network->setVisible(show);
    wireProfileLockNavigation();
}

// Wi-Fi's pill sits just left of the battery: splice it into whatever led
// there, and down goes where the battery's does.
void WiiUMenuApp::wireNetworkPillNavigation() {
    if (!m_network || !m_battery || !m_network->isVisible() || !m_battery->isVisible())
        return;
    using D = nxui::FocusDirection;
    auto* net = m_network.get();
    auto* bat = m_battery.get();
    nxui::Widget* prev = bat->getCustomNavigation(D::LEFT);
    if (prev == net)
        return;
    if (prev == bat)
        prev = nullptr;
    bat->setCustomNavigation(D::LEFT, net);
    net->setCustomNavigation(D::RIGHT, bat);
    net->setCustomNavigation(D::LEFT, prev ? prev : net);
    net->setCustomNavigation(D::UP, net);
    if (prev && prev->getCustomNavigation(D::RIGHT) == bat)
        prev->setCustomNavigation(D::RIGHT, net);
    net->removeAction(static_cast<uint64_t>(nxui::Button::DDown));
    net->removeAction(static_cast<uint64_t>(nxui::Button::LStickD));
    net->removeAction(static_cast<uint64_t>(nxui::Button::RStickD));
    nxui::Widget* down = bat->getCustomNavigation(D::DOWN);
    net->setCustomNavigation(D::DOWN, down);
    if (!down)
        net->addDirectionAction(D::DOWN, [this]() { focusHomeGridFallback(); });
}

void WiiUMenuApp::placeMusicChip() {
    if (!m_musicChip || !m_profileLock)
        return;
    const nxui::Rect lock = m_profileLock->rect();
    m_musicChip->setRect({lock.x + lock.width + m_barGap, lock.y, lock.width, lock.height});
    // Always there (it opens the player). Per source (Settings, Sleep): whether
    // it shows the song or just the note.
    const bool show = m_topHud && m_topHud->isVisible() && m_openFolderId == 0;
    m_musicChipSong = m_nowPlayingView.hasTrack &&
                      (m_config.musicChipSources & activeMusicSource()) != 0;
    {
        using switchu::icons::PackSlot;
        const int source = activeMusicSource();
        m_musicChip->setSourceSlot(source == kMusicSourceSpotify ? PackSlot::Spotify
                                   : source == kMusicSourceYouTube ? PackSlot::YouTube
                                                                   : PackSlot::Music);
    }
    m_musicChip->setCover(m_musicChipSong ? m_nowPlayingCover.get() : nullptr);
    m_musicChip->setBars(m_musicChipSong ? m_musicBars.data() : nullptr,
                         m_musicChipSong ? static_cast<int>(m_musicBars.size()) : 0);
    m_musicChip->setTrack(m_musicChipSong ? m_nowPlayingView.primary : std::string(),
                          m_musicChipSong ? m_nowPlayingView.secondary : std::string(),
                          m_musicChipSong && m_nowPlayingView.playing);
    if (show == m_musicChip->isVisible())
        return;
    if (!show && focusManager().current() == m_musicChip.get())
        focusManager().setFocus(m_profileLock.get());
    m_musicChip->setVisible(show);
    wireProfileLockNavigation();
}

void WiiUMenuApp::placeOrientationButton() {
    if (!m_orientationBtn || !m_clock)
        return;
    constexpr float kSize = 70.f;
    constexpr float kGap = 12.f;
    const nxui::Rect clock = m_clock->rect();
    // Left of the clock (portrait + landscape); UP from tiles prefers this.
    const float y = clock.y + (clock.height - kSize) * 0.5f;
    m_orientationBtn->setRect({clock.x - kGap - kSize, y, kSize, kSize});
    const bool show = m_config.homeOrientationButton
        && m_topHud && m_topHud->isVisible()
        && m_layoutFlip && m_layoutFlip->isVisible();
    m_orientationBtn->setVisible(show);
    if (show)
        syncOrientationButtonState();
}

void WiiUMenuApp::placeTitlePill() {
    if (!m_titlePill)
        return;
    const float canvasW = m_homeLayout.logicalW();
    m_titlePill->setCanvasWidth(canvasW);
    // Landscape keeps classic y=630 (~55px above page dots at 685).
    // Portrait: above the page-dot pill, clear of a 3-tall left/right legend.
    const float y = m_homeLayout.isPortrait()
        ? (m_homeLayout.pageIndicator().y - HomeLayoutMetrics::kPortraitTitleAboveDots)
        : 630.f;
    m_titlePill->setPosition(m_titlePill->rect().x, y);
    m_titlePill->relayoutForCanvas();
}

void WiiUMenuApp::applyHomeOrientationState(bool saveConfig) {
    m_config.homeOrientationCycle = sanitizeHomeOrientationCycle(
        m_config.homeOrientationCycle,
        m_config.homeOrientation,
        m_config.homeOrientationButton);

    // Remember focus before the logical canvas remaps. Off-page icons keep a
    // stale landscape rect after 6×N → 3×5 (etc.), and the blue ring would sit
    // on that ghost under the new portrait projector.
    nxui::Widget* prevFocus = focusManager().current();
    int preserveGridIdx = -1;
    std::uint64_t preserveTitleId = 0;
    if (m_grid && prevFocus && prevFocus->tag() == "glossy_icon") {
        preserveTitleId = static_cast<GlossyIcon*>(prevFocus)->titleId();
        const auto& icons = m_grid->allIcons();
        for (int i = 0; i < static_cast<int>(icons.size()); ++i) {
            if (icons[static_cast<std::size_t>(i)].get() == prevFocus) {
                preserveGridIdx = i;
                break;
            }
        }
    }

    switchu::menu::applyHomeOrientation(m_config.homeOrientation);
    app().input().setDisplayOrientation(
        static_cast<nxui::DisplayOrientation>(m_config.homeOrientation));
    reflowHomeShell();
    syncOrientationButtonState();
    placeOrientationButton();
    placeTitlePill();
    wireProfileLockNavigation();

    // Open folders use a different grid (and glass panel) per orientation —
    // rebuild the model + chrome so portrait 3×N / landscape N×M don't stick.
    // HOME must rebuild too: tile spans demote to the active grid (transpose +
    // fit), and reconfigureLayout alone keeps stale widgetColumns from the
    // previous orientation (overlaps / off-screen large tiles).
    if (m_openFolderId != 0 && m_grid) {
        applyDisplayModel(buildOpenFolderModel(m_openFolderId), preserveTitleId,
                          false, {}, true);
        refreshOpenFolderChrome();
        configureDynamicLineNavigation();
        syncPageIndicator();
    } else if (m_openFolderId == 0 && m_grid && !m_allApps.empty()) {
        reflowHomeGrid();
        configureDynamicLineNavigation();
        syncPageIndicator();
        if (preserveTitleId != 0) {
            if (focusTitle(preserveTitleId)) {
                if (auto* cur = m_grid->focusManager().current())
                    focusManager().setFocus(cur);
            } else if (preserveGridIdx >= 0 &&
                       m_grid->focusGlobalIndex(preserveGridIdx, true)) {
                if (auto* cur = m_grid->focusManager().current())
                    focusManager().setFocus(cur);
            } else {
                focusHomeGridFallback();
            }
        } else if (preserveGridIdx >= 0 &&
                   m_grid->focusGlobalIndex(preserveGridIdx, true)) {
            if (auto* cur = m_grid->focusManager().current())
                focusManager().setFocus(cur);
        }
    }

    // Chrome controls first: grid reflow above often parks focus on the
    // title/first tile, which is disorienting after an orientation flip.
    wireOrientationButtonNavigation();
    if (prevFocus && m_orientationBtn && prevFocus == m_orientationBtn.get()
        && m_orientationBtn->isVisible()) {
        focusManager().setFocus(m_orientationBtn.get());
    } else if (prevFocus && m_layoutFlip && prevFocus == m_layoutFlip.get()
               && m_layoutFlip->isVisible()) {
        focusManager().setFocus(m_layoutFlip.get());
    } else if (prevFocus && m_profileLock && prevFocus == m_profileLock.get()) {
        focusManager().setFocus(m_profileLock.get());
    } else if (prevFocus && m_battery && prevFocus == m_battery.get()
               && m_battery->isVisible()) {
        focusManager().setFocus(m_battery.get());
    } else if (prevFocus && m_network && prevFocus == m_network.get() && m_battery) {
        focusManager().setFocus(m_network->isVisible() ? static_cast<nxui::Widget*>(m_network.get())
                                                       : static_cast<nxui::Widget*>(m_battery.get()));
    } else if (preserveTitleId == 0 && preserveGridIdx < 0
               && prevFocus && prevFocus->isFocusable() && prevFocus->isVisible()) {
        focusManager().setFocus(prevFocus);
    }

    // Reflow flips portraitBackdrop; prefer a warm opposite-orientation crop
    // (no forced reload — that would discard the prefetch). Miss path still
    // reloads because setPortraitBackdrop cleared m_requestedTitleId.
    if (m_steamGridDbBackdrop) {
        m_steamGridDbBackdrop->setLayoutMode(m_appLayoutMode);
        m_backdropSyncValid = false;
        showFocusedSteamGridDbArtwork(false);
    }

    // Tile rects moved with the projection — snap the blue ring (no ease from
    // the pre-rotate ghost position).
    m_snapHomeFocus = true;
    m_forceCursorTeleport = true;
    updateCursor();
    m_forceCursorTeleport = false;
    if (saveConfig)
        queueConfigSave();
}

int WiiUMenuApp::activeGridColumns() const {
    return m_homeLayout.gridColumns(m_config.gridColumns, m_config.gridRows);
}

int WiiUMenuApp::activeGridRows() const {
    return m_homeLayout.gridRows(m_config.gridColumns, m_config.gridRows);
}

int WiiUMenuApp::landscapeGridColumns() const {
    return std::clamp(m_config.gridColumns, 1, 8);
}

int WiiUMenuApp::landscapeGridRows() const {
    return std::clamp(m_config.gridRows, 1, 5);
}

bool WiiUMenuApp::portraitLayoutDerived() const {
    return m_homeLayout.isPortrait() && !m_config.separatePortraitLayout;
}

const std::vector<std::uint64_t>& WiiUMenuApp::viewLayoutSlots() const {
    if (!m_homeLayout.isPortrait())
        return m_layoutSlots;
    if (m_config.separatePortraitLayout && !m_portraitLayoutSlots.empty())
        return m_portraitLayoutSlots;
    return m_derivedPortraitSlots;
}

std::vector<std::uint64_t>& WiiUMenuApp::mutableLayoutSlots() {
    if (m_homeLayout.isPortrait()) {
        ensurePortraitLayoutEditable();
        return m_portraitLayoutSlots;
    }
    return m_layoutSlots;
}

void WiiUMenuApp::refreshDerivedPortraitLayout() {
    m_derivedPortraitSlots = packDenseLayout(
        m_layoutSlots,
        landscapeGridColumns(), landscapeGridRows(),
        activeGridColumns(), activeGridRows());
}

void WiiUMenuApp::ensurePortraitLayoutEditable() {
    if (!m_homeLayout.isPortrait())
        return;
    const bool wasSeparate = m_config.separatePortraitLayout;
    if (!m_config.separatePortraitLayout) {
        m_config.separatePortraitLayout = true;
        queueConfigSave();
        m_accessibility.announce(nxui::I18n::instance().tr(
            "layout.separate_portrait_enabled",
            "Separate portrait layout enabled"), true, true);
    }
    if (m_portraitLayoutSlots.empty()) {
        if (m_derivedPortraitSlots.empty())
            refreshDerivedPortraitLayout();
        m_portraitLayoutSlots = m_derivedPortraitSlots;
        m_layoutDirty = true;
    }
    (void)wasSeparate;
}

void WiiUMenuApp::setSeparatePortraitLayout(bool enabled) {
    if (m_config.separatePortraitLayout == enabled)
        return;
    m_config.separatePortraitLayout = enabled;
    queueConfigSave();
    if (enabled) {
        if (m_portraitLayoutSlots.empty()) {
            refreshDerivedPortraitLayout();
            m_portraitLayoutSlots = m_derivedPortraitSlots;
            m_layoutDirty = true;
            saveMenuLayout();
        }
    } else if (m_homeLayout.isPortrait()) {
        // Fall back to landscape-derived projection; keep portraitSlots stored
        // so re-enabling restores the user's portrait arrangement.
        refreshDerivedPortraitLayout();
    }
    if (m_openFolderId == 0 && m_grid && !m_allApps.empty())
        reflowHomeGrid();
    else if (m_grid)
        reflowHomeShell();
}

std::vector<std::uint64_t> WiiUMenuApp::packDenseLayout(
    const std::vector<std::uint64_t>& source,
    int sourceCols, int sourceRows,
    int destCols, int destRows) const {
    sourceCols = std::max(1, sourceCols);
    sourceRows = std::max(1, sourceRows);
    destCols = std::max(1, destCols);
    destRows = std::max(1, destRows);
    const int srcPerPage = std::max(1, sourceCols * sourceRows);
    const int dstPerPage = std::max(1, destCols * destRows);

    auto spanOf = [&](std::uint64_t id) -> std::pair<int, int> {
        if (const auto* widget = m_widgetStore.find(
                switchu::widgets::widgetIdFromTitleId(id))) {
            const auto size = switchu::widgets::demoteWidgetTileToFit(
                widget->type, widget->size, AppLayoutMode::Grid,
                destCols, destRows);
            return {std::max(1, size.columns), std::max(1, size.rows)};
        }
        const auto size = switchu::widgets::demoteGameTileToFit(
            gameGridSize(id, AppLayoutMode::Grid), destCols, destRows);
        return {std::max(1, size.columns), std::max(1, size.rows)};
    };

    // Pack landscape page → portrait page (same index when it fits). Within a
    // page, first-fit only accepts cells where the demoted footprint fits —
    // never park a 2×3 on column 2 of a 3-wide grid (that forced 1×1 demotion).
    std::vector<std::uint64_t> out;
    std::vector<bool> reserved;
    auto ensurePages = [&](int pageCount) {
        const std::size_t need =
            static_cast<std::size_t>(std::max(1, pageCount) * dstPerPage);
        if (out.size() < need) {
            out.resize(need, 0);
            reserved.resize(need, false);
        }
    };
    auto fitsAt = [&](int index, int spanColumns, int spanRows) {
        if (index < 0 || index >= static_cast<int>(out.size()))
            return false;
        const int local = index % dstPerPage;
        const int column = local % destCols;
        const int row = local / destCols;
        if (column + spanColumns > destCols || row + spanRows > destRows)
            return false;
        for (int dy = 0; dy < spanRows; ++dy) {
            for (int dx = 0; dx < spanColumns; ++dx) {
                const int cell = index + dy * destCols + dx;
                if (cell >= static_cast<int>(out.size()) ||
                    out[static_cast<std::size_t>(cell)] != 0 ||
                    reserved[static_cast<std::size_t>(cell)])
                    return false;
            }
        }
        return true;
    };
    auto occupy = [&](int index, int spanColumns, int spanRows, std::uint64_t id) {
        out[static_cast<std::size_t>(index)] = id;
        for (int dy = 0; dy < spanRows; ++dy)
            for (int dx = 0; dx < spanColumns; ++dx)
                reserved[static_cast<std::size_t>(index + dy * destCols + dx)] =
                    true;
    };

    const int srcPages = std::max(1,
        (static_cast<int>(source.size()) + srcPerPage - 1) / srcPerPage);
    std::unordered_set<std::uint64_t> seen;
    seen.reserve(source.size());
    int spillPage = 0;

    for (int srcPage = 0; srcPage < srcPages; ++srcPage) {
        std::vector<std::uint64_t> pageItems;
        const int srcBegin = srcPage * srcPerPage;
        const int srcEnd = std::min(srcBegin + srcPerPage,
                                    static_cast<int>(source.size()));
        for (int i = srcBegin; i < srcEnd; ++i) {
            const std::uint64_t tid = source[static_cast<std::size_t>(i)];
            if (tid == 0 || !seen.insert(tid).second)
                continue;
            pageItems.push_back(tid);
        }
        if (pageItems.empty()) {
            // Keep page alignment so later landscape pages stay put.
            spillPage = std::max(spillPage, srcPage + 1);
            ensurePages(spillPage);
            continue;
        }

        // Prefer the matching portrait page index; never go backwards so prior
        // landscape pages keep their room (trailing empties OK, no reshuffle).
        int destPage = std::max(spillPage, srcPage);
        for (const std::uint64_t id : pageItems) {
            const auto [spanColumns, spanRows] = spanOf(id);
            bool placed = false;
            for (int page = destPage; !placed; ++page) {
                ensurePages(page + 1);
                const int pageStart = page * dstPerPage;
                for (int local = 0; local < dstPerPage; ++local) {
                    const int index = pageStart + local;
                    if (!fitsAt(index, spanColumns, spanRows))
                        continue;
                    occupy(index, spanColumns, spanRows, id);
                    destPage = page;
                    placed = true;
                    break;
                }
            }
        }
        spillPage = destPage;
        // Next landscape page prefers its own index when there's room.
        if (srcPage + 1 > spillPage)
            spillPage = srcPage + 1;
    }

    const int minSlots = std::max(dstPerPage * kMinHomePages,
                                  static_cast<int>(out.size()));
    const int rounded = ((minSlots + dstPerPage - 1) / dstPerPage) * dstPerPage;
    if (static_cast<int>(out.size()) < rounded) {
        out.resize(static_cast<std::size_t>(rounded), 0);
        reserved.resize(out.size(), false);
    }
    return out;
}

nxui::Rect WiiUMenuApp::homeGridRect() const {
    if (!m_homeLayout.isPortrait()) {
        if (m_openFolderId != 0)
            return kFolderGridRect;
        return {kGridRectX, kGridRectY, kGridRectW, kGridRectH};
    }
    const bool singleRowStrip = m_appLayoutMode == AppLayoutMode::DynamicLine
        && m_openFolderId == 0;
    return m_homeLayout.gridBand(m_openFolderId != 0, singleRowStrip);
}

void WiiUMenuApp::reflowHomeShell() {
    m_homeLayout.orientation = m_config.homeOrientation;
    const bool portrait = m_homeLayout.isPortrait();
    const float lw = m_homeLayout.logicalW();
    const float lh = m_homeLayout.logicalH();
    const auto orient =
        static_cast<nxui::DisplayOrientation>(m_config.homeOrientation);

    // Portrait: logical 720x1280 + Renderer projection (nwindow identity).
    // Landscape/180: classic 1280x720 + nwindow for 180 only.
    if (portrait) {
        app().renderer().setLayoutOrientation(orient, lw, lh);
        app().input().setLogicalLayoutSize(lw, lh);
    } else {
        app().renderer().setLayoutOrientation(
            nxui::DisplayOrientation::Landscape0, 0.f, 0.f);
        app().input().setLogicalLayoutSize(1280.f, 720.f);
    }

    if (!portrait) {
        if (m_bgLayer)
            m_bgLayer->setRect({0.f, 0.f, 1280.f, 720.f});
        if (m_contentLayer)
            m_contentLayer->setRect({0.f, 0.f, 1280.f, 720.f});
        if (m_overlayLayer)
            m_overlayLayer->setRect({0.f, 0.f, 1280.f, 720.f});
        if (m_folderBackdrop)
            m_folderBackdrop->setRect({0.f, 0.f, 1280.f, 720.f});
        if (m_folderZoom)
            m_folderZoom->setRect({0.f, 0.f, 1280.f, 720.f});
        if (m_background) {
            m_background->setRect({0.f, 0.f, 1280.f, 720.f});
            auto cfg = m_background->config();
            cfg.imageCover = m_effectivePreset.background.imageCover;
            cfg.imageFocusX = m_effectivePreset.background.imageFocusX;
            cfg.imageFocusY = m_effectivePreset.background.imageFocusY;
            m_background->setConfig(cfg);
        }
        if (m_steamGridDbBackdrop) {
            m_steamGridDbBackdrop->setRect({0.f, 0.f, 1280.f, 720.f});
            applySteamGridDbHeroPresentation();
        }
        if (m_topHud) {
            m_topHud->setRect({0.f, 0.f, 1280.f, 90.f});
            m_topHud->layout();
        }
        if (m_pageIndicator)
            m_pageIndicator->placeOnCanvas(1280.f, 685.f);
        m_sidebar.setCanvasSize(1280.f, 720.f);
    } else {
        if (m_bgLayer)
            m_bgLayer->setRect({0.f, 0.f, lw, lh});
        if (m_contentLayer)
            m_contentLayer->setRect({0.f, 0.f, lw, lh});
        if (m_overlayLayer)
            m_overlayLayer->setRect({0.f, 0.f, lw, lh});
        if (m_folderBackdrop)
            m_folderBackdrop->setRect({0.f, 0.f, lw, lh});
        if (m_folderZoom)
            m_folderZoom->setRect({0.f, 0.f, lw, lh});
        if (m_background) {
            m_background->setRect(m_homeLayout.contentCanvas());
            auto cfg = m_background->config();
            // Cover the tall canvas (no letterbox bars); landscape restores preset.
            cfg.imageCover = true;
            m_background->setConfig(cfg);
        }
        // Heroes use the same full logical canvas + cover fill as wallpaper.
        if (m_steamGridDbBackdrop) {
            m_steamGridDbBackdrop->setRect(m_homeLayout.contentCanvas());
            applySteamGridDbHeroPresentation();
        }
        if (m_topHud) {
            m_topHud->setRect(m_homeLayout.topHud());
            m_topHud->layout();
        }
        if (m_pageIndicator) {
            const nxui::Rect pi = m_homeLayout.pageIndicator();
            m_pageIndicator->placeOnCanvas(lw, pi.y);
        }
        m_sidebar.setCanvasSize(lw, lh);
    }

    // Swap landscape ↔ portrait theme wallpaper when Flip-Grip toggles.
    // Only when the orientation actually differs from what the resources were
    // applied for: buildGrid() calls this unconditionally after the first
    // apply, which re-ran the whole font/background pass for nothing.
    if (m_background && m_themeResourcesPortrait != (portrait ? 1 : 0))
        applyThemeResources(m_effectivePreset);

    // Dialogs / lock / launch / context menus use logical canvas bounds.
    const float canvasW = portrait ? lw : 1280.f;
    const float canvasH = portrait ? lh : 720.f;
    if (m_dialog) m_dialog->setCanvasSize(canvasW, canvasH);
    if (m_userSelect) m_userSelect->setCanvasSize(canvasW, canvasH);
    if (m_contextMenu) m_contextMenu->setCanvasSize(canvasW, canvasH);
    if (m_progressDialog) m_progressDialog->setCanvasSize(canvasW, canvasH);
    if (m_lockScreen) m_lockScreen->setCanvasSize(canvasW, canvasH);
    if (m_lockAuthOverlay) m_lockAuthOverlay->setCanvasSize(canvasW, canvasH);
    if (m_launchAnim) m_launchAnim->setCanvasSize(canvasW, canvasH);
    if (m_folderBackdrop) m_folderBackdrop->setCanvasSize(canvasW, canvasH);
    if (m_quickSettings) m_quickSettings->setCanvasSize(canvasW, canvasH);
    if (m_gameOptions) m_gameOptions->setCanvasSize(canvasW, canvasH);
    if (m_folderOptions) m_folderOptions->setCanvasSize(canvasW, canvasH);
    if (m_settings) m_settings->setCanvasSize(canvasW, canvasH);
    if (m_themeShop) m_themeShop->setCanvasSize(canvasW, canvasH);
    if (m_steamGridDbPicker) m_steamGridDbPicker->setCanvasSize(canvasW, canvasH);
    if (m_heroCustomize) m_heroCustomize->setCanvasSize(canvasW, canvasH);
    if (m_controllerTest) m_controllerTest->setCanvasSize(canvasW, canvasH);
    if (m_profileCarousel) m_profileCarousel->setCanvasSize(canvasW, canvasH);
    if (m_textEntry) m_textEntry->setCanvasSize(canvasW, canvasH);

    m_sidebar.setDynamicLineLayout(homeSingleRow(), placeStrip(stripSetup()));
    placeLayoutFlipButton();

    if (m_grid) {
        m_grid->setRect(homeGridRect());
        if (m_appLayoutMode != AppLayoutMode::DynamicLine) {
            int cols = activeGridColumns();
            int rows = activeGridRows();
            if (m_openFolderId != 0)
                std::tie(cols, rows) = folderViewDimensions(m_openFolderId);
            const GridLayoutMetrics metrics =
                computeGridLayoutMetrics(cols, rows);
            m_grid->reconfigureLayout(cols, rows,
                                     metrics.cellW, metrics.cellH,
                                     metrics.padX, metrics.padY);
        }
    }
}

void WiiUMenuApp::cycleHomeOrientation() {
    m_config.homeOrientationCycle = sanitizeHomeOrientationCycle(
        m_config.homeOrientationCycle,
        m_config.homeOrientation,
        true);
    m_config.homeOrientation = nextHomeOrientation(
        m_config.homeOrientation, m_config.homeOrientationCycle);
    applyHomeOrientationState(true);
}

void WiiUMenuApp::syncOrientationButtonState() {
    if (!m_orientationBtn)
        return;
    m_orientationBtn->setOrientation(m_config.homeOrientation);
}

void WiiUMenuApp::wireOrientationButtonNavigation() {
    if (!m_orientationBtn || !m_orientationBtn->isVisible())
        return;
    auto* orient = m_orientationBtn.get();
    orient->setCustomNavigation(nxui::FocusDirection::UP, orient);
    orient->setCustomNavigation(nxui::FocusDirection::DOWN, nullptr);
    orient->removeAction(static_cast<uint64_t>(nxui::Button::DDown));
    orient->removeAction(static_cast<uint64_t>(nxui::Button::LStickD));
    orient->removeAction(static_cast<uint64_t>(nxui::Button::RStickD));
    orient->addDirectionAction(nxui::FocusDirection::DOWN, [this]() {
        focusHomeGridFallback();
    });
}

bool WiiUMenuApp::keepLayoutFlipFocus() const {
    return m_retainLayoutFlipFocus && m_layoutFlip && m_layoutFlip->isVisible();
}

void WiiUMenuApp::restoreLayoutFlipFocusIfNeeded() {
    if (!m_retainLayoutFlipFocus || !m_layoutFlip)
        return;
    // Wait out the layout morph so focus isn't stolen by icon rebuilds.
    if (m_grid && m_grid->isLayoutMorphing())
        return;
    if (m_layoutTransition.kind != LayoutTransitionKind::Idle)
        return;
    placeLayoutFlipButton();
    // Rebuild strip neighbors (flip LEFT/RIGHT) after the morph settles.
    wireProfileLockNavigation();
    if (m_layoutFlip->isVisible()) {
        focusManager().setFocus(m_layoutFlip.get());
        updateCursor();
    }
    m_retainLayoutFlipFocus = false;
}

void WiiUMenuApp::focusHomeGridFallback() {
    if (!m_grid || m_navigator.route() != switchu::navigation::Route::Home)
        return;
    if (auto* target = m_grid->focusManager().current();
        target && target->isFocusable() && target->isVisible()) {
        focusManager().setFocus(target);
        return;
    }
    for (int i = 0; i < static_cast<int>(m_grid->allIcons().size()); ++i) {
        if (!m_grid->focusGlobalIndex(i, true))
            continue;
        if (auto* cur = m_grid->focusManager().current()) {
            focusManager().setFocus(cur);
            return;
        }
    }
}

std::uint64_t WiiUMenuApp::mostRecentlyOpenedTitleId() const {
    std::uint64_t bestId = 0;
    std::uint64_t bestSeq = 0;
    for (const auto& entry : m_config.lastOpened) {
        if (entry.second >= bestSeq && entry.first != 0) {
            bestSeq = entry.second;
            bestId = entry.first;
        }
    }
    return bestId;
}

void WiiUMenuApp::ensureHomeTitleFocus(std::uint64_t preferredTitleId) {
    if (!m_grid)
        return;

    auto focusOk = [this]() {
        auto* cur = focusManager().current();
        return cur && cur->isFocusable() && cur->isVisible()
            && isCurrentFocusableWidget(cur);
    };

    // Back from software opened on the side panel: on its button again.
    if (m_sidebarReturnTitle != 0)
        for (const auto* side : {&m_sidebar.leftButtons(), &m_sidebar.rightButtons()})
            for (const auto& btn : *side)
                if (m_sidebar.appTitleId(btn.get()) == m_sidebarReturnTitle) {
                    focusManager().setFocus(btn.get());
                    if (focusOk()) return;
                }

    if (preferredTitleId != 0 && focusTitle(preferredTitleId, true) && focusOk())
        return;

#ifdef SWITCHU_MENU
    const std::uint64_t suspended = m_launcher.suspendedTitleId();
    if (suspended != 0 && focusTitle(suspended, true) && focusOk())
        return;
#endif

    // A console start always opens on the first page, not on the last game's.
    const std::uint64_t recent = m_consoleBoot ? 0 : mostRecentlyOpenedTitleId();
    if (recent != 0 && focusTitle(recent, true) && focusOk())
        return;

    if (auto* gridCur = m_grid->focusManager().current();
        gridCur && gridCur->isFocusable()) {
        focusManager().setFocus(gridCur);
        if (focusOk())
            return;
    }

    for (int i = 0; i < static_cast<int>(m_grid->allIcons().size()); ++i) {
        if (m_grid->focusGlobalIndex(i, true)) {
            if (auto* cur = m_grid->focusManager().current()) {
                focusManager().setFocus(cur);
                if (focusOk())
                    return;
            }
        }
    }
    DebugLog::log("[focus] ensureHomeTitleFocus failed layout=%d",
                  static_cast<int>(m_appLayoutMode));
}

void WiiUMenuApp::wireLayoutFlipNavigation() {
    if (!m_layoutFlip)
        return;
    auto* flip = m_layoutFlip.get();
    // UP/DOWN only — LEFT/RIGHT neighbors are owned by wireProfileLockNavigation
    // so this helper cannot clobber the chrome strip.
    flip->setCustomNavigation(nxui::FocusDirection::UP, flip);
    flip->setCustomNavigation(nxui::FocusDirection::DOWN, nullptr);
    flip->removeAction(static_cast<uint64_t>(nxui::Button::DDown));
    flip->removeAction(static_cast<uint64_t>(nxui::Button::LStickD));
    flip->removeAction(static_cast<uint64_t>(nxui::Button::RStickD));
    flip->addDirectionAction(nxui::FocusDirection::DOWN, [this]() {
        focusHomeGridFallback();
    });
}

void WiiUMenuApp::wireProfileLockNavigation() {
    if (!m_profileLock)
        return;
    auto* lock = m_profileLock.get();
    const auto& leftButtons = m_sidebar.leftButtons();
    const auto& rightButtons = m_sidebar.rightButtons();
    auto* flip = (m_layoutFlip && m_layoutFlip->isVisible()) ? m_layoutFlip.get() : nullptr;
    auto* orient = (m_orientationBtn && m_orientationBtn->isVisible())
        ? m_orientationBtn.get() : nullptr;
    auto* battery = (m_battery && m_battery->isVisible()) ? m_battery.get() : nullptr;
    nxui::Widget* firstLeft = leftButtons.empty() ? nullptr : leftButtons.front().get();
    nxui::Widget* lastLeft = leftButtons.empty() ? nullptr : leftButtons.back().get();
    nxui::Widget* firstRight = rightButtons.empty() ? nullptr : rightButtons.front().get();
    nxui::Widget* lastRight = rightButtons.empty() ? nullptr : rightButtons.back().get();

    // UP from tiles: Orientation first when enabled, else Change View, else profile.
    nxui::Widget* chromeUp = orient
        ? static_cast<nxui::Widget*>(orient)
        : (flip ? static_cast<nxui::Widget*>(flip)
                : static_cast<nxui::Widget*>(lock));

    lock->setCustomNavigation(nxui::FocusDirection::LEFT, lock);
    lock->setCustomNavigation(nxui::FocusDirection::UP, lock);
    lock->setCustomNavigation(nxui::FocusDirection::DOWN, nullptr);
    lock->removeAction(static_cast<uint64_t>(nxui::Button::DDown));
    lock->removeAction(static_cast<uint64_t>(nxui::Button::LStickD));
    lock->removeAction(static_cast<uint64_t>(nxui::Button::RStickD));

    if (battery) {
        battery->setCustomNavigation(nxui::FocusDirection::UP, battery);
        battery->setCustomNavigation(nxui::FocusDirection::RIGHT, battery);
        battery->removeAction(static_cast<uint64_t>(nxui::Button::DDown));
        battery->removeAction(static_cast<uint64_t>(nxui::Button::LStickD));
        battery->removeAction(static_cast<uint64_t>(nxui::Button::RStickD));
    }

    wireLayoutFlipNavigation();
    wireOrientationButtonNavigation();

    {
        // Grid chrome: [profile] ↔ [orient?] ↔ [flip] ↔ [battery]
        // (orient sits left of the clock; flip is the clock's own pill.)
        // DOWN from profile → left column; DOWN from battery → right column.
        lock->setCustomNavigation(nxui::FocusDirection::RIGHT,
                                  orient ? static_cast<nxui::Widget*>(orient)
                                         : (flip ? static_cast<nxui::Widget*>(flip)
                                                 : (battery ? static_cast<nxui::Widget*>(battery)
                                                            : nullptr)));
        if (orient) {
            orient->setCustomNavigation(nxui::FocusDirection::LEFT,
                                        static_cast<nxui::Widget*>(lock));
            orient->setCustomNavigation(nxui::FocusDirection::RIGHT,
                flip ? static_cast<nxui::Widget*>(flip)
                     : (battery ? static_cast<nxui::Widget*>(battery)
                                : static_cast<nxui::Widget*>(orient)));
        }
        if (flip) {
            flip->setCustomNavigation(nxui::FocusDirection::LEFT,
                orient ? static_cast<nxui::Widget*>(orient)
                       : static_cast<nxui::Widget*>(lock));
            flip->setCustomNavigation(nxui::FocusDirection::RIGHT,
                battery ? static_cast<nxui::Widget*>(battery)
                        : static_cast<nxui::Widget*>(flip));
        }
        if (battery) {
            battery->setCustomNavigation(nxui::FocusDirection::LEFT,
                                         flip ? static_cast<nxui::Widget*>(flip)
                                              : (orient ? static_cast<nxui::Widget*>(orient)
                                                        : static_cast<nxui::Widget*>(lock)));
            // Columns: the right one's top. Single-row strip: the button
            // right under the battery, the right group's last.
            const bool strip = m_appLayoutMode == AppLayoutMode::DynamicLine;
            nxui::Widget* underBattery = strip ? lastRight : firstRight;
            if (underBattery) {
                battery->setCustomNavigation(nxui::FocusDirection::DOWN, underBattery);
                underBattery->setCustomNavigation(nxui::FocusDirection::UP, battery);
            } else {
                battery->setCustomNavigation(nxui::FocusDirection::DOWN, nullptr);
                battery->addDirectionAction(nxui::FocusDirection::DOWN, [this]() {
                    focusHomeGridFallback();
                });
            }
        }
        if (firstLeft) {
            lock->setCustomNavigation(nxui::FocusDirection::DOWN, firstLeft);
            firstLeft->setCustomNavigation(nxui::FocusDirection::UP, lock);
        }
        if (m_grid)
            m_grid->setDynamicLineUpTarget(chromeUp);
    }

    // The music tile, when shown, sits between the profile and what followed it.
    if (m_musicChip && m_musicChip->isVisible()) {
        auto* chip = m_musicChip.get();
        nxui::Widget* next = lock->getCustomNavigation(nxui::FocusDirection::RIGHT);
        if (next == lock) next = nullptr;
        lock->setCustomNavigation(nxui::FocusDirection::RIGHT, chip);
        chip->setCustomNavigation(nxui::FocusDirection::LEFT, lock);
        chip->setCustomNavigation(nxui::FocusDirection::RIGHT, next ? next : chip);
        chip->setCustomNavigation(nxui::FocusDirection::UP, chip);
        if (next && next->getCustomNavigation(nxui::FocusDirection::LEFT) == lock)
            next->setCustomNavigation(nxui::FocusDirection::LEFT, chip);
        nxui::Widget* down = lock->getCustomNavigation(nxui::FocusDirection::DOWN);
        chip->setCustomNavigation(nxui::FocusDirection::DOWN, down);
        chip->removeAction(static_cast<uint64_t>(nxui::Button::DDown));
        chip->removeAction(static_cast<uint64_t>(nxui::Button::LStickD));
        chip->removeAction(static_cast<uint64_t>(nxui::Button::RStickD));
        if (!down) {
            chip->addDirectionAction(nxui::FocusDirection::DOWN, [this]() {
                focusHomeGridFallback();
            });
        }
    }
    wireNetworkPillNavigation();
    if (m_openFolderId == 0 && homeSingleRow())
        wireStripNavigation();
}

// The one-row view's side buttons, where they are not the row under the bar
// that the wiring above expects.
void WiiUMenuApp::wireStripNavigation() {
    using D = nxui::FocusDirection;
    const auto setup = stripSetup();
    const auto shown = [](nxui::Widget* w) { return w && w->isVisible() ? w : nullptr; };
    nxui::Widget* clock = shown(m_layoutFlip.get());
    nxui::Widget* rotate = shown(m_orientationBtn.get());

    if (placeStrip(setup).inBar) {
        // One line with everything in the bar; down goes to the games (the
        // buttons themselves already do).
        std::vector<nxui::Widget*> line{m_profileLock.get(), shown(m_musicChip.get())};
        for (const auto& b : m_sidebar.leftButtons()) line.push_back(b.get());
        line.push_back(rotate);
        line.push_back(clock);
        for (const auto& b : m_sidebar.rightButtons()) line.push_back(b.get());
        line.push_back(shown(m_network.get()));
        line.push_back(shown(m_battery.get()));
        line.erase(std::remove(line.begin(), line.end(), nullptr), line.end());
        for (std::size_t i = 0; i < line.size(); ++i) {
            line[i]->setCustomNavigation(D::LEFT, line[i > 0 ? i - 1 : 0]);
            line[i]->setCustomNavigation(D::RIGHT, line[std::min(i + 1, line.size() - 1)]);
            line[i]->setCustomNavigation(D::UP, line[i]);
        }
        for (nxui::Widget* w : {static_cast<nxui::Widget*>(m_profileLock.get()),
                                shown(m_musicChip.get()), shown(m_network.get()),
                                shown(m_battery.get())}) {
            if (!w) continue;
            w->setCustomNavigation(D::DOWN, nullptr);
            w->removeAction(static_cast<uint64_t>(nxui::Button::DDown));
            w->removeAction(static_cast<uint64_t>(nxui::Button::LStickD));
            w->removeAction(static_cast<uint64_t>(nxui::Button::RStickD));
            w->addDirectionAction(D::DOWN, [this]() { focusHomeGridFallback(); });
        }
        return;
    }

    // Right between the clock and the games: up and down stop there too.
    std::vector<nxui::Widget*> icons;
    for (const auto* side : {&m_sidebar.leftButtons(), &m_sidebar.rightButtons()})
        for (const auto& b : *side) icons.push_back(b.get());
    if (setup.align != switchu::sidebar::StripAlign::Center || icons.empty())
        return;
    nxui::Widget* middle = icons[(icons.size() - 1) / 2];
    for (nxui::Widget* w : {rotate, clock}) {
        if (!w) continue;
        w->removeAction(static_cast<uint64_t>(nxui::Button::DDown));
        w->removeAction(static_cast<uint64_t>(nxui::Button::LStickD));
        w->removeAction(static_cast<uint64_t>(nxui::Button::RStickD));
        w->setCustomNavigation(D::DOWN, middle);
        middle->setCustomNavigation(D::UP, w);
    }
    if (m_grid)
        m_grid->setDynamicLineUpTarget(middle);
}

void WiiUMenuApp::loadNextProfile() {
    if (m_pendingProfileIndex >= m_pendingProfileUids.size())
        return;

    const AccountUid uid = m_pendingProfileUids[m_pendingProfileIndex++];
    AccountProfile profile{};
    if (R_SUCCEEDED(accountGetProfile(&profile, uid))) {
        HomeProfile entry;
        entry.uid = uid;

        AccountProfileBase base{};
        AccountUserData userData{};
        if (R_SUCCEEDED(accountProfileGet(&profile, &userData, &base)))
            entry.nickname = base.nickname;

        u32 imgSize = 0;
        if (R_SUCCEEDED(accountProfileGetImageSize(&profile, &imgSize)) && imgSize > 0) {
            std::vector<uint8_t> imgBuf(imgSize);
            u32 realSize = 0;
            if (R_SUCCEEDED(accountProfileLoadImage(&profile, imgBuf.data(), imgSize, &realSize))
                    && realSize > 0) {
                auto avatar = std::make_shared<nxui::Texture>();
                if (avatar->loadFromMemory(app().gpu(), app().renderer(),
                                           imgBuf.data(), realSize, 256))
                    entry.avatar = std::move(avatar);
            }
        }

        accountProfileClose(&profile);
        m_profiles.push_back(std::move(entry));
        refreshProfileLockButton();
    } else {
        // The service can be busy while HOME starts: asked again after the
        // others, or that player would be missing until the next start.
        const bool again = m_profileRetries++ < 5;
        DebugLog::log("[profiles] account not read%s", again ? ", asking again" : "");
        if (again) m_pendingProfileUids.push_back(uid);
    }

    if (m_pendingProfileIndex >= m_pendingProfileUids.size())
        finishProfileLoading();
}

WiiUMenuApp::GridLayoutMetrics WiiUMenuApp::computeGridLayoutMetrics() const {
    return computeGridLayoutMetrics(activeGridColumns(), activeGridRows());
}

WiiUMenuApp::GridLayoutMetrics WiiUMenuApp::computeGridLayoutMetrics(int cols,
                                                                      int rows) const {
    cols = std::clamp(cols, 1, 8);
    // Folders in portrait can be 4×6 (Large); HOME stays ≤5 via activeGridRows.
    rows = std::clamp(rows, 1, 8);

    const float baseGridW = cols * kGridBaseCellW + (cols - 1) * kGridBasePadX;
    const float baseGridH = rows * kGridBaseCellH + (rows - 1) * kGridBasePadY;

    float safeW;
    float safeH;
    if (!m_homeLayout.isPortrait()) {
        safeW = std::max(1.f, kGridRectW - (kGridSafeSideMargin * 2.f));
        safeH = std::max(1.f, kGridRectH - (kGridSafeTopBottomMargin * 2.f));
    } else {
        const nxui::Rect band = homeGridRect();
        const float side = m_homeLayout.gridSafeSideMargin();
        safeW = std::max(1.f, band.width - (side * 2.f));
        safeH = std::max(1.f, band.height - (kGridSafeTopBottomMargin * 2.f));
    }

    const float scaleW = safeW / baseGridW;
    const float scaleH = safeH / baseGridH;
    const float scale = std::min(1.f, std::min(scaleW, scaleH));

    GridLayoutMetrics m;
    // Portrait folders / grids need smaller floors so 3×N fits in ~520px width.
    const float minCell = m_homeLayout.isPortrait() ? 72.f : 88.f;
    const float minPad = m_homeLayout.isPortrait() ? 6.f : 8.f;
    m.cellW = std::max(minCell, kGridBaseCellW * scale);
    m.cellH = std::max(minCell, kGridBaseCellH * scale);
    m.padX = std::max(minPad, kGridBasePadX * scale);
    m.padY = std::max(minPad, kGridBasePadY * scale);
    return m;
}

std::pair<int, int> WiiUMenuApp::folderGridDimensions(std::uint32_t folderId) const {
    const auto* folder = m_folderStore.find(folderId);
    return folder ? m_folderStore.gridFor(*folder) : std::pair<int, int>{5, 3};
}

std::string WiiUMenuApp::folderGridLabel(const switchu::folders::Folder& folder) const {
    const auto [columns, rows] = m_folderStore.gridFor(folder);
    const std::string size = std::to_string(columns) + " × " + std::to_string(rows);
    if (folder.columns > 0)
        return size;
    return nxui::I18n::instance().tr("folder.grid_home", "Same as HOME") + " (" + size + ")";
}

std::pair<int, int> WiiUMenuApp::folderViewDimensions(std::uint32_t folderId) const {
    const auto stored = folderGridDimensions(folderId);
    if (!m_homeLayout.isPortrait())
        return stored;
    // Landscape 4×2 / 5×3 / 6×4. Large (24 tiles) was 3×8 — too chunky in
    // portrait; use 4×6. Small/Medium stay 3×N.
    if (stored.first == 6 && stored.second == 4)
        return {4, 6};
    const int tiles = std::max(1, stored.first * stored.second);
    constexpr int kPortraitCols = 3;
    const int rows = std::max(2, (tiles + kPortraitCols - 1) / kPortraitCols);
    return {kPortraitCols, rows};
}

void WiiUMenuApp::reflowHomeGrid() {
    if (!m_grid)
        return;

    // Folder-aware models include synthetic entries which must never be sent
    // to the icon loader as application title IDs. Rebuild them through the
    // same composition path used at startup when grid dimensions change.
    if (!m_allApps.empty() && m_openFolderId == 0) {
        std::uint64_t focused = 0;
        if (auto* current = m_grid->focusManager().current();
            current && current->tag() == "glossy_icon")
            focused = static_cast<GlossyIcon*>(current)->titleId();
        applyDisplayModel(buildRootFolderModel(), focused, false);
        if (m_layoutDirty) saveMenuLayout();
        return;
    }

    const int oldFocusedIndex = m_grid->focusedGlobalIndex();
    const int oldPage = m_grid->currentPage();
    uint64_t focusedTitleId = 0;
    if (oldFocusedIndex >= 0 && oldFocusedIndex < m_model.count())
        focusedTitleId = m_model.at(oldFocusedIndex).titleId;

    std::unordered_map<uint64_t, AppEntry> byId;
    std::vector<uint64_t> appOrder;
    byId.reserve((size_t)std::max(0, m_model.count()));
    appOrder.reserve((size_t)std::max(0, m_model.count()));
    for (const auto& entry : m_model.entries()) {
        if (entry.titleId == 0 || byId.count(entry.titleId))
            continue;
        appOrder.push_back(entry.titleId);
        byId.emplace(entry.titleId, entry);
    }

    if (portraitLayoutDerived())
        refreshDerivedPortraitLayout();
    std::vector<uint64_t> slots = viewLayoutSlots();
    if (slots.empty())
        slots = appOrder;

    std::unordered_set<uint64_t> placed;
    placed.reserve(byId.size());
    for (auto& slotTid : slots) {
        if (slotTid == 0)
            continue;
        if (!byId.count(slotTid) || placed.count(slotTid)) {
            slotTid = 0;
            continue;
        }
        placed.insert(slotTid);
    }

    for (uint64_t tid : appOrder) {
        if (placed.count(tid))
            continue;

        auto emptyIt = std::find(slots.begin(), slots.end(), 0);
        if (emptyIt != slots.end())
            *emptyIt = tid;
        else
            slots.push_back(tid);
        placed.insert(tid);
    }

    const int cols = activeGridColumns();
    const int rows = activeGridRows();
    const int perPage = std::max(1, cols * rows);
    int minSlots = std::max(perPage * kMinHomePages, (int)slots.size());
    int roundedSlots = ((minSlots + perPage - 1) / perPage) * perPage;
    if ((int)slots.size() < roundedSlots)
        slots.resize(roundedSlots, 0);

    if (portraitLayoutDerived()) {
        m_derivedPortraitSlots = slots;
    } else if (m_homeLayout.isPortrait() && m_config.separatePortraitLayout) {
        if (slots != m_portraitLayoutSlots) {
            m_portraitLayoutSlots = std::move(slots);
            slots = m_portraitLayoutSlots;
            m_layoutDirty = true;
        }
    } else if (slots != m_layoutSlots) {
        m_layoutSlots = slots;
        m_layoutDirty = true;
    }

    GridModel rebuiltModel;
    for (uint64_t tid : slots) {
        if (tid == 0) {
            rebuiltModel.addEntry(AppEntry{});
            continue;
        }

        auto it = byId.find(tid);
        if (it != byId.end())
            rebuiltModel.addEntry(it->second);
        else
            rebuiltModel.addEntry(AppEntry{});
    }

    std::vector<std::shared_ptr<GlossyIcon>> icons;
    icons.reserve((size_t)std::max(0, rebuiltModel.count()));
    const auto& oldIcons = m_grid->allIcons();
    for (int i = 0; i < rebuiltModel.count(); ++i) {
        if (i < (int)oldIcons.size() && oldIcons[i] &&
            i < m_model.count() &&
            m_model.at(i).titleId == rebuiltModel.at(i).titleId) {
            icons.push_back(oldIcons[i]);
            if (rebuiltModel.at(i).isFolder()) {
                const auto& entry = rebuiltModel.at(i);
                oldIcons[i]->setFolderPreviewCount(entry.folderPreviewCount);
                oldIcons[i]->setFolderColorIndex(entry.folderColorIndex);
                oldIcons[i]->setFolderLogo(folderLogoTexture(entry.folderId));
                oldIcons[i]->setFolderCoverTitleId(entry.folderCoverTitleId);
                oldIcons[i]->setFolderStyleIndex(m_config.folderStyle);
                oldIcons[i]->setFolderShowCover(m_config.folderShowCover);
                oldIcons[i]->setGridSpan(entry.widgetColumns, entry.widgetRows);
                const bool tallPosterTile = switchu::widgets::isTallPosterGameTile(
                    entry.widgetColumns, entry.widgetRows);
                oldIcons[i]->setPosterFrame(
                    (preferSingleRowPosters() || tallPosterTile)
                    && SteamGridDbManager::hasPoster(entry.titleId));
                const bool landscapeTile = switchu::widgets::isLandscapeWideGameTile(
                    entry.widgetColumns, entry.widgetRows);
                if (m_appLayoutMode == AppLayoutMode::Grid
                    && (landscapeTile || tallPosterTile)
                    && (SteamGridDbManager::hasPoster(entry.titleId)
                        || SteamGridDbManager::hasGridWide(entry.titleId)
                        || SteamGridDbManager::hasHeroPresentation(entry.titleId))) {
                    ensureGameArtwork(entry.titleId);
                }
                oldIcons[i]->setWideGameTextures(nullptr, nullptr);
                oldIcons[i]->setTallGamePoster(nullptr);
            }
        } else {
            auto icon = makeIcon(rebuiltModel.at(i));
            icon->setBaseColor(m_theme.iconDefault);
            icons.push_back(std::move(icon));
        }
    }

    m_model = std::move(rebuiltModel);
    syncSingleRowPosterPresentation(false);
    std::vector<uint64_t> reflowedTitleIds;
    reflowedTitleIds.reserve((size_t)std::max(0, m_model.count()));
    for (int i = 0; i < m_model.count(); ++i)
        reflowedTitleIds.push_back(m_model.at(i).titleId);
    m_iconStreamer.reconcileTitleIds(reflowedTitleIds);

    // Pack + view share activeGrid* (portrait transpose / demote-to-fit).
    const int viewCols = activeGridColumns();
    const int viewRows = activeGridRows();
    GridLayoutMetrics gridMetrics = computeGridLayoutMetrics(viewCols, viewRows);
    m_grid->setPageTransition(m_config.pageTransitionMode);
    m_grid->setup(std::move(icons), viewCols, viewRows,
                  gridMetrics.cellW, gridMetrics.cellH,
                  gridMetrics.padX, gridMetrics.padY);

    int targetIndex = -1;
    if (focusedTitleId != 0)
        targetIndex = findTitleIndex(focusedTitleId);
    if (targetIndex < 0 && oldFocusedIndex >= 0 && m_model.count() > 0)
        targetIndex = std::clamp(oldFocusedIndex, 0, m_model.count() - 1);

    if (targetIndex >= 0)
        m_grid->focusGlobalIndex(targetIndex);
    else
        m_grid->setPage(oldPage);

    for (auto* icon : m_grid->pageIcons()) {
        if (icon)
            icon->forceVisible();
    }

    m_iconStreamer.onPageChanged(m_grid->currentPage(), m_grid->iconsPerPage(),
                                 app().gpu(), app().renderer(),
                                 m_grid->allIcons());

    const bool overlayActive =
        (m_dialog && m_dialog->isActive()) ||
        (m_themeShop && m_themeShop->isActive()) ||
        (m_settings && m_settings->isActive()) ||
        (m_userSelect && m_userSelect->isActive());
    if (!overlayActive) {
        if (auto* cur = m_grid->focusManager().current())
            focusManager().setFocus(cur);
        updateCursor();
    }

    DebugLog::log("[grid] reflowed layout cols=%d rows=%d apps=%d page=%d",
                  cols, rows, m_model.count(), m_grid->currentPage());
}

void WiiUMenuApp::loadMenuLayout() {
    m_layoutSlots.clear();
    m_portraitLayoutSlots.clear();
    m_derivedPortraitSlots.clear();
    m_gameSizes.clear();
    m_gridViews.clear();

    // The backup, when the file is missing or was cut short.
    nlohmann::json j;
    for (const char* path : {kLayoutPath, kLayoutBackupPath}) {
        std::ifstream f(path);
        if (f.is_open()) j = nlohmann::json::parse(f, nullptr, false);
        if (j.is_object()) break;
        DebugLog::log("[layout] %s not readable", path);
    }
    if (!j.is_object())
        return;

    auto readSizes = [&](const nlohmann::json& arr,
                         std::unordered_map<std::uint64_t, switchu::widgets::WidgetSize>& out) {
        if (!arr.is_array())
            return;
        for (const auto& item : arr) {
            if (!item.is_object()) continue;
            std::uint64_t titleId = 0;
            const std::string encoded = item.value("titleId", std::string());
            if (!hexToTitleId(encoded, titleId) || titleId == 0) continue;
            const int columns = item.value("columns", 1);
            const int rows = item.value("rows", 1);
            // 3x2 retired (wide SGDB grid cropped poorly) — fold into 2x2.
            if (columns == 3 && rows == 2) {
                out[titleId] = {2, 2};
                continue;
            }
            if (switchu::widgets::isGameTileSize(columns, rows))
                out[titleId] = {columns, rows};
        }
    };
    if (const auto sizes = j.find("gameSizes"); sizes != j.end())
        readSizes(*sizes, m_gameSizes);

    auto readSlotArray = [&](const nlohmann::json& arr, std::vector<std::uint64_t>& out) {
        if (!arr.is_array())
            return;
        for (const auto& v : arr) {
            uint64_t tid = 0;
            if (v.is_string()) {
                std::string s = v.get<std::string>();
                if (!hexToTitleId(s, tid))
                    tid = 0;
            } else if (v.is_number_unsigned()) {
                tid = v.get<uint64_t>();
            } else if (v.is_number_integer()) {
                auto raw = v.get<int64_t>();
                tid = raw > 0 ? (uint64_t)raw : 0;
            }
            out.push_back(tid);
        }
    };
    auto readSlots = [&](const char* key, std::vector<std::uint64_t>& out) {
        if (const auto it = j.find(key); it != j.end())
            readSlotArray(*it, out);
    };
    readSlots("slots", m_layoutSlots);
    readSlots("portraitSlots", m_portraitLayoutSlots);
    // Each grid size's view: {"slots": [...], "gameSizes": [...]}. Views saved
    // as a bare slot array shared one set of sizes; they keep the current one.
    if (const auto views = j.find("gridViews"); views != j.end() && views->is_object()) {
        for (const auto& [key, value] : views->items()) {
            auto& view = m_gridViews[key];
            if (value.is_array()) {
                readSlotArray(value, view.slots);
                view.sizes = m_gameSizes;
                continue;
            }
            if (!value.is_object())
                continue;
            if (const auto it = value.find("slots"); it != value.end())
                readSlotArray(*it, view.slots);
            if (const auto it = value.find("gameSizes"); it != value.end())
                readSizes(*it, view.sizes);
        }
    }
}

void WiiUMenuApp::saveMenuLayout() {
    m_layoutDirty = false;
    m_layoutSaveWanted = true;
}

// Writes the layout as it is now; runs on a worker (takeSaves).
std::function<void()> WiiUMenuApp::menuLayoutWriter() const {
  return [slots = m_layoutSlots, portraitSlots = m_portraitLayoutSlots, gridViews = m_gridViews,
          gameSizes = m_gameSizes]() {
    std::error_code ec;
    std::filesystem::create_directory("sdmc:/config", ec);
    ec.clear();
    std::filesystem::create_directory("sdmc:/config/SwitchU", ec);

    auto writeSlots = [&](const char* key, const std::vector<std::uint64_t>& slots,
                          nlohmann::json& j) {
        j[key] = nlohmann::json::array();
        for (uint64_t tid : slots) {
            if (tid == 0)
                j[key].push_back("0");
            else
                j[key].push_back(titleIdToHex(tid));
        }
    };

    auto writeSizes = [&](const std::unordered_map<std::uint64_t,
                              switchu::widgets::WidgetSize>& sizes) {
        auto out = nlohmann::json::array();
        for (const auto& [titleId, size] : sizes) {
            if (size == switchu::widgets::WidgetSize{1, 1}) continue;
            out.push_back({
                {"titleId", titleIdToHex(titleId)},
                {"columns", size.columns},
                {"rows", size.rows},
            });
        }
        return out;
    };

    nlohmann::json j;
    j["version"] = 1;
    writeSlots("slots", slots, j);
    writeSlots("portraitSlots", portraitSlots, j);
    j["gridViews"] = nlohmann::json::object();
    for (const auto& [key, view] : gridViews) {
        auto& out = j["gridViews"][key];
        out = nlohmann::json::object();
        writeSlots("slots", view.slots, out);
        out["gameSizes"] = writeSizes(view.sizes);
    }
    j["gameSizes"] = writeSizes(gameSizes);

    if (!writeFileSwapped(kLayoutPath, kLayoutBackupPath, j.dump(2)))
        DebugLog::log("[layout] save failed");
  };
}

switchu::widgets::WidgetSize WiiUMenuApp::gameGridSize(
    std::uint64_t titleId, AppLayoutMode mode) const {
    if (mode == AppLayoutMode::DynamicLine) return {1, 1};
    // Gifts are always 1×1 — no poster / wide spans while wrapped.
    if (m_giftStore.isGifted(titleId))
        return {1, 1};
    const auto found = m_gameSizes.find(titleId);
    if (found == m_gameSizes.end()) return {1, 1};
    const auto size = found->second;
    // Legacy 3x2 → 2x2 inside the chain; anything else unknown is 1x1.
    if (!switchu::widgets::isGameTileSize(size.columns, size.rows) &&
        !(size.columns == 3 && size.rows == 2))
        return {1, 1};
    // Only what fits the grid as it is now (rows and columns can be changed
    // after a tile was made big): the largest size down its face's ladder that
    // does, not straight to 1x1. The size itself is kept for a larger grid.
    return switchu::widgets::demoteGameTileToFit(
        size, std::clamp(m_config.gridColumns, 1, 8), std::clamp(m_config.gridRows, 1, 5));
}

void WiiUMenuApp::applyMenuLayoutToPending(std::vector<PendingApp>& apps) {
    composeRootPending(apps);
}

void WiiUMenuApp::composeRootPending(std::vector<PendingApp>& apps) {
    const int cols = activeGridColumns();
    const int rows = activeGridRows();
    const int perPage = std::max(1, cols * rows);
    const int landCols = landscapeGridColumns();
    const int landRows = landscapeGridRows();
    const int landPerPage = std::max(1, landCols * landRows);
    const bool derivedPortrait = portraitLayoutDerived();

    // Uninstall can finish before the daemon republishes applist.bin. Keep
    // those titles filtered out so an early refresh cannot resurrect the tile.
    if (!m_pendingUninstalledIds.empty()) {
        std::unordered_set<std::uint64_t> stillReported;
        for (const auto& pending : apps) {
            if (pending.titleId != 0
                && m_pendingUninstalledIds.count(pending.titleId) > 0)
                stillReported.insert(pending.titleId);
        }
        for (auto it = m_pendingUninstalledIds.begin();
             it != m_pendingUninstalledIds.end();) {
            if (stillReported.count(*it) == 0)
                it = m_pendingUninstalledIds.erase(it);
            else
                ++it;
        }
        if (!m_pendingUninstalledIds.empty()) {
            apps.erase(std::remove_if(apps.begin(), apps.end(),
                [this](const PendingApp& pending) {
                    return pending.titleId != 0
                        && m_pendingUninstalledIds.count(pending.titleId) > 0;
                }),
                apps.end());
        }
    }

    // Gift wrap: seed / mark brand-new title IDs before sizes are applied.
    {
        std::vector<std::uint64_t> catalogIds;
        catalogIds.reserve(apps.size());
        for (const auto& pending : apps) {
            if (pending.titleId != 0)
                catalogIds.push_back(pending.titleId);
        }
        syncGiftWrapFromCatalog(catalogIds);
    }

    m_allApps.clear();
    m_allApps.reserve(apps.size());
    for (const auto& pending : apps) {
        if (pending.titleId == 0)
            continue;
        AppEntry entry;
        entry.id = pending.id;
        entry.title = pending.title;
        entry.englishTitle = pending.englishTitle;
        entry.titleId = pending.titleId;
        entry.viewFlags = pending.viewFlags;
        entry.userRequired = pending.userRequired;
        entry.startupUserKnown = pending.startupUserKnown;
        entry.startupUserAccount = pending.startupUserAccount;
        entry.startupUserAccountOption = pending.startupUserAccountOption;
        entry.kind = GridEntryKind::Application;
        // Preferred sizes live on AppEntry; view demotion happens below.
        const auto gameSize = gameGridSize(entry.titleId, m_appLayoutMode);
        entry.widgetColumns = gameSize.columns;
        entry.widgetRows = gameSize.rows;
        m_allApps.push_back(std::move(entry));
    }
    normalizeWidgetPlacements();

    std::unordered_map<uint64_t, PendingApp> byId;
    byId.reserve(apps.size() + m_folderStore.all().size() + m_widgetStore.all().size());
    std::vector<uint64_t> itemOrder;
    itemOrder.reserve(apps.size() + m_folderStore.all().size() + m_widgetStore.all().size());
    for (auto& app : apps) {
        if (app.titleId != 0 && m_folderStore.folderForTitle(app.titleId) == 0
            && !isHiddenApp(app.titleId)) {
            const auto gameSize = switchu::widgets::demoteGameTileToFit(
                gameGridSize(app.titleId, m_appLayoutMode), cols, rows);
            app.widgetColumns = gameSize.columns;
            app.widgetRows = gameSize.rows;
            itemOrder.push_back(app.titleId);
            byId.emplace(app.titleId, std::move(app));
        }
    }
    for (const auto& folder : m_folderStore.all()) {
        PendingApp item;
        item.id = "folder:" + std::to_string(folder.id);
        item.title = folder.name;
        item.titleId = folderTitleId(folder.id);
        item.kind = GridEntryKind::Folder;
        item.folderId = folder.id;
        item.folderPreviewCount = static_cast<int>(folder.titleCount());
        item.folderColorIndex = folder.colorIndex;
        item.folderCoverTitleId = resolveFolderCoverTitleId(
            folder, preferSingleRowPosters());
        {
            const auto folderSize = switchu::widgets::demoteGameTileToFit(
                gameGridSize(item.titleId, m_appLayoutMode), cols, rows);
            item.widgetColumns = folderSize.columns;
            item.widgetRows = folderSize.rows;
        }
        itemOrder.push_back(item.titleId);
        byId.emplace(item.titleId, std::move(item));
    }
    for (const auto& widget : m_widgetStore.all()) {
        const auto supported = switchu::widgets::supportedSizes(
            widget.type, m_appLayoutMode);
        if (supported.empty())
            continue;
        PendingApp item;
        item.id = "widget:" + std::to_string(widget.id);
        item.title = widgetTypeLabel(widget.type);
        item.titleId = switchu::widgets::widgetTitleId(widget.id);
        item.kind = GridEntryKind::Widget;
        item.widgetId = widget.id;
        item.widgetType = widget.type;
        const auto effectiveSize = switchu::widgets::demoteWidgetTileToFit(
            widget.type, widget.size, m_appLayoutMode, cols, rows);
        item.widgetColumns = effectiveSize.columns;
        item.widgetRows = effectiveSize.rows;
        item.widgetAssetRef = widget.assetRef;
        itemOrder.push_back(item.titleId);
        byId.emplace(item.titleId, std::move(item));
    }

    // Keep canonical landscape slots complete (Interface dims). Portrait view
    // either dense-packs from that or uses a separate portrait slot list.
    {
        std::vector<uint64_t>& land = m_layoutSlots;
        if (land.empty())
            land = itemOrder;
        std::unordered_set<uint64_t> landPlaced;
        landPlaced.reserve(byId.size());
        for (auto& slotTid : land) {
            if (slotTid == 0) continue;
            if (!byId.count(slotTid) || landPlaced.count(slotTid)) {
                slotTid = 0;
                continue;
            }
            landPlaced.insert(slotTid);
        }
        for (uint64_t itemId : itemOrder) {
            if (itemId == 0 || landPlaced.count(itemId)) continue;
            const std::size_t free = firstFreeSlot(
                land, landCols, landPerPage, true,
                [&](std::uint64_t id) {
                    // The grid's own footprint (pre-demote), also in the one-row view.
                    if (const auto* widget = m_widgetStore.find(
                            switchu::widgets::widgetIdFromTitleId(id))) {
                        const auto size = switchu::widgets::validatedSize(
                            widget->type, widget->size, AppLayoutMode::Grid);
                        return std::pair<int, int>{std::max(1, size.columns),
                                                   std::max(1, size.rows)};
                    }
                    const auto size = gameGridSize(id, AppLayoutMode::Grid);
                    return std::pair<int, int>{std::max(1, size.columns),
                                               std::max(1, size.rows)};
                });
            if (free < land.size()) land[free] = itemId;
            else land.push_back(itemId);
            landPlaced.insert(itemId);
            m_layoutDirty = true;
        }
        const int landMin = std::max(landPerPage * kMinHomePages, (int)land.size());
        const int landRounded = ((landMin + landPerPage - 1) / landPerPage) * landPerPage;
        if ((int)land.size() < landRounded) {
            land.resize(landRounded, 0);
            m_layoutDirty = true;
        }
    }

    if (derivedPortrait)
        refreshDerivedPortraitLayout();
    else if (m_homeLayout.isPortrait() && m_config.separatePortraitLayout
             && m_portraitLayoutSlots.empty()) {
        refreshDerivedPortraitLayout();
        m_portraitLayoutSlots = m_derivedPortraitSlots;
        m_layoutDirty = true;
    }

    std::vector<uint64_t> slots = viewLayoutSlots();
    if (slots.empty())
        slots = itemOrder;

    std::unordered_set<uint64_t> placed;
    placed.reserve(byId.size());
    std::unordered_set<std::uint64_t> hiddenWidgetIds;
    for (const auto& widget : m_widgetStore.all()) {
        if (switchu::widgets::supportedSizes(widget.type, m_appLayoutMode).empty())
            hiddenWidgetIds.insert(switchu::widgets::widgetTitleId(widget.id));
    }
    for (auto& slotTid : slots) {
        if (slotTid == 0)
            continue;
        if (hiddenWidgetIds.count(slotTid)) {
            placed.insert(slotTid);
            continue;
        }
        auto it = byId.find(slotTid);
        if (it == byId.end() || placed.count(slotTid)) {
            slotTid = 0;
            continue;
        }
        placed.insert(slotTid);
    }

    for (uint64_t itemId : itemOrder) {
        if (itemId == 0 || placed.count(itemId))
            continue;

        const std::size_t free = firstFreeSlot(
            slots, cols, perPage, m_appLayoutMode == AppLayoutMode::Grid,
            [&](std::uint64_t id) {
                auto it = byId.find(id);
                return it == byId.end()
                    ? std::pair<int, int>{1, 1}
                    : std::pair<int, int>{std::max(1, it->second.widgetColumns),
                                          std::max(1, it->second.widgetRows)};
            });
        if (free < slots.size())
            slots[free] = itemId;
        else
            slots.push_back(itemId);

        placed.insert(itemId);
    }

    int minSlots = std::max(perPage * kMinHomePages, (int)slots.size());
    int roundedSlots = ((minSlots + perPage - 1) / perPage) * perPage;
    if ((int)slots.size() < roundedSlots)
        slots.resize(roundedSlots, 0);

    std::vector<int> coveredBy(slots.size(), -1);
    if (m_appLayoutMode == AppLayoutMode::Grid) {
        for (int index = 0; index < static_cast<int>(slots.size()); ++index) {
            auto found = byId.find(slots[static_cast<std::size_t>(index)]);
            if (found == byId.end() ||
                (found->second.kind != GridEntryKind::Widget &&
                 found->second.kind != GridEntryKind::Application &&
                 found->second.kind != GridEntryKind::Folder))
                continue;
            auto& item = found->second;
            const switchu::widgets::WidgetSize preferred{
                std::max(1, item.widgetColumns), std::max(1, item.widgetRows)};
            if (preferred.columns == 1 && preferred.rows == 1) {
                coveredBy[static_cast<std::size_t>(index)] = index;
                continue;
            }

            auto cellFree = [&](int spanColumns, int spanRows) {
                const int pageOffset = index % perPage;
                const int column = pageOffset % cols;
                const int row = pageOffset / cols;
                if (column + spanColumns > cols || row + spanRows > rows)
                    return false;
                for (int dy = 0; dy < spanRows; ++dy) {
                    for (int dx = 0; dx < spanColumns; ++dx) {
                        const int cell = index + dy * cols + dx;
                        if (cell >= static_cast<int>(slots.size()) ||
                            (cell != index &&
                             slots[static_cast<std::size_t>(cell)] != 0) ||
                            coveredBy[static_cast<std::size_t>(cell)] >= 0)
                            return false;
                    }
                }
                return true;
            };

            switchu::widgets::WidgetSize span = preferred;
            bool placed = false;
            // Prefer gradual demotion over a blunt 1×1 when the anchor can't
            // host the preferred footprint (session-only; m_gameSizes untouched).
            const auto chain = (item.kind == GridEntryKind::Widget)
                ? std::vector<switchu::widgets::WidgetSize>{preferred,
                      switchu::widgets::demoteWidgetTileToFit(
                          item.widgetType, preferred, m_appLayoutMode, cols, rows),
                      {1, 1}}
                : switchu::widgets::gameTileDemotionChain(preferred);
            for (const auto candidate : chain) {
                if (!cellFree(candidate.columns, candidate.rows))
                    continue;
                span = candidate;
                placed = true;
                break;
            }
            if (!placed)
                span = {1, 1};
            item.widgetColumns = span.columns;
            item.widgetRows = span.rows;
            for (int dy = 0; dy < span.rows; ++dy)
                for (int dx = 0; dx < span.columns; ++dx)
                    coveredBy[static_cast<std::size_t>(index + dy * cols + dx)] =
                        index;
        }
    }

    std::vector<PendingApp> ordered;
    ordered.reserve(slots.size());
    for (int index = 0; index < static_cast<int>(slots.size()); ++index) {
        if (coveredBy[static_cast<std::size_t>(index)] >= 0 &&
            coveredBy[static_cast<std::size_t>(index)] != index) {
            PendingApp continuation;
            continuation.kind = GridEntryKind::WidgetContinuation;
            ordered.push_back(std::move(continuation));
            continue;
        }
        const std::uint64_t tid = slots[static_cast<std::size_t>(index)];
        if (hiddenWidgetIds.count(tid))
            continue;
        if (tid == 0) {
            PendingApp empty;
            empty.kind = GridEntryKind::Empty;
            ordered.push_back(std::move(empty));
            continue;
        }
        auto it = byId.find(tid);
        if (it != byId.end()) {
            ordered.push_back(std::move(it->second));
        } else {
            PendingApp empty;
            empty.kind = GridEntryKind::Empty;
            ordered.push_back(std::move(empty));
        }
    }

    if (derivedPortrait) {
        m_derivedPortraitSlots = std::move(slots);
    } else if (m_homeLayout.isPortrait() && m_config.separatePortraitLayout) {
        if (slots != m_portraitLayoutSlots) {
            m_portraitLayoutSlots = std::move(slots);
            m_layoutDirty = true;
        }
    } else if (slots != m_layoutSlots) {
        m_layoutSlots = std::move(slots);
        m_layoutDirty = true;
    }

    apps = std::move(ordered);
}

GridModel WiiUMenuApp::buildRootFolderModel() {
    normalizeWidgetPlacements();
    GridModel model;
    const int columns = activeGridColumns();
    const int rows = activeGridRows();
    const int landCols = landscapeGridColumns();
    const int landRows = landscapeGridRows();
    const int landPerPage = std::max(1, landCols * landRows);
    const bool derivedPortrait = portraitLayoutDerived();
    std::unordered_map<std::uint64_t, AppEntry> entries;
    for (const auto& app : m_allApps) {
        if (m_folderStore.folderForTitle(app.titleId) == 0 && !isHiddenApp(app.titleId)) {
            AppEntry effective = app;
            const auto size = switchu::widgets::demoteGameTileToFit(
                gameGridSize(app.titleId, m_appLayoutMode), columns, rows);
            effective.widgetColumns = size.columns;
            effective.widgetRows = size.rows;
            entries.emplace(effective.titleId, std::move(effective));
        }
    }
    for (const auto& folder : m_folderStore.all()) {
        AppEntry entry;
        entry.id = "folder:" + std::to_string(folder.id);
        entry.title = folder.name;
        entry.titleId = folderTitleId(folder.id);
        entry.kind = GridEntryKind::Folder;
        entry.folderId = folder.id;
        entry.folderPreviewCount = static_cast<int>(folder.titleCount());
        entry.folderColorIndex = folder.colorIndex;
        entry.folderCoverTitleId = resolveFolderCoverTitleId(
            folder, preferSingleRowPosters());
        {
            const auto size = switchu::widgets::demoteGameTileToFit(
                gameGridSize(entry.titleId, m_appLayoutMode), columns, rows);
            entry.widgetColumns = size.columns;
            entry.widgetRows = size.rows;
        }
        entries.emplace(entry.titleId, std::move(entry));
    }
    for (const auto& widget : m_widgetStore.all()) {
        if (switchu::widgets::supportedSizes(widget.type, m_appLayoutMode).empty())
            continue;
        AppEntry entry;
        entry.id = "widget:" + std::to_string(widget.id);
        entry.title = widgetTypeLabel(widget.type);
        entry.titleId = switchu::widgets::widgetTitleId(widget.id);
        entry.kind = GridEntryKind::Widget;
        entry.widgetId = widget.id;
        entry.widgetType = widget.type;
        const auto size = switchu::widgets::demoteWidgetTileToFit(
            widget.type, widget.size, m_appLayoutMode, columns, rows);
        entry.widgetColumns = size.columns;
        entry.widgetRows = size.rows;
        entry.widgetAssetRef = widget.assetRef;
        entries.emplace(entry.titleId, std::move(entry));
    }

    const int perPage = std::max(1, columns * rows);
    // Maintain canonical landscape slots against Interface dims only.
    if (m_layoutSlots.empty()) {
        for (const auto& app : m_allApps)
            if (entries.count(app.titleId)) m_layoutSlots.push_back(app.titleId);
        for (const auto& folder : m_folderStore.all())
            m_layoutSlots.push_back(folderTitleId(folder.id));
        for (const auto& widget : m_widgetStore.all())
            m_layoutSlots.push_back(switchu::widgets::widgetTitleId(widget.id));
    }
    for (const auto& pair : entries) {
        if (std::find(m_layoutSlots.begin(), m_layoutSlots.end(), pair.first) == m_layoutSlots.end()) {
            const std::size_t free = firstFreeSlot(
                m_layoutSlots, landCols, landPerPage, true,
                [&](std::uint64_t id) {
                    // The grid's own footprint, also in the one-row view.
                    if (const auto* widget = m_widgetStore.find(
                            switchu::widgets::widgetIdFromTitleId(id))) {
                        const auto size = switchu::widgets::validatedSize(
                            widget->type, widget->size, AppLayoutMode::Grid);
                        return std::pair<int, int>{std::max(1, size.columns),
                                                   std::max(1, size.rows)};
                    }
                    const auto size = gameGridSize(id, AppLayoutMode::Grid);
                    return std::pair<int, int>{std::max(1, size.columns),
                                               std::max(1, size.rows)};
                });
            if (free >= m_layoutSlots.size()) m_layoutSlots.push_back(pair.first);
            else m_layoutSlots[free] = pair.first;
            m_layoutDirty = true;
        }
    }
    {
        const int landMin = landPerPage * kMinHomePages;
        const int landRounded =
            ((std::max(landMin, static_cast<int>(m_layoutSlots.size())) + landPerPage - 1)
             / landPerPage) * landPerPage;
        if (static_cast<int>(m_layoutSlots.size()) < landRounded) {
            m_layoutSlots.resize(landRounded, 0);
            m_layoutDirty = true;
        }
    }

    if (derivedPortrait) {
        refreshDerivedPortraitLayout();
    } else if (m_homeLayout.isPortrait() && m_config.separatePortraitLayout) {
        if (m_portraitLayoutSlots.empty()) {
            refreshDerivedPortraitLayout();
            m_portraitLayoutSlots = m_derivedPortraitSlots;
            m_layoutDirty = true;
        }
        // Keep separate portrait slots aware of newly installed titles.
        for (const auto& pair : entries) {
            if (std::find(m_portraitLayoutSlots.begin(), m_portraitLayoutSlots.end(),
                          pair.first) != m_portraitLayoutSlots.end())
                continue;
            const std::size_t free = firstFreeSlot(
                m_portraitLayoutSlots, columns, perPage,
                m_appLayoutMode == AppLayoutMode::Grid,
                [&](std::uint64_t id) {
                    auto it = entries.find(id);
                    return it == entries.end()
                        ? std::pair<int, int>{1, 1}
                        : std::pair<int, int>{std::max(1, it->second.widgetColumns),
                                              std::max(1, it->second.widgetRows)};
                });
            if (free >= m_portraitLayoutSlots.size())
                m_portraitLayoutSlots.push_back(pair.first);
            else
                m_portraitLayoutSlots[free] = pair.first;
            m_layoutDirty = true;
        }
        const int minimum = perPage * kMinHomePages;
        const int rounded =
            ((std::max(minimum, static_cast<int>(m_portraitLayoutSlots.size())) + perPage - 1)
             / perPage) * perPage;
        if (static_cast<int>(m_portraitLayoutSlots.size()) < rounded) {
            m_portraitLayoutSlots.resize(rounded, 0);
            m_layoutDirty = true;
        }
    }

    const std::vector<std::uint64_t>& layoutForView = viewLayoutSlots();

    // Automatic views are only a projection of the personal layout. Folders
    // and widgets remain anchored (including every cell of a wide tile), while
    // applications fill the remaining cells in the requested order.
    std::vector<std::uint64_t> projected;
    if (m_config.sortMode != 0 && m_appLayoutMode == AppLayoutMode::Grid) {
        // With sortLargeTiles, applications that use a bigger tile also join
        // the order instead of staying anchored where they were placed.
        const bool sortLarge = m_config.sortLargeTiles;
        projected.assign(layoutForView.size(), 0);
        std::vector<bool> reserved(layoutForView.size(), false);

        for (std::size_t index = 0; index < layoutForView.size(); ++index) {
            const auto stored = layoutForView[index];
            const auto found = entries.find(stored);
            const bool movableApplication = found != entries.end() &&
                found->second.isApplication() &&
                (sortLarge || (found->second.widgetColumns == 1 &&
                               found->second.widgetRows == 1));
            if (stored == 0 || found == entries.end() || movableApplication)
                continue;
            projected[index] = stored;
            const int spanColumns = std::max(1, found->second.widgetColumns);
            const int spanRows = std::max(1, found->second.widgetRows);
            for (int dy = 0; dy < spanRows; ++dy) {
                for (int dx = 0; dx < spanColumns; ++dx) {
                    const std::size_t cell = index +
                        static_cast<std::size_t>(dy * columns + dx);
                    if (cell < reserved.size()) reserved[cell] = true;
                }
            }
        }

        std::unordered_map<std::uint64_t, int> personalRank;
        int rank = 0;
        for (const auto stored : layoutForView) {
            if (stored != 0 && !personalRank.count(stored))
                personalRank.emplace(stored, rank++);
        }
        std::vector<std::uint64_t> applications;
        applications.reserve(entries.size());
        for (const auto& pair : entries) {
            if (pair.second.isApplication() &&
                (sortLarge || (pair.second.widgetColumns == 1 &&
                               pair.second.widgetRows == 1)))
                applications.push_back(pair.first);
        }
        std::sort(applications.begin(), applications.end(),
                  [&](const auto left, const auto right) {
            const auto leftIt = personalRank.find(left);
            const auto rightIt = personalRank.find(right);
            const int leftRank = leftIt == personalRank.end()
                ? std::numeric_limits<int>::max() : leftIt->second;
            const int rightRank = rightIt == personalRank.end()
                ? std::numeric_limits<int>::max() : rightIt->second;
            return leftRank != rightRank ? leftRank < rightRank : left < right;
        });

        const int mode = m_config.sortMode;
        std::stable_sort(applications.begin(), applications.end(),
                         [&](const auto left, const auto right) {
            if (mode == 2) {
                const auto leftOpened = m_config.lastOpenedAt(left);
                const auto rightOpened = m_config.lastOpenedAt(right);
                return leftOpened != rightOpened && leftOpened > rightOpened;
            }
            return titleLess(entries.at(left).title, entries.at(right).title);
        });

        if (sortLarge) {
            // First fit: each application takes the first spot where its whole
            // tile fits inside one page; new pages are appended when needed.
            auto fitsAt = [&](std::size_t index, int spanColumns, int spanRows) {
                const int local = static_cast<int>(index % static_cast<std::size_t>(perPage));
                if (local % columns + spanColumns > columns ||
                    local / columns + spanRows > rows)
                    return false;
                for (int dy = 0; dy < spanRows; ++dy) {
                    for (int dx = 0; dx < spanColumns; ++dx) {
                        const std::size_t cell = index +
                            static_cast<std::size_t>(dy * columns + dx);
                        if (cell >= reserved.size() || reserved[cell]) return false;
                    }
                }
                return true;
            };
            for (const auto id : applications) {
                const auto& entry = entries.at(id);
                const int spanColumns = std::clamp(entry.widgetColumns, 1, columns);
                const int spanRows = std::clamp(entry.widgetRows, 1, rows);
                for (std::size_t index = 0;; ++index) {
                    if (index >= projected.size()) {
                        projected.resize(projected.size() + static_cast<std::size_t>(perPage), 0);
                        reserved.resize(projected.size(), false);
                    }
                    if (!fitsAt(index, spanColumns, spanRows)) continue;
                    projected[index] = id;
                    for (int dy = 0; dy < spanRows; ++dy)
                        for (int dx = 0; dx < spanColumns; ++dx)
                            reserved[index + static_cast<std::size_t>(dy * columns + dx)] = true;
                    break;
                }
            }
        } else {
            std::size_t next = 0;
            for (std::size_t index = 0;
                 index < projected.size() && next < applications.size(); ++index) {
                if (!reserved[index]) projected[index] = applications[next++];
            }
            while (next < applications.size()) projected.push_back(applications[next++]);
        }
    }
    m_lastProjectedSlots = projected;
    const auto& displaySlots = projected.empty() ? layoutForView : projected;

    std::vector<int> coveredBy(displaySlots.size(), -1);
    if (m_appLayoutMode == AppLayoutMode::Grid) {
        for (int index = 0; index < static_cast<int>(displaySlots.size()); ++index) {
            auto found = entries.find(displaySlots[static_cast<std::size_t>(index)]);
            // Folders can span HOME tiles the same way as apps/widgets.
            if (found == entries.end() ||
                (!found->second.isWidget() && !found->second.isApplication()
                 && !found->second.isFolder()))
                continue;
            auto& entry = found->second;
            const switchu::widgets::WidgetSize preferred{
                std::max(1, entry.widgetColumns), std::max(1, entry.widgetRows)};
            if (preferred.columns == 1 && preferred.rows == 1) {
                coveredBy[static_cast<std::size_t>(index)] = index;
                continue;
            }

            auto cellFree = [&](int spanColumns, int spanRows) {
                const int local = index % perPage;
                const int column = local % columns;
                const int row = local / columns;
                if (column + spanColumns > columns || row + spanRows > rows)
                    return false;
                for (int dy = 0; dy < spanRows; ++dy) {
                    for (int dx = 0; dx < spanColumns; ++dx) {
                        const int cell = index + dy * columns + dx;
                        if (cell >= static_cast<int>(displaySlots.size()) ||
                            (cell != index &&
                             displaySlots[static_cast<std::size_t>(cell)] != 0) ||
                            coveredBy[static_cast<std::size_t>(cell)] >= 0)
                            return false;
                    }
                }
                return true;
            };

            switchu::widgets::WidgetSize span = preferred;
            bool placed = false;
            const auto chain = entry.isWidget()
                ? std::vector<switchu::widgets::WidgetSize>{preferred,
                      switchu::widgets::demoteWidgetTileToFit(
                          entry.widgetType, preferred, m_appLayoutMode,
                          columns, rows),
                      {1, 1}}
                : switchu::widgets::gameTileDemotionChain(preferred);
            for (const auto candidate : chain) {
                if (!cellFree(candidate.columns, candidate.rows))
                    continue;
                span = candidate;
                placed = true;
                break;
            }
            if (!placed)
                span = {1, 1};
            entry.widgetColumns = span.columns;
            entry.widgetRows = span.rows;
            for (int dy = 0; dy < span.rows; ++dy)
                for (int dx = 0; dx < span.columns; ++dx)
                    coveredBy[static_cast<std::size_t>(
                        index + dy * columns + dx)] = index;
        }
    }

    for (int index = 0; index < static_cast<int>(displaySlots.size()); ++index) {
        const auto storedTitleId = displaySlots[static_cast<std::size_t>(index)];
        if (switchu::widgets::isWidgetTitleId(storedTitleId)) {
            const auto* widget = m_widgetStore.find(
                switchu::widgets::widgetIdFromTitleId(storedTitleId));
            if (widget && switchu::widgets::supportedSizes(
                    widget->type, m_appLayoutMode).empty())
                continue;
        }
        if (coveredBy[static_cast<std::size_t>(index)] >= 0 &&
            coveredBy[static_cast<std::size_t>(index)] != index) {
            AppEntry continuation;
            continuation.kind = GridEntryKind::WidgetContinuation;
            model.addEntry(std::move(continuation));
            continue;
        }
        const auto titleId = displaySlots[static_cast<std::size_t>(index)];
        auto found = entries.find(titleId);
        if (found != entries.end()) {
            model.addEntry(found->second);
        } else {
            model.addEntry({});
        }
    }
    if (m_appLayoutMode == AppLayoutMode::DynamicLine)
        return homeRowModel(model);
    return model;
}

GridModel WiiUMenuApp::homeRowModel(const GridModel& source) const {
    const GridModel compacted = compactDynamicLineEntries(source);
    if (m_config.sortMode == 0) return compacted;
    auto row = compacted.entries();
    sortHomeRow(row, m_config.sortMode, [this](const AppEntry& entry) {
        const auto* folder = entry.isFolder() ? m_folderStore.find(entry.folderId) : nullptr;
        if (!folder) return m_config.lastOpenedAt(entry.titleId);
        std::uint64_t latest = 0; // a folder is as recent as its last game
        for (const auto titleId : folder->titleIds)
            latest = std::max(latest, m_config.lastOpenedAt(titleId));
        return latest;
    });
    GridModel model;
    for (auto& entry : row) model.addEntry(std::move(entry));
    return model;
}

GridModel WiiUMenuApp::buildOpenFolderModel(std::uint32_t folderId) const {
    GridModel model;
    const auto* folder = m_folderStore.find(folderId);
    if (!folder)
        return model;
    const auto [folderCols, folderRows] = folderGridDimensions(folderId);
    const int perPage = std::max(1, folderCols * folderRows);
    const int occupied = (static_cast<int>(folder->titleIds.size()) + perPage - 1) /
                         perPage;
    const int pages = std::clamp(std::max(folder->pageCount, occupied),
                                 1, switchu::folders::kMaxFolderPages);
    std::vector<std::uint64_t> slots = folder->titleIds;
    slots.resize(static_cast<std::size_t>(pages * perPage), 0);
    std::vector<int> coveredBy(slots.size(), -1);
    std::unordered_map<int, AppEntry> anchors;

    for (int index = 0; index < static_cast<int>(slots.size()); ++index) {
        const std::uint64_t titleId = slots[static_cast<std::size_t>(index)];
        if (titleId == 0) continue;
        auto found = std::find_if(m_allApps.begin(), m_allApps.end(),
            [titleId](const AppEntry& app) { return app.titleId == titleId; });
        if (found == m_allApps.end()) {
            DebugLog::log("[folders] missing title ignored folder=%u tid=%016lX",
                          folderId, static_cast<unsigned long>(titleId));
            continue;
        }

        AppEntry entry = *found;
        const auto preferred = switchu::widgets::demoteGameTileToFit(
            gameGridSize(titleId, m_appLayoutMode), folderCols, folderRows);
        auto cellFree = [&](int spanColumns, int spanRows) {
            const int local = index % perPage;
            const int column = local % folderCols;
            const int row = local / folderCols;
            if (column + spanColumns > folderCols || row + spanRows > folderRows)
                return false;
            for (int dy = 0; dy < spanRows; ++dy) {
                for (int dx = 0; dx < spanColumns; ++dx) {
                    const int cell = index + dy * folderCols + dx;
                    if (cell >= static_cast<int>(slots.size()) ||
                        (cell != index && slots[static_cast<std::size_t>(cell)] != 0) ||
                        coveredBy[static_cast<std::size_t>(cell)] >= 0)
                        return false;
                }
            }
            return true;
        };
        switchu::widgets::WidgetSize span{1, 1};
        for (const auto candidate :
             switchu::widgets::gameTileDemotionChain(preferred)) {
            if (!cellFree(candidate.columns, candidate.rows))
                continue;
            span = candidate;
            break;
        }
        entry.widgetColumns = span.columns;
        entry.widgetRows = span.rows;
        anchors.emplace(index, entry);
        for (int dy = 0; dy < entry.widgetRows; ++dy)
            for (int dx = 0; dx < entry.widgetColumns; ++dx)
                coveredBy[static_cast<std::size_t>(index + dy * folderCols + dx)] = index;
    }

    for (int index = 0; index < static_cast<int>(slots.size()); ++index) {
        if (coveredBy[static_cast<std::size_t>(index)] >= 0 &&
            coveredBy[static_cast<std::size_t>(index)] != index) {
            AppEntry continuation;
            continuation.kind = GridEntryKind::WidgetContinuation;
            model.addEntry(std::move(continuation));
            continue;
        }
        const auto anchor = anchors.find(index);
        if (anchor != anchors.end())
            model.addEntry(anchor->second);
        else
            model.addEntry({});
    }
    if (m_appLayoutMode == AppLayoutMode::DynamicLine)
        return compactDynamicLineEntries(model);
    return model;
}

void WiiUMenuApp::prepareRetainedImagePins(const GridModel& newModel) {
    if (!m_grid)
        return;
    const auto isImageAssetWidget = [](switchu::widgets::WidgetType type) {
        return type == switchu::widgets::WidgetType::ImagePin ||
               type == switchu::widgets::WidgetType::RandomScreenshot;
    };
    // Image widgets own GPU textures, sometimes several animation frames.
    // Preserve their icon object across a reflow/move: destroying it directly
    // after the previous frame was submitted can release image memory still in
    // use by Deko3D and crash the menu.
    const auto previousIcons = m_grid->allIcons();
    for (int i = 0; i < m_model.count() && i < static_cast<int>(previousIcons.size()); ++i) {
        const auto& entry = m_model.at(i);
        if (entry.isWidget() && isImageAssetWidget(entry.widgetType) &&
            entry.titleId != 0 && previousIcons[static_cast<std::size_t>(i)])
            m_retainedImagePins[entry.titleId] = {
                entry.widgetAssetRef,
                previousIcons[static_cast<std::size_t>(i)]->widgetImageAssetPath(),
                previousIcons[static_cast<std::size_t>(i)]};
    }
    // Retention only bridges a reflow/move of the current model. Keeping pins
    // from a closed folder or another page tree would keep every GIF frame
    // alive indefinitely. While a folder is open the root's pins wait for the
    // close instead of being decoded again.
    if (m_openFolderId != 0)
        return;
    for (auto it = m_retainedImagePins.begin(); it != m_retainedImagePins.end();) {
        bool stillPresent = false;
        for (int i = 0; i < newModel.count(); ++i) {
            const auto& entry = newModel.at(i);
            if (entry.titleId == it->first && entry.isWidget() &&
                isImageAssetWidget(entry.widgetType)) {
                stillPresent = true;
                break;
            }
        }
        if (!stillPresent)
            it = m_retainedImagePins.erase(it);
        else
            ++it;
    }
}

std::shared_ptr<GlossyIcon> WiiUMenuApp::makeDisplayIcon(const AppEntry& entry) {
    const auto isImageAssetWidget = [](switchu::widgets::WidgetType type) {
        return type == switchu::widgets::WidgetType::ImagePin ||
               type == switchu::widgets::WidgetType::RandomScreenshot;
    };
    std::shared_ptr<GlossyIcon> icon;
    if (entry.isWidget() && isImageAssetWidget(entry.widgetType)) {
        const auto found = m_retainedImagePins.find(entry.titleId);
        const std::string resolvedPath =
            entry.widgetType == switchu::widgets::WidgetType::RandomScreenshot
                ? randomScreenshotPath(entry.widgetId)
                : resolveWidgetAssetRef(entry.widgetAssetRef);
        if (found != m_retainedImagePins.end() &&
            found->second.assetRef == entry.widgetAssetRef &&
            found->second.assetPath == resolvedPath) {
            icon = found->second.icon;
            if (icon)
                icon->setGridSpan(entry.widgetColumns, entry.widgetRows);
        }
    }
    if (!icon)
        icon = makeIcon(entry);
    icon->setBaseColor(m_theme.iconDefault);
    icon->setBorderColor(m_theme.panelBorder);
    icon->setHighlightColor(m_theme.panelHighlight);
    icon->setCornerRadius(m_theme.iconCornerRadius);
    icon->setLoadingColor(m_theme.cursorNormal);
    return icon;
}

void WiiUMenuApp::completeDisplayModelApply(
    std::vector<std::shared_ptr<GlossyIcon>> icons,
    std::vector<std::uint64_t> titleIds,
    std::uint64_t focusId, bool animate,
    const IconAppearOptions& appear, bool instantFocus, bool morphLayout) {
    if (!m_grid)
        return;

    const bool preferPoster = preferSingleRowPosters();
    m_iconStreamer.setIconDataLoader([this](uint64_t titleId) {
        return AppListLoader::loadIconData(titleId, preferPosterIconData(titleId));
    });
    m_grid->setRowShape(rowShape());

    m_iconStreamer.reconcileTitleIds(titleIds);
    // After reconcile (which may keep prior compressed bytes / GPU slots): if
    // poster vs icon preference flipped, mark art stale so tiles keep showing
    // the old kind during the morph and swap in the correct kind as it loads.
    const bool artKindChanged = m_iconStreamer.setArtShape(rowShape());
    if (artKindChanged) {
        // Covers can be poster vs icon; peeks are always square icons — keep
        // them so grid↔line does not re-decode every folder stack.
        m_folderCoverCache.clear();
        m_folderPeekBorrowed.clear();
    }
    int columns = activeGridColumns();
    int rows = activeGridRows();
    if (m_openFolderId != 0)
        std::tie(columns, rows) = folderViewDimensions(m_openFolderId);
    auto metrics = computeGridLayoutMetrics(columns, rows);
    if (m_openFolderId != 0) {
        // Reserve a real title band above and a title-pill band below. Scaling
        // the cells, rather than merely shrinking the grid rect, prevents the
        // centered first/last rows from escaping those bands.
        metrics.cellW *= 0.92f;
        metrics.cellH *= 0.92f;
        metrics.padX *= 0.92f;
        metrics.padY *= 0.92f;
    }
    // Inside a folder there is no sidebar to the left or right of the grid, so
    // the edge columns are free to flip the page instead. Single-row never
    // pages — leave edge actions off or Grid→line morph keeps stale DRight.
    const bool inFolder = (m_openFolderId != 0);
    m_grid->setEdgePaging(inFolder && m_appLayoutMode == AppLayoutMode::Grid);
    m_grid->setPageTransition(m_config.pageTransitionMode);
    m_grid->setLayoutMode(m_appLayoutMode, morphLayout);
    m_grid->setRect(homeGridRect());
    m_grid->setup(std::move(icons), columns, rows, metrics.cellW, metrics.cellH,
                  metrics.padX, metrics.padY);
    // setup() rebuilds line/page geometry but does not touch morph state —
    // if we snapped layout on boot, keep it snapped after the icon rebuild.
    if (!morphLayout)
        m_grid->setLayoutMode(m_appLayoutMode, false);
    wireFocusCallback();
    m_grid->onEdgePage([this](int dir) { flipPageFromEdge(dir); });
    m_grid->onPageSwitched([this]() {
        if (m_editMode && m_editTargetIndex >= 0) {
            const int perPage = std::max(1, m_grid->iconsPerPage());
            const int local = m_editTargetIndex % perPage;
            m_editTargetIndex = m_grid->currentPage() * perPage + local;
            if (m_editTargetIndex >= m_model.count())
                m_editTargetIndex = std::max(0, m_model.count() - 1);
            if (m_editGhostIcon)
                m_editGhostTargetRect = m_grid->gridSpanRect(
                    m_editTargetIndex,
                    m_editGhostIcon->gridSpanColumns(),
                    m_editGhostIcon->gridSpanRows());
        }
        int page = 0, pageSize = 1;
        if (m_appLayoutMode == AppLayoutMode::DynamicLine) {
            page = std::max(0, m_grid->focusedGlobalIndex());
            pageSize = 1;
        } else {
            page = m_grid->currentPage();
            pageSize = std::max(1, m_grid->iconsPerPage());
        }
        m_iconStreamer.onPageChanged(page, pageSize, app().gpu(), app().renderer(),
                                     m_grid->allIcons());
        // A view toggle started from Change View keeps the ring on that button;
        // handing focus to a tile here is what made the cursor tour the grid
        // before snapping back.
        if (!keepLayoutFlipFocus()) {
            if (auto* target = m_grid->focusManager().current())
                focusManager().setFocus(target);
        }
        updateCursor();
    });
    if (!keepLayoutFlipFocus()) {
        if (!focusTitle(focusId, instantFocus)) {
            if (auto* first = m_grid->focusManager().current()) {
                // A rebuilt model can leave the single-row carousel at the offset
                // of the previous tree; snapping avoids scrolling the whole row.
                if (instantFocus && m_appLayoutMode == AppLayoutMode::DynamicLine)
                    m_grid->focusGlobalIndex(m_grid->focusedGlobalIndex(), true);
                focusManager().setFocus(first);
            }
        }
    }
    {
        // Last-resort parking. An empty folder (or an empty model) has no
        // focusable tile, which used to leave HOME focused on the icon the swap
        // had just destroyed: dispatchActions() then had no chain, so B could
        // not close the folder and the D-pad was dead. Park the focus on the
        // live grid so input keeps bubbling to the root actions.
        auto* cur = focusManager().current();
        if (!isCurrentFocusableWidget(cur)) {
            if (cur != m_grid.get()) {
                DebugLog::log("[focus] grid fallback: no focusable tile (entries=%d folder=%u)",
                              m_model.count(), m_openFolderId);
            }
            focusManager().setFocus(m_grid.get());
            if (m_cursor) m_cursor->setVisible(false);
        }
    }
    // Compact line ↔ padded grid remaps indices; setLayoutMode ran on the old
    // list and could pin morphPage to the wrong grid page (cursor flies right).
    if (morphLayout)
        m_grid->rebindLayoutMorphAnchor();
    if (artKindChanged)
        m_iconStreamer.startBurst(0.85f);
    {
        int page = 0, pageSize = 1;
        if (m_appLayoutMode == AppLayoutMode::DynamicLine) {
            page = std::max(0, m_grid->focusedGlobalIndex());
            pageSize = 1;
        } else {
            page = m_grid->currentPage();
            pageSize = std::max(1, m_grid->iconsPerPage());
        }
        m_iconStreamer.onPageChanged(page, pageSize, app().gpu(), app().renderer(),
                                     m_grid->allIcons());
    }
    m_widgetAssetPage = -1;
    if (animate) m_grid->startAppearAnimation(appear);
    else for (auto& icon : m_grid->allIcons()) icon->forceVisible();
    if (m_openFolderId != 0) {
        const nxui::Rect panel = folderPanelRect();
        if (m_folderZoom) m_folderZoom->retarget(panel);
        placeFolderHeader(panel);
    }
    // Safety net for any rebuild while moving: never leave an out-of-range
    // placement index (that pins the ghost at the origin).
    if (m_editMode && (m_editTargetIndex < 0 || m_editTargetIndex >= m_model.count()))
        syncEditPlacementAfterModelChange(m_openFolderId != 0);
    syncEditJiggle();
    syncSingleRowPosterPresentation(false);
    // Navigation wiring waits until sidebars/profile exist (buildGrid calls
    // configureDynamicLineNavigation after those are ready).
    updateCursor();
}

void WiiUMenuApp::applyDisplayModel(GridModel model, std::uint64_t focusId, bool animate,
                                    const IconAppearOptions& appear, bool instantFocus,
                                    bool morphLayout) {
    if (!m_grid)
        return;
    const bool nested = m_applyingDisplayModel;
    m_applyingDisplayModel = true;
    // Persist any in-flight gift unwrap before icons are replaced.
    for (auto& icon : m_grid->allIcons()) {
        if (icon && icon->isGiftUnwrapping())
            icon->completeGiftUnwrapNow();
    }
    prepareRetainedImagePins(model);
    m_model = std::move(model);
    std::vector<std::shared_ptr<GlossyIcon>> icons;
    std::vector<std::uint64_t> titleIds;
    icons.reserve(static_cast<std::size_t>(m_model.count()));
    titleIds.reserve(static_cast<std::size_t>(m_model.count()));
    for (int i = 0; i < m_model.count(); ++i) {
        const auto& entry = m_model.at(i);
        icons.push_back(makeDisplayIcon(entry));
        titleIds.push_back(entry.isApplication() ? entry.titleId : 0);
    }
    completeDisplayModelApply(std::move(icons), std::move(titleIds), focusId,
                              animate, appear, instantFocus, morphLayout);
    if (!nested)
        m_applyingDisplayModel = false;
}

void WiiUMenuApp::createTextEntry() {
    if (m_textEntry) return;
    m_textEntry = std::make_shared<TextEntryScreen>();
    m_textEntry->setFont(&m_fontNormal);
    m_textEntry->setSmallFont(&m_fontSmall);
    m_textEntry->setIconFont(&m_fontMaterial);
    m_textEntry->setTheme(&m_theme);
    m_textEntry->setCanvasSize(m_homeLayout.logicalW(), m_homeLayout.logicalH());
    m_textEntry->onKeySfx([this]() { m_audio.playSfx(Sfx::Activate); });
    m_textEntry->onNavigateSfx([this]() { m_audio.playSfx(Sfx::Navigate); });
    m_textEntry->onCloseSfx([this]() { m_audio.playSfx(Sfx::ModalHide); });
    m_textEntry->onAccessibilityAnnouncement([this](const std::string& text) {
        m_accessibility.announce(text);
    });
    if (m_overlayLayer) m_overlayLayer->addChild(m_textEntry);
}

void WiiUMenuApp::requestTextEntry(
    const std::string& title, const std::string& guide,
    const std::string& initial, int maxLength, bool password,
    std::function<void(const std::string&)> onAccept) {
    createTextEntry();
    if (!m_textEntry || m_textEntry->isActive()) return;
    if (m_overlayLayer) {
        m_overlayLayer->removeChild(m_textEntry.get());
        m_overlayLayer->addChild(m_textEntry);
    }
    nxui::Widget* returnFocus = focusManager().current();
    auto restoreFocus = [this, returnFocus]() {
        nxui::Widget* target = isCurrentFocusableWidget(returnFocus)
            ? returnFocus : (m_grid ? m_grid->focusManager().current() : nullptr);
        if (target) {
            m_suppressNextNavigateSfx = true;
            focusManager().setFocus(target);
            if (m_cursor) m_cursor->moveTo(target->focusRect().expanded(4.f), 0.f);
        }
        // Keyboard leave dumps focus back onto the shelf — same soft-land as
        // folder / SGDB close so poster + hero I/O do not stack.
        paceShelfAfterOverlayClose();
    };
    m_textEntry->onAccept([restoreFocus, onAccept = std::move(onAccept)](
                              const std::string& value) {
        restoreFocus();
        if (onAccept) onAccept(value);
    });
    m_textEntry->onCancel(restoreFocus);
    m_audio.playSfx(Sfx::ModalShow);
    m_textEntry->setCanvasSize(m_homeLayout.logicalW(), m_homeLayout.logicalH());
    m_textEntry->show({title, guide, initial, std::max(1, maxLength), password});
    focusManager().setFocus(m_textEntry.get());
    if (m_cursor) m_cursor->setVisible(false);
}

bool WiiUMenuApp::saveFoldersOrReport(const char* operation) {
    if (m_folderStore.save())
        return true;
    DebugLog::log("[folders] operation failed op=%s", operation ? operation : "unknown");
    m_folderStore.load();
    auto& i18n = nxui::I18n::instance();
    m_dialog->show(i18n.tr("folder.error_title", "Folder error"),
                   i18n.tr("folder.save_error", "The folder change could not be saved."),
                   {{i18n.tr("button.ok", "OK"), {}, true}});
    focusManager().setFocus(m_dialog.get());
    return false;
}

void WiiUMenuApp::openSettings() {
    m_audio.playSfx(Sfx::ModalShow);
    if (m_settings) {
        m_navigator.navigate(switchu::navigation::Route::Settings);
        if (m_themeShop && m_themeShop->isActive())
            m_themeShop->hide();
        m_settings->setGridLayoutState(m_config.gridColumns, m_config.gridRows);
        m_settings->setMusicState(m_config.musicEnabled, m_audio.volume(), m_audio.sfxVolume(),
                                  m_config.musicResumePosition);
        // Show what is already built; the open tab refreshes off-thread.
        m_settings->markTabsStale();
        m_settings->show();
        focusManager().setFocus(m_settings.get());
    }
}

void WiiUMenuApp::openThemeShop(ThemeShopBack back, int tab) {
    m_audio.playSfx(Sfx::ModalShow);
    if (!m_themeShop) return;
    m_themeShopBack = back;
    if (tab >= 0) m_themeShop->selectTab(tab);
    // HOME's own button turns it too.
    m_settings->setHomeOrientationState(m_config.homeOrientation, m_config.homeOrientationButton,
                                        m_config.homeOrientationCycle, m_config.separatePortraitLayout);
    m_settings->startLockPictures();
    // Theme Shop is memory-heavy: while FT is capturing, drop browse
    // caches first so the Applet pool stays above FT's tight stop margin
    // (avoids donor teardown freezes mid-stream).
    if (m_frameTapStatus.viewerConnected())
        reclaimForFrameTapLaunch("theme-shop");
    m_navigator.navigate(switchu::navigation::Route::ThemeShop);
    if (m_settings->isActive())
        m_settings->hide();
    if (m_folderOptions && m_folderOptions->isActive())
        m_folderOptions->hide();
    {
        PerfProbe probeOpen("themeshop.open (refresh+show)", 15);
        refreshThemeShopState(true, /*forceEntries=*/false);
        m_themeShop->setCanvasSize(m_homeLayout.logicalW(), m_homeLayout.logicalH());
        PerfProbe probeShow("themeshop.open show()", 8);
        m_themeShop->show();
    }
    focusManager().setFocus(m_themeShop.get());
}

// The first place of "My order" where a tile of this size fits, from the page
// on screen on; a new page if there is none. The big tiles keep their cells
// also when the view (one row) does not show them big.
int WiiUMenuApp::reserveHomeSlot(switchu::widgets::WidgetSize size) {
    const int columns = landscapeGridColumns(), rows = landscapeGridRows();
    const int perPage = std::max(1, columns * rows);
    const int count = static_cast<int>(m_layoutSlots.size());
    std::vector<bool> taken(m_layoutSlots.size(), false);
    for (int index = 0; index < count; ++index) {
        const std::uint64_t id = m_layoutSlots[static_cast<std::size_t>(index)];
        if (id == 0) continue;
        const auto* widget = m_widgetStore.find(switchu::widgets::widgetIdFromTitleId(id));
        const auto span = widget
            ? switchu::widgets::demoteWidgetTileToFit(widget->type, widget->size,
                                                      AppLayoutMode::Grid, columns, rows)
            : switchu::widgets::demoteGameTileToFit(gameGridSize(id, AppLayoutMode::Grid),
                                                    columns, rows);
        taken[static_cast<std::size_t>(index)] = true;
        for (int y = 0; y < span.rows; ++y)
            for (int x = 0; x < span.columns; ++x)
                if (const int cell = index + y * columns + x; cell < count)
                    taken[static_cast<std::size_t>(cell)] = true;
    }
    const int from = m_grid && m_appLayoutMode == AppLayoutMode::Grid && !m_homeLayout.isPortrait()
        ? std::max(0, m_grid->currentPage()) * perPage : 0;
    if (const int spot = switchu::widgets::freeSpot(taken, columns, rows, size, from); spot >= 0)
        return spot;
    const int page = (count + perPage - 1) / perPage * perPage;
    m_layoutSlots.resize(static_cast<std::size_t>(page + perPage), 0);
    return page;
}

void WiiUMenuApp::createFolder(int targetSlot) {
    auto& i18n = nxui::I18n::instance();
    requestTextEntry(i18n.tr("folder.create", "Create folder"),
        i18n.tr("folder.name_guide", "Enter a folder name"), "", 48, false,
        [this, targetSlot](const std::string& typed) {
            if (typed.empty()) return;
            DebugLog::log("[folders] create requested slot=%d name=%s",
                          targetSlot, typed.c_str());
            const std::uint32_t id = m_folderStore.create(typed);
            if (id == 0 || !saveFoldersOrReport("create")) return;
            if (targetSlot < 0) {
                m_layoutSlots[static_cast<std::size_t>(reserveHomeSlot({1, 1}))] = folderTitleId(id);
                m_layoutDirty = true;
                m_audio.playSfx(Sfx::ConfirmPositive);
                applyDisplayModel(buildRootFolderModel(), folderTitleId(id), true);
                saveMenuLayout();
                return;
            }
            auto& slots = mutableLayoutSlots();
            if (targetSlot < static_cast<int>(slots.size()) &&
                slots[static_cast<std::size_t>(targetSlot)] == 0) {
                slots[static_cast<std::size_t>(targetSlot)] = folderTitleId(id);
                m_layoutDirty = true;
                saveMenuLayout();
            }
            m_audio.playSfx(Sfx::ConfirmPositive);
            applyDisplayModel(buildRootFolderModel(), folderTitleId(id), true);
        });
}

std::string WiiUMenuApp::widgetTypeLabel(switchu::widgets::WidgetType type) const {
    auto& i18n = nxui::I18n::instance();
    switch (type) {
        case switchu::widgets::WidgetType::Clock:
            return i18n.tr("widget.clock", "Clock");
        case switchu::widgets::WidgetType::RecentlyPlayed:
            return i18n.tr("widget.recently_played", "Recently played");
        case switchu::widgets::WidgetType::RecentPlaytime:
            return i18n.tr("widget.recent_playtime", "Recent playtime");
        case switchu::widgets::WidgetType::RandomScreenshot:
            return i18n.tr("widget.random_screenshot", "Random screenshot");
        case switchu::widgets::WidgetType::ImagePin:
            return i18n.tr("widget.image_pin", "Image pin");
        case switchu::widgets::WidgetType::Batteries:
            return i18n.tr("widget.batteries", "Batteries");
        case switchu::widgets::WidgetType::NowPlaying:
            return i18n.tr("widget.now_playing", "Now playing");
        case switchu::widgets::WidgetType::Calendar:
            return i18n.tr("widget.calendar", "Calendar");
        case switchu::widgets::WidgetType::SpotifyPlaylists:
            return i18n.tr("widget.spotify_playlists", "Spotify playlists");
    }
    return i18n.tr("widget.title", "Widget");
}

std::string WiiUMenuApp::widgetDurationLabel(std::uint64_t seconds) const {
    auto& i18n = nxui::I18n::instance();
    if (seconds == 0)
        return i18n.tr("widget.no_playtime", "No recent playtime");
    const std::uint64_t hours = seconds / 3600;
    const std::uint64_t minutes = (seconds % 3600) / 60;
    if (hours > 0)
        return std::to_string(hours) + " h " + std::to_string(minutes) + " min";
    return std::to_string(std::max<std::uint64_t>(1, minutes)) + " min";
}

void WiiUMenuApp::refreshRecentActivityDuration() {
    m_widgetStore.updateRecentDuration(
        static_cast<std::int64_t>(std::time(nullptr)));
#ifdef SWITCHU_MENU
    if (const auto total = queryApplicationPlaytimeSeconds(
            m_widgetStore.recentActivity().titleId))
        m_widgetStore.setTotalSeconds(*total);
#endif
}

void WiiUMenuApp::ensureRecentWidgetAssets(std::uint64_t titleId) {
    if (titleId == 0 || m_recentWidgetAssetTitleId == titleId) return;
    if (m_recentWidgetAssetDecode)
        m_recentWidgetAssetDecode->cancelled.store(true);
    m_recentWidgetAssetTitleId = titleId;
    const std::string heroPath = SteamGridDbManager::heroPath(titleId);
    const std::string logoPath = SteamGridDbManager::logoPath(titleId);
    m_recentWidgetAssetReady.reset();
    m_recentWidgetAssetUploadStage = 0;

    auto state = std::make_shared<RecentWidgetAssetDecodeState>();
    state->titleId = titleId;
    m_recentWidgetAssetDecode = state;
    m_recentWidgetAssetFuture = m_threadPool.submit(
        [state, heroPath, logoPath, titleId]() {
            const auto started = std::chrono::steady_clock::now();
            std::error_code error;
            if (std::filesystem::is_regular_file(heroPath, error) &&
                !state->cancelled.load()) {
                state->hero = steamgriddb::artwork::decode(heroPath, 640, 360, true);
            }
            error.clear();
            if (std::filesystem::is_regular_file(logoPath, error) &&
                !state->cancelled.load()) {
                state->logo = steamgriddb::artwork::decode(logoPath, 384, 192, false);
            }
            if (!state->cancelled.load()) {
                const auto iconData = AppListLoader::loadIconData(titleId);
                if (!state->cancelled.load())
                    state->icon = IconStreamer::decodeIconData(iconData);
            }
            state->elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - started).count();
        });
    DebugLog::log("[widget-recent-assets] queued title=0x%016lX",
                  static_cast<unsigned long>(titleId));
}

void WiiUMenuApp::syncRecentWidgetTextures() {
    if (!m_grid) return;
    const bool matches = m_recentWidgetLoadedTitleId != 0 &&
                         m_recentWidgetLoadedTitleId == m_recentWidgetAssetTitleId;
    for (const auto& icon : m_grid->allIcons()) {
        if (!icon || icon->entryKind() != GridEntryKind::Widget)
            continue;
        if (icon->widgetType() != switchu::widgets::WidgetType::RecentlyPlayed &&
            icon->widgetType() != switchu::widgets::WidgetType::RecentPlaytime)
            continue;
        if (icon->widgetGameTitleId() != m_recentWidgetAssetTitleId)
            continue;
        icon->setWidgetGameTextures(
            m_recentWidgetAssetTitleId,
            matches ? m_recentWidgetHero.get() : nullptr,
            matches ? m_recentWidgetLogo.get() : nullptr,
            matches ? m_recentWidgetIcon.get() : nullptr);
    }
}

void WiiUMenuApp::pollRecentWidgetAssets() {
    if (!m_recentWidgetAssetReady && m_recentWidgetAssetFuture.valid() &&
        m_recentWidgetAssetFuture.wait_for(std::chrono::seconds(0)) ==
            std::future_status::ready) {
        try {
            m_recentWidgetAssetFuture.get();
            auto decoded = std::move(m_recentWidgetAssetDecode);
            if (decoded && !decoded->cancelled.load() &&
                decoded->titleId == m_recentWidgetAssetTitleId) {
                DebugLog::log(
                    "[widget-recent-assets] decoded title=0x%016lX hero=%zu logo=%zu icon=%zu in %ldms",
                    static_cast<unsigned long>(decoded->titleId),
                    decoded->hero.rgba.size(), decoded->logo.rgba.size(),
                    decoded->icon.rgba.size(), static_cast<long>(decoded->elapsedMs));
                m_recentWidgetAssetReady = std::move(decoded);
                m_recentWidgetAssetUploadStage = 0;
            }
        } catch (const std::exception& ex) {
            DebugLog::log("[widget-recent-assets] decode failed: %s", ex.what());
            m_recentWidgetAssetDecode.reset();
        } catch (...) {
            DebugLog::log("[widget-recent-assets] decode failed: unknown exception");
            m_recentWidgetAssetDecode.reset();
        }
    }

    if (!m_recentWidgetAssetReady)
        return;

    auto& decoded = *m_recentWidgetAssetReady;
    if (m_recentWidgetAssetUploadStage == 0) {
        auto texture = std::make_unique<nxui::Texture>();
        if (!decoded.hero.rgba.empty() && texture->loadFromPixels(
                app().gpu(), app().renderer(), decoded.hero.rgba.data(),
                decoded.hero.width, decoded.hero.height))
            m_recentWidgetHero = std::move(texture);
        else
            m_recentWidgetHero.reset();
        decoded.hero.rgba.clear();
    } else if (m_recentWidgetAssetUploadStage == 1) {
        auto texture = std::make_unique<nxui::Texture>();
        if (!decoded.logo.rgba.empty() && texture->loadFromPixels(
                app().gpu(), app().renderer(), decoded.logo.rgba.data(),
                decoded.logo.width, decoded.logo.height))
            m_recentWidgetLogo = std::move(texture);
        else
            m_recentWidgetLogo.reset();
        decoded.logo.rgba.clear();
    } else if (m_recentWidgetAssetUploadStage == 2) {
        auto texture = std::make_unique<nxui::Texture>();
        if (!decoded.icon.rgba.empty() && texture->loadFromPixels(
                app().gpu(), app().renderer(), decoded.icon.rgba.data(),
                decoded.icon.w, decoded.icon.h))
            m_recentWidgetIcon = std::move(texture);
        else
            m_recentWidgetIcon.reset();
        decoded.icon.rgba.clear();
    }

    m_recentWidgetLoadedTitleId = decoded.titleId;
    ++m_recentWidgetAssetUploadStage;
    syncRecentWidgetTextures();
    if (m_recentWidgetAssetUploadStage >= 3) {
        DebugLog::log("[widget-recent-assets] upload complete title=0x%016lX",
                      static_cast<unsigned long>(decoded.titleId));
        m_recentWidgetAssetReady.reset();
        m_recentWidgetAssetUploadStage = 0;
    }
}

bool WiiUMenuApp::visibleGameArtworkPending() const {
    if (!m_grid || m_appLayoutMode != AppLayoutMode::Grid)
        return false;
    const auto& icons = m_grid->allIcons();
    const int perPage = std::max(1, m_grid->iconsPerPage());
    const int begin = m_grid->currentPage() * perPage;
    const int end = std::min(begin + perPage, static_cast<int>(icons.size()));
    for (int i = std::max(0, begin); i < end; ++i) {
        const auto* icon = icons[static_cast<std::size_t>(i)].get();
        if (icon && icon->entryKind() == GridEntryKind::Application
            && (switchu::widgets::isLandscapeWideGameTile(icon->gridSpanColumns(),
                                                          icon->gridSpanRows())
                || switchu::widgets::isTallPosterGameTile(icon->gridSpanColumns(),
                                                          icon->gridSpanRows()))
            && !m_gameArtwork.count(icon->titleId()))
            return true;
    }
    return false;
}

void WiiUMenuApp::ensureGameArtwork(std::uint64_t titleId) {
    if (titleId == 0 || m_gameArtwork.count(titleId)) return;
    if (std::any_of(m_gameArtworkJobs.begin(), m_gameArtworkJobs.end(),
                    [titleId](const GameArtworkJob& job) {
                        return job.state->titleId == titleId && !job.state->cancelled.load();
                    }) ||
        (m_gameArtworkReady && m_gameArtworkReady->titleId == titleId) ||
        std::find(m_gameArtworkDecodeQueue.begin(), m_gameArtworkDecodeQueue.end(),
                  titleId) != m_gameArtworkDecodeQueue.end())
        return;
    m_gameArtworkDecodeQueue.push_back(titleId);
    startNextGameArtworkDecode();
}

void WiiUMenuApp::dropGameArtwork(std::uint64_t titleId) {
    for (auto& job : m_gameArtworkJobs)
        if (job.state->titleId == titleId)
            job.state->cancelled.store(true);
    if (m_gameArtworkReady && m_gameArtworkReady->titleId == titleId) {
        m_gameArtworkReady.reset();
        m_gameArtworkUploadTextures = {};
        m_gameArtworkUploadStage = 0;
    }
    const auto found = m_gameArtwork.find(titleId);
    if (found == m_gameArtwork.end())
        return;
    if (m_grid) {
        for (const auto& icon : m_grid->allIcons()) {
            if (!icon || icon->titleId() != titleId)
                continue;
            icon->setWideGameTextures(nullptr, nullptr);
            icon->setTallGamePoster(nullptr);
            if (const auto* cover = icon->folderCoverTexture(); cover
                && (cover == found->second.hero.get() || cover == found->second.poster.get()))
                icon->setFolderCoverTexture(nullptr);
        }
    }
    m_gameArtwork.erase(found);
}

void WiiUMenuApp::startNextGameArtworkDecode() {
    while (m_gameArtworkJobs.size() < kGameArtworkParallelDecodes &&
           !m_gameArtworkDecodeQueue.empty())
        startGameArtworkDecodeJob();
}

void WiiUMenuApp::startGameArtworkDecodeJob() {
    const std::uint64_t titleId = m_gameArtworkDecodeQueue.front();
    m_gameArtworkDecodeQueue.erase(m_gameArtworkDecodeQueue.begin());
    auto state = std::make_shared<GameArtworkDecodeState>();
    state->titleId = titleId;
    const auto size = gameGridSize(titleId, AppLayoutMode::Grid);
    state->wantWide = switchu::widgets::isLandscapeWideGameTile(size);
    state->wantTall = switchu::widgets::isTallPosterGameTile(size);
    const std::string heroPath = SteamGridDbManager::heroPath(titleId);
    const std::string logoPath = SteamGridDbManager::logoPath(titleId);
    const std::string gridWidePath = SteamGridDbManager::gridWidePath(titleId);
    const std::string posterPath = SteamGridDbManager::posterPath(titleId);
    const bool wantWide = state->wantWide;
    const bool wantTall = state->wantTall;
    auto future = m_threadPool.submit(
        [state, titleId, heroPath, logoPath, gridWidePath, posterPath, wantWide, wantTall]() {
        const auto started = std::chrono::steady_clock::now();
        std::error_code error;
        if (wantWide) {
            bool usedGridWide = false;
            // Prefer landscape SGDB grid for 2x1 / 4x2 tiles when present,
            // unless the player chose the background with the logo.
            if (SteamGridDbManager::wideFace(titleId)
                    == SteamGridDbManager::ArtworkKind::GridWide &&
                !state->cancelled.load()) {
                state->hero = steamgriddb::artwork::decode(gridWidePath, 460, 215, true);
                usedGridWide = !state->hero.rgba.empty();
            }
            error.clear();
            if (!usedGridWide &&
                std::filesystem::is_regular_file(heroPath, error) &&
                !state->cancelled.load()) {
                state->hero = steamgriddb::artwork::decode(heroPath, 640, 360, true);
            }
            error.clear();
            // Grid-wide art is a complete card face — skip logo overlay.
            if (!usedGridWide &&
                std::filesystem::is_regular_file(logoPath, error) &&
                !state->cancelled.load()) {
                state->logo = steamgriddb::artwork::decode(logoPath, 384, 192, false);
            }
        }
        error.clear();
        // 2x3 tall face: dedicated 400x600 poster (not the 320x480 streamer fit).
        if (wantTall &&
            std::filesystem::is_regular_file(posterPath, error) &&
            !state->cancelled.load()) {
            state->poster = steamgriddb::artwork::decode(posterPath, 400, 600, true);
        }
        state->elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - started).count();
    }, true); // ahead of the icons queued for the other pages
    m_gameArtworkJobs.push_back({state, std::move(future)});
    DebugLog::log("[game-artwork] queued title=0x%016lX wide=%d tall=%d remaining=%zu",
                  static_cast<unsigned long>(titleId),
                  wantWide ? 1 : 0, wantTall ? 1 : 0,
                  m_gameArtworkDecodeQueue.size());
}

void WiiUMenuApp::syncGameArtworkTextures(std::uint64_t titleId) {
    if (!m_grid) return;
    // Wide / tall faces are grid-only; single-row uses poster/icon via streamer.
    if (m_appLayoutMode != AppLayoutMode::Grid) return;
    const auto artwork = m_gameArtwork.find(titleId);
    if (artwork == m_gameArtwork.end()) return;
    for (const auto& icon : m_grid->allIcons()) {
        if (!icon || icon->titleId() != titleId)
            continue;
        if (icon->entryKind() != GridEntryKind::Application
            && icon->entryKind() != GridEntryKind::Folder)
            continue;
        const int cols = icon->gridSpanColumns();
        const int rows = icon->gridSpanRows();
        const bool wide = switchu::widgets::isLandscapeWideGameTile(cols, rows);
        const bool tall = switchu::widgets::isTallPosterGameTile(cols, rows);
        if (icon->entryKind() == GridEntryKind::Folder) {
            // Folder faces keep style chrome — attach as inset cover, not a
            // bare game tile. Peeks win until custom art is present.
            if (icon->folderPeekCount() > 0)
                continue;
            icon->setWideGameTextures(nullptr, nullptr);
            icon->setTallGamePoster(nullptr);
            nxui::Texture* face = nullptr;
            if (tall && artwork->second.poster && artwork->second.poster->valid())
                face = artwork->second.poster.get();
            else if (wide && artwork->second.hero && artwork->second.hero->valid())
                face = artwork->second.hero.get();
            if (face) {
                icon->setFolderCoverTexture(face);
                icon->setFolderCoverIsPoster(true);
                if (tall)
                    icon->setPosterFrame(true);
            }
            continue;
        }
        if (wide)
            icon->setWideGameTextures(artwork->second.hero.get(),
                                      artwork->second.logo.get());
        if (tall)
            icon->setTallGamePoster(artwork->second.poster.get());
    }
}

void WiiUMenuApp::pollGameArtworkAssets() {
    // Reap finished decodes. Cancelled ones just go; a good one waits until
    // the single upload slot is free.
    for (auto it = m_gameArtworkJobs.begin(); it != m_gameArtworkJobs.end();) {
        if ((m_gameArtworkReady && !it->state->cancelled.load()) ||
            it->future.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            ++it;
            continue;
        }
        auto decoded = it->state;
        try {
            it->future.get();
            if (!decoded->cancelled.load()) {
                DebugLog::log(
                    "[game-artwork] decoded title=0x%016lX hero=%zu logo=%zu poster=%zu in %ldms",
                    static_cast<unsigned long>(decoded->titleId),
                    decoded->hero.rgba.size(), decoded->logo.rgba.size(),
                    decoded->poster.rgba.size(),
                    static_cast<long>(decoded->elapsedMs));
                m_gameArtworkReady = std::move(decoded);
                m_gameArtworkUploadTextures = {};
                m_gameArtworkUploadStage = 0;
            }
        } catch (const std::exception& ex) {
            DebugLog::log("[game-artwork] decode failed: %s", ex.what());
        } catch (...) {
            DebugLog::log("[game-artwork] decode failed: unknown exception");
        }
        it = m_gameArtworkJobs.erase(it);
    }
    startNextGameArtworkDecode();

    // Let recent-widget artwork finish first. This keeps the combined handoff
    // capped to one large texture upload on these frames.
    if (!m_gameArtworkReady || m_recentWidgetAssetReady)
        return;

    // One texture per frame; a stage with no image (a wide card has no poster,
    // a grid-wide face no logo) costs no frame.
    auto& decoded = *m_gameArtworkReady;
    constexpr std::uint64_t kTextImageReserve = 4u * 1024u * 1024u;
    bool uploaded = false;
    while (m_gameArtworkUploadStage < 3) {
        const int stage = m_gameArtworkUploadStage;
        auto& image = stage == 0 ? decoded.hero
            : stage == 1 ? decoded.logo : decoded.poster;
        if (!image.rgba.empty() && uploaded)
            break; // next frame
        ++m_gameArtworkUploadStage;
        if (image.rgba.empty())
            continue;
        auto& out = stage == 0 ? m_gameArtworkUploadTextures.hero
            : stage == 1 ? m_gameArtworkUploadTextures.logo
                         : m_gameArtworkUploadTextures.poster;
        auto texture = std::make_unique<nxui::Texture>();
        if (app().gpu().imageMemoryAvailable() > kTextImageReserve + image.rgba.size() &&
            texture->loadFromPixels(app().gpu(), app().renderer(), image.rgba.data(),
                                    image.width, image.height))
            out = std::move(texture);
        image.rgba.clear();
        uploaded = true;
    }
    if (m_gameArtworkUploadStage >= 3) {
        const std::uint64_t titleId = decoded.titleId;
        m_gameArtwork[titleId] = std::move(m_gameArtworkUploadTextures);
        m_gameArtworkReady.reset();
        m_gameArtworkUploadStage = 0;
        syncGameArtworkTextures(titleId);
        DebugLog::log("[game-artwork] upload complete title=0x%016lX",
                      static_cast<unsigned long>(titleId));
        startNextGameArtworkDecode();
    }
}

bool WiiUMenuApp::saveWidgetsOrReport(const char* operation) {
    if (m_widgetStore.save()) return true;
    DebugLog::log("[widgets] operation failed op=%s",
                  operation ? operation : "unknown");
    m_widgetStore.load();
    auto& i18n = nxui::I18n::instance();
    m_dialogReturnFocus = m_contextMenuReturnFocus;
    m_dialog->show(i18n.tr("widget.error_title", "Widget error"),
                   i18n.tr("widget.save_error", "The widget change could not be saved."),
                   {{i18n.tr("button.ok", "OK"), {}, true}});
    focusManager().setFocus(m_dialog.get());
    return false;
}

bool WiiUMenuApp::canPlaceWidget(int targetSlot,
                                 switchu::widgets::WidgetSize size,
                                 std::uint32_t ignoringWidgetId) const {
    return canPlaceGridItem(targetSlot, size,
        ignoringWidgetId == 0 ? 0 :
            switchu::widgets::widgetTitleId(ignoringWidgetId));
}

switchu::widgets::WidgetSize WiiUMenuApp::layoutSlotSpan(
    std::uint64_t titleId) const {
    if (titleId == 0)
        return {1, 1};
    if (m_appLayoutMode == AppLayoutMode::DynamicLine)
        return {1, 1};
    const int cols = activeGridColumns();
    const int rows = activeGridRows();
    const std::uint32_t widgetId = switchu::widgets::widgetIdFromTitleId(titleId);
    if (const auto* widget = widgetId != 0 ? m_widgetStore.find(widgetId) : nullptr)
        return switchu::widgets::demoteWidgetTileToFit(
            widget->type, widget->size, AppLayoutMode::Grid, cols, rows);
    return switchu::widgets::demoteGameTileToFit(
        gameGridSize(titleId, AppLayoutMode::Grid), cols, rows);
}

int WiiUMenuApp::layoutSpanAnchorFor(int cell) const {
    return layoutSpanAnchorFor(viewLayoutSlots(), cell);
}

int WiiUMenuApp::layoutSpanAnchorFor(const std::vector<std::uint64_t>& slots,
                                     int cell) const {
    if (cell < 0 || cell >= static_cast<int>(slots.size()))
        return -1;
    const int columns = activeGridColumns();
    const int rows = activeGridRows();
    const int perPage = std::max(1, columns * rows);
    const int pageStart = (cell / perPage) * perPage;
    for (int anchor = pageStart; anchor <= cell; ++anchor) {
        const std::uint64_t value = slots[static_cast<std::size_t>(anchor)];
        if (value == 0)
            continue;
        const auto span = layoutSlotSpan(value);
        const int anchorLocal = anchor % perPage;
        if (anchorLocal % columns + span.columns > columns ||
            anchorLocal / columns + span.rows > rows)
            continue;
        for (int dy = 0; dy < span.rows; ++dy)
            for (int dx = 0; dx < span.columns; ++dx)
                if (anchor + dy * columns + dx == cell)
                    return anchor;
    }
    return -1;
}

bool WiiUMenuApp::layoutFitsAt(const std::vector<std::uint64_t>& slots,
                               int anchor,
                               switchu::widgets::WidgetSize size) const {
    if (anchor < 0 || anchor >= static_cast<int>(slots.size()))
        return false;
    if (m_appLayoutMode == AppLayoutMode::DynamicLine)
        return true;
    const int columns = activeGridColumns();
    const int rows = activeGridRows();
    const int perPage = std::max(1, columns * rows);
    const int local = anchor % perPage;
    size.columns = std::max(1, size.columns);
    size.rows = std::max(1, size.rows);
    if (local % columns + size.columns > columns ||
        local / columns + size.rows > rows)
        return false;

    // Ids live only on the anchor cell — resolve the real owner of each cell
    // (no heap alloc; layoutFitsAt is called in tight edit-mode loops).
    for (int dy = 0; dy < size.rows; ++dy) {
        for (int dx = 0; dx < size.columns; ++dx) {
            const int cell = anchor + dy * columns + dx;
            if (cell >= static_cast<int>(slots.size()))
                return false;
            if (layoutSpanAnchorFor(slots, cell) >= 0)
                return false;
        }
    }
    return true;
}

int WiiUMenuApp::layoutDropAnchorFor(const std::vector<std::uint64_t>& slots,
                                     int dropCell,
                                     switchu::widgets::WidgetSize size) const {
    if (dropCell < 0 || dropCell >= static_cast<int>(slots.size()))
        return -1;
    size.columns = std::max(1, size.columns);
    size.rows = std::max(1, size.rows);
    if (layoutFitsAt(slots, dropCell, size))
        return dropCell;

    const int columns = activeGridColumns();
    const int rows = activeGridRows();
    const int perPage = std::max(1, columns * rows);
    const int pageStart = (dropCell / perPage) * perPage;
    const int dropLocal = dropCell % perPage;
    const int dropCol = dropLocal % columns;
    const int dropRow = dropLocal / columns;

    int best = -1;
    int bestScore = std::numeric_limits<int>::max();
    // Only top-lefts whose footprint covers dropCell. A previous "nearest
    // empty 4x2 anywhere" fallback snapped a held 4x2 back onto its old
    // hole when dropping onto a 2x1 — swap looked broken one direction.
    for (int dy = 0; dy < size.rows; ++dy) {
        for (int dx = 0; dx < size.columns; ++dx) {
            const int anchorCol = dropCol - dx;
            const int anchorRow = dropRow - dy;
            if (anchorCol < 0 || anchorRow < 0)
                continue;
            if (anchorCol + size.columns > columns ||
                anchorRow + size.rows > rows)
                continue;
            const int anchor = pageStart + anchorRow * columns + anchorCol;
            if (!layoutFitsAt(slots, anchor, size))
                continue;
            const int score = std::abs(dx) + std::abs(dy) * 8
                + std::abs(anchor - dropCell);
            if (score < bestScore) {
                bestScore = score;
                best = anchor;
            }
        }
    }
    return best;
}

bool WiiUMenuApp::canPlaceGridItem(int targetSlot,
                                   switchu::widgets::WidgetSize size,
                                   std::uint64_t ignoringTitleId,
                                   std::uint64_t alsoIgnoringTitleId) const {
    const auto& slots = viewLayoutSlots();
    if (targetSlot < 0 || targetSlot >= static_cast<int>(slots.size()))
        return false;
    size = m_appLayoutMode == AppLayoutMode::DynamicLine
        ? switchu::widgets::WidgetSize{1, 1} : size;
    const int columns = activeGridColumns();
    const int rows = activeGridRows();
    // Placement / resize requests may still be the preferred size; demote to
    // the active grid so portrait (or a tight Interface grid) can accept them.
    if (m_appLayoutMode == AppLayoutMode::Grid)
        size = switchu::widgets::demoteGameTileToFit(size, columns, rows);
    const int perPage = columns * rows;
    const int local = targetSlot % perPage;
    const int targetColumn = local % columns;
    const int targetRow = local / columns;
    if (targetColumn + size.columns > columns || targetRow + size.rows > rows)
        return false;

    std::vector<bool> occupied(slots.size(), false);
    for (int index = 0; index < static_cast<int>(slots.size()); ++index) {
        const std::uint64_t value = slots[static_cast<std::size_t>(index)];
        if (value == 0) continue;
        if (value == ignoringTitleId || value == alsoIgnoringTitleId) continue;
        if (m_appLayoutMode == AppLayoutMode::DynamicLine) {
            occupied[static_cast<std::size_t>(index)] = true;
            continue;
        }
        const auto widgetSize = layoutSlotSpan(value);
        const int widgetLocal = index % perPage;
        const int widgetColumn = widgetLocal % columns;
        const int widgetRow = widgetLocal / columns;
        if (widgetColumn + widgetSize.columns > columns ||
            widgetRow + widgetSize.rows > rows) {
            occupied[static_cast<std::size_t>(index)] = true;
            continue;
        }
        for (int dy = 0; dy < widgetSize.rows; ++dy) {
            for (int dx = 0; dx < widgetSize.columns; ++dx) {
                const int cell = index + dy * columns + dx;
                if (cell < static_cast<int>(occupied.size()))
                    occupied[static_cast<std::size_t>(cell)] = true;
            }
        }
    }

    for (int dy = 0; dy < size.rows; ++dy) {
        for (int dx = 0; dx < size.columns; ++dx) {
            const int cell = targetSlot + dy * columns + dx;
            if (cell >= static_cast<int>(occupied.size()) ||
                occupied[static_cast<std::size_t>(cell)])
                return false;
        }
    }
    return true;
}

void WiiUMenuApp::normalizeWidgetPlacements() {
    // Derived portrait is a view projection — never relocate landscape slots.
    if (portraitLayoutDerived())
        return;

    std::vector<std::uint64_t>& slots =
        (m_homeLayout.isPortrait() && m_config.separatePortraitLayout)
            ? m_portraitLayoutSlots
            : m_layoutSlots;
    if (slots.empty()) return;

    // Landscape canonical layout always normalizes against Interface dims so a
    // portrait session cannot rewrite it. Separate portrait uses active dims.
    const int columns = m_homeLayout.isPortrait()
        ? activeGridColumns() : landscapeGridColumns();
    const int rows = m_homeLayout.isPortrait()
        ? activeGridRows() : landscapeGridRows();
    const int perPage = std::max(1, columns * rows);

    struct Placement {
        std::uint64_t titleId = 0;
        int anchor = -1;
        switchu::widgets::WidgetSize size;
    };
    std::vector<Placement> placements;
    for (int index = 0; index < static_cast<int>(slots.size()); ++index) {
        const std::uint64_t titleId = slots[static_cast<std::size_t>(index)];
        const auto* widget = m_widgetStore.find(
            switchu::widgets::widgetIdFromTitleId(titleId));
        switchu::widgets::WidgetSize size{1, 1};
        if (widget) {
            const auto sizes = switchu::widgets::supportedSizes(
                widget->type, AppLayoutMode::Grid);
            if (sizes.empty()) continue;
            size = switchu::widgets::demoteWidgetTileToFit(
                widget->type, widget->size, AppLayoutMode::Grid, columns, rows);
        } else {
            const bool isGame = std::any_of(m_allApps.begin(), m_allApps.end(),
                [titleId](const AppEntry& app) { return app.titleId == titleId; });
            const bool isFolder = isFolderTitleId(titleId);
            if (!isGame && !isFolder) continue;
            size = switchu::widgets::demoteGameTileToFit(
                gameGridSize(titleId, AppLayoutMode::Grid), columns, rows);
        }
        if (size.columns > 1 || size.rows > 1)
            placements.push_back({titleId, index, size});
    }
    if (placements.empty()) return;

    std::vector<bool> reserved(slots.size(), false);
    for (int index = 0; index < static_cast<int>(slots.size()); ++index) {
        const std::uint64_t titleId = slots[static_cast<std::size_t>(index)];
        reserved[static_cast<std::size_t>(index)] = titleId != 0;
        if (const auto* widget = m_widgetStore.find(
                switchu::widgets::widgetIdFromTitleId(titleId));
            widget && switchu::widgets::supportedSizes(
                widget->type, AppLayoutMode::Grid).empty())
            reserved[static_cast<std::size_t>(index)] = false;
    }
    std::vector<bool> occupied(slots.size(), false);

    auto fits = [&](int anchor, switchu::widgets::WidgetSize size) {
        if (anchor < 0 || anchor >= static_cast<int>(slots.size()))
            return false;
        const int local = anchor % perPage;
        const int column = local % columns;
        const int row = local / columns;
        if (column + size.columns > columns || row + size.rows > rows)
            return false;
        for (int dy = 0; dy < size.rows; ++dy) {
            for (int dx = 0; dx < size.columns; ++dx) {
                const int cell = anchor + dy * columns + dx;
                if (cell >= static_cast<int>(reserved.size()) ||
                    reserved[static_cast<std::size_t>(cell)] ||
                    occupied[static_cast<std::size_t>(cell)])
                    return false;
            }
        }
        return true;
    };
    auto occupy = [&](int anchor, switchu::widgets::WidgetSize size) {
        for (int dy = 0; dy < size.rows; ++dy)
            for (int dx = 0; dx < size.columns; ++dx)
                occupied[static_cast<std::size_t>(anchor + dy * columns + dx)] = true;
    };

    for (const auto& placement : placements) {
        reserved[static_cast<std::size_t>(placement.anchor)] = false;
        int target = fits(placement.anchor, placement.size) ? placement.anchor : -1;
        if (target < 0) {
            for (int candidate = 0;
                 candidate < static_cast<int>(slots.size()); ++candidate) {
                if (fits(candidate, placement.size)) {
                    target = candidate;
                    break;
                }
            }
        }
        if (target < 0) {
            const std::size_t oldSize = slots.size();
            slots.resize(oldSize + static_cast<std::size_t>(perPage), 0);
            reserved.resize(slots.size(), false);
            occupied.resize(slots.size(), false);
            for (int candidate = static_cast<int>(oldSize);
                 candidate < static_cast<int>(slots.size()); ++candidate) {
                if (fits(candidate, placement.size)) {
                    target = candidate;
                    break;
                }
            }
        }
        if (target < 0) {
            reserved[static_cast<std::size_t>(placement.anchor)] = true;
            continue;
        }
        if (target != placement.anchor) {
            slots[static_cast<std::size_t>(placement.anchor)] = 0;
            slots[static_cast<std::size_t>(target)] = placement.titleId;
            m_layoutDirty = true;
        }
        reserved[static_cast<std::size_t>(target)] = true;
        occupy(target, placement.size);
    }
}

std::string WiiUMenuApp::resolveWidgetAssetRef(const std::string& assetRef) const {
    if (assetRef.empty() || assetRef.find("..") != std::string::npos ||
        assetRef.find('\\') != std::string::npos)
        return {};
    if (assetRef.rfind("widget:", 0) == 0) {
        const std::string relative = assetRef.substr(7);
        return relative.empty() ? std::string()
            : std::string(switchu::widgets::WidgetStore::kAssetRoot) + "/" + relative;
    }
    if (assetRef.rfind("theme:", 0) == 0) {
        const std::string relative = assetRef.substr(6);
        if (relative.empty() || m_effectivePreset.installPath.empty()) return {};
        return m_effectivePreset.installPath + "/" + relative;
    }
    return {};
}

void WiiUMenuApp::syncWidgetPageAssets() {
    if (!m_grid || m_grid->allIcons().empty()) return;

    const auto& icons = m_grid->allIcons();
    m_widgetAssetCurrentScratch.assign(icons.size(), 0);
    m_widgetAssetKeepScratch.assign(icons.size(), 0);
    auto& current = m_widgetAssetCurrentScratch;
    auto& keep = m_widgetAssetKeepScratch;
    const bool dynamicLine = m_appLayoutMode == AppLayoutMode::DynamicLine;
    const int page = dynamicLine
        ? std::max(0, m_grid->focusedGlobalIndex())
        : m_grid->currentPage();
    const bool pageChanged = page != m_widgetAssetPage;
    const bool sliding = m_grid->isTransitioning();
    const bool transitionEnded = m_widgetAssetsWereSliding && !sliding;
    m_widgetAssetPage = page;
    m_widgetAssetsWereSliding = sliding;

    if (dynamicLine) {
        // ~5-up shelf (±2); one extra each side for decode headroom.
        const int begin = std::max(0, page - 3);
        const int end = std::min(static_cast<int>(icons.size()), page + 4);
        for (int i = begin; i < end; ++i) {
            keep[static_cast<std::size_t>(i)] = true;
            current[static_cast<std::size_t>(i)] = true;
        }
    } else {
        const int perPage = std::max(1, m_grid->iconsPerPage());
        const int totalPages = std::max(1, m_grid->totalPages());
        const auto markPage = [&](int wantedPage, bool visibleNow) {
            if (wantedPage < 0 || wantedPage >= totalPages) return;
            const int begin = wantedPage * perPage;
            const int end = std::min(begin + perPage,
                                     static_cast<int>(icons.size()));
            for (int i = begin; i < end; ++i) {
                keep[static_cast<std::size_t>(i)] = true;
                if (visibleNow)
                    current[static_cast<std::size_t>(i)] = true;
            }
        };
        markPage(page, true);
        // Adjacent pages are warmed progressively while idle. Normal page
        // changes therefore never decode a GIF in the middle of the slide.
        markPage(page - 1, false);
        markPage(page + 1, false);
    }

    // Each wide game card owns a 640x360 hero and a 384x192 logo. Loading
    // those textures while constructing the complete grid made their lifetime
    // global and exhausted the Deko image budget. Keep the page being rendered
    // plus its neighbours resident, so flipping pages shows art immediately;
    // under memory pressure or in lite mode, only the current page. The gap
    // between the two limits stops a load/release loop near the threshold.
    constexpr std::uint64_t kDropNeighbourArtBelow = 8u * 1024u * 1024u;
    constexpr std::uint64_t kKeepNeighbourArtAbove = 16u * 1024u * 1024u;
    const std::uint64_t artMemoryAvailable = app().gpu().imageMemoryAvailable();
    if (artMemoryAvailable < kDropNeighbourArtBelow)
        m_gameArtworkKeepNeighbours = false;
    else if (artMemoryAvailable > kKeepNeighbourArtAbove)
        m_gameArtworkKeepNeighbours = true;
    const bool keepNeighbourArt = m_gameArtworkKeepNeighbours && !dynamicLine
        && m_iconStreamer.pageCacheRadiusCap() != 0;
    std::uint64_t neighbourArtToWarm = 0;
    std::unordered_set<std::uint64_t> currentGameArtwork;
    std::unordered_set<std::uint64_t> retainedGameArtwork;
    for (std::size_t i = 0; i < icons.size(); ++i) {
        const auto* icon = icons[i].get();
        if (!icon
            || (icon->entryKind() != GridEntryKind::Application
                && icon->entryKind() != GridEntryKind::Folder))
            continue;
        const int cols = icon->gridSpanColumns();
        const int rows = icon->gridSpanRows();
        // 2x1 / 4x2 landscape + 2x3 tall tiles own dedicated GPU art
        // (applications and multi-cell folder faces).
        if (!switchu::widgets::isLandscapeWideGameTile(cols, rows)
            && !switchu::widgets::isTallPosterGameTile(cols, rows))
            continue;
        if (current[i]) {
            currentGameArtwork.insert(icon->titleId());
            retainedGameArtwork.insert(icon->titleId());
        } else if ((sliding || keepNeighbourArt) && keep[i]) {
            retainedGameArtwork.insert(icon->titleId());
            if (neighbourArtToWarm == 0 && !m_gameArtwork.count(icon->titleId()))
                neighbourArtToWarm = icon->titleId();
        }
        if (icon == m_editSourceIcon)
            retainedGameArtwork.insert(icon->titleId());
    }

    if (m_gameOptions && m_gameOptions->isActive() && m_gameOptionsTitleId != 0)
        retainedGameArtwork.insert(m_gameOptionsTitleId);
    m_gameArtworkDecodeQueue.erase(
        std::remove_if(m_gameArtworkDecodeQueue.begin(), m_gameArtworkDecodeQueue.end(),
            [&retainedGameArtwork](std::uint64_t titleId) {
                return !retainedGameArtwork.count(titleId);
            }),
        m_gameArtworkDecodeQueue.end());
    for (auto& job : m_gameArtworkJobs) {
        if (!retainedGameArtwork.count(job.state->titleId))
            job.state->cancelled.store(true);
    }
    if (m_gameArtworkReady &&
        !retainedGameArtwork.count(m_gameArtworkReady->titleId)) {
        m_gameArtworkReady.reset();
        m_gameArtworkUploadTextures = {};
        m_gameArtworkUploadStage = 0;
    }

    // Inside a folder the root's wide/tall art waits for the way back:
    // dropping it made every 2x1 / 2x3 tile show its square icon and then
    // swap to the reloaded art on close. Memory pressure still wins.
    const bool parkRootArt = m_openFolderId != 0 &&
        artMemoryAvailable >= kDropNeighbourArtBelow;
    std::vector<std::uint64_t> releaseGameArtwork;
    for (const auto& entry : m_gameArtwork) {
        if (!parkRootArt && !retainedGameArtwork.count(entry.first))
            releaseGameArtwork.push_back(entry.first);
    }
    if (!releaseGameArtwork.empty()) {
        for (const auto& icon : icons) {
            if (icon && std::find(releaseGameArtwork.begin(),
                                  releaseGameArtwork.end(), icon->titleId()) !=
                            releaseGameArtwork.end()) {
                icon->setWideGameTextures(nullptr, nullptr);
                icon->setTallGamePoster(nullptr);
            }
        }
        // Texture retires its slot and memory after the frames in flight
        // (Renderer::retireImageMemory); waiting for the GPU here cost 20-30 ms
        // on every page turn that dropped art.
        for (const std::uint64_t titleId : releaseGameArtwork)
            m_gameArtwork.erase(titleId);
        DebugLog::log("[game-artwork] released=%zu page=%d gpu=%llu/%llu",
                      releaseGameArtwork.size(), page,
                      static_cast<unsigned long long>(app().gpu().imageMemoryUsed()),
                      static_cast<unsigned long long>(app().gpu().imageMemoryBudget()));
    }
    if (m_appLayoutMode == AppLayoutMode::Grid) {
        for (std::size_t i = 0; i < icons.size(); ++i) {
            auto* icon = icons[i].get();
            if (!icon || !keep[i]
                || (icon->entryKind() != GridEntryKind::Application
                    && icon->entryKind() != GridEntryKind::Folder))
                continue;
            const int cols = icon->gridSpanColumns();
            const int rows = icon->gridSpanRows();
            const bool wide = switchu::widgets::isLandscapeWideGameTile(cols, rows);
            const bool tall = switchu::widgets::isTallPosterGameTile(cols, rows);
            if (!wide && !tall)
                continue;
            // Folder peeks own the face until custom poster / poster-wide is set.
            if (icon->entryKind() == GridEntryKind::Folder
                && icon->folderPeekCount() > 0)
                continue;
            const auto artwork = m_gameArtwork.find(icon->titleId());
            if (artwork != m_gameArtwork.end()) {
                if (icon->entryKind() == GridEntryKind::Folder) {
                    icon->setWideGameTextures(nullptr, nullptr);
                    icon->setTallGamePoster(nullptr);
                    nxui::Texture* face = nullptr;
                    if (tall && artwork->second.poster
                        && artwork->second.poster->valid())
                        face = artwork->second.poster.get();
                    else if (wide && artwork->second.hero
                             && artwork->second.hero->valid())
                        face = artwork->second.hero.get();
                    if (face) {
                        icon->setFolderCoverTexture(face);
                        icon->setFolderCoverIsPoster(true);
                        if (tall)
                            icon->setPosterFrame(true);
                    }
                } else {
                    if (wide)
                        icon->setWideGameTextures(artwork->second.hero.get(),
                                                  artwork->second.logo.get());
                    if (tall)
                        icon->setTallGamePoster(artwork->second.poster.get());
                }
            } else if (current[i]) {
                ensureGameArtwork(icon->titleId());
            }
        }
        // One neighbour at a time, only once the visible page has nothing left
        // to load, so memory is re-checked before each one.
        // Nor while this page's plain icons still stream: on return from a
        // game neighbour art took two workers and the splash faded with icons missing.
        if (keepNeighbourArt && !sliding && neighbourArtToWarm != 0
            && m_gameArtworkDecodeQueue.empty() && m_gameArtworkJobs.empty()
            && !m_gameArtworkReady && !leaveSplashActive()
            && !m_iconStreamer.needsVisibleLoads(page, std::max(1, m_grid->iconsPerPage())))
            ensureGameArtwork(neighbourArtToWarm);
    } else {
        for (std::size_t i = 0; i < icons.size(); ++i) {
            auto* icon = icons[i].get();
            if (icon
                && (icon->entryKind() == GridEntryKind::Application
                    || icon->entryKind() == GridEntryKind::Folder)) {
                icon->setWideGameTextures(nullptr, nullptr);
                icon->setTallGamePoster(nullptr);
            }
        }
    }

    if (pageChanged || transitionEnded) {
        for (std::size_t i = 0; i < icons.size(); ++i) {
            if (current[i] && icons[i])
                icons[i]->allowWidgetImageAssetRetry();
        }
    }

    // Decoding is performed by the worker pool. Keep the Deko side deliberately
    // small: at most two finished frames are uploaded per UI frame.
    int animationUploads = 0;
    for (const auto& icon : icons) {
        if (!icon || !icon->isWidgetImageAssetLoading()) continue;
        if (animationUploads >= 2) break;
        if (icon->pollWidgetImageAssetLoad(app().gpu(), app().renderer()))
            ++animationUploads;
    }

    bool currentNeedsMemory = false;
    for (std::size_t i = 0; i < icons.size(); ++i) {
        const auto* icon = icons[i].get();
        if (current[i] && icon && icon->hasWidgetImageAsset() &&
            !icon->isWidgetImageAssetLoaded() &&
            !icon->widgetImageAssetLoadAttempted()) {
            currentNeedsMemory = true;
            break;
        }
    }

    // Do not release the outgoing page until its last transition frame has
    // completed. Destruction of Deko image memory also requires the queue to
    // be idle because the preceding frame may still reference it.
    std::vector<GlossyIcon*> release;
    constexpr std::uint64_t kCurrentPageReserve = 12u * 1024u * 1024u;
    const bool reclaimPrefetchForCurrent = !sliding && currentNeedsMemory &&
        app().gpu().imageMemoryAvailable() < kCurrentPageReserve;
    if (!sliding) {
        for (std::size_t i = 0; i < icons.size(); ++i) {
            auto* icon = icons[i].get();
            const bool retainedForSmoothPaging = keep[i] &&
                !(reclaimPrefetchForCurrent && !current[i]);
            if (!icon || retainedForSmoothPaging || icon == m_editSourceIcon ||
                !icon->hasWidgetImageAsset() ||
                (!icon->isWidgetImageAssetLoaded() &&
                 !icon->isWidgetImageAssetLoading()))
                continue;
            release.push_back(icon);
        }
    }
    if (!release.empty()) {
        // Deferred retirement (see the game art release above): no GPU wait.
        for (auto* icon : release)
            icon->unloadWidgetImageAsset();
        DebugLog::log("[widget-assets] released=%zu page=%d gpu=%llu/%llu",
                      release.size(), page,
                      static_cast<unsigned long long>(app().gpu().imageMemoryUsed()),
                      static_cast<unsigned long long>(app().gpu().imageMemoryBudget()));
    }

    // Visible assets have priority and are all attempted before rendering.
    // A failure is remembered until the page changes, preventing an expensive
    // GIF decode loop when the fixed GPU budget is genuinely exhausted.
    for (std::size_t i = 0; i < icons.size(); ++i) {
        auto* icon = icons[i].get();
        if (!current[i] || !icon || !icon->hasWidgetImageAsset() ||
            icon->isWidgetImageAssetLoaded() ||
            icon->widgetImageAssetLoadAttempted())
            continue;
        icon->startWidgetImageAssetLoad(
            m_threadPool, app().gpu(), app().renderer());
    }

    if (sliding) return;

    // Decode at most one off-screen asset per frame. Keep enough space for
    // text and for a reasonably-sized current-page animation; prefetching is
    // opportunistic and must never starve the UI itself.
    constexpr std::uint64_t kPrefetchReserve = 8u * 1024u * 1024u;
    if (app().gpu().imageMemoryAvailable() <= kPrefetchReserve) return;
    for (std::size_t i = 0; i < icons.size(); ++i) {
        auto* icon = icons[i].get();
        if (!keep[i] || current[i] || !icon ||
            !icon->hasWidgetImageAsset() || icon->isWidgetImageAssetLoaded() ||
            icon->widgetImageAssetLoadAttempted())
            continue;
        icon->startWidgetImageAssetLoad(
            m_threadPool, app().gpu(), app().renderer());
        break;
    }
}

std::vector<std::pair<std::string, std::string>>
WiiUMenuApp::listWidgetAssets(bool screenshotsOnly) const {
    std::vector<std::pair<std::string, std::string>> result;
    std::unordered_set<std::string> seen;
    auto supported = [](std::string extension) {
        std::transform(extension.begin(), extension.end(), extension.begin(),
            [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        return extension == ".png" || extension == ".jpg" || extension == ".jpeg"
            || extension == ".webp" || extension == ".gif";
    };
    auto scan = [&](const std::string& root, const std::string& referencePrefix,
                    const std::string& relativeBase) {
        std::error_code ec;
        if (root.empty() || !std::filesystem::is_directory(root, ec)) return;
        std::filesystem::recursive_directory_iterator iterator(
            root, std::filesystem::directory_options::skip_permission_denied, ec);
        const std::filesystem::recursive_directory_iterator end;
        for (; !ec && iterator != end && result.size() < 64; iterator.increment(ec)) {
            if (!iterator->is_regular_file(ec) || !supported(iterator->path().extension().string()))
                continue;
            std::string relative = iterator->path().string().substr(root.size());
            while (!relative.empty() && relative.front() == '/') relative.erase(relative.begin());
            if (relative.empty()) continue;
            if (relative.rfind("pins/", 0) == 0) continue; // pinned playlists' pictures
            std::string stored = referencePrefix + relativeBase + relative;
            if (!seen.insert(stored).second) continue;
            result.emplace_back(iterator->path().filename().string(), std::move(stored));
        }
    };

    const std::string widgetRoot = switchu::widgets::WidgetStore::kAssetRoot;
    if (screenshotsOnly) {
        scan(widgetRoot + "/screenshots", "widget:", "screenshots/");
    } else {
        scan(widgetRoot, "widget:", "");
    }
    if (!m_effectivePreset.installPath.empty()) {
        const std::string& themeRoot = m_effectivePreset.installPath;
        if (screenshotsOnly) {
            scan(themeRoot + "/widgets/screenshots", "theme:", "widgets/screenshots/");
            scan(themeRoot + "/screenshots", "theme:", "screenshots/");
        } else {
            scan(themeRoot + "/widgets", "theme:", "widgets/");
            scan(themeRoot + "/assets/widgets", "theme:", "assets/widgets/");
        }
    }
    std::sort(result.begin(), result.end(), [](const auto& left, const auto& right) {
        return left.first < right.first;
    });
    return result;
}

std::string WiiUMenuApp::randomScreenshotPath(std::uint32_t widgetId) const {
    const auto assets = listWidgetAssets(true);
    if (assets.empty()) return {};
    const std::uint64_t bucket = static_cast<std::uint64_t>(std::time(nullptr)) / 60u;
    const std::size_t index = static_cast<std::size_t>(
        (bucket * 11400714819323198485ull + widgetId) % assets.size());
    return resolveWidgetAssetRef(assets[index].second);
}

void WiiUMenuApp::showAddContextMenu(int targetSlot, const nxui::Rect& anchor) {
    if (!m_contextMenu || m_openFolderId != 0) return;
    auto& i18n = nxui::I18n::instance();
    if (!m_contextMenu->isActive())
        m_contextMenuReturnFocus = focusManager().current();
    m_contextMenu->show(anchor, i18n.tr("add.title", "Add"), {
        {i18n.tr("folder.create", "Create new folder"),
         [this, targetSlot]() {
             m_contextMenu->hide();
             createFolder(targetSlot);
         }},
        {i18n.tr("widget.create", "Create new widget"),
         [this, targetSlot, anchor]() { showWidgetTypeMenu(targetSlot, anchor); }},
    });
    m_audio.playSfx(Sfx::ModalShow);
    focusManager().setFocus(m_contextMenu.get());
}

void WiiUMenuApp::showWidgetTypeMenu(int targetSlot, const nxui::Rect& anchor) {
    auto& i18n = nxui::I18n::instance();
    std::vector<ContextMenu::Item> items;
    for (auto type : {switchu::widgets::WidgetType::Clock,
                      switchu::widgets::WidgetType::RecentlyPlayed,
                      switchu::widgets::WidgetType::RecentPlaytime,
                      switchu::widgets::WidgetType::ImagePin,
                      switchu::widgets::WidgetType::Batteries,
                      switchu::widgets::WidgetType::NowPlaying,
                      switchu::widgets::WidgetType::SpotifyPlaylists,
                      switchu::widgets::WidgetType::Calendar}) {
        if (switchu::widgets::supportedSizes(type, m_appLayoutMode).empty())
            continue;
        items.push_back({widgetTypeLabel(type),
            [this, targetSlot, anchor, type]() {
                m_widgetMenuForPin = false;
                showWidgetSizeMenu(targetSlot, anchor, type);
            }});
    }
    if (m_appLayoutMode == AppLayoutMode::Grid)
        items.push_back({i18n.tr("widget.spotify_pin", "Spotify playlist"),
            [this, targetSlot, anchor]() {
                m_widgetMenuForPin = true;
                showWidgetSizeMenu(targetSlot, anchor, switchu::widgets::WidgetType::ImagePin);
            }});
    m_contextMenu->show(anchor, i18n.tr("widget.choose_type", "Choose widget"),
                        std::move(items), 0,
                        [this, targetSlot, anchor]() {
                            if (targetSlot < 0) showPageMenu(m_pageMenuRow);
                            else showAddContextMenu(targetSlot, anchor);
                        });
    focusManager().setFocus(m_contextMenu.get());
}

void WiiUMenuApp::showWidgetSizeMenu(int targetSlot, const nxui::Rect& anchor,
                                     switchu::widgets::WidgetType type) {
    auto& i18n = nxui::I18n::instance();
    std::vector<ContextMenu::Item> items;
    for (const auto size : switchu::widgets::supportedSizes(type, m_appLayoutMode)) {
        const bool available = targetSlot >= 0 ? canPlaceWidget(targetSlot, size)
            : size.columns <= landscapeGridColumns() && size.rows <= landscapeGridRows();
        // ASCII "x" — UTF-8 × was mojibaked in source and showed as ├ù.
        const std::string label = std::to_string(size.columns) + "x"
            + std::to_string(size.rows)
            + (available ? std::string()
                         : " - " + i18n.tr("widget.no_space", "No space"));
        items.push_back({label, [this, targetSlot, anchor, type, size]() {
            if (type == switchu::widgets::WidgetType::ImagePin && m_widgetMenuForPin)
                startSpotifyPinPicker(targetSlot, anchor, size);
            else if (type == switchu::widgets::WidgetType::ImagePin)
                showWidgetAssetMenu(targetSlot, anchor, type, size);
            else
                createWidget(targetSlot, type, size);
        }, available});
    }
    m_contextMenu->show(anchor, i18n.tr("widget.choose_size", "Choose size"),
                        std::move(items), 0,
                        [this, targetSlot, anchor]() {
                            showWidgetTypeMenu(targetSlot, anchor);
                        });
    focusManager().setFocus(m_contextMenu.get());
}

void WiiUMenuApp::showWidgetAssetMenu(int targetSlot, const nxui::Rect& anchor,
                                      switchu::widgets::WidgetType type,
                                      switchu::widgets::WidgetSize size) {
    auto assets = listWidgetAssets(false);
    auto& i18n = nxui::I18n::instance();
    if (assets.empty()) {
        nxui::Widget* returnFocus = m_contextMenuReturnFocus;
        m_contextMenu->hide();
        m_dialogReturnFocus = returnFocus;
        m_dialog->show(i18n.tr("widget.no_assets_title", "No widget images"),
            i18n.tr("widget.no_assets_desc",
                "Add PNG, JPG, WebP or GIF files to sdmc:/config/SwitchU/widgets/assets/ or to the active theme's widgets folder."),
            {{i18n.tr("button.ok", "OK"), {}, true}});
        focusManager().setFocus(m_dialog.get());
        return;
    }
    std::vector<ContextMenu::Item> items;
    items.reserve(assets.size());
    for (auto& [label, reference] : assets) {
        items.push_back({label, [this, targetSlot, type, size, reference]() {
            createWidget(targetSlot, type, size, reference);
        }});
    }
    m_contextMenu->show(anchor, i18n.tr("widget.choose_image", "Choose image"),
                        std::move(items), 0,
                        [this, targetSlot, anchor, type]() {
                            showWidgetSizeMenu(targetSlot, anchor, type);
                        });
    focusManager().setFocus(m_contextMenu.get());
}

void WiiUMenuApp::createWidget(int targetSlot, switchu::widgets::WidgetType type,
                               switchu::widgets::WidgetSize size,
                               const std::string& assetRef) {
    size = switchu::widgets::validatedSize(type, size, m_appLayoutMode);
    if (size.columns <= 0 || size.rows <= 0) return;
    if (targetSlot >= 0 && !canPlaceWidget(targetSlot, size)) return;
    const std::uint32_t id = m_widgetStore.create(type, size, assetRef);
    if (id == 0 || !saveWidgetsOrReport("create")) return;
    if (targetSlot < 0) targetSlot = reserveHomeSlot(size);
    m_layoutSlots[static_cast<std::size_t>(targetSlot)] =
        switchu::widgets::widgetTitleId(id);
    m_layoutDirty = true;
    saveMenuLayout();
    if (m_contextMenu) m_contextMenu->hide();
    m_audio.playSfx(Sfx::ConfirmPositive);
    m_nowPlayingView = {};
    applyDisplayModel(buildRootFolderModel(), switchu::widgets::widgetTitleId(id), true);
}

void WiiUMenuApp::removeWidget(std::uint32_t widgetId) {
    if (!m_widgetStore.remove(widgetId) || !saveWidgetsOrReport("delete")) return;
    const auto pseudoId = switchu::widgets::widgetTitleId(widgetId);
    m_retainedImagePins.erase(pseudoId);
    std::replace(m_layoutSlots.begin(), m_layoutSlots.end(), pseudoId,
                 std::uint64_t{0});
    m_layoutDirty = true;
    saveMenuLayout();
    if (m_contextMenu) m_contextMenu->hide();
    applyDisplayModel(buildRootFolderModel(), 0, false);
    m_audio.playSfx(Sfx::ConfirmPositive);
}

void WiiUMenuApp::showWidgetOptionsMenu(std::uint32_t widgetId, int slot,
                                        const nxui::Rect& anchor) {
    const auto* widget = m_widgetStore.find(widgetId);
    if (!widget || !m_contextMenu) return;
    m_contextMenuReturnFocus = focusManager().current();
    auto& i18n = nxui::I18n::instance();
    std::vector<ContextMenu::Item> items;
    if (widget->type == switchu::widgets::WidgetType::NowPlaying) {
        const int nextSource = (m_config.musicSource + 1) % 3;
        items.push_back({i18n.tr("widget.next", "Next track"), [this]() {
            stepActiveMusic(true);
            m_contextMenu->hide();
        }});
        items.push_back({i18n.tr("widget.previous", "Previous track"), [this]() {
            stepActiveMusic(false);
            m_contextMenu->hide();
        }});
        items.push_back({nextSource == 0 ? i18n.tr("widget.switch_to_songs", "Switch to songs")
                       : nextSource == 1 ? i18n.tr("widget.switch_to_spotify", "Switch to Spotify")
                                         : i18n.tr("widget.switch_to_youtube", "Switch to YouTube Music"),
            [this, nextSource]() {
                setMusicSource(nextSource);
                m_contextMenu->hide();
            }});
    }
    if (widget->type == switchu::widgets::WidgetType::SpotifyPlaylists) {
        items.push_back({i18n.tr("widget.next_playlist", "Next playlist"), [this]() {
            stepPlaylistShelf(1);
            m_contextMenu->hide();
        }});
        items.push_back({i18n.tr("widget.previous_playlist", "Previous playlist"), [this]() {
            stepPlaylistShelf(-1);
            m_contextMenu->hide();
        }});
        items.push_back({i18n.tr("widget.reload_playlists", "Reload your playlists"), [this]() {
            m_playlistShelf.names.clear();
            m_playlistShelf.details.clear();
            stepPlaylistShelf(0);
            m_contextMenu->hide();
        }});
    }
    for (const auto size : switchu::widgets::supportedSizes(widget->type, m_appLayoutMode)) {
        const bool available = canPlaceWidget(slot, size, widgetId);
        const std::string label = i18n.tr("widget.resize", "Resize") + " "
            + std::to_string(size.columns) + "x" + std::to_string(size.rows);
        items.push_back({label, [this, widgetId, size]() {
            if (!m_widgetStore.setSize(widgetId, size)) {
                m_contextMenu->hide();
                return;
            }
            if (!saveWidgetsOrReport("resize")) return;
            m_contextMenu->hide();
            applyDisplayModel(buildRootFolderModel(),
                              switchu::widgets::widgetTitleId(widgetId), false);
        }, available});
    }
    items.push_back({i18n.tr("widget.delete", "Delete widget"),
        [this, widgetId]() { removeWidget(widgetId); }});
    const bool pinned = widget->type == switchu::widgets::WidgetType::ImagePin
        && isSpotifyPinRef(widget->assetRef);
    if (pinned) {
        items.insert(items.begin(), {i18n.tr("widget.play_playlist", "Play"),
            [this, widgetId]() {
                m_contextMenu->hide();
                playSpotifyPin(widgetId);
            }});
        items.insert(items.begin() + 1, {i18n.tr("widget.pin_change", "Change playlist"),
            [this, widgetId, anchor]() {
                startSpotifyPinPicker(0, anchor, {}, widgetId);
            }});
    }
    m_contextMenu->show(anchor,
                        pinned ? i18n.tr("widget.spotify_pin", "Spotify playlist")
                               : widgetTypeLabel(widget->type),
                        std::move(items));
    m_audio.playSfx(Sfx::ModalShow);
    focusManager().setFocus(m_contextMenu.get());
}

namespace {
constexpr const char* kCustomNamesPath = "sdmc:/config/SwitchU/custom_names.json";
}

void WiiUMenuApp::loadCustomNames() {
    m_customNames.clear();
    std::ifstream in(kCustomNamesPath);
    if (!in)
        return;
    const auto root = nlohmann::json::parse(in, nullptr, false);
    if (!root.is_object())
        return;
    for (const auto& [key, value] : root.items())
        if (value.is_string())
            m_customNames[std::strtoull(key.c_str(), nullptr, 16)] = value.get<std::string>();
}

void WiiUMenuApp::saveCustomNames() const {
    nlohmann::json root = nlohmann::json::object();
    for (const auto& [titleId, name] : m_customNames) {
        char key[17];
        std::snprintf(key, sizeof(key), "%016lX", static_cast<unsigned long>(titleId));
        root[key] = name;
    }
    std::ofstream(kCustomNamesPath) << root.dump(2);
}

void WiiUMenuApp::renameFolder(std::uint32_t folderId) {
    const auto* folder = m_folderStore.find(folderId);
    if (!folder) return;
    const std::string oldName = folder->name;
    auto& i18n = nxui::I18n::instance();
    requestTextEntry(i18n.tr("folder.rename", "Rename"),
        i18n.tr("folder.rename_guide", "Rename folder"), oldName, 48, false,
        [this, folderId, oldName](const std::string& name) {
            if (name.empty() || name == oldName) return;
            m_folderStore.rename(folderId, name);
            if (!saveFoldersOrReport("rename")) return;
            if (m_openFolderId == folderId && m_folderHeaderLabel)
                m_folderHeaderLabel->setText(name);
            else
                applyDisplayModel(buildRootFolderModel(), folderTitleId(folderId), false);
        });
}

void WiiUMenuApp::requestOpenFolder(std::uint32_t folderId, std::uint64_t focusTitleId) {
    if (!m_folderStore.find(folderId) || m_folderCaptureRequested) return;
    m_requestedFolderId = folderId;
    m_folderOpenFocusTitleId = focusTitleId;
    m_folderCaptureRequested = true;
    m_folderCaptureReady = false;
    m_folderZoomOriginRect = folderTileRect(folderId);
    if (m_cursor) m_cursor->setVisible(false);
}

void WiiUMenuApp::flipPageFromEdge(int dir) {
    if (!m_grid || m_grid->isTransitioning())
        return;
    // Single-row scrolls by focus index; grid edge-paging must not run.
    if (m_appLayoutMode == AppLayoutMode::DynamicLine)
        return;
    const int target = m_grid->currentPage() + dir;
    if (target < 0 || target >= m_grid->totalPages()) {
        m_grid->bumpEdge(dir);
        return;
    }

    const int cols = std::max(1, m_grid->columns());
    const int perPage = std::max(1, m_grid->iconsPerPage());
    const int global = m_grid->focusedGlobalIndex();
    const int row = global >= 0 ? (global % perPage) / cols : 0;

    m_grid->startPageTransition(target);
    kickPageArrow(dir);

    // Carry on along the same row, entering from the opposite edge.
    const int col = (dir > 0) ? 0 : cols - 1;
    if (m_grid->focusGlobalIndex(target * perPage + row * cols + col)) {
        if (auto* focused = m_grid->focusManager().current())
            focusManager().setFocus(focused);
    }
    m_audio.playSfx(Sfx::PageChange);
}

void WiiUMenuApp::beginForcedCursorTeleport() {
    if (!m_cursor)
        return;
    if (!m_forceCursorTeleport)
        m_savedCursorInstantMotion = m_cursor->instantMotion();
    m_forceCursorTeleport = true;
    m_cursor->setInstantMotion(true);
}

void WiiUMenuApp::endForcedCursorTeleport() {
    if (!m_forceCursorTeleport)
        return;
    m_forceCursorTeleport = false;
    if (m_cursor)
        m_cursor->setInstantMotion(m_savedCursorInstantMotion
            || m_config.cursorMotionMode == 1);
}

void WiiUMenuApp::snapCursorToFocus() {
    // Instant place (Theme Shop m_snapGridFocus pattern). updateCursor used to
    // follow with 0.2s ease and reintroduce the blue jump on folder close /
    // leave-restore.
    m_snapHomeFocus = true;
    updateCursor();
}

nxui::Rect WiiUMenuApp::folderTileRect(std::uint32_t folderId) const {
    if (!m_grid)
        return {};
    const std::uint64_t tid = folderTitleId(folderId);
    const auto& icons = m_grid->allIcons();
    // Single-row mode keeps every icon as a child regardless of the page index,
    // so the page window below would miss a folder outside the first page and
    // the open animation would be skipped. Scan the whole row there.
    if (m_appLayoutMode == AppLayoutMode::DynamicLine) {
        for (const auto& icon : icons) {
            if (icon && icon->titleId() == tid)
                return icon->focusRect();
        }
        return {};
    }
    const int perPage = m_grid->iconsPerPage();
    const int start   = m_grid->currentPage() * perPage;
    const int end     = std::min(start + perPage,
                                 static_cast<int>(icons.size()));
    for (int i = start; i < end; ++i) {
        const auto& icon = icons[static_cast<std::size_t>(i)];
        if (icon && icon->titleId() == tid)
            return icon->focusRect();
    }
    return {};
}

void WiiUMenuApp::syncPageIndicator() {
    if (!m_pageIndicator || !m_grid)
        return;
    if (m_appLayoutMode == AppLayoutMode::DynamicLine || settingsLikeWindowActive()) {
        m_pageIndicator->setVisible(false);
        return;
    }
    const int total = m_grid->totalPages();
    m_pageIndicator->setVisible(total > 1); // a lone page would draw an empty pill
    m_pageIndicator->setPageCount(total);
    m_pageIndicator->setCurrentPage(m_grid->currentPage());
}

void WiiUMenuApp::toggleAppLayoutMode() {
    if (m_layoutTransition.kind != LayoutTransitionKind::Idle)
        return;
    // Empty-page Minus hold opens the delete dialog; a further Minus press
    // must not flip layout under that modal (selector ends up orphaned).
    if (m_lockViewActive
        || (m_dialog && m_dialog->isActive())
        || (m_contextMenu && m_contextMenu->isActive())
        || (m_quickSettings && m_quickSettings->isActive())
        || (m_textEntry && m_textEntry->isActive())
        || (m_settings && m_settings->isActive())
        || (m_themeShop && m_themeShop->isActive())
        || (m_gameOptions && m_gameOptions->isActive())
        || (m_folderOptions && m_folderOptions->isActive())
        || (m_controllerTest && m_controllerTest->isActive())
        || (m_profileCarousel && m_profileCarousel->isActive())
        || (m_userSelect && m_userSelect->isActive()))
        return;
    // Two-way flip only: grid ↔ single-row. Poster vs square tiles is a
    // Settings preference (rowShape), not a third
    // Change View state. Minus still works inside folders (session-only).
    setAppLayoutMode(m_appLayoutMode == AppLayoutMode::Grid
                         ? AppLayoutMode::DynamicLine
                         : AppLayoutMode::Grid);
}

void WiiUMenuApp::syncLayoutFlipState() {
    if (!m_layoutFlip)
        return;
    m_layoutFlip->setSingleRowActive(m_appLayoutMode == AppLayoutMode::DynamicLine);
}

std::string WiiUMenuApp::sortModeLabel() const {
    auto& i18n = nxui::I18n::instance();
    switch (m_config.sortMode) {
        case 1: return i18n.tr("hint.sort_alpha", "A-Z");
        case 2: return i18n.tr("hint.sort_recent", "Recent");
        default: return i18n.tr("hint.sort_custom", "My order");
    }
}

void WiiUMenuApp::cycleSortMode() {
    if (m_editMode || m_openFolderId != 0)
        return;
    m_config.sortMode = (m_config.sortMode + 1) % 3;
    queueConfigSave();
    m_audio.playSfx(Sfx::Navigate);
    reflowHomeGrid();
}

bool WiiUMenuApp::homeSingleRow() const {
    return (m_openFolderId != 0 ? m_config.appLayoutMode : m_appLayoutMode)
        == AppLayoutMode::DynamicLine;
}

switchu::sidebar::StripSetup WiiUMenuApp::stripSetup() const {
    return {static_cast<switchu::sidebar::StripRow>(m_config.homeStripRow),
            static_cast<switchu::sidebar::StripAlign>(m_config.homeStripAlign),
            m_homeLayout.logicalW(), m_homeLayout.isPortrait(), m_config.homeOrientationButton,
            static_cast<int>(m_sidebar.leftButtons().size()),
            static_cast<int>(m_sidebar.rightButtons().size())};
}

void WiiUMenuApp::configureDynamicLineNavigation(bool animateSidebar) {
    const bool dynamicLine = m_appLayoutMode == AppLayoutMode::DynamicLine;
    const bool inFolder = (m_openFolderId != 0);
    // Hidden inside a folder, they stay in HOME's places: laid out for the
    // folder's view, they flew back in on the way out.
    m_sidebar.setDynamicLineLayout(homeSingleRow(), placeStrip(stripSetup()), animateSidebar);
    placeLayoutFlipButton();

    if (m_grid) {
        // Sidebars stay hidden in folders — never wire titles into them.
        std::vector<nxui::Widget*> leftTargets;
        std::vector<nxui::Widget*> rightTargets;
        if (!inFolder) {
            leftTargets.reserve(m_sidebar.leftButtons().size());
            rightTargets.reserve(m_sidebar.rightButtons().size());
            for (const auto& button : m_sidebar.leftButtons())
                leftTargets.push_back(button.get());
            for (const auto& button : m_sidebar.rightButtons())
                rightTargets.push_back(button.get());
        }
        m_grid->setGridSideTargets(std::move(leftTargets), std::move(rightTargets));
        // Titles UP → Change View (folders keep clock + flip; no sidebars).
        nxui::Widget* chromeUp = nullptr;
        if (m_layoutFlip && m_layoutFlip->isVisible())
            chromeUp = m_layoutFlip.get();
        else if (!inFolder && m_profileLock)
            chromeUp = m_profileLock.get();
        m_grid->setDynamicLineUpTarget(chromeUp);
        m_grid->setDynamicLineDownTarget(nullptr);
    }

    if (inFolder) {
        // Compact top chrome: clock + Change View (+ profile/battery). No
        // applet sidebars — DOWN from chrome always returns to folder titles.
        m_sidebar.setDynamicLineDownAction({});
        auto* flip = (m_layoutFlip && m_layoutFlip->isVisible())
            ? m_layoutFlip.get() : nullptr;
        auto* orient = (m_orientationBtn && m_orientationBtn->isVisible())
            ? m_orientationBtn.get() : nullptr;
        auto* lock = (m_profileLock && m_profileLock->isVisible())
            ? m_profileLock.get() : nullptr;
        auto* battery = (m_battery && m_battery->isVisible())
            ? m_battery.get() : nullptr;
        if (flip) {
            wireLayoutFlipNavigation();
            flip->setCustomNavigation(nxui::FocusDirection::LEFT,
                                      lock ? static_cast<nxui::Widget*>(lock)
                                           : static_cast<nxui::Widget*>(flip));
            flip->setCustomNavigation(nxui::FocusDirection::RIGHT,
                                      orient ? static_cast<nxui::Widget*>(orient)
                                             : (battery ? static_cast<nxui::Widget*>(battery)
                                                        : static_cast<nxui::Widget*>(flip)));
        }
        if (orient) {
            wireOrientationButtonNavigation();
            orient->setCustomNavigation(nxui::FocusDirection::LEFT,
                flip ? static_cast<nxui::Widget*>(flip)
                     : (lock ? static_cast<nxui::Widget*>(lock)
                             : static_cast<nxui::Widget*>(orient)));
            orient->setCustomNavigation(nxui::FocusDirection::RIGHT,
                battery ? static_cast<nxui::Widget*>(battery)
                        : static_cast<nxui::Widget*>(orient));
        }
        if (lock) {
            lock->setCustomNavigation(nxui::FocusDirection::LEFT, lock);
            lock->setCustomNavigation(nxui::FocusDirection::UP, lock);
            lock->setCustomNavigation(nxui::FocusDirection::RIGHT,
                                      flip ? static_cast<nxui::Widget*>(flip)
                                           : (orient ? static_cast<nxui::Widget*>(orient)
                                                     : (battery ? static_cast<nxui::Widget*>(battery)
                                                                : static_cast<nxui::Widget*>(lock))));
            lock->removeAction(static_cast<uint64_t>(nxui::Button::DDown));
            lock->removeAction(static_cast<uint64_t>(nxui::Button::LStickD));
            lock->removeAction(static_cast<uint64_t>(nxui::Button::RStickD));
            lock->addDirectionAction(nxui::FocusDirection::DOWN, [this]() {
                focusHomeGridFallback();
            });
        }
        if (battery) {
            battery->setCustomNavigation(nxui::FocusDirection::UP, battery);
            battery->setCustomNavigation(nxui::FocusDirection::RIGHT, battery);
            battery->setCustomNavigation(nxui::FocusDirection::LEFT,
                                         orient ? static_cast<nxui::Widget*>(orient)
                                                : (flip ? static_cast<nxui::Widget*>(flip)
                                                        : (lock ? static_cast<nxui::Widget*>(lock)
                                                                : static_cast<nxui::Widget*>(battery))));
            battery->removeAction(static_cast<uint64_t>(nxui::Button::DDown));
            battery->removeAction(static_cast<uint64_t>(nxui::Button::LStickD));
            battery->removeAction(static_cast<uint64_t>(nxui::Button::RStickD));
            battery->addDirectionAction(nxui::FocusDirection::DOWN, [this]() {
                focusHomeGridFallback();
            });
        }
        wireNetworkPillNavigation();
        return;
    }

    if (!dynamicLine) {
        m_sidebar.setDynamicLineDownAction({});
        wireProfileLockNavigation();
        return;
    }

    wireProfileLockNavigation();

    // Resolve the app when DOWN is pressed. A persistent raw pointer here can
    // outlive icons rebuilt by a move or catalogue refresh.
    m_sidebar.setDynamicLineDownAction([this]() {
        if (!m_grid || m_appLayoutMode != AppLayoutMode::DynamicLine ||
            m_navigator.route() != switchu::navigation::Route::Home)
            return;
        auto* target = m_grid->focusManager().current();
        if (target && isCurrentFocusableWidget(target))
            focusManager().setFocus(target);
    });
}

RowShape WiiUMenuApp::rowShapeForMode(AppLayoutMode mode) const {
    // Battery Saver / Frame Tap memory request: icons only — posters are the
    // big single-row GPU bite.
    return mode != AppLayoutMode::DynamicLine || frameTapArtSuppressed()
        ? RowShape::Square : m_config.rowShape;
}

bool WiiUMenuApp::frameTapHeadroomCoveredWithoutReclaim(std::uint32_t needMb) const {
    // FT asks on every HOME return, viewer or not. When free memory already
    // covers the request, dropping every card and the hero only blanked HOME
    // for ~2.5 s (108 MB free vs 42 MB asked): keep them and let the heap
    // shrink + ACK serve FT. A streaming viewer gets a wider margin, and the
    // kFtViewerReclaimFlag file brings its unconditional reclaim back.
    const bool viewer = m_frameTapStatus.viewerConnected();
    if (viewer && m_ftViewerReclaimForced)
        return false;
    std::uint64_t freeBytes = 0;
#ifdef NXUI_BACKEND_DEKO3D
    u64 total = 0, used = 0;
    if (R_SUCCEEDED(svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0)) &&
        R_SUCCEEDED(svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0)) &&
        total > used) {
        freeBytes = total - used;
    }
#endif
    const std::uint64_t marginBytes = (viewer ? 48ull : 32ull) * 1024ull * 1024ull;
    const std::uint64_t needBytes = static_cast<std::uint64_t>(needMb ? needMb : 42u)
                                  * 1024ull * 1024ull;
    if (freeBytes < needBytes + marginBytes)
        return false;
    DebugLog::log("[ft-light] NeedHeadroom %uMB covered by %lluKB free (viewer=%d): "
                  "keeping cards and art", needMb,
                  static_cast<unsigned long long>(freeBytes / 1024ull), viewer ? 1 : 0);
    return true;
}

bool WiiUMenuApp::frameTapArtSuppressed() const {
    // Battery Saver keeps the icon-only lite look on purpose.
    if (m_config.batterySaver)
        return true;
    // Frame Tap is mapping its capture memory after a hard reclaim: keep art
    // down until the browse radius comes back (remount grace or hold expiry).
    // A request served from free memory keeps the art (restored is set then).
    if (m_ftHeadroomHoldActive && !m_ftRemountBrowseRestored)
        return true;
    // Launch/resume reclaim holds focus-only until browse is restored.
    if (m_frameTapLightActive && m_iconStreamer.pageCacheRadiusCap() == 0)
        return true;
    return false;
}

void WiiUMenuApp::layoutPrefetchWindow(int& page, int& pageSize) const {
    page = 0;
    pageSize = 1;
    if (!m_grid)
        return;

    if (m_layoutTransition.kind == LayoutTransitionKind::PrefetchThenMorph) {
        // Still displaying the previous arrangement: prefetch the tiles that
        // will be visible after the morph lands.
        if (m_appLayoutMode == AppLayoutMode::DynamicLine) {
            // Going to single-row while still showing the grid page.
            pageSize = std::max(1, m_grid->iconsPerPage());
            page = m_grid->currentPage();
        } else {
            int cols = activeGridColumns();
            int rows = activeGridRows();
            if (m_openFolderId != 0)
                std::tie(cols, rows) = folderViewDimensions(m_openFolderId);
            pageSize = std::max(1, cols * rows);
            const int focus = std::max(0, m_grid->focusedGlobalIndex());
            page = focus / pageSize;
        }
        return;
    }

    if (m_appLayoutMode == AppLayoutMode::DynamicLine) {
        pageSize = 1;
        page = std::max(0, m_grid->focusedGlobalIndex());
    } else {
        pageSize = std::max(1, m_grid->iconsPerPage());
        page = m_grid->currentPage();
    }
}

void WiiUMenuApp::beginLayoutArtPrefetch() {
    if (!m_grid)
        return;

    // Only the focused title must be ready before the morph — neighbours can
    // lazy-load afterward. That keeps the wait to a single decode/upload.
    std::uint64_t focusId = m_layoutTransition.focusId;
    if (focusId == 0) {
        const int focus = m_grid->focusedGlobalIndex();
        const auto& icons = m_grid->allIcons();
        if (focus >= 0 && focus < static_cast<int>(icons.size())
            && icons[static_cast<std::size_t>(focus)])
            focusId = icons[static_cast<std::size_t>(focus)]->titleId();
        m_layoutTransition.focusId = focusId;
    }

    const bool preferPoster = preferSingleRowPosters();
    const bool hasPoster = focusId != 0 && SteamGridDbManager::hasPoster(focusId);
    std::error_code fitEc;
    const std::string fitCache = (focusId != 0)
        ? (SteamGridDbManager::posterPath(focusId) + ".fit320x480.rgba-cache")
        : std::string();
    const bool hasFitCache = !fitCache.empty()
        && std::filesystem::is_regular_file(fitCache, fitEc);
    auto morphSoon = [this]() { m_layoutTransition.commitNextFrame = true; };

    DebugLog::log("[layout-prefetch] begin focus=%016lX preferPoster=%d hasPoster=%d "
                  "fitCache=%d path=%s",
                  static_cast<unsigned long>(focusId), preferPoster ? 1 : 0,
                  hasPoster ? 1 : 0, hasFitCache ? 1 : 0,
                  fitCache.empty() ? "(none)" : fitCache.c_str());

    // No poster on disk for this title: nothing to wait for — morph now.
    if (preferPoster && focusId != 0 && !hasPoster) {
        DebugLog::log("[layout-prefetch] branch=morphSoon (no poster file)");
        morphSoon();
        return;
    }
    if (focusId == 0) {
        DebugLog::log("[layout-prefetch] branch=morphSoon (no focus)");
        morphSoon();
        return;
    }

    // Fit cache already on SD: kick a background warm but don't stall the morph.
    if (preferPoster && hasFitCache) {
        DebugLog::log("[layout-prefetch] branch=morphSoon (fit cache hit) + shadow warm");
        m_iconStreamer.startShadowPrefetch(
            rowShape(), {focusId},
            [this](uint64_t titleId) {
                return AppListLoader::loadIconData(titleId,
                                                    preferPosterIconData(titleId));
            });
        morphSoon();
        return;
    }

    DebugLog::log("[layout-prefetch] branch=waitShadow (decode/upload before morph)");
    m_iconStreamer.startShadowPrefetch(
        rowShape(), {focusId},
        [this](uint64_t titleId) {
            return AppListLoader::loadIconData(titleId,
                                                preferPosterIconData(titleId));
        });
}

void WiiUMenuApp::beginVisibleArtWait() {
    if (!m_grid)
        return;
    m_layoutTransition = {};
    m_layoutTransition.kind = LayoutTransitionKind::WaitForVisibleArt;
    m_layoutTransition.visualMode = m_grid->layoutMode();
    m_layoutTransition.focusId = 0;
    m_layoutTransition.editing = false;
    m_layoutTransition.elapsed = 0.f;
    m_iconStreamer.startBurst(kLayoutArtPrefetchTimeout);
    int page = 0, pageSize = 1;
    layoutPrefetchWindow(page, pageSize);
    m_iconStreamer.onPageChanged(page, pageSize, app().gpu(), app().renderer(),
                                 m_grid->allIcons());
}

bool WiiUMenuApp::tryCommitInPlaceLayoutMorph(std::uint64_t focused) {
    if (!m_grid || m_editMode)
        return false;
    // Entering single-row: drop empties/continuations and morph. Returning to
    // grid needs those slots recreated — fall through to a full rebuild.
    if (m_appLayoutMode != AppLayoutMode::DynamicLine)
        return false;

    const auto morphStepStarted = std::chrono::steady_clock::now();
    const auto morphStepMs = [&morphStepStarted]() {
        return static_cast<long>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - morphStepStarted).count());
    };

    // Compact the live grid model — avoid buildRootFolderModel / open-folder
    // rebuild (normalizeWidgetPlacements, covers, etc.) on the morph frame.
    // A sorted row that is not in the grid's order takes the full rebuild below.
    GridModel model = m_openFolderId == 0 ? homeRowModel(m_model)
                                          : compactDynamicLineEntries(m_model);

    const auto& prev = m_grid->allIcons();
    std::vector<std::shared_ptr<GlossyIcon>> icons;
    std::vector<std::uint64_t> titleIds;
    icons.reserve(static_cast<std::size_t>(model.count()));
    titleIds.reserve(static_cast<std::size_t>(model.count()));

    std::size_t pi = 0;
    for (int i = 0; i < model.count(); ++i) {
        const auto& entry = model.at(i);
        std::shared_ptr<GlossyIcon> match;
        while (pi < prev.size()) {
            const auto& cand = prev[pi++];
            if (!cand)
                continue;
            const auto kind = cand->entryKind();
            if (kind == GridEntryKind::Empty
                || kind == GridEntryKind::WidgetContinuation)
                continue;
            if (kind != entry.kind)
                return false;
            if ((entry.kind == GridEntryKind::Application
                 || entry.kind == GridEntryKind::Folder
                 || entry.kind == GridEntryKind::Widget)
                && cand->titleId() != entry.titleId)
                return false;
            match = cand;
            break;
        }
        if (!match)
            return false;
        icons.push_back(std::move(match));
        titleIds.push_back(entry.isApplication() ? entry.titleId : 0);
    }
    while (pi < prev.size()) {
        const auto& leftover = prev[pi++];
        if (leftover
            && leftover->entryKind() != GridEntryKind::Empty
            && leftover->entryKind() != GridEntryKind::WidgetContinuation)
            return false;
    }

    // Cover morph (~0.4s) + settle so hero/logo neighbour prefetch stays off
    // the first interactive beat after the transition.
    m_deferBackdropPreloadSec = 0.90f;

    if (m_steamGridDbBackdrop) {
        m_steamGridDbBackdrop->setLayoutMode(m_appLayoutMode);
        showFocusedSteamGridDbArtwork(false);
    }
    const long backdropMs = morphStepMs();

    m_model = std::move(model);

    const bool preferPoster = preferSingleRowPosters();
    m_iconStreamer.setIconDataLoader([this](uint64_t titleId) {
        return AppListLoader::loadIconData(titleId, preferPosterIconData(titleId));
    });
    m_iconStreamer.reconcileTitleIds(titleIds);
    // Soft art-kind flip; focused poster lands via installShadowPrefetch.
    // Do NOT startBurst / onPageChanged here — neighbours wait for morph end.
    m_iconStreamer.setArtShape(rowShape());
    const long streamerMs = morphStepMs();

    m_grid->setRowShape(rowShape());
    for (const auto& icon : icons) {
        if (!icon)
            continue;
        // In-place morph reuses grid tiles — drop wide/tall spans / dedicated
        // faces so single-row shows poster (or icon), never grid card art.
        if (icon->entryKind() == GridEntryKind::Application
            || icon->entryKind() == GridEntryKind::Widget) {
            icon->setGridSpan(1, 1);
            icon->setWideGameTextures(nullptr, nullptr);
            icon->setTallGamePoster(nullptr);
        }
        bool posterTile = false;
        if (preferPoster && icon->titleId() != 0) {
            if (icon->entryKind() == GridEntryKind::Folder
                || icon->entryKind() == GridEntryKind::Widget)
                posterTile = true;
            else if (icon->entryKind() == GridEntryKind::Application)
                posterTile = SteamGridDbManager::hasPoster(icon->titleId());
        }
        icon->setPosterFrame(posterTile);
    }
    const long posterLoopMs = morphStepMs();

    int columns = activeGridColumns();
    int rows = activeGridRows();
    if (m_openFolderId != 0)
        std::tie(columns, rows) = folderViewDimensions(m_openFolderId);
    auto metrics = computeGridLayoutMetrics(columns, rows);
    if (m_openFolderId != 0) {
        metrics.cellW *= 0.92f;
        metrics.cellH *= 0.92f;
        metrics.padX *= 0.92f;
        metrics.padY *= 0.92f;
    }

    m_grid->setEdgePaging(false);
    m_grid->setLayoutMode(AppLayoutMode::DynamicLine, true);
    const long layoutModeMs = morphStepMs();
    m_grid->setRect(homeGridRect());
    m_grid->setup(std::move(icons), columns, rows, metrics.cellW, metrics.cellH,
                  metrics.padX, metrics.padY);
    const long setupMs = morphStepMs();
    DebugLog::log("[layout-prefetch] build detail streamer=%ldms posterLoop=%ldms "
                  "layoutMode=%ldms gridSetup=%ldms",
                  streamerMs - backdropMs, posterLoopMs - streamerMs,
                  layoutModeMs - posterLoopMs, setupMs - layoutModeMs);

    // Focus first so nearby folder covers match the visible carousel window.
    // While the Change View button holds focus, stay on it instead.
    if (!keepLayoutFlipFocus()) {
        if (focused != 0) {
            focusTitle(focused, m_openFolderId != 0);
        } else if (auto* first = m_grid->focusManager().current()) {
            focusManager().setFocus(first);
        }
    }

    // Nearby folder peeks/covers on the morph frame (full 2×3, not a single
    // cover placeholder). Far folders catch up after morph. Prefer GPU-resident
    // member icons (borrowed); promote to owned peeks during the morph.
    // Cold art is deliberately not loaded here: a neighbourhood sweep meant up
    // to nine folder reads/decodes/uploads inside the commit frame (150-300 ms
    // freezes at the start of the morph in the field logs). The post-morph
    // outward fill attaches them one folder per frame instead.
    constexpr int kFolderCoverWarmRadius = 4;
    // The art kind flips on this path, so every tile is up for re-evaluation.
    m_folderCoverFillDone.clear();
    applyFolderCoversToIcons(m_grid->focusedGlobalIndex(), kFolderCoverWarmRadius,
                             /*allowColdLoad=*/false);
    m_pendingFolderCoverSkipRadius = 0;
    const long coversMs = morphStepMs();
    DebugLog::log("[layout-prefetch] folder peeks borrowed=%u owned=%u",
                  static_cast<unsigned>(m_folderPeekBorrowed.size()),
                  static_cast<unsigned>(m_folderPeekCache.size()));

    m_iconStreamer.installShadowPrefetch(m_grid->allIcons());
    // Keep neighbour poster decodes running through the morph (fit RAM hits are
    // cheap). Cancelling here only forced a cold re-schedule when the morph ended.
    m_pendingNeighborArtBurst = true;
    const long shadowMs = morphStepMs();

    // In-place morph skips completeDisplayModelApply, which normally retargets
    // the folder glass + title to the single-row band. Without this the large
    // multi-row plate from grid mode sticks around.
    if (m_openFolderId != 0) {
        const nxui::Rect panel = folderPanelRect();
        if (m_folderZoom) m_folderZoom->retarget(panel);
        placeFolderHeader(panel);
    }

    syncSteamGridDbLogoArea();
    configureDynamicLineNavigation();
    syncPageIndicator();
    updateCursor();
    updateHeroAwareChrome(true);
    // Step timings so a remaining stall on this frame is attributable instead
    // of guessed at.
    DebugLog::log("[layout-prefetch] morph steps backdrop=%ldms build=%ldms "
                  "covers=%ldms art=%ldms chrome=%ldms",
                  backdropMs, setupMs - backdropMs, coversMs - setupMs,
                  shadowMs - coversMs, morphStepMs() - shadowMs);
    return true;
}

void WiiUMenuApp::commitPendingLayoutVisuals() {
    if (!m_grid)
        return;

    const std::uint64_t focused = m_layoutTransition.focusId;
    const bool editing = m_layoutTransition.editing;
    const float waitedSec = m_layoutTransition.elapsed;
    const bool armed = m_layoutTransition.commitNextFrame;
    const bool shadowReady = m_iconStreamer.shadowPrefetchReady();
    m_layoutTransition = {};

    DebugLog::log("[layout-prefetch] commit start focus=%016lX waited=%.0fms "
                  "armed=%d shadowReady=%d",
                  static_cast<unsigned long>(focused), waitedSec * 1000.f,
                  armed ? 1 : 0, shadowReady ? 1 : 0);

    const auto commitStarted = std::chrono::steady_clock::now();

    if (!editing && tryCommitInPlaceLayoutMorph(focused)) {
        const auto commitMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - commitStarted).count();
        DebugLog::log("[layout-prefetch] commit done inplace=%ldms",
                      static_cast<long>(commitMs));
        // Focus restore waits until morph settles (see update loop).
        return;
    }

    // Brighten hero/logo before the rebuild hitch so the first post-freeze
    // frame already has single-row backdrop (reuse cached GPU art — no reload).
    m_deferBackdropPreloadSec = 0.90f;
    const auto preStarted = std::chrono::steady_clock::now();
    if (m_steamGridDbBackdrop) {
        m_steamGridDbBackdrop->setLayoutMode(m_appLayoutMode);
        showFocusedSteamGridDbArtwork(false);
    }
    const auto backdropMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - preStarted).count();

    if (editing)
        detachEditSourceIcon();
    const auto rebuildStarted = std::chrono::steady_clock::now();
    const auto preRebuildMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        rebuildStarted - commitStarted).count();
    if (m_openFolderId == 0) {
        applyDisplayModel(buildRootFolderModel(), focused, false, {}, false, true);
    } else {
        applyDisplayModel(buildOpenFolderModel(m_openFolderId), focused,
                          false, {}, true, true);
    }
    const auto rebuildMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - rebuildStarted).count();
    // Attach the focused title's prefetched art; everything else streams in.
    m_iconStreamer.installShadowPrefetch(m_grid->allIcons());
    // Entering single-row: keep neighbour poster decodes so ±2 can land with
    // the morph instead of popping blanks. Grid still cancels extras.
    if (m_appLayoutMode != AppLayoutMode::DynamicLine)
        m_iconStreamer.cancelPendingExcept(focused);
    if (editing)
        reattachEditSourceIcon();

    // Neighbours stream in after the morph finishes so the focused tile is
    // the only art swap that lands with the transition.
    m_pendingNeighborArtBurst = true;
    // Single-row: burst the visible ±2 window immediately to cut poster pop-in.
    if (m_appLayoutMode == AppLayoutMode::DynamicLine)
        m_iconStreamer.startBurst(0.85f);

    syncSteamGridDbLogoArea();
    configureDynamicLineNavigation();
    syncPageIndicator();
    updateCursor();

    const auto commitMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - commitStarted).count();
    DebugLog::log("[layout-prefetch] commit done rebuild=%ldms pre=%ldms(backdrop=%ldms) total=%ldms",
                  static_cast<long>(rebuildMs), static_cast<long>(preRebuildMs),
                  static_cast<long>(backdropMs), static_cast<long>(commitMs));
    // Rebuild morph still in flight — restore after it settles.
}

void WiiUMenuApp::updateLayoutTransition(float dt) {
    if (m_layoutTransition.kind == LayoutTransitionKind::Idle)
        return;
    if (!m_grid) {
        m_iconStreamer.cancelShadowPrefetch();
        m_layoutTransition = {};
        return;
    }

    m_layoutTransition.elapsed += dt;

    if (m_layoutTransition.kind == LayoutTransitionKind::PrefetchThenMorph) {
        // Prefetch GPU work runs in onAfterPresent so HOME can paint first.
        const bool armed = m_layoutTransition.commitNextFrame;
        const bool shadowReady = m_iconStreamer.shadowPrefetchReady();
        const bool ready = armed || shadowReady;
        const bool timedOut = m_layoutTransition.elapsed >= kLayoutArtPrefetchTimeout;
        if (!ready && !timedOut)
            return;

        DebugLog::log("[layout-prefetch] releasing wait=%.0fms reason=%s "
                      "armed=%d shadowReady=%d",
                      m_layoutTransition.elapsed * 1000.f,
                      timedOut && !ready ? "timeout"
                          : (armed ? "armed" : "shadowReady"),
                      armed ? 1 : 0, shadowReady ? 1 : 0);

        commitPendingLayoutVisuals();
        return;
    }

    int page = 0, pageSize = 1;
    layoutPrefetchWindow(page, pageSize);
    m_iconStreamer.onPageChanged(page, pageSize, app().gpu(), app().renderer(),
                                 m_grid->allIcons());
    const bool ready = !m_iconStreamer.needsVisibleLoads(page, pageSize);
    const bool timedOut = m_layoutTransition.elapsed >= kLayoutArtPrefetchTimeout;
    if (!ready && !timedOut)
        return;
    m_layoutTransition = {};
}

void WiiUMenuApp::setAppLayoutMode(AppLayoutMode mode) {
    if (m_layoutTransition.kind != LayoutTransitionKind::Idle)
        return;
    if (m_appLayoutMode == mode && m_grid && m_grid->layoutMode() == mode)
        return;

    const bool artWillChange = rowShapeForMode(mode) != m_iconStreamer.artShape();
    std::uint64_t focused = 0;
    if (m_grid) {
        if (auto* current = m_grid->focusManager().current();
            current && current->tag() == "glossy_icon")
            focused = static_cast<GlossyIcon*>(current)->titleId();
    }
    const bool editing = m_editMode;

    DebugLog::log("[layout-prefetch] toggle from=%d to=%d artWillChange=%d "
                  "streamerShape=%d destShape=%d focus=%016lX",
                  static_cast<int>(m_appLayoutMode), static_cast<int>(mode),
                  artWillChange ? 1 : 0,
                  static_cast<int>(m_iconStreamer.artShape()),
                  static_cast<int>(rowShapeForMode(mode)),
                  static_cast<unsigned long>(focused));

    m_appLayoutMode = mode;
    syncLayoutFlipState();
    m_iconStreamer.setCarouselWarmFloor(mode == AppLayoutMode::DynamicLine);
    // Inside a folder, layout flips are session-only — HOME stays locked to
    // whatever view was active when the folder opened (config.appLayoutMode).
    if (m_openFolderId == 0) {
        m_config.appLayoutMode = mode;
        queueConfigSave();
    }

    m_audio.playSfx(Sfx::ThemeToggle);
    auto& i18n = nxui::I18n::instance();
    const std::string announcement = (m_appLayoutMode == AppLayoutMode::DynamicLine)
        ? i18n.tr("accessibility.layout.dynamic_line", "Dynamic line mode")
        : i18n.tr("accessibility.layout.grid", "Grid mode");
    m_accessibility.announce(announcement, true, true);

    // Prefetch destination art while the CURRENT grid (and its hero) stay
    // on-screen. Backdrop/hero flip happens in commit; enter-single-row tries
    // an in-place morph (reuse icons) before falling back to a rebuild.
    if (m_grid && artWillChange) {
        DebugLog::log("[layout-prefetch] path=PrefetchThenMorph");
        m_layoutTransition.kind = LayoutTransitionKind::PrefetchThenMorph;
        m_layoutTransition.visualMode = m_grid->layoutMode();
        m_layoutTransition.focusId = focused;
        m_layoutTransition.editing = editing;
        m_layoutTransition.elapsed = 0.f;
        m_layoutTransition.commitNextFrame = false;
        beginLayoutArtPrefetch();
        return;
    }

    DebugLog::log("[layout-prefetch] path=immediate (no art-kind change)");
    if (m_steamGridDbBackdrop) {
        m_steamGridDbBackdrop->setLayoutMode(m_appLayoutMode);
        showFocusedSteamGridDbArtwork(true);
    }

    if (m_grid) {
        if (editing)
            detachEditSourceIcon();
        if (m_openFolderId == 0) {
            applyDisplayModel(buildRootFolderModel(), focused, false, {}, false, true);
        } else {
            applyDisplayModel(buildOpenFolderModel(m_openFolderId), focused,
                              false, {}, true, true);
        }
        if (editing)
            reattachEditSourceIcon();
        syncSteamGridDbLogoArea();
    }
    configureDynamicLineNavigation();
    syncPageIndicator();
    updateCursor();
    restoreLayoutFlipFocusIfNeeded();
}

bool WiiUMenuApp::preferPosterIconData(std::uint64_t titleId) const {
    if (titleId == 0)
        return false;
    // Grid 2x3 / legacy 1x2 use dedicated 400x600 game-artwork posters (same
    // treatment as 4x2 hero). IconStreamer keeps a cheap icon as interim
    // fallback — never the shared 320x480 single-row fit budget.
    if (m_appLayoutMode == AppLayoutMode::Grid) {
        const auto size = gameGridSize(titleId, AppLayoutMode::Grid);
        if (switchu::widgets::isTallPosterGameTile(size))
            return false;
    }
    return preferSingleRowPosters();
}

std::uint64_t WiiUMenuApp::resolveFolderCoverTitleId(
    const switchu::folders::Folder& folder, bool preferPoster) const {
    const std::uint64_t pseudo = folderTitleId(folder.id);
    if (preferPoster && SteamGridDbManager::hasPoster(pseudo))
        return pseudo;
    if (SteamGridDbManager::hasGridSquare(pseudo)
        || SteamGridDbManager::hasIcon(pseudo))
        return pseudo;
    return switchu::folders::firstCoverTitleId(folder);
}

void WiiUMenuApp::syncSingleRowPosterPresentation(bool forceReloadIcons) {
    const bool preferPoster = preferSingleRowPosters();
    // Poster ↔ squares follows Settings; Change View is grid ↔ single-row only.
    syncLayoutFlipState();

    m_iconStreamer.setIconDataLoader([this](uint64_t titleId) {
        return AppListLoader::loadIconData(titleId, preferPosterIconData(titleId));
    });
    // Soft art-kind flip: keep current textures on screen and swap in the
    // correct kind as decodes finish (no blank flash).
    const bool artKindChanged = m_iconStreamer.setArtShape(rowShape());

    if (!m_grid)
        return;

    const RowShape shapeBefore = m_grid->rowShape();
    m_grid->setRowShape(rowShape());

    // Apps: tall only when they have poster art. Folders + widgets: always
    // tall in poster mode so they match neighbouring title posters.
    for (const auto& icon : m_grid->allIcons()) {
        if (!icon) continue;
        bool posterTile = false;
        if (preferPoster && icon->titleId() != 0) {
            if (icon->entryKind() == GridEntryKind::Folder
                || icon->entryKind() == GridEntryKind::Widget)
                posterTile = true;
            else if (icon->entryKind() == GridEntryKind::Application)
                posterTile = SteamGridDbManager::hasPoster(icon->titleId());
        }
        icon->setPosterFrame(posterTile);
    }
    m_grid->invalidateLineLayout();

    if (artKindChanged || rowShape() != shapeBefore) {
        m_folderCoverCache.clear();
        m_folderPeekBorrowed.clear();
        m_folderPeekCompositeCache.clear();
        for (auto& pending : m_pendingFolderPeekComposites) {
            if (pending.state)
                pending.state->cancelled.store(true);
        }
        m_pendingFolderPeekComposites.clear();
        m_folderPeekCompositeBakeQueued.clear();
        m_folderCoverFillDone.clear();
        m_lastFolderPeekWarmFocus = -1;
    }
    // Single-row: same soft-landing as slim morph — warm nearby folder peeks,
    // spread the rest across frames. Full sync here was the HOME-return hitch
    // (~1s+ decoding every folder stack before input).
    if (preferPoster && m_appLayoutMode == AppLayoutMode::DynamicLine) {
        // Only defer while leave-splash still covers HOME. Sticky
        // m_fastReturnRequested alone used to skip warm after closing a
        // folder mid-session → blank folder albums until focus moved.
        if (m_fastReturnRequested && leaveSplashActive()) {
            // Applet return / cold boot: zero sync peeks on the critical path.
            // Splash keeps covering HOME; fill starts at handoff / on focus.
            m_pendingFolderCoverFill = false;
            m_armFolderCoverFillAfterSplash = true;
            m_pendingFolderCoverSkipRadius = -1;
            m_folderCoverFillDone.clear();
            m_lastFolderPeekWarmFocus = -1;
        } else {
            // Cached art only: anything else would put folder reads/decodes in
            // the view-toggle frame (the same hitch the morph path avoids).
            // Uncached tiles stay queued for the one-folder-per-frame fill.
            constexpr int kFolderCoverWarmRadius = 4;
            applyFolderCoversToIcons(m_grid->focusedGlobalIndex(),
                                     kFolderCoverWarmRadius,
                                     /*allowColdLoad=*/false);
            m_pendingFolderCoverFill = true;
            m_pendingFolderCoverNext = 0;
            m_pendingFolderCoverSkipRadius = 0;
        }
    } else {
        applyFolderCoversToIcons(-1, -1, /*allowColdLoad=*/false);
        // Cold art deferred from the sweep above arrives one folder per frame,
        // outward from the focus.
        m_pendingFolderCoverFill = true;
        m_pendingFolderCoverNext = 0;
        m_pendingFolderCoverSkipRadius = 0;
    }

    if (m_openFolderId != 0 && (artKindChanged || rowShape() != shapeBefore)) {
        const nxui::Rect panel = folderPanelRect();
        if (m_folderZoom) m_folderZoom->retarget(panel);
        placeFolderHeader(panel);
    }

    // Applet return: skip the poster burst here — it was the remaining HOME
    // hitch (same pattern as the old morph). Deferred uploads + post-splash
    // fill warm the focused tile and neighbours gently.
    if ((artKindChanged || forceReloadIcons) && !m_fastReturnRequested) {
        int page = 0, pageSize = 1;
        if (m_appLayoutMode == AppLayoutMode::DynamicLine) {
            page = std::max(0, m_grid->focusedGlobalIndex());
            pageSize = 1;
        } else {
            page = m_grid->currentPage();
            pageSize = std::max(1, m_grid->iconsPerPage());
        }
        if (artKindChanged) {
            m_iconStreamer.startBurst(0.85f);
            m_iconStreamer.onPageChanged(page, pageSize, app().gpu(), app().renderer(),
                                         m_grid->allIcons());
        } else {
            m_iconStreamer.forceReload(page, pageSize, app().gpu(), app().renderer(),
                                       m_grid->allIcons());
        }
    }
}

void WiiUMenuApp::applyFolderDefaultViewOnOpen() {
    // 0 = Auto (keep current HOME layout), 1 = Grid, 2 = Single-row.
    AppLayoutMode desired = m_appLayoutMode;
    switch (std::clamp(m_config.folderDefaultView, 0, 2)) {
        case 1: desired = AppLayoutMode::Grid; break;
        case 2: desired = AppLayoutMode::DynamicLine; break;
        default: return;
    }
    if (desired == m_appLayoutMode)
        return;
    // Temporary for this folder session — HOME stays in config.appLayoutMode.
    m_appLayoutMode = desired;
    syncLayoutFlipState();
    if (m_steamGridDbBackdrop)
        m_steamGridDbBackdrop->setLayoutMode(m_appLayoutMode);
}

void WiiUMenuApp::restoreHomeLayoutAfterFolder() {
    // Always return to the view that was active when the folder opened
    // (locked in config while in-folder flips stay local).
    if (m_appLayoutMode == m_config.appLayoutMode)
        return;
    m_appLayoutMode = m_config.appLayoutMode;
    syncLayoutFlipState();
    if (m_steamGridDbBackdrop)
        m_steamGridDbBackdrop->setLayoutMode(m_appLayoutMode);
}

void WiiUMenuApp::openCapturedFolder() {
    const auto* folder = m_folderStore.find(m_requestedFolderId);
    if (!folder) return;
    m_openFolderId = m_requestedFolderId;
    m_requestedFolderId = 0;
    m_folderCaptureReady = false;
    const bool refocus = (m_folderOpenFocusTitleId != 0);
    // Keep clock + Change View (and the rest of the top HUD) so view can be
    // flipped by touch/controller inside folders. Applet sidebars stay hidden.
    if (m_topHud) m_topHud->setVisible(true);
    placeLayoutFlipButton();
    if (m_leftSidebar) m_leftSidebar->setVisible(false);
    if (m_rightSidebar) m_rightSidebar->setVisible(false);
    if (m_pageIndicator)
        m_pageIndicator->setActiveColor(switchu::folders::colorForIndex(folder->colorIndex));
    if (m_folderHeaderLabel) {
        m_folderHeaderLabel->setText(folder->name);
        m_folderHeaderLabel->setTextColor(m_homeChrome.textPrimary);
    }
    applyFolderDefaultViewOnOpen();
    syncHeroBackdropPresentation();
    m_grid->setRect(homeGridRect());
    // Don't inherit the root page number into the folder grid. Resume the page
    // the user was last on in this folder (leave-splash title refocus wins).
    const bool resumeFolderPage = !refocus
        && m_folderResumePageId == m_openFolderId
        && m_folderResumePage > 0
        && m_appLayoutMode == AppLayoutMode::Grid;
    m_grid->setPage(0);
    const bool zoom = !refocus && m_folderZoom && m_folderZoomOriginRect.width > 0.f;
    // A folder opened mid-move may reflow the root grid underneath it, so the
    // tile it grew from is no longer a safe target to fly back into.
    m_folderOriginStale = m_editMode;
    if (m_folderBackdrop)
        m_folderBackdrop->show(refocus, m_folderZoomOriginRect, FolderZoom::kOpenDur);
    IconAppearOptions appear;
    if (zoom) {
        appear.baseDelay = kFolderZoomCascadeDelay;
        appear.stagger   = kFolderZoomCascadeStagger;
        appear.fromTile  = true;
        appear.origin    = m_folderZoomOriginRect;
    }
    // FocusManager::setGrid preserves the previous row/col, so opening a folder
    // without an explicit title would land on whatever cell matched the folder
    // tile's home placement. Default to the first title (top-left reading order).
    std::uint64_t openFocus = m_folderOpenFocusTitleId;
    if (openFocus == 0) {
        for (std::uint64_t titleId : folder->titleIds) {
            if (titleId != 0) {
                openFocus = titleId;
                break;
            }
        }
    }
    applyDisplayModel(buildOpenFolderModel(m_openFolderId), openFocus,
                      zoom, appear, true);
    m_folderOpenFocusTitleId = 0;
    // Wire titles UP to Change View; sidebars stay unwired while open.
    configureDynamicLineNavigation();
    // Single-row mode scrolls by index instead of paging, so a freshly opened
    // folder must be pinned to its first item explicitly — otherwise the
    // carousel keeps the offset it had on the root grid.
    if (!refocus && m_appLayoutMode == AppLayoutMode::DynamicLine && m_grid) {
        const auto& icons = m_grid->allIcons();
        for (int i = 0; i < static_cast<int>(icons.size()); ++i) {
            if (icons[static_cast<std::size_t>(i)]
                && icons[static_cast<std::size_t>(i)]->isFocusable()) {
                m_grid->focusGlobalIndex(i, true);
                break;
            }
        }
        if (auto* cur = m_grid->focusManager().current())
            focusManager().setFocus(cur);
        updateCursor();
    }
    // The panel is sized from the laid-out folder grid, so place it afterwards.
    if (m_folderZoom) {
        const nxui::Color tint = switchu::folders::colorForIndex(folder->colorIndex);
        if (zoom) {
            m_folderZoom->open(m_folderZoomOriginRect, folderPanelRect(), tint,
                               [this]() { snapCursorToFocus(); });
            if (m_cursor) m_cursor->setVisible(false);
        } else {
            m_folderZoom->showStatic(folderPanelRect(), tint);
            // Leave-restore / refocus: Teleport onto the title (never Translate
            // from the HOME folder tile under the splash).
            beginForcedCursorTeleport();
            snapCursorToFocus();
        }
    }
    // Folder leave-restore can finish after enterLockView. Keep the open-folder
    // tile as unlock return, but put focus back on Lock so the blue ring is not
    // parked on a title that shows through a settled (no-hero) Lock plane.
    if (m_lockViewActive && m_lockScreen && !m_lockScreen->isUnlocking()) {
        if (auto* cur = focusManager().current();
            cur && cur->tag() == "glossy_icon") {
            m_lockReturnFocus = cur;
            m_lockReturnTitleId = static_cast<GlossyIcon*>(cur)->titleId();
        }
        focusManager().setFocus(m_lockScreen.get());
        if (m_cursor)
            m_cursor->setVisible(false);
        endForcedCursorTeleport();
    }
    // The title lands just after the panel has reached its top edge.
    // Portrait single-row hides the folder title (placeFolderHeader no-ops it).
    placeFolderHeader(folderPanelRect());
    const bool hideFolderTitle = m_appLayoutMode == AppLayoutMode::DynamicLine
        && m_homeLayout.isPortrait();
    if (hideFolderTitle) {
        m_folderHeaderAnim.setImmediate(0.f);
    } else if (zoom) {
        m_folderHeaderAnim.setImmediate(0.f);
        m_folderHeaderAnim.set(1.f, 0.30f, nxui::Easing::outCubic, 0.16f);
    } else {
        m_folderHeaderAnim.setImmediate(1.f);
    }
    syncFolderHeader();
    // applyDisplayModel may have focused a page-0 title; put the user back on
    // the page they left, then make that page's tiles visible (appear ran on 0).
    if (resumeFolderPage && m_grid) {
        m_grid->setPage(m_folderResumePage);
        for (GlossyIcon* icon : m_grid->pageIcons()) {
            if (icon)
                icon->forceVisible();
        }
        if (!m_editMode) {
            const int perPage = std::max(1, m_grid->iconsPerPage());
            const int pageStart = m_grid->currentPage() * perPage;
            const int pageEnd = std::min(pageStart + perPage,
                                        static_cast<int>(m_grid->allIcons().size()));
            for (int i = pageStart; i < pageEnd; ++i) {
                auto& icon = m_grid->allIcons()[static_cast<std::size_t>(i)];
                if (icon && icon->isFocusable() && m_grid->focusGlobalIndex(i, true)) {
                    if (auto* cur = m_grid->focusManager().current())
                        focusManager().setFocus(cur);
                    break;
                }
            }
            updateCursor();
        }
    }
    syncPageIndicator();
    if (m_editMode) {
        // Prefer empty on the resumed/current page only — never jump to a
        // later blank page just because the visible page is full.
        syncEditPlacementAfterModelChange(true);
        reattachEditSourceIcon();
    }
    if (!refocus)
        m_audio.playSfx(Sfx::ModalShow);
}

void WiiUMenuApp::refreshOpenFolderChrome() {
    if (m_openFolderId == 0)
        return;
    // Never retarget FolderZoom mid-close: showStatic() drops the close
    // onDone callback, which leaves m_folderClosing stuck (empty folder +
    // soft-lock until a non-animated Home close). Leave-splash handoff can
    // call here right as the user presses B.
    if (m_folderClosing) {
        DebugLog::log("[folders] chrome refresh skipped — close in progress id=%u",
                      m_openFolderId);
        return;
    }
    const auto* folder = m_folderStore.find(m_openFolderId);
    if (!folder)
        return;

    // Leave-restore can open the folder before the grid has its final content
    // rect. Re-anchor the glass panel + title pill once HOME is interactive so
    // the folder name does not stay missing / off-screen.
    const nxui::Rect panel = folderPanelRect();
    if (m_folderZoom) {
        const nxui::Color tint = switchu::folders::colorForIndex(folder->colorIndex);
        m_folderZoom->showStatic(panel, tint);
    }
    if (m_folderHeaderLabel) {
        m_folderHeaderLabel->setText(folder->name);
        m_folderHeaderLabel->setTextColor(m_homeChrome.textPrimary);
    }
    placeFolderHeader(panel);
    if (!(m_appLayoutMode == AppLayoutMode::DynamicLine && m_homeLayout.isPortrait()))
        m_folderHeaderAnim.setImmediate(1.f);
    syncFolderHeader();
    DebugLog::log("[folders] chrome refreshed id=%u name=%s headerY=%.0f",
                  m_openFolderId, folder->name.c_str(), m_folderHeaderRest.y);
}

nxui::Rect WiiUMenuApp::folderPanelRect() const {
    if (!m_grid)
        return kFolderGridRect;

    // Single-row mode has no page-sized grid to wrap: contentRect() would be
    // the whole screen band (huge). Hug the carousel instead, using the same
    // geometry as IconGrid::dynamicIconRect so the plate tracks the row.
    if (m_appLayoutMode == AppLayoutMode::DynamicLine) {
        // Tiles: hug live focused height so the plate lines up with the row.
        // Posters: keep the shorter 150×1.36 plate — tall covers rise outside
        // it so more hero shows through the frosted glass.
        const nxui::Rect grid = m_grid->rect();
        const float centerY = m_grid->lineShelfCenterY();
        constexpr float padY = 16.f;
        const float focusH = preferSingleRowPosters()
            ? (150.f * 1.36f)
            : m_grid->lineFocusedTileHeight();
        const float top = centerY - focusH * 0.5f - padY;
        const float bottom = centerY + focusH * 0.5f + padY;
        const float x = grid.x + 48.f;
        const float w = std::max(1.f, grid.width - 96.f);
        return {x, top, w, bottom - top};
    }

    const nxui::Rect content = m_grid->contentRect();
    // Tighten the vertical margin (evenly) when the tallest folder grid would
    // push the panel into the title pill.
    const float padY = std::clamp(kFolderPanelMaxBottom - content.bottom(),
                                  4.f, kFolderPanelPadY);
    return {content.x - kFolderPanelPadX, content.y - padY,
            content.width + kFolderPanelPadX * 2.f, content.height + padY * 2.f};
}

void WiiUMenuApp::placeFolderHeader(const nxui::Rect& panel) {
    // Single-row + posters: hide the title so it cannot sit on tall covers.
    // Portrait single-row: also hide — it fights the carousel / logo band.
    if (m_appLayoutMode == AppLayoutMode::DynamicLine
        && (m_homeLayout.isPortrait() || preferSingleRowPosters())) {
        m_folderHeaderAnim.setImmediate(0.f);
        syncFolderHeader();
        syncSteamGridDbLogoArea();
        return;
    }

    // Anchored to the panel rather than the screen, so the largest folder
    // grid pushes the title up instead of sliding the panel under it.
    // Keep below the top HUD clock band when chrome is visible.
    const float minY = (m_topHud && m_topHud->isVisible()) ? 88.f : kFolderHeaderMinY;
    m_folderHeaderRest.y = std::max(minY,
        panel.y - kFolderHeaderGap - m_folderHeaderRest.height);
    // Single-row: left so it does not cover clock / Change View / a Poster.
    // Grid: centered title under the clock band.
    if (m_appLayoutMode == AppLayoutMode::DynamicLine) {
        m_folderHeaderRest.x = panel.x + 12.f;
        m_folderHeaderRest.width = 300.f;
    } else {
        const float canvasW = m_homeLayout.logicalW();
        m_folderHeaderRest.width = std::min(460.f, canvasW - 48.f);
        m_folderHeaderRest.x = (canvasW - m_folderHeaderRest.width) * 0.5f;
    }
    m_folderHeaderRest.y = std::max(
        minY, panel.y - kFolderHeaderGap - m_folderHeaderRest.height);
    syncFolderHeader();
    syncSteamGridDbLogoArea();
}

void WiiUMenuApp::syncSteamGridDbLogoArea() {
    if (!m_steamGridDbBackdrop)
        return;
    const bool logosOn = m_config.steamGridDbEnabled
        && m_config.steamGridDbShowLogoInDynamicLine;
    m_steamGridDbBackdrop->setShowLogo(logosOn);
    // Single-row (HOME + folders): center tiles when logos are off.
    if (m_grid)
        m_grid->setLineVerticallyCentered(!logosOn);
    // Below the panel's row (98..168) on HOME, unless it is in the top bar;
    // folders have no panel row.
    const bool stripRow = m_openFolderId == 0 && !placeStrip(stripSetup()).inBar;
    const nxui::Rect kCenteredLogo = stripRow ? nxui::Rect{370.f, 180.f, 540.f, 120.f}
                                              : nxui::Rect{370.f, 149.f, 540.f, 150.f};

    // Portrait single-row: top-centred logo under the applet strip (~2× the
    // landscape 150px band). With posters, clamp into the gap between the
    // strip and the focused tile so the logo isn't covered.
    if (m_homeLayout.isPortrait()
        && presentationLayoutMode() == AppLayoutMode::DynamicLine) {
        const float canvasW = m_homeLayout.logicalW();
        constexpr float kEdge = 28.f;
        constexpr float kGap = 12.f;
        constexpr float kLogoH2x = 300.f; // 2× the 150 landscape band
        const float logoW = std::max(80.f, canvasW - kEdge * 2.f);
        const float logoY = m_homeLayout.portraitSingleRowStripBottomY() + kGap;
        float logoH = kLogoH2x;
        if (m_grid) {
            const int focusIdx = m_grid->focusedGlobalIndex();
            const auto& icons = m_grid->allIcons();
            const bool posterFocus = focusIdx >= 0
                && focusIdx < static_cast<int>(icons.size())
                && icons[static_cast<std::size_t>(focusIdx)]
                && icons[static_cast<std::size_t>(focusIdx)]->usesPosterFrame();
            if (posterFocus) {
                nxui::Rect focus = m_grid->focusedDisplayRect();
                if (focus.height >= 8.f) {
                    const float maxH = focus.y - kGap - logoY;
                    logoH = std::max(48.f, std::min(kLogoH2x, maxH));
                }
            }
        }
        m_steamGridDbBackdrop->setLogoArea(
            {(canvasW - logoW) * 0.5f, logoY, logoW, logoH});
        return;
    }

    // Landscape single-row: left gutter only when the focused tile is a tall
    // poster. Square icons keep the original centred logo band.
    if (presentationLayoutMode() == AppLayoutMode::DynamicLine && m_grid) {
        const int focusIdx = m_grid->focusedGlobalIndex();
        const auto& icons = m_grid->allIcons();
        const bool posterFocus = focusIdx >= 0
            && focusIdx < static_cast<int>(icons.size())
            && icons[static_cast<std::size_t>(focusIdx)]
            && icons[static_cast<std::size_t>(focusIdx)]->usesPosterFrame();
        if (posterFocus) {
            nxui::Rect focus = m_grid->focusedDisplayRect();
            if (focus.width < 8.f || focus.height < 8.f)
                focus = {520.f, 200.f, 240.f, 360.f};
            constexpr float kGap = 18.f;
            constexpr float kEdge = 28.f;
            const float kHudTop = stripRow ? 180.f : 88.f;
            const float kQuadH = stripRow ? 160.f : 220.f; // top-left quadrant band
            const float left = kEdge;
            const float right = focus.x - kGap;
            m_steamGridDbBackdrop->setLogoArea(
                {left, kHudTop, std::max(40.f, right - left), kQuadH});
            return;
        }
    }
    m_steamGridDbBackdrop->setLogoArea(kCenteredLogo);
}

void WiiUMenuApp::syncFolderHeader() {
    if (!m_folderHeader || !m_folderHeaderLabel)
        return;
    const float t = std::clamp(m_folderHeaderAnim.value(), 0.f, 1.f);
    const bool shown = t > 0.005f || m_folderHeaderAnim.target() > 0.f;
    m_folderHeader->setVisible(shown);
    if (!shown)
        return;

    // Rises out of the panel's top edge while fading and growing in.
    const nxui::Rect& rest = m_folderHeaderRest;
    const float s = 0.92f + 0.08f * t;
    const float w = rest.width * s, h = rest.height * s;
    const nxui::Rect r{rest.x + (rest.width - w) * 0.5f,
                       rest.y + (rest.height - h) * 0.5f + (1.f - t) * kFolderHeaderSlide,
                       w, h};
    m_folderHeader->setRect(r);
    m_folderHeader->setOpacity(t);
    m_folderHeaderLabel->setRect({r.x + 18.f * s, r.y + 6.f * s,
                                  r.width - 36.f * s, r.height - 12.f * s});
    m_folderHeaderLabel->setOpacity(t);
}

void WiiUMenuApp::closeFolder(bool preserveEditMode, bool animated) {
    if (m_openFolderId == 0) return;
    // Outside-tap / B dismiss must not leave a pending Activate from the same
    // gesture (root A was historically armed via FocusManager on empty taps).
    cancelHomeChordShortcuts();
    const std::uint32_t oldId = m_openFolderId;
    const auto* old = m_folderStore.find(oldId);
    const nxui::Color tint = switchu::folders::colorForIndex(old ? old->colorIndex : 0);

    if (m_folderClosing) {
        // A second B/tap waits for the running close; anything else needs the
        // root grid back right now.
        if (animated) return;
        m_folderClosing = false;
        if (m_folderZoom) m_folderZoom->hide();
        m_folderHeaderAnim.setImmediate(0.f);
        finishCloseFolder(oldId, false);
        snapCursorToFocus();
        return;
    }

    DebugLog::log("[folders] close id=%u animated=%d", oldId, animated ? 1 : 0);

    // Clear in-folder SGDB art as soon as close begins so a quick open of
    // another folder never inherits the previous title's hero.
    if (m_steamGridDbBackdrop)
        m_steamGridDbBackdrop->showTitle(0, true);

    // The HOME snapshot stays up until finishCloseFolder puts the real icons
    // back; fading it during the fly-away left only the wallpaper.

    // Mirror of the open: the folder's icons fly back into its tile while the
    // panel shrinks into it, and only then is the root grid rebuilt. Skip the
    // fly-away in single-row — disappearing tall posters leaves HOME blank
    // while root art streams back in.
    if (animated && !preserveEditMode && !m_folderOriginStale && m_grid &&
        m_folderZoom && m_folderZoomOriginRect.width > 0.f &&
        m_appLayoutMode == AppLayoutMode::Grid) {
        m_folderClosing = true;
        m_folderHeaderAnim.set(0.f, 0.16f, nxui::Easing::inCubic);
        if (m_cursor) m_cursor->setVisible(false);
        IconAppearOptions back;
        back.stagger = kFolderCloseStagger;
        back.origin  = m_folderZoomOriginRect;
        m_grid->startDisappearAnimation(back, FolderZoom::kCloseDur - kFolderCloseStagger);
        m_folderZoom->close(m_folderZoomOriginRect, tint, [this, oldId]() {
            m_folderClosing = false;
            finishCloseFolder(oldId, false);
            snapCursorToFocus();
        });
        m_audio.playSfx(Sfx::ModalHide);
        return;
    }

    finishCloseFolder(oldId, preserveEditMode);
    if (m_folderZoom) {
        const nxui::Rect tile = folderTileRect(oldId);
        if (tile.width > 0.f) {
            m_folderZoomOriginRect = tile;
            if (m_cursor) m_cursor->setVisible(false);
            m_folderZoom->close(tile, tint, [this]() { snapCursorToFocus(); });
        } else {
            m_folderZoom->hide();
        }
    }
    m_audio.playSfx(Sfx::ModalHide);
}

void WiiUMenuApp::paceShelfAfterOverlayClose() {
    if (!preferSingleRowPosters())
        return;
    // Same hitch class as HOME return: folder / keyboard / SGDB leave dump
    // focus onto the poster shelf and used to schedule streamer + hero
    // neighbour I/O together. Tight radius + deferred/paced preload first.
    m_deferBackdropPreloadSec = std::max(m_deferBackdropPreloadSec, 2.0f);
    m_returnPreloadPaceSec = std::max(m_returnPreloadPaceSec, 4.0f);
    m_frameTapStatus.probe(0.f, 0.f);
    if (m_frameTapStatus.viewerConnected())
        m_iconStreamer.startSoftLanding(2.0f, 2, 0.f, kFrameTapLightBrowseRadius);
    else
        m_iconStreamer.startSoftLanding(2.0f, 2, 1.75f, 3);
    if (m_steamGridDbBackdrop)
        m_steamGridDbBackdrop->setPreloadMinInterval(0.45f);
}

void WiiUMenuApp::finishCloseFolder(std::uint32_t oldId, bool preserveEditMode) {
    // Remember which page they were on so reopen (incl. mid-move) lands there
    // instead of always page 0 — or worse, prefer-empty yanking to a blank page.
    if (m_grid && oldId != 0) {
        m_folderResumePageId = oldId;
        m_folderResumePage = m_grid->currentPage();
    }
    if (preserveEditMode) {
        detachEditSourceIcon();
        unbindEditActions();
    }
    m_openFolderId = 0;
    restoreHomeLayoutAfterFolder();
    syncHeroBackdropPresentation();
    // Sink back into the panel as it shrinks away.
    if (m_folderHeaderAnim.target() > 0.f)
        m_folderHeaderAnim.set(0.f, 0.16f, nxui::Easing::inCubic);
    if (m_topHud) m_topHud->setVisible(true);
    placeLayoutFlipButton();
    wireLayoutFlipNavigation();
    if (m_leftSidebar) m_leftSidebar->setVisible(true);
    if (m_rightSidebar) m_rightSidebar->setVisible(true);
    if (m_pageIndicator)
        m_pageIndicator->clearActiveColor();
    m_grid->setRect(homeGridRect());
    applyDisplayModel(buildRootFolderModel(), folderTitleId(oldId), false, {}, true);
    // Real HOME is back: fade the blurred snapshot out on top of it so the
    // icons and the wallpaper sharpen together.
    if (m_folderBackdrop) m_folderBackdrop->hideOnTop(0.22f);
    // Bind the kept wide/tall art now, not a frame later.
    syncWidgetPageAssets();
    configureDynamicLineNavigation();
    syncPageIndicator();
    // Leaving Grid-default folders back to single-row HOME can clear poster
    // peeks during the layout restore — re-warm nearby albums immediately so
    // they are not blank until the user scrolls.
    if (preferSingleRowPosters() && m_grid && !leaveSplashActive()) {
        constexpr int kFolderCoverWarmRadius = 4;
        applyFolderCoversToIcons(m_grid->focusedGlobalIndex(),
                                kFolderCoverWarmRadius);
        m_pendingFolderCoverFill = true;
        m_pendingFolderCoverNext = 0;
        m_pendingFolderCoverSkipRadius = kFolderCoverWarmRadius;
        m_armFolderCoverFillAfterSplash = false;
    }
    // The folder title is gone again: put the single-row logo back in its
    // default band.
    syncSteamGridDbLogoArea();
    // Drop in-folder hero art immediately so the next folder open does not
    // briefly (or permanently) show the previous title's artwork.
    if (m_steamGridDbBackdrop)
        m_steamGridDbBackdrop->showTitle(0, true);
    // Soft-reload: showTitle(0) already cleared; force would thrash caches.
    showFocusedSteamGridDbArtwork(false);
    paceShelfAfterOverlayClose();
    // Leaving a folder into single-row often has an empty texture pool for the
    // HOME row — hold the geometric loader until the focused neighbourhood is
    // streamed instead of flashing a blank carousel.
    if (preferSingleRowPosters() && m_grid) {
        int page = 0, pageSize = 1;
        layoutPrefetchWindow(page, pageSize);
        if (m_iconStreamer.needsVisibleLoads(page, pageSize))
            beginVisibleArtWait();
    }
    if (preserveEditMode) {
        // Focus is on the folder we just left; use that as the root placement target.
        m_editTargetIndex = findTitleIndex(folderTitleId(oldId));
        syncEditPlacementAfterModelChange(false);
        reattachEditSourceIcon();
        m_titlePill->setText(nxui::I18n::instance().tr("game.move_prefix", "Move: ") + m_editHeldTitle);
        m_titlePill->setVisible(true);
    }
}

#ifdef SWITCHU_MENU
void WiiUMenuApp::resumeSuspendedApplication(std::uint64_t titleId,
                                             const std::string& launchTitle) {
    if (titleId == 0 || !m_launchAnim)
        return;

    auto finishResume = [this, titleId, launchTitle]() {
        reclaimForFrameTapLaunch("resume");
        m_audio.playSfx(Sfx::LaunchGame);
        m_launchAnim->startResume([this, titleId, launchTitle]() {
            m_config.noteOpened(titleId);
            queueConfigSave();
            m_widgetStore.recordLaunch(titleId, launchTitle,
                static_cast<std::int64_t>(std::time(nullptr)));
            m_threadPool.submit(m_widgetStore.saveTask(), true);
            m_launcher.resumeApplication();
        });
    };

    // Default: reuse the launch splash. Recapture when the resume title no
    // longer matches the cached leave focus (e.g. Min splash stuck while
    // Sphaira is suspended), or when HOME chrome / tile arrangement changed
    // while suspended (view / orientation / rearrange / sort).
    LeaveFrameSession cached{};
    const bool haveCached = LeaveFrameCache::loadSessionOnly(cached);
    const std::uint64_t liveFingerprint = leaveLayoutFingerprint();
    const bool titleChanged = !haveCached || cached.focusTitleId != titleId;
    const bool chromeChanged = !haveCached
        || cached.appLayoutMode != static_cast<std::uint32_t>(m_appLayoutMode)
        || cached.homeOrientation
            != static_cast<std::uint32_t>(m_config.homeOrientation)
        || cached.layoutFingerprint != liveFingerprint;
    if (titleChanged || chromeChanged) {
        DebugLog::log(
            "[leave] recapture on resume tid=%016lX cachedFocus=%016lX "
            "titleChanged=%d chromeChanged=%d layout=%u→%u orient=%u→%u "
            "fp=%016llX→%016llX",
            static_cast<unsigned long>(titleId),
            static_cast<unsigned long>(haveCached ? cached.focusTitleId : 0ull),
            titleChanged ? 1 : 0,
            chromeChanged ? 1 : 0,
            haveCached ? cached.appLayoutMode : 0u,
            static_cast<unsigned>(m_appLayoutMode),
            haveCached ? cached.homeOrientation : 0u,
            static_cast<unsigned>(m_config.homeOrientation),
            static_cast<unsigned long long>(
                haveCached ? cached.layoutFingerprint : 0ull),
            static_cast<unsigned long long>(liveFingerprint));
        scheduleLeaveCapture(std::move(finishResume), titleId);
        return;
    }

    DebugLog::log("[leave] skip capture on resume tid=%016lX",
                  static_cast<unsigned long>(titleId));
    finishResume();
}

void WiiUMenuApp::activateApplication(GlossyIcon* source, AppEntry* entry,
                                      std::uint64_t titleId,
                                      const std::string& launchTitle,
                                      bool replaceConfirmed) {
    if (!source || titleId == 0) return;
    m_sidebarLaunchTitle = source == m_sidebarLaunchIcon.get() ? titleId : 0;

    // Gift wrap: A unwraps in place — never launch / resume while wrapped.
    if (source && source->isGiftUnwrapping())
        return;
    if (m_giftStore.isGifted(titleId) || (source && source->isGifted())) {
        unwrapGift(titleId, source);
        return;
    }

#ifdef SWITCHU_MENU
    // PlayGuard / stock pctl: block launch/resume until PIN (HOME itself stays usable).
    if (switchu::pctl_honor::shouldBlockApplicationStart()) {
        m_parentalLockActive = true;
        const bool resumeSame = m_launcher.isAppSuspended(titleId);
        DebugLog::log("[pctl] launch/resume blocked tid=%016lX — PIN required (resumeSame=%d)",
                      static_cast<unsigned long>(titleId), resumeSame ? 1 : 0);
        m_audio.playSfx(Sfx::ModalShow);
        m_dialogReturnFocus = source;
        auto& i18n = nxui::I18n::instance();
        // Capture the title the user actually tapped (PlayGuard ≠ suspended Mina).
        const std::uint64_t pendingTid = titleId;
        AccountUid pendingUid{};
        if (entry && entry->startupUserAccount != 0) {
            // Best-effort: selected profile when known; launch path re-resolves if needed.
        }
        m_dialog->show(
            i18n.tr("parental.play_time_up", "Play time is up"),
            i18n.tr("parental.enter_pin_to_play",
                    "Enter the Parental Controls PIN to keep playing."),
            {{i18n.tr("parental.enter_pin", "Enter PIN"),
              [this, resumeSame, pendingTid, pendingUid]() {
                  if (resumeSame) {
                      requestParentalUnlock(switchu::smi::ParentalAuthMode::Resume);
                  } else {
                      requestParentalUnlock(switchu::smi::ParentalAuthMode::Launch,
                                            pendingTid, pendingUid);
                  }
              }, true},
             {i18n.tr("button.cancel", "Cancel"), []() {}, false}},
            0, {});
        focusManager().setFocus(m_dialog.get());
        return;
    }
#endif

    if (m_launcher.isAppSuspended(titleId)) {
        resumeSuspendedApplication(titleId, launchTitle);
        return;
    }

    // Launching over a suspended title closes it (the daemon replaces the
    // session). Ask first, like the stock HOME menu does.
    if (!replaceConfirmed && m_launcher.suspendedTitleId() != 0) {
        m_audio.playSfx(Sfx::ModalShow);
        m_dialogReturnFocus = source;
        auto& i18n = nxui::I18n::instance();
        m_dialog->show(
            i18n.tr("game.close_title", "Close game"),
            i18n.tr("game.replace_message",
                    "The software that is currently suspended will be closed.\n"
                    "Unsaved progress will be lost."),
            {
                {i18n.tr("button.cancel", "Cancel"), [this]() {}, true},
                {i18n.tr("button.close", "Close"), [this, source, titleId, launchTitle]() {
                    // The grid may have been rebuilt while the dialog was up:
                    // re-resolve both the icon and the catalogue entry.
                    // The panel's stand-in stays put (it is not a grid tile).
                    GlossyIcon* live = source == m_sidebarLaunchIcon.get() ? source : nullptr;
                    if (!live && m_grid) {
                        for (const auto& icon : m_grid->allIcons()) {
                            if (icon.get() == source) { live = icon.get(); break; }
                            if (!live && icon->titleId() == titleId) live = icon.get();
                        }
                    }
                    auto found = std::find_if(m_allApps.begin(), m_allApps.end(),
                        [titleId](const AppEntry& e) { return e.titleId == titleId; });
                    AppEntry* liveEntry = found == m_allApps.end() ? nullptr : &*found;
                    activateApplication(live, liveEntry, titleId, launchTitle, true);
                }, true}
            },
            0, {});
        focusManager().setFocus(m_dialog.get());
        return;
    }

    if (entry && !entry->isLaunchable()) {
        m_audio.playSfx(Sfx::ModalShow);
        m_dialogReturnFocus = source;
        std::string reason;
        auto& i18n = nxui::I18n::instance();
        if (entry->isGameCardNotInserted())
            reason = i18n.tr("error.gamecard_not_inserted", "Game card is not inserted.");
        else if (entry->needsVerify())
            reason = i18n.tr("error.needs_verify", "Game data needs verification.");
        else if (entry->needsUpdate())
            reason = i18n.tr("error.needs_update", "A required update is available.");
        else if (!entry->hasContents())
            reason = i18n.tr("error.no_contents", "Game data is missing.");
        else
            reason = i18n.tr("error.cannot_launch", "This game cannot be launched.");
        m_dialog->show(i18n.tr("error.title", "Cannot Launch"), reason,
                       {{i18n.tr("button.ok", "OK"), [this]() {}, true}}, 0, {});
        focusManager().setFocus(m_dialog.get());
        return;
    }

    // Launch zoom must match the on-grid tile: 1x1 → icon, 2x3 → tall poster,
    // 2x1/4x2 → landscape wide art. Never force a single-row poster onto other
    // sizes (that made 1x1s zoom as 2:3 posters).
    nxui::Rect frame = source->focusRect();
    if (const auto* art = source->texture(); rowShape() == RowShape::Wide && art && art->valid()
        && art->width() < art->height() * 1.5f) {
        // An icon alone in a wide tile: it grows whole, not cropped.
        frame = {frame.center().x - frame.height * 0.5f, frame.y, frame.height, frame.height};
    }
    const float radius = source->cornerRadius();
    const nxui::Color base = m_theme.panelBase;
    const nxui::Color border = m_theme.panelBorder;
    const auto gridSize = gameGridSize(titleId, AppLayoutMode::Grid);
    const bool landscapeTile = m_appLayoutMode == AppLayoutMode::Grid
        && switchu::widgets::isLandscapeWideGameTile(gridSize);
    const bool tallGridTile = m_appLayoutMode == AppLayoutMode::Grid
        && switchu::widgets::isTallPosterGameTile(gridSize);
    const bool posterTile = source->usesPosterFrame() || tallGridTile;
    const nxui::Texture* texture = source->texture();
    if (landscapeTile) {
        if (auto* wide = source->wideGameHero(); wide && wide->valid()) {
            texture = wide;
        } else if (SteamGridDbManager::wideFace(titleId)
                       == SteamGridDbManager::ArtworkKind::GridWide) {
            auto decoded = steamgriddb::artwork::decode(
                SteamGridDbManager::gridWidePath(titleId), 460, 215, true);
            if (!decoded.rgba.empty()
                && m_launchPosterTex.loadFromPixels(
                    app().gpu(), app().renderer(), decoded.rgba.data(),
                    decoded.width, decoded.height))
                texture = &m_launchPosterTex;
        } else if (SteamGridDbManager::hasArtwork(titleId)) {
            auto decoded = steamgriddb::artwork::decode(
                SteamGridDbManager::heroPath(titleId), 640, 360, true);
            if (!decoded.rgba.empty()
                && m_launchPosterTex.loadFromPixels(
                    app().gpu(), app().renderer(), decoded.rgba.data(),
                    decoded.width, decoded.height))
                texture = &m_launchPosterTex;
        }
    } else if (posterTile) {
        if (auto* tall = source->tallGamePoster(); tall && tall->valid()) {
            texture = tall;
        } else if (!(texture && texture->valid())
            && SteamGridDbManager::hasPoster(titleId)) {
            // Match grid 2x3 game-artwork budget (not the 320x480 streamer fit).
            auto decoded = steamgriddb::artwork::decode(
                SteamGridDbManager::posterPath(titleId), 400, 600, true);
            if (!decoded.rgba.empty()
                && m_launchPosterTex.loadFromPixels(
                    app().gpu(), app().renderer(), decoded.rgba.data(),
                    decoded.width, decoded.height))
                texture = &m_launchPosterTex;
        }
    }
    auto startLaunch = [this, frame, texture, radius, base, border, posterTile,
                        titleId, launchTitle](AccountUid uid) {
        scheduleLeaveCapture([this, frame, texture, radius, base, border,
                              posterTile, titleId, launchTitle, uid]() {
            reclaimForFrameTapLaunch("launch");
            m_audio.playSfx(Sfx::LaunchGame);
            m_launchAnim->start(frame, texture, radius, base, border, titleId, uid,
                [this, launchTitle](std::uint64_t id, AccountUid selectedUid) {
                    m_config.noteOpened(id);
                    if (accountUidIsValid(&selectedUid))
                        m_config.lastUserUid = accountUidToHex(selectedUid);
                    queueConfigSave();
                    refreshProfileLockButton();
                    m_widgetStore.recordLaunch(id, launchTitle,
                        static_cast<std::int64_t>(std::time(nullptr)));
                    m_threadPool.submit(m_widgetStore.saveTask(), true);
                    m_launcher.launchApplication(id, selectedUid);
                }, {}, posterTile);
        }, titleId);
    };

    if (entry) {
        if (!entry->startupUserKnown) {
            entry->startupUserAccount = 1;
            entry->startupUserAccountOption = 0;
            entry->userRequired = true;
        }
        DebugLog::log("[launcher] user decision tid=%016lX startup_user=%u option=%u interactive_user=%d",
                      titleId, (unsigned)entry->startupUserAccount,
                      (unsigned)entry->startupUserAccountOption,
                      entry->userRequired ? 1 : 0);

        if (entry->startupUserAccount == 0) {
            AccountUid emptyUid{};
            startLaunch(emptyUid);
            return;
        }
        // StartupUserAccount=2 specifically requires a Nintendo Account.
        // libnx only validates that condition through the network-aware silent
        // selector, so do not blindly inject a configured local default UID.
        if (m_config.defaultProfileEnabled && entry->startupUserAccount != 2) {
            AccountUid defaultUid{};
            if (hexToAccountUid(m_config.defaultProfileUid, defaultUid)) {
                startLaunch(defaultUid);
                return;
            }
        }

        AccountUid silentUid{};
        const bool networkRequired = entry->startupUserAccount == 2;
        const Result silentResult = accountTrySelectUserWithoutInteraction(
            &silentUid, networkRequired);
        if (R_SUCCEEDED(silentResult) && accountUidIsValid(&silentUid)) {
            startLaunch(silentUid);
            return;
        }
        if (!entry->userRequired) {
            AccountUid emptyUid{};
            startLaunch(emptyUid);
            return;
        }
    }

    if (m_userSelect) {
        const bool usersLoaded = m_userSelect->loadUsers(app().gpu(), app().renderer());
        if (usersLoaded) m_audio.playSfx(Sfx::ModalShow);
        m_userSelect->showUserSelect(
            [startLaunch](AccountUid uid) { startLaunch(uid); });
        focusManager().setFocus(m_userSelect.get());
    }
}
#endif

bool WiiUMenuApp::hasWideRowFace(std::uint64_t titleId) const {
    return rowShape() == RowShape::Wide && titleId >= kFolderTitleIdPrefix
        && SteamGridDbManager::hasGridWide(titleId);
}

nxui::Texture* WiiUMenuApp::folderCoverTexture(std::uint64_t titleId,
                                               bool preferPoster,
                                               bool allowColdLoad) {
    if (m_frameTapLightActive)
        return nullptr;
    if (titleId == 0)
        return nullptr;
    auto it = m_folderCoverCache.find(titleId);
    if (it != m_folderCoverCache.end()
        && it->second.texture
        && it->second.preferPoster == preferPoster)
        return it->second.texture.get();
    // Layout toggles ask for covers on the morph frame. A miss there would mean
    // an icon-data read plus decode and upload inside that one frame; the
    // caller arms the incremental fill for it instead.
    if (!allowColdLoad)
        return nullptr;

    const bool wide = hasWideRowFace(titleId);
    // A worker may already have decoded this cover (see
    // prefetchFolderCoverDecodes): only the GPU upload is left for this frame.
    if (!wide) {
        const auto pf = m_folderCoverPrefetch.find(titleId);
        if (pf != m_folderCoverPrefetch.end()
            && pf->second->poster == preferPoster
            && pf->second->done.load(std::memory_order_acquire)) {
            const auto state = pf->second;
            m_folderCoverPrefetch.erase(pf);
            if (state->pixels && state->w > 0 && state->h > 0) {
                auto upTex = std::make_unique<nxui::Texture>();
                if (upTex->loadFromPixels(app().gpu(), app().renderer(),
                                          state->pixels, state->w, state->h)
                    && upTex->valid()) {
                    nxui::Texture* uploaded = upTex.get();
                    m_folderCoverCache[titleId] =
                        FolderCoverCacheEntry{std::move(upTex), preferPoster};
                    return uploaded;
                }
            }
            // Empty or failed decode: fall through to the synchronous path,
            // which reports the failure the way it always did.
        }
    }

    auto tex = std::make_unique<nxui::Texture>();
    if (wide) {
        const auto card = IconStreamer::decodeWideCard(titleId, 460, 215);
        if (!card.rgba.empty()
            && tex->loadFromPixels(app().gpu(), app().renderer(), card.rgba.data(), card.w, card.h)
            && tex->valid()) {
            nxui::Texture* raw = tex.get();
            m_folderCoverCache[titleId] = FolderCoverCacheEntry{std::move(tex), preferPoster};
            return raw;
        }
        tex = std::make_unique<nxui::Texture>();
    }
    const auto data = AppListLoader::loadIconData(titleId, preferPoster);
    // Posters are shown larger in single-row; decode sharper than grid icons.
    const int maxSide = preferPoster ? 512 : 192;
    if (data.empty() ||
        !tex->loadFromMemory(app().gpu(), app().renderer(), data.data(), data.size(),
                             maxSide) ||
        !tex->valid()) {
        // Icon data can be temporarily unavailable during an application-list
        // refresh. Do not negative-cache the failure or this folder would keep
        // its placeholder until the menu is restarted.
        return nullptr;
    }
    nxui::Texture* raw = tex.get();
    m_folderCoverCache[titleId] = FolderCoverCacheEntry{std::move(tex), preferPoster};
    // A prefetch still in flight for this id is now redundant; drop our handle
    // (the worker's reference frees the pixels when it finishes).
    m_folderCoverPrefetch.erase(titleId);
    return raw;
}

void WiiUMenuApp::prefetchFolderCoverDecodes(int focus, int maxInFlight) {
    if (m_frameTapLightActive || !m_grid)
        return;
    // Bound work and memory: a few decoded posters at most, whether or not the
    // fill has consumed them yet.
    if (static_cast<int>(m_folderCoverPrefetch.size()) >= maxInFlight + 2)
        return;
    int inFlight = 0;
    for (const auto& entry : m_folderCoverPrefetch) {
        if (!entry.second->done.load(std::memory_order_relaxed))
            ++inFlight;
    }
    if (inFlight >= maxInFlight)
        return;

    const int total = m_model.count();
    const int anchor = (focus >= 0 && focus < total) ? focus : 0;
    struct Candidate { int dist; std::uint64_t titleId; bool poster; };
    std::vector<Candidate> candidates;
    const bool singleRowPosters = preferSingleRowPosters();
    const bool styleAllowsCover = switchu::folders::folderShouldShowCover(
        m_config.folderStyle, m_config.folderShowCover);
    const auto& icons = m_grid->allIcons();
    for (int i = 0; i < total && i < static_cast<int>(icons.size()); ++i) {
        if (!folderTileNeedsArt(i))
            continue;
        const std::uint64_t pseudo = m_model.at(i).titleId;
        if (pseudo == 0)
            continue;
        // Mirror the branch applyFolderCoversToIcons will take for this tile,
        // so only art that will really be asked for is decoded ahead.
        bool poster = false;
        std::uint64_t key = 0;  // titleId the cover texture is cached under
        if (singleRowPosters) {
            if (!SteamGridDbManager::hasPoster(pseudo))
                continue;  // composite path: already baked asynchronously
            poster = true;
        } else {
            const auto& icon = icons[static_cast<std::size_t>(i)];
            if (!icon)
                continue;
            const int cols = std::max(1, icon->gridSpanColumns());
            const int rows = std::max(1, icon->gridSpanRows());
            const bool customFolderFace =
                (switchu::widgets::isTallPosterGameTile(cols, rows)
                    && SteamGridDbManager::hasPoster(pseudo))
                || (switchu::widgets::isLandscapeWideGameTile(cols, rows)
                    && (SteamGridDbManager::hasGridWide(pseudo)
                        || SteamGridDbManager::hasHeroPresentation(pseudo)));
            const bool squareTile = (cols == 1 && rows == 1) || (cols == 2 && rows == 2);
            if (customFolderFace)
                continue;  // rare custom-art faces keep the synchronous path
            if (squareTile
                && (SteamGridDbManager::hasGridSquare(pseudo)
                    || SteamGridDbManager::hasIcon(pseudo))) {
                key = pseudo;  // custom square cover / replacement icon
            } else if (m_appLayoutMode == AppLayoutMode::Grid && cols * rows > 1) {
                continue;  // multi-cell peeks, not a single cover texture
            } else if (styleAllowsCover && m_model.at(i).folderCoverTitleId != 0) {
                key = m_model.at(i).folderCoverTitleId;  // the cover game's icon
            } else {
                continue;
            }
        }
        if (key == 0)
            key = pseudo;
        const auto cached = m_folderCoverCache.find(key);
        if (cached != m_folderCoverCache.end() && cached->second.texture
            && cached->second.preferPoster == poster)
            continue;
        if (m_folderCoverPrefetch.count(key))
            continue;
        candidates.push_back({std::abs(i - anchor), key, poster});
    }
    std::sort(candidates.begin(), candidates.end(),
              [](const Candidate& a, const Candidate& b) { return a.dist < b.dist; });

    for (const auto& candidate : candidates) {
        if (inFlight >= maxInFlight)
            break;
        const std::uint64_t titleId = candidate.titleId;
        const bool poster = candidate.poster;
        auto state = std::make_shared<FolderCoverPrefetch>();
        state->poster = poster;
        m_folderCoverPrefetch[titleId] = state;
        ++inFlight;
        m_threadPool.submit([state, titleId, poster]() {
            const auto data = AppListLoader::loadIconData(titleId, poster);
            if (!data.empty()) {
                int w = 0, h = 0;
                // Same size caps as the synchronous paths.
                std::uint8_t* pixels = nxui::image::decodeMemory(
                    data.data(), data.size(), poster ? 512 : 192, w, h);
                if (pixels) {
                    state->pixels = pixels;
                    state->w = w;
                    state->h = h;
                }
            }
            state->done.store(true, std::memory_order_release);
        });
    }
}

nxui::Texture* WiiUMenuApp::folderLogoTexture(std::uint32_t folderId) {
    const auto* folder = m_folderStore.find(folderId);
    if (!folder || !folder->logoFace)
        return nullptr;
    auto it = m_folderLogos.find(folderId);
    if (it == m_folderLogos.end()) {
        auto tex = std::make_unique<nxui::Texture>();
        auto pre = m_folderLogoPixels.find(folderId);
        if (pre != m_folderLogoPixels.end()) {
            const bool ok = tex->loadFromPixels(app().gpu(), app().renderer(),
                                                pre->second.rgba, pre->second.w, pre->second.h);
            std::free(pre->second.rgba);
            m_folderLogoPixels.erase(pre);
            if (!ok)
                tex.reset();
        } else {
            const std::string path = SteamGridDbManager::logoPath(folderTitleId(folderId));
            std::error_code ec;
            if (!std::filesystem::is_regular_file(path, ec)
                || !tex->loadFromFile(app().gpu(), app().renderer(), path, 384))
                tex.reset();
        }
        it = m_folderLogos.emplace(folderId, std::move(tex)).first;
    }
    return it->second.get();
}

// Logo downloaded / cleared or the option toggled: reload and repaint the tile.
void WiiUMenuApp::refreshFolderLogo(std::uint32_t folderId) {
    m_folderLogos.erase(folderId);
    if (auto pre = m_folderLogoPixels.find(folderId); pre != m_folderLogoPixels.end()) {
        std::free(pre->second.rgba); // stale: the file just changed
        m_folderLogoPixels.erase(pre);
    }
    if (!m_grid)
        return;
    const int index = findTitleIndex(folderTitleId(folderId));
    const auto& icons = m_grid->allIcons();
    if (index >= 0 && index < static_cast<int>(icons.size()) && icons[static_cast<std::size_t>(index)])
        icons[static_cast<std::size_t>(index)]->setFolderLogo(folderLogoTexture(folderId));
}

nxui::Texture* WiiUMenuApp::findResidentAppTexture(std::uint64_t titleId) const {
    if (!m_grid || titleId == 0)
        return nullptr;
    for (const auto& icon : m_grid->allIcons()) {
        if (!icon || icon->entryKind() != GridEntryKind::Application)
            continue;
        if (icon->titleId() != titleId)
            continue;
        if (auto* tex = icon->texture(); tex && tex->valid())
            return tex;
    }
    return nullptr;
}

nxui::Texture* WiiUMenuApp::folderPeekTexture(std::uint64_t titleId,
                                              bool allowBorrow, bool sync,
                                              bool* pending) {
    if (m_frameTapLightActive)
        return nullptr;
    if (titleId == 0)
        return nullptr;
    auto it = m_folderPeekCache.find(titleId);
    if (it != m_folderPeekCache.end() && it->second && it->second->valid()) {
        m_folderPeekBorrowed.erase(titleId);
        return it->second.get();
    }

    // Morph commit: reuse a tile already on the GPU instead of SD decode +
    // upload. Caller must promoteBorrowedFolderPeeks before streamer swaps
    // those slots to poster art.
    if (allowBorrow) {
        if (auto* resident = findResidentAppTexture(titleId)) {
            m_folderPeekBorrowed.insert(titleId);
            return resident;
        }
    }

    constexpr int kPeekMaxSide = 128;
    // A multi-cell folder asks for up to six of these at once; reading and
    // decoding them here cost 100-500 ms frames. Decode on a worker and only
    // upload (cheap at 128 px) once the pixels are ready.
    if (auto pf = m_folderPeekPrefetch.find(titleId); pf != m_folderPeekPrefetch.end()) {
        const auto state = pf->second;
        if (!state->done.load(std::memory_order_acquire)) {
            if (!sync) {
                if (pending) *pending = true;
                return nullptr;
            }
        } else if (!state->pixels) {
            if (!sync)
                return nullptr;  // failed read: the caller skips this title
        } else {
            auto upTex = std::make_unique<nxui::Texture>();
            if (upTex->loadFromPixels(app().gpu(), app().renderer(),
                                      state->pixels, state->w, state->h)
                && upTex->valid()) {
                m_folderPeekPrefetch.erase(pf);
                nxui::Texture* uploaded = upTex.get();
                m_folderPeekCache[titleId] = std::move(upTex);
                m_folderPeekBorrowed.erase(titleId);
                return uploaded;
            }
            if (!sync)
                return nullptr;
        }
    } else if (!sync) {
        auto state = std::make_shared<FolderCoverPrefetch>();
        m_folderPeekPrefetch[titleId] = state;
        m_threadPool.submit([state, titleId]() {
            const auto data = AppListLoader::loadIconData(titleId, false);
            if (!data.empty()) {
                int w = 0, h = 0;
                if (std::uint8_t* pixels = nxui::image::decodeMemory(
                        data.data(), data.size(), kPeekMaxSide, w, h)) {
                    state->pixels = pixels;
                    state->w = w;
                    state->h = h;
                }
            }
            state->done.store(true, std::memory_order_release);
        });
        if (pending) *pending = true;
        return nullptr;
    }

    auto tex = std::make_unique<nxui::Texture>();
    // Icons only — keep peeks cheap so multi-title stacks stay snappy.
    const auto data = AppListLoader::loadIconData(titleId, false);
    if (data.empty() ||
        !tex->loadFromMemory(app().gpu(), app().renderer(), data.data(), data.size(),
                             kPeekMaxSide) ||
        !tex->valid()) {
        return nullptr;
    }
    nxui::Texture* raw = tex.get();
    m_folderPeekCache[titleId] = std::move(tex);
    m_folderPeekBorrowed.erase(titleId);
    return raw;
}

int WiiUMenuApp::promoteBorrowedFolderPeeks(int maxPromotions) {
    if (maxPromotions <= 0 || m_folderPeekBorrowed.empty())
        return 0;
    int promoted = 0;
    auto it = m_folderPeekBorrowed.begin();
    while (it != m_folderPeekBorrowed.end() && promoted < maxPromotions) {
        const std::uint64_t titleId = *it;
        it = m_folderPeekBorrowed.erase(it);
        // Force an owned decode into m_folderPeekCache (no resident borrow).
        if (folderPeekTexture(titleId, false, /*sync=*/true))
            ++promoted;
    }
    return promoted;
}

void WiiUMenuApp::ensureFolderCoverFillDoneSize() {
    const int total = m_model.count();
    if (static_cast<int>(m_folderCoverFillDone.size()) != total)
        m_folderCoverFillDone.assign(static_cast<std::size_t>(std::max(0, total)), 0);
}

void WiiUMenuApp::markFolderCoverFilled(int index) {
    ensureFolderCoverFillDoneSize();
    if (index < 0 || index >= static_cast<int>(m_folderCoverFillDone.size()))
        return;
    m_folderCoverFillDone[static_cast<std::size_t>(index)] = 1;
}

bool WiiUMenuApp::folderTileNeedsArt(int index) const {
    if (!m_grid || index < 0 || index >= m_model.count())
        return false;
    if (!m_model.at(index).isFolder())
        return false;
    if (index < static_cast<int>(m_folderCoverFillDone.size())
        && m_folderCoverFillDone[static_cast<std::size_t>(index)])
        return false;
    const auto& icons = m_grid->allIcons();
    if (index >= static_cast<int>(icons.size()) || !icons[static_cast<std::size_t>(index)])
        return false;
    const auto& icon = icons[static_cast<std::size_t>(index)];
    if (icon->folderCoverIsPoster() && icon->folderCoverTexture())
        return false;
    if (icon->folderPeekComposite() && icon->folderCoverTexture())
        return false;
    if (icon->folderPeekCount() > 0)
        return false;
    return true;
}

void WiiUMenuApp::attachFolderPeekComposite(GlossyIcon& icon, std::uint32_t /*folderId*/,
                                            nxui::Texture* composite) {
    icon.setFolderShowCover(m_config.folderShowCover);
    icon.clearFolderPeeks();
    icon.setFolderCoverIsPoster(false);
    icon.setFolderPeekComposite(true);
    icon.setFolderCoverTexture(composite);
}

void WiiUMenuApp::invalidateFolderPeekComposite(std::uint32_t folderId) {
    if (folderId == 0)
        return;
    m_folderPeekCompositeCache.erase(folderId);
    m_folderPeekCompositeBakeQueued.erase(folderId);
    for (auto& pending : m_pendingFolderPeekComposites) {
        if (pending.state && pending.state->folderId == folderId)
            pending.state->cancelled.store(true);
    }
    switchu::folders::peek_composite::remove(folderId);
}

void WiiUMenuApp::invalidateFolderPeekCompositesForTitle(std::uint64_t titleId) {
    if (titleId == 0)
        return;
    for (const auto& folder : m_folderStore.all()) {
        for (const std::uint64_t member : folder.titleIds) {
            if (member == titleId) {
                refreshFolderPeekComposite(folder.id);
                break;
            }
        }
    }
}

void WiiUMenuApp::refreshFolderPeekComposite(std::uint32_t folderId) {
    if (folderId == 0)
        return;
    invalidateFolderPeekComposite(folderId);
    if (!m_grid)
        return;
    for (int i = 0; i < m_model.count(); ++i) {
        if (!m_model.at(i).isFolder() || m_model.at(i).folderId != folderId)
            continue;
        if (i < static_cast<int>(m_folderCoverFillDone.size()))
            m_folderCoverFillDone[static_cast<std::size_t>(i)] = 0;
        applyFolderCoversToIcons(i, 0);
    }
}

void WiiUMenuApp::requestFolderPeekCompositeBake(std::uint32_t folderId) {
    if (m_frameTapLightActive)
        return;
    if (folderId == 0)
        return;
    if (m_folderPeekCompositeCache.count(folderId))
        return;
    if (m_folderPeekCompositeBakeQueued.count(folderId))
        return;
    const auto* folder = m_folderStore.find(folderId);
    if (!folder)
        return;

    auto state = std::make_shared<FolderPeekCompositeBakeState>();
    state->folderId = folderId;
    state->folderSnapshot = *folder;
    m_folderPeekCompositeBakeQueued.insert(folderId);
    PendingFolderPeekCompositeBake pending;
    pending.state = state;
    pending.future = m_threadPool.submit([state]() {
        if (state->cancelled.load())
            return;
        const auto started = std::chrono::steady_clock::now();
        // Prefer disk; bake only on miss.
        switchu::folders::peek_composite::BakedImage image;
        if (!switchu::folders::peek_composite::load(state->folderSnapshot, image)) {
            image = switchu::folders::peek_composite::bake(state->folderSnapshot);
            if (!state->cancelled.load() && !image.rgba.empty())
                switchu::folders::peek_composite::save(state->folderSnapshot, image);
        }
        state->elapsedMs = static_cast<long>(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - started).count());
        if (state->cancelled.load() || image.rgba.empty()) {
            state->failed = true;
            return;
        }
        state->image = std::move(image);
    });
    m_pendingFolderPeekComposites.push_back(std::move(pending));
}

nxui::Texture* WiiUMenuApp::folderPeekCompositeTexture(std::uint32_t folderId,
                                                       bool allowColdLoad) {
    if (folderId == 0)
        return nullptr;
    auto found = m_folderPeekCompositeCache.find(folderId);
    if (found != m_folderPeekCompositeCache.end() && found->second && found->second->valid())
        return found->second.get();

    const auto* folder = m_folderStore.find(folderId);
    if (!folder)
        return nullptr;

    if (!allowColdLoad) {
        // Morph frame: queue the bake and keep the colour bar this frame.
        requestFolderPeekCompositeBake(folderId);
        return nullptr;
    }

    // Fast path: sync disk load + one GPU upload (no per-icon decode).
    switchu::folders::peek_composite::BakedImage image;
    if (switchu::folders::peek_composite::load(*folder, image) && !image.rgba.empty()) {
        auto tex = std::make_unique<nxui::Texture>();
        if (tex->loadFromPixels(app().gpu(), app().renderer(),
                                image.rgba.data(), image.width, image.height)
            && tex->valid()) {
            nxui::Texture* raw = tex.get();
            m_folderPeekCompositeCache[folderId] = std::move(tex);
            DebugLog::log("[folder-peek] composite disk hit folder=%u %dx%d",
                          folderId, image.width, image.height);
            return raw;
        }
    }

    requestFolderPeekCompositeBake(folderId);
    return nullptr;
}

void WiiUMenuApp::pumpFolderPeekComposites() {
    if (m_pendingFolderPeekComposites.empty())
        return;

    // One GPU upload per frame so a burst of finished bakes cannot hitch.
    constexpr int kUploadsPerFrame = 1;
    int uploads = 0;

    for (auto it = m_pendingFolderPeekComposites.begin();
         it != m_pendingFolderPeekComposites.end() && uploads < kUploadsPerFrame;) {
        if (it->future.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            ++it;
            continue;
        }
        try {
            it->future.get();
        } catch (...) {
        }
        auto state = it->state;
        const std::uint32_t folderId = state ? state->folderId : 0;
        m_folderPeekCompositeBakeQueued.erase(folderId);
        it = m_pendingFolderPeekComposites.erase(it);
        if (!state || state->cancelled.load() || state->failed || state->image.rgba.empty())
            continue;

        auto tex = std::make_unique<nxui::Texture>();
        if (!tex->loadFromPixels(app().gpu(), app().renderer(),
                                 state->image.rgba.data(),
                                 state->image.width, state->image.height)
            || !tex->valid())
            continue;
        nxui::Texture* raw = tex.get();
        m_folderPeekCompositeCache[folderId] = std::move(tex);
        ++uploads;
        DebugLog::log("[folder-peek] composite ready folder=%u in %ldms",
                      folderId, state->elapsedMs);

        if (!m_grid)
            continue;
        const auto& icons = m_grid->allIcons();
        const int total = std::min(m_model.count(), static_cast<int>(icons.size()));
        for (int i = 0; i < total; ++i) {
            if (!m_model.at(i).isFolder() || m_model.at(i).folderId != folderId)
                continue;
            if (!icons[static_cast<std::size_t>(i)])
                continue;
            // Don't clobber a custom SteamGridDB folder poster.
            if (SteamGridDbManager::hasPoster(m_model.at(i).titleId))
                continue;
            attachFolderPeekComposite(*icons[static_cast<std::size_t>(i)], folderId, raw);
            markFolderCoverFilled(i);
        }
    }
}

int WiiUMenuApp::nextFolderCoverFillIndex(int focus) const {
    const int total = m_model.count();
    if (total <= 0)
        return -1;
    const int anchor = (focus >= 0 && focus < total) ? focus : 0;
    int best = -1;
    int bestDist = total + 1;
    for (int i = 0; i < total; ++i) {
        if (!folderTileNeedsArt(i))
            continue;
        const int dist = std::abs(i - anchor);
        if (dist < bestDist) {
            bestDist = dist;
            best = i;
        }
    }
    return best;
}

void WiiUMenuApp::clearFolderCoversForFrameTapLight() {
    m_folderPeekCache.clear();
    m_folderPeekPrefetch.clear();
    m_folderPeekBorrowed.clear();
    m_folderPeekCompositeCache.clear();
    m_folderPeekCompositeBakeQueued.clear();
    m_folderCoverCache.clear();
    m_pendingFolderCoverFill = false;
    m_folderCoverFillDelayFrames = 0;
    m_pendingFolderCoverNext = 0;
    m_pendingFolderCoverSkipRadius = -1;
    for (auto& pending : m_pendingFolderPeekComposites) {
        if (pending.state)
            pending.state->cancelled.store(true);
    }
    m_pendingFolderPeekComposites.clear();
    if (!m_grid)
        return;
    for (auto& icon : m_grid->allIcons()) {
        if (!icon)
            continue;
        icon->clearFolderPeeks();
        icon->setFolderPeekComposite(false);
        icon->setFolderCoverTexture(nullptr);
        icon->setFolderCoverIsPoster(false);
    }
    DebugLog::log("[ft-light] folder covers suppressed (peeks/composites/covers)");
}

void WiiUMenuApp::warmFolderPeeksAroundFocus(int radius) {
    if (!m_grid || !preferSingleRowPosters())
        return;
    if (m_frameTapLightActive)
        return;
    if (m_grid->isLayoutMorphing() || leaveSplashActive())
        return;
    const int focus = m_grid->focusedGlobalIndex();
    if (focus < 0 || focus >= m_model.count() || !m_model.at(focus).isFolder())
        return;

    // Composites are disk hit or async bake — safe during soft-land.
    if (folderTileNeedsArt(focus))
        applyFolderCoversToIcons(focus, 0);

    if (radius <= 0)
        return;
    for (int distance = 1; distance <= radius; ++distance) {
        for (const int index : {focus - distance, focus + distance}) {
            if (folderTileNeedsArt(index))
                applyFolderCoversToIcons(index, 0);
        }
    }
}

void WiiUMenuApp::warmFolderCompositesEarly() {
    if (!m_grid || !preferSingleRowPosters())
        return;
    if (m_frameTapLightActive)
        return;
    ensureFolderCoverFillDoneSize();
    const int focus = m_grid->focusedGlobalIndex();
    const int total = m_model.count();
    int diskAttached = 0;
    int bakeQueued = 0;
    for (int i = 0; i < total; ++i) {
        if (!m_model.at(i).isFolder())
            continue;
        if (SteamGridDbManager::hasPoster(m_model.at(i).titleId))
            continue;
        const std::uint32_t folderId = m_model.at(i).folderId;
        const int dist = (focus >= 0) ? std::abs(i - focus) : i;
        // Nearby only — far folders bake on approach (MEMORY_OPTIMIZATION_PLAN
        // peek LRU). Library-wide handoff bake was unbounded GPU growth.
        if (dist > 4)
            continue;
        applyFolderCoversToIcons(i, 0);
        if (m_folderPeekCompositeCache.count(folderId))
            ++diskAttached;
        else
            ++bakeQueued;
    }
    m_pendingFolderCoverFill = true;
    DebugLog::log("[folder-peek] early warm focus=%d disk=%d queued=%d",
                  focus, diskAttached, bakeQueued);
}

void WiiUMenuApp::trimFolderArtCachesDrip() {
    if (m_frameTapLightActive || leaveSplashActive())
        return;
    if (m_grid && m_grid->isLayoutMorphing())
        return;
    // 4×2 folders hold 10 peeks each — keep headroom for a few on-screen albums.
    constexpr std::size_t kMaxPeeks = 80;
    constexpr std::size_t kMaxComposites = 24;
    constexpr std::size_t kMaxCovers = 24;
    if (m_folderPeekCache.size() <= kMaxPeeks
        && m_folderPeekCompositeCache.size() <= kMaxComposites
        && m_folderCoverCache.size() <= kMaxCovers)
        return;

    const int focus = m_grid ? m_grid->focusedGlobalIndex() : -1;
    auto farFromFocus = [&](int index) {
        if (focus < 0 || index < 0)
            return true;
        return std::abs(index - focus) > 6;
    };

    // Drop at most one of each kind per tick (Texture retire waitIdle).
    if (m_folderPeekCache.size() > kMaxPeeks) {
        for (auto it = m_folderPeekCache.begin(); it != m_folderPeekCache.end(); ++it) {
            int idx = -1;
            if (m_grid) {
                for (int i = 0; i < m_model.count(); ++i) {
                    if (m_model.at(i).isApplication() && m_model.at(i).titleId == it->first) {
                        idx = i;
                        break;
                    }
                }
            }
            if (!farFromFocus(idx) && m_folderPeekCache.size() <= kMaxPeeks + 8)
                continue;
            // Skip if still borrowed by a visible folder peek stack.
            if (m_folderPeekBorrowed.count(it->first))
                continue;
            m_folderPeekCache.erase(it);
            break;
        }
    }
    if (m_folderPeekCompositeCache.size() > kMaxComposites) {
        for (auto it = m_folderPeekCompositeCache.begin();
             it != m_folderPeekCompositeCache.end(); ++it) {
            int idx = -1;
            for (int i = 0; i < m_model.count(); ++i) {
                if (m_model.at(i).isFolder() && m_model.at(i).folderId == it->first) {
                    idx = i;
                    break;
                }
            }
            if (!farFromFocus(idx) && m_folderPeekCompositeCache.size() <= kMaxComposites + 4)
                continue;
            m_folderPeekCompositeCache.erase(it);
            break;
        }
    }
    if (m_folderCoverCache.size() > kMaxCovers) {
        for (auto it = m_folderCoverCache.begin(); it != m_folderCoverCache.end(); ++it) {
            int idx = -1;
            for (int i = 0; i < m_model.count(); ++i) {
                if (m_model.at(i).folderCoverTitleId == it->first
                    || (m_model.at(i).isApplication() && m_model.at(i).titleId == it->first)) {
                    idx = i;
                    break;
                }
            }
            if (!farFromFocus(idx) && m_folderCoverCache.size() <= kMaxCovers + 4)
                continue;
            m_folderCoverCache.erase(it);
            break;
        }
    }
}

void WiiUMenuApp::applyFolderCoversToIcons(int centerIndex, int radius,
                                           bool allowColdLoad) {
    if (m_frameTapLightActive)
        return;
    if (!m_grid)
        return;
    ensureFolderCoverFillDoneSize();
    // A full sweep re-decides every tile, so previous "already painted" marks
    // must not hide a tile that now needs different art (poster vs cover).
    if (centerIndex < 0 || radius < 0)
        std::fill(m_folderCoverFillDone.begin(), m_folderCoverFillDone.end(), 0);
    const bool preferPoster = preferSingleRowPosters();
    const bool styleAllowsCover = switchu::folders::folderShouldShowCover(
        m_config.folderStyle, m_config.folderShowCover);
    const auto& icons = m_grid->allIcons();
    const int total = std::min(m_model.count(), static_cast<int>(icons.size()));
    const int begin = (centerIndex >= 0 && radius >= 0)
        ? std::max(0, centerIndex - radius) : 0;
    const int end = (centerIndex >= 0 && radius >= 0)
        ? std::min(total, centerIndex + radius + 1) : total;
    for (int i = begin; i < end; ++i) {
        if (!m_model.at(i).isFolder() || !icons[static_cast<std::size_t>(i)])
            continue;
        auto& icon = icons[static_cast<std::size_t>(i)];
        icon->setFolderShowCover(m_config.folderShowCover);
        icon->clearFolderPeeks();
        icon->setFolderCoverIsPoster(false);

        const std::uint64_t coverId = m_model.at(i).folderCoverTitleId;
        const std::uint64_t pseudo = m_model.at(i).titleId;
        const std::uint32_t folderId = m_model.at(i).folderId;
        const int spanCols = std::max(1, icon->gridSpanColumns());
        const int spanRows = std::max(1, icon->gridSpanRows());
        const int spanCells = spanCols * spanRows;
        const bool landscapeTile =
            switchu::widgets::isLandscapeWideGameTile(spanCols, spanRows);
        const bool tallTile =
            switchu::widgets::isTallPosterGameTile(spanCols, spanRows);
        const bool customFolderFace =
            (tallTile && SteamGridDbManager::hasPoster(pseudo))
            || (landscapeTile && (SteamGridDbManager::hasGridWide(pseudo)
                                  || SteamGridDbManager::hasHeroPresentation(pseudo)));

        // Single-row: custom folder poster, else baked 2×3 composite (async).
        if (preferPoster) {
            if (SteamGridDbManager::hasPoster(pseudo)) {
                icon->setFolderPeekComposite(false);
                icon->clearFolderPeeks();
                nxui::Texture* poster = folderCoverTexture(pseudo, true, allowColdLoad);
                icon->setFolderCoverTexture(poster);
                icon->setFolderCoverIsPoster(poster != nullptr);
                // Deferred art stays queued; a failed cold load gives up so the
                // fill cannot repeat the same read on every frame.
                if (poster || allowColdLoad)
                    markFolderCoverFilled(i);
                continue;
            }
            if (auto* composite = folderPeekCompositeTexture(folderId, allowColdLoad)) {
                attachFolderPeekComposite(*icon, folderId, composite);
                markFolderCoverFilled(i);
                continue;
            }
            // Bake in flight (or empty folder): keep the colour bar until ready.
            icon->setFolderPeekComposite(false);
            icon->setFolderCoverIsPoster(false);
            icon->setFolderCoverTexture(nullptr);
            icon->clearFolderPeeks();
            // Mark done so outward fill can move on; pump attaches when baked.
            markFolderCoverFilled(i);
            continue;
        }

        // 1×1 / 2×2: square cover (SGDB grids) then Replacement icon, inside
        // folder chrome. Tall poster / landscape poster-wide still win.
        const bool squareTile = (spanCols == 1 && spanRows == 1)
            || (spanCols == 2 && spanRows == 2);
        if (!customFolderFace && squareTile
            && (SteamGridDbManager::hasGridSquare(pseudo)
                || SteamGridDbManager::hasIcon(pseudo) || hasWideRowFace(pseudo))) {
            icon->setFolderPeekComposite(false);
            icon->clearFolderPeeks();
            icon->setWideGameTextures(nullptr, nullptr);
            icon->setTallGamePoster(nullptr);
            // loadIconData prefers gridsquare.img over icon.img.
            nxui::Texture* iconTex = folderCoverTexture(pseudo, false, allowColdLoad);
            icon->setFolderCoverTexture(iconTex);
            // Reuse the custom-face path so classic + other styles keep chrome.
            icon->setFolderCoverIsPoster(iconTex != nullptr);
            if (iconTex || allowColdLoad)
                markFolderCoverFilled(i);
            continue;
        }

        // Grid multi-cell folders: live peeks matching the tile span, unless a
        // custom SGDB folder hero/poster owns the face.
        // Classic shows its member covers as a mosaic, 1×1 included.
        const bool classicFolder = m_config.folderStyle == switchu::folders::kFolderStyleClassic;
        if (m_appLayoutMode == AppLayoutMode::Grid && (spanCells > 1 || classicFolder)
            && !customFolderFace) {
            icon->setFolderPeekComposite(false);
            icon->setFolderCoverIsPoster(false);
            icon->setFolderCoverTexture(nullptr);
            icon->setWideGameTextures(nullptr, nullptr);
            icon->setTallGamePoster(nullptr);

            int peekCols = spanCols;
            int peekRows = spanRows;
            switchu::folders::folderPeekGridForSpan(spanCols, spanRows, peekCols, peekRows);
            if (classicFolder && spanCells == 1)
                peekCols = peekRows = 2;  // 1×1 folder: a 2×2 mosaic
            const int want = std::min(peekCols * peekRows, switchu::folders::kFolderPeekMax);
            std::array<nxui::Texture*, switchu::folders::kFolderPeekMax> peeks{};
            int peekCount = 0;
            bool peeksPending = false;
            if (const auto* folder = m_folderStore.find(folderId)) {
                for (const std::uint64_t titleId : folder->titleIds) {
                    if (titleId == 0)
                        continue;
                    if (peekCount >= want)
                        break;
                    // Misses decode on workers. Keep asking for the whole set so
                    // they decode in parallel; failed reads are just skipped.
                    if (auto* tex = folderPeekTexture(titleId, true, false, &peeksPending))
                        peeks[static_cast<std::size_t>(peekCount++)] = tex;
                }
            }
            icon->setFolderPeekGrid(peekCols, peekRows);
            if (peeksPending) {
                // Show the stack once, complete, instead of popping in one by
                // one; the fill walk revisits this tile while it has no peeks.
                icon->setFolderPeekTextures({}, 0);
                m_pendingFolderCoverFill = true;
                continue;
            }
            icon->setFolderPeekTextures(peeks, peekCount);
            markFolderCoverFilled(i);
            continue;
        }

        if (customFolderFace) {
            // Same as single-row: custom art sits inside folder style chrome.
            icon->setFolderPeekComposite(false);
            icon->clearFolderPeeks();
            icon->setWideGameTextures(nullptr, nullptr);
            icon->setTallGamePoster(nullptr);
            ensureGameArtwork(pseudo);
            nxui::Texture* face = nullptr;
            const auto artwork = m_gameArtwork.find(pseudo);
            if (artwork != m_gameArtwork.end()) {
                if (tallTile && artwork->second.poster && artwork->second.poster->valid())
                    face = artwork->second.poster.get();
                else if (landscapeTile && artwork->second.hero
                         && artwork->second.hero->valid())
                    face = artwork->second.hero.get();
            }
            if (!face && tallTile)
                face = folderCoverTexture(pseudo, true, allowColdLoad);
            icon->setFolderCoverTexture(face);
            icon->setFolderCoverIsPoster(face != nullptr);
            if (tallTile)
                icon->setPosterFrame(face != nullptr);
            if (face)
                markFolderCoverFilled(i);
            continue;
        }

        nxui::Texture* coverTex = nullptr;
        if (styleAllowsCover && coverId != 0)
            coverTex = folderCoverTexture(coverId, false, allowColdLoad);
        icon->setFolderCoverTexture(coverTex);
        // Deferred art stays queued for the incremental fill; a cold load that
        // failed gives up instead of retrying the same read every frame.
        if (coverTex || allowColdLoad || !styleAllowsCover || coverId == 0)
            markFolderCoverFilled(i);
    }
}

std::shared_ptr<GlossyIcon> WiiUMenuApp::makeIcon(const AppEntry& entry) {
    auto icon = std::make_shared<GlossyIcon>();
    icon->setEntryKind(entry.kind);
    icon->setFolderPreviewCount(entry.folderPreviewCount);
    icon->setFolderVisualSeed(entry.folderId);
    icon->setFolderColorIndex(entry.folderColorIndex);
    if (entry.isFolder())
        icon->setFolderLogo(folderLogoTexture(entry.folderId));
    icon->setFolderStyleIndex(m_config.folderStyle);
    icon->setThemeMode(m_theme.mode);
    if (entry.kind == GridEntryKind::WidgetContinuation) {
        icon->setTag("widget_continuation");
        icon->setFocusable(false);
        icon->setVisible(false);
        icon->forceVisible();
        return icon;
    }
    if (entry.kind == GridEntryKind::Empty) {
        icon->setTag("glossy_icon");
        icon->setTitle("");
        icon->setTitleId(0);
        icon->setFocusable(true);
        auto& i18n = nxui::I18n::instance();
        icon->setAccessibilityLabel(i18n.tr("accessibility.grid.empty_slot", "Empty slot"));
        icon->setAccessibilityRole(i18n.tr("accessibility.roles.slot", "slot"));
        icon->setAccessibilityHint(i18n.tr(
            "accessibility.hints.grid_empty",
            "Plus opens the add menu. A places software being moved out of a folder."));
        icon->setNotLaunchable(false);
        icon->setCornerRadius(m_theme.iconCornerRadius);
        icon->setPanelOpacity(0.96f);
        icon->setOnActivate([this]() {
            if (deletePageAvailable())
                showDeletePageDialog();
        });
        return icon;
    }

    if (entry.isWidget()) {
        auto& i18n = nxui::I18n::instance();
        const auto& recent = m_widgetStore.recentActivity();
        std::string primary;
        std::string secondary;
        switch (entry.widgetType) {
            case switchu::widgets::WidgetType::Clock:
                break;
            case switchu::widgets::WidgetType::RecentlyPlayed:
                primary = recent.title.empty()
                    ? i18n.tr("widget.no_recent_game", "No recent game") : recent.title;
                break;
            case switchu::widgets::WidgetType::RecentPlaytime:
                primary = recent.title.empty()
                    ? i18n.tr("widget.no_recent_game", "No recent game") : recent.title;
                secondary = widgetDurationLabel(
                    recent.totalSeconds > 0 ? recent.totalSeconds : recent.recentSeconds);
                break;
            case switchu::widgets::WidgetType::RandomScreenshot:
            case switchu::widgets::WidgetType::ImagePin:
            case switchu::widgets::WidgetType::Batteries:
            case switchu::widgets::WidgetType::NowPlaying:
            case switchu::widgets::WidgetType::Calendar:
            case switchu::widgets::WidgetType::SpotifyPlaylists:
                break;
        }
        std::string assetPath = entry.widgetType == switchu::widgets::WidgetType::RandomScreenshot
            ? randomScreenshotPath(entry.widgetId)
            : resolveWidgetAssetRef(entry.widgetAssetRef);
        icon->setTag("glossy_icon");
        icon->setFont(&m_fontNormal);
        icon->setTitle(entry.title);
        icon->setTitleId(entry.titleId);
        icon->setFocusable(true);
        icon->setCornerRadius(m_theme.iconCornerRadius);
        icon->setBaseColor(m_theme.iconDefault);
        icon->setLoadingColor(m_theme.cursorNormal);
        icon->setWidgetData(entry.widgetType, entry.widgetColumns, entry.widgetRows,
                            std::move(primary), std::move(secondary), assetPath,
                            &app().gpu(), &app().renderer(),
                            !assetPath.empty());
        if (entry.widgetType == switchu::widgets::WidgetType::RecentlyPlayed)
            icon->setWidgetHeader(i18n.tr("widget.recently_played", "Recently played"));
        if (entry.widgetType == switchu::widgets::WidgetType::RecentPlaytime)
            icon->setWidgetHeader(i18n.tr("widget.played_recently", "Played recently"));
        if (entry.widgetType == switchu::widgets::WidgetType::NowPlaying) {
            applyNowPlayingWidget(*icon);
            icon->setAccessibilityHint(i18n.tr(
                "accessibility.hints.now_playing_widget",
                "A to play or pause. Plus for next, previous, music source and widget options. Y to move."));
            icon->setOnActivate([this]() {
                toggleActiveMusic();
                m_audio.playSfx(Sfx::Activate);
            });
        }
        if (entry.widgetType == switchu::widgets::WidgetType::ImagePin &&
            isSpotifyPinRef(entry.widgetAssetRef)) {
            applySpotifyPinWidget(*icon, entry.widgetAssetRef);
            const std::uint32_t pinWidgetId = entry.widgetId;
            icon->setOnActivate([this, pinWidgetId]() {
                m_audio.playSfx(Sfx::Activate);
                playSpotifyPin(pinWidgetId);
            });
        }
        if (entry.widgetType == switchu::widgets::WidgetType::SpotifyPlaylists) {
            applyPlaylistShelfWidget(*icon);
            icon->setAccessibilityHint(i18n.tr(
                "accessibility.hints.playlists_widget",
                "A to play this playlist. Plus for the next or previous playlist and widget options. Y to move."));
            icon->setOnActivate([this]() {
                playPlaylistShelf();
                m_audio.playSfx(Sfx::Activate);
            });
        }
        if (entry.widgetType == switchu::widgets::WidgetType::Batteries) {
            icon->setConsoleBattery(m_consoleBatteryPercent,
                                    m_consoleBatteryCharging);
            icon->setConsoleRailColors(m_batteryRailLeft, m_batteryRailRight);
            icon->setControllerBatteries(m_controllerBatteries);
        }
        icon->setBatteryIconTextures(&m_batteryConsoleTex,
                                     &m_batteryJoyconLeftTex,
                                     &m_batteryJoyconRightTex,
                                     &m_batteryProTex);
        if ((entry.widgetType == switchu::widgets::WidgetType::RecentlyPlayed ||
             entry.widgetType == switchu::widgets::WidgetType::RecentPlaytime) &&
            recent.titleId != 0) {
            ensureRecentWidgetAssets(recent.titleId);
            const bool assetsMatch = m_recentWidgetLoadedTitleId == recent.titleId;
            icon->setWidgetGameTextures(recent.titleId,
                assetsMatch ? m_recentWidgetHero.get() : nullptr,
                assetsMatch ? m_recentWidgetLogo.get() : nullptr,
                assetsMatch ? m_recentWidgetIcon.get() : nullptr);
        }
        icon->setAccessibilityLabel(entry.title);
        icon->setAccessibilityRole(i18n.tr("accessibility.roles.widget", "widget"));
        if (entry.widgetType == switchu::widgets::WidgetType::RecentlyPlayed &&
            recent.titleId != 0) {
            icon->setAccessibilityHint(i18n.tr(
                "accessibility.hints.recently_played_widget",
                "A to launch the recently played game. Plus for widget options. Y to move."));
#ifdef SWITCHU_MENU
            GlossyIcon* raw = icon.get();
            const std::uint64_t recentTitleId = recent.titleId;
            const std::string recentTitle = recent.title;
            icon->setOnActivate([this, raw, recentTitleId, recentTitle]() {
                auto found = std::find_if(m_allApps.begin(), m_allApps.end(),
                    [recentTitleId](const AppEntry& appEntry) {
                        return appEntry.titleId == recentTitleId;
                    });
                AppEntry* appEntry = found == m_allApps.end() ? nullptr : &*found;
                activateApplication(raw, appEntry, recentTitleId, recentTitle);
            });
#endif
        } else if (entry.widgetType != switchu::widgets::WidgetType::NowPlaying &&
                   entry.widgetType != switchu::widgets::WidgetType::SpotifyPlaylists) {
            icon->setAccessibilityHint(i18n.tr(
                "accessibility.hints.widget", "Plus for widget options. Y to move."));
        }
        // Match folders: tall frame in single-row when posters are enabled.
        icon->setPosterFrame(preferSingleRowPosters());
        return icon;
    }

    if (entry.isFolder()) {
        icon->setTag("glossy_icon");
        icon->setFont(&m_fontSmall);
        icon->setTitle(entry.title);
        icon->setTitleId(entry.titleId);
        icon->setFocusable(true);
        icon->setCornerRadius(m_theme.iconCornerRadius);
        icon->setBaseColor(m_theme.iconDefault);
        icon->setAccessibilityLabel(entry.title);
        auto& i18n = nxui::I18n::instance();
        icon->setAccessibilityRole(i18n.tr("accessibility.roles.folder", "folder"));
        icon->setAccessibilityHint(i18n.tr(
            "folder.open_hint", "A to open. Plus for folder options. Y to move."));
        const std::uint32_t folderId = entry.folderId;
        icon->setOnActivate([this, folderId]() {
            requestOpenFolder(folderId);
        });
        icon->setFolderCoverTitleId(entry.folderCoverTitleId);
        icon->setFolderShowCover(m_config.folderShowCover);
        icon->setFolderStyleIndex(m_config.folderStyle);
        icon->setFolderColorIndex(entry.folderColorIndex);
        icon->setFolderLogo(folderLogoTexture(entry.folderId));
        icon->setFolderPreviewCount(entry.folderPreviewCount);
        icon->setGridSpan(entry.widgetColumns, entry.widgetRows);
        const bool tallPosterTile = switchu::widgets::isTallPosterGameTile(
            entry.widgetColumns, entry.widgetRows);
        icon->setPosterFrame(
            (preferSingleRowPosters() || tallPosterTile)
            && SteamGridDbManager::hasPoster(entry.titleId));
        const bool landscapeTile = switchu::widgets::isLandscapeWideGameTile(
            entry.widgetColumns, entry.widgetRows);
        // Queue decode only — applyFolderCovers attaches art inside folder chrome.
        if (m_appLayoutMode == AppLayoutMode::Grid
            && (landscapeTile || tallPosterTile)
            && (SteamGridDbManager::hasPoster(entry.titleId)
                || SteamGridDbManager::hasGridWide(entry.titleId)
                || SteamGridDbManager::hasHeroPresentation(entry.titleId))) {
            ensureGameArtwork(entry.titleId);
        }
        icon->setWideGameTextures(nullptr, nullptr);
        icon->setTallGamePoster(nullptr);
        // Cover texture is applied in applyFolderCoversToIcons (poster-aware).
        return icon;
    }

    icon->setTag("glossy_icon");
    icon->setFont(&m_fontNormal);
    icon->setTitle(entry.title);
    icon->setTitleId(entry.titleId);
    icon->setAccessibilityLabel(entry.title);
    auto& i18n = nxui::I18n::instance();
    icon->setAccessibilityRole(entry.isGameCard()
        ? i18n.tr("accessibility.roles.game_card", "game card")
        : i18n.tr("accessibility.roles.game", "game"));
    icon->setAccessibilityHint(entry.isLaunchable()
        ? i18n.tr("accessibility.hints.game_launchable", "A to launch. Plus for options. Y to move. ZL or ZR to change page.")
        : i18n.tr("accessibility.hints.game_blocked", "A to show why this item is blocked."));
    applyThumbnailsToIcon(*icon);
    // Texture is set by IconStreamer::onPageChanged() — not here.
    icon->setCornerRadius(m_theme.iconCornerRadius);
    icon->setLoadingColor(m_theme.cursorNormal);
    icon->setIsGameCard(entry.isGameCard());
    icon->setGameCardTexture(&m_gameCardTex);
    icon->setGiftTexture(&m_giftTex);
    icon->setNotLaunchable(!entry.isLaunchable());
    const bool gifted = m_giftStore.isGifted(entry.titleId);
    if (gifted) {
        applyGiftPresentation(*icon, entry.titleId, entry.title);
    } else {
        icon->setGifted(false);
        {
            const bool tallPosterTile = switchu::widgets::isTallPosterGameTile(
                entry.widgetColumns, entry.widgetRows);
            icon->setPosterFrame(
                (preferSingleRowPosters() || tallPosterTile)
                && SteamGridDbManager::hasPoster(entry.titleId));
        }
        icon->setGridSpan(entry.widgetColumns, entry.widgetRows);
        const bool landscapeTile = switchu::widgets::isLandscapeWideGameTile(
            entry.widgetColumns, entry.widgetRows);
        const bool tallTile = switchu::widgets::isTallPosterGameTile(
            entry.widgetColumns, entry.widgetRows);
        if (m_appLayoutMode == AppLayoutMode::Grid
            && (landscapeTile || tallTile)) {
            const auto artwork = m_gameArtwork.find(entry.titleId);
            if (artwork != m_gameArtwork.end()) {
                if (landscapeTile)
                    icon->setWideGameTextures(artwork->second.hero.get(),
                                              artwork->second.logo.get());
                else
                    icon->setWideGameTextures(nullptr, nullptr);
                if (tallTile)
                    icon->setTallGamePoster(artwork->second.poster.get());
                else
                    icon->setTallGamePoster(nullptr);
            } else {
                icon->setWideGameTextures(nullptr, nullptr);
                icon->setTallGamePoster(nullptr);
            }
        } else {
            icon->setWideGameTextures(nullptr, nullptr);
            icon->setTallGamePoster(nullptr);
        }
    }

#ifdef SWITCHU_MENU
    // Gifts are not launchable → never show a suspend ring on a wrapped tile.
    if (!gifted && m_launcher.suspendedTitleId() != 0 &&
        entry.titleId == m_launcher.suspendedTitleId())
        icon->setSuspended(true);
    else
        icon->setSuspended(false);

    GlossyIcon* raw = icon.get();
    icon->setOnActivate([this, raw]() {
        AppEntry* appEntry = nullptr;
        const int entryIndex = findTitleIndex(raw->titleId());
        if (entryIndex >= 0)
            appEntry = &m_model.at(entryIndex);
        activateApplication(raw, appEntry, raw->titleId(), raw->title());
    });
#else
    icon->setOnActivate([this]() {
        m_audio.playSfx(Sfx::Activate);
    });
#endif
    return icon;
}

// What the next return from a title decodes ahead (presentInitialFrame): the
// sidebar's custom dir and pack, the adjust, the glyphs' pack. True: it changed.
bool WiiUMenuApp::saveSidebarMemo(const std::string& packId) {
    const std::string custom = iconsDirectoryForPack(packId);
    const std::string fallback = switchu::icons::isThemePackId(packId)
        ? std::string(switchu::icons::kDefaultPackId) : packId;
    const switchu::icons::HslAdjust& hsl = m_sidebar.iconHslAdjust();
    char hslLine[96];
    std::snprintf(hslLine, sizeof(hslLine), "%d %.9g %.9g %.9g %d %d", hsl.enabled ? 1 : 0,
                  hsl.hue, hsl.sat, hsl.light, hsl.flatten ? 1 : 0, hsl.grayscale ? 1 : 0);
    const std::string memo = custom + "\n" + fallback + "\n" + hslLine + "\n" + packId + "\n";
    if (memo == m_sidebarMemoText)
        return false;
    m_sidebarMemoText = memo;
    std::ofstream(kSidebarMemoPath, std::ios::trunc) << memo;
    return true;
}

void WiiUMenuApp::buildGrid() {
    reloadThemePresets();
    applyAutoThemeConfig();

    m_activePresetName = m_config.themePreset;

    // If automatic day/night switching is enabled, let it pick the startup
    // preset before any widget is built, so the correct theme is applied in one
    // pass instead of rebuilding after the fact. evaluate() consumes the current
    // phase, so onUpdate won't re-trigger until the phase actually changes.
    {
        const auto snapshot = m_clockService.refresh();
        if (auto desired = m_autoTheme.evaluate(snapshot)) {
            if (ThemePreset* picked = findPresetPtr(*desired)) {
                m_activePresetName = *desired;
                m_config.themePreset = *desired;
                useThemeSound(*picked, false);
            }
        }
    }

    ThemePreset* preset = findPresetPtr(m_activePresetName);
    if (!preset) {
        m_activePresetName = "builtin:Default Light";
        preset = findPresetPtr(m_activePresetName);
    }
    if (!preset) {
        m_activePresetName = "Default Light";
        preset = findPresetPtr(m_activePresetName);
    }

    if (preset)
        m_activePresetName = preset->id.empty() ? preset->name : preset->id;

    m_activeColors = preset->colors;
    m_activeMode = preset->mode;

    m_effectivePreset = buildEffectiveThemePreset();
    m_theme = m_effectivePreset.toTheme();

    m_background = std::make_shared<WaraWaraBackground>();
    m_homeLayout.orientation = m_config.homeOrientation;
    m_background->setRect(m_homeLayout.contentCanvas());
    applyThemeResources(m_effectivePreset);

    GridLayoutMetrics gridMetrics = computeGridLayoutMetrics();

    // Compact empty pads before making icons when booting into single-row.
    // Do NOT call applyDisplayModel here — it wires focus callbacks that touch
    // titlePill/cursor/backdrop before those widgets exist (boot crash).
    if (!m_allApps.empty())
        m_model = buildRootFolderModel();

    const auto iconBuildStarted = std::chrono::steady_clock::now();
    std::vector<std::shared_ptr<GlossyIcon>> icons;
    std::vector<std::uint64_t> titleIds;
    icons.reserve(m_model.count());
    titleIds.reserve(m_model.count());
    for (int i = 0; i < m_model.count(); ++i) {
        icons.push_back(makeIcon(m_model.at(i)));
        titleIds.push_back(m_model.at(i).isApplication() ? m_model.at(i).titleId : 0);
    }
    m_iconStreamer.reconcileTitleIds(titleIds);
    DebugLog::log("[init] grid icon objects built count=%d in %ldms layout=%d",
                  m_model.count(),
                  static_cast<long>(std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::steady_clock::now() - iconBuildStarted).count()),
                  static_cast<int>(m_appLayoutMode));

    m_grid = std::make_shared<IconGrid>();
    m_homeLayout.orientation = m_config.homeOrientation;
    m_grid->setRect(homeGridRect());
    // Snap to the saved layout immediately — morphing Grid→Line on HOME return
    // briefly showed the grid under/after the leave splash.
    m_grid->setLayoutMode(m_appLayoutMode, false);
    // The grid starts from IconGrid's own default (teleport), so the configured
    // mode has to be applied here too: without it the first page changes after
    // boot ignored the Translate setting until a rebuild happened to fix it.
    m_grid->setPageTransition(m_config.pageTransitionMode);
    m_grid->setup(std::move(icons),
                  activeGridColumns(),
                  activeGridRows(),
                  gridMetrics.cellW, gridMetrics.cellH,
                  gridMetrics.padX, gridMetrics.padY);
    m_grid->setLayoutMode(m_appLayoutMode, false);
    // Defer syncSingleRowPosterPresentation until after leave-session restore
    // so folder-peek warm uses the real focus (not index 0).

    m_cursor = std::make_shared<SelectionCursor>();
    m_cursor->setInstantMotion(m_config.cursorMotionMode == 1);

    m_clock = std::make_shared<DateTimeWidget>();
    m_clock->setSize(150, 70);
    m_clock->setMarginTop(ui::kMargin);
    m_clock->setFont(&m_fontNormal);
    m_clock->setSmallFont(&m_fontSmall);
    m_clock->setClockService(&m_clockService);
    m_clock->setUse12HourClock(m_config.clockUse12Hour);
    m_clock->setCornerRadius(m_theme.cellCornerRadius);
    m_clock->setForceLiquidGlass(true);
    m_clock->setBlurEnabled(false);

    m_layoutFlip = std::make_shared<LayoutFlipButton>();
    m_layoutFlip->setTheme(&m_theme);
    m_layoutFlip->setClock(m_clock.get());
    m_layoutFlip->setCornerRadius(m_theme.cellCornerRadius);
    m_layoutFlip->setIconFont(&m_fontMaterial);
    m_layoutFlip->setMaterialCodepoint(0xE8F0); // view_module
    syncLayoutFlipState();
    // The pack's tint, before anything bakes it in. reloadSidebarIcons() loads
    // the glyphs: below, or after the first frame when coming back from a title.
    applyActivePackHslToSidebar();
    m_layoutFlip->setOnActivate([this]() {
        // HOME and open folders — Minus also flips (session-only in folders).
        if (m_editMode || leaveSplashActive())
            return;
        if (m_layoutTransition.kind != LayoutTransitionKind::Idle)
            return;
        if (m_dialog && m_dialog->isActive())
            return;
        m_retainLayoutFlipFocus = true;
        m_audio.playSfx(Sfx::Navigate);
        toggleAppLayoutMode();
    });

    m_orientationBtn = std::make_shared<OrientationButton>();
    m_orientationBtn->setTheme(&m_theme);
    m_orientationBtn->setIconFont(&m_fontMaterial);
    m_orientationBtn->setMaterialCodepoint(0xE577); // screen_rotation
    syncOrientationButtonState();
    m_orientationBtn->setOnActivate([this]() {
        if (m_editMode || leaveSplashActive())
            return;
        if (m_dialog && m_dialog->isActive())
            return;
        if (!m_config.homeOrientationButton)
            return;
        m_audio.playSfx(Sfx::Navigate);
        cycleHomeOrientation();
    });
    m_orientationBtn->setVisible(false);

    m_battery = std::make_shared<BatteryWidget>();
    m_battery->setMarginTop(ui::kMargin);
    m_battery->setMarginRight(ui::kMargin);
    m_battery->setSize(70, 70);
    m_battery->setFont(&m_fontSmall);
    m_battery->setCornerRadius(m_theme.cellCornerRadius);
    m_battery->setForceLiquidGlass(true);
    m_battery->setBlurEnabled(false);
    m_battery->setOnActivate([this]() {
        if (m_editMode || leaveSplashActive())
            return;
        m_audio.playSfx(Sfx::Activate);
        openQuickSettings();
    });

    m_network = std::make_shared<NetworkWidget>();
    m_network->setSize(70, 70);
    m_network->setOnActivate([this]() {
        if (m_editMode || leaveSplashActive())
            return;
        m_audio.playSfx(Sfx::Activate);
        m_pendingNetConnect = true; // the console's own screen to connect (or test)
    });
    m_network->setCornerRadius(m_theme.cellCornerRadius);
    m_network->setForceLiquidGlass(true);
    m_network->setBlurEnabled(false);
    m_network->setVisible(false); // until the top bar shows (placeNetworkPill)

    m_profileLock = std::make_shared<ProfileLockButton>();
    m_profileLock->setSize(kProfileLockWidth, kProfileLockHeight);
    m_profileLock->setMinWidth(kProfileLockWidth);
    m_profileLock->setMinHeight(kProfileLockHeight);
    m_profileLock->setShrink(0.f);
    m_profileLock->setMarginTop(ui::kMargin);
    m_profileLock->setMarginLeft(ui::kMargin);
    m_profileLock->setCornerRadius(m_theme.cellCornerRadius);
    m_profileLock->setTheme(&m_theme);
    m_profileLock->setOnActivate([this]() {
        m_audio.playSfx(Sfx::Activate);
        openProfileCarousel();
    });

    m_musicChip = std::make_shared<MusicChipButton>();
    m_musicChip->setCornerRadius(m_theme.cellCornerRadius);
    m_musicChip->setTheme(&m_theme);
    m_musicChip->setBars(m_musicBars.data(), static_cast<int>(m_musicBars.size()));
    m_musicChip->setVisible(false); // until the top bar shows (placeMusicChip)
    m_musicChip->setOnActivate([this]() {
        if (m_editMode || leaveSplashActive())
            return;
        m_audio.playSfx(Sfx::Activate);
        openQuickSettings(true); // the music player
    });

    loadProfiles(!m_fastReturnRequested);

    m_titlePill = std::make_shared<TitlePillWidget>();
    m_titlePill->setPosition(0, 630.f);
    m_titlePill->setFont(&m_fontNormal);
    m_titlePill->setPadding(9.f, 22.f, 9.f, 22.f);
    m_titlePill->setForceLiquidGlass(true);
    m_titlePill->setBlurEnabled(false);

    m_pageIndicator = std::make_shared<PageIndicator>();
    m_pageIndicator->placeOnCanvas(1280.f, 685.f);
    m_pageIndicator->setTheme(&m_theme);
    m_pageIndicator->setForceLiquidGlass(true);
    m_pageIndicator->setBlurEnabled(false);

    m_launchAnim = std::make_shared<LaunchAnimation>();

    m_folderZoom = std::make_shared<FolderZoom>();
    m_folderZoom->setRect(m_homeLayout.contentCanvas());

    m_userSelect = std::make_shared<OverlayDialog>();
    m_userSelect->cursor().setInstantMotion(m_config.cursorMotionMode == 1);
    m_userSelect->setFont(&m_fontNormal);
    m_userSelect->setSmallFont(&m_fontSmall);
    m_userSelect->setTheme(&m_theme);
    m_userSelect->setAccessibilitySpeechPreferences(m_config.accessibilitySpeakHints,
                                                    m_config.accessibilitySpeakPosition);
    m_userSelect->onNavigateSfx([this]() { m_audio.playSfx(Sfx::Navigate); });
    m_userSelect->onActivateSfx([this]() { m_audio.playSfx(Sfx::Activate); });
    m_userSelect->onCloseSfx([this]() { m_audio.playSfx(Sfx::ModalHide); });
    m_userSelect->onAccessibilityAnnouncement([this](const std::string& text) {
        m_accessibility.announce(text);
    });
    m_userSelect->onAccessibilityStructuredAnnouncement([this](const std::string& context,
                                                               const std::string& position,
                                                               const std::string& summary,
                                                               bool forceRepeat,
                                                               bool forceContext) {
        m_accessibility.announceStructuredFocus(context, position, summary, forceRepeat, forceContext);
    });

    m_dialog = std::make_shared<OverlayDialog>();
    m_dialog->cursor().setInstantMotion(m_config.cursorMotionMode == 1);
    m_dialog->setFont(&m_fontNormal);
    m_dialog->setSmallFont(&m_fontSmall);
    m_dialog->setIconFont(&m_fontMaterial);
    m_dialog->setTheme(&m_theme);
    m_dialog->setAccessibilitySpeechPreferences(m_config.accessibilitySpeakHints,
                                                m_config.accessibilitySpeakPosition);
    m_dialog->onNavigateSfx([this]() { m_audio.playSfx(Sfx::Navigate); });
    m_dialog->onActivateSfx([this]() { m_audio.playSfx(Sfx::Activate); });
    m_dialog->onCloseSfx([this]() { m_audio.playSfx(Sfx::ModalHide); });
    m_dialog->onAccessibilityAnnouncement([this](const std::string& text) {
        m_accessibility.announce(text);
    });
    m_dialog->onAccessibilityStructuredAnnouncement([this](const std::string& context,
                                                           const std::string& position,
                                                           const std::string& summary,
                                                           bool forceRepeat,
                                                           bool forceContext) {
        m_accessibility.announceStructuredFocus(context, position, summary, forceRepeat, forceContext);
    });

    m_contextMenu = std::make_shared<ContextMenu>();
    m_contextMenu->setFont(&m_fontNormal);
    m_contextMenu->setSmallFont(&m_fontSmall);
    m_contextMenu->setIconFont(&m_fontMaterial);
    m_contextMenu->setTheme(&m_theme);
    m_contextMenu->onNavigate([this]() { m_audio.playSfx(Sfx::Navigate); });
    m_contextMenu->onActivate([this]() { m_audio.playSfx(Sfx::Activate); });
    m_contextMenu->onClose([this]() {
        m_audio.playSfx(Sfx::ModalHide);
        if (!(m_dialog && m_dialog->isActive()) &&
            isCurrentFocusableWidget(m_contextMenuReturnFocus)) {
            m_suppressNextNavigateSfx = true;
            focusManager().setFocus(m_contextMenuReturnFocus);
        }
        m_contextMenuReturnFocus = nullptr;
        updateCursor();
    });

    m_progressDialog = std::make_shared<ProgressDialog>();
    m_progressDialog->setFont(&m_fontNormal);
    m_progressDialog->setSmallFont(&m_fontSmall);
    m_progressDialog->setTheme(&m_theme);

    // ponytail: PoloNX's Lock view and Sign-in stay built but never created:
    // the fork keeps its own lock screen (with m_lockScreen null every one of
    // their paths returns early). Flip this to bring theirs back.
    constexpr bool kPoloLockScreen = false;
    if (kPoloLockScreen) {
        m_lockAuthStore.load(switchu::lockauth::modeFromInt(m_config.lockAuthMode));
        if (m_lockAuthStore.failsafeCleared()) {
            m_config.lockAuthMode = 0;
            queueConfigSave();
            m_lockAuthStore.acknowledgeFailsafe();
            DebugLog::log("[lockauth] failsafe cleared Sign-in in settings");
        } else if (m_lockAuthStore.isEnabled()) {
            m_config.lockAuthMode = static_cast<int>(m_lockAuthStore.mode());
        } else {
            m_config.lockAuthMode = 0;
        }

        m_lockScreen = std::make_shared<LockScreen>();
        m_lockScreen->setFonts(&m_fontNormal, &m_fontSmall);
        applyLockScreenClockFont();
        m_lockScreen->setTheme(&m_theme);
        m_lockScreen->setClockService(&m_clockService);
        m_lockScreen->setUse12HourClock(m_config.clockUse12Hour);
        m_lockScreen->setTransition(static_cast<LockScreen::Transition>(
            std::clamp(m_config.lockScreenTransition, 0, 3)));
        m_lockScreen->setZoomDir(m_config.lockScreenZoomDir);
        m_lockScreen->setWipeDir(m_config.lockScreenWipeDir);
        m_lockScreen->setAuthGate([this](bool resume) -> bool {
            if (!m_lockAuthStore.isEnabled())
                return true;
            m_lockAuthFlow = LockAuthFlow::Unlock;
            m_lockAuthResumeIntent = resume;
            if (!beginLockAuthOverlayOrPassword(m_lockAuthStore.mode(), resume))
                return true; // no UI available — allow unlock rather than soft-brick
            return false;
        });
        m_lockScreen->setBackdropDrawer([this](nxui::Renderer& ren, float dy, float opacity, float scale) {
            if (m_background)
                m_background->renderShifted(ren, dy, opacity, scale);
        });
        m_lockScreen->setOnUnlocking([this]() {
            // HOME chrome returns under the Lock plane (Dissolve/Zoom fade; Curtain/Wipe cover).
            if (m_bgLayer) m_bgLayer->setVisible(true);
            if (m_contentLayer) m_contentLayer->setVisible(true);
            setAppLayoutMode(m_config.appLayoutMode);
            syncLayoutFlipState();
            // Park the blue ring on the destination tile immediately (teleport).
            // Otherwise Translate mode morphs from the full-screen Lock focusRect.
            beginForcedCursorTeleport();
            m_leaveCaptureLockCursor = true;
            if (m_cursor)
                m_cursor->setVisible(false);
            restoreFocusAfterLock();
            snapCursorToFocus();
        });
        m_lockScreen->setOnEnterSettled([this]() {
            // Enter finished — tuck HOME chrome away; live wallpaper stays on bgLayer.
            if (m_contentLayer)
                m_contentLayer->setVisible(false);
            if (m_cursor)
                m_cursor->setVisible(false);
        });
        // Parental (PlayGuard): Unlock → HOME is always allowed (browse only).
        // Resume / launch still require the stock PIN via pctlauth.
        m_lockScreen->setOnUnlocked([this]() {
            if (m_parentalLockActive) {
                DebugLog::log("[pctl] Unlock → HOME (play still gated until PIN on resume/launch)");
    #ifdef SWITCHU_MENU
                switchu::menu::smi_cmd::parentalDismissLock();
    #endif
            }
            m_parentalLockActive = false;
            finishExitLockView(false);
        });
        m_lockScreen->setOnResume([this]() {
            if (m_parentalLockActive) {
                requestParentalUnlock(switchu::smi::ParentalAuthMode::Resume);
                return;
            }
            finishExitLockView(true);
        });
    }

    app().renderer().setBoxWireframeEnabled(m_showWireframe);

    wireFocusCallback();
    m_grid->onPageSwitched([this]() {
        if (m_editMode && m_editTargetIndex >= 0) {
            const int perPage = std::max(1, m_grid->iconsPerPage());
            const int local = m_editTargetIndex % perPage;
            m_editTargetIndex = m_grid->currentPage() * perPage + local;
            if (m_editTargetIndex >= m_model.count())
                m_editTargetIndex = std::max(0, m_model.count() - 1);
            if (m_editGhostIcon)
                m_editGhostTargetRect = m_grid->gridSpanRect(
                    m_editTargetIndex,
                    m_editGhostIcon->gridSpanColumns(),
                    m_editGhostIcon->gridSpanRows());
        }
        // Stream icon textures for the new page / focused single-row tile.
        int page = 0, pageSize = 1;
        if (m_appLayoutMode == AppLayoutMode::DynamicLine) {
            page = std::max(0, m_grid->focusedGlobalIndex());
            pageSize = 1;
        } else {
            page = m_grid->currentPage();
            pageSize = std::max(1, m_grid->iconsPerPage());
        }
        m_iconStreamer.onPageChanged(page, pageSize, app().gpu(), app().renderer(),
                                     m_grid->allIcons());
        auto* target = m_grid->focusManager().current();
        if (target)
            focusManager().setFocus(target);
        updateCursor();
    });

    // Prefer the leave-frame session from the last title launch/resume so the
    // live UI matches the splash. System applets do not rewrite that cache.
    // LockScreen wake must not restore HOME leave session under the Lock cover.
    bool restoredLeaveSession = false;
#ifdef SWITCHU_MENU
    if (m_leaveSession.valid && !m_startLocked) {
        restoreLeaveSession();
        restoredLeaveSession = true;
    } else if (m_launcher.suspendedTitleId() != 0) {
        int initialPage = 0;
        int suspendedIndex = findTitleIndex(m_launcher.suspendedTitleId());
        if (suspendedIndex >= 0 && m_grid->iconsPerPage() > 0)
            initialPage = suspendedIndex / m_grid->iconsPerPage();
        if (initialPage > 0)
            m_grid->setPage(initialPage);
    }
#endif

    // After focus/page restore: poster frames + budgeted folder peeks (±4).
    if (m_grid) {
        const auto posterSyncStarted = std::chrono::steady_clock::now();
        syncSingleRowPosterPresentation(false);
        // Under splash, keep full streamer radius so neighbours warm while
        // covered; soft-land arms at handoff. No-splash return arms here.
        if (preferSingleRowPosters()
            && m_fastReturnRequested && !leaveSplashActive()) {
            paceShelfAfterOverlayClose();
        }
        // Fast-return without a leave-splash hold still needs the fill armed.
        if (m_armFolderCoverFillAfterSplash && !leaveSplashActive()) {
            m_armFolderCoverFillAfterSplash = false;
            m_pendingFolderCoverFill = false;
            m_folderCoverFillDelayFrames = 0;
            m_pendingFolderCoverNext = 0;
            m_pendingFolderCoverSkipRadius = -1;
            m_frameTapStatus.probe(0.f, 0.f);
            if (m_frameTapLightActive || m_frameTapStatus.viewerConnected())
                clearFolderCoversForFrameTapLight();
            else
                warmFolderCompositesEarly();
        }
        DebugLog::log("[init] single-row poster sync in %ldms focus=%d peeksOwned=%u pendingFill=%d armAfterSplash=%d",
                      static_cast<long>(std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::steady_clock::now() - posterSyncStarted).count()),
                      m_grid->focusedGlobalIndex(),
                      static_cast<unsigned>(m_folderPeekCache.size()),
                      m_pendingFolderCoverFill ? 1 : 0,
                      m_armFolderCoverFillAfterSplash ? 1 : 0);
    }

    const bool fastReturn = m_fastReturnRequested;
    if (fastReturn) {
        // Application updates once before presenting its first frame. Two ticks
        // keep sidebar uploads off the pre-first-frame critical path.
        m_deferredInitialAssetFrames = 2;
        DebugLog::log("[init] return path: deferring initial icon/sidebar uploads");
    } else if (m_grid) {
        // Load textures for the initial visible page.
        int page = 0, pageSize = 1;
        if (m_appLayoutMode == AppLayoutMode::DynamicLine) {
            page = std::max(0, m_grid->focusedGlobalIndex());
            pageSize = 1;
        } else {
            page = m_grid->currentPage();
            pageSize = std::max(1, m_grid->iconsPerPage());
        }
        m_iconStreamer.onPageChanged(page, pageSize, app().gpu(), app().renderer(),
                                     m_grid->allIcons());
    }

    if (fastReturn) {
        for (auto& icon : m_grid->allIcons())
            icon->forceVisible();
        // Placeholders cover progressively loaded artwork, so do not keep an
        // already usable HOME scene hidden behind the old opaque fade.
        m_returnFadeTimer = 0.f;
    } else if (m_appLayoutMode == AppLayoutMode::DynamicLine) {
        // Single-row boot: skip appear-from-zero so the outline ring and
        // centred tile are readable on first paint.
        for (auto& icon : m_grid->allIcons())
            icon->forceVisible();
    } else {
        // The first visible page can animate again: the black-screen issue was
        // caused by a blocking GPU icon-upload wait, not by the appear tween.
        m_grid->startAppearAnimation();
    }
    if (m_tutorialStartupFade) {
        m_tutorialStartupFadeTimer = kTutorialStartupFadeDur;
        const std::uint64_t freq = armGetSystemTickFreq();
        m_tutorialStartupFadeDeadlineTick =
            armGetSystemTick() + static_cast<std::uint64_t>(
                kTutorialStartupFadeDur * static_cast<float>(freq));
    } else {
        m_tutorialStartupFadeDeadlineTick = 0;
    }

    SidebarManager::Actions sidebarActions;
#ifdef SWITCHU_MENU
    sidebarActions.onAlbum = [this]() {
        leaveToNative([this]() { m_launcher.launchAlbum(); });
    };
    sidebarActions.onMiiEditor = [this]() {
        leaveToNative([this]() { m_launcher.launchMiiEditor(); });
    };
    // Sidebar Controllers = Change Grip/Order (stock shortcut). Wired Comm stays
    // under Settings → Controllers (#215).
    sidebarActions.onControllers = [this]() {
        leaveToNative([this]() { m_launcher.launchControllerPairing(); });
    };
#else
    sidebarActions.onAlbum       = [this]() { m_audio.playSfx(Sfx::Activate); };
    sidebarActions.onMiiEditor   = [this]() { m_audio.playSfx(Sfx::Activate); };
    sidebarActions.onControllers = [this]() { m_audio.playSfx(Sfx::Activate); };
#endif
    sidebarActions.onSettings = [this]() { openSettings(); };
    sidebarActions.onSleep = [this]() {
        if (!m_dialog) return;
        auto& i18n = nxui::I18n::instance();
        m_audio.playSfx(Sfx::ModalShow);
        m_dialogReturnFocus = focusManager().current();
        std::vector<OverlayDialog::ButtonDef> buttons;
        if (m_config.lockScreenEnabled) {
            buttons.push_back({i18n.tr("power.lock", "Lock"), [this]() {
                m_audio.playSfx(Sfx::ConfirmPositive);
                enterLockView(false);
            }, true, 0xE897}); // lock
        }
        buttons.push_back({i18n.tr("power.sleep", "Sleep"), [this]() {
#ifdef SWITCHU_MENU
            m_audio.playSfx(Sfx::ConfirmPositive);
            m_launcher.enterSleep();
#else
            m_audio.playSfx(Sfx::ConfirmPositive);
            app().requestExit();
#endif
        }, true, 0xE3A8}); // brightness_3
        buttons.push_back({i18n.tr("power.reboot", "Reset"), [this]() {
#ifdef SWITCHU_MENU
            m_audio.playSfx(Sfx::ConfirmPositive);
            m_launcher.reboot();
#else
            m_audio.playSfx(Sfx::ConfirmPositive);
            app().requestExit();
#endif
        }, true, 0xF053}); // restart_alt
        buttons.push_back({i18n.tr("power.off", "Off"), [this]() {
#ifdef SWITCHU_MENU
            m_audio.playSfx(Sfx::ConfirmPositive);
            m_launcher.shutdown();
#else
            m_audio.playSfx(Sfx::ConfirmPositive);
            app().requestExit();
#endif
        }, true, 0xE8AC}); // power_settings_new
        m_dialog->show(
            i18n.tr("power.title", "Power"),
            i18n.tr("power.choose_action", "Choose a power action."),
            std::move(buttons),
            0,
            {}
        );
        focusManager().setFocus(m_dialog.get());
    };
    sidebarActions.onMiiverse = [this]() { openThemeShop(); };

    sidebarActions.onStartMove = [this](AppletButton* button) { startSidebarMove(button); };
    m_sidebar.build(app().gpu(), app().renderer(), SD_ASSETS, sidebarActions);
    refreshSidebarApps(false);
    configureDynamicLineNavigation();
    if (!fastReturn)
        reloadSidebarIcons();
    // Apply the saved per-pack tint / contrast follow to the freshly built
    // sidebar so a boot never shows chrome-tinted icons unless asked for.
    syncColourIconContrast();
    if (fastReturn) {
        // The sidebar's icons are decoded on a worker and the deferred pass
        // (reloadSidebarIcons) only uploads them. Same pack and adjust as last
        // time: that started with the process (presentInitialFrame). Otherwise
        // it starts here, and the next start knows.
        const std::string packId = resolvedIconPackId();
        const std::string custom = iconsDirectoryForPack(packId);
        const std::string fallback = switchu::icons::isThemePackId(packId)
            ? std::string(switchu::icons::kDefaultPackId) : packId;
        const switchu::icons::HslAdjust hsl = m_sidebar.iconHslAdjust();
        if (saveSidebarMemo(packId)) {
            m_sidebarPredecode = m_threadPool.submit(
                [this, custom, fallback, hsl, early = m_earlyAssets]() {
                    // One decode at a time fills the sidebar's list.
                    if (early.valid())
                        early.wait();
                    m_sidebar.predecodeAssets(SD_ASSETS, custom, fallback, hsl);
                });
        }
    }

    wireGlobalActions();
    applyTheme();

    auto& root = rootBox();
    root.clearChildren();

    m_bgLayer = std::make_shared<nxui::Box>();
    m_bgLayer->setRect(m_homeLayout.contentCanvas());
    m_bgLayer->setTag("bgLayer");
    m_bgLayer->setWireframeEnabled(false);
    m_bgLayer->addChild(m_background);
    m_steamGridDbBackdrop = std::make_shared<SteamGridDbBackdrop>(
        app().gpu(), app().renderer(), &m_threadPool);
    m_steamGridDbBackdrop->setEnabled(m_config.steamGridDbEnabled);
    m_steamGridDbBackdrop->setLayoutMode(m_appLayoutMode);
    applySteamGridDbHeroPresentation();
    syncSteamGridDbLogoArea();

    m_contentLayer = std::make_shared<nxui::Box>();
    m_contentLayer->setRect(m_homeLayout.contentCanvas());
    m_contentLayer->setTag("contentLayer");
    m_contentLayer->setWireframeEnabled(false);

    m_folderBackdrop = std::make_shared<FolderBackdrop>();
    m_folderBackdrop->setRect(m_homeLayout.contentCanvas());
    m_folderBackdrop->setVisible(false);

    m_folderHeader = std::make_shared<nxui::GlassPanel>();
    m_folderHeader->setRect({410.f, 78.f, 460.f, 58.f});
    m_folderHeader->setCornerRadius(22.f);
    m_folderHeader->setLiquidGlassEnabled(true);
    m_folderHeader->setForceLiquidGlass(true);
    m_folderHeader->setBlurEnabled(false);
    m_folderHeader->setVisible(false);
    m_folderHeaderLabel = std::make_shared<nxui::Label>("");
    // nxui child rectangles are screen-space; using {18, 6} placed this
    // label outside its bubble in the upper-left corner.
    m_folderHeaderLabel->setRect({428.f, 84.f, 424.f, 46.f});
    m_folderHeaderLabel->setFont(&m_fontNormal);
    m_folderHeaderLabel->setScale(0.66f);
    m_folderHeaderLabel->setMultiline(true);
    m_folderHeaderLabel->setLineSpacing(1.0f);
    m_folderHeaderLabel->setHAlign(nxui::Label::HAlign::Center);
    m_folderHeaderLabel->setVAlign(nxui::Label::VAlign::Center);
    m_folderHeader->addChild(m_folderHeaderLabel);

    m_topHud = std::make_shared<nxui::Box>(nxui::Axis::ROW);
    m_topHud->setRect(m_homeLayout.topHud());
    m_topHud->setTag("topHud");
    m_topHud->setWireframeEnabled(false);
    m_topHud->setJustifyContent(nxui::JustifyContent::SPACE_BETWEEN);
    m_topHud->setAlignItems(nxui::AlignItems::FLEX_START);
    m_topHud->addChild(m_profileLock);
    m_topHud->addChild(m_clock);
    m_topHud->addChild(m_battery);
    m_topHud->layout();
    placeBarCorners(-1.f);
    placeLayoutFlipButton();
    // Flip/battery are visible only after HUD layout — rewire the full strip.
    configureDynamicLineNavigation();

    m_leftSidebar = std::make_shared<nxui::Box>(nxui::Axis::COLUMN);
    m_leftSidebar->setTag("leftSidebar");
    m_leftSidebar->setWireframeEnabled(false);
    for (auto& btn : m_sidebar.leftButtons())
        m_leftSidebar->addChild(btn);

    m_rightSidebar = std::make_shared<nxui::Box>(nxui::Axis::COLUMN);
    m_rightSidebar->setTag("rightSidebar");
    m_rightSidebar->setWireframeEnabled(false);
    for (auto& btn : m_sidebar.rightButtons())
        m_rightSidebar->addChild(btn);

    m_contentLayer->addChild(m_folderBackdrop);
    // Keep live SteamGridDB artwork above the folder's frozen transition
    // snapshot, while still placing it behind every interactive HOME widget.
    m_contentLayer->addChild(m_steamGridDbBackdrop);
    m_contentLayer->addChild(m_folderZoom);
    m_contentLayer->addChild(m_grid);
    m_contentLayer->addChild(m_folderHeader);
    m_contentLayer->addChild(m_leftSidebar);
    m_contentLayer->addChild(m_rightSidebar);
    m_contentLayer->addChild(m_topHud);
    // Sibling of topHud (not nested) so clock layout stays unchanged and the
    // flip control remains independently focusable / tappable.
    if (m_layoutFlip)
        m_contentLayer->addChild(m_layoutFlip);
    if (m_musicChip)
        m_contentLayer->addChild(m_musicChip);
    if (m_orientationBtn)
        m_contentLayer->addChild(m_orientationBtn);
    m_contentLayer->addChild(m_network);
    m_contentLayer->addChild(m_titlePill);
    m_contentLayer->addChild(m_pageIndicator);

    m_overlayLayer = std::make_shared<nxui::Box>();
    m_overlayLayer->setRect({0, 0, 1280, 720});
    m_overlayLayer->setTag("overlayLayer");
    m_overlayLayer->setWireframeEnabled(false);
    m_overlayLayer->addChild(m_cursor);
    m_overlayLayer->addChild(m_userSelect);

    createSettings();
    createThemeShop();
    createGameOptions();
    m_steamGridDbPicker = std::make_shared<SteamGridDbPickerScreen>(
        app().gpu(), app().renderer(), m_threadPool);
    m_steamGridDbPicker->setFont(&m_fontNormal);
    m_steamGridDbPicker->setSmallFont(&m_fontSmall);
    m_steamGridDbPicker->setTheme(&m_theme);
    m_steamGridDbPicker->setCanvasSize(m_homeLayout.logicalW(), m_homeLayout.logicalH());
    m_steamGridDbPicker->onClosed([this]() {
        if (m_gameOptions && m_gameOptions->isActive())
            focusManager().setFocus(m_gameOptions.get());
        else if (m_folderOptions && m_folderOptions->isActive())
            focusManager().setFocus(m_folderOptions.get());
        else if (m_settings && m_settings->isActive())
            focusManager().setFocus(m_settings.get());
        // Even under an options overlay, arm shelf pace so closing back to
        // HOME does not inherit a cold preload window.
        paceShelfAfterOverlayClose();
    });
    m_heroCustomize = std::make_shared<HeroCustomizeScreen>(
        app().gpu(), app().renderer());
    m_heroCustomize->setFont(&m_fontNormal);
    m_heroCustomize->setSmallFont(&m_fontSmall);
    m_heroCustomize->setTheme(&m_theme);
    m_heroCustomize->setCanvasSize(m_homeLayout.logicalW(), m_homeLayout.logicalH());
    m_heroCustomize->onClosed([this]() {
        if (m_gameOptions && m_gameOptions->isActive())
            focusManager().setFocus(m_gameOptions.get());
        else if (m_folderOptions && m_folderOptions->isActive())
            focusManager().setFocus(m_folderOptions.get());
    });
    m_heroCustomize->onSaved([this](std::uint64_t titleId) {
        if (m_steamGridDbBackdrop)
            m_steamGridDbBackdrop->invalidateArtworkCaches();
        showFocusedSteamGridDbArtwork(true);
        if (m_gameOptions && m_gameOptions->isActive()
            && m_gameOptionsTitleId == titleId) {
            std::error_code ec;
            const bool hasHero = std::filesystem::exists(
                SteamGridDbManager::heroPath(titleId), ec);
            ec.clear();
            const bool hasLogo = std::filesystem::exists(
                SteamGridDbManager::logoPath(titleId), ec);
            m_gameOptions->refreshArtworkPresence(
                hasHero, hasLogo, SteamGridDbManager::hasIcon(titleId),
                SteamGridDbManager::hasPoster(titleId),
                SteamGridDbManager::hasGridWide(titleId),
                SteamGridDbManager::hasHeroPresentation(titleId),
                SteamGridDbManager::hasGridSquare(titleId));
            m_gameOptions->requestToast(nxui::I18n::instance().tr(
                "game.steamgriddb.hero_saved", "Hero crop saved."));
        } else if (m_folderOptions && m_folderOptions->isActive()
                   && isFolderTitleId(titleId)
                   && folderIdFromTitleId(titleId) == m_folderOptionsId) {
            if (const auto* folder = m_folderStore.find(m_folderOptionsId)) {
                FolderOptionsScreen::FolderInfo info;
                info.id = folder->id;
                info.name = folder->name;
                info.itemCount = static_cast<int>(folder->titleCount());
                info.colorIndex = folder->colorIndex;
                info.gridLabel = folderGridLabel(*folder);
                info.styleIndex = m_config.folderStyle;
                info.showCover = m_config.folderShowCover;
                const auto tile = gameGridSize(titleId, AppLayoutMode::Grid);
                if (tile.columns == 2 && tile.rows == 1) info.tileSizeIndex = 1;
                else if (tile.columns == 4 && tile.rows == 2) info.tileSizeIndex = 2;
                else if (tile.columns == 2 && tile.rows == 2) info.tileSizeIndex = 3;
                else if (tile.columns == 2 && tile.rows == 3) info.tileSizeIndex = 4;
                else info.tileSizeIndex = 0;
                info.hasCustomIcon = SteamGridDbManager::hasIcon(titleId);
                info.hasCustomSquareCover = SteamGridDbManager::hasGridSquare(titleId);
                info.hasCustomPoster = SteamGridDbManager::hasPoster(titleId);
                info.hasCustomPosterWide = SteamGridDbManager::hasGridWide(titleId);
                {
                    std::error_code ec;
                    info.hasCustomLogo = std::filesystem::exists(
                        SteamGridDbManager::logoPath(titleId), ec);
                    ec.clear();
                    info.hasCustomHero = std::filesystem::exists(
                        SteamGridDbManager::heroPath(titleId), ec);
                }
                info.hasHeroPresentation =
                    SteamGridDbManager::hasHeroPresentation(titleId);
                info.overrideTitleHeroes =
                    folder->overrideTitleHeroes && info.hasCustomHero;
                info.logoFace = folder->logoFace;
                const auto coverId = resolveFolderCoverTitleId(
                    *folder, preferSingleRowPosters());
                info.cover = folderCoverTexture(coverId, preferSingleRowPosters());
                m_folderOptions->setFolder(info);
            }
            m_folderOptions->requestToast(nxui::I18n::instance().tr(
                "game.steamgriddb.hero_saved", "Hero crop saved."));
        }
    });
    if (m_overlayLayer)
        m_overlayLayer->addChild(m_heroCustomize);
    m_steamGridDbPicker->onSearch([this]() { editSteamGridDbPickerQuery(); });
    m_steamGridDbPicker->onApply(
        [this](const SteamGridDbManager::BrowseResult& browse,
               const SteamGridDbManager::Candidate& candidate) {
            applySteamGridDbCandidate(browse, candidate);
        });
    m_steamGridDbPicker->onPickGame(
        [this](const SteamGridDbManager::BrowseResult& browse,
               const SteamGridDbManager::GameMatch& match) {
            if (browse.titleId == 0 || match.id <= 0) return;
            if (m_steamGridDbApplyFuture.valid() || m_steamGridDb.running())
                return;
            if (m_overlayLayer && m_steamGridDbPicker) {
                m_overlayLayer->removeChild(m_steamGridDbPicker.get());
                m_overlayLayer->addChild(m_steamGridDbPicker);
            }
            // Prefer the picker's durable search string over a possibly-empty
            // browse.query after list/artwork transitions.
            const std::string query = !m_steamGridDbPicker->query().empty()
                ? m_steamGridDbPicker->query()
                : (!browse.query.empty() ? browse.query : browse.title);
            m_steamGridDbPicker->showLoading(browse.titleId, browse.title, query,
                                             browse.kind, true);
            m_steamGridDbPicker->setMessage("Loading artwork for " + match.name + "...",
                                            true);
            focusManager().setFocus(m_steamGridDbPicker.get());
            ++m_steamGridDbBrowseGeneration;
            m_steamGridDbBrowseFutureGeneration = m_steamGridDbBrowseGeneration;
            if (m_steamGridDbBrowseFuture.valid())
                m_steamGridDbRetiredBrowses.push_back(std::move(m_steamGridDbBrowseFuture));
            m_steamGridDbBrowseFuture = std::async(std::launch::async,
                [apiKey = m_config.steamGridDbApiKey, browse, match, query]() {
                    return SteamGridDbManager::browseGame(
                        apiKey, browse.titleId, browse.title, query,
                        browse.kind, match.id, match.name);
                });
        });
    // Picker is added after folder/game options so it paints above them; show
    // path also re-parents it to the top of the overlay stack.
    createFolderOptions();
    m_overlayLayer->addChild(m_steamGridDbPicker);
    createControllerTest();

    m_lockAuthOverlay = std::make_shared<switchu::lockauth::LockAuthOverlay>();
    m_lockAuthOverlay->setFonts(&m_fontNormal, &m_fontSmall);
    m_lockAuthOverlay->setTheme(&m_theme);
    m_lockAuthOverlay->setCanvasSize(m_homeLayout.logicalW(), m_homeLayout.logicalH());
    m_lockAuthOverlay->setStore(&m_lockAuthStore);
    m_lockAuthOverlay->setOnSfx([this](bool ok) {
        m_audio.playSfx(ok ? Sfx::Activate : Sfx::ModalShow);
    });
    m_lockAuthOverlay->setOnDone([this](auto action) {
        handleLockAuthDone(action);
    });

    m_overlayLayer->addChild(m_contextMenu);
    m_overlayLayer->addChild(m_dialog);
    m_overlayLayer->addChild(m_progressDialog);
    if (m_lockScreen)
        m_overlayLayer->addChild(m_lockScreen);
    m_overlayLayer->addChild(m_lockAuthOverlay);
    m_overlayLayer->addChild(m_launchAnim);

    root.addChild(m_bgLayer);
    root.addChild(m_contentLayer);
    root.addChild(m_overlayLayer);

#ifdef SWITCHU_MENU
    // Folder leave-restore must run after HUD/header/sidebars exist so
    // requestOpenFolder can capture the frosted root backdrop correctly.
    if (m_leaveRestoreFolderId != 0) {
        const std::uint32_t folderId = m_leaveRestoreFolderId;
        const std::uint64_t focusId = m_leaveRestoreFolderFocus;
        m_leaveRestoreFolderId = 0;
        m_leaveRestoreFolderFocus = 0;
        requestOpenFolder(folderId, focusId);
        DebugLog::log("[leave] folder restore capture armed id=%u", folderId);
    }

    // Prefer suspended → leave-restored title → last opened → first tile.
    // Always re-pin after the HUD/nav wire so chrome strip setup cannot leave
    // D-pad on a spatial orphan.
    {
        std::uint64_t pin = 0;
#ifdef SWITCHU_MENU
        pin = m_launcher.suspendedTitleId();
#endif
        if (pin == 0 && restoredLeaveSession && m_grid) {
            if (auto* cur = m_grid->focusManager().current();
                cur && cur->tag() == "glossy_icon")
                pin = static_cast<GlossyIcon*>(cur)->titleId();
        }
        ensureHomeTitleFocus(pin);
    }
#else
    ensureHomeTitleFocus(0);
#endif
    if (m_appLayoutMode == AppLayoutMode::DynamicLine && m_grid) {
        for (auto& icon : m_grid->allIcons()) {
            if (icon)
                icon->forceVisible();
        }
    }
    applyHomeOrientationState(false);
    updateCursor();
    {
        std::uint64_t focusedTid = 0;
        if (auto* cur = focusManager().current();
            cur && cur->tag() == "glossy_icon")
            focusedTid = static_cast<GlossyIcon*>(cur)->titleId();
        DebugLog::log("[focus] boot focus ready layout=%d cur=%s gridIdx=%d tid=%016lX",
                      static_cast<int>(m_appLayoutMode),
                      focusManager().current()
                          ? focusManager().current()->tag().c_str() : "<none>",
                      m_grid ? m_grid->focusedGlobalIndex() : -1,
                      static_cast<unsigned long>(focusedTid));
    }
    showFocusedSteamGridDbArtwork();
    m_themeRenderDebugFrames = 12;

    if (m_layoutDirty)
        saveMenuLayout();
}

std::string WiiUMenuApp::resolveSoundPresetId(const std::string& preset) const {
    std::string effectivePreset = preset;
    if (!isPackageSoundPreset(effectivePreset) && effectivePreset != kBuiltInSoundPreset) {
        DebugLog::log("[audio] preset '%s' blocked, using '%s' instead",
                      effectivePreset.c_str(),
                      kBuiltInSoundPreset);
        return kBuiltInSoundPreset;
    }

    if (!isPackageSoundPreset(effectivePreset))
        return effectivePreset;

    if (!resolveThemeSoundBase(installedThemePathFromPackagePreset(effectivePreset)).empty()) {
        DebugLog::log("[audio] package preset '%s' resolved from install directory", effectivePreset.c_str());
        return effectivePreset;
    }

    for (const auto& themePreset : m_allPresets) {
        if (themePreset.source != ThemePresetSource::InstalledPackage || themePreset.installPath.empty())
            continue;
        if (themePreset.id != effectivePreset && themePreset.soundPreset != effectivePreset)
            continue;
        return effectivePreset;
    }

    DebugLog::log("[audio] package preset '%s' unavailable, using '%s' instead",
                  effectivePreset.c_str(),
                  kBuiltInSoundPreset);
    return kBuiltInSoundPreset;
}

void WiiUMenuApp::loadSoundPreset(const std::string& preset, bool sfx, bool music) {
    std::string effectivePreset = preset;
    const bool useBuiltInBase = (effectivePreset == kBuiltInSoundPreset);
    const std::string builtInBase = std::string(SD_ASSETS) + "/sounds/" + kBuiltInSoundPreset;

    std::string base;
    if (!useBuiltInBase) {
        base = resolveThemeSoundBase(installedThemePathFromPackagePreset(effectivePreset));

        for (const auto& themePreset : m_allPresets) {
            if (!base.empty())
                break;
            if (themePreset.source != ThemePresetSource::InstalledPackage || themePreset.installPath.empty())
                continue;
            if (themePreset.id != effectivePreset && themePreset.soundPreset != effectivePreset)
                continue;

            base = resolveThemeSoundBase(themePreset.installPath);
            break;
        }
    }

    if (base.empty()) {
        if (isPackageSoundPreset(effectivePreset)) {
            base = installedThemePathFromPackagePreset(effectivePreset);
        } else {
            base = std::string(SD_ASSETS) + "/sounds/" + effectivePreset;
        }
    }
    DebugLog::log("[audio] Loading preset '%s' from %s", effectivePreset.c_str(), base.c_str());

    const bool hasCustomSfx = directoryExists(base + "/sfx");
    const bool hasCustomMusic = directoryExists(base + "/music");
    const std::string musicBase = hasCustomMusic ? base : builtInBase;
    const std::string preferredSfxBase = (!useBuiltInBase && hasCustomSfx) ? base : std::string();
    auto sfxPath = [&](const char* relativePath) {
        return resolveAudioOverridePath(preferredSfxBase, builtInBase, relativePath);
    };

    if (!useBuiltInBase && !hasCustomSfx) {
        DebugLog::log("[audio] preset '%s' has no custom SFX directory, using '%s' SFX fallback",
                      effectivePreset.c_str(),
                      kBuiltInSoundPreset);
    }
    if (!useBuiltInBase && !hasCustomMusic) {
        DebugLog::log("[audio] preset '%s' has no custom music, using '%s' music fallback",
                      effectivePreset.c_str(),
                      kBuiltInSoundPreset);
    }

    if (sfx) {
    m_audio.loadSfx(Sfx::Navigate,        sfxPath("sfx/navigation.wav"));
    m_audio.loadSfx(Sfx::Activate,        sfxPath("sfx/activation.wav"));
    m_audio.loadSfx(Sfx::PageChange,      sfxPath("sfx/tab_transition.wav"));
    m_audio.loadSfx(Sfx::ModalShow,       sfxPath("sfx/show_modal.wav"));
    m_audio.loadSfx(Sfx::ModalHide,       sfxPath("sfx/hide_modal.wav"));
    m_audio.loadSfx(Sfx::LaunchGame,      sfxPath("sfx/launch_game.wav"));
    m_audio.loadSfx(Sfx::ThemeToggle,     sfxPath("sfx/toggle_on.wav"));
    m_audio.loadSfx(Sfx::ToggleOff,       sfxPath("sfx/toggle_off.wav"));
    m_audio.loadSfx(Sfx::SliderUp,        sfxPath("sfx/slider_up.wav"));
    m_audio.loadSfx(Sfx::SliderDown,      sfxPath("sfx/slider_down.wav"));
    m_audio.loadSfx(Sfx::ConfirmPositive, sfxPath("sfx/confirm.wav"));
    m_audio.loadSfx(Sfx::Volume,          sfxPath("sfx/volume.wav"));
    m_audio.loadSfx(Sfx::GiftUnwrap,      sfxPath("sfx/gift.wav"));
    }
    if (!music)
        return;

    // Seed the user drop folder so it shows up on the SD even before anyone
    // copies tracks in. Preset music under sounds/<preset>/music still loads.
    ensureUserMusicDirectory();

    const std::string presetMusicDir = musicBase + "/music";
    const auto presetLib = loadMusicLibraryFromDir(m_audio, presetMusicDir);
    if (presetLib.tracks == 0) {
        DebugLog::log("[audio] No music directory for preset '%s' (%s)",
                      effectivePreset.c_str(), presetMusicDir.c_str());
    } else {
        DebugLog::log("[audio] Loaded %zu preset music tracks (%zu albums) from %s",
                      presetLib.tracks, presetLib.albums, presetMusicDir.c_str());
    }

    // Always also scan the official user library. Keep sounds/wiiu/music working
    // for anyone who already dropped files there.
    const auto userLib = loadMusicLibraryFromDir(m_audio, kUserMusicDir);
    if (userLib.tracks > 0) {
        DebugLog::log("[audio] Loaded %zu user music tracks (%zu albums) from %s",
                      userLib.tracks, userLib.albums, kUserMusicDir);
    }

    if (!m_config.musicPlaylistOrder.empty())
        m_audio.applyPlaylistOrder(m_config.musicPlaylistOrder);
    m_audio.setShuffle(m_config.musicShuffle);
    m_audio.setRepeatMode(static_cast<MusicRepeatMode>(
        std::clamp(m_config.musicRepeatMode, 0, 2)));
    DebugLog::log("[audio] Music library total=%zu (preset=%zu user=%zu)",
                  presetLib.tracks + userLib.tracks,
                  presetLib.tracks,
                  userLib.tracks);
}

void WiiUMenuApp::persistMusicPlaybackState(bool updateEnabledFlag) {
    m_config.musicTrackIndex = m_audio.currentIndex();
    m_config.musicTrackKey = m_audio.currentTrackKey();
    m_config.musicPositionSeconds = m_audio.positionSeconds();
    m_config.musicShuffle = m_audio.shuffle();
    m_config.musicRepeatMode = static_cast<int>(m_audio.repeatMode());
    m_config.musicPlaylistOrder = m_audio.playlistOrderKeys();
    if (updateEnabledFlag)
        m_config.musicEnabled = m_audio.isPlaying();
}

void WiiUMenuApp::resumeMenuMusicAfterReturn() {
    m_audio.setMusicFade(1.f);
    m_musicFadeActive = false;
    // A title can exit behind the lock screen: start the music on unlock instead.
    if (m_lockScreenActive && !lockAllowsLocalMusic()) {
        m_musicWasPlayingBeforeSleep = m_config.musicEnabled;
        return;
    }
    // Already-playing BGM must not Mix_PlayMusic again — that restarts the
    // decoder and sounds like a skip when HOME only dismisses an overlay.
    if (localMusicWanted() && m_audio.trackCount() > 0 && !m_audio.isPlaying())
        m_audio.play();
}


std::string WiiUMenuApp::themeSoundFor(const ThemePreset& preset) const {
    // A theme without songs of its own plays HOME's (the Wii U set).
    return resolveSoundPresetId(preset.soundPreset.empty() ? std::string(kBuiltInSoundPreset)
                                                           : preset.soundPreset);
}

void WiiUMenuApp::changeSoundPreset(const std::string& preset) {
    const std::string effectivePreset = resolveSoundPresetId(preset);
    if (m_presetChangePending && effectivePreset == m_pendingSoundPreset) {
        DebugLog::log("[audio] Preset change skipped; '%s' is already pending",
                      effectivePreset.c_str());
        return;
    }

    if (m_audioStarted && effectivePreset == m_loadedSoundPreset) {
        DebugLog::log("[audio] Preset change skipped; '%s' is already active",
                      effectivePreset.c_str());
        return;
    }

    m_audio.stop();
    m_audio.clearTracks();
    m_audio.clearSfx();

    m_presetChangePending = true;
    m_pendingSoundPreset = effectivePreset;
    m_audioFuture = m_threadPool.submit([this, effectivePreset]() {
        loadSoundPreset(effectivePreset);
    });
}

#ifdef SWITCHU_MENU
void WiiUMenuApp::refreshAppList() {
    DebugLog::log("[refresh] starting async app list fetch");

    if (m_editMode)
        exitEditMode();

    if (m_asyncRefreshPending) {
        DebugLog::log("[refresh] already in progress, queueing another pass");
        m_refreshQueued = true;
        return;
    }

    if (m_launchAnim && m_launchAnim->isPlaying()) m_launchAnim->stop();
    if (m_userSelect && m_userSelect->isActive()) m_userSelect->hide();

    m_refreshPrevPage = m_grid ? m_grid->currentPage() : 0;
    m_refreshPrevFocusTitleId = 0;
    if (m_grid) {
        // finalizeRefresh() rebuilds every icon object, so the grid's focus
        // manager falls back to the first slot. Remember what was focused and
        // put it back, otherwise the cursor visibly jumps to slot 1 shortly
        // after boot while the user is already browsing.
        if (auto* focused = m_grid->focusManager().current())
            if (focused->tag() == "glossy_icon")
                m_refreshPrevFocusTitleId =
                    static_cast<GlossyIcon*>(focused)->titleId();
    }
    m_asyncRefreshPending = true;
    m_refreshQueued = false;

    m_appLoader.startAsync(m_threadPool);
}

void WiiUMenuApp::finalizeRefresh() {
    DebugLog::log("[refresh] finalizing (GPU upload)");
    m_asyncRefreshPending = false;

    GridModel refreshedModel;
    IconStreamer refreshedStreamer;
    if (!m_appLoader.finalize(refreshedModel, refreshedStreamer)) {
        DebugLog::log("[refresh] failed; preserving the current grid");
        m_refreshCooldownFrames = 20;
        return;
    }
    DebugLog::log("[refresh] found %d apps", refreshedModel.count());

    if (gridModelsRefreshEquivalent(m_model, refreshedModel)) {
        DebugLog::log("[refresh] unchanged, keeping existing grid");
        m_refreshCooldownFrames = 20;
        if (m_layoutDirty)
            saveMenuLayout();
        return;
    }

    // Nothing moved, came or went: say the new things on the tiles there are.
    // Rebuilding them all for that showed as a hitch, 2 s after a delete.
    // (Launching reads m_model at the press, so it gets the new data too.)
    if (m_grid && gridModelsSameTiles(m_model, refreshedModel)
        && static_cast<int>(m_grid->allIcons().size()) == m_model.count()) {
        int updated = 0;
        for (int i = 0; i < m_model.count(); ++i) {
            const AppEntry& now = refreshedModel.at(i);
            if (appEntriesRefreshEquivalent(m_model.at(i), now))
                continue;
            if (updated++ == 0)
                DebugLog::log("[refresh] data changed tid=%016lX flags %08X->%08X name=%d user=%d",
                              static_cast<unsigned long>(now.titleId),
                              m_model.at(i).viewFlags, now.viewFlags,
                              m_model.at(i).title != now.title ? 1 : 0,
                              m_model.at(i).userRequired != now.userRequired ? 1 : 0);
            m_model.at(i) = now;
            const auto& icon = m_grid->allIcons()[static_cast<std::size_t>(i)];
            if (!icon || !now.isApplication())
                continue;
            icon->setTitle(now.title);
            icon->setAccessibilityLabel(now.title);
            icon->setIsGameCard(now.isGameCard());
            icon->setNotLaunchable(!now.isLaunchable());
        }
        DebugLog::log("[refresh] updated %d tiles in place", updated);
        m_refreshPrevFocusTitleId = 0;
        m_refreshCooldownFrames = 20;
        if (m_layoutDirty)
            saveMenuLayout();
        return;
    }
    // Say what moved, for the log: the first place that is not what it was.
    for (int i = 0; i < std::min(m_model.count(), refreshedModel.count()); ++i) {
        const AppEntry& was = m_model.at(i);
        const AppEntry& now = refreshedModel.at(i);
        if (appEntriesSameTile(was, now))
            continue;
        DebugLog::log("[refresh] tiles differ at %d: %016lX %dx%d -> %016lX %dx%d", i,
                      static_cast<unsigned long>(was.titleId), was.widgetColumns, was.widgetRows,
                      static_cast<unsigned long>(now.titleId), now.widgetColumns, now.widgetRows);
        break;
    }

    // Keep already-uploaded textures mapped by title. Destroying and
    // rebuilding the complete streamer here forced a GPU idle and made every
    // icon reappear progressively after even a one-title catalogue change.
    // The refreshed compressed bytes were fetched on the worker already; move
    // those in as well so newly added titles do not need a second SD read.
    m_iconStreamer.reconcileCatalog(std::move(refreshedStreamer));

    // Drop focus pointers into icons that applyDisplayModel is about to replace.
    for (const auto& icon : m_grid->allIcons()) {
        focusManager().invalidateWidget(icon.get());
        m_grid->focusManager().invalidateWidget(icon.get());
    }
    m_editBoundIcon = nullptr;
    m_editSourceIcon = nullptr;

    const std::uint64_t focusId = m_refreshPrevFocusTitleId;
    m_refreshPrevFocusTitleId = 0;
    if (m_openFolderId != 0) {
        applyDisplayModel(buildOpenFolderModel(m_openFolderId), focusId, false,
                          {}, true);
        m_refreshCooldownFrames = 20;
        if (m_layoutDirty) saveMenuLayout();
        DebugLog::log("[refresh] folder view restored folder=%u", m_openFolderId);
        return;
    }

    // Layout-aware rebuild (compacts empty pads in single-row).
    applyDisplayModel(buildRootFolderModel(), focusId, false, {}, true);
    if (m_appLayoutMode == AppLayoutMode::Grid && m_refreshPrevPage > 0)
        m_grid->setPage(m_refreshPrevPage);

    int page = 0, pageSize = 1;
    if (m_appLayoutMode == AppLayoutMode::DynamicLine) {
        page = std::max(0, m_grid->focusedGlobalIndex());
        pageSize = 1;
    } else {
        page = m_grid->currentPage();
        pageSize = std::max(1, m_grid->iconsPerPage());
    }
    m_iconStreamer.onPageChanged(page, pageSize, app().gpu(), app().renderer(),
                                 m_grid->allIcons());

    for (auto& icon : m_grid->allIcons())
        icon->forceVisible();
    focusManager().setFocus(m_grid->focusManager().current());

    m_refreshCooldownFrames = 20;
    applyTheme();
    if (m_layoutDirty)
        saveMenuLayout();
    DebugLog::log("[refresh] done, %d icons page=%d layout=%d",
                  m_model.count(), page, static_cast<int>(m_appLayoutMode));
}

#endif

namespace {
// Read by the watchdog thread; static so it never outlives what it reads.
std::atomic<std::uint64_t> g_uiHeartbeat{0};
std::atomic<const char*> g_uiStage{"start"};

void startUiWatchdog() {
    static std::atomic<bool> started{false};
    if (started.exchange(true))
        return;
    // A libnx thread, not std::thread: detach() throws here and aborted the menu
    // on every boot. It runs until the process ends.
    static Thread watchdog;
    if (R_FAILED(threadCreate(&watchdog, [](void*) {
        constexpr int kStuckSeconds = 4;
        std::uint64_t last = g_uiHeartbeat.load();
        int still = 0;
        bool reported = false;
        for (;;) {
            svcSleepThread(1'000'000'000ULL);
            const std::uint64_t now = g_uiHeartbeat.load();
            if (now != last) {
                if (reported)
                    DebugLog::log("[watchdog] HOME moving again after %ds", still);
                last = now;
                still = 0;
                reported = false;
                continue;
            }
            if (++still >= kStuckSeconds && !reported) {
                reported = true;
                DebugLog::log("[watchdog] HOME stuck for %ds in %s", still, g_uiStage.load());
            }
        }
    }, nullptr, nullptr, 0x10000, 0x2C, -2)))
        return;
    threadStart(&watchdog);
}
} // namespace

void WiiUMenuApp::onUpdate(float dt) {
    g_uiHeartbeat.fetch_add(1, std::memory_order_relaxed);
    // Input was dispatched just before: a placement A that root's A did not
    // see (it moved focus, so the dispatch stopped there) must not swallow
    // the next press.
    m_editPlacementConsumedA = false;
    startUiWatchdog();
    pumpSaves(); // going to sleep too: what changed just before is written
    if (m_systemAsleep) {
        // Console is asleep. Application stopped presenting frames, so the only
        // work left is reading the wake notification: the frame work in
        // onUpdateAwake() kept the console warm for the whole sleep otherwise.
        if (m_sleepHoldSec > 0.f) {
            m_sleepHoldSec -= dt;
            // Still presenting during the hold — keep Lock enter tweens moving
            // so power→sleep can show the chosen transition before frames stop.
            if (m_lockAuthOverlay && m_lockAuthOverlay->isActive())
                m_lockAuthOverlay->update(dt);
            if (m_lockScreen && m_lockScreen->isActive())
                m_lockScreen->update(dt);
            nxui::AnimationManager::instance().update(dt);
            if (m_sleepHoldSec <= 0.f) {
                m_sleepHoldSec = 0.f;
                DebugLog::log("[lock] sleep: hold done, stopping presents");
                app().setSleeping(true);
            }
            return;
        }
        pollSleepNotifications();
        return;
    }

    const std::uint64_t start = armGetSystemTick();
    if (m_lockScreen)
        m_lockScreen->tickRelease(dt);

    onUpdateAwake(dt);
    m_profUpdateEndTick = armGetSystemTick();
    m_frameOnUpdateMs = static_cast<float>(armTicksToNs(m_profUpdateEndTick - start)) / 1e6f;
}

void WiiUMenuApp::enterScreenOff() {
    if (m_screenOff)
        return;
    DebugLog::log("[power] screen off: music keeps playing");
    m_screenOff = true;
    m_screenOffSilence = 0.f;
    // Also without a lock set up: nothing below may see presses made in the dark.
    if (!m_lockScreenActive)
        showLockScreen(m_lockGameBackdrop);
    app().requestFullRate();
}

void WiiUMenuApp::leaveScreenOff() {
    if (!m_screenOff)
        return;
    DebugLog::log("[power] screen on");
    m_screenOff = false;
    app().setRenderEnabled(true);
    app().requestFullRate();
    m_lockIdleTimer = 0.f;
    refreshLockClock();
    if (!lockScreenApplies())
        unlockLockScreen();
}

void WiiUMenuApp::enterSystemSleep() {
    if (m_systemAsleep)
        return;
    m_audio.setSpectrumEnabled(false);
    m_switify.setLevelsWanted(false);
    m_youtube.setLevelsWanted(false);
    // The music stopped in the dark. The wake path takes it from here.
    m_screenOff = false;
    app().setRenderEnabled(true);
    m_systemAsleep = true;
    DebugLog::log("[power] console sleeping: frames stopped, music paused");

    // Theme Shop preview workers (especially Icons HSL scrubbing) must not keep
    // decoding/uploading across sleep — overnight wake hung after swapchain
    // recreate with Icons detail still open and hundreds of in-flight primes.
    if (m_themeShop)
        m_themeShop->pausePreviewWorkForSleep();

    // Music keeps the mixer feeding the audio path for the whole sleep. The
    // wake path restores exactly what was audible before.
    // Sleep cuts the network and stops every process. Spotify going under while
    // it plays comes back broken, so it goes under paused, like the songs here.
    // (Still reconnecting from the last wake: it was playing too.)
    m_spotifyPausedForSleep = m_switify.status().playing || m_switify.status().reloading;
    if (m_spotifyPausedForSleep) {
        DebugLog::log("[power] pausing spotify for sleep");
        m_switify.send(switchu::switify::IpcCommand::Pause);
    }
    // YouTube too, for the same reason; the wake opens its song again.
    m_youtubePausedForSleep = m_youtube.status().playing;
    if (m_youtubePausedForSleep) {
        DebugLog::log("[power] pausing youtube for sleep");
        m_youtube.send(switchu::switify::IpcCommand::Pause);
    }
    m_musicWasPlayingBeforeSleep = m_audio.isPlaying();
    if (m_musicWasPlayingBeforeSleep) {
        persistMusicPlaybackState();
        m_audio.pause();
    }

    // The screen stays lit a moment after this, then comes back showing the last
    // presented frame. That frame is black (renderLockScreen), so neither the
    // lock on the way down nor HOME on the way up shows: the lock is set here and
    // is the first thing drawn on wake. onAfterPresent() finishes the handoff.
    // Also with the lock already up: its last frame (old clock, old song) was
    // what the screen came back on.
    if (lockScreenApplies()) {
        if (!m_lockScreenActive)
            showLockScreen(m_lockGameBackdrop);
        m_sleepAfterPresent = true;
        app().requestFullRate();
        return;
    }

    // Stop presenting. A loop that keeps submitting frames never lets the
    // console settle into its low-power sleep state.
    switchThemeInTheDark("sleep", true);
    app().setSleeping(true);
}

void WiiUMenuApp::leaveSystemSleep() {
    if (!m_systemAsleep)
        return;
    m_systemAsleep = false;
    m_sleepAfterPresent = false;
    m_sleepPrepare = false;
    app().setSleeping(false);
    app().requestFullRate();

    // The vi layer/swapchain goes stale across sleep: PresentQueue::acquireImage
    // would block forever and freeze the menu on the last presented frame.
    // Rebuild the swapchain before presenting again. Underscan / audio / cursor
    // are deferred a few frames — overnight Icons-page wake logged swapchain OK
    // then never reached "console awake" (likely blocked in a follow-up call).
    DebugLog::log("[power] wake: recreating swapchain");
    app().gpu().recreateSwapchain();
    DebugLog::log("[power] wake: swapchain done");

    m_wakePostSwapchainFrames = 3;
    // The hour moved on while it slept: its theme is set now, before the
    // first frame (the screen still shows the black one it went dark on).
    // A rotation at random already changed when it went to sleep.
    switchThemeInTheDark("wake", false);

    // Notifications pushed during sleep were only inspected for the wake
    // message, so re-read the catalogue and realign the screen state.
    m_refreshQueued = true;
    m_deferredRefreshFrames = std::max(m_deferredRefreshFrames, 3);
    DebugLog::log("[power] console awake: presentation resumed");

    // Normally already up since enterSystemSleep(); keeps a lock that was
    // opened over a suspended title resuming it on unlock.
    // The dock state may have changed during the sleep: the TV needs no lock.
    if (lockScreenApplies())
        showLockScreen(m_lockScreenActive && m_lockResumeOnUnlock);
    else if (m_lockScreenActive)
        unlockLockScreen();
}

bool WiiUMenuApp::lockScreenApplies() const {
    return m_config.lockScreenEnabled
        && (m_lockPasswordSet || !switchu::consoleIsDocked());
}

void WiiUMenuApp::showLockScreen(bool resumeOnUnlock) {
    m_lockScreenActive = true;
    m_lockResumeOnUnlock = resumeOnUnlock;
    m_lockGameBackdrop = resumeOnUnlock;
    m_lockResumePending = false;
    m_lockFade = 1.f;
    m_lockPresses.reset();
    m_lockIdleTimer = 0.f;
    m_lockMusicKeep = false;
    m_lockAnnouncePending = true;
    m_lockTask = LockTask::Unlock;
    if (m_lockPasswordSet)
        m_lockPassword.startUnlock(switchu::lockpw::length(), switchu::lockpw::check);
    // Nothing moves but the clock: about 10 Hz until the next press
    // (updateLockMusic lifts this for the bars).
    app().setIdlePresentStride(6);
    if (m_fontLock.ptSize() == 0) {
        const std::string fontPath = m_loadedRegularFontPath.empty()
            ? std::string(SD_ASSETS) + "/fonts/DejaVuSans.ttf"
            : m_loadedRegularFontPath;
        // "pl:shared" is no file: the system font opens from memory. Without
        // this the clock fell back to the 24 pt font drawn 3x (blurry).
        if (fontPath != "pl:shared"
            || !nxui::shared_fonts::loadUiFont(m_fontLock, app().gpu(), app().renderer(), 96))
            m_fontLock.load(app().gpu(), app().renderer(), fontPath, 96);
    }
    // Over a title: its icon goes in the middle, like an album's sleeve.
    if (m_lockGameBackdrop) {
        const std::uint64_t id = m_launcher.suspendedTitleId();
        if (id != 0 && id != m_lockGameIconId) {
            m_lockGameIconId = id;
            m_lockGameIcon = nxui::Texture{};
            m_lockGameName.clear();
            const auto data = AppListLoader::loadIconData(id);
            if (!data.empty())
                m_lockGameIcon.loadFromMemory(app().gpu(), app().renderer(), data.data(),
                                              data.size(), 256);
            for (const auto& entry : m_allApps)
                if (entry.titleId == id) {
                    m_lockGameName = entry.title;
                    break;
                }
        }
    }
    // Over a title its own frame is the picture.
    if (!m_lockGameBackdrop && !m_config.lockPicturePath.empty() && !m_lockPicture.valid())
        m_lockPicture.loadFromFile(app().gpu(), app().renderer(), m_config.lockPicturePath, 1280);
    // The clock must be valid on the very frame the lock is presented.
    refreshLockClock();
    DebugLog::log("[lock] shown resumeOnUnlock=%d backdrop=%d picture=%d password=%d",
                  resumeOnUnlock ? 1 : 0, m_gameFrameTex.valid() ? 1 : 0,
                  m_lockPicture.valid() ? 1 : 0, m_lockPasswordSet ? 1 : 0);
}

void WiiUMenuApp::beginLockTask(LockTask task) {
    showLockScreen(false);
    m_lockTask = task;
    if (task == LockTask::MakePassword)
        m_lockPassword.startMaking();
    app().requestFullRate();
}

void WiiUMenuApp::refreshLockClock() {
    m_lockClockTimer = 0.f;
    const auto snapshot = m_clockService.refresh();
    if (!snapshot.valid)
        return;
    const auto& c = snapshot.calendar;
    char buf[64];
    if (m_config.clockUse12Hour) {
        const int hour = c.hour % 12 == 0 ? 12 : c.hour % 12;
        std::snprintf(buf, sizeof(buf), "%d:%02u %s", hour,
                      static_cast<unsigned>(c.minute), c.hour >= 12 ? "PM" : "AM");
    } else {
        std::snprintf(buf, sizeof(buf), "%02u:%02u",
                      static_cast<unsigned>(c.hour), static_cast<unsigned>(c.minute));
    }
    m_lockTimeStr = buf;

    static constexpr const char* kDayKeys[7][2] = {
        {"lockscreen.sunday", "Sunday"},       {"lockscreen.monday", "Monday"},
        {"lockscreen.tuesday", "Tuesday"},     {"lockscreen.wednesday", "Wednesday"},
        {"lockscreen.thursday", "Thursday"},   {"lockscreen.friday", "Friday"},
        {"lockscreen.saturday", "Saturday"},
    };
    const auto& day = kDayKeys[snapshot.additional.wday % 7];
    std::snprintf(buf, sizeof(buf), " %02u/%02u/%04u",
                  static_cast<unsigned>(c.day), static_cast<unsigned>(c.month),
                  static_cast<unsigned>(c.year));
    m_lockDateStr = nxui::I18n::instance().tr(day[0], day[1]) + buf;
}

void WiiUMenuApp::updateLockScreen(float dt) {
    if (!m_lockScreenActive) {
        if (m_lockFade > 0.f) {
            m_lockFade = std::max(0.f, m_lockFade - dt / 0.25f);
            if (m_lockFade <= 0.f)
                m_lockPicture = nxui::Texture{};
        }
        if (m_lockGameBackdrop) {
            // Unlocked over a suspended title: the overlay fades off its frame,
            // then the title takes the screen back. Nothing below reacts meanwhile.
            app().input().clearFrame();
#ifdef SWITCHU_MENU
            if (m_lockResumePending && m_lockFade <= 0.f) {
                m_lockResumePending = false;
                m_launcher.resumeApplication();
            }
#endif
        }
        return;
    }

    m_lockClockTimer += dt;
    m_lockClockShake += dt;
    if (m_lockClockTimer >= 1.f)
        refreshLockClock();

    // Stock rule: the same button three times in a row unlocks.
    static constexpr nxui::Button kLockButtons[] = {
        nxui::Button::A, nxui::Button::B, nxui::Button::X, nxui::Button::Y,
        nxui::Button::L, nxui::Button::R, nxui::Button::ZL, nxui::Button::ZR,
        nxui::Button::Plus, nxui::Button::Minus,
        nxui::Button::DLeft, nxui::Button::DRight, nxui::Button::DUp, nxui::Button::DDown,
        nxui::Button::LStick, nxui::Button::RStick,
    };
    m_lockPresses.tick(dt);
    m_lockPassword.update(dt);
    updateLockMusic();

    // Accessibility may still be loading on a cold start from a title.
    if (m_lockAnnouncePending && m_accessibilityReady) {
        m_lockAnnouncePending = false;
        m_accessibility.announce(m_lockTimeStr + ". " + lockPromptText(), true, true);
    }

    auto& input = app().input();
    // These three are the player's while its card is up, not part of the unlock.
    const bool musicControls = m_lockMusicShown && m_lockTask == LockTask::Unlock;
    if (musicControls) {
        if (input.isDown(nxui::Button::ZR)) {
            toggleActiveMusic();
            m_lockIdleTimer = 0.f;
            m_lockMusicKeep = true;
        } else if (input.isDown(nxui::Button::L) || input.isDown(nxui::Button::R)) {
            stepActiveMusic(input.isDown(nxui::Button::R));
            m_lockIdleTimer = 0.f;
            m_lockMusicKeep = true;
        }
    }
    if (m_screenOff || m_sleepPrepare) {
        // No unlocking in the dark; the power button brings the screen back.
        // (Nor while the lock is built before a sleep.)
        input.clearFrame();
        return;
    }
    if (m_lockTask == LockTask::Preview) {
        for (nxui::Button button : kLockButtons)
            if (input.isDown(button)) {
                unlockLockScreen();
                break;
            }
    } else if (usingLockPassword()) {
        updateLockPassword();
    } else {
        for (nxui::Button button : kLockButtons) {
            if (musicControls && (button == nxui::Button::ZR || button == nxui::Button::L
                                  || button == nxui::Button::R))
                continue;
            if (input.isDown(button)) {
                // One-press mode is A only, so a stray button does not unlock.
                if (!m_config.lockSinglePress || button == nxui::Button::A)
                    registerLockPress(static_cast<std::uint64_t>(button));
                break;
            }
        }
        // Handheld: a tap also counts as a press of its own "button".
        if (m_lockScreenActive && input.touchDown())
            registerLockPress(kLockPressTouch);
    }

    // The menu below reads input directly in many places; it must not see
    // the presses that belong to the lock screen (including the unlocking one).
    input.clearFrame();

    // Woken by accident (in a bag, say): do not leave the screen on. A connected
    // Frame Tap viewer is someone watching on purpose.
    constexpr float kLockSleepSeconds = 18.f;
    // "No auto-sleep with music": the lock screen stays lit while it plays; the
    // count starts once it pauses or stops.
    if (m_autoSleepDisabled)
        m_lockIdleTimer = 0.f;
    m_lockIdleTimer += dt;
    if (m_lockScreenActive && m_lockTask == LockTask::Unlock
        // With the option on this only darkens the screen (daemon: enterScreenOff).
        // Battery Saver prefers real sleep, even if that pauses the music.
        && (!m_lockMusicPlaying || screenOffMusicOn() || m_config.batterySaver)
        && m_lockIdleTimer >= kLockSleepSeconds) {
        m_lockIdleTimer = 0.f;
#ifdef SWITCHU_MENU
        if (!m_frameTapStatus.viewerConnected()) {
            DebugLog::log("[lock] idle: back to sleep");
            m_launcher.enterSleep();
        }
#endif
    }
}

bool WiiUMenuApp::usingLockPassword() const {
    return m_lockPasswordSet || m_lockTask == LockTask::MakePassword;
}

std::string WiiUMenuApp::lockPromptText() const {
    auto& i18n = nxui::I18n::instance();
    if (m_lockTask == LockTask::Preview)
        return i18n.tr("lockscreen.preview", "Press any button to close the preview.");
    if (!usingLockPassword())
        return m_config.lockSinglePress
            ? i18n.tr("lockscreen.press_a", "Press A to unlock")
            : i18n.tr("lockscreen.hint", "Press the same button three times.");
    using Result = LockPasswordEntry::Result;
    switch (m_lockPassword.failure()) {
        case Result::Wrong:
            return i18n.tr("lockscreen.pw_wrong", "Wrong password");
        case Result::Mismatch:
            return i18n.tr("lockscreen.pw_mismatch", "That didn't match. Make it again.");
        case Result::TooShort:
            return i18n.tr("lockscreen.pw_too_short", "At least 4 presses, then A");
        default:
            break;
    }
    switch (m_lockPassword.mode()) {
        case LockPasswordEntry::Mode::Make:
            return i18n.tr("lockscreen.pw_make", "Press the D-pad 4 to 8 times, then A");
        case LockPasswordEntry::Mode::Again:
            return i18n.tr("lockscreen.pw_again", "Press it once more to check");
        default:
            return i18n.tr("lockscreen.pw_enter", "Enter your password with the D-pad");
    }
}

void WiiUMenuApp::updateLockPassword() {
    using Result = LockPasswordEntry::Result;
    auto& input = app().input();
    static constexpr std::pair<nxui::Button, char> kDirections[] = {
        {nxui::Button::DUp, 'U'}, {nxui::Button::DDown, 'D'},
        {nxui::Button::DLeft, 'L'}, {nxui::Button::DRight, 'R'},
        {nxui::Button::LStickU, 'U'}, {nxui::Button::LStickD, 'D'},
        {nxui::Button::LStickL, 'L'}, {nxui::Button::LStickR, 'R'},
    };
    Result result = Result::None;
    for (const auto& [button, direction] : kDirections) {
        if (input.isDown(button)) {
            m_lockIdleTimer = 0.f;
            m_audio.playSfx(Sfx::Navigate);
            result = m_lockPassword.press(direction);
            break;
        }
    }
    if (input.isDown(nxui::Button::A)) {
        m_lockIdleTimer = 0.f;
        result = m_lockPassword.confirm();
    }
    if (input.isDown(nxui::Button::B)) {
        m_lockIdleTimer = 0.f;
        // Nothing left to clear: B leaves a password being made or removed.
        if (m_lockPassword.presses().empty() && m_lockTask != LockTask::Unlock) {
            unlockLockScreen();
            return;
        }
        m_lockPassword.clear();
    }

    switch (result) {
        case Result::Unlocked:
            if (m_lockTask == LockTask::RemovePassword) {
                switchu::lockpw::remove();
                setLockPasswordFlag(false);
            }
            m_audio.playSfx(Sfx::ConfirmPositive);
            unlockLockScreen();
            break;
        case Result::Made:
            if (switchu::lockpw::save(m_lockPassword.made()))
                setLockPasswordFlag(true);
            m_audio.playSfx(Sfx::ConfirmPositive);
            unlockLockScreen();
            break;
        case Result::Wrong:
        case Result::Mismatch:
        case Result::TooShort:
            m_audio.playSfx(Sfx::ModalHide);
            break;
        default:
            break;
    }
}

void WiiUMenuApp::setLockPasswordFlag(bool set) {
    m_lockPasswordSet = set;
    // A password needs the lock screen on, and it also holds on the TV.
    if (set && !m_config.lockScreenEnabled)
        m_config.lockScreenEnabled = true;
#ifdef SWITCHU_MENU
    switchu::menu::smi_cmd::setLockScreen(m_config.lockScreenEnabled, m_lockPasswordSet);
#endif
    if (m_settings) {
        m_settings->setLockScreenState(m_config.lockScreenEnabled);
        m_settings->setLockPasswordState(m_lockPasswordSet);
        m_settingsNeedRefresh = true;
    }
}

void WiiUMenuApp::registerLockPress(std::uint64_t input) {
    m_lockIdleTimer = 0.f;
    // The HOME button and taps are not a password, and a preview closes by itself.
    if (usingLockPassword() || m_lockTask == LockTask::Preview)
        return;
    m_lockPresses.press(input);
    if (m_lockPresses.complete() || m_config.lockSinglePress) {
        m_audio.playSfx(Sfx::ConfirmPositive);
        unlockLockScreen();
    } else {
        m_audio.playSfx(Sfx::Navigate);
    }
}

void WiiUMenuApp::unlockLockScreen() {
    const bool realUnlock = m_lockTask == LockTask::Unlock;
    m_lockScreenActive = false;
    m_lockMusicShown = false;
    m_lockMusicPlaying = false;
    m_lockPresses.reset();
    m_lockAnnouncePending = false;
    m_lockTask = LockTask::Unlock;
    app().setIdlePresentStride(0);
    const bool resume = m_lockResumeOnUnlock && m_launcher.suspendedTitleId() != 0;
    m_lockResumeOnUnlock = false;
    DebugLog::log("[lock] unlocked resume=%d", resume ? 1 : 0);
    resumeSpotifyAfterSleep();

    if (resume) {
        // Back to the title, not HOME: fade the overlay off its frame and
        // resume once it is gone (updateLockScreen). No HOME music either.
        m_lockGameBackdrop = true;
        m_lockResumePending = true;
        m_musicWasPlayingBeforeSleep = false;
        app().requestFullRate();
        return;
    }

    m_lockGameBackdrop = false;
    m_gameFrameTex = nxui::Texture{};
    if (m_musicWasPlayingBeforeSleep && m_config.musicEnabled)
        m_audio.play();
    m_musicWasPlayingBeforeSleep = false;

    if (realUnlock && m_config.unlockAnimation != 0 && m_grid && !hasActiveMenuOverlay()
        && m_layoutTransition.kind == LayoutTransitionKind::Idle) {
        if (m_config.unlockAnimation == 1)
            m_grid->startCascadeAnimation();
        else if (m_config.unlockAnimation == 2)
            m_grid->startAppearAnimation();
        else
            m_grid->startFadeAnimation();
    }
}

void WiiUMenuApp::renderLockScreen(nxui::Renderer& ren) {
    constexpr float kW = 1280.f;
    constexpr float kH = 720.f;
    // The last frame before the dark is what the screen comes back on: black,
    // not a lock with the time and song from when it went off.
    if (m_sleepAfterPresent || m_screenOff || m_sleepPrepare) {
        ren.drawRect({0.f, 0.f, kW, kH}, nxui::Color(0.f, 0.f, 0.f, 1.f));
        return;
    }
    if (m_lockGameBackdrop) {
        if (m_gameFrameTex.valid())
            ren.drawTexture(&m_gameFrameTex, {0.f, 0.f, kW, kH});
        else
            ren.drawRect({0.f, 0.f, kW, kH}, nxui::Color(0.f, 0.f, 0.f, 1.f));
    }
    if (m_lockFade <= 0.f)
        return;
    const float a = m_lockFade;

    // What is behind it: the title's frame (above), your picture, or what was
    // on screen, frosted. (Look from HomeNX, by PowerCmptr.)
    float dim = 0.72f;
    if (!m_lockGameBackdrop) {
        if (m_lockPicture.valid()) {
            const float tw = static_cast<float>(m_lockPicture.width());
            const float th = static_cast<float>(m_lockPicture.height());
            const float s = std::max(kW / tw, kH / th);
            const float sw = kW / s, sh = kH / s;
            ren.drawTextureSub(&m_lockPicture, {(tw - sw) * 0.5f, (th - sh) * 0.5f, sw, sh},
                               {0.f, 0.f, kW, kH}, nxui::Color::white().withAlpha(a));
            dim = 0.25f;
        } else if (ren.gpu().offscreenReady()) {
            // Painted over HOME rather than hiding its widgets, so nothing has
            // to be restored. Not during the unlock fade: the tiles fall under it.
            if (m_config.unlockAnimation != 0 && m_lockScreenActive && m_background)
                m_background->render(ren);
            ren.captureToOffscreen(false);
            ren.applyBlur(3.f, 3);
            ren.drawOffscreen(0, {0.f, 0.f, kW, kH}, nxui::Color::white().withAlpha(a));
            dim = 0.40f;
        }
    }
    ren.drawRect({0.f, 0.f, kW, kH}, nxui::Color(0.015f, 0.02f, 0.04f, dim * a));
    if (m_config.lockShapes && !m_lockGameBackdrop && m_background)
        m_background->renderShapes(ren, a);

    // Everything on it slides up as it fades.
    const float y = -(1.f - a) * 80.f;
    const nxui::Color ink(1.f, 1.f, 1.f, a);
    const nxui::Color soft(1.f, 1.f, 1.f, 0.72f * a);

    // Battery, top right. Hidden until the daemon has reported a real value.
    if (m_consoleBatteryKnown) {
        const float bw = 38.f, bh = 19.f;
        const float bx = kW - 64.f - bw, by = 34.f + y;
        ren.drawRoundedRectOutline({bx, by, bw, bh}, ink, 4.f, 2.f);
        ren.drawRect({bx + bw + 1.f, by + 6.f, 3.f, bh - 12.f}, ink);
        const int percent = std::clamp(m_consoleBatteryPercent, 0, 100);
        const nxui::Color fill = (percent <= 15 && !m_consoleBatteryCharging)
            ? nxui::Color(1.f, 0.32f, 0.28f, a)
            : (m_consoleBatteryCharging ? nxui::Color(0.35f, 0.9f, 0.45f, a) : ink);
        ren.drawRoundedRect({bx + 3.f, by + 3.f, (bw - 6.f) * (percent / 100.f), bh - 6.f},
                            fill, 2.f);
        const std::string pct = std::to_string(percent) + "%";
        const nxui::Vec2 ps = m_fontSmall.measure(pct);
        ren.drawText(pct, {bx - 10.f - ps.x, by + (bh - ps.y) * 0.5f}, &m_fontSmall, ink);
    }

    // Clock + date. The album style gives the middle to the record, and a
    // suspended title to its icon (ahead of the record): the clock goes to the
    // top left, like a phone's, with the date under it.
    const bool gameCard = m_lockGameBackdrop && m_lockGameIcon.valid()
        && !(usingLockPassword() && m_lockTask != LockTask::Preview);
    const bool album = lockAlbumStyle() && !gameCard;
    const bool topClock = album || gameCard;
    nxui::Font* big = m_fontLock.ptSize() > 0 ? &m_fontLock : &m_fontNormal;
    const float bigScale = (big == &m_fontLock ? 1.f : 3.f) * (topClock ? 0.55f : 1.f);
    const nxui::Vec2 ts = big->measure(m_lockTimeStr);
    if (topClock) {
        constexpr float kLeft = 44.f;
        const float timeY = 26.f + y;
        ren.drawText(m_lockTimeStr, {kLeft, timeY}, big, ink, bigScale);
        ren.drawText(m_lockDateStr, {kLeft + 2.f, timeY + ts.y * bigScale + 2.f}, &m_fontSmall, soft);
    } else {
        const float timeY = 210.f - ts.y * bigScale * 0.5f + y;
        ren.drawText(m_lockTimeStr, {(kW - ts.x * bigScale) * 0.5f, timeY}, big, ink, bigScale);
        const nxui::Vec2 ds = m_fontNormal.measure(m_lockDateStr);
        ren.drawText(m_lockDateStr, {(kW - ds.x) * 0.5f, timeY + ts.y * bigScale + 6.f},
                     &m_fontNormal, soft);
    }

    if (gameCard) {
        // The title's icon where the sleeve would be, its name under it.
        constexpr float kSide = 290.f;
        const nxui::Rect art{(kW - kSide) * 0.5f, 300.f - kSide * 0.5f + y, kSide, kSide};
        ren.drawRoundedRect({art.x + 6.f, art.y + 10.f, art.width, art.height},
                            nxui::Color(0.f, 0.f, 0.f, 0.40f * a), 18.f);
        ren.drawTextureRounded(&m_lockGameIcon, art, 16.f, ink);
        ren.drawRoundedRectOutline(art, nxui::Color(1.f, 1.f, 1.f, 0.18f * a), 16.f, 1.5f);
        if (!m_lockGameName.empty()) {
            constexpr float kNameW = 520.f;
            const float w = m_fontNormal.measure(m_lockGameName).x;
            const float scale = w > kNameW ? std::max(0.6f, kNameW / w) : 1.f;
            ren.pushClipRect({(kW - kNameW) * 0.5f, art.y + kSide + 12.f, kNameW, 40.f});
            ren.drawText(m_lockGameName, {(kW - w * scale) * 0.5f, art.y + kSide + 14.f},
                         &m_fontNormal, ink, scale);
            ren.popClipRect();
        }
    }

    if (m_lockMusicShown && !lockMusicHidden())
        renderLockMusic(ren, y, a, album, gameCard);

    const std::string prompt = lockPromptText();
    const nxui::Vec2 ps = m_fontNormal.measure(prompt);

    if (usingLockPassword() && m_lockTask != LockTask::Preview) {
        const bool failed = m_lockPassword.shake() > 0.f;
        const nxui::Color red(1.f, 0.5f, 0.46f, a);
        ren.drawText(prompt, {(kW - ps.x) * 0.5f, 420.f + y}, &m_fontNormal, failed ? red : ink);

        // Dots filled as it is pressed; arrows while making it, so you can see it.
        const std::size_t n = std::max<std::size_t>(m_lockPassword.dots(), 1);
        constexpr float kGap = 40.f;
        const float shake = std::sin(m_lockClockShake * 46.f) * 12.f * m_lockPassword.shake();
        const float x0 = kW * 0.5f - kGap * (static_cast<float>(n) - 1.f) * 0.5f + shake;
        const float cy = 500.f + y;
        const auto& pressed = m_lockPassword.presses();
        for (std::size_t i = 0; i < n; ++i) {
            const float x = x0 + kGap * static_cast<float>(i);
            const bool filled = i < pressed.size();
            const float grow = filled && i + 1 == pressed.size()
                ? 1.f + 0.45f * m_lockPassword.pop() : 1.f;
            if (filled && m_lockPassword.mode() == LockPasswordEntry::Mode::Make) {
                const float r = 10.f * grow;
                switch (pressed[i]) {
                    case 'U': ren.drawTriangle({x, cy - r}, {x - r, cy + r * 0.7f}, {x + r, cy + r * 0.7f}, ink); break;
                    case 'D': ren.drawTriangle({x, cy + r}, {x + r, cy - r * 0.7f}, {x - r, cy - r * 0.7f}, ink); break;
                    case 'L': ren.drawTriangle({x - r, cy}, {x + r * 0.7f, cy + r}, {x + r * 0.7f, cy - r}, ink); break;
                    default:  ren.drawTriangle({x + r, cy}, {x - r * 0.7f, cy - r}, {x - r * 0.7f, cy + r}, ink); break;
                }
            } else if (filled) {
                ren.drawCircle({x, cy}, 9.f * grow, failed ? red : ink, 24);
            } else {
                ren.drawRoundedRectOutline({x - 9.f, cy - 9.f, 18.f, 18.f},
                                           failed ? red : ink.withAlpha(0.5f * a), 9.f, 2.f);
            }
        }

        auto& i18n = nxui::I18n::instance();
        const std::string hint = m_lockTask == LockTask::Unlock
            ? i18n.tr("lockscreen.pw_hint", "B Clear")
            : m_lockPassword.mode() == LockPasswordEntry::Mode::Make
                ? i18n.tr("lockscreen.pw_hint_make", "A Done    B Clear (again to stop)")
                : i18n.tr("lockscreen.pw_hint_stop", "B Clear (again to stop)");
        const nxui::Vec2 hs = m_fontSmall.measure(hint);
        ren.drawText(hint, {(kW - hs.x) * 0.5f, 560.f + y}, &m_fontSmall, soft);
        return;
    }

    // Stock rule: only the three dots. The prompt stays for the screen reader.
    const bool singlePress = m_config.lockSinglePress && m_lockTask == LockTask::Unlock;
    if (!singlePress && m_lockTask == LockTask::Unlock) {
        for (int i = 0; i < 3; ++i) {
            const nxui::Vec2 c{kW * 0.5f + (i - 1) * 28.f, 634.f + y};
            ren.drawCircle(c, 7.f, i < m_lockPresses.count()
                ? ink : nxui::Color(1.f, 1.f, 1.f, 0.25f * a));
        }
        return;
    }

    // The prompt in a pill, with a key-cap for one press.
    constexpr float kPillH = 76.f;
    constexpr float kKeySize = 44.f;
    constexpr float kKeyGap = 16.f;
    constexpr float kPadX = 28.f;
    const float pillY = 596.f + y;
    const float contentW = (singlePress ? kKeySize + kKeyGap : 0.f) + ps.x;
    const float pillW = std::max(300.f, contentW + kPadX * 2.f);
    const float pillX = (kW - pillW) * 0.5f;
    ren.drawRoundedRect({pillX, pillY, pillW, kPillH},
                        nxui::Color(0.02f, 0.03f, 0.06f, 0.72f * a), kPillH * 0.5f);
    ren.drawRoundedRectOutline({pillX, pillY, pillW, kPillH},
                               nxui::Color(1.f, 1.f, 1.f, 0.28f * a), kPillH * 0.5f, 1.2f);
    float textX = pillX + (pillW - contentW) * 0.5f;
    if (singlePress) {
        const float keyY = pillY + (kPillH - kKeySize) * 0.5f;
        ren.drawRoundedRect({textX, keyY, kKeySize, kKeySize},
                            nxui::Color(1.f, 1.f, 1.f, 0.16f * a), 10.f);
        ren.drawRoundedRectOutline({textX, keyY, kKeySize, kKeySize},
                                   nxui::Color(1.f, 1.f, 1.f, 0.45f * a), 10.f, 1.2f);
        const nxui::Vec2 keySize = m_fontNormal.measure("A");
        ren.drawText("A", {textX + (kKeySize - keySize.x) * 0.5f,
                           keyY + (kKeySize - keySize.y) * 0.5f}, &m_fontNormal, ink);
        textX += kKeySize + kKeyGap;
    }
    ren.drawText(prompt, {textX, pillY + (kPillH - ps.y) * 0.5f}, &m_fontNormal, ink);
}

bool WiiUMenuApp::loadGameFrame(nxui::Renderer& ren) {
#ifdef SWITCHU_MENU
    constexpr std::size_t kW = 1280, kH = 720, kSize = kW * kH * 4;
    std::vector<std::uint8_t> rgba(kSize);
    bool available = false;
    const Result rc = appletGetLastApplicationCaptureImageEx(rgba.data(), rgba.size(), &available);
    if (R_FAILED(rc) || !available) {
        DebugLog::log("[gameframe] no capture rc=0x%X available=%d", rc, available ? 1 : 0);
        return false;
    }
    // Games leave alpha undefined; drawn as it comes, HOME would show through.
    for (std::size_t i = 3; i < kSize; i += 4)
        rgba[i] = 0xFF;
    const bool ok = m_gameFrameTex.loadFromPixels(app().gpu(), ren, rgba.data(), kW, kH);
    DebugLog::log("[gameframe] capture loaded=%d", ok ? 1 : 0);
    return ok;
#else
    (void)ren;
    return false;
#endif
}

void WiiUMenuApp::pollSleepNotifications() {
#ifdef SWITCHU_MENU
    AppletStorage notifySt;
    while (R_SUCCEEDED(appletPopInteractiveInData(&notifySt))) {
        switchu::smi::DaemonNotification notif{};
        s64 sz = 0;
        appletStorageGetSize(&notifySt, &sz);
        if (sz >= (s64)sizeof(notif))
            appletStorageRead(&notifySt, 0, &notif, sizeof(notif));
        appletStorageClose(&notifySt);

        if (notif.magic != switchu::smi::kNotifyMagic)
            continue;
        DebugLog::log("[power] sleep-time notify msg=%u", (unsigned)notif.msg);
        if (notif.msg == switchu::smi::MenuMessage::WakeUp) {
            leaveSystemSleep();
            // The daemon sends the battery's state right after: read here it
            // was dropped, and the lock kept the level and charging state from
            // before the sleep until the level changed again.
            break;
        }
    }
#endif
}

void WiiUMenuApp::enterLockView(bool instant) {
    if (!m_lockScreen)
        return;

    // Customize / picker re-add themselves as the last overlay child; dismiss
    // them before Lock so they cannot paint above the lock screen.
    if (m_heroCustomize && m_heroCustomize->isActive())
        m_heroCustomize->hide();
    if (m_steamGridDbPicker && m_steamGridDbPicker->isActive())
        m_steamGridDbPicker->hide();

    if (m_lockViewActive && m_lockScreen->isActive()) {
        m_lockScreen->rearmInput();
        m_lockScreen->refreshNow();
        if (m_contentLayer)
            m_contentLayer->setVisible(false);
        if (m_bgLayer)
            m_bgLayer->setVisible(true);
        focusManager().setFocus(m_lockScreen.get());
        if (m_cursor)
            m_cursor->setVisible(false);
        return;
    }

    std::string suspendedGame;
    std::vector<std::uint8_t> gameHero;
    std::vector<std::uint8_t> gameIcon;
    int iconW = 0, iconH = 0;
    const auto suspendedId = m_launcher.suspendedTitleId();
    const bool canResume = suspendedId != 0;
    if (canResume) {
        if (const AppEntry* entry = m_model.findByTitleId(suspendedId))
            suspendedGame = entry->title;
        if (m_config.steamGridDbEnabled) {
            auto hero = steamgriddb::artwork::decode(
                SteamGridDbManager::heroPath(suspendedId), 1280, 720, true);
            if (hero.width == 1280 && hero.height == 720 && !hero.rgba.empty())
                gameHero = std::move(hero.rgba);
        }
        auto compressed = AppListLoader::loadIconData(suspendedId, false);
        if (!compressed.empty()) {
            auto decoded = IconStreamer::decodeIconData(compressed);
            if (!decoded.rgba.empty() && decoded.w > 0 && decoded.h > 0) {
                gameIcon = std::move(decoded.rgba);
                iconW = decoded.w;
                iconH = decoded.h;
            }
        }
    }
    m_lockScreen->setGameArt(std::move(gameHero));
    m_lockScreen->setGameIcon(std::move(gameIcon), iconW, iconH);
    m_lockScreen->setSuspendedTitle(suspendedGame, canResume);

    if (m_consoleBatteryPercent > 0)
        m_lockScreen->setBatteryStatus(m_consoleBatteryPercent, m_consoleBatteryCharging);
    m_lockScreen->setUse12HourClock(m_config.clockUse12Hour);
    m_lockScreen->setTransition(static_cast<LockScreen::Transition>(
        std::clamp(m_config.lockScreenTransition, 0, 3)));
    m_lockScreen->setZoomDir(m_config.lockScreenZoomDir);
    m_lockScreen->setWipeDir(m_config.lockScreenWipeDir);

    m_lockReturnFocus = focusManager().current();
    m_lockReturnTitleId = 0;
    if (m_lockReturnFocus && m_lockReturnFocus->tag() == "glossy_icon")
        m_lockReturnTitleId = static_cast<GlossyIcon*>(m_lockReturnFocus)->titleId();
    if (m_lockReturnTitleId == 0 && m_grid) {
        const int idx = m_grid->focusedGlobalIndex();
        const auto& icons = m_grid->allIcons();
        if (idx >= 0 && idx < static_cast<int>(icons.size()) && icons[idx])
            m_lockReturnTitleId = icons[idx]->titleId();
    }
    m_lockViewActive = true;
    if (m_bgLayer)
        m_bgLayer->setVisible(true);
    // Keep HOME under Lock during animated enter so Curtain/Wipe/Dissolve/Zoom
    // can mirror their exit (slide/clip/fade over the real view).
    if (m_contentLayer)
        m_contentLayer->setVisible(!instant && m_lockScreen->keepsHomeDuringEnter());

    m_lockScreen->show(instant);
    focusManager().setFocus(m_lockScreen.get());
    if (m_cursor)
        m_cursor->setVisible(false);
    DebugLog::log("[lock] Lock view shown hero=%d icon=%d resume=%d",
                  m_lockScreen->hasHero() ? 1 : 0, iconW > 0 ? 1 : 0, canResume ? 1 : 0);
}

void WiiUMenuApp::refreshLockClockFontEntries() {
    m_lockClockFontEntries = switchu::lockfonts::buildEntries(m_allPresets);
    if (m_themeShop)
        m_themeShop->setLockClockFontEntries(m_lockClockFontEntries);
}

void WiiUMenuApp::applyLockScreenClockFont() {
    if (!m_lockScreen)
        return;
    if (m_lockClockFontEntries.empty())
        m_lockClockFontEntries = switchu::lockfonts::buildEntries(m_allPresets);
    const std::string path = switchu::lockfonts::resolvePath(
        m_config.lockScreenClockFont,
        m_lockClockFontEntries,
        SD_ASSETS,
        m_loadedRegularFontPath.empty()
            ? std::string(SD_ASSETS) + "/fonts/DejaVuSans.ttf"
            : m_loadedRegularFontPath);
    m_lockScreen->setTimeFontSource(&app().gpu(), &app().renderer(), path);
    m_lockScreen->warmTimeFont();
}

void WiiUMenuApp::installFrameLog() {
    FILE* flag = std::fopen("sdmc:/config/SwitchU/frame_log", "rb");
    if (!flag)
        return;
    std::fclose(flag);
    DebugLog::log("[frame] slow-frame log enabled");
    // A missed 60 Hz vsync, by the frame's own work: the wait for the
    // screen (a whole 33 ms at the idle half rate) is pacing, not a hitch.
    constexpr float kSlowFrameMs = 16.f;
    constexpr float kMinSecondsBetweenLines = 0.25f; // The log must not cause hitches.
    constexpr float kSummarySeconds = 10.f;
    app().setFrameObserver([this, frames = 0u, slow = 0u, worst = 0.f, sinceSummary = 0.f,
                            sinceLine = kMinSecondsBetweenLines](
                               const nxui::FrameTiming& t) mutable {
        const float seconds = t.totalMs / 1000.f;
        sinceSummary += seconds;
        sinceLine += seconds;
        ++frames;
        const float workMs = t.totalMs - t.acquireMs;
        if (workMs > kSlowFrameMs) {
            ++slow;
            worst = std::max(worst, workMs);
            if (sinceLine >= kMinSecondsBetweenLines) {
                sinceLine = 0.f;
                // Which part of update: the slowest stage, onUpdate's
                // unlapped tail, and the widget tree (animations, layout).
                DebugLog::log("[frame] slow %.1fms input=%.1f update=%.1f acquire=%.1f "
                              "render=%.1f present=%.1f after=%.1f | top=%s %.1f tail=%.1f "
                              "tree=%.1f",
                              t.totalMs, t.inputMs, t.updateMs, t.acquireMs,
                              t.renderMs, t.presentMs, t.afterMs, m_frameTopStage, m_frameTopMs,
                              std::max(0.f, m_frameOnUpdateMs - m_frameLapsMs),
                              std::max(0.f, t.updateMs - m_frameOnUpdateMs));
            }
        }
        if (sinceSummary >= kSummarySeconds) {
            DebugLog::log("[frame] summary frames=%u slow=%u worst=%.1fms", frames, slow, worst);
            frames = 0;
            slow = 0;
            worst = 0.f;
            sinceSummary = 0.f;
        }
    });
}

void WiiUMenuApp::restoreFocusAfterLock() {
    if (m_lockReturnTitleId != 0 && focusTitle(m_lockReturnTitleId, true)) {
        if (auto* cur = focusManager().current();
            cur && cur->isFocusable() && isCurrentFocusableWidget(cur))
            return;
    }
    if (isCurrentFocusableWidget(m_lockReturnFocus)) {
        focusManager().setFocus(m_lockReturnFocus);
        if (auto* cur = focusManager().current();
            cur && cur->tag() == "glossy_icon")
            return;
    }
    ensureHomeTitleFocus(m_lockReturnTitleId);
    m_sidebarReturnTitle = 0; // a return through the lock screen ends here
}

void WiiUMenuApp::syncLockAuthToThemeShop() {
    if (!m_themeShop) return;
    m_themeShop->setLockAuthModeState(m_config.lockAuthMode);
    m_themeShop->setLockAuthGuardState(m_config.lockAuthGuardSettings);
    m_themeShop->setLockAuthEnabledState(m_lockAuthStore.isEnabled());
}

bool WiiUMenuApp::beginLockAuthOverlayOrPassword(switchu::lockauth::Mode mode,
                                                 bool resumeIntent) {
    m_lockAuthResumeIntent = resumeIntent;
    m_lockAuthPasswordConfirm = false;
    m_lockAuthPasswordFirst.clear();
    if (mode == switchu::lockauth::Mode::Password) {
        promptLockAuthPassword();
        return true;
    }
    if (!m_lockAuthOverlay)
        return false;
    if (m_lockAuthFlow == LockAuthFlow::Enroll)
        m_lockAuthOverlay->beginEnroll(mode);
    else if (m_lockAuthFlow == LockAuthFlow::Unlock)
        m_lockAuthOverlay->beginUnlock(mode, resumeIntent);
    else
        m_lockAuthOverlay->beginVerify(mode);
    focusManager().setFocus(m_lockAuthOverlay.get());
    return true;
}

void WiiUMenuApp::promptLockAuthPassword() {
    auto& i18n = nxui::I18n::instance();
    std::string title;
    std::string guide = i18n.tr(
        "lockauth.hint_password",
        "Password · at least 4 characters · OK to confirm");
    if (m_lockAuthPasswordLockout > 0.f) {
        char buf[64];
        std::snprintf(buf, sizeof(buf),
                      i18n.tr("lockauth.try_again_in", "Try again in %.0fs").c_str(),
                      std::ceil(m_lockAuthPasswordLockout));
        title = buf;
        guide = i18n.tr("lockauth.rate_limited", "Wait a moment, then try again.");
    } else if (m_lockAuthFlow == LockAuthFlow::Enroll) {
        title = m_lockAuthPasswordConfirm
            ? i18n.tr("lockauth.confirm_again", "Enter it again")
            : i18n.tr("lockauth.enroll_password", "Choose a password (4+ characters)");
        guide = i18n.tr("lockauth.enroll_password_guide",
                        "Use at least 4 characters, then press OK.");
    } else if (m_lockAuthFlow == LockAuthFlow::Unlock) {
        title = i18n.tr("lockauth.unlock", "Sign in");
    } else {
        title = i18n.tr("lockauth.verify", "Confirm Sign-in");
    }

    requestTextEntry(title, guide, "", switchu::lockauth::kMaxPasswordLength, true,
                     [this](const std::string& value) {
                         handleLockAuthPasswordAccepted(value);
                     });
    // Override cancel so we clear the Sign-in flow instead of only restoring focus.
    if (m_textEntry) {
        m_textEntry->onCancel([this]() {
            handleLockAuthPasswordCancelled();
        });
    }
}

void WiiUMenuApp::handleLockAuthPasswordCancelled() {
    using PA = switchu::lockauth::LockAuthOverlay::PendingAction;
    m_lockAuthPasswordConfirm = false;
    m_lockAuthPasswordFirst.clear();
    handleLockAuthDone(PA::Cancelled);
    if (m_themeShop && m_themeShop->isActive())
        focusManager().setFocus(m_themeShop.get());
    else if (m_lockViewActive && m_lockScreen)
        focusManager().setFocus(m_lockScreen.get());
}

void WiiUMenuApp::handleLockAuthPasswordAccepted(const std::string& value) {
    using PA = switchu::lockauth::LockAuthOverlay::PendingAction;
    auto& i18n = nxui::I18n::instance();

    if (m_lockAuthPasswordLockout > 0.f) {
        promptLockAuthPassword();
        return;
    }

    if (m_lockAuthFlow == LockAuthFlow::Enroll) {
        if (static_cast<int>(value.size()) < switchu::lockauth::kMinPasswordLength) {
            m_audio.playSfx(Sfx::ModalShow);
            // Re-prompt with the same enroll title; guide already states 4+.
            promptLockAuthPassword();
            return;
        }
        if (!m_lockAuthPasswordConfirm) {
            m_lockAuthPasswordFirst = value;
            m_lockAuthPasswordConfirm = true;
            promptLockAuthPassword();
            return;
        }
        if (value != m_lockAuthPasswordFirst) {
            m_lockAuthPasswordConfirm = false;
            m_lockAuthPasswordFirst.clear();
            m_audio.playSfx(Sfx::ModalShow);
            promptLockAuthPassword();
            return;
        }
        m_lockAuthPasswordConfirm = false;
        m_lockAuthPasswordFirst.clear();
        const auto secret = switchu::lockauth::secretFromPassword(value);
        const bool ok = m_lockAuthStore.enroll(switchu::lockauth::Mode::Password, secret);
        if (ok) {
            m_config.lockAuthMode = static_cast<int>(switchu::lockauth::Mode::Password);
            queueConfigSave();
            DebugLog::log("[lockauth] enrolled mode=password");
        }
        m_lockAuthFlow = LockAuthFlow::None;
        m_lockAuthPendingMode = 0;
        syncLockAuthToThemeShop();
        m_audio.playSfx(Sfx::Activate);
        if (m_themeShop && m_themeShop->isActive())
            focusManager().setFocus(m_themeShop.get());
        return;
    }

    const auto secret = switchu::lockauth::secretFromPassword(value);
    if (!m_lockAuthStore.verify(secret)) {
        ++m_lockAuthPasswordFails;
        m_audio.playSfx(Sfx::ModalShow);
        if (m_lockAuthPasswordFails >= switchu::lockauth::kFailLimit) {
            m_lockAuthPasswordLockout = switchu::lockauth::kFailLockoutSec;
            m_lockAuthPasswordFails = 0;
        }
        promptLockAuthPassword();
        return;
    }

    m_lockAuthPasswordFails = 0;
    m_lockAuthPasswordLockout = 0.f;
    m_audio.playSfx(Sfx::Activate);
    if (m_lockAuthFlow == LockAuthFlow::Unlock) {
        handleLockAuthDone(m_lockAuthResumeIntent ? PA::UnlockResume : PA::UnlockHome);
        return;
    }
    handleLockAuthDone(PA::VerifyOk);
    (void)i18n;
}

void WiiUMenuApp::beginLockAuthEnroll(int mode) {
    mode = std::clamp(mode, 1, 4);
    auto startEnroll = [this, mode]() {
        m_lockAuthFlow = LockAuthFlow::Enroll;
        m_lockAuthPendingMode = mode;
        beginLockAuthOverlayOrPassword(switchu::lockauth::modeFromInt(mode), false);
    };
    if (m_lockAuthStore.isEnabled() && m_config.lockAuthGuardSettings) {
        gateLockAuthSettingsChange(std::move(startEnroll));
        return;
    }
    startEnroll();
}

void WiiUMenuApp::beginLockAuthDisable() {
    if (!m_lockAuthStore.isEnabled()) {
        m_config.lockAuthMode = 0;
        queueConfigSave();
        syncLockAuthToThemeShop();
        return;
    }
    auto doDisable = [this]() {
        m_lockAuthStore.clear();
        m_config.lockAuthMode = 0;
        queueConfigSave();
        syncLockAuthToThemeShop();
        DebugLog::log("[lockauth] Sign-in disabled");
    };
    if (m_config.lockAuthGuardSettings) {
        gateLockAuthSettingsChange(std::move(doDisable));
        return;
    }
    doDisable();
}

bool WiiUMenuApp::gateLockAuthSettingsChange(std::function<void()> afterVerify) {
    if (!m_lockAuthStore.isEnabled() || !m_config.lockAuthGuardSettings) {
        if (afterVerify) afterVerify();
        return true;
    }
    m_lockAuthPendingAfterVerify = std::move(afterVerify);
    m_lockAuthFlow = LockAuthFlow::Disable; // reused as "verify then run pending"
    if (!beginLockAuthOverlayOrPassword(m_lockAuthStore.mode(), false)) {
        m_lockAuthPendingAfterVerify = {};
        m_lockAuthFlow = LockAuthFlow::None;
        return false;
    }
    return false;
}

void WiiUMenuApp::handleLockAuthDone(switchu::lockauth::LockAuthOverlay::PendingAction action) {
    using PA = switchu::lockauth::LockAuthOverlay::PendingAction;
    using Flow = LockAuthFlow;

    if (action == PA::Cancelled) {
        m_lockAuthFlow = Flow::None;
        m_lockAuthPendingAfterVerify = {};
        syncLockAuthToThemeShop();
        if (m_lockViewActive && m_lockScreen)
            focusManager().setFocus(m_lockScreen.get());
        else if (m_themeShop && m_themeShop->isActive())
            focusManager().setFocus(m_themeShop.get());
        return;
    }

    if (m_lockAuthFlow == Flow::Unlock) {
        const bool resume = (action == PA::UnlockResume);
        m_lockAuthFlow = Flow::None;
        if (!m_lockScreen) return;
        if (resume)
            m_lockScreen->completeResumeAfterAuth();
        else
            m_lockScreen->completeUnlockAfterAuth();
        return;
    }

    if (m_lockAuthFlow == Flow::Enroll && action == PA::EnrollDone) {
        const auto mode = switchu::lockauth::modeFromInt(m_lockAuthPendingMode);
        const bool ok = m_lockAuthStore.enroll(
            mode, m_lockAuthOverlay->pendingSecret(),
            m_lockAuthOverlay->pendingPinLength());
        if (ok) {
            m_config.lockAuthMode = m_lockAuthPendingMode;
            queueConfigSave();
            DebugLog::log("[lockauth] enrolled mode=%d", m_lockAuthPendingMode);
        }
        m_lockAuthFlow = Flow::None;
        m_lockAuthPendingMode = 0;
        syncLockAuthToThemeShop();
        if (m_themeShop && m_themeShop->isActive())
            focusManager().setFocus(m_themeShop.get());
        return;
    }

    if ((m_lockAuthFlow == Flow::Disable || m_lockAuthFlow == Flow::ChangeGuard)
        && action == PA::VerifyOk) {
        auto pending = std::move(m_lockAuthPendingAfterVerify);
        m_lockAuthPendingAfterVerify = {};
        m_lockAuthFlow = Flow::None;
        if (pending) pending();
        syncLockAuthToThemeShop();
        if (m_themeShop && m_themeShop->isActive())
            focusManager().setFocus(m_themeShop.get());
        return;
    }

    m_lockAuthFlow = Flow::None;
    syncLockAuthToThemeShop();
}

void WiiUMenuApp::requestParentalUnlock(switchu::smi::ParentalAuthMode mode,
                                        std::uint64_t titleId,
                                        AccountUid uid) {
#ifdef SWITCHU_MENU
    DebugLog::log("[pctl] requesting parental PIN auth mode=%u tid=%016lX",
                  static_cast<unsigned>(mode), static_cast<unsigned long>(titleId));
    const Result rc = switchu::menu::smi_cmd::parentalAuthenticate(mode, titleId, uid);
    if (R_FAILED(rc)) {
        DebugLog::log("[pctl] ParentalAuthenticate send FAIL: 0x%X", rc);
        return;
    }
    // Daemon closes the menu, runs pctlauth, then MainMenu / resume / launch.
    app().requestExit();
#else
    (void)mode;
    (void)titleId;
    (void)uid;
#endif
}

void WiiUMenuApp::finishExitLockView(bool resumeSuspended) {
#ifdef SWITCHU_MENU
    // Resume while play-timer locked still needs PIN. Unlock→HOME does not.
    if (m_parentalLockActive && resumeSuspended) {
        requestParentalUnlock(switchu::smi::ParentalAuthMode::Resume);
        return;
    }
    if (m_parentalLockActive)
        switchu::menu::smi_cmd::parentalDismissLock();
    m_parentalLockActive = false;
    if (resumeSuspended) {
        // Stay on Lock until the title claims the foreground — revealing HOME
        // under a hide() caused a one-frame flash before resume.
        m_startLocked = false;
        m_leaveCaptureLockCursor = false;
        endForcedCursorTeleport();
        m_musicWasPlayingBeforeSleep = false;
        m_wakeMusicResumeFrames = 0;
        m_audio.playSfx(Sfx::Activate);
        DebugLog::log("[lock] Lock view -> resuming suspended title (hold Lock)");
        m_launcher.resumeApplication();
        return;
    }
#endif

    m_lockViewActive = false;
    if (m_lockScreen && m_lockScreen->isActive())
        m_lockScreen->hide();

    if (m_bgLayer)
        m_bgLayer->setVisible(true);
    if (m_contentLayer)
        m_contentLayer->setVisible(true);

    // Music paused for sleep: resume after Lock input is responsive again.
    if (m_musicWasPlayingBeforeSleep && m_config.musicEnabled) {
        m_wakeMusicResumeFrames = 20;
        DebugLog::log("[power] unlock: arm wake music resume in 20f");
    }
    m_musicWasPlayingBeforeSleep = false;

    m_audio.playSfx(Sfx::Activate);
    beginForcedCursorTeleport();
    m_leaveCaptureLockCursor = true;
    m_lockExitCursorHoldFrames = 3;
    restoreFocusAfterLock();
    snapCursorToFocus();
    if (m_cursor) {
        if (auto* cur = focusManager().current())
            m_cursor->moveTo(cur->focusRect().expanded(4.f), 0.f);
        m_cursor->setVisible(true);
    }
    // Keep forced teleport for a few frames so a follow-up updateCursor cannot
    // Translate from a stale fullscreen/grid rect.
    m_lockReturnFocus = nullptr;
    m_lockReturnTitleId = 0;

    m_startLocked = false;
    DebugLog::log("[lock] Lock view -> HOME layout=%d", static_cast<int>(m_appLayoutMode));
}

void WiiUMenuApp::releaseLeaveSplashGpu(const char* reason) {
    if (!m_leaveSplashTex.valid())
        return;
    // Move-assign empty Texture → retireGpuResources (waitIdle + free MemBlock).
    m_leaveSplashTex = nxui::Texture{};
    DebugLog::log("[leave] splash GPU released (%s)", reason ? reason : "-");
    if (m_memInventoryEnabled)
        logMemInventory("after-splash-free");
}

void WiiUMenuApp::tickMemInventory(float dt) {
    if (!m_memInventoryEnabled)
        return;
    m_memInventoryAccumSec += dt;
    if (m_memInventoryAccumSec < kMemInventoryIntervalSec)
        return;
    m_memInventoryAccumSec = 0.f;
    logMemInventory("tick");
}

void WiiUMenuApp::logMemInventory(const char* tag) {
    u64 total = 0, used = 0, freeBytes = 0;
    if (R_SUCCEEDED(svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0)) &&
        R_SUCCEEDED(svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0)) &&
        total > used) {
        freeBytes = total - used;
    }
    const auto pool = m_iconStreamer.poolInventory();
    DebugLog::log(
        "[mem] %s free=%lluKB used=%lluKB/%lluKB img=%llu/%lluKB headroom=%lluKB "
        "streamer=bound:%d freeTex:%d empty:%d pending:%d compressedKB=%llu "
        "peeks=%zu composites=%zu covers=%zu fontN=%zu/%lluKB fontS=%zu/%lluKB "
        "splash=%d light=%d layout=%d",
        tag ? tag : "-",
        static_cast<unsigned long long>(freeBytes / 1024ull),
        static_cast<unsigned long long>(used / 1024ull),
        static_cast<unsigned long long>(total / 1024ull),
        static_cast<unsigned long long>(app().gpu().imageMemoryUsed() / 1024ull),
        static_cast<unsigned long long>(app().gpu().imageMemoryBudget() / 1024ull),
        static_cast<unsigned long long>(app().gpu().allocationHeadroom() / 1024ull),
        pool.bound, pool.freeWithTex, pool.freeEmpty, pool.pendingDecodes,
        static_cast<unsigned long long>(pool.compressedBytes / 1024ull),
        m_folderPeekCache.size(),
        m_folderPeekCompositeCache.size(),
        m_folderCoverCache.size(),
        m_fontNormal.cacheEntryCount(),
        static_cast<unsigned long long>(m_fontNormal.cacheBytes() / 1024ull),
        m_fontSmall.cacheEntryCount(),
        static_cast<unsigned long long>(m_fontSmall.cacheBytes() / 1024ull),
        m_leaveSplashTex.valid() ? 1 : 0,
        m_frameTapLightActive ? 1 : 0,
        static_cast<int>(m_appLayoutMode));
}

void WiiUMenuApp::logFrameTapLightSoak(const char* tag) {
    u64 total = 0, used = 0;
    u64 freeBytes = 0;
    if (R_SUCCEEDED(svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0)) &&
        R_SUCCEEDED(svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0)) &&
        total > used) {
        freeBytes = total - used;
    }
    DebugLog::log(
        "[ft-light] %s active=%d viewer=%d ftAvail=%d state=%u reserved3=0x%x "
        "free=%lluKB img=%llu/%lluKB headroom=%lluKB streamerCap=%d peeks=%zu composites=%zu",
        tag ? tag : "-",
        m_frameTapLightActive ? 1 : 0,
        m_frameTapStatus.viewerConnected() ? 1 : 0,
        m_frameTapStatus.available() ? 1 : 0,
        m_frameTapStatus.status().state,
        m_frameTapStatus.status().reserved3,
        static_cast<unsigned long long>(freeBytes / 1024ull),
        static_cast<unsigned long long>(app().gpu().imageMemoryUsed() / 1024ull),
        static_cast<unsigned long long>(app().gpu().imageMemoryBudget() / 1024ull),
        static_cast<unsigned long long>(app().gpu().allocationHeadroom() / 1024ull),
        m_iconStreamer.pageCacheRadiusCap(),
        m_folderPeekCache.size(),
        m_folderPeekCompositeCache.size());
}

void WiiUMenuApp::applyFrameTapLiteBackground(bool lite) {
    if (!m_background)
        return;
    // Shapes off; theme wallpaper / gradient stay (wallpaper ≠ WaraWara).
    m_background->setLiteSuppressed(lite);
}

void WiiUMenuApp::enterFrameTapLightPath(const char* reason) {
    // Re-assert every enter (incl. already-active): theme apply can rebuild
    // WaraWara shapes while lite is held.
    applyFrameTapLiteBackground(true);
    if (m_frameTapLightActive)
        return;
    m_frameTapLightActive = true;
    releaseThumbnailAtlases("frame-tap light");

    // Focus ±4; no WaraWara / folder covers / neighbour hero preload. Posters
    // and the focused hero stay unless frameTapArtSuppressed() (Battery Saver).
    // Cap also applies to grid. Cancel prefetch so soft-land cannot refill past it.
    m_iconStreamer.setPageCacheRadiusCap(kFrameTapLightBrowseRadius);
    m_iconStreamer.cancelShadowPrefetch();
    m_iconStreamer.cancelPending();
    const bool dropArt = frameTapArtSuppressed();
    if (m_steamGridDbBackdrop) {
        m_steamGridDbBackdrop->setPreloadPaused(true);
        if (dropArt) {
            // Heroes ~8 MiB — clear and keep cleared via showFocusedSteamGridDbArtwork.
            m_steamGridDbBackdrop->releaseGpuArtwork();
            m_steamGridDbBackdrop->setEnabled(false);
            m_steamGridDbBackdrop->showTitle(0, true);
        }
    }

    clearFolderCoversForFrameTapLight();
    // Drop poster tiles → square icons while art is suppressed (soft art-kind flip).
    if (dropArt)
        syncSingleRowPosterPresentation(false);

    if (m_grid && m_grid->iconsPerPage() > 0) {
        // Single-row streams by focus index even when posters are off.
        const bool singleRow = m_appLayoutMode == AppLayoutMode::DynamicLine;
        const int page = singleRow
            ? std::max(0, m_grid->focusedGlobalIndex())
            : m_grid->currentPage();
        const int pageSize = singleRow
            ? 1
            : std::max(1, m_grid->iconsPerPage());
        m_iconStreamer.onPageChanged(page, pageSize, app().gpu(), app().renderer(),
                                     m_grid->allIcons());
        // Eviction only unbinds slots — free GPU MemBlocks so FT can remount.
        m_iconStreamer.releaseUnusedGpuMemory();
    }

    applyFrameTapLightHeadroom(true);
    DebugLog::log("[ft-light] ENTER reason=%s headroom=%lluKB",
                  reason ? reason : "-",
                  static_cast<unsigned long long>(app().gpu().allocationHeadroom() / 1024ull));
    logFrameTapLightSoak("enter");
}

void WiiUMenuApp::applyFrameTapLightHeadroom(bool preferHigherTarget) {
#ifdef NXUI_BACKEND_DEKO3D
    u64 total = 0, used = 0, freeBytes = 0;
    if (R_SUCCEEDED(svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0)) &&
        R_SUCCEEDED(svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0)) &&
        total > used) {
        freeBytes = total - used;
    }
    // Never set headroom > free − UI reserve. Soak 2026-10-28: reclaim briefly
    // saw free≈58 MB and set headroom≈57 MB; free then fell to ~16 MB → every
    // clock/menu/icon alloc refused (thousands of GpuDevice refusing lines).
    constexpr u64 kUiReserve = 8ull * 1024ull * 1024ull;
    u64 headroom = preferHigherTarget
        ? nxui::GpuDevice::kFrameTapLightAllocationHeadroom
        : nxui::GpuDevice::kDefaultAllocationHeadroom;
    if (freeBytes > kUiReserve + nxui::GpuDevice::kDefaultAllocationHeadroom)
        headroom = std::min(headroom, freeBytes - kUiReserve);
    else
        headroom = nxui::GpuDevice::kDefaultAllocationHeadroom;
    app().gpu().setAllocationHeadroom(headroom);
#else
    (void)preferHigherTarget;
#endif
}

void WiiUMenuApp::reclaimForFrameTapLaunch(const char* reason) {
    m_frameTapStatus.probe(0.f, 0.f);
    const bool needHeadroom = reason && std::strcmp(reason, "need-headroom") == 0;
    // NeedHeadroom must run even if the viewer bit briefly drops; resume/launch
    // reclaim still requires an active viewer.
    if (!needHeadroom && !m_frameTapStatus.viewerConnected())
        return;
    releaseThumbnailAtlases("frame-tap reclaim");

    // NeedHeadroom: drop ALL streamer GPU (incl. focus) and do not reload —
    // keep-one + onPageChanged raced the 2s donor map (ACK free stuck ~10 MB).
    // Launch/resume keep focus poster so HOME is not blank mid-transition.
    m_iconStreamer.setPageCacheRadiusCap(0);
    m_iconStreamer.cancelShadowPrefetch();
    m_iconStreamer.cancelPending();
    clearFolderCoversForFrameTapLight();
    releaseLeaveSplashGpu("ft-reclaim");

    if (m_steamGridDbBackdrop) {
        m_steamGridDbBackdrop->setPreloadPaused(true);
        // Heroes alone are ~2×1280×720; invalidateCaches kept MemBlocks alive.
        m_steamGridDbBackdrop->releaseGpuArtwork();
    }

    const int keepApp = (!needHeadroom && m_grid) ? m_grid->focusedGlobalIndex() : -1;
    if (m_grid) {
        for (int i = 0; i < (int)m_grid->allIcons().size(); ++i) {
            if (i == keepApp)
                continue;
            if (auto& icon = m_grid->allIcons()[(size_t)i])
                icon->setTexture(nullptr);
        }
        m_iconStreamer.releaseAllGpuExcept(keepApp);
        if (!needHeadroom && keepApp >= 0 && m_grid->iconsPerPage() > 0) {
            const bool singleRow = m_appLayoutMode == AppLayoutMode::DynamicLine;
            const int page = singleRow ? keepApp : m_grid->currentPage();
            const int pageSize = singleRow ? 1 : std::max(1, m_grid->iconsPerPage());
            m_iconStreamer.onPageChanged(page, pageSize, app().gpu(), app().renderer(),
                                         m_grid->allIcons());
        }
    }

#ifdef NXUI_BACKEND_DEKO3D
    // Trim, do not wipe — clearCache left clock/menus without glyphs until
    // refuse headroom also blocked reloads (soak empty shell).
    m_fontNormal.trimCache(48, 768ull * 1024ull);
    m_fontSmall.trimCache(48, 768ull * 1024ull);
#endif

    m_frameTapLightActive = true;
    applyFrameTapLightHeadroom(true);
    // Drop poster pitch immediately — otherwise squares sit on poster spacing
    // (huge gaps) until restoreFrameTapLightBrowse runs.
    syncSingleRowPosterPresentation(false);
    DebugLog::log("[ft-light] LAUNCH-RECLAIM reason=%s", reason ? reason : "-");
    logFrameTapLightSoak("launch");
}

void WiiUMenuApp::leaveFrameTapLightPath(const char* reason) {
    if (!m_frameTapLightActive)
        return;
    m_frameTapLightActive = false;

    // Viewer gone — give the boot heap back. Never shrinks without FT.
    switchu::menu::tryRestoreHeapAfterFrameTap();

#ifdef NXUI_BACKEND_DEKO3D
    app().gpu().setAllocationHeadroom(
        nxui::GpuDevice::kDefaultAllocationHeadroom);
#endif
    m_iconStreamer.setPageCacheRadiusCap(-1);
    // Pace refill so exit does not instantly re-eat FT headroom.
    // If FT is still installed/available, stay tight (±2) — full soft-land
    // refill after a brief viewer blip was starving the donor (free→8KB).
    if (m_frameTapStatus.available())
        m_iconStreamer.startSoftLanding(2.0f, 2, 0.f, kFrameTapLightBrowseRadius);
    else
        m_iconStreamer.startSoftLanding(2.0f, 2, 1.75f, 3);
    applyFrameTapLiteBackground(false);
    if (m_steamGridDbBackdrop) {
        m_steamGridDbBackdrop->setPreloadPaused(false);
        // Enter disabled heroes entirely — restore Settings preference here.
        m_steamGridDbBackdrop->setEnabled(m_config.steamGridDbEnabled);
    }
    // Folder covers were suppressed in light — re-arm fill when viewer leaves.
    m_pendingFolderCoverFill = true;
    m_pendingFolderCoverNext = 0;
    m_pendingFolderCoverSkipRadius = 4;
    m_folderCoverFillDone.clear();
    // Restore single-row posters if Settings still wants them.
    syncSingleRowPosterPresentation(false);
    showFocusedSteamGridDbArtwork(true);

    DebugLog::log("[ft-light] LEAVE reason=%s", reason ? reason : "-");
    logFrameTapLightSoak("leave");
}

void WiiUMenuApp::applyConsoleBatteryStatus(int percent, bool charging) {
    percent = std::clamp(percent, 0, 100);
    const bool changed = percent != m_consoleBatteryPercent
        || charging != m_consoleBatteryCharging;
    m_consoleBatteryPercent = percent;
    m_consoleBatteryCharging = charging;
    m_consoleBatteryKnown = true;
    if (m_battery)
        m_battery->setBatteryStatus(static_cast<uint32_t>(percent), charging);
    if (m_quickSettings)
        m_quickSettings->setBatteryStatus(percent, charging);
    if (m_lockScreen && m_lockViewActive)
        m_lockScreen->setBatteryStatus(percent, charging);
    if (!changed || !m_grid)
        return;
    for (const auto& icon : m_grid->allIcons()) {
        if (icon && icon->widgetType() == switchu::widgets::WidgetType::Batteries)
            icon->setConsoleBattery(percent, charging);
    }
}

void WiiUMenuApp::tickControllerBatteries(float dt) {
#ifdef SWITCHU_MENU
    if (!m_grid || m_lockViewActive || leaveSplashActive())
        return;
    if (m_navigator.route() != switchu::navigation::Route::Home)
        return;
    if ((m_quickSettings && m_quickSettings->isActive())
        || (m_settings && m_settings->isActive())
        || (m_themeShop && m_themeShop->isActive()))
        return;

    m_controllerBatteryAge += dt;
    if (m_controllerBatteryAge < 8.f)
        return;
    m_controllerBatteryAge = 0.f;

    bool haveWidget = false;
    for (const auto& icon : m_grid->allIcons()) {
        if (icon && icon->widgetType() == switchu::widgets::WidgetType::Batteries) {
            haveWidget = true;
            break;
        }
    }
    if (!haveWidget) {
        m_controllerBatteries.clear();
        return;
    }

    std::vector<GlossyIcon::ControllerBattery> next;
    next.reserve(3);
    const auto hidTint = [](u32 rgba, nxui::Color fallback) {
        if (rgba == 0)
            return fallback;
        return nxui::Color((rgba & 0xFFu) / 255.f,
                           ((rgba >> 8) & 0xFFu) / 255.f,
                           ((rgba >> 16) & 0xFFu) / 255.f,
                           1.f);
    };
    const nxui::Color neonBlue{0.043f, 0.725f, 0.902f, 1.f};
    const nxui::Color neonRed{0.902f, 0.f, 0.071f, 1.f};
    const nxui::Color proGray{0.72f, 0.74f, 0.78f, 1.f};
    // Prefer last known shell colors while docked — Handheld often drops and
    // neon fallback made the console glyph look wrong next to a Pro-only list.
    nxui::Color railLeft = m_batteryRailLeft;
    nxui::Color railRight = m_batteryRailRight;
    bool railsFromHardware = false;

    const auto takeRails = [&](u32 leftMain, u32 rightMain) {
        if (leftMain == 0 && rightMain == 0)
            return;
        railLeft = hidTint(leftMain, railLeft.a > 0.f ? railLeft : neonBlue);
        railRight = hidTint(rightMain, railRight.a > 0.f ? railRight : neonRed);
        railsFromHardware = true;
    };
    const auto takeRailLeft = [&](u32 main) {
        if (main == 0)
            return;
        railLeft = hidTint(main, railLeft.a > 0.f ? railLeft : neonBlue);
        railsFromHardware = true;
    };
    const auto takeRailRight = [&](u32 main) {
        if (main == 0)
            return;
        railRight = hidTint(main, railRight.a > 0.f ? railRight : neonRed);
        railsFromHardware = true;
    };

    const auto add = [&next](const HidPowerInfo& info, std::string label,
                             GlossyIcon::BatteryDeviceKind kind,
                             nxui::Color tint) {
        if (next.size() >= 3)
            return;
        GlossyIcon::ControllerBattery row;
        row.percent = std::clamp(static_cast<int>(info.battery_level) * 25, 0, 100);
        row.charging = info.is_charging != 0;
        row.label = std::move(label);
        row.kind = kind;
        row.tint = tint;
        row.hasColor = true;
        next.push_back(std::move(row));
    };

    // Colors: Handheld when present, otherwise any wireless Joy-Con pair/side —
    // docked sessions often lose Handheld but still expose JoyDual on No1+.
    const u32 handheldStyle = hidGetNpadStyleSet(HidNpadIdType_Handheld);
    if (handheldStyle != 0) {
        HidNpadControllerColor leftColor{}, rightColor{};
        hidGetNpadControllerColorSplit(HidNpadIdType_Handheld, &leftColor, &rightColor);
        takeRails(leftColor.main, rightColor.main);
    }
    if (!railsFromHardware) {
        for (int player = 0; player < 8; ++player) {
            const auto id = static_cast<HidNpadIdType>(HidNpadIdType_No1 + player);
            const u32 style = hidGetNpadStyleSet(id);
            if (style == 0 || (style & HidNpadStyleTag_NpadHandheld))
                continue;
            if (style & HidNpadStyleTag_NpadJoyDual) {
                HidNpadControllerColor leftColor{}, rightColor{};
                hidGetNpadControllerColorSplit(id, &leftColor, &rightColor);
                takeRails(leftColor.main, rightColor.main);
                if (railsFromHardware)
                    break;
            } else if (style & HidNpadStyleTag_NpadJoyLeft) {
                HidNpadControllerColor color{};
                hidGetNpadControllerColorSingle(id, &color);
                takeRailLeft(color.main);
            } else if (style & HidNpadStyleTag_NpadJoyRight) {
                HidNpadControllerColor color{};
                hidGetNpadControllerColorSingle(id, &color);
                takeRailRight(color.main);
            }
        }
    }

    // Batteries: Joy-Cons before Pro so a docked Pro does not crowd out L/R.
    if (handheldStyle != 0) {
        HidPowerInfo left{}, right{};
        hidGetNpadPowerInfoSplit(HidNpadIdType_Handheld, &left, &right);
        add(left, "L", GlossyIcon::BatteryDeviceKind::JoyLeft, railLeft);
        add(right, "R", GlossyIcon::BatteryDeviceKind::JoyRight, railRight);
    }
    for (int player = 0; player < 8 && next.size() < 3; ++player) {
        const auto id = static_cast<HidNpadIdType>(HidNpadIdType_No1 + player);
        const u32 style = hidGetNpadStyleSet(id);
        if (style == 0 || (style & HidNpadStyleTag_NpadHandheld))
            continue;
        if (style & HidNpadStyleTag_NpadJoyDual) {
            HidPowerInfo left{}, right{};
            hidGetNpadPowerInfoSplit(id, &left, &right);
            add(left, "L", GlossyIcon::BatteryDeviceKind::JoyLeft, railLeft);
            add(right, "R", GlossyIcon::BatteryDeviceKind::JoyRight, railRight);
        } else if (style & HidNpadStyleTag_NpadJoyLeft) {
            HidPowerInfo info{};
            hidGetNpadPowerInfoSingle(id, &info);
            add(info, "L", GlossyIcon::BatteryDeviceKind::JoyLeft, railLeft);
        } else if (style & HidNpadStyleTag_NpadJoyRight) {
            HidPowerInfo info{};
            hidGetNpadPowerInfoSingle(id, &info);
            add(info, "R", GlossyIcon::BatteryDeviceKind::JoyRight, railRight);
        }
    }
    for (int player = 0; player < 8 && next.size() < 3; ++player) {
        const auto id = static_cast<HidNpadIdType>(HidNpadIdType_No1 + player);
        const u32 style = hidGetNpadStyleSet(id);
        if (style == 0 || (style & HidNpadStyleTag_NpadHandheld))
            continue;
        if (style & (HidNpadStyleTag_NpadJoyDual | HidNpadStyleTag_NpadJoyLeft
                     | HidNpadStyleTag_NpadJoyRight))
            continue;
        HidPowerInfo info{};
        hidGetNpadPowerInfoSingle(id, &info);
        HidNpadControllerColor color{};
        hidGetNpadControllerColorSingle(id, &color);
        add(info, std::to_string(player + 1), GlossyIcon::BatteryDeviceKind::Pro,
            hidTint(color.main, proGray));
    }

    const auto colorsMatch = [](const nxui::Color& a, const nxui::Color& b) {
        return a.r == b.r && a.g == b.g && a.b == b.b;
    };
    const bool same = next.size() == m_controllerBatteries.size()
        && colorsMatch(railLeft, m_batteryRailLeft)
        && colorsMatch(railRight, m_batteryRailRight)
        && std::equal(next.begin(), next.end(), m_controllerBatteries.begin(),
                      [&colorsMatch](const GlossyIcon::ControllerBattery& a,
                                     const GlossyIcon::ControllerBattery& b) {
                          return a.percent == b.percent && a.charging == b.charging
                              && a.label == b.label && a.kind == b.kind
                              && a.hasColor == b.hasColor
                              && colorsMatch(a.tint, b.tint);
                      });
    if (same)
        return;
    m_controllerBatteries = std::move(next);
    m_batteryRailLeft = railLeft;
    m_batteryRailRight = railRight;
    for (const auto& icon : m_grid->allIcons()) {
        if (icon && icon->widgetType() == switchu::widgets::WidgetType::Batteries) {
            icon->setConsoleRailColors(m_batteryRailLeft, m_batteryRailRight);
            icon->setControllerBatteries(m_controllerBatteries);
        }
    }
#else
    (void)dt;
#endif
}

void WiiUMenuApp::applyBatterySaver(bool enabled) {
    if (m_config.batterySaver != enabled) {
        m_config.batterySaver = enabled;
        queueConfigSave();
        DebugLog::log("[battery-saver] %s", enabled ? "on" : "off");
    }
    if (m_quickSettings)
        m_quickSettings->setBatterySaver(enabled);
    if (m_themeShop)
        m_themeShop->setBatterySaverState(enabled);

    if (enabled) {
        if (!m_frameTapLightActive)
            enterFrameTapLightPath("battery-saver");
    } else if (m_frameTapLightActive && !m_frameTapStatus.viewerConnected()) {
        leaveFrameTapLightPath("battery-saver-off");
        m_frameTapViewerGoneSec = 0.f;
        m_ftHeadroomHoldActive = false;
        m_ftHeadroomHoldSec = 0.f;
        m_ftRemountBrowseRestored = false;
    }
}

void WiiUMenuApp::tickDisplayMode() {
#ifdef SWITCHU_MENU
    // Do not drive layer fit from appletGetOperationMode() here.
    // The menu is a library applet: its libnx OperationMode cache stays frozen
    // (never processes msg=30), so polling it after a daemon-forwarded dock
    // immediately "reverts" Console → Handheld and undoes the TV layer size.
    // Live dock/undock: MenuMessage::OperationModeChanged from the daemon.
    // Boot / wake / settings still call applyScreenUnderscan() directly.
    (void)0;
#endif
}

void WiiUMenuApp::restoreFrameTapLightBrowse(const char* reason) {
    if (!m_frameTapLightActive)
        return;
    if (m_launchAnim && m_launchAnim->isPlaying())
        return;
    applyFrameTapLightHeadroom(true);
    m_iconStreamer.setPageCacheRadiusCap(kFrameTapLightBrowseRadius);
    // Soft-land 1→±3 so neighbors drip in instead of a one-frame dump.
    m_iconStreamer.startSoftLanding(0.75f, 1, 1.25f, kFrameTapLightBrowseRadius);
    m_iconStreamer.startBurst(1.5f);
    if (m_grid && m_grid->iconsPerPage() > 0) {
        const bool singleRow = m_appLayoutMode == AppLayoutMode::DynamicLine;
        const int page = singleRow
            ? std::max(0, m_grid->focusedGlobalIndex())
            : m_grid->currentPage();
        const int pageSize = singleRow
            ? 1
            : std::max(1, m_grid->iconsPerPage());
        m_iconStreamer.onPageChanged(page, pageSize, app().gpu(), app().renderer(),
                                     m_grid->allIcons());
    }
    m_ftRemountBrowseRestored = true;
    // Capture memory is mapped: bring posters and the focused hero back
    // while the viewer keeps watching HOME.
    const bool artBack = !frameTapArtSuppressed();
    if (artBack) {
        if (m_steamGridDbBackdrop)
            m_steamGridDbBackdrop->setEnabled(m_config.steamGridDbEnabled);
        syncSingleRowPosterPresentation(false);
        showFocusedSteamGridDbArtwork(true);
    }
    DebugLog::log("[ft-light] restore browse radius=%d art=%d (%s)",
                  kFrameTapLightBrowseRadius, artBack ? 1 : 0, reason ? reason : "-");
    logFrameTapLightSoak("restore");
}

void WiiUMenuApp::tickFrameTapLightPath(float dt) {
    // FT's flag files (need_headroom, need_capture_remount): one read pass at
    // a time on a pool worker, never on this thread.
    m_ftFlagPollSec += dt;
    if (m_ftFlagPollSec * 1000.f >= switchu::services::FrameTapStatus::sdFlagPollMs()
        && (!m_ftFlagPoll.valid()
            || m_ftFlagPoll.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
        && m_threadPool.acceptingTasks()) {
        m_ftFlagPollSec = 0.f;
        m_ftFlagPoll = m_threadPool.submit([] {
            switchu::services::FrameTapStatus::pollSdFlags();
        });
    }
    // FT asks via file while waiting for binders (cold-boot seed fallback).
    const bool ftAsksRemount = switchu::services::FrameTapStatus::asksCaptureRemount();
    // Poll faster while FT is asking for headroom, or while a cold-boot
    // capture remount is armed (must beat the viewer→seed race).
    const float pollMs = m_frameTapStatus.needsHeadroom() || m_ftHeadroomHoldActive
        || ftAsksRemount || (m_ftCaptureRemountNeeded && !m_ftCaptureRemountDone)
        ? 100.f : 500.f;
    m_frameTapStatus.probe(dt, pollMs);
    const bool viewer = m_frameTapStatus.viewerConnected();
    // Remount only when FT asks (need_capture_remount) or a viewer connects
    // after a cold-boot arm. Firing on "sftap appeared" alone flashes HOME
    // whenever Frame Tap is installed but the PC viewer is not running.
#ifndef SWITCHU_HOMEBREW
    // Library-applet only: managed-layer remount + __nx_vi_layer_id. Homebrew
    // builds do not declare that symbol (CI) and are not the FT capture host.
    if (!m_ftCaptureRemountDone &&
        (ftAsksRemount || (m_ftCaptureRemountNeeded && viewer))) {
        m_ftCaptureRemountDone = true;
        DebugLog::log("[ft-light] remounting display for FT capture mitm (%s)",
                      ftAsksRemount ? "ft-request" : "viewer-connect");
        {
            if (FILE* f = std::fopen("sdmc:/config/SwitchU/ft_capture_remount.txt", "w")) {
                std::fputs(ftAsksRemount ? "fired-ft-request\n" : "fired-viewer\n", f);
                std::fclose(f);
            }
        }
        app().gpu().remountDisplayForCaptureMitm();
        // New managed layer id — re-bind underscan to it.
        switchu::menu::initScreenFitLayer(::__nx_vi_layer_id);
        applyHomeOrientationState(false);
        switchu::services::FrameTapStatus::clearCaptureRemountAsk();
        m_wakePostSwapchainFrames = std::max(m_wakePostSwapchainFrames, 2);
    }
#endif

    if (viewer) {
        m_frameTapViewerGoneSec = 0.f;
    } else if (m_frameTapLightActive) {
        m_frameTapViewerGoneSec += dt;
    }

    if (m_ftHeadroomHoldActive) {
        m_ftHeadroomHoldSec += dt;
        // Re-clamp every tick so a drop in process free cannot leave refuse
        // headroom above free (empty clock/menus).
        applyFrameTapLightHeadroom(true);
        // Remount grace: soft-land browse back so posters/neighbours are not
        // empty for the full 30s ACK-only anti-thrash window. FT often keeps
        // NeedsHeadroom asserted while the viewer streams — do not wait for
        // that bit to clear (one hard reclaim per hold already ran).
        // Heap-shrink path waits longer so icon refill can't race the donor map.
        if (!m_ftRemountBrowseRestored
            && m_iconStreamer.pageCacheRadiusCap() == 0) {
            const float grace = switchu::menu::heapShrunkForFrameTap()
                ? kFtDonorMapBrowseGraceSec
                : kFtRemountBrowseGraceSec;
            if (m_ftHeadroomHoldSec >= grace)
                restoreFrameTapLightBrowse("remount-grace");
        }
        if (m_ftHeadroomHoldSec >= kFtHeadroomHoldSec) {
            m_ftHeadroomHoldActive = false;
            m_ftHeadroomHoldSec = 0.f;
            applyFrameTapLightHeadroom(true);
            if (!m_ftRemountBrowseRestored && m_iconStreamer.pageCacheRadiusCap() == 0)
                restoreFrameTapLightBrowse("hold-expired");
            DebugLog::log("[ft-light] headroom hold expired (%.0fs)", kFtHeadroomHoldSec);
        }
    }

    if (m_frameTapStatus.needsHeadroom()) {
        const std::uint32_t needMb = m_frameTapStatus.headroomNeedMb();
        // One hard reclaim per hold window. Re-ACK without destroy/reload so
        // icons do not flash (soak: restore±2 then hard-release 9 every ~0.5s).
        if (!m_ftHeadroomHoldActive) {
            if (frameTapHeadroomCoveredWithoutReclaim(needMb)) {
                m_ftRemountBrowseRestored = true;
            } else {
                reclaimForFrameTapLaunch("need-headroom");
                m_ftRemountBrowseRestored = false;
            }
            m_ftHeadroomHoldActive = true;
            m_ftHeadroomHoldSec = 0.f;
        }
        // Shrink Applet heap once free space exists (viewer/NeedHeadroom only).
        if (!switchu::menu::heapShrunkForFrameTap())
            switchu::menu::tryShrinkHeapForFrameTapAggressive(needMb);
        std::uint32_t freeKb = 0;
#ifdef NXUI_BACKEND_DEKO3D
        u64 total = 0, used = 0;
        if (R_SUCCEEDED(svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0)) &&
            R_SUCCEEDED(svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0)) &&
            total > used) {
            freeKb = static_cast<std::uint32_t>((total - used) / 1024ull);
        }
#endif
        m_frameTapStatus.ackHeadroom(freeKb);
        DebugLog::log("[ft-light] ACK-HEADROOM need=%uMB free=%uKB hold=%d headroom=%lluKB heap=%zuKB shrunk=%d",
                      needMb, freeKb, m_ftHeadroomHoldActive ? 1 : 0,
                      static_cast<unsigned long long>(app().gpu().allocationHeadroom() / 1024ull),
                      switchu::menu::currentHeapSizeBytes() / 1024u,
                      switchu::menu::heapShrunkForFrameTap() ? 1 : 0);
    }

    const bool batterySaver = m_config.batterySaver;
    const bool wantLight = viewer || batterySaver
        || (m_frameTapLightActive && !batterySaver
            && m_frameTapViewerGoneSec < kFrameTapViewerGoneLeaveSec);

    // QS / Theme Shop: lock Battery Saver ON and relabel while FT holds lite.
    if (m_quickSettings)
        m_quickSettings->setFrameTapLiteEngaged(viewer);
    if (m_themeShop)
        m_themeShop->setFrameTapLiteEngaged(viewer);

    if (wantLight && !m_frameTapLightActive) {
        const char* reason = batterySaver && !viewer ? "battery-saver"
            : (m_frameTapStatus.available() ? "viewer" : "force-file");
        enterFrameTapLightPath(reason);
    } else if (!wantLight && m_frameTapLightActive) {
        leaveFrameTapLightPath("viewer-gone");
        m_frameTapViewerGoneSec = 0.f;
        m_ftHeadroomHoldActive = false;
        m_ftHeadroomHoldSec = 0.f;
        m_ftRemountBrowseRestored = false;
    } else if (viewer && m_frameTapLightActive
               && m_iconStreamer.pageCacheRadiusCap() == 0
               && !m_ftRemountBrowseRestored
               && !(m_launchAnim && m_launchAnim->isPlaying())
               && !m_ftHeadroomHoldActive) {
        // Launch/resume reclaim left focus-only outside a NeedHeadroom hold.
        restoreFrameTapLightBrowse("post-reclaim");
    }
}

void WiiUMenuApp::onUpdateAwake(float dt) {
    // Startup only: what the first frames spend their time on.
    // Every frame: the slowest stage, for the slow-frame log.
    const bool prof = m_profFrames < 5;
    std::uint64_t profTick = armGetSystemTick();
    m_frameTopStage = "-";
    m_frameTopMs = 0.f;
    m_frameLapsMs = 0.f;
    const auto lap = [&](const char* what) {
        const std::uint64_t now = armGetSystemTick();
        const float ms = static_cast<float>(armTicksToNs(now - profTick)) / 1e6f;
        profTick = now;
        m_frameLapsMs += ms;
        if (ms > m_frameTopMs) {
            m_frameTopMs = ms;
            m_frameTopStage = what;
        }
        if (prof && ms >= 8.f)
            DebugLog::log("[startup] frame=%d %s %lums", m_profFrames, what,
                          static_cast<unsigned long>(ms));
    };
    // Frame-budget meter for the perf log and debug overlay. Normalize by swap
    // interval so idle 30 / 20 Hz presents do not count as hitches.
    if (m_gameSizeFuture.valid()
        && m_gameSizeFuture.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        m_gameSizeFuture.get();
        // ponytail: under 1 MiB is a homebrew forwarder (its NSP only points at
        // the .nro in /switch), whose size would mislead: not shown.
        if (*m_gameSizeBytes >= 1024ull * 1024ull && m_gameOptions && m_gameOptions->isActive()
            && m_gameOptionsTitleId == m_gameSizeTitleId)
            m_gameOptions->setGameSize(formatBytes(*m_gameSizeBytes));
    }
    const uint32_t swapInterval = std::max(1u, app().gpu().swapInterval());
    m_frameHealth.sample(dt / static_cast<float>(swapInterval));
    if (m_frameHealth.consumeLogPulse()
        && (m_frameHealth.hitchInWindow() > 0 || m_frameHealth.soft())) {
        DebugLog::log(
            "[perf] avg=%.1fms last=%.1fms hitches=%d/%d soft=%d stressed=%d uploads=%d",
            m_frameHealth.averageMs(), m_frameHealth.lastMs(),
            m_frameHealth.hitchInWindow(), FrameHealth::kWindow,
            m_frameHealth.soft() ? 1 : 0, m_frameHealth.stressed() ? 1 : 0,
            m_iconStreamer.lastUploadsThisFrame());
    }

    if (m_lockAuthPasswordLockout > 0.f)
        m_lockAuthPasswordLockout = std::max(0.f, m_lockAuthPasswordLockout - dt);

    if (m_lockExitCursorHoldFrames > 0) {
        --m_lockExitCursorHoldFrames;
        if (m_lockExitCursorHoldFrames == 0) {
            m_leaveCaptureLockCursor = false;
            endForcedCursorTeleport();
        }
    }

    if (m_wakePostSwapchainFrames > 0) {
        const int step = m_wakePostSwapchainFrames;
        --m_wakePostSwapchainFrames;
        if (step == 3) {
            DebugLog::log("[power] wake step: underscan mode=%d", m_lastOperationMode);
            // Prefer last daemon-forwarded mode; avoid stale local libnx cache.
            switchu::menu::applyScreenUnderscan(m_lastOperationMode);
            applyHomeOrientationState(false);
        } else if (step == 2) {
            DebugLog::log("[power] wake step: audio");
            // While locked the music waits for the unlock (unlockLockScreen).
            if (!m_lockScreenActive || lockAllowsLocalMusic()) {
                if (m_musicWasPlayingBeforeSleep && m_config.musicEnabled)
                    m_audio.play();
                m_musicWasPlayingBeforeSleep = false;
            }
            if (!m_lockScreenActive || lockMusicFor(kMusicSourceSpotify | kMusicSourceYouTube))
                resumeSpotifyAfterSleep();
        } else if (step == 1) {
            DebugLog::log("[power] wake step: cursor");
            updateCursor();
        }
    }

    if (m_wakeMusicResumeFrames > 0) {
        --m_wakeMusicResumeFrames;
        if (m_wakeMusicResumeFrames == 0) {
            DebugLog::log("[power] wake music resume begin");
            m_audio.setResumePositionEnabled(m_config.musicResumePosition);
            PerfProbe probeRestore("boot.music restorePlaybackState", 15);
            m_audio.restorePlaybackState(m_config.musicTrackIndex,
                                         m_config.musicPositionSeconds,
                                         true,
                                         m_config.musicTrackKey);
            DebugLog::log("[power] wake music resume done deferredSeek=%d",
                          m_audio.hasDeferredSeek() ? 1 : 0);
        }
    }

    lap("wake music");
    tickFrameTapLightPath(dt);
    lap("frame tap");
    tickControllerBatteries(dt);
    lap("controller batteries");
    tickDisplayMode();
    lap("display mode");
    // Plus / Minus arm here (before the grace tick) so solo taps share the same
    // first-frame timing as L/R/Y/ZL/ZR actions armed during dispatchInput.
    if (handleAccessibilityToggleCombo()) {
        m_plusExitPending = false;
        m_plusExitPendingTimer = 0.f;
    }
    if (!app().input().isHeld(nxui::Button::Plus) || !app().input().isHeld(nxui::Button::Minus))
        m_accessibilityToggleComboHeld = false;
#ifdef SWITCHU_MENU
    // Handle Plus directly from the frame input. The root action depended on
    // the focused icon still being attached through every transient grid
    // rebuild, which could make Plus silently disappear after a page/model
    // update even though the icon remained visibly selected.
    // + opens the focused tile's options, on release: held past kPlusPageHold
    // it opens HOME's menu instead, and the page dots swell while it is held.
    const bool plusAllowed = m_navigator.route() == switchu::navigation::Route::Home &&
        !m_editMode && !m_pageMoveMode && !m_sidebarMoving &&
        !(m_contextMenu && m_contextMenu->isActive()) &&
        !(m_dialog && m_dialog->isActive()) &&
        !(m_quickSettings && m_quickSettings->isActive()) &&
        !(m_textEntry && m_textEntry->isActive()) &&
        !(m_settings && m_settings->isActive()) &&
        !(m_themeShop && m_themeShop->isActive()) &&
        !(m_gameOptions && m_gameOptions->isActive()) &&
        !(m_folderOptions && m_folderOptions->isActive()) &&
        !(m_controllerTest && m_controllerTest->isActive()) &&
        !(m_profileCarousel && m_profileCarousel->isActive()) &&
        !(m_userSelect && m_userSelect->isActive());
    constexpr float kPlusPageHold = 0.55f;
    if (plusAllowed && app().input().isDown(nxui::Button::Plus) &&
        !app().input().isDown(nxui::Button::Minus)) {
        if (pageMenuAvailable()) {
            m_plusHoldArmed = true;
            m_plusHoldSeconds = 0.f;
        } else {
            openPlusOptions();
        }
    }
    if (m_plusHoldArmed) {
        if (!plusAllowed || app().input().isHeld(nxui::Button::Minus)) {
            m_plusHoldArmed = false; // + with Minus is the voice combo
        } else if (app().input().isHeld(nxui::Button::Plus)) {
            m_plusHoldSeconds += dt;
            if (m_plusHoldSeconds >= kPlusPageHold) {
                m_plusHoldArmed = false;
                showPageMenu();
            }
        } else {
            m_plusHoldArmed = false;
            openPlusOptions();
        }
        if (m_pageIndicator)
            m_pageIndicator->setHoldProgress(
                m_plusHoldArmed ? std::min(1.f, m_plusHoldSeconds / kPlusPageHold) : 0.f);
    }
#endif
    if (app().input().isDown(nxui::Button::Minus) &&
        !app().input().isDown(nxui::Button::Plus) &&
        !deletePageAvailable() && !m_pageMoveMode &&
        m_navigator.route() == switchu::navigation::Route::Home &&
        !m_editMode && !m_sidebarMoving &&
        !(m_contextMenu && m_contextMenu->isActive()) &&
        !(m_dialog && m_dialog->isActive()) &&
        !(m_quickSettings && m_quickSettings->isActive()) &&
        !(m_settings && m_settings->isActive()) &&
        !(m_themeShop && m_themeShop->isActive()) &&
        !(m_gameOptions && m_gameOptions->isActive()) &&
        !(m_folderOptions && m_folderOptions->isActive()) &&
        !(m_controllerTest && m_controllerTest->isActive()) &&
        !(m_profileCarousel && m_profileCarousel->isActive()) &&
        !(m_userSelect && m_userSelect->isActive())) {
        armHomeChordShortcut(HomeChordShortcut::ChangeView);
    }
    lap("plus/minus");
    tickHomeChordShortcutGuards(dt);
    tickMemInventory(dt);

    updateLockScreen(dt);
    lap("lock screen");
    g_uiStage.store("music bars");
    updateMusicBars(dt);
    lap("music bars");
    updateLeaveSplashHandoff(dt);
    pollDeferredLeaveCapture();
    const float motionDt = m_leaveMotionFrozen ? 0.f : dt;

    // Widget-owned images are intentionally managed before recording the next
    // frame. This is the only safe point to retire Deko textures from pages
    // that have left the screen and to warm the next page.
    lap("splash handoff+leave capture");
    syncWidgetPageAssets();
    lap("widget assets");
    // Reading and decoding happens on a worker. Transfer at most one recent
    // widget texture to the GPU per frame so returning HOME remains smooth.
    pollRecentWidgetAssets();
    lap("recent widget");
    g_uiStage.store("music link");
    prepareSizePreview();
    pollMusicLink(dt);
    lap("music link");
    g_uiStage.store("update");
    pollThumbnailAtlases(dt);
    pollGameArtworkAssets();
    syncFolderHeader();
    lap("thumbs+artwork+folder header");

#ifdef NXUI_BACKEND_DEKO3D
    // Text is cached as GPU textures. Keep a reserved image-memory margin for
    // labels that only appear after opening a screen (notably Settings).
    // Maintenance happens here, before Application starts recording the next
    // frame, so no texture referenced by the current command buffer is evicted.
    {
        auto& gpu = app().gpu();
        constexpr std::uint64_t kTextImageReserve = 4u * 1024u * 1024u;
        const std::size_t textBytesBefore =
            m_fontNormal.cacheBytes() + m_fontSmall.cacheBytes();
        const bool requested = m_fontNormal.maintenanceRequested() ||
                               m_fontSmall.maintenanceRequested();
        const bool memoryPressure = gpu.imageMemoryAvailable() < kTextImageReserve;
        constexpr std::size_t kPressureEntriesPerFont = 32;
        constexpr std::size_t kPressureBytesPerFont = 1u * 1024u * 1024u;
        const bool usefulPressureTrim = memoryPressure &&
            (m_fontNormal.cacheEntryCount() > kPressureEntriesPerFont ||
             m_fontSmall.cacheEntryCount() > kPressureEntriesPerFont ||
             m_fontNormal.cacheBytes() > kPressureBytesPerFont ||
             m_fontSmall.cacheBytes() > kPressureBytesPerFont);
        if (requested || usefulPressureTrim) {
            DebugLog::log(
                "[text-cache] maintenance requested=%d pressure=%d gpu=%llu/%llu text=%zu entries=%zu",
                requested ? 1 : 0, memoryPressure ? 1 : 0,
                static_cast<unsigned long long>(gpu.imageMemoryUsed()),
                static_cast<unsigned long long>(gpu.imageMemoryBudget()),
                textBytesBefore,
                m_fontNormal.cacheEntryCount() + m_fontSmall.cacheEntryCount());
            // If no cached texture remains, merely acknowledge the request.
            // This avoids an idle-wait loop when non-text artwork alone has
            // consumed all available image memory.
            if (textBytesBefore > 0)
                gpu.waitIdle();
            if (memoryPressure) {
                // A failed allocation means the fixed pressure target was not
                // enough. Halve both caches on each request until enough room
                // exists; a passive pressure trim keeps the normal 32/1 MiB
                // target instead.
                const std::size_t normalEntries = requested
                    ? m_fontNormal.cacheEntryCount() / 2
                    : kPressureEntriesPerFont;
                const std::size_t smallEntries = requested
                    ? m_fontSmall.cacheEntryCount() / 2
                    : kPressureEntriesPerFont;
                const std::size_t normalBytes = requested
                    ? m_fontNormal.cacheBytes() / 2
                    : kPressureBytesPerFont;
                const std::size_t smallBytes = requested
                    ? m_fontSmall.cacheBytes() / 2
                    : kPressureBytesPerFont;
                m_fontNormal.trimCache(
                    std::min(normalEntries, kPressureEntriesPerFont),
                    std::min(normalBytes, kPressureBytesPerFont));
                m_fontSmall.trimCache(
                    std::min(smallEntries, kPressureEntriesPerFont),
                    std::min(smallBytes, kPressureBytesPerFont));
            } else {
                m_fontNormal.trimCache();
                m_fontSmall.trimCache();
            }
            DebugLog::log(
                "[text-cache] maintenance done gpu=%llu/%llu text=%zu entries=%zu",
                static_cast<unsigned long long>(gpu.imageMemoryUsed()),
                static_cast<unsigned long long>(gpu.imageMemoryBudget()),
                m_fontNormal.cacheBytes() + m_fontSmall.cacheBytes(),
                m_fontNormal.cacheEntryCount() + m_fontSmall.cacheEntryCount());
        }
    }
#endif

    // Idle drip: unbound streamer slots keep MemBlocks for reuse (~25 MiB in
    // soaks). After quiet HOME browsing, retire one per frame — skip splash /
    // morph / soft-land / FT lite (those paths manage GPU explicitly).
    if (m_grid) {
        const int page = preferSingleRowPosters()
            ? std::max(0, m_grid->focusedGlobalIndex())
            : m_grid->currentPage();
        const int focus = m_grid->focusedGlobalIndex();
        if (page != m_streamerIdleLastPage || focus != m_streamerIdleLastFocus) {
            m_streamerIdleLastPage = page;
            m_streamerIdleLastFocus = focus;
            m_streamerIdleSec = 0.f;
        } else {
            m_streamerIdleSec += dt;
        }
        const bool streamerBusy = m_iconStreamer.softLandingActive()
            || leaveSplashActive()
            || m_frameTapLightActive
            || m_ftHeadroomHoldActive
            || (m_grid->isLayoutMorphing())
            || m_layoutTransition.kind != LayoutTransitionKind::Idle;
        if (!streamerBusy && m_streamerIdleSec >= kStreamerIdleReleaseSec) {
            if (m_iconStreamer.releaseUnusedGpuMemoryDrip(1) > 0)
                m_streamerIdleSec = kStreamerIdleReleaseSec; // keep dripping
            else
                m_streamerIdleSec = 0.f; // nothing left; wait for next idle
        }
    }

    lap("text cache+idle drip");
    syncSteamGridDb();
    lap("steamgriddb sync");

    // Dynamic-line navigation owns a small internal focus manager. Depending
    // on the route transition, its selected icon can change without producing
    // another global focus callback. Synchronise the artwork from that source
    // of truth while HOME is active; showTitle() is a no-op when unchanged.
    // Skip during prefetch — presentationLayoutMode() still guards, but avoid
    // any chance of enabling single-row hero while the grid is on screen.
    if (m_layoutTransition.kind != LayoutTransitionKind::PrefetchThenMorph
        && m_navigator.route() == switchu::navigation::Route::Home
        && !(m_dialog && m_dialog->isActive())
        && !(m_quickSettings && m_quickSettings->isActive())
        && !(m_textEntry && m_textEntry->isActive())
        && !(m_settings && m_settings->isActive())
        && !(m_themeShop && m_themeShop->isActive())
        && !(m_gameOptions && m_gameOptions->isActive())
        && !(m_folderOptions && m_folderOptions->isActive())
        && !(m_userSelect && m_userSelect->isActive())) {
        // Keep hero GPU freed while Frame Tap maps its capture memory (~8 MiB);
        // a connected viewer alone keeps the focused hero (neighbour preload
        // stays paused below).
        if (!frameTapArtSuppressed()) {
            // It rebuilt the neighbour list and logo area every frame: re-run
            // only when an input changes, plus a once-a-second safety net.
            BackdropSyncKey key;
            if (m_grid) {
                key.focus = m_grid->focusManager().current();
                key.focusIndex = m_grid->focusedGlobalIndex();
            }
            key.held = m_editMode ? m_editHeldTitleId : 0;
            key.layout = static_cast<int>(presentationLayoutMode());
            key.modelCount = m_model.count();
            key.edit = m_editMode;
            key.deferPreload = m_deferBackdropPreloadSec > 0.f;
            key.allowed = steamGridDbArtworkAllowedHere();
            key.heroShown = m_steamGridDbBackdrop && m_steamGridDbBackdrop->hasDisplayedHero();
            m_backdropSyncSec += dt;
            if (!m_backdropSyncValid || !(key == m_lastBackdropSync)
                || m_backdropSyncSec >= 1.f) {
                m_lastBackdropSync = key;
                m_backdropSyncValid = true;
                m_backdropSyncSec = 0.f;
                showFocusedSteamGridDbArtwork();
            }
        } else {
            m_backdropSyncValid = false;
        }
        // Dynamic-line focus can move without a global focus callback — warm
        // folder peeks from the grid's source of truth the same way.
        if (m_grid && preferSingleRowPosters()
            && presentationLayoutMode() == AppLayoutMode::DynamicLine
            && !leaveSplashActive()) {
            const int focus = m_grid->focusedGlobalIndex();
            if (!m_frameTapLightActive
                && focus != m_lastFolderPeekWarmFocus
                && focus >= 0 && focus < m_model.count()
                && m_model.at(focus).isFolder()) {
                m_lastFolderPeekWarmFocus = focus;
                warmFolderPeeksAroundFocus(1);
            }
        }
        // Grid multi-cell folders: fill span-matched peeks as focus moves.
        if (m_grid && m_appLayoutMode == AppLayoutMode::Grid
            && !preferSingleRowPosters()
            && !leaveSplashActive()
            && !m_frameTapLightActive) {
            const int focus = m_grid->focusedGlobalIndex();
            if (focus != m_lastFolderPeekWarmFocus
                && focus >= 0 && focus < m_model.count()
                && m_model.at(focus).isFolder()) {
                m_lastFolderPeekWarmFocus = focus;
                applyFolderCoversToIcons(focus, 2, /*allowColdLoad=*/false);
            }
        }
    }

    lap("focused artwork");
    pumpFolderPeekComposites();
    trimFolderArtCachesDrip();

    if (m_deferBackdropPreloadSec > 0.f)
        m_deferBackdropPreloadSec = std::max(0.f, m_deferBackdropPreloadSec - dt);
    if (m_returnPreloadPaceSec > 0.f) {
        m_returnPreloadPaceSec = std::max(0.f, m_returnPreloadPaceSec - dt);
        if (m_returnPreloadPaceSec <= 0.f && m_steamGridDbBackdrop)
            m_steamGridDbBackdrop->setPreloadMinInterval(0.35f);
    }
    if (m_steamGridDbBackdrop) {
        // Pause neighbour hero warm while the user is navigating; focused art
        // still updates via showTitle above.
        const bool paceWindow = m_returnPreloadPaceSec > 0.f
            || m_deferBackdropPreloadSec > 0.f
            || m_iconStreamer.softLandingActive();
        m_steamGridDbBackdrop->setPreloadPaused(
            m_frameTapLightActive
            || (paceWindow && app().input().hasUserActivity()));
        // Hero decode finishes async — re-check contrast when art lands/clears.
        updateHeroAwareChrome();
    }

    lap("backdrop preload");
    // Own borrowed folder peeks before IconStreamer overwrites those GPU slots
    // with posters. Prefer spreading decode across the morph; drain any
    // remainder before the post-morph neighbour burst. Never stack peek work
    // on a stressed frame or after IconStreamer already uploaded this tick.
    if (m_grid && !m_folderPeekBorrowed.empty()
        && (preferSingleRowPosters() || m_appLayoutMode == AppLayoutMode::Grid)) {
        const bool morphing = m_grid->isLayoutMorphing();
        int budget = morphing ? 2 : (m_pendingNeighborArtBurst ? 4 : 1);
        if (m_iconStreamer.lastUploadsThisFrame() > 0)
            budget = 0;
        if (budget > 0 && promoteBorrowedFolderPeeks(budget) > 0) {
            applyFolderCoversToIcons(m_grid->focusedGlobalIndex(),
                                    std::min(4, budget + 1));
        }
    }

    lap("borrowed folder peeks");
    if (m_retainLayoutFlipFocus)
        restoreLayoutFlipFocusIfNeeded();

    if (m_pendingNeighborArtBurst && m_grid && !m_grid->isLayoutMorphing()) {
        // Last chance: do not let onPageChanged recycle textures still aliased
        // by folder peek stacks. Cap the drain so it cannot hitch the land frame.
        if (!m_folderPeekBorrowed.empty()
            && (preferSingleRowPosters() || m_appLayoutMode == AppLayoutMode::Grid)
            && m_iconStreamer.lastUploadsThisFrame() == 0) {
            if (promoteBorrowedFolderPeeks(8) > 0)
                applyFolderCoversToIcons(m_grid->focusedGlobalIndex(), 4);
        }
        m_pendingNeighborArtBurst = false;
        // Far folder peeks only — nearby warm radius already applied on commit.
        m_pendingFolderCoverFill = true;
        m_pendingFolderCoverNext = 0;
        // Keep whatever skip radius the commit/sync path armed.
        // No startBurst — neighbours often already warmed during the morph.
        int page = 0, pageSize = 1;
        if (m_appLayoutMode == AppLayoutMode::DynamicLine) {
            page = std::max(0, m_grid->focusedGlobalIndex());
            pageSize = 1;
        } else {
            page = m_grid->currentPage();
            pageSize = std::max(1, m_grid->iconsPerPage());
        }
        m_iconStreamer.onPageChanged(page, pageSize, app().gpu(), app().renderer(),
                                     m_grid->allIcons());
    }

    lap("neighbour burst");
    // Composites: disk/async — do not wait on soft-land / hero preload.
    if (m_folderCoverFillDelayFrames > 0
        && !leaveSplashActive()
        && m_deferredInitialAssetFrames <= 0) {
        --m_folderCoverFillDelayFrames;
        if (m_folderCoverFillDelayFrames == 0) {
            m_pendingFolderCoverFill = true;
            m_pendingFolderCoverNext = 0;
            ensureFolderCoverFillDoneSize();
            const int focus = m_grid ? m_grid->focusedGlobalIndex() : -1;
            const int skipRadius = m_pendingFolderCoverSkipRadius;
            if (skipRadius >= 0 && focus >= 0) {
                const int total = m_model.count();
                for (int i = std::max(0, focus - skipRadius);
                     i < std::min(total, focus + skipRadius + 1); ++i) {
                    if (m_model.at(i).isFolder())
                        markFolderCoverFilled(i);
                }
            }
            DebugLog::log("[leave] folder peek fill armed after delay (outward from focus)");
        }
    }

    // One folder/frame from live focus; composites attach via pump when baked.
    if (m_pendingFolderCoverFill && m_grid
        && m_deferredInitialAssetFrames <= 0
        && m_folderCoverFillDelayFrames <= 0
        && !leaveSplashActive()
        // Never cold-load folder art mid-morph: the transition is exactly when
        // frames must stay cheap. The post-morph arm restarts the walk.
        && !m_grid->isLayoutMorphing()) {
        const int focus = m_grid->focusedGlobalIndex();
        const int index = nextFolderCoverFillIndex(focus);
        if (index < 0) {
            m_pendingFolderCoverFill = false;
        } else {
            // Decode ahead on workers; this frame only uploads what's ready.
            prefetchFolderCoverDecodes(focus, 2);
            const std::uint64_t pseudoKey = m_model.at(index).titleId;
            const std::uint64_t coverKey = m_model.at(index).folderCoverTitleId;
            const auto stillDecoding = [this](std::uint64_t key) {
                const auto it = m_folderCoverPrefetch.find(key);
                return it != m_folderCoverPrefetch.end()
                    && !it->second->done.load(std::memory_order_acquire);
            };
            const bool decoding = stillDecoding(pseudoKey)
                || (coverKey != 0 && stillDecoding(coverKey));
            // Still decoding on a worker: look again next frame instead of
            // duplicating the work on the main thread.
            if (!decoding) {
                applyFolderCoversToIcons(index, 0);
                // This tile has had its turn; a leftover prefetch (art kind
                // the tile did not end up using) must not block later ones.
                m_folderCoverPrefetch.erase(pseudoKey);
                if (coverKey != 0)
                    m_folderCoverPrefetch.erase(coverKey);
            }
        }
    }

    lap("folder cover fill");
    if (m_folderCaptureReady)
        openCapturedFolder();

    // Periodically re-check whether the automatic day/night theme should switch.
    // Cheap: ClockService::refresh() is cached and shared with the clock widget.
    if (m_autoTheme.mode() != switchu::services::AutoThemeMode::Off) {
        pollGeoLocationFetch();
        maybeFetchGeoLocation();
        // (The theme itself changes only in the dark: see switchThemeInTheDark.)
    }

    lap("folder capture+auto theme");
    if (m_config.actionHintStyle != "panel")
        syncHintCapsules(dt);
    lap("hint capsules");

    if (m_grid) { // smooth animation of the page arrow center position
        const nxui::Rect gr = m_grid->rect();
        const float target = gr.y + gr.height * 0.5f;
        if (!m_arrowCenterInit) {
            m_arrowCenterInit = true;
            m_arrowCenterY.setImmediate(target);
        } else if (std::abs(m_arrowCenterY.target() - target) > 0.5f) {
            m_arrowCenterY.set(target, 0.28f, nxui::Easing::outCubic);
        }
    }

    {
        const bool paging = pagingAvailable();
        const int page = m_grid ? m_grid->currentPage() : 0;
        const int total = m_grid ? m_grid->totalPages() : 1;
        auto step = [dt](PageArrowAnim& a, bool visible) {
            const float d = dt / kPageArrowFade;
            a.show = std::clamp(a.show + (visible ? d : -d), 0.f, 1.f);
            a.press = std::max(0.f, a.press - dt / kPageArrowKick);
        };
        m_addPageMode = addPageAvailable();
        // Chevrons honor showPageArrows; add-page (+) still uses the right slot.
        // Snap show to 0 when hidden so a page-kick press cannot flash residue.
        const bool showLeft = paging && page > 0 && m_config.showPageArrows;
        const bool showRightChevron =
            paging && page < total - 1 && m_config.showPageArrows;
        step(m_arrowAnimLeft, showLeft);
        if (!showLeft)
            m_arrowAnimLeft.show = 0.f;
        step(m_arrowAnimRight, showRightChevron || m_addPageMode);
        if (!showRightChevron && !m_addPageMode)
            m_arrowAnimRight.show = 0.f;

        {
            const float d = dt / kPageArrowFade;
            const bool showDelete = deletePageAvailable();
            m_deletePageShow = std::clamp(
                m_deletePageShow + (showDelete ? d : -d), 0.f, 1.f);
            if (!showDelete) {
                m_touchDeletePage = false;
                m_deletePageHold = 0.f;
                m_deletePageMinusArmed = false;
            }
        }

        if (m_addPageMode) {
            const bool holding = m_addPageTouchHold
                              || app().input().isHeld(nxui::Button::ZR);
            if (holding) {
                m_addPageHold = std::min(1.f, m_addPageHold + dt / kAddPageHoldDur);
                if (m_addPageHold >= 1.f) {
                    m_addPageHold = 0.f;
                    m_addPageTouchHold = false;
                    createPage();
                }
            } else {
                m_addPageHold = std::max(0.f, m_addPageHold - dt / (kAddPageHoldDur * 0.4f));
            }
        } else {
            m_addPageHold = 0.f;
            m_addPageTouchHold = false;
        }

        // Hold Minus (Select) on an empty page to open the delete-page menu —
        // matches the on-screen − control. Short Minus still switches view.
        // While the delete (or any) dialog is open, ignore Minus entirely so a
        // press cannot flip layout under the modal.
        if (deletePageAvailable()
            && !(m_dialog && m_dialog->isActive())
            && !(m_contextMenu && m_contextMenu->isActive())) {
            if (app().input().isDown(nxui::Button::Minus)
                && !app().input().isDown(nxui::Button::Plus))
                m_deletePageMinusArmed = true;
            const bool holdingMinus = m_deletePageMinusArmed
                && app().input().isHeld(nxui::Button::Minus)
                && !app().input().isDown(nxui::Button::Plus);
            if (holdingMinus) {
                m_deletePageHold = std::min(1.f, m_deletePageHold + dt / kAddPageHoldDur);
                if (m_deletePageHold >= 1.f) {
                    m_deletePageHold = 0.f;
                    m_deletePageMinusArmed = false;
                    showDeletePageDialog();
                }
            } else {
                if (m_deletePageMinusArmed && app().input().isUp(nxui::Button::Minus)
                    && m_deletePageHold < 0.35f) {
                    // Short tap: same as normal Minus — cycle the order.
                    cycleSortMode();
                }
                m_deletePageHold = std::max(0.f,
                    m_deletePageHold - dt / (kAddPageHoldDur * 0.4f));
                if (!app().input().isHeld(nxui::Button::Minus))
                    m_deletePageMinusArmed = false;
            }
        } else {
            m_deletePageHold = 0.f;
            m_deletePageMinusArmed = false;
        }
    }

    const bool sliding = m_grid && m_grid->isTransitioning();
    if (sliding != m_gridSliding) {
        m_gridSliding = sliding;
        if (sliding) {
            if (m_cursor) m_cursor->setVisible(false);
        } else {
            snapCursorToFocus();
        }
    }
#ifdef SWITCHU_DEBUG_UI
    if (m_debugOverlay) {
        m_debugOverlay->setDeltaTime(dt);
        m_debugOverlay->setFrameHealth(m_frameHealth.averageMs(),
                                       m_frameHealth.lastMs(),
                                       m_frameHealth.hitchInWindow(),
                                       m_frameHealth.soft(),
                                       m_frameHealth.stressed());
    }
#endif

    lap("auto theme+hints+arrows");
    syncSoftwareDeletion();

    if (!m_accessibilityReady && m_accessibilityFuture.valid() &&
        m_accessibilityFuture.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        try {
            m_accessibilityFuture.get();
            m_accessibilityReady = true;
            DebugLog::log("[init] accessibility background task completed");
        } catch (const std::exception& ex) {
            DebugLog::log("[init] accessibility task failed: %s", ex.what());
        } catch (...) {
            DebugLog::log("[init] accessibility task failed: unknown exception");
        }
    }

    updateLayoutTransition(dt);
    lap("layout transition");

    int streamPage = 0;
    int streamPageSize = 1;
    if (m_layoutTransition.kind != LayoutTransitionKind::Idle)
        layoutPrefetchWindow(streamPage, streamPageSize);
    else if (m_grid && m_appLayoutMode == AppLayoutMode::DynamicLine) {
        streamPage = std::max(0, m_grid->focusedGlobalIndex());
        streamPageSize = 1;
    } else if (m_grid) {
        streamPage = m_grid->currentPage();
        streamPageSize = m_grid->iconsPerPage();
    }
    if (m_leaveIconsLateWatch && m_grid) {
        const float late = std::chrono::duration<float>(
            std::chrono::steady_clock::now() - m_leaveIconsLateSince).count();
        if (!m_iconStreamer.needsVisibleLoads(streamPage, streamPageSize) || late > 5.f) {
            DebugLog::log("[leave] page icons complete %.2fs after the splash gave up%s",
                          late, late > 5.f ? " (gave up watching)" : "");
            if (late > 5.f)
                m_iconStreamer.needsVisibleLoads(streamPage, streamPageSize, true);
            m_leaveIconsLateWatch = false;
        }
    }
    if (m_deferredInitialAssetFrames == 0 && m_grid
        && (m_iconStreamer.needsVisibleLoads(streamPage, streamPageSize)
            || m_iconStreamer.needsNeighbourLoads(streamPage, streamPageSize, app().gpu()))
        && m_layoutTransition.kind == LayoutTransitionKind::Idle) {
        m_iconStreamer.onPageChanged(streamPage, streamPageSize,
                                     app().gpu(), app().renderer(),
                                     m_grid->allIcons());
    }

    if (m_deferredProfileListFuture.valid() &&
        m_deferredProfileListFuture.wait_for(std::chrono::seconds(0)) ==
            std::future_status::ready) {
        try {
            m_deferredProfileListFuture.get();
            if (m_deferredProfileList) {
                m_pendingProfileUids = std::move(m_deferredProfileList->uids);
                m_pendingProfileIndex = 0;
                m_deferredProfileFrames = 1;
                DebugLog::log("[profiles] deferred accountListAllUsers rc=0x%X count=%d",
                              m_deferredProfileList->result,
                              static_cast<int>(m_pendingProfileUids.size()));
                if (m_pendingProfileUids.empty())
                    finishProfileLoading();
            }
        } catch (const std::exception& ex) {
            DebugLog::log("[profiles] deferred enumeration failed: %s", ex.what());
            finishProfileLoading();
        } catch (...) {
            DebugLog::log("[profiles] deferred enumeration failed: unknown exception");
            finishProfileLoading();
        }
        m_deferredProfileList.reset();
    }


    if (m_deferredProfileFrames > 0) {
        --m_deferredProfileFrames;
    } else if (m_pendingProfileIndex < m_pendingProfileUids.size()) {
        const bool visibleIconsBusy = m_grid && m_iconStreamer.needsVisibleLoads(
            streamPage, streamPageSize);
        if (!visibleIconsBusy)
            loadNextProfile();
    }

    if (m_returnFadeTimer > 0.f)
        m_returnFadeTimer = std::max(0.f, m_returnFadeTimer - dt);
    if (m_tutorialStartupFadeTimer > 0.f)
        m_tutorialStartupFadeTimer = std::max(0.f, m_tutorialStartupFadeTimer - dt);
    if (m_tutorialStartupFadeDeadlineTick != 0 &&
        armGetSystemTick() >= m_tutorialStartupFadeDeadlineTick) {
        m_tutorialStartupFadeTimer = 0.f;
        m_tutorialStartupFadeDeadlineTick = 0;
    }

    if (m_nativeLeaveT >= 0.f) { // leaving for a system applet: music and picture fade out together
        m_nativeLeaveT = std::min(1.f, m_nativeLeaveT + dt / kNativeLeaveDur);
        m_audio.setMusicFade(1.f - m_nativeLeaveT);
        m_musicFadeActive = true;
        if (m_nativeLeaveT >= 1.f) {
            auto launch = std::move(m_nativeLaunch);
            m_nativeLaunch = {};
            if (m_leaveSaveJob)
                m_threadPool.submit(std::exchange(m_leaveSaveJob, {}), true);
            if (launch) launch(); // on success HOME exits right here
            if (app().isRunning()) { // it did not open: come back
                m_nativeLeaveT = -1.f;
                m_returnFadeTimer = kReturnFadeInDur;
            }
        }
    } else if (m_launchAnim && m_launchAnim->isPlaying()) { // fade out music while the launch animation is playing
        const float t = m_launchAnim->musicFadeProgress();
        m_audio.setMusicFade(1.f - nxui::Easing::outQuad(t));
        m_musicFadeActive = true;
        if (t >= 0.98f && m_audio.isPlaying()) {
            persistMusicPlaybackState();
            m_audio.pause();
        }
    } else if (m_musicFadeActive) { // cancel fade if the animation was interrupted
        m_musicFadeActive = false;
        m_audio.setMusicFade(1.f);
    }
    // The leave frame (~900 KB) is written once the launch fade has paused the
    // music: the write stalled SDL_mixer's streamed SD reads inside the audio
    // callback, and every frame's Mix_VolumeMusic waited on it (200-550 ms
    // freezes). The pool still finishes it before HOME exits.
    if (m_leaveSaveJob && m_nativeLeaveT < 0.f
        && !(m_launchAnim && m_launchAnim->isPlaying() && m_audio.isPlaying()))
        m_threadPool.submit(std::exchange(m_leaveSaveJob, {}), true);

    if (m_audioStarted) {
        g_uiStage.store("audio");
        m_audio.update(dt);
        g_uiStage.store("update");
    }

    if (m_quickSettings && m_quickSettings->isActive()) {
        g_uiStage.store("quick settings music");
        m_quickSettings->refreshMusicState();
        g_uiStage.store("update");
    }

    lap("streamer+profiles+audio");
    syncThemePackageTransfer();
    retryPendingBackgroundImage();

    if (m_deferredInitialAssetFrames > 0) {
        --m_deferredInitialAssetFrames;
        if (m_deferredInitialAssetFrames == 0) {
            DebugLog::log("[init] deferred initial icon/sidebar uploads start");
            lap("before deferred");
            if (m_deferredStaticTextures) {
                m_deferredStaticTextures = false;
                loadStaticTextures();
            }
            lap("deferred: static textures");
            if (m_grid) {
                int page = 0, pageSize = 1;
                if (m_appLayoutMode == AppLayoutMode::DynamicLine) {
                    page = std::max(0, m_grid->focusedGlobalIndex());
                    pageSize = 1;
                } else {
                    page = m_grid->currentPage();
                    pageSize = std::max(1, m_grid->iconsPerPage());
                }
                m_iconStreamer.onPageChanged(page, pageSize,
                                             app().gpu(), app().renderer(),
                                             m_grid->allIcons());
            }
            lap("deferred: page icons");
            reloadSidebarIcons();
            lap("deferred: sidebar icons");
            DebugLog::log("[init] deferred initial icon/sidebar uploads done");
        }
    }
    lap("deferred assets");
    // The rest of the alphabet, a letter a frame once HOME is up.
    if (m_profFrames >= 5 && !leaveSplashActive() && !m_lockScreenActive)
        warmNextGlyph();
    // The pack's glyphs HOME doesn't show, once it is up.
    if (m_deferredInitialAssetFrames == 0 && !leaveSplashActive())
        if (auto task = switchu::icons::takePackGlyphsTask())
            m_threadPool.submit(std::move(task));
    switchu::icons::uploadPackGlyphs(app().gpu(), app().renderer());
    if (m_saveWidgetsWhenShown && m_profFrames >= 5 && !leaveSplashActive()) {
        m_saveWidgetsWhenShown = false;
        m_threadPool.submit(m_widgetStore.saveTask());
    }

    // Warm the poster-presence cache off-thread once the first frames are out,
    // so the first grid<->row switch doesn't stat every title on the UI thread.
    if (!m_posterPresenceWarmStarted && m_deferredInitialAssetFrames == 0
        && !leaveSplashActive() && m_model.count() > 0) {
        m_posterPresenceWarmStarted = true;
        std::vector<std::uint64_t> ids;
        ids.reserve(static_cast<std::size_t>(m_model.count()));
        for (int i = 0; i < m_model.count(); ++i) {
            const auto id = m_model.at(i).titleId;
            if (id != 0)
                ids.push_back(id);
        }
        (void)m_threadPool.submit([ids = std::move(ids)]() {
            SteamGridDbManager::warmPosterPresence(ids);
        });
        if (m_quickSettings) (void)m_threadPool.submit(m_quickSettings->predecodeIconsTask());
    }

    // Pre-scan installed themes / icon packs off-thread once HOME has settled
    // (music restore done) so the first Theme Shop open doesn't walk the SD card.
    if (!m_themeShopScanWarmStarted && m_posterPresenceWarmStarted
        && !m_audioPlaybackRestorePending && !m_audioSeekAfterHoldoff
        && !m_allPresets.empty()) {
        if (m_themeShopScanWarmDelay > 0)
            --m_themeShopScanWarmDelay;
        else
            warmThemeShopScan();
    }

    // R3 "Info": show / hide the legend (the Info chip itself always stays).
    // Keyboard keeps Info so a dense shortcut row can be tucked away; Controller
    // Test still blocks it (R3 is under test there).
    if (app().input().isDown(nxui::Button::RStick) && !leaveSplashActive() && !m_lockViewActive
        && !(m_controllerTest && m_controllerTest->isActive())
        && !(m_heroCustomize && m_heroCustomize->isActive()
            && m_heroCustomize->isAdjusting())
        && !(m_launchAnim && m_launchAnim->isPlaying())
        && !m_hintCapsules.empty()) {
        m_config.actionHintsVisible = !m_config.actionHintsVisible;
        queueConfigSave();
        m_audio.playSfx(Sfx::Navigate);
    }

    // Public HTTPS clock sync once per console boot (quiet; retry until online).
    if (m_config.webClockSyncEnabled && !m_webClockBootSyncStarted) {
        if (leaveSplashActive() || m_deferredInitialAssetFrames > 0) {
            m_webClockBootSyncDelayFrames =
                std::max(m_webClockBootSyncDelayFrames, 90);
        } else if (m_webClockBootSyncDelayFrames > 0) {
            --m_webClockBootSyncDelayFrames;
        } else if (!themeshop::http::isInternetReadyForHttp()) {
            m_webClockBootSyncDelayFrames = 45;
        } else {
            m_webClockBootSyncStarted = true;
            createSettings();
            if (m_settings) {
                m_settings->setWebClockSyncState(true);
                DebugLog::log("[boot] starting public web clock sync");
                m_settings->startWebClockSync(true);
            }
        }
    }
    if (m_settings) {
        m_settings->pollClockSync();
        m_settings->pollClockVerify();
        // Build every Settings tab in the background once HOME has settled
        // (~10 s after the deferred boot work), one tab at a time, so even the
        // first open shows content at once.
        if (!m_settingsPreloadStarted && !leaveSplashActive()
            && m_deferredInitialAssetFrames <= 0
            && ++m_settingsPreloadDelayFrames >= 600) {
            m_settingsPreloadStarted = true;
            DebugLog::log("[perf] settings preload start");
            m_settings->startPreload();
        }
        m_settings->backgroundTick();
    }

    // Finish music start only after leave-splash + deferred assets. Doing
    // Mix_PlayMusic/seek in the same burst as sidebar/icon GPU uploads was
    // freezing AppletReturn (menu.log stopped right after deferred uploads).
    // Nor while locked: HOME stays silent until the unlock, and unlocking back
    // into a suspended title never starts it at all.
    if (m_audioPlaybackRestorePending
        && m_audioStarted
        && !m_lockScreenActive
        && !m_lockGameBackdrop
        && !leaveSplashActive()
        && m_deferredInitialAssetFrames == 0) {
        if (m_audioPlaybackRestoreDelayFrames > 0)
            --m_audioPlaybackRestoreDelayFrames;
        if (m_audioPlaybackRestoreDelayFrames == 0) {
            DebugLog::log("[boot] restoring music playback");
            m_audioPlaybackRestorePending = false;
            if (m_audio.reconcileResumeConfig(m_config.musicTrackIndex,
                                              m_config.musicPositionSeconds,
                                              m_config.musicTrackKey,
                                              m_config.musicPlaylistOrder)) {
                DebugLog::log(
                    "[boot] music resume config reconciled key=%s index=%d pos=%.2f order=%zu",
                    m_config.musicTrackKey.c_str(),
                    m_config.musicTrackIndex,
                    m_config.musicPositionSeconds,
                    m_config.musicPlaylistOrder.size());
                if (!m_config.musicPlaylistOrder.empty())
                    m_audio.applyPlaylistOrder(m_config.musicPlaylistOrder);
                queueConfigSave();
            }
            // The console starts with the theme's HOME song, from the top, not
            // wherever the last session's playlist stopped.
            // ponytail: found by its title ("Home Menu", the Wii U preset's);
            // a preset field naming its default track if other presets need it.
            if (m_consoleBoot && m_audio.trackCount() > 0) {
                const auto& tracks = m_audio.tracks();
                const auto home = std::find_if(tracks.begin(), tracks.end(), [](const auto& t) {
                    return t.title.find("Home Menu") != std::string::npos;
                });
                const auto& track = home != tracks.end() ? *home : tracks.front();
                m_config.musicTrackKey = track.relativeKey;
                m_config.musicTrackIndex = static_cast<int>(&track - tracks.data());
                m_config.musicPositionSeconds = 0.f;
            }
            DebugLog::log(
                "[boot] music restore target key=%s index=%d pos=%.2f enabled=%d resumePos=%d",
                m_config.musicTrackKey.c_str(),
                m_config.musicTrackIndex,
                m_config.musicPositionSeconds,
                m_config.musicEnabled ? 1 : 0,
                m_config.musicResumePosition ? 1 : 0);
            m_audio.setResumePositionEnabled(m_config.musicResumePosition);
            PerfProbe probeRestore("boot.music restorePlaybackState", 15);
            m_audio.restorePlaybackState(m_config.musicTrackIndex,
                                         m_config.musicPositionSeconds,
                                         localMusicWanted(),
                                         m_config.musicTrackKey);
            // Hard seeks run from AudioManager::update after a short warm-up so
            // Mix_SetMusicPosition is not on the splash/GPU-upload frame (deep
            // MP3 seeks have frozen AppletReturn). Unsafe seeks are dropped
            // inside sanitizeResumeSeekUnlocked — resume still picks the track.
            m_audioSeekAfterHoldoff = m_audio.hasDeferredSeek();
            DebugLog::log("[boot] music playback restore returned deferredSeek=%d",
                          m_audio.hasDeferredSeek() ? 1 : 0);
        }
    } else if (m_audioSeekAfterHoldoff
               && !leaveSplashActive()
               && !m_audio.hasDeferredSeek()) {
        DebugLog::log("[boot] deferred music seek settled");
        m_audioSeekAfterHoldoff = false;
    }

    if (m_audioInitPending) {
        if (m_launcher.appHasForeground()) {
            if (!m_audioHeldLogged) {
                m_audioHeldLogged = true;
                DebugLog::log("[audio] held back: an application still has foreground");
            }
        } else {
            m_audioInitPending = false;
            DebugLog::log("[audio] no foreground application; starting audio subsystem");
            // Its own thread: in the pool it queued 0.4-0.6 s behind the
            // startup loads, and the music came that much later.
            m_audioFuture = std::async(std::launch::async, [this]() {
                m_audio.initialize();
                if (!isPackageSoundPreset(m_config.soundPreset) &&
                    m_config.soundPreset != kBuiltInSoundPreset) {
                    DebugLog::log("[audio] preset '%s' is no longer shipped, falling back to '%s'",
                                  m_config.soundPreset.c_str(), kBuiltInSoundPreset);
                    m_config.soundPreset = kBuiltInSoundPreset;
                }
                // The sound effects load beside the music, not after it: a
                // game closed right away still gets its sounds.
                const std::string preset = resolveSoundPresetId(m_config.soundPreset);
                m_audio.setSfxLoading(true);
                m_sfxLoad = std::async(std::launch::async, [this, preset]() {
                    loadSoundPreset(preset, /*sfx=*/true, /*music=*/false);
                    m_audio.setSfxLoading(false);
                });
                loadSoundPreset(preset, /*sfx=*/false);
            });
        }
    }

    if (!m_audioStarted && m_audioFuture.valid() &&
        m_audioFuture.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        DebugLog::log("[boot] audio future ready — applying volume/playlist (playback delayed)");
        PerfProbe probeAudioReady("boot.audio future apply", 15);
        m_audioFuture.get();
        m_audio.setVolume(m_config.musicVolume);
        m_audio.setSfxVolume(m_config.sfxVolume);
        m_audio.setResumePositionEnabled(m_config.musicResumePosition);
        m_audio.setShuffle(m_config.musicShuffle);
        m_audio.setRepeatMode(static_cast<MusicRepeatMode>(
            std::clamp(m_config.musicRepeatMode, 0, 2)));
        if (!m_config.musicPlaylistOrder.empty())
            m_audio.applyPlaylistOrder(m_config.musicPlaylistOrder);
        m_loadedSoundPreset = resolveSoundPresetId(m_config.soundPreset);
        m_audioStarted = true;
        m_audioPlaybackRestorePending = true;
        // Music was never the deferred spike — resume as soon as splash clears.
        m_audioPlaybackRestoreDelayFrames = 0;
        DebugLog::log("[init] Audio ready (deferred); playback restore armed delay=%d",
                      m_audioPlaybackRestoreDelayFrames);
    }

    if (m_presetChangePending && m_audioFuture.valid() &&
        m_audioFuture.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        m_audioFuture.get();
        m_audio.setVolume(m_config.musicVolume);
        m_audio.setSfxVolume(m_config.sfxVolume);
        m_audio.setShuffle(m_config.musicShuffle);
        m_audio.setRepeatMode(static_cast<MusicRepeatMode>(
            std::clamp(m_config.musicRepeatMode, 0, 2)));
        if (!m_config.musicPlaylistOrder.empty())
            m_audio.applyPlaylistOrder(m_config.musicPlaylistOrder);
        // A preset change swaps the whole playlist, so the saved index/position
        // can point past the new tracks. Arm a delayed start — Mix_PlayMusic on
        // the same frame as theme Apply / shop GPU work has soft-locked (BOTW).
        m_audio.restorePlaybackState(0, 0.f, /*playing=*/false);
        m_config.musicTrackIndex = 0;
        m_config.musicPositionSeconds = 0.f;
        m_config.musicTrackKey = m_audio.currentTrackKey();
        m_audioSeekAfterHoldoff = false;
        m_loadedSoundPreset = m_pendingSoundPreset.empty() ? resolveSoundPresetId(m_config.soundPreset)
                                                           : m_pendingSoundPreset;
        m_pendingSoundPreset.clear();
        m_presetChangePending = false;
        if (localMusicWanted() && m_audio.trackCount() > 0 &&
            (m_systemAsleep || (m_lockScreenActive && !lockAllowsLocalMusic()))) {
            // Asleep or on a lock that keeps HOME's songs quiet: the wake or
            // the unlock starts it (from its first song, set above).
            m_themeMusicStartPending = false;
            m_musicWasPlayingBeforeSleep = true;
        } else if (localMusicWanted() && m_audio.trackCount() > 0) {
            m_themeMusicStartPending = true;
            m_themeMusicStartDelayFrames = 8;
            m_themeMusicStartTrackIndex = 0;
        } else {
            m_themeMusicStartPending = false;
        }
        DebugLog::log("[audio] Preset change complete: %s (playArmed=%d)",
                      m_config.soundPreset.c_str(),
                      m_themeMusicStartPending ? 1 : 0);
    }

    if (m_themeMusicMergePending && m_audioFuture.valid() &&
        m_audioFuture.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        m_audioFuture.get();
        m_themeMusicMergePending = false;
        persistMusicPlaybackState(false);
        queueConfigSave();
        const int startIdx = std::clamp(m_themeMusicMergeFirstIndex,
                                        0,
                                        std::max(0, m_audio.trackCount() - 1));
        if (m_themeMusicMergePlay && m_audio.trackCount() > m_themeMusicMergeFirstIndex) {
            m_themeMusicStartPending = true;
            m_themeMusicStartDelayFrames = 8;
            m_themeMusicStartTrackIndex = startIdx;
            DebugLog::log("[audio] theme music merge complete; play armed index=%d", startIdx);
        } else {
            DebugLog::log("[audio] theme music merge complete; play skipped");
        }
        m_themeMusicMergePlay = false;
    }

    if (m_themeMusicStartPending) {
        if (m_themeMusicStartDelayFrames > 0) {
            --m_themeMusicStartDelayFrames;
        } else {
            m_themeMusicStartPending = false;
            const int idx = std::clamp(m_themeMusicStartTrackIndex,
                                       0,
                                       std::max(0, m_audio.trackCount() - 1));
            if (m_audio.trackCount() > 0) {
                DebugLog::log("[audio] delayed theme music start index=%d", idx);
                m_audio.playTrackAt(idx);
                m_config.musicTrackIndex = idx;
                m_config.musicPositionSeconds = 0.f;
                m_config.musicTrackKey = m_audio.currentTrackKey();
                persistMusicPlaybackState(true);
            }
        }
    }

    if (m_settingsNeedRefresh && m_settings) {
        m_settingsNeedRefresh = false;
        // Some of its rows show in Customize. Closed, it reloads when it opens.
        if (m_themeShop && m_themeShop->isActive()) m_themeShop->refreshTranslations();
        else m_settings->refreshTranslations();
    }

    if (m_pendingNetConnect) {
        m_pendingNetConnect = false;
        leaveToNative([this]() { m_launcher.launchNetConnect(); });
        return;
    }

#ifdef SWITCHU_MENU
    // Pop only when AM's event says there is data: the pop is an IPC into AM,
    // and every frame's empty pop waited out AM terminating a title (the
    // 250-800 ms freeze after "Close game"). eventWait(0) is a kernel check.
    if (!m_notifyEventReady)
        m_notifyEventReady = R_SUCCEEDED(appletGetPopInteractiveInDataEvent(&m_notifyEvent));
    if (!m_notifyEventReady || R_SUCCEEDED(eventWait(&m_notifyEvent, 0))) {
        AppletStorage notifySt;
        while (R_SUCCEEDED(appletPopInteractiveInData(&notifySt))) {
            switchu::smi::DaemonNotification notif{};
            s64 sz = 0;
            appletStorageGetSize(&notifySt, &sz);
            if (sz >= (s64)sizeof(notif))
                appletStorageRead(&notifySt, 0, &notif, sizeof(notif));
            appletStorageClose(&notifySt);

            if (notif.magic != switchu::smi::kNotifyMagic) continue;
            DebugLog::log("[notify] msg=%u", (unsigned)notif.msg);

            switch (notif.msg) {
            case switchu::smi::MenuMessage::HomeRequest:
                // Already on the menu — dismiss open folders/overlays. Do not
                // reuse HomeButton: that path re-focuses a title and can reopen
                // the folder (and re-capture a dimmed frosted backdrop).
                m_sysMsg.pushAction(SysAction::HomeDismiss);
                break;
            case switchu::smi::MenuMessage::ApplicationExited:
                m_launcher.setAppRunning(false);
                m_launcher.setAppHasForeground(false);
                m_launcher.setSuspendedTitleId(0);
                m_sysMsg.pushAction(SysAction::HomeButton);
                break;
            case switchu::smi::MenuMessage::ApplicationSuspended:
                m_launcher.setAppRunning(true);
                m_launcher.setAppHasForeground(false);
                m_launcher.setSuspendedTitleId(notif.app_id);
                m_sysMsg.pushAction(SysAction::HomeButton);
                break;
            case switchu::smi::MenuMessage::AppRecordsChanged:
            case switchu::smi::MenuMessage::GameCardMountFailure:
                m_refreshQueued = true;
                m_deferredRefreshFrames = std::max(m_deferredRefreshFrames, 3);
                break;
            case switchu::smi::MenuMessage::AppViewFlagsUpdate: {
                uint64_t tid = notif.app_id;
                uint32_t flags = notif.payload;
                m_model.updateViewFlags(tid, flags);
                for (auto& icon : m_grid->allIcons()) {
                    if (icon->titleId() == tid) {
                        bool launchable = (flags == 0) ||
                            (flags & switchu::ns::AppViewFlag_CanLaunch);
                        icon->setNotLaunchable(!launchable);
                        icon->setIsGameCard(
                            flags & switchu::ns::AppViewFlag_IsGameCard);
                        break;
                    }
                }
                break;
            }
            case switchu::smi::MenuMessage::BatteryStatusChanged: {
                const uint32_t percent = switchu::smi::batteryPayloadPercentage(notif.payload);
                const bool charging = switchu::smi::batteryPayloadCharging(notif.payload);
                applyConsoleBatteryStatus(static_cast<int>(percent), charging);
                DebugLog::log("[battery] daemon status percent=%u charging=%d",
                              (unsigned)percent,
                              charging ? 1 : 0);
                break;
            }
            case switchu::smi::MenuMessage::OperationModeChanged: {
                // Daemon processed AppletMessage_OperationModeChanged and sent
                // the fresh Console/Handheld value (menu libnx cache is stale).
                const int mode = static_cast<int>(notif.payload);
                DebugLog::log("[display] daemon operation mode -> %d (was %d)",
                              mode, m_lastOperationMode);
                m_lastOperationMode = mode;
                switchu::menu::applyScreenUnderscan(mode);
                applyHomeOrientationState(false);
                break;
            }
            case switchu::smi::MenuMessage::ShowLock:
                if (m_config.lockScreenEnabled)
                    enterLockView(false);
                break;
            case switchu::smi::MenuMessage::ParentalLock:
                m_parentalLockActive = true;
                DebugLog::log("[pctl] ParentalLock notification — showing Lock");
                enterLockView(false);
                break;
            case switchu::smi::MenuMessage::SleepSequence:
                // The daemon announces the sleep while the applet can still
                // react: stop presenting, pause the music and park the frame
                // work before the console stops responding.
                enterSystemSleep();
                break;
            case switchu::smi::MenuMessage::ScreenOff:
                enterScreenOff();
                break;
            case switchu::smi::MenuMessage::ScreenOn:
                leaveScreenOff();
                break;
            case switchu::smi::MenuMessage::WakeUp:
                leaveSystemSleep();
                m_clockService.invalidate();
                // The theme for the new hour was set in leaveSystemSleep(),
                // before the first frame.
                break;
            case switchu::smi::MenuMessage::OperationFailed:
                if (m_dialog) {
                    char message[96]{};
                    std::snprintf(message, sizeof(message),
                                  "%s (0x%08X)",
                                  nxui::I18n::instance().tr(
                                      "error.operation_failed", "Operation failed").c_str(),
                                  notif.payload);
                    m_dialogReturnFocus = focusManager().current();
                    m_dialog->show(
                        nxui::I18n::instance().tr(
                            "error.operation_failed", "Operation failed"),
                        message,
                        {{nxui::I18n::instance().tr("button.ok", "OK"),
                          []() {}, true}},
                        0, {});
                    focusManager().setFocus(m_dialog.get());
                }
                break;
            default:
                break;
            }
        }
    }
    m_sysMsg.pump();
    if (m_refreshCooldownFrames > 0)
        --m_refreshCooldownFrames;
    if (m_deferredRefreshFrames > 0)
        --m_deferredRefreshFrames;
    if (m_refreshQueued && m_deferredRefreshFrames == 0 &&
        !m_asyncRefreshPending && m_refreshCooldownFrames == 0) {
        DebugLog::log("[update] deferred refresh triggered, starting refreshAppList");
        refreshAppList();
    }
    if (m_asyncRefreshPending && m_appLoader.isReady()) {
        finalizeRefresh();
    }
#endif

    bool debugTouchBlocked = false;
#ifdef SWITCHU_DEBUG_UI
    debugTouchBlocked = m_showDebugOverlay;
#endif

    if (m_plusExitPending) {
        m_plusExitPendingTimer -= dt;
        if (m_plusExitPendingTimer <= 0.f) {
            m_plusExitPending = false;
            m_plusExitPendingTimer = 0.f;
#ifdef SWITCHU_HOMEBREW
            m_audio.playSfx(Sfx::ModalHide);
            app().requestExit();
#endif
        }
    }

    // HOME's own touch only on HOME: with Social, Achievements or the icon
    // picker up, a swipe would flip the page under it and a tap on the top
    // bar would open what is there.
    if (!debugTouchBlocked
        && m_navigator.route() == switchu::navigation::Route::Home
        && !m_launchAnim->isPlaying()
        && !m_folderClosing
        && !m_lockViewActive
        && !(m_contextMenu && m_contextMenu->isActive())
        && !(m_dialog && m_dialog->isActive())
        && !(m_quickSettings && m_quickSettings->isActive())
        && !(m_textEntry && m_textEntry->isActive())
        && !(m_themeShop && m_themeShop->isActive())
        && !(m_settings && m_settings->isActive())
        && !(m_gameOptions && m_gameOptions->isActive())
        && !(m_folderOptions && m_folderOptions->isActive())
        && !(m_controllerTest && m_controllerTest->isActive())
        && !(m_profileCarousel && m_profileCarousel->isActive())
        && !(m_userSelect && m_userSelect->isActive())
        && !(m_progressDialog && m_progressDialog->isActive()))
    {
        handleTouch();
    }

    bool dialogActiveNow = (m_dialog && m_dialog->isActive());
    const bool textEntryActive = m_textEntry && m_textEntry->isActive();
    if (!debugTouchBlocked && !textEntryActive &&
        m_contextMenu && m_contextMenu->isActive())
        m_contextMenu->handleTouch(app().input());
    if (!debugTouchBlocked && !textEntryActive && dialogActiveNow)
        m_dialog->handleTouch(app().input());

    const bool lockAuthActive = m_lockAuthOverlay && m_lockAuthOverlay->isActive();

    if (!debugTouchBlocked && !textEntryActive && !lockAuthActive &&
        m_themeShop && m_themeShop->isActive() && !(m_iconPicker && m_iconPicker->isOpen()))
        m_themeShop->handleTouch(app().input());

    if (!debugTouchBlocked && !textEntryActive && !lockAuthActive && m_settings && m_settings->isActive()
        && !(m_controllerTest && m_controllerTest->isActive())) {
        m_settings->handleTouch(app().input());
    }

    if (!debugTouchBlocked && !textEntryActive && m_gameOptions && m_gameOptions->isActive()
        && !(m_steamGridDbPicker && m_steamGridDbPicker->isActive())
        && !(m_heroCustomize && m_heroCustomize->isActive()))
        m_gameOptions->handleTouch(app().input());

    if (!debugTouchBlocked && !textEntryActive &&
        m_heroCustomize && m_heroCustomize->isActive())
        m_heroCustomize->handleFrame(app().input());

    if (!debugTouchBlocked && !textEntryActive &&
        m_steamGridDbPicker && m_steamGridDbPicker->isActive())
        m_steamGridDbPicker->handleTouch(app().input());

    if (!debugTouchBlocked && !textEntryActive &&
        m_folderOptions && m_folderOptions->isActive()
        && !(m_steamGridDbPicker && m_steamGridDbPicker->isActive()))
        m_folderOptions->handleTouch(app().input());

    if (!debugTouchBlocked && !textEntryActive &&
        m_controllerTest && m_controllerTest->isActive())
        m_controllerTest->handleTouch(app().input());

    const bool achievementsActive = m_achievements && m_achievements->isActive();
    if (!debugTouchBlocked && !textEntryActive && achievementsActive)
        m_achievements->handleTouch(app().input());
    else if (!debugTouchBlocked && !textEntryActive && m_iconPicker && m_iconPicker->isActive())
        m_iconPicker->handleTouch(app().input());
    else if (!debugTouchBlocked && !textEntryActive && m_social && m_social->isActive())
        m_social->handleTouch(app().input());
    else if (!debugTouchBlocked && !textEntryActive &&
        m_profileCarousel && m_profileCarousel->isActive()
        // Manage users' menu and its "remove?" dialog sit over the card.
        && !(m_contextMenu && m_contextMenu->isActive()) && !(m_dialog && m_dialog->isActive()))
        m_profileCarousel->handleTouch(app().input());

    if (!debugTouchBlocked && m_textEntry && m_textEntry->isActive())
        m_textEntry->handleTouch(app().input());

    if (!debugTouchBlocked && m_progressDialog && m_progressDialog->isActive())
        m_progressDialog->handleTouch(app().input());

    if (!debugTouchBlocked && m_lockAuthOverlay && m_lockAuthOverlay->isActive()) {
        m_lockAuthOverlay->handleInput(app().input());
    } else if (!debugTouchBlocked && m_lockViewActive && m_lockScreen
               && !(m_textEntry && m_textEntry->isActive())) {
        m_lockScreen->handleTouch(app().input());
    }

    if (m_dialogWasActive && !dialogActiveNow) {
        if (isCurrentFocusableWidget(m_dialogReturnFocus)) {
            m_suppressNextNavigateSfx = true;
            focusManager().setFocus(m_dialogReturnFocus);
        }
        m_dialogReturnFocus = nullptr;
    }
    m_dialogWasActive = dialogActiveNow;

    if (!debugTouchBlocked && m_userSelect && m_userSelect->isActive())
        m_userSelect->handleTouch(app().input());

    if (!(m_userSelect && m_userSelect->isActive())
        && !(m_dialog && m_dialog->isActive())
        && !(m_quickSettings && m_quickSettings->isActive())
        && !(m_textEntry && m_textEntry->isActive())
        && !(m_lockAuthOverlay && m_lockAuthOverlay->isActive())
        && !m_launchAnim->isPlaying())
    {
        auto* cur = focusManager().current();
        if (!cur || !cur->isFocusable()) {
            if (m_themeShop && m_themeShop->isActive()) {
                focusManager().setFocus(m_themeShop.get());
            } else if (m_controllerTest && m_controllerTest->isActive()) {
                focusManager().setFocus(m_controllerTest.get());
            } else if (m_achievements && m_achievements->isActive()) {
                focusManager().setFocus(m_achievements.get());
            } else if (m_social && m_social->isOpen()) {
                focusManager().setFocus(m_social.get());
            } else if (m_profileCarousel && m_profileCarousel->isOpen()) {
                focusManager().setFocus(m_profileCarousel.get());
            } else if (m_gameOptions && m_gameOptions->isActive()) {
                focusManager().setFocus(m_gameOptions.get());
            } else if (m_folderOptions && m_folderOptions->isActive()) {
                focusManager().setFocus(m_folderOptions.get());
            } else if (m_settings && m_settings->isActive()) {
                focusManager().setFocus(m_settings.get());
            } else {
                auto* target = m_grid->focusManager().current();
                if (target)
                    focusManager().setFocus(target);
            }
        }
    }

    const bool cornersMoved = placeBarCorners(dt);
    m_sidebar.update(dt, focusManager().current());
    // The grid keeps a focus of its own, and rebuilding it (Change View, a
    // page refill) pops its tile even while HOME's focus is on the chrome.
    // Only HOME's focus may show a tile focused.
    if (m_grid && m_navigator.route() == switchu::navigation::Route::Home
        && focusRoot() == &rootBox()) {
        nxui::Widget* tile = m_grid->focusManager().current();
        if (tile && tile != focusManager().current() && tile->tag() == "glossy_icon"
            && static_cast<GlossyIcon*>(tile)->isFocusShown())
            tile->onFocusLost();
    }
    // Carrying a panel button lives on its keys having focus. Whatever took
    // focus away (lock screen on wake, a system dialog, a launch) or rebuilt
    // the panel ends it there, the button where it was carried, and leaves
    // focus with whoever took it: never a button jiggling that B can't put down.
    if (m_sidebarMoving
        && (focusManager().current() != m_sidebarMoveKeys.get()
            || m_navigator.route() != switchu::navigation::Route::Home
            || m_openFolderId != 0
            || !m_sidebar.isPanelButton(m_sidebarMoving))) {
        DebugLog::log("[sidebar] move ended: focus or panel changed under it");
        finishSidebarMove(true, false);
    }
    {
        // The ring only moves on a focus change: while the focused panel button
        // glides somewhere (a move cancelled, a button removed or added beside
        // it) it rides along, and lands with it on the last frame.
        const nxui::Widget* focused = focusManager().current();
        const bool riding = m_sidebar.isGliding(m_sidebarMoving ? m_sidebarMoving : focused)
            || (cornersMoved && focused
                && (focused == m_profileLock.get() || focused == m_musicChip.get()
                    || focused == m_network.get() || focused == m_battery.get()));
        if (riding || m_sidebarRingRiding) {
            const bool pending = m_snapHomeFocus;
            m_snapHomeFocus = true;
            updateCursor();
            m_snapHomeFocus = pending && m_snapHomeFocus; // not used up: as it was
        }
        m_sidebarRingRiding = riding;
    }
#ifdef SWITCHU_MENU
    m_sidebar.markSuspended(m_launcher.suspendedTitleId());
#endif

    nxui::AnimationManager::instance().update(motionDt);

    // Re-sample the focus ring every frame when the focused tile is moving or
    // focus-scaling: dynamic-line / morph (carousel motion), and grid 2x3 /
    // 4x2 / 2x1 (outside-fit ring must track focusScale like the green pulse).
    if (m_grid) {
        auto* focused = focusManager().current();
        if (focused && focused->tag() == "glossy_icon") {
            bool resample = m_grid->isDynamicLine() || m_grid->isLayoutMorphing();
            if (!resample && !m_editMode) {
                auto* icon = static_cast<GlossyIcon*>(focused);
                const int cols = icon->gridSpanColumns();
                const int rows = icon->gridSpanRows();
                resample =
                    switchu::widgets::isTallPosterGameTile(cols, rows)
                    || switchu::widgets::isLandscapeWideGameTile(cols, rows);
            }
            if (resample)
                updateCursor();
        }
    }

    // Sample the cursor after animation update to avoid one-frame lag.
    updateEditGhost(dt);

    if (m_editMode && m_editGhostIcon)
        m_editGhostIcon->update(dt);
}

// Legend entries for the current screen, plus the always-visible R3 "Info" chip.
// With the legend hidden only Info remains.
std::vector<WiiUMenuApp::ActionHint> WiiUMenuApp::buildActionHints() {
    std::vector<ActionHint> hints = buildScreenActionHints();
    if (hints.empty())
        return hints;
    const bool controllerTest = m_controllerTest && m_controllerTest->isActive();
    // Controller Test: always expand Hold close / Touch test. L3/R3 are part of
    // the button grid here, so the Info toggle is unreachable / misleading —
    // a hidden legend soft-locks players who don't know to hold B.
    if (!m_config.actionHintsVisible && !controllerTest)
        hints.clear();
    const bool textEntry = m_textEntry && m_textEntry->isActive();
    // Cap screen hints so Info (always last) is not dropped by kHintMaxItems.
    // Keyboard keeps the full shortcut set (+ Info) and wraps inside its footer.
    const int screenCap = textEntry ? 10 : (kHintMaxItems - 1);
    if ((int)hints.size() > screenCap)
        hints.resize((size_t)screenCap);
    // Hero adjust binds R-Stick to zoom. Controller Test skips Info because R3
    // is under test and cannot hide/show the legend. Keyboard keeps Info so
    // the dense shortcut row can be tucked with R3.
    const bool skipInfo =
        (m_heroCustomize && m_heroCustomize->isActive()
            && m_heroCustomize->isAdjusting())
        || controllerTest;
    if (!skipInfo) {
        hints.push_back({buttonGlyph(nxui::Button::RStick),
                         nxui::I18n::instance().tr("hint.info", "Info")});
    }
    return hints;
}

std::vector<WiiUMenuApp::ActionHint> WiiUMenuApp::buildScreenActionHints() {
    std::vector<ActionHint> hints;
    auto& i18n = nxui::I18n::instance();
    auto add = [&](const std::string& icon, const std::string& label) {
        if (!icon.empty() && !label.empty())
            hints.push_back({icon, label});
    };
    auto addVoiceControls = [&]() {
        if (!m_config.accessibilityEnabled)
            return;
        // HOME + orientation button: L3 cycles orientation (QS still owns L3
        // for Repeat while open). Keep L3=Repeat elsewhere.
        const bool l3IsOrientation =
            m_navigator.route() == switchu::navigation::Route::Home
            && m_config.homeOrientationButton
            && !(m_quickSettings && m_quickSettings->isActive());
        if (!l3IsOrientation)
            add(buttonGlyph(nxui::Button::LStick), i18n.tr("hint.repeat", "Repeat"));
        add(buttonGlyph(nxui::Button::Plus) + buttonGlyph(nxui::Button::Minus),
            i18n.tr("hint.voice", "Voice"));
    };

    if (m_launchAnim && m_launchAnim->isPlaying())
        return hints;

    if (m_quickSettings && m_quickSettings->isActive()) {
        // The player draws its buttons beside its controls.
        if (m_quickSettings->isPlayerMode())
            return hints;
        // The music's buttons everywhere: L previous, R next, ZR play/pause.
        if (m_quickSettings->isCoverFullscreen()) {
            add(buttonGlyph(nxui::Button::A), i18n.tr("hint.select", "Select"));
            add(buttonGlyph(nxui::Button::L) + buttonGlyph(nxui::Button::R),
                i18n.tr("hint.skip", "Skip"));
            add(buttonGlyph(nxui::Button::ZR), i18n.tr("quicksettings.play_pause", "Play/Pause"));
            add(buttonGlyph(nxui::Button::Plus),
                i18n.tr("quicksettings.playlist", "Playlist"));
            add(buttonGlyph(nxui::Button::B) + buttonGlyph(nxui::Button::Minus),
                i18n.tr("hint.close", "Close"));
            return hints;
        }
        if (m_quickSettings->isPlaylistReorderMode()) {
            add(dpadGlyph(), i18n.tr("hint.move", "Move"));
            add(buttonGlyph(nxui::Button::A), i18n.tr("hint.place", "Place"));
            add(buttonGlyph(nxui::Button::B), i18n.tr("hint.cancel", "Cancel"));
        } else if (m_quickSettings->isPlaylistOpen()) {
            add(buttonGlyph(nxui::Button::A), i18n.tr("hint.select", "Select"));
            if (!m_quickSettings->hasAlbumFolders())
                add(buttonGlyph(nxui::Button::Y), i18n.tr("hint.move", "Move"));
            add(buttonGlyph(nxui::Button::X), i18n.tr("hint.artwork", "Art"));
            add(buttonGlyph(nxui::Button::Plus), i18n.tr("quicksettings.playlist", "Playlist"));
            if (m_quickSettings->isCoverFullscreen() == false)
                add(buttonGlyph(nxui::Button::Minus), i18n.tr("hint.fullscreen", "Fullscreen"));
            add(buttonGlyph(nxui::Button::B), i18n.tr("hint.back", "Back"));
        }
        // The panel: its music buttons carry their glyphs, as in the player.
        return hints;
    }

    if (m_textEntry && m_textEntry->isActive()) {
        if (m_textEntry->fieldFocused()) {
            add(dpadGlyph(), i18n.tr("hint.caret", "Caret"));
            add(buttonGlyph(nxui::Button::A), i18n.tr("hint.keys", "Keys"));
            add(buttonGlyph(nxui::Button::Y), i18n.tr("hint.select_all", "Select all"));
        } else {
            add(buttonGlyph(nxui::Button::A), i18n.tr("hint.type", "Type"));
            add(buttonGlyph(nxui::Button::X), i18n.tr("hint.erase", "Erase"));
            add(buttonGlyph(nxui::Button::Y), i18n.tr("hint.shift", "Shift"));
            if (m_textEntry->isPassword()) {
                add(buttonGlyph(nxui::Button::Minus), i18n.tr("hint.show_hide", "Show/Hide"));
            } else {
                add(buttonGlyph(nxui::Button::L) + buttonGlyph(nxui::Button::R),
                    i18n.tr("hint.symbols", "Symbols"));
                // Minus toggles Compact ↔ Full (same as the Size chip).
                add(buttonGlyph(nxui::Button::Minus), i18n.tr("hint.size", "Size"));
            }
        }
        add(buttonGlyph(nxui::Button::ZL), i18n.tr("hint.clear", "Clear"));
        add(buttonGlyph(nxui::Button::ZR), i18n.tr("hint.style", "Style"));
        add(buttonGlyph(nxui::Button::Plus), i18n.tr("hint.ok", "OK"));
        add(buttonGlyph(nxui::Button::B), i18n.tr("hint.cancel", "Cancel"));
        return hints;
    }

    if (m_contextMenu && m_contextMenu->isGridPicker()) {
        add(dpadGlyph(), i18n.tr("page_tools.grid_change", "Columns and rows"));
        if (m_contextMenu->gridPickerCanFollow())
            add(buttonGlyph(nxui::Button::Minus), i18n.tr("folder.grid_home", "Same as HOME"));
        add(buttonGlyph(nxui::Button::A), i18n.tr("page_tools.done", "Done"));
        add(buttonGlyph(nxui::Button::B), i18n.tr("button.cancel", "Cancel"));
        return hints;
    }
    if (m_contextMenu && m_contextMenu->isActive()) {
        add(buttonGlyph(nxui::Button::A), i18n.tr("hint.select", "Select"));
        add(buttonGlyph(nxui::Button::B), i18n.tr("hint.back", "Back"));
        return hints;
    }

    if (m_dialog && m_dialog->isActive()) {
        add(buttonGlyph(nxui::Button::A), i18n.tr("hint.confirm", "Confirm"));
        add(buttonGlyph(nxui::Button::B), i18n.tr("hint.back", "Back"));
        addVoiceControls();
        return hints;
    }

    if (m_progressDialog && m_progressDialog->isActive()) {
        if (m_progressDialog->isCancellable())
            add(buttonGlyph(nxui::Button::B), i18n.tr("hint.cancel", "Cancel"));
        return hints;
    }

    if (m_userSelect && m_userSelect->isActive()) {
        add(buttonGlyph(nxui::Button::A), i18n.tr("hint.select", "Select"));
        add(buttonGlyph(nxui::Button::B), i18n.tr("hint.back", "Back"));
        addVoiceControls();
        return hints;
    }

    if (m_heroCustomize && m_heroCustomize->isActive()) {
        if (m_heroCustomize->isAdjusting()) {
            add(buttonGlyph(nxui::Button::LStick), i18n.tr("hint.pan", "Pan"));
            add(buttonGlyph(nxui::Button::RStick), i18n.tr("hint.zoom", "Zoom"));
            add(buttonGlyph(nxui::Button::X), i18n.tr("hint.fit_fill", "Fit/Fill"));
            add(buttonGlyph(nxui::Button::Y), i18n.tr("hint.reset", "Reset"));
            add(buttonGlyph(nxui::Button::A) + buttonGlyph(nxui::Button::B),
                i18n.tr("hint.done", "Done"));
        } else {
            add(buttonGlyph(nxui::Button::A), i18n.tr("hint.select", "Select"));
            add(buttonGlyph(nxui::Button::B), i18n.tr("hint.back", "Back"));
        }
        return hints;
    }

    if (m_steamGridDbPicker && m_steamGridDbPicker->isActive()) {
        if (m_steamGridDbPicker->isLoading()) {
            add(buttonGlyph(nxui::Button::B), i18n.tr("hint.back", "Back"));
            return hints;
        }
        if (m_steamGridDbPicker->pickingGame()) {
            add(buttonGlyph(nxui::Button::A), i18n.tr("hint.choose_game", "Choose game"));
            add(buttonGlyph(nxui::Button::B), i18n.tr("hint.back", "Back"));
            add(buttonGlyph(nxui::Button::X), i18n.tr("hint.search", "Search"));
            return hints;
        }
        if (m_steamGridDbPicker->candidateCount() <= 0) {
            add(buttonGlyph(nxui::Button::B), i18n.tr("hint.back", "Back"));
            add(buttonGlyph(nxui::Button::X), i18n.tr("hint.search", "Search"));
            return hints;
        }
        add(buttonGlyph(nxui::Button::A), i18n.tr("hint.apply", "Apply"));
        add(buttonGlyph(nxui::Button::B),
            m_steamGridDbPicker->gameMatchCount() > 0
                ? i18n.tr("hint.games", "Games")
                : i18n.tr("hint.back", "Back"));
        add(buttonGlyph(nxui::Button::X), i18n.tr("hint.search", "Search"));
        add(buttonGlyph(nxui::Button::ZL) + buttonGlyph(nxui::Button::ZR),
            i18n.tr("hint.zoom", "Zoom") + " "
                + std::to_string(m_steamGridDbPicker->zoomLevel() + 1) + "/5");
        return hints;
    }

    if (m_themeShop && m_themeShop->isActive()) {
        add(buttonGlyph(nxui::Button::A), i18n.tr("hint.select", "Select"));
        add(buttonGlyph(nxui::Button::B), i18n.tr("hint.back", "Back"));
        add(buttonGlyph(nxui::Button::X), i18n.tr("hint.search", "Search"));
        // L/R cycle tabs; ZL/ZR page shelves when there is more than one page.
        if (m_themeShop->shelfPageCount() > 1) {
            add(buttonGlyph(nxui::Button::ZL) + buttonGlyph(nxui::Button::ZR),
                i18n.tr("hint.page", "Page"));
        }
        addVoiceControls();
        return hints;
    }

    if (m_controllerTest && m_controllerTest->isActive()) {
        // Touch fullscreen is entered by touching the panel — X never did
        // anything on the main page. Fullscreen: B returns; else Hold B leaves.
        if (m_controllerTest->isTouchFullscreen())
            add(buttonGlyph(nxui::Button::B), i18n.tr("hint.close", "Close"));
        else
            add(buttonGlyph(nxui::Button::B),
                i18n.tr("hint.hold_close", "Hold close"));
        return hints;
    }

    if (m_achievements && m_achievements->isActive()) {
        add(buttonGlyph(nxui::Button::B), i18n.tr("hint.back", "Back"));
        return hints;
    }

    if (m_iconPicker && m_iconPicker->isActive()) {
        add(dpadGlyph(), i18n.tr("hint.move", "Move"));
        add(buttonGlyph(nxui::Button::A), i18n.tr("hint.select", "Select"));
        add(buttonGlyph(nxui::Button::B), i18n.tr("hint.back", "Back"));
        return hints;
    }

    if (m_social && m_social->isActive() && m_social->addingFriend()) {
        add(buttonGlyph(nxui::Button::A), i18n.tr("hint.select", "Select"));
        add(buttonGlyph(nxui::Button::B), i18n.tr("hint.back", "Back"));
        return hints;
    }

    if (m_social && m_social->isActive()) {
        add(dpadGlyph(), m_social->inHistory() ? i18n.tr("hint.scroll", "Scroll")
                                               : i18n.tr("hint.move", "Move"));
        add(buttonGlyph(nxui::Button::B), i18n.tr("hint.back", "Back"));
        return hints;
    }

    if (m_profileCarousel && m_profileCarousel->isActive()) {
        add(dpadGlyph(), i18n.tr("hint.move", "Move"));
        add(buttonGlyph(nxui::Button::A), m_profileCarousel->onButtons()
            ? i18n.tr("hint.select", "Select") : i18n.tr("profile.play_as", "Play as"));
        add(buttonGlyph(nxui::Button::B), i18n.tr("hint.back", "Back"));
        addVoiceControls();
        return hints;
    }

    if (m_gameOptions && m_gameOptions->isActive()) {
        add(buttonGlyph(nxui::Button::B), i18n.tr("hint.back", "Back"));
        add(buttonGlyph(nxui::Button::A), i18n.tr("hint.select", "Select"));
        return hints;
    }

    if (m_folderOptions && m_folderOptions->isActive()) {
        add(buttonGlyph(nxui::Button::B), i18n.tr("hint.back", "Back"));
        add(buttonGlyph(nxui::Button::A), i18n.tr("hint.select", "Select"));
        return hints;
    }

    if (m_settings && m_settings->isActive()) {
        add(buttonGlyph(nxui::Button::A), i18n.tr("hint.select", "Select"));
        add(buttonGlyph(nxui::Button::B), i18n.tr("hint.back", "Back"));
        addVoiceControls();
        return hints;
    }

    if (m_sidebarMoving) {
        add(dpadGlyph(), i18n.tr("hint.move", "Move"));
        add(buttonGlyph(nxui::Button::A), i18n.tr("page_tools.done", "Done"));
        add(buttonGlyph(nxui::Button::B), i18n.tr("hint.cancel", "Cancel"));
        return hints;
    }

    if (m_pageMoveMode) {
        add(dpadGlyph(), i18n.tr("page_tools.carry", "Move page"));
        add(buttonGlyph(nxui::Button::A), i18n.tr("page_tools.done", "Done"));
        add(buttonGlyph(nxui::Button::B), i18n.tr("hint.cancel", "Cancel"));
        return hints;
    }

    if (m_editMode) {
        add(dpadGlyph(), i18n.tr("hint.move", "Move"));
        add(buttonGlyph(nxui::Button::A), i18n.tr("hint.place", "Place"));
        add(buttonGlyph(nxui::Button::B), m_openFolderId != 0
            ? i18n.tr("folder.leave_while_moving", "Leave folder")
            : i18n.tr("hint.cancel", "Cancel"));
        addVoiceControls();
        return hints;
    }

    if (m_openFolderId != 0)
        add(buttonGlyph(nxui::Button::B), i18n.tr("hint.back", "Back"));
    else
        add(buttonGlyph(nxui::Button::L),
            i18n.tr("quicksettings.hint_shortcut", "Quick Settings"));

    nxui::Widget* cur = focusManager().current();
    if (m_sidebar.isPanelButton(cur)) {
#ifdef SWITCHU_MENU
        if (const auto id = m_sidebar.appTitleId(cur); id && m_launcher.isAppSuspended(id)) {
            add(buttonGlyph(nxui::Button::A), i18n.tr("hint.resume", "Resume"));
            add(buttonGlyph(nxui::Button::X), i18n.tr("hint.close", "Close"));
        }
#endif
#ifdef SWITCHU_MENU
        add(buttonGlyph(nxui::Button::Plus), i18n.tr("hint.options", "Options"));
#endif
        add(buttonGlyph(nxui::Button::Y), i18n.tr("hint.move", "Move"));
    }
    if (cur && cur->tag() == "glossy_icon") {
        auto* icon = static_cast<GlossyIcon*>(cur);
        if (icon->titleId() != 0) {
            const int index = findTitleIndex(icon->titleId());
            const AppEntry* entry = index >= 0 ? &m_model.at(index) : nullptr;
            if (entry && entry->isFolder()) {
                add(buttonGlyph(nxui::Button::A), i18n.tr("folder.open", "Open"));
                add(buttonGlyph(nxui::Button::Plus), i18n.tr("hint.options", "Options"));
                if (m_openFolderId == 0)
                    add(buttonGlyph(nxui::Button::Y), i18n.tr("hint.move", "Move"));
            } else if (entry && entry->isWidget()) {
                if (entry->widgetType == switchu::widgets::WidgetType::NowPlaying)
                    add(buttonGlyph(nxui::Button::A),
                        i18n.tr("widget.play_pause", "Play/Pause"));
                if (entry->widgetType == switchu::widgets::WidgetType::SpotifyPlaylists ||
                    (entry->widgetType == switchu::widgets::WidgetType::ImagePin &&
                     isSpotifyPinRef(entry->widgetAssetRef)))
                    add(buttonGlyph(nxui::Button::A),
                        i18n.tr("widget.play_playlist", "Play"));
                add(buttonGlyph(nxui::Button::Plus), i18n.tr("hint.options", "Options"));
                if (m_openFolderId == 0)
                    add(buttonGlyph(nxui::Button::Y), i18n.tr("hint.move", "Move"));
            } else if (m_giftStore.isGifted(icon->titleId())) {
                add(buttonGlyph(nxui::Button::A), i18n.tr("gift.unwrap", "Unwrap"));
                add(buttonGlyph(nxui::Button::Plus), i18n.tr("hint.options", "Options"));
                if (m_openFolderId == 0)
                    add(buttonGlyph(nxui::Button::Y), i18n.tr("hint.move", "Move"));
            } else {
#ifdef SWITCHU_MENU
                add(buttonGlyph(nxui::Button::A),
                    m_launcher.isAppSuspended(icon->titleId())
                        ? i18n.tr("hint.resume", "Resume")
                        : i18n.tr("hint.launch", "Launch"));
                if (m_launcher.isAppSuspended(icon->titleId()))
                    add(buttonGlyph(nxui::Button::X), i18n.tr("hint.close", "Close"));
                add(buttonGlyph(nxui::Button::Plus), i18n.tr("hint.options", "Options"));
#else
                add(buttonGlyph(nxui::Button::A), i18n.tr("hint.open", "Open"));
#endif
                if (m_openFolderId == 0)
                    add(buttonGlyph(nxui::Button::Minus), sortModeLabel());
                if (m_openFolderId == 0)
                    add(buttonGlyph(nxui::Button::Y), i18n.tr("hint.move", "Move"));
                else
                    add(buttonGlyph(nxui::Button::Y), i18n.tr("folder.move", "Move"));
            }
        } else if (m_openFolderId == 0 && deletePageAvailable()) {
#ifdef SWITCHU_MENU
            add(buttonGlyph(nxui::Button::A), i18n.tr("page.delete", "Delete page"));
            add(buttonGlyph(nxui::Button::Plus), i18n.tr("add.title", "Add"));
#else
            add(buttonGlyph(nxui::Button::A), i18n.tr("page.delete", "Delete page"));
#endif
        } else if (m_openFolderId != 0 && deletePageAvailable()) {
            add(buttonGlyph(nxui::Button::A), i18n.tr("page.delete", "Delete page"));
        } else if (m_openFolderId == 0) {
#ifdef SWITCHU_MENU
            add(buttonGlyph(nxui::Button::Plus), i18n.tr("add.title", "Add"));
#endif // in homebrew builds Plus quits the app, so no hint here
        }
    } else if (cur) {
        for (const auto& btn : m_sidebar.leftButtons()) {
            if (btn.get() == cur) {
                add(buttonGlyph(nxui::Button::A), btn->label());
                break;
            }
        }
        for (const auto& btn : m_sidebar.rightButtons()) {
            if (btn.get() == cur) {
                add(buttonGlyph(nxui::Button::A), btn->label());
                break;
            }
        }
        if (m_profileLock && m_profileLock.get() == cur)
            add(buttonGlyph(nxui::Button::A), i18n.tr("profilelock.choose", "Change profile"));
        if (m_layoutFlip && m_layoutFlip.get() == cur)
            add(buttonGlyph(nxui::Button::A), i18n.tr("hint.switch_layout", "Switch view"));
        if (m_musicChip && m_musicChip.get() == cur)
            add(buttonGlyph(nxui::Button::A), i18n.tr("musicchip.open", "Music controls"));
        if (m_orientationBtn && m_orientationBtn.get() == cur)
            add(buttonGlyph(nxui::Button::A),
                i18n.tr("hint.switch_orientation", "Switch orientation"));
        if (m_battery && m_battery.get() == cur)
            add(buttonGlyph(nxui::Button::A), i18n.tr("quick_settings.title", "Quick Settings"));
        if (m_network && m_network.get() == cur)
            add(buttonGlyph(nxui::Button::A), i18n.tr("settings.tabs.internet", "Internet"));
    }

    if (pageMenuAvailable())
        add(buttonGlyph(nxui::Button::Plus), m_openFolderId != 0
            ? i18n.tr("folder.hint_hold", "Hold: folder")
            : i18n.tr("page_tools.hint_hold", "Hold: menu"));
    if (m_navigator.route() == switchu::navigation::Route::Home && !m_editMode) {
        if (deletePageAvailable())
            add(buttonGlyph(nxui::Button::Minus),
                i18n.tr("page.minus_hint_sort", "Order · hold delete"));
        else
            add(buttonGlyph(nxui::Button::Minus),
                i18n.tr("hint.hold_view", "Hold: view"));
        if (m_config.homeOrientationButton)
            add(buttonGlyph(nxui::Button::LStick),
                i18n.tr("hint.switch_orientation", "Switch orientation"));
    }

    // Paging lives on the arrows flanking the grid, not in the capsules.
    addVoiceControls();

    return hints;
}

float WiiUMenuApp::hintCapsuleWidth(const std::string& icon, const std::string& label) {
    return kHintCapPadX * 2.f
         + m_fontIcons.measure(icon).x * kHintIconScale
         + kHintIconGap
         + m_fontSmall.measure(label).x * kHintTextScale;
}

void WiiUMenuApp::syncHintCapsules(float dt) {
    std::vector<ActionHint> hints = buildActionHints();
    // Keyboard may carry ~9 shortcuts + Info across two footer rows.
    const int cap = (m_textEntry && m_textEntry->isActive()) ? 11 : kHintMaxItems;
    if ((int)hints.size() > cap)
        hints.resize((size_t)cap);

    bool sameBindings = hints.size() == m_hintCapsules.size();
    for (size_t i = 0; sameBindings && i < hints.size(); ++i)
        sameBindings = (hints[i].icon == m_hintCapsules[i].icon);

    if (!sameBindings) {
        m_hintCapsules.clear();
        m_hintCapsules.reserve(hints.size());
        for (const auto& h : hints) {
            HintCapsule c;
            c.icon = h.icon;
            c.label = h.label;
            c.width = c.widthFrom = c.widthTo = hintCapsuleWidth(h.icon, h.label);
            m_hintCapsules.push_back(std::move(c));
        }
        if (!hints.empty()) {
            if (!m_hintCapsulesInitialized) {
                m_hintCapsulesInitialized = true;
                m_hintContentReveal.setImmediate(1.f);
            } else {
                m_hintContentReveal.setImmediate(0.45f);
                m_hintContentReveal.set(1.f, 0.18f, nxui::Easing::outCubic);
            }
        }
    } else { // if the button key is the same, just change string
        for (size_t i = 0; i < hints.size(); ++i) {
            HintCapsule& c = m_hintCapsules[i];
            if (c.label == hints[i].label)
                continue;
            c.outgoing  = c.label;
            c.label     = hints[i].label;
            c.swapT     = 0.f;
            c.widthFrom = c.width;
            c.widthTo   = hintCapsuleWidth(c.icon, c.label);
            c.widthT    = 0.f;
        }
    }

    for (HintCapsule& c : m_hintCapsules) {
        if (c.widthT < 1.f) {
            c.widthT = std::min(1.f, c.widthT + dt / kHintWidthDur);
            c.width  = c.widthFrom + (c.widthTo - c.widthFrom) * nxui::Easing::outCubic(c.widthT);
        }
        if (c.swapT < 1.f) {
            c.swapT = std::min(1.f, c.swapT + dt / kHintSwapDur);
            if (c.swapT >= 1.f)
                c.outgoing.clear();
        }
    }
}

void WiiUMenuApp::renderActionHintBar(nxui::Renderer& ren) {
    const int count = (int)m_hintCapsules.size();
    if (count <= 0)
        return;

    // QS (no playlist sheet) and settings-like windows: one right-aligned row
    // so a second column cannot climb into the panel chrome.
    const bool qsForceOneRow = m_quickSettings && m_quickSettings->isActive()
        && !m_quickSettings->isCoverFullscreen()
        && !m_quickSettings->isPlaylistOpen();
    const bool forceOneRow = qsForceOneRow || settingsLikeWindowActive();
    const float canvasW = m_homeLayout.logicalW();
    const float canvasH = m_homeLayout.logicalH();
    const bool portrait = m_homeLayout.isPortrait();

    // The legend mirrors the controller: buttons on the left half of a Switch
    // controller sit in a column bottom-left, the right half bottom-right, each
    // ordered top to bottom as on the controller:
    //   left : ZL, L, -, L3 (D-pad)         right: ZR, R, +, X, Y, A, B, R3
    // Combined entries (e.g. B+-) sort by their first glyph. Portrait HOME uses
    // one centred row when everything fits; otherwise the same left/right
    // columns (folding to two per side at 3+) so chips are never dropped.
    struct Slot { const HintCapsule* cap; bool left; int rank; };
    const nxui::Button leftOrder[] = {nxui::Button::ZL, nxui::Button::L,
                                      nxui::Button::Minus, nxui::Button::LStick};
    const nxui::Button rightOrder[] = {nxui::Button::ZR, nxui::Button::R, nxui::Button::Plus,
                                       nxui::Button::X, nxui::Button::Y, nxui::Button::A,
                                       nxui::Button::B, nxui::Button::RStick};
    const std::string dpad = dpadGlyph();
    auto startsWith = [](const std::string& s, const std::string& g) {
        return !g.empty() && s.compare(0, g.size(), g) == 0;
    };
    std::vector<Slot> slots;
    slots.reserve((size_t)count);
    for (const auto& c : m_hintCapsules) {
        Slot s{&c, false, 99};
        bool found = false;
        for (int i = 0; i < (int)std::size(leftOrder) && !found; ++i)
            if (startsWith(c.icon, buttonGlyph(leftOrder[i]))) {
                s.left = true; s.rank = i; found = true;
            }
        if (!found && startsWith(c.icon, dpad)) {
            s.left = true; s.rank = (int)std::size(leftOrder); found = true;
        }
        for (int i = 0; i < (int)std::size(rightOrder) && !found; ++i)
            if (startsWith(c.icon, buttonGlyph(rightOrder[i]))) {
                s.left = false; s.rank = i; found = true;
            }
        slots.push_back(s);
    }
    // Stable: equal ranks keep their built order.
    std::stable_sort(slots.begin(), slots.end(), [](const Slot& a, const Slot& b) {
        if (a.left != b.left)
            return a.left;
        return a.rank < b.rank;
    });

    const float reveal = std::clamp(m_hintContentReveal.value(), 0.f, 1.f);
    const nxui::Color tint = m_homeChrome.panelBase.withAlpha(
        m_homeChrome.mode == nxui::ThemeMode::Dark ? 0.42f : 0.36f);

    auto drawChip = [&](const HintCapsule& c, float x, float y) {
        const nxui::Rect cap = {x, y, c.width, kHintCapH};
        const float radius = kHintCapH * 0.5f;

        ren.drawRoundedRect({cap.x, cap.y + 3.f, cap.width, cap.height},
                            nxui::Color(0.f, 0.f, 0.f, 0.14f * reveal), radius);
        ren.drawFrostedInset(cap, tint.withAlpha(tint.a * reveal),
                             m_homeChrome.panelBorder.withAlpha(0.24f * reveal),
                             m_homeChrome.panelHighlight.withAlpha(0.08f * reveal),
                             radius, 0.86f);

        const nxui::Vec2 iconSize = m_fontIcons.measure(c.icon);
        const float iconW = iconSize.x * kHintIconScale;
        ren.drawText(c.icon,
                     {cap.x + kHintCapPadX,
                      cap.y + (kHintCapH - iconSize.y * kHintIconScale) * 0.5f},
                     &m_fontIcons, m_homeChrome.textPrimary.withAlpha(0.94f * reveal),
                     kHintIconScale);

        const float textX = cap.x + kHintCapPadX + iconW + kHintIconGap;
        const float swap  = nxui::Easing::outCubic(std::clamp(c.swapT, 0.f, 1.f));

        ren.pushClipRect(cap);
        if (!c.outgoing.empty()) {
            const nxui::Vec2 os = m_fontSmall.measure(c.outgoing);
            ren.drawText(c.outgoing,
                         {textX - 7.f * swap,
                          cap.y + (kHintCapH - os.y * kHintTextScale) * 0.5f},
                         &m_fontSmall,
                         m_homeChrome.textPrimary.withAlpha(0.92f * reveal * (1.f - swap)),
                         kHintTextScale);
        }
        const nxui::Vec2 ls = m_fontSmall.measure(c.label);
        ren.drawText(c.label,
                     {textX + 7.f * (1.f - swap),
                      cap.y + (kHintCapH - ls.y * kHintTextScale) * 0.5f},
                     &m_fontSmall,
                     m_homeChrome.textPrimary.withAlpha(0.92f * reveal * swap),
                     kHintTextScale);
        ren.popClipRect();
    };

    float fullRowW = 0.f;
    for (size_t i = 0; i < slots.size(); ++i)
        fullRowW += slots[i].cap->width + (i > 0 ? kHintCapGap : 0.f);
    // Portrait HOME: if the full set won't fit a single bottom row, reuse the
    // landscape left/right column layout instead of dropping chips.
    const bool portraitUseColumns = portrait && !forceOneRow
        && fullRowW > canvasW - 2.f * kHintEdgeX + 0.5f;

    if ((portrait || forceOneRow) && !portraitUseColumns) {
        // One row, controller order. Portrait (fits): keep every chip centred.
        // QS/windows: forceOneRow uses a wide rowMax; windows may still wrap
        // below when the footer is narrow.
        const float rowMax = forceOneRow ? 4096.f : canvasW - 2.f * kHintEdgeX;
        std::vector<bool> keep(slots.size(), false);
        float used = 0.f;
        auto tryAdd = [&](size_t i) {
            const float w = slots[i].cap->width + (used > 0.f ? kHintCapGap : 0.f);
            if (keep[i] || used + w > rowMax)
                return;
            used += w;
            keep[i] = true;
        };
        if (portrait && !forceOneRow) {
            // Everything already fits — keep the full set (no priority drops).
            for (size_t i = 0; i < slots.size(); ++i)
                keep[i] = true;
        } else {
            const std::string r3 = buttonGlyph(nxui::Button::RStick);
            for (size_t i = 0; i < slots.size(); ++i)
                if (startsWith(slots[i].cap->icon, r3))
                    tryAdd(i);
            for (size_t i = 0; i < slots.size(); ++i)
                if (!slots[i].left && slots[i].rank >= 3 && slots[i].rank <= 6)
                    tryAdd(i);
            for (size_t i = 0; i < slots.size(); ++i)
                tryAdd(i);
        }
        float rowW = 0.f;
        bool firstKept = true;
        for (size_t i = 0; i < slots.size(); ++i) {
            if (!keep[i]) continue;
            rowW += slots[i].cap->width + (firstKept ? 0.f : kHintCapGap);
            firstKept = false;
        }
        // Customize Hero / keyboard / Controller Test own the legend. Parent
        // Settings / Game Options / SGDB stay isActive underneath — if we bind
        // to their footer first, nested overlays never reach the wrap below.
        if (m_heroCustomize && m_heroCustomize->isActive()) {
            const nxui::Rect footer = m_heroCustomize->legendFooterRect();
            float x = footer.x + (footer.width - rowW) * 0.5f;
            const float y = footer.y + (footer.height - kHintCapH) * 0.5f
                + (1.f - reveal) * 4.f;
            for (size_t i = 0; i < slots.size(); ++i) {
                if (!keep[i]) continue;
                drawChip(*slots[i].cap, x, y);
                x += slots[i].cap->width + kHintCapGap;
            }
            return;
        }
        if (m_controllerTest && m_controllerTest->isActive()) {
            const nxui::Rect footer = m_controllerTest->legendFooterRect();
            // Right-align in the right-column footer (portrait: full band).
            float x = footer.right() - rowW;
            const float y = footer.y + (footer.height - kHintCapH) * 0.5f
                + (1.f - reveal) * 4.f;
            const float hold = m_controllerTest->bHoldProgress();
            const std::string bGlyph = buttonGlyph(nxui::Button::B);
            for (size_t i = 0; i < slots.size(); ++i) {
                if (!keep[i]) continue;
                drawChip(*slots[i].cap, x, y);
                // ZR add-page style ring on the B glyph while Hold close fills.
                if (hold > 0.002f && startsWith(slots[i].cap->icon, bGlyph)) {
                    const nxui::Vec2 iconSize = m_fontIcons.measure(slots[i].cap->icon);
                    const float iconW = iconSize.x * kHintIconScale;
                    const float cx = x + kHintCapPadX + iconW * 0.5f;
                    const float cy = y + kHintCapH * 0.5f;
                    const float rr = std::max(iconW, kHintCapH) * 0.55f + 2.f;
                    constexpr int kSegments = 44;
                    const int lit = std::max(1, (int)std::ceil(kSegments * hold));
                    const nxui::Color arc =
                        m_homeChrome.cursorNormal.withAlpha(0.95f * reveal);
                    for (int s = 0; s < lit; ++s) {
                        const float a0 = -1.5707963f + 6.2831853f * (float)s / kSegments;
                        const float a1 = -1.5707963f + 6.2831853f * (float)(s + 1) / kSegments;
                        ren.drawLine({cx + std::cos(a0) * rr, cy + std::sin(a0) * rr},
                                     {cx + std::cos(a1) * rr, cy + std::sin(a1) * rr},
                                     arc, 2.5f);
                    }
                }
                x += slots[i].cap->width + kHintCapGap;
            }
            return;
        }
        if (m_textEntry && m_textEntry->isActive()) {
            // Own the panel footer — never right-align to the full canvas or
            // chips clip past Compact glass (B Cancel was hard against the edge).
            const nxui::Rect footer = m_textEntry->legendFooterRect();
            const float maxRowW = std::max(1.f, footer.width);
            std::vector<size_t> kept;
            kept.reserve(slots.size());
            for (size_t i = 0; i < slots.size(); ++i)
                if (keep[i]) kept.push_back(i);
            std::vector<std::vector<size_t>> rows(1);
            float rowUsed = 0.f;
            for (size_t idx : kept) {
                const float w = slots[idx].cap->width;
                const float need = w + (rowUsed > 0.f ? kHintCapGap : 0.f);
                if (rowUsed > 0.f && rowUsed + need > maxRowW + 0.5f) {
                    rows.emplace_back();
                    rowUsed = 0.f;
                }
                rows.back().push_back(idx);
                rowUsed += (rowUsed > 0.f ? kHintCapGap : 0.f) + w;
            }
            while (rows.size() > 2) {
                auto& last = rows.back();
                auto& prev = rows[rows.size() - 2];
                prev.insert(prev.end(), last.begin(), last.end());
                rows.pop_back();
            }
            auto rowWidth = [&](const std::vector<size_t>& row) {
                float w = 0.f;
                for (size_t i = 0; i < row.size(); ++i)
                    w += slots[row[i]].cap->width + (i > 0 ? kHintCapGap : 0.f);
                return w;
            };
            const float stackH = rows.size() > 1
                ? (kHintCapH * 2.f + kHintRowGap) : kHintCapH;
            const float yTop = footer.y + (footer.height - stackH) * 0.5f
                + (1.f - reveal) * 4.f;
            auto drawRow = [&](const std::vector<size_t>& row, float y) {
                const float rw = std::min(rowWidth(row), maxRowW);
                float x = footer.x + (footer.width - rw) * 0.5f;
                for (size_t idx : row) {
                    drawChip(*slots[idx].cap, x, y);
                    x += slots[idx].cap->width + kHintCapGap;
                }
            };
            if (rows.size() > 1)
                drawRow(rows[0], yTop);
            drawRow(rows.back(),
                    rows.size() > 1 ? yTop + kHintCapH + kHintRowGap : yTop);
            return;
        }
        // Tabbed windows: legend in the content-column footer band.
        if (const TabbedOverlayScreen* win = activeTabbedWindow()) {
            const nxui::Rect footer = win->footerRect();
            const float inset = win->overlayInnerPad();
            float x = footer.right() - inset - rowW;
            const float y = footer.y + (footer.height - kHintCapH) * 0.5f;
            for (size_t i = 0; i < slots.size(); ++i) {
                if (!keep[i]) continue;
                drawChip(*slots[i].cap, x, y);
                x += slots[i].cap->width + kHintCapGap;
            }
            return;
        }
        // Dense legends (portrait keyboard, etc.): pack into centered rows when
        // a single row would overrun. Width-greedy so wide chips don't clip.
        const float maxRowW = canvasW - 2.f * kHintEdgeX;
        if (rowW > maxRowW + 0.5f) {
            std::vector<size_t> kept;
            kept.reserve(slots.size());
            for (size_t i = 0; i < slots.size(); ++i)
                if (keep[i]) kept.push_back(i);
            std::vector<std::vector<size_t>> rows(1);
            float rowUsed = 0.f;
            for (size_t idx : kept) {
                const float w = slots[idx].cap->width;
                const float need = w + (rowUsed > 0.f ? kHintCapGap : 0.f);
                if (rowUsed > 0.f && rowUsed + need > maxRowW + 0.5f) {
                    rows.emplace_back();
                    rowUsed = 0.f;
                }
                rows.back().push_back(idx);
                rowUsed += (rowUsed > 0.f ? kHintCapGap : 0.f) + w;
            }
            // Cap at two rows: fold overflow into the bottom row (still better
            // than one clipped strip; chips stay discoverable).
            while (rows.size() > 2) {
                auto& last = rows.back();
                auto& prev = rows[rows.size() - 2];
                prev.insert(prev.end(), last.begin(), last.end());
                rows.pop_back();
            }
            auto rowWidth = [&](const std::vector<size_t>& row) {
                float w = 0.f;
                for (size_t i = 0; i < row.size(); ++i)
                    w += slots[row[i]].cap->width + (i > 0 ? kHintCapGap : 0.f);
                return w;
            };
            const float yBot = canvasH - kHintEdgeY - kHintCapH + (1.f - reveal) * 4.f;
            const float yTop = rows.size() > 1
                ? yBot - (kHintCapH + kHintRowGap) : yBot;
            auto drawRow = [&](const std::vector<size_t>& row, float y) {
                const float rw = rowWidth(row);
                float x = (canvasW - std::min(rw, maxRowW)) * 0.5f;
                for (size_t idx : row) {
                    drawChip(*slots[idx].cap, x, y);
                    x += slots[idx].cap->width + kHintCapGap;
                }
            };
            if (rows.size() > 1)
                drawRow(rows[0], yTop);
            drawRow(rows.back(), yBot);
            return;
        }
        // Settings-like landscape: right-align. Portrait / fitting rows: center.
        // Never right-align past the left edge.
        float x = (forceOneRow && !portrait)
            ? canvasW - kHintEdgeX - rowW
            : (canvasW - rowW) * 0.5f;
        const float y = canvasH - kHintEdgeY - kHintCapH + (1.f - reveal) * 4.f;
        for (size_t i = 0; i < slots.size(); ++i) {
            if (!keep[i]) continue;
            drawChip(*slots[i].cap, x, y);
            x += slots[i].cap->width + kHintCapGap;
        }
        return;
    }

    // Landscape + portrait overflow: left / right controller halves, bottom-
    // anchored, first entry on top. A long side folds into two columns so the
    // legend never grows past two columns when only one side is used.
    int nLeft = 0, nRight = 0;
    for (const auto& s : slots)
        (s.left ? nLeft : nRight)++;
    auto drawSide = [&](bool left, int n) {
        if (n == 0)
            return;
        // Three or more chips fold into two columns (shorter, wider spread).
        const bool split = n >= 3;
        // The column against the screen edge takes the extra chip, so nothing dangles
        // on the inside: left side fills its first column, right side its last.
        const int perCol = split ? (left ? (n + 1) / 2 : n / 2) : n;
        const int edgeCol = left ? 0 : (split ? 1 : 0);
        std::vector<const Slot*> cols[2];
        int idx = 0;
        for (const auto& s : slots) {
            if (s.left != left)
                continue;
            cols[split ? (idx < perCol ? 0 : 1) : 0].push_back(&s);
            ++idx;
        }
        // Rows are bottom-aligned; an inner chip sits right against the edge chip
        // on its row (no uniform column gap), so each row is one tight clump.
        auto rowsFromBottom = [&](int col, int i) {
            return (int)cols[col].size() - 1 - i;
        };
        for (int col = 0; col < 2; ++col) {
            const int rows = (int)cols[col].size();
            for (int i = 0; i < rows; ++i) {
                const Slot& s = *cols[col][(size_t)i];
                const int rb = rowsFromBottom(col, i);
                const float y = canvasH - kHintEdgeY - kHintCapH
                    - rb * (kHintCapH + kHintRowGap) + (1.f - reveal) * 4.f;
                float x;
                if (col == edgeCol || !split) {
                    x = left ? kHintEdgeX : canvasW - kHintEdgeX - s.cap->width;
                } else {
                    // Width of the edge chip sharing this row (edge column is never shorter).
                    const int ei = (int)cols[edgeCol].size() - 1 - rb;
                    const float ew = (ei >= 0) ? cols[edgeCol][(size_t)ei]->cap->width : 0.f;
                    x = left ? kHintEdgeX + ew + kHintCapGap
                             : canvasW - kHintEdgeX - ew - kHintCapGap - s.cap->width;
                }
                drawChip(*s.cap, x, y);
            }
        }
    };    drawSide(true, nLeft);
    drawSide(false, nRight);
}
void WiiUMenuApp::renderActionHintPanel(nxui::Renderer& ren) {
    std::vector<ActionHint> hints = buildActionHints();
    if (hints.empty())
        return;

    constexpr float kIconScale = ui::fontScale(ui::kHintIconPx, ui::kIconFontPx);
    constexpr float kTextScale = ui::fontScale(ui::kCaptionPx, ui::kSmallFontPx);
    constexpr float kRowH = 26.f;
    constexpr float kRowGap = 4.f;
    constexpr float kPadX = 12.f;
    constexpr float kPadY = 9.f;
    constexpr float kIconTextGap = 7.f;
    constexpr float kScreenMargin = ui::kMargin;

    const int count = std::min((int)hints.size(), kHintMaxItems);
    float contentW = 0.f;
    std::string signature;
    for (int i = 0; i < count; ++i) {
        const ActionHint& hint = hints[(size_t)i];
        const nxui::Vec2 iconSize = m_fontIcons.measure(hint.icon);
        const nxui::Vec2 labelSize = m_fontSmall.measure(hint.label);
        contentW = std::max(contentW,
                            iconSize.x * kIconScale + kIconTextGap + labelSize.x * kTextScale);
        signature += hint.icon;
        signature += '\n';
        signature += hint.label;
        signature += '\n';
    }

    float panelW = std::clamp(contentW + kPadX * 2.f, 132.f, 280.f);
    float panelH = kPadY * 2.f + count * kRowH + (count - 1) * kRowGap;
    if (!m_hintPanelInitialized) {
        m_hintPanelInitialized = true;
        m_hintPanelW.setImmediate(panelW);
        m_hintPanelH.setImmediate(panelH);
        m_hintContentReveal.setImmediate(1.f);
        m_hintSignature = signature;
    } else {
        if (std::abs(m_hintPanelW.target() - panelW) > 0.5f)
            m_hintPanelW.set(panelW, 0.20f, nxui::Easing::outCubic);
        if (std::abs(m_hintPanelH.target() - panelH) > 0.5f)
            m_hintPanelH.set(panelH, 0.20f, nxui::Easing::outCubic);
        if (m_hintSignature != signature) {
            m_hintSignature = signature;
            m_hintContentReveal.setImmediate(0.45f);
            m_hintContentReveal.set(1.f, 0.18f, nxui::Easing::outCubic);
        }
    }

    panelW = std::max(1.f, m_hintPanelW.value());
    panelH = std::max(1.f, m_hintPanelH.value());
    const nxui::Rect panel = {
        m_homeLayout.logicalW() - kScreenMargin - panelW,
        m_homeLayout.logicalH() - kScreenMargin - panelH,
        panelW,
        panelH
    };
    constexpr float kRadius = 14.f;
    const float reveal = std::clamp(m_hintContentReveal.value(), 0.f, 1.f);

    ren.drawRoundedRect({panel.x, panel.y + 4.f, panel.width, panel.height},
                        nxui::Color(0.f, 0.f, 0.f, 0.12f), kRadius);
    const nxui::Color tint = m_homeChrome.panelBase.withAlpha(
        m_homeChrome.mode == nxui::ThemeMode::Dark ? 0.38f : 0.32f);
    ren.drawFrostedInset(panel, tint,
                        m_homeChrome.panelBorder.withAlpha(0.26f),
                        m_homeChrome.panelHighlight.withAlpha(0.09f),
                        kRadius, 0.86f);

    ren.pushClipRect(panel.shrunk(3.f));
    float y = panel.y + kPadY + (1.f - reveal) * 4.f;
    for (int i = 0; i < count; ++i) {
        const ActionHint& hint = hints[(size_t)i];
        const nxui::Vec2 iconSize = m_fontIcons.measure(hint.icon);
        const nxui::Vec2 labelSize = m_fontSmall.measure(hint.label);
        const float iconX = panel.x + kPadX;
        const float iconY = y + (kRowH - iconSize.y * kIconScale) * 0.5f;
        const float labelX = iconX + iconSize.x * kIconScale + kIconTextGap;
        const float labelY = y + (kRowH - labelSize.y * kTextScale) * 0.5f;

        ren.drawText(hint.icon, {iconX, iconY}, &m_fontIcons,
                     m_homeChrome.textPrimary.withAlpha(0.88f * reveal), kIconScale);
        ren.drawText(hint.label, {labelX, labelY}, &m_fontSmall,
                     m_homeChrome.textPrimary.withAlpha(0.90f * reveal), kTextScale);
        y += kRowH + kRowGap;
    }
    ren.popClipRect();
}

bool WiiUMenuApp::pagingAvailable() {
    if (m_appLayoutMode == AppLayoutMode::DynamicLine)
        return false;
    return m_navigator.route() == switchu::navigation::Route::Home
        && focusRoot() == &rootBox()
        && m_grid && m_grid->totalPages() > 1;
}

nxui::Rect WiiUMenuApp::pageArrowRect(bool left) {
    const float canvasW = m_homeLayout.logicalW();
    const float canvasH = m_homeLayout.logicalH();
    if (m_homeLayout.isPortrait()) {
        // Sit in the side gutter mid-X (between screen edge and grid/folder
        // plate). Home grid: below the centred side-icon columns. Folders
        // (no side icons): vertically centred on the plate.
        float contentLeft = m_homeLayout.gridSafeSideMargin();
        float contentRight = canvasW - contentLeft;
        float contentMidY = canvasH * 0.5f;
        if (m_openFolderId != 0) {
            const nxui::Rect panel = folderPanelRect();
            contentLeft = panel.x;
            contentRight = panel.x + panel.width;
            contentMidY = panel.y + panel.height * 0.5f;
        } else if (m_grid) {
            const nxui::Rect content = m_grid->contentRect();
            if (content.width > 8.f) {
                contentLeft = content.x;
                contentRight = content.x + content.width;
            }
        }

        const float leftGutterMid = contentLeft * 0.5f;
        const float rightGutterMid = (contentRight + canvasW) * 0.5f;
        const float cx = left ? leftGutterMid : rightGutterMid;

        // Folders: vertically mid on the plate. Home grid: just under the
        // centred side-icon columns (not beside them).
        const float cy = (m_openFolderId != 0)
            ? contentMidY
            : (m_homeLayout.sidebarBottomY() + 18.f + kPageArrowH * 0.5f);
        return {cx - kPageArrowW * 0.5f, cy - kPageArrowH * 0.5f, kPageArrowW, kPageArrowH};
    }
    const float cx = left ? kPageArrowInset : canvasW - kPageArrowInset;
    const float cy = m_arrowCenterY.value();
    return {cx - kPageArrowW * 0.5f, cy - kPageArrowH * 0.5f, kPageArrowW, kPageArrowH};
}

void WiiUMenuApp::kickPageArrow(int dir) {
    // No chevron kick while hidden. Allow the add-page (+) press on the right.
    if (!m_config.showPageArrows) {
        if (!(dir > 0 && m_addPageMode))
            return;
    }
    (dir < 0 ? m_arrowAnimLeft : m_arrowAnimRight).press = 1.f;
}

bool WiiUMenuApp::addPageAvailable() {
    if (m_appLayoutMode == AppLayoutMode::DynamicLine)
        return false;
    if (!m_grid || m_editMode)
        return false;
    if (m_navigator.route() != switchu::navigation::Route::Home || focusRoot() != &rootBox())
        return false;
    if (m_grid->currentPage() < m_grid->totalPages() - 1)
        return false;

    if (m_openFolderId != 0) {
        const auto* folder = m_folderStore.find(m_openFolderId);
        if (!folder || folder->pageCount >= switchu::folders::kMaxFolderPages)
            return false;
        return true;
    }

    return m_grid->totalPages() < kMaxHomePages;
}

bool WiiUMenuApp::currentPageEmpty() const {
    if (!m_grid || m_editMode)
        return false;
    if (m_appLayoutMode == AppLayoutMode::DynamicLine)
        return false;
    if (m_navigator.route() != switchu::navigation::Route::Home)
        return false;
    for (auto* icon : m_grid->pageIcons()) {
        if (icon && icon->titleId() != 0)
            return false;
    }
    return true;
}

void WiiUMenuApp::prepareSizePreview() {
    if (!m_gameOptions || !m_gameOptions->isActive() || m_gameOptionsTitleId == 0)
        return;
    if (m_sizePreviewTitleId != m_gameOptionsTitleId) {
        m_sizePreviewTitleId = m_gameOptionsTitleId;
        m_sizePreviewArt.clear();
    }
    for (auto& [kind, art] : m_sizePreviewArt) {
        if (!art.decode || !art.decode->done.load(std::memory_order_acquire))
            continue;
        if (art.decode->pixels) {
            auto loaded = std::make_unique<nxui::Texture>();
            if (loaded->loadFromPixels(app().gpu(), app().renderer(),
                                       art.decode->pixels, art.decode->w, art.decode->h)
                && loaded->valid())
                art.texture = std::move(loaded);
        }
        art.decode.reset();
    }
}

nxui::Texture* WiiUMenuApp::sizePreviewArt(std::uint64_t titleId,
                                           GameOptionsScreen::ArtworkKind kind) {
    if (m_sizePreviewTitleId != titleId)
        return nullptr; // prepareSizePreview has not taken this game yet
    const auto [found, added] = m_sizePreviewArt.try_emplace(static_cast<int>(kind));
    if (!added)
        return found->second.texture.get();
    using Kind = GameOptionsScreen::ArtworkKind;
    std::string path = kind == Kind::Hero ? SteamGridDbManager::heroPath(titleId)
        : kind == Kind::Logo ? SteamGridDbManager::logoPath(titleId)
        : kind == Kind::Icon ? SteamGridDbManager::iconPath(titleId)
        : kind == Kind::Poster ? SteamGridDbManager::posterPath(titleId)
        : kind == Kind::PosterWide ? SteamGridDbManager::gridWidePath(titleId)
        : kind == Kind::SquareCover ? SteamGridDbManager::gridSquarePath(titleId)
                                    : switchu::control_cache::iconPath(titleId);
    // Reading and decoding a 1024 px grid here cost 40-70 ms the frame +
    // opened; decode on a worker, upload when ready.
    auto state = std::make_shared<FolderCoverPrefetch>();
    found->second.decode = state;
    m_threadPool.submit([state, path = std::move(path)]() {
        std::error_code ec;
        int w = 0, h = 0;
        if (std::filesystem::is_regular_file(path, ec)) {
            if (std::uint8_t* pixels = nxui::image::decodeFile(path.c_str(), 384, w, h)) {
                state->pixels = pixels;
                state->w = w;
                state->h = h;
            }
        }
        state->done.store(true, std::memory_order_release);
    });
    return nullptr;
}

void WiiUMenuApp::openPlusOptions() {
#ifdef SWITCHU_MENU
    auto* current = focusManager().current();
    if (m_sidebar.isPanelButton(current)) {
        showSidebarMenu(static_cast<AppletButton*>(current));
        return;
    }
    if (current && current->tag() == "glossy_icon" && m_grid) {
        auto* icon = static_cast<GlossyIcon*>(current);
        const auto& icons = m_grid->allIcons();
        const auto found = std::find_if(
            icons.begin(), icons.end(),
            [icon](const auto& candidate) { return candidate.get() == icon; });
        const int index = found == icons.end()
            ? -1 : static_cast<int>(std::distance(icons.begin(), found));
        if (index >= 0 && index < m_model.count()) {
            DebugLog::log("[plus] direct index=%d kind=%u title=0x%016lX",
                          index, static_cast<unsigned>(m_model.at(index).kind),
                          static_cast<unsigned long>(m_model.at(index).titleId));
            // titleId=0 is the canonical empty-slot marker. Keep this
            // defensive check even if a stale loader entry carries the
            // wrong kind so Plus can never route an empty slot as a game.
            if (m_model.at(index).titleId == 0 ||
                m_model.at(index).kind == GridEntryKind::Empty) {
                if (m_openFolderId == 0) // folders do not nest
                    showAddContextMenu(index, icon->focusRect());
            } else if (m_model.at(index).isFolder())
                showFolderContextMenu(m_model.at(index).folderId);
            else if (m_model.at(index).isWidget())
                showWidgetOptionsMenu(m_model.at(index).widgetId,
                                      index, icon->focusRect());
            else if (m_model.at(index).isApplication())
                showGameContextMenu(icon);
        }
    }
#endif
}

bool WiiUMenuApp::pageMenuAvailable() const {
    // Inside a folder the same hold opens the folder's menu instead.
    return m_grid && !m_editMode && !m_pageMoveMode &&
           m_navigator.route() == switchu::navigation::Route::Home &&
           !(m_contextMenu && m_contextMenu->isActive()) &&
           !(m_dialog && m_dialog->isActive());
}

std::vector<switchu::widgets::WidgetSize> WiiUMenuApp::gameTileSizesForGrid() const {
    const int columns = std::clamp(m_config.gridColumns, 1, 8);
    const int rows = std::clamp(m_config.gridRows, 1, 5);
    std::vector<switchu::widgets::WidgetSize> sizes;
    for (const auto size : switchu::widgets::kGameTileSizes)
        if (size.columns <= columns && size.rows <= rows)
            sizes.push_back(size);
    return sizes;
}

void WiiUMenuApp::showPageMenu(int selected) {
    auto& i18n = nxui::I18n::instance();
    if (const auto* folder = m_folderStore.find(m_openFolderId)) {
        const std::uint32_t folderId = folder->id;
        m_contextMenuReturnFocus = focusManager().current();
        const nxui::Rect content = m_grid->contentRect();
        const nxui::Rect anchor{content.x, content.y + content.height * 0.5f, 1.f, 1.f};
        std::vector<ContextMenu::Item> items;
        if (m_appLayoutMode == AppLayoutMode::Grid)
            items.push_back({i18n.tr("folder.size", "Folder grid") + ": " + folderGridLabel(*folder),
                [this, folderId]() { openFolderGridPicker(folderId); }});
        items.push_back({i18n.tr("folder.options", "Folder options"),
            [this, folderId]() {
                // Options can delete the folder: leave it first, like + on its tile.
                if (m_contextMenu) m_contextMenu->hide();
                closeFolder();
                showFolderContextMenu(folderId);
            }});
        m_contextMenu->show(anchor, folder->name, std::move(items));
        m_audio.playSfx(Sfx::ModalShow);
        focusManager().setFocus(m_contextMenu.get());
        return;
    }
    // Changing a value rebuilds the icons and shows this again: back to the
    // focused one then, not to a destroyed one. The side icons stay as they are.
    const bool refresh = m_contextMenu->isActive();
    if (!refresh)
        m_contextMenuReturnFocus = focusManager().current();
    else if (!isCurrentFocusableWidget(m_contextMenuReturnFocus) ||
             m_contextMenuReturnFocus->tag() == "glossy_icon")
        m_contextMenuReturnFocus = m_grid->focusManager().current();
    const nxui::Rect content = m_grid->contentRect();
    const nxui::Rect anchor{content.x, content.y + content.height * 0.5f, 1.f, 1.f};
    const bool grid = m_appLayoutMode == AppLayoutMode::Grid;
    const bool personal = m_config.sortMode == 0;
    std::vector<ContextMenu::Item> items;
    const auto add = [&items](std::uint32_t glyph, std::string label, std::string value,
                              std::function<void()> press, bool newGroup = false, bool enabled = true) {
        items.push_back({std::move(label), std::move(press), enabled, std::move(value), glyph, newGroup});
    };
    add(0xE8F0, i18n.tr("page_tools.view", "View"), // view_module
        grid ? i18n.tr("page_tools.view_grid", "Grid") : i18n.tr("page_tools.view_row", "One row"),
        [this]() {
            m_contextMenu->hide(); // the change of view moves the focus
            toggleAppLayoutMode();
        });
    add(0xE164, i18n.tr("page_tools.order", "Order"), sortModeLabel(), // sort
        [this, row = static_cast<int>(items.size())]() {
            cycleSortMode();
            showPageMenu(row);
        });
    if (grid) {
        add(0xE3EC, i18n.tr("page_tools.grid", "Grid size"), // grid_on
            std::to_string(std::clamp(m_config.gridColumns, 1, 8)) + "x" +
                std::to_string(std::clamp(m_config.gridRows, 1, 5)),
            [this]() { openGridPicker(); });
    } else {
        const RowShape shape = m_config.rowShape;
        add(0xE3C5, i18n.tr("page_tools.covers", "Covers"), // crop_portrait
            shape == RowShape::Tall ? i18n.tr("game.tile_tall", "Tall")
                : shape == RowShape::Wide ? i18n.tr("game.tile_wide", "Wide")
                                          : i18n.tr("game.tile_square", "Square"),
            [this, shape, row = static_cast<int>(items.size())]() {
                changeRowShape(static_cast<RowShape>((static_cast<int>(shape) + 1) % 3));
                showPageMenu(row);
            });
    }
    add(0xE2CC, i18n.tr("folder.create", "Create folder"), {}, [this]() { // create_new_folder
        m_contextMenu->hide();
        createFolder();
    }, true);
    add(0xE1BD, i18n.tr("widget.create", "Create new widget"), {}, // widgets
        [this, anchor, row = static_cast<int>(items.size())]() {
            m_pageMenuRow = row;
            showWidgetTypeMenu(-1, anchor);
        });
    if (grid) {
        const int page = m_grid->currentPage(), pages = m_grid->totalPages();
        add(0xE8D4, i18n.tr("page_tools.move", "Move this page"), // swap_horiz
            personal ? std::to_string(page + 1) + "/" + std::to_string(pages)
                     : i18n.tr("page_tools.only_personal", "Only in My order"),
            [this]() { enterPageMoveMode(); }, true, personal && pages > 1);
        add(0xE8F1, i18n.tr("page_tools.fill", "Resize games to fill the page"), {}, // view_quilt
            [this]() { fillPage(); }, false, personal);
        if (m_pageFillUndo.page == page)
            add(0xE166, i18n.tr("page_tools.undo_fill", "Undo the resize"), {}, // undo
                [this]() { undoPageFill(); });
    }
    const bool hidden = !m_config.hiddenApps.empty();
    if (hidden)
        add(0xE8F5, i18n.tr("page_tools.hidden", "Hidden from HOME"), // visibility_off
            std::to_string(m_config.hiddenApps.size()),
            [this, row = static_cast<int>(items.size())]() {
                m_pageMenuRow = row;
                showHiddenAppsMenu();
            }, true);
    add(0xE429, i18n.tr("page_tools.more", "More options"), {}, [this]() { // tune
        m_contextMenu->hide();
        openThemeShop(ThemeShopBack::Tile, ThemeShopScreen::kHomeTab);
    }, !hidden);
    m_contextMenu->show(anchor, i18n.tr("page_tools.home", "HOME menu"), std::move(items), selected);
    if (!refresh) m_audio.playSfx(Sfx::ModalShow);
    focusManager().setFocus(m_contextMenu.get());
}

// + held > Hidden from HOME: each one, A brings it back; or all at once.
void WiiUMenuApp::showHiddenAppsMenu() {
    if (!m_contextMenu || !m_grid || m_config.hiddenApps.empty()) return;
    auto& i18n = nxui::I18n::instance();
    const auto unhide = [this](std::optional<std::uint64_t> titleId) {
        unhideApps(titleId ? std::vector<std::uint64_t>{*titleId} : m_config.hiddenApps);
        m_contextMenu->hide(); // closing focuses the tile that came back
    };
    std::vector<ContextMenu::Item> items;
    for (const std::uint64_t titleId : m_config.hiddenApps) {
        std::string name;
        if (const auto custom = m_customNames.find(titleId); custom != m_customNames.end())
            name = custom->second;
        else if (switchu::control_cache::Meta meta{}; switchu::control_cache::readMeta(titleId, meta))
            name = meta.name;
        else
            continue; // uninstalled since
        items.push_back({name, [unhide, titleId]() { unhide(titleId); }});
    }
    if (items.size() > 1)
        items.push_back({i18n.tr("page_tools.show_all_hidden", "Show them all"),
            [unhide]() { unhide(std::nullopt); }});
    const nxui::Rect content = m_grid->contentRect();
    m_contextMenu->show({content.x, content.y + content.height * 0.5f, 1.f, 1.f},
                        i18n.tr("page_tools.hidden", "Hidden from HOME"), std::move(items), 0,
                        [this]() { showPageMenu(m_pageMenuRow); });
    m_audio.playSfx(Sfx::ModalShow);
    focusManager().setFocus(m_contextMenu.get());
}

WiiUMenuApp::PlayStats WiiUMenuApp::playStatsFor(AccountUid uid) {
    auto& entry = m_playStats[{uid.uid[0], uid.uid[1]}];
    const auto now = std::chrono::steady_clock::now();
    if (entry.job.valid() && entry.job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        if (PlayStats counted = entry.job.get()) {
            entry.ready = std::move(counted);
            entry.stale = false;
        } else {
            entry.retryAt = now + std::chrono::seconds(2);
        }
    }
    if (entry.stale && !entry.job.valid() && now >= entry.retryAt) {
        entry.job = std::async(std::launch::async, [uid, installed = installedTitleIds()]() -> PlayStats {
            nxui::moveToWorkerCores();
            const auto start = std::chrono::steady_clock::now();
            bool read = true;
#ifdef SWITCHU_MENU
            auto summary = switchu::medals::summarize(queryUserPlay(uid, installed, read));
#else
            (void)uid;
            auto summary = switchu::medals::summarize({});
#endif
            DebugLog::log("[medals] %s, %zu games, %llu h, level %d in %lld ms", read ? "read" : "no answer",
                          summary.games.size(),
                          static_cast<unsigned long long>(summary.totalSeconds / 3600), summary.level(),
                          static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(
                              std::chrono::steady_clock::now() - start).count()));
            return read ? std::make_shared<const switchu::medals::Summary>(std::move(summary)) : nullptr;
        });
    }
    return entry.ready;
}

std::optional<AccountUid> WiiUMenuApp::homeUser() const {
    AccountUid uid{};
    for (const std::string* hex : {m_config.defaultProfileEnabled ? &m_config.defaultProfileUid : nullptr,
                                   &m_config.lastUserUid}) {
        if (!hex || !hexToAccountUid(*hex, uid)) continue;
        for (const auto& profile : m_profiles)
            if (profile.uid.uid[0] == uid.uid[0] && profile.uid.uid[1] == uid.uid[1])
                return uid;
    }
    if (!m_profiles.empty()) return m_profiles.front().uid;
    return std::nullopt;
}

std::optional<std::uint64_t> WiiUMenuApp::homeUserPlaySeconds(std::uint64_t titleId) const {
#ifdef SWITCHU_MENU
    if (const auto uid = homeUser())
        return queryUserPlaySeconds(titleId, *uid);
#else
    (void)titleId;
#endif
    return std::nullopt;
}

std::string WiiUMenuApp::softwareName(std::uint64_t titleId) const {
    if (const auto custom = m_customNames.find(titleId); custom != m_customNames.end())
        return custom->second;
    for (const auto& app : m_allApps)
        if (app.titleId == titleId) return app.title;
    if (switchu::control_cache::Meta meta{}; switchu::control_cache::readMeta(titleId, meta))
        return meta.name;
    char hex[17];
    std::snprintf(hex, sizeof(hex), "%016llX", static_cast<unsigned long long>(titleId));
    return hex; // not installed any more
}

void WiiUMenuApp::openAchievements(AccountUid uid) {
    const auto summary = playStatsFor(uid);
    if (!summary) return; // still counting: the profile view says so
    if (!m_achievements) {
        m_achievements = std::make_shared<AchievementsScreen>();
        if (m_overlayLayer) m_overlayLayer->addChild(m_achievements);
        m_achievements->setFont(&m_fontNormal);
        m_achievements->setIconFont(&m_fontMaterial);
        m_achievements->setSmallFont(&m_fontSmall);
        m_achievements->setTheme(&m_theme);
        m_achievements->setCanvasSize(m_homeLayout.logicalW(), m_homeLayout.logicalH());
        m_achievements->setAccessibilityVoiceEnabled(m_config.accessibilityEnabled);
        m_achievements->setAccessibilitySpeechPreferences(m_config.accessibilitySpeakHints,
                                                          m_config.accessibilitySpeakPosition);
        m_achievements->onNavigateSfx([this]() { m_audio.playSfx(Sfx::Navigate); });
        m_achievements->onActivateSfx([this]() { m_audio.playSfx(Sfx::Activate); });
        m_achievements->onCloseSfx([this]() { m_audio.playSfx(Sfx::ModalHide); });
        m_achievements->onAccessibilityAnnouncement([this](const std::string& text) {
            m_accessibility.announce(text);
        });
        m_achievements->onClosed([this]() {
            // Back to the profile view it was opened from (unless that is
            // closing too: HOME closes everything).
            if (m_profileCarousel && m_profileCarousel->isOpen()) {
                m_navigator.navigate(switchu::navigation::Route::ProfileSelect);
                focusManager().setFocus(m_profileCarousel.get());
            } else {
                m_navigator.routeDidClose(switchu::navigation::Route::Achievements);
            }
        });
    }
    std::string name;
    std::shared_ptr<nxui::Texture> avatar;
    for (const auto& profile : m_profiles)
        if (profile.uid.uid[0] == uid.uid[0] && profile.uid.uid[1] == uid.uid[1]) {
            name = profile.nickname;
            avatar = profile.avatar;
        }
    m_achievements->setTheme(&m_theme);
    m_achievements->setProfile(name, avatar, *summary,
                               [this](std::uint64_t titleId) { return softwareName(titleId); });
    m_navigator.navigate(switchu::navigation::Route::Achievements);
    m_achievements->show();
    focusManager().setFocus(m_achievements.get());
    m_audio.playSfx(Sfx::ModalShow);
}

std::vector<std::uint64_t> WiiUMenuApp::installedTitleIds() const {
    std::vector<std::uint64_t> ids;
    for (const auto& app : m_allApps)
        if (app.titleId != 0) ids.push_back(app.titleId);
    return ids;
}

// The panel button of this software (rebuilt whenever its picture changes).
static nxui::Widget* sidebarAppButton(SidebarManager& sidebar, const std::string& key) {
    const std::uint64_t titleId = std::strtoull(key.c_str(), nullptr, 16);
    for (const auto* side : {&sidebar.leftButtons(), &sidebar.rightButtons()})
        for (const auto& btn : *side)
            if (sidebar.appTitleId(btn.get()) == titleId) return btn.get();
    return nullptr;
}

// + (or a long press) on a side panel button: move it; software also gets
// its picture and leaving the panel.
void WiiUMenuApp::showSidebarMenu(AppletButton* button) {
    if (!m_contextMenu || !button || m_sidebarMoving) return;
    auto& i18n = nxui::I18n::instance();
    const std::uint64_t titleId = m_sidebar.appTitleId(button);
    char hex[17];
    std::snprintf(hex, sizeof(hex), "%016llX", static_cast<unsigned long long>(titleId));
    const std::string key = hex;
    std::vector<ContextMenu::Item> items;
    const auto move = [this, button]() {
        m_contextMenu->hide(); // focus back on the button first: moving takes it from there
        if (m_sidebar.isPanelButton(button)) startSidebarMove(button);
    };
    if (titleId == 0) items.push_back({i18n.tr("button.move", "Move"), move});
    if (titleId != 0) items.push_back({i18n.tr("sidebar.change_icon", "Change icon"), [this, key]() {
        m_contextMenu->hide();
        openIconPicker(key);
    }});
    if (m_config.sidebarIcons.count(key))
        items.push_back({i18n.tr("sidebar.original_icon", "Use the game's icon"), [this, key]() {
            m_config.sidebarIcons.erase(key);
            queueConfigSave();
            refreshSidebarApps(); // a new button: the menu closes onto it
            m_contextMenuReturnFocus = sidebarAppButton(m_sidebar, key);
            m_contextMenu->hide();
            m_audio.playSfx(Sfx::ConfirmPositive);
        }});
    if (titleId != 0) items.push_back({i18n.tr("button.move", "Move"), move});
    if (titleId != 0) items.push_back({i18n.tr("game.sidebar_remove_title", "Remove from the panel"), [this, key]() {
        auto [left, right] = m_sidebar.orderIds();
        const bool onLeft = std::find(left.begin(), left.end(), key) != left.end();
        const auto& from = onLeft ? left : right;
        const auto index = static_cast<std::size_t>(std::find(from.begin(), from.end(), key) - from.begin());
        std::erase(left, key);
        std::erase(right, key);
        m_config.sidebarLeft = std::move(left);
        m_config.sidebarRight = std::move(right);
        m_config.sidebarIcons.erase(key);
        queueConfigSave();
        refreshSidebarApps();
        // The menu closes onto the button that took its place.
        const auto& same = onLeft ? m_sidebar.leftButtons() : m_sidebar.rightButtons();
        const auto& other = onLeft ? m_sidebar.rightButtons() : m_sidebar.leftButtons();
        m_contextMenuReturnFocus = !same.empty() ? same[std::min(index, same.size() - 1)].get()
                                 : !other.empty() ? other.front().get() : nullptr;
        m_contextMenu->hide();
        m_audio.playSfx(Sfx::ConfirmPositive);
    }});
    m_contextMenuReturnFocus = button;
    m_contextMenu->show(button->rect(), titleId ? softwareName(titleId) : button->label(), std::move(items));
    m_audio.playSfx(Sfx::ModalShow);
    focusManager().setFocus(m_contextMenu.get());
    updateCursor();
}

IconPickerScreen& WiiUMenuApp::iconPicker() {
    if (!m_iconPicker) {
        m_iconPicker = std::make_shared<IconPickerScreen>();
        m_iconPicker->setFont(&m_fontNormal);
        m_iconPicker->setSmallFont(&m_fontSmall);
        m_iconPicker->setGpu(&app().gpu(), &app().renderer());
        m_iconPicker->onNavigateSfx([this]() { m_audio.playSfx(Sfx::Navigate); });
        m_iconPicker->onCloseSfx([this]() { m_audio.playSfx(Sfx::ModalHide); });
    }
    // Last child draws on top: over the Theme Shop, which is added when first opened.
    if (m_overlayLayer) {
        m_overlayLayer->removeChild(m_iconPicker.get());
        m_overlayLayer->addChild(m_iconPicker);
    }
    m_iconPicker->setTheme(&m_theme);
    m_iconPicker->setCanvasSize(m_homeLayout.logicalW(), m_homeLayout.logicalH());
    return *m_iconPicker;
}

void WiiUMenuApp::openPackIconEditor(const std::string& packId) {
    namespace fs = std::filesystem;
    const std::string dir = std::string(switchu::icons::kInstalledPacksDir) + "/" + packId;
    std::error_code ec;
    if (packId.empty() || !fs::is_directory(dir, ec))
        return;
    m_packEditId = packId;
    m_packEditDir = dir;
    m_packEditSlot.clear();
    auto& picker = iconPicker();
    // One handler for both steps (it must not replace itself while it runs).
    picker.onPicked([this](const std::string& picked) {
        if (m_packEditId.empty())
            return;
        if (m_packEditSlot.empty()) { // a glyph: now a picture of the pack for it
            m_packEditSlot = picked;
            iconPicker().show(nxui::I18n::instance().tr("themeshop.icons.edit", "Edit icons"),
                              m_packEditDir, switchu::icons::packSlotPath(m_packEditDir, picked));
            return;
        }
        const std::string slot = std::exchange(m_packEditSlot, {});
        const fs::path chosen(picked);
        const bool inPack = chosen.parent_path().generic_string() == fs::path(m_packEditDir).generic_string();
        if (inPack && switchu::icons::setPackSlotFile(m_packEditDir, slot, chosen.filename().string())) {
            m_audio.playSfx(Sfx::ConfirmPositive);
            if (resolvedIconPackId() == m_packEditId) { // live on HOME at once
                switchu::icons::forgetPackGlyphs();
                reloadSidebarIcons();
            }
        } else {
            m_audio.playSfx(Sfx::ToggleOff); // not written: the list shows what it still uses
        }
        showPackIconSlots(slot);
    });
    picker.onClosed([this]() {
        if (m_packEditId.empty())
            return; // closed by HOME
        if (!m_packEditSlot.empty()) { // B on the pictures: back to the list
            showPackIconSlots(std::exchange(m_packEditSlot, {}));
            return;
        }
        m_packEditId.clear();
        if (m_themeShop && m_themeShop->isActive())
            focusManager().setFocus(m_themeShop.get());
        updateCursor();
    });
    showPackIconSlots({});
    m_audio.playSfx(Sfx::ModalShow);
}

void WiiUMenuApp::showPackIconSlots(const std::string& selectFile) {
    using switchu::icons::PackSlot;
    using switchu::icons::packSlotFile;
    auto& i18n = nxui::I18n::instance();
    const std::string panel = i18n.tr("packedit.panel", "Side panel");
    const std::string bar = i18n.tr("packedit.bar", "Top bar");
    const std::string settings = i18n.tr("packedit.settings", "Settings");
    const std::string battery = i18n.tr("packedit.battery", "Battery");
    struct Slot { std::string file, section, name; };
    const Slot slots[] = {
        {"album.png", panel, i18n.tr("sidebar.album", "Album")},
        {"mii_editor.png", panel, i18n.tr("sidebar.mii_editor", "Mii Editor")},
        {"controller.png", panel, i18n.tr("sidebar.controllers", "Controllers")},
        {"power.png", panel, i18n.tr("sidebar.sleep", "Sleep")},
        {"themes.png", panel, i18n.tr("sidebar.customize", "Customize")},
        {"settings.png", panel, i18n.tr("sidebar.settings", "Settings")},
        {packSlotFile(PackSlot::Music), bar, i18n.tr("music.title", "Music")},
        {packSlotFile(PackSlot::Spotify), bar, i18n.tr("quicksettings.source_spotify", "Spotify")},
        {packSlotFile(PackSlot::YouTube), bar, i18n.tr("quicksettings.source_youtube", "YouTube")},
        {packSlotFile(PackSlot::Wifi), bar, i18n.tr("packedit.wifi", "Wi-Fi")},
        {packSlotFile(PackSlot::ViewCover), bar, i18n.tr("packedit.view_cover", "Change View: covers")},
        {packSlotFile(PackSlot::ViewGrid), bar, i18n.tr("packedit.view_grid", "Change View: grid")},
        {switchu::icons::kScreenRotateFile, bar, i18n.tr("packedit.rotate", "Rotate screen")},
        {packSlotFile(PackSlot::Battery100), battery, "100%"},
        {packSlotFile(PackSlot::Battery75), battery, "75%"},
        {packSlotFile(PackSlot::Battery50), battery, "50%"},
        {packSlotFile(PackSlot::Battery25), battery, "25%"},
        {packSlotFile(PackSlot::Battery0), battery, "0%"},
        {packSlotFile(PackSlot::Charging), battery, i18n.tr("packedit.charging", "Charging")},
        {packSlotFile(PackSlot::SettingsSystem), settings, i18n.tr("settings.tabs.system", "System")},
        {packSlotFile(PackSlot::SettingsAccessibility), settings, i18n.tr("settings.tabs.accessibility", "Accessibility")},
        {packSlotFile(PackSlot::SettingsStorage), settings, i18n.tr("settings.tabs.storage", "Storage")},
        {packSlotFile(PackSlot::SettingsAudio), settings, i18n.tr("settings.tabs.audio", "Audio")},
        {packSlotFile(PackSlot::SettingsDisplay), settings, i18n.tr("settings.tabs.display", "Display")},
        {packSlotFile(PackSlot::SettingsInternet), settings, i18n.tr("settings.tabs.internet", "Internet")},
        {packSlotFile(PackSlot::SettingsSteamGridDb), settings, i18n.tr("themeshop.tabs.artwork", "Artwork")},
        {packSlotFile(PackSlot::SettingsControllers), settings, i18n.tr("settings.tabs.controllers", "Controllers")},
        {packSlotFile(PackSlot::SettingsBluetooth), settings, i18n.tr("settings.tabs.bluetooth", "Bluetooth")},
        {packSlotFile(PackSlot::SettingsSleep), settings, i18n.tr("settings.tabs.sleep", "Sleep")},
        {packSlotFile(PackSlot::SettingsAbout), settings, i18n.tr("settings.tabs.about", "About")},
    };
    std::vector<IconPickerScreen::Choice> choices;
    // One row group per section: side panel, top bar, battery, Settings.
    for (const auto& slot : slots) {
        const std::string path = switchu::icons::packSlotPath(m_packEditDir, slot.file);
        const std::string shown = path.empty() ? i18n.tr("packedit.none", "not set")
                                               : std::filesystem::path(path).filename().string();
        choices.push_back({path, slot.name + " \xC2\xB7 " + shown, slot.file, slot.section});
    }
    iconPicker().showChoices(i18n.tr("themeshop.icons.edit", "Edit icons"), std::move(choices), selectFile);
    focusManager().setFocus(m_iconPicker.get());
    updateCursor();
}

void WiiUMenuApp::openIconPicker(const std::string& key) {
    m_packEditId.clear();
    m_packEditSlot.clear();
    iconPicker();
    m_iconPicker->onPicked([this, key](const std::string& path) {
        m_config.sidebarIcons[key] = path;
        queueConfigSave();
        refreshSidebarApps();
        m_audio.playSfx(Sfx::ConfirmPositive);
    });
    m_iconPicker->onClosed([this, key]() {
        // Closed by HOME, the route is already back and focus elsewhere.
        if (m_navigator.route() != switchu::navigation::Route::IconPicker) return;
        m_navigator.routeDidClose(switchu::navigation::Route::IconPicker);
        if (auto* button = sidebarAppButton(m_sidebar, key)) focusManager().setFocus(button);
        updateCursor();
    });
    const auto current = m_config.sidebarIcons.find(key);
    m_navigator.navigate(switchu::navigation::Route::IconPicker);
    m_iconPicker->show(nxui::I18n::instance().tr("sidebar.change_icon", "Change icon"),
                       std::string(SD_ASSETS) + "/icons",
                       current != m_config.sidebarIcons.end() ? current->second : std::string());
    focusManager().setFocus(m_iconPicker.get());
    m_audio.playSfx(Sfx::ModalShow);
}

void WiiUMenuApp::openSocial(AccountUid uid) {
    if (!m_social) {
        m_social = std::make_shared<SocialScreen>();
        if (m_overlayLayer) m_overlayLayer->addChild(m_social);
        m_social->setFont(&m_fontNormal);
        m_social->setSmallFont(&m_fontSmall);
        m_social->setTheme(&m_theme);
        m_social->setGpu(&app().gpu(), &app().renderer());
        m_social->setCanvasSize(m_homeLayout.logicalW(), m_homeLayout.logicalH());
        m_social->setTitleNames([this](std::uint64_t titleId) { return softwareName(titleId); });
        m_social->onNavigateSfx([this]() { m_audio.playSfx(Sfx::Navigate); });
        m_social->onCloseSfx([this]() { m_audio.playSfx(Sfx::ModalHide); });
        m_social->onEnterText([this](const std::string& title, const std::string& guide,
                                     std::function<void(const std::string&)> done) {
            requestTextEntry(title, guide, std::string(), 17, false, std::move(done));
        });
        m_social->onClosed([this]() {
            // Back to the profile view it was opened from (unless that is
            // closing too: HOME closes everything).
            if (m_profileCarousel && m_profileCarousel->isOpen()) {
                m_navigator.navigate(switchu::navigation::Route::ProfileSelect);
                focusManager().setFocus(m_profileCarousel.get());
            } else {
                m_navigator.routeDidClose(switchu::navigation::Route::Social);
            }
        });
    }
    std::string name;
    std::shared_ptr<nxui::Texture> avatar;
    for (const auto& profile : m_profiles)
        if (profile.uid.uid[0] == uid.uid[0] && profile.uid.uid[1] == uid.uid[1]) {
            name = profile.nickname;
            avatar = profile.avatar;
        }
    m_social->setTheme(&m_theme);
    m_social->setCanvasSize(m_homeLayout.logicalW(), m_homeLayout.logicalH());
    m_social->setInstalledTitles(installedTitleIds());
    m_navigator.navigate(switchu::navigation::Route::Social);
    m_social->show(uid, name, avatar);
    focusManager().setFocus(m_social.get());
    m_audio.playSfx(Sfx::ModalShow);
}

// Profile > Manage users (CardsNX's "Who's playing?"): who games start as,
// adding (the console's own creator: nothing else can) and removing users.
void WiiUMenuApp::showManageUsers() {
    if (!m_contextMenu || !m_profileCarousel) return;
    auto& i18n = nxui::I18n::instance();
    if (m_overlayLayer) { // over the profile card
        m_overlayLayer->removeChild(m_contextMenu.get());
        m_overlayLayer->addChild(m_contextMenu);
    }
    AccountUid locked{};
    const bool isLocked = m_config.defaultProfileEnabled && hexToAccountUid(m_config.defaultProfileUid, locked);
    std::vector<ContextMenu::Item> items;
    for (const auto& profile : m_profiles) {
        const bool playing = isLocked && profile.uid.uid[0] == locked.uid[0] && profile.uid.uid[1] == locked.uid[1];
        const AccountUid uid = profile.uid;
        const std::string name = profile.nickname;
        items.push_back({name + (playing ? "  \xC2\xB7  " + i18n.tr("profile.playing", "plays") : std::string()),
                         [this, uid, name]() {
            setLockedProfile(uid);
            m_audio.playSfx(Sfx::ConfirmPositive);
            m_profileCarousel->notice(nxui::I18n::instance().tr("profile.games_start_as", "Games start as")
                                      + " " + name + ".");
            m_contextMenu->hide();
        }});
    }
    if (isLocked)
        items.push_back({i18n.tr("profile.always_ask", "Ask who's playing each time"), [this]() {
            setLockedProfile(std::nullopt);
            m_audio.playSfx(Sfx::ConfirmPositive);
            m_profileCarousel->notice(nxui::I18n::instance().tr("profile.asks_each_time",
                                                                 "Games ask who's playing."));
            m_contextMenu->hide();
        }});
#ifdef SWITCHU_MENU
    if (m_profiles.size() < 8)
        items.push_back({i18n.tr("profile.add_user", "Add a user"), [this]() {
            m_contextMenu->hide();
            m_profileCarousel->hide();
            leaveToNative([this]() { m_launcher.launchUserCreator(); });
        }});
    if (!m_profiles.empty())
        items.push_back({i18n.tr("profile.remove_user", "Remove a user"), [this]() { showRemoveUser(); }});
#endif
    m_contextMenuReturnFocus = m_profileCarousel.get();
    m_contextMenu->show({m_homeLayout.logicalW() * 0.5f - 172.f, m_homeLayout.logicalH() * 0.5f, 0.f, 0.f},
                        i18n.tr("profile.who_plays", "Who's playing?"), std::move(items));
    m_audio.playSfx(Sfx::ModalShow);
    focusManager().setFocus(m_contextMenu.get());
}

#ifdef SWITCHU_MENU
// Which user to remove, then "for good?" (their saves go with them).
void WiiUMenuApp::showRemoveUser() {
    auto& i18n = nxui::I18n::instance();
    std::vector<ContextMenu::Item> items;
    for (const auto& profile : m_profiles) {
        const AccountUid uid = profile.uid;
        const std::string name = profile.nickname;
        items.push_back({name, [this, uid, name]() {
            auto& tr = nxui::I18n::instance();
            m_contextMenu->hide();
            if (m_overlayLayer) {
                m_overlayLayer->removeChild(m_dialog.get());
                m_overlayLayer->addChild(m_dialog);
            }
            m_dialogReturnFocus = m_profileCarousel.get();
            m_dialog->show(tr.tr("profile.remove_title", "Remove") + " " + name + "?",
                tr.tr("profile.remove_body",
                      "Their save data on this console is deleted with them. This can't be undone."),
                {{tr.tr("profile.remove_confirm", "Remove for good"), [this, uid, name]() { removeUser(uid, name); }, true},
                 {tr.tr("button.cancel", "Cancel"), {}, true}});
            focusManager().setFocus(m_dialog.get());
        }});
    }
    m_contextMenu->show({m_homeLayout.logicalW() * 0.5f - 172.f, m_homeLayout.logicalH() * 0.5f, 0.f, 0.f},
                        i18n.tr("profile.remove_which", "Remove which user?"), std::move(items));
}

void WiiUMenuApp::removeUser(AccountUid uid, const std::string& name) {
    auto& i18n = nxui::I18n::instance();
    // acc:su (the administrator's account service, as System Settings): 203 DeleteUser.
    Service su{};
    Result rc = smGetService(&su, "acc:su");
    if (R_SUCCEEDED(rc)) {
        rc = serviceDispatchIn(&su, 203, uid);
        serviceClose(&su);
    }
    DebugLog::log("[profiles] remove user rc=0x%X", rc);
    if (R_FAILED(rc)) {
        char code[16];
        std::snprintf(code, sizeof(code), "0x%X", rc);
        m_profileCarousel->notice(i18n.tr("profile.remove_failed", "The console didn't remove that user") + " ("
                                  + code + ").");
        return;
    }
    AccountUid locked{};
    if (m_config.defaultProfileEnabled && hexToAccountUid(m_config.defaultProfileUid, locked)
        && locked.uid[0] == uid.uid[0] && locked.uid[1] == uid.uid[1])
        setLockedProfile(std::nullopt);
    m_audio.playSfx(Sfx::ConfirmPositive);
    loadProfiles(true);
    m_profileCarousel->notice(name + " " + i18n.tr("profile.removed", "was removed."));
}
#endif

bool WiiUMenuApp::isHiddenApp(std::uint64_t titleId) const {
    return std::find(m_config.hiddenApps.begin(), m_config.hiddenApps.end(), titleId)
        != m_config.hiddenApps.end();
}

// Off HOME at once (no list reload): its slot and size are let go, and the
// ring stays where it was, on the now-empty 1x1 cell.
void WiiUMenuApp::hideApp(std::uint64_t titleId) {
    if (titleId == 0 || isHiddenApp(titleId) || !m_grid) return;
    const int cell = findTitleIndex(titleId);
    std::replace(m_layoutSlots.begin(), m_layoutSlots.end(), titleId, std::uint64_t{0});
    std::replace(m_portraitLayoutSlots.begin(), m_portraitLayoutSlots.end(), titleId, std::uint64_t{0});
    m_gameSizes.erase(titleId);
    m_layoutDirty = true;
    m_config.hiddenApps.push_back(titleId);
    queueConfigSave();
    applyDisplayModel(buildRootFolderModel(), 0, false);
    if (m_layoutDirty) saveMenuLayout();
    if (cell >= 0 && m_grid->focusGlobalIndex(std::min(cell, m_model.count() - 1), true))
        if (auto* at = m_grid->focusManager().current())
            focusManager().setFocus(at);
    updateCursor();
    DebugLog::log("[hide] %016lX hidden", static_cast<unsigned long>(titleId));
}

// Back on HOME as 1x1: the first free slot from the page on screen on (the
// pages after, then before), and HOME goes to it.
void WiiUMenuApp::unhideApps(std::vector<std::uint64_t> titleIds) {
    if (!m_grid || titleIds.empty()) return;
    for (const std::uint64_t titleId : titleIds) {
        std::erase(m_config.hiddenApps, titleId);
        m_gameSizes.erase(titleId);
        const int slot = reserveHomeSlot({1, 1});
        m_layoutSlots[static_cast<std::size_t>(slot)] = titleId;
    }
    m_layoutDirty = true;
    queueConfigSave();
    m_audio.playSfx(Sfx::ConfirmPositive);
    applyDisplayModel(buildRootFolderModel(), titleIds.back(), false);
    if (m_layoutDirty) saveMenuLayout();
    // The menu closing hands focus back: to the rebuilt tile, not a freed one.
    m_contextMenuReturnFocus = m_grid->focusManager().current();
}

// One grid size picker for the page menu and Theme Shop > Interface. Each
// D-pad step applies the size live (HOME reflows behind the picker on HOME).
void WiiUMenuApp::openGridPicker() {
    if (!m_contextMenu || !m_grid) return;
    auto& i18n = nxui::I18n::instance();
    const bool overThemeShop = m_themeShop && m_themeShop->isActive();
    nxui::Rect anchor;
    if (overThemeShop) {
        // Theme Shop is drawn above the menu layer: lift the picker over it.
        if (m_overlayLayer) {
            m_overlayLayer->removeChild(m_contextMenu.get());
            m_overlayLayer->addChild(m_contextMenu);
        }
        m_contextMenuReturnFocus = m_themeShop.get();
        anchor = {m_homeLayout.logicalW() * 0.5f, m_homeLayout.logicalH() * 0.5f, 0.f, 0.f};
        anchor.x -= 156.f + 16.f; // centre the 312-wide panel on screen
    } else {
        const nxui::Rect content = m_grid->contentRect();
        anchor = {content.x, content.y + content.height * 0.5f, 1.f, 1.f};
    }
    m_contextMenu->showGridPicker(anchor, i18n.tr("page_tools.grid", "Grid size"),
        std::clamp(m_config.gridColumns, 1, 8), std::clamp(m_config.gridRows, 1, 5),
        [this, overThemeShop](int columns, int rows) {
            m_pageFillUndo = {};
            setGridSize(columns, rows);
            queueConfigSave();
            if (m_themeShop) m_themeShop->setGridLayoutState(columns, rows);
            // The reflow rebuilt the icons: return to the focused one, not
            // a destroyed one, and keep input on the picker meanwhile.
            if (!overThemeShop && m_grid)
                m_contextMenuReturnFocus = m_grid->focusManager().current();
            if (m_contextMenu && m_contextMenu->isActive())
                focusManager().setFocus(m_contextMenu.get());
        });
    m_audio.playSfx(Sfx::ModalShow);
    focusManager().setFocus(m_contextMenu.get());
}

// Same picker as HOME's grid, for one folder. − goes back to following
// HOME; sizes too small for the folder's titles are skipped.
void WiiUMenuApp::openFolderGridPicker(std::uint32_t folderId) {
    const auto* folder = m_folderStore.find(folderId);
    if (!folder || !m_contextMenu || !m_grid) return;
    auto& i18n = nxui::I18n::instance();
    const bool overOptions = m_folderOptions && m_folderOptions->isActive();
    nxui::Rect anchor;
    if (overOptions) {
        if (m_overlayLayer) {
            m_overlayLayer->removeChild(m_contextMenu.get());
            m_overlayLayer->addChild(m_contextMenu);
        }
        m_contextMenuReturnFocus = m_folderOptions.get();
        anchor = {m_homeLayout.logicalW() * 0.5f - 156.f - 16.f,
                  m_homeLayout.logicalH() * 0.5f, 0.f, 0.f};
    } else {
        m_contextMenuReturnFocus = focusManager().current();
        const nxui::Rect content = m_grid->contentRect();
        anchor = {content.x, content.y + content.height * 0.5f, 1.f, 1.f};
    }
    const auto [columns, rows] = m_folderStore.gridFor(*folder);
    m_contextMenu->showGridPicker(anchor, i18n.tr("folder.size", "Folder grid"),
        columns, rows,
        [this, folderId, overOptions](int newColumns, int newRows) {
            if (!m_folderStore.setGrid(folderId, newColumns, newRows) ||
                !saveFoldersOrReport("folder_grid"))
                return;
            const auto* changed = m_folderStore.find(folderId);
            if (changed && overOptions && m_folderOptions)
                m_folderOptions->setGridLabel(folderGridLabel(*changed));
            if (m_openFolderId == folderId && m_grid) {
                std::uint64_t focused = 0;
                if (auto* cur = m_grid->focusManager().current();
                    cur && cur->tag() == "glossy_icon")
                    focused = static_cast<GlossyIcon*>(cur)->titleId();
                applyDisplayModel(buildOpenFolderModel(folderId), focused, false, {}, true);
                syncPageIndicator();
                if (!overOptions)
                    m_contextMenuReturnFocus = m_grid->focusManager().current();
            }
            if (m_contextMenu && m_contextMenu->isActive())
                focusManager().setFocus(m_contextMenu.get());
        });
    m_contextMenu->setGridPickerFollow(
        std::clamp(m_config.gridColumns, 1, 8), std::clamp(m_config.gridRows, 1, 5),
        folder->columns == 0, i18n.tr("folder.grid_home", "Same as HOME"));
    m_contextMenu->setGridPickerLimit([this, folderId](int c, int r) {
        const auto* f = m_folderStore.find(folderId);
        return f && m_folderStore.fitsGrid(*f, c, r);
    });
    m_audio.playSfx(Sfx::ModalShow);
    focusManager().setFocus(m_contextMenu.get());
}

static std::string gridViewKey(int columns, int rows) {
    return std::to_string(columns) + "x" + std::to_string(rows);
}

// Every grid size has its own "My order": slots and tile sizes. Leaving a
// size stashes both, coming back restores them; buildRootFolderModel
// reconciles titles added or removed since. A size never used before starts
// from the current order, every tile 1x1, each page packed onto its own page.
// ponytail: landscape slots only; a separate portrait layout is not stashed.
void WiiUMenuApp::setGridSize(int columns, int rows) {
    columns = std::clamp(columns, 1, 8);
    rows = std::clamp(rows, 1, 5);
    const int oldColumns = std::clamp(m_config.gridColumns, 1, 8);
    const int oldRows = std::clamp(m_config.gridRows, 1, 5);
    if (columns == oldColumns && rows == oldRows)
        return;
    const bool root = m_openFolderId == 0;
    if (root && !m_layoutSlots.empty())
        m_gridViews[gridViewKey(oldColumns, oldRows)] = {m_layoutSlots, m_gameSizes};
    m_config.gridColumns = columns;
    m_config.gridRows = rows;
    m_folderStore.setHomeGrid(columns, rows);
    const auto saved = m_gridViews.find(gridViewKey(columns, rows));
    const bool restored = root && saved != m_gridViews.end();
    if (restored) {
        m_layoutSlots = saved->second.slots;
        m_gameSizes = saved->second.sizes;
    } else if (root) {
        m_gameSizes.clear();
        m_layoutSlots = packDenseLayout(m_layoutSlots, oldColumns, oldRows, columns, rows);
    }
    m_layoutDirty = true;
    DebugLog::log("[grid] size %dx%d view=%s", columns, rows, restored ? "restored" : "new");
    reflowHomeGrid();
}

void WiiUMenuApp::enterPageMoveMode() {
    m_contextMenu->hide();
    m_pageMoveOriginal = m_layoutSlots;
    m_pageMoveStartPage = m_grid->currentPage();
    m_pageMoveMode = true;
    if (!m_pageMoveKeys) {
        // While moving, this is the input root (focusRoot()): the grid, the
        // sidebars and HOME's own buttons get nothing. The arrows carry the
        // page; A keeps it there, B puts everything back.
        m_pageMoveKeys = std::make_shared<nxui::Widget>();
        m_pageMoveKeys->setFocusable(true);
        m_pageMoveKeys->addDirectionAction(nxui::FocusDirection::LEFT, [this]() { movePage(-1); });
        m_pageMoveKeys->addDirectionAction(nxui::FocusDirection::RIGHT, [this]() { movePage(+1); });
        m_pageMoveKeys->addDirectionAction(nxui::FocusDirection::UP, []() {});
        m_pageMoveKeys->addDirectionAction(nxui::FocusDirection::DOWN, []() {});
        m_pageMoveKeys->addAction(static_cast<uint64_t>(nxui::Button::A),
                                  [this]() { finishPageMove(true); });
        m_pageMoveKeys->addAction(static_cast<uint64_t>(nxui::Button::B),
                                  [this]() { finishPageMove(false); });
    }
    focusManager().setFocus(m_pageMoveKeys.get());
    if (m_cursor) m_cursor->setVisible(false);
    if (m_titlePill) m_titlePill->hideAnimated();
    refreshPageMoveMaps();
    if (m_pageIndicator) m_pageIndicator->setEditing(true);
    syncEditJiggle();
    m_audio.playSfx(Sfx::Activate);
    DebugLog::log("[page] move: start page=%d", m_pageMoveStartPage);
    m_accessibility.announce(nxui::I18n::instance().tr(
        "page_tools.moving", "Moving the page. Left and right carry it, A when done, B to cancel."),
        true, true);
}

bool WiiUMenuApp::swapHomePages(int a, int b) {
    const int perPage = std::max(1, m_grid->iconsPerPage());
    const int end = (std::max(a, b) + 1) * perPage;
    // The fast path needs the four index spaces to agree, as a move in the
    // edit mode does (no sort projection, nothing hidden).
    if (!m_lastProjectedSlots.empty() || m_model.count() < end ||
        static_cast<int>(m_grid->allIcons().size()) != m_model.count() ||
        static_cast<int>(m_layoutSlots.size()) < end)
        return false;
    int done = 0;
    for (; done < perPage; ++done)
        if (!m_iconStreamer.swapIndices(a * perPage + done, b * perPage + done))
            break;
    if (done < perPage || !m_grid->swapPages(a, b)) {
        while (done-- > 0)
            m_iconStreamer.swapIndices(a * perPage + done, b * perPage + done);
        return false;
    }
    for (int i = 0; i < perPage; ++i)
        m_model.swapEntries(a * perPage + i, b * perPage + i);
    std::swap_ranges(m_layoutSlots.begin() + a * perPage, m_layoutSlots.begin() + (a + 1) * perPage,
                     m_layoutSlots.begin() + b * perPage);
    return true;
}

// The strip under the page being moved: every page as a map of its tiles,
// read from the model as it is drawn (spans, folders, widgets).
void WiiUMenuApp::refreshPageMoveMaps() {
    if (!m_pageIndicator || !m_grid)
        return;
    const int columns = std::max(1, activeGridColumns());
    const int perPage = std::max(1, m_grid->iconsPerPage());
    const int rows = std::max(1, perPage / columns);
    const int pages = std::max(1, m_grid->totalPages());
    std::vector<std::vector<PageIndicator::MiniTile>> maps(static_cast<std::size_t>(pages));
    for (int index = 0; index < m_model.count() && index < pages * perPage; ++index) {
        const auto& entry = m_model.at(index);
        if (!entry.isApplication() && !entry.isFolder() && !entry.isWidget())
            continue;
        const int local = index % perPage;
        PageIndicator::MiniTile tile;
        tile.column = static_cast<std::uint8_t>(local % columns);
        tile.row = static_cast<std::uint8_t>(local / columns);
        tile.columns = static_cast<std::uint8_t>(
            std::clamp(entry.widgetColumns, 1, columns - local % columns));
        tile.rows = static_cast<std::uint8_t>(
            std::clamp(entry.widgetRows, 1, rows - local / columns));
        tile.folder = entry.isFolder();
        tile.widget = entry.isWidget();
        maps[static_cast<std::size_t>(index / perPage)].push_back(tile);
    }
    m_pageIndicator->setPageMaps(columns, rows, std::move(maps));
}

void WiiUMenuApp::movePage(int delta) {
    if (!m_pageMoveMode || !m_grid)
        return;
    const int perPage = std::max(1, m_grid->iconsPerPage());
    const int page = m_grid->currentPage();
    const int target = page + delta;
    if (target < 0 || target >= m_grid->totalPages()) {
        m_grid->bumpEdge(delta);
        return;
    }
    const std::size_t needed = static_cast<std::size_t>(m_grid->totalPages() * perPage);
    if (m_layoutSlots.size() < needed)
        m_layoutSlots.resize(needed, 0);
    if (swapHomePages(page, target)) {
        // The page stays on screen and only its place changes: the view goes
        // with it, it gives a push the way it went, and its dot travels.
        m_grid->setPage(target);
        m_iconStreamer.onPageChanged(target, perPage, app().gpu(), app().renderer(),
                                     m_grid->allIcons());
    } else {
        std::swap_ranges(m_layoutSlots.begin() + page * perPage,
                         m_layoutSlots.begin() + (page + 1) * perPage,
                         m_layoutSlots.begin() + target * perPage);
        showPageAfterLayoutChange(target, {});
        focusManager().setFocus(m_pageMoveKeys.get());
    }
    m_grid->nudgePage(delta);
    if (m_pageFillUndo.page == page || m_pageFillUndo.page == target)
        m_pageFillUndo = {};
    m_layoutDirty = true; // written when the move ends
    refreshPageMoveMaps();
    syncPageIndicator();
    syncEditJiggle();
    if (m_cursor) m_cursor->setVisible(false);
    m_audio.playSfx(Sfx::PageChange);
    m_accessibility.announce(nxui::I18n::instance().tr("page_tools.title", "Page") + " " +
                             std::to_string(target + 1) + "/" +
                             std::to_string(m_grid->totalPages()), true, true);
}

void WiiUMenuApp::finishPageMove(bool keep) {
    if (!m_pageMoveMode)
        return;
    DebugLog::log("[page] move: end keep=%d from=%d to=%d", keep ? 1 : 0, m_pageMoveStartPage,
                  m_grid ? m_grid->currentPage() : -1);
    m_pageMoveMode = false;
    if (m_pageIndicator) m_pageIndicator->setEditing(false);
    if (!keep && !m_pageMoveOriginal.empty() && m_pageMoveOriginal != m_layoutSlots) {
        m_layoutSlots = std::move(m_pageMoveOriginal);
        m_layoutDirty = true;
        showPageAfterLayoutChange(m_pageMoveStartPage, {});
    }
    m_pageMoveOriginal.clear();
    if (m_layoutDirty)
        saveMenuLayout();
    syncEditJiggle();
    if (m_grid) {
        const int perPage = std::max(1, m_grid->iconsPerPage());
        m_grid->focusGlobalIndex(m_grid->currentPage() * perPage, true);
        if (auto* cur = m_grid->focusManager().current()) {
            m_suppressNextNavigateSfx = true;
            focusManager().setFocus(cur);
        }
    }
    updateCursor();
    m_audio.playSfx(keep ? Sfx::ConfirmPositive : Sfx::ModalHide);
}

void WiiUMenuApp::fillPage() {
    auto& i18n = nxui::I18n::instance();
    const int columns = std::clamp(m_config.gridColumns, 1, 8);
    const int rows = std::clamp(m_config.gridRows, 1, 5);
    const int perPage = columns * rows;
    const int page = m_grid->currentPage();
    const std::size_t base = static_cast<std::size_t>(page * perPage);
    if (m_layoutSlots.size() < base + static_cast<std::size_t>(perPage))
        m_layoutSlots.resize(base + static_cast<std::size_t>(perPage), 0);

    // What is on the page, in its order. Games may change size; folders and
    // widgets keep theirs. Slots of uninstalled games are dropped.
    std::vector<std::uint64_t> ids;
    std::vector<switchu::widgets::PageFillItem> items;
    for (int cell = 0; cell < perPage; ++cell) {
        const std::uint64_t id = m_layoutSlots[base + static_cast<std::size_t>(cell)];
        if (id == 0)
            continue;
        switchu::widgets::PageFillItem item;
        if (const auto* widget = m_widgetStore.find(switchu::widgets::widgetIdFromTitleId(id));
            widget && switchu::widgets::isWidgetTitleId(id)) {
            item.size = switchu::widgets::validatedSize(widget->type, widget->size,
                                                        AppLayoutMode::Grid);
            if (item.size.columns == 0)
                return; // a widget the grid cannot show: leave the page alone
        } else if (isFolderTitleId(id)) {
            if (!m_folderStore.find(folderIdFromTitleId(id)))
                continue;
        } else if (std::any_of(m_allApps.begin(), m_allApps.end(),
                       [id](const AppEntry& app) { return app.titleId == id; })) {
            item.resizable = true;
        } else {
            continue;
        }
        ids.push_back(id);
        items.push_back(item);
    }
    const auto plan = switchu::widgets::planPageFill(columns, rows, items,
                                                     gameTileSizesForGrid());
    if (std::none_of(items.begin(), items.end(),
                     [](const auto& item) { return item.resizable; }) || plan.empty()) {
        m_contextMenu->hide();
        m_dialogReturnFocus = m_contextMenuReturnFocus;
        m_dialog->show(i18n.tr("page_tools.fill", "Resize games to fill the page"),
            i18n.tr("page_tools.fill_none", "There are no games on this page to resize."),
            {{i18n.tr("button.ok", "OK"), {}, true}});
        focusManager().setFocus(m_dialog.get());
        return;
    }

    m_pageFillUndo = {};
    m_pageFillUndo.page = page;
    m_pageFillUndo.slots.assign(m_layoutSlots.begin() + static_cast<std::ptrdiff_t>(base),
                                m_layoutSlots.begin() + static_cast<std::ptrdiff_t>(base + perPage));
    std::fill(m_layoutSlots.begin() + static_cast<std::ptrdiff_t>(base),
              m_layoutSlots.begin() + static_cast<std::ptrdiff_t>(base + perPage), 0);
    std::vector<std::uint64_t> resized;
    for (std::size_t i = 0; i < plan.size(); ++i) {
        m_layoutSlots[base + static_cast<std::size_t>(plan[i].cell)] = ids[i];
        if (!items[i].resizable)
            continue;
        const auto before = gameGridSize(ids[i], AppLayoutMode::Grid);
        m_pageFillUndo.sizes[ids[i]] = before;
        if (before == plan[i].size)
            continue;
        if (plan[i].size == switchu::widgets::WidgetSize{1, 1})
            m_gameSizes.erase(ids[i]);
        else
            m_gameSizes[ids[i]] = plan[i].size;
        resized.push_back(ids[i]);
    }
    DebugLog::log("[page] fill page=%d tiles=%zu resized=%zu", page, plan.size(),
                  resized.size());
    m_layoutDirty = true;
    saveMenuLayout();
    m_contextMenu->hide();
    showPageAfterLayoutChange(page, resized);
    m_audio.playSfx(Sfx::ConfirmPositive);
}

void WiiUMenuApp::undoPageFill() {
    const int columns = std::clamp(m_config.gridColumns, 1, 8);
    const int perPage = columns * std::clamp(m_config.gridRows, 1, 5);
    const auto undo = std::move(m_pageFillUndo);
    m_pageFillUndo = {};
    m_contextMenu->hide();
    const std::size_t base = static_cast<std::size_t>(undo.page * perPage);
    if (undo.page < 0 || static_cast<int>(undo.slots.size()) != perPage ||
        m_layoutSlots.size() < base + undo.slots.size())
        return;
    std::copy(undo.slots.begin(), undo.slots.end(),
              m_layoutSlots.begin() + static_cast<std::ptrdiff_t>(base));
    std::vector<std::uint64_t> resized;
    for (const auto& [titleId, size] : undo.sizes) {
        if (gameGridSize(titleId, AppLayoutMode::Grid) == size)
            continue;
        if (size == switchu::widgets::WidgetSize{1, 1})
            m_gameSizes.erase(titleId);
        else
            m_gameSizes[titleId] = size;
        resized.push_back(titleId);
    }
    m_layoutDirty = true;
    saveMenuLayout();
    showPageAfterLayoutChange(undo.page, resized);
    m_audio.playSfx(Sfx::ConfirmPositive);
}

void WiiUMenuApp::showPageAfterLayoutChange(int page,
                                            const std::vector<std::uint64_t>& resized) {
    // As a resize from the game's options does: the art follows the new shape.
    for (const auto titleId : resized) {
        dropGameArtwork(titleId);
        markThumbnailsStale(titleId);
        if (switchu::widgets::isLandscapeWideGameTile(gameGridSize(titleId, AppLayoutMode::Grid)))
            ensureGameArtwork(titleId);
    }
    normalizeWidgetPlacements();
    for (const auto& icon : m_grid->allIcons()) {
        focusManager().invalidateWidget(icon.get());
        m_grid->focusManager().invalidateWidget(icon.get());
    }
    m_editBoundIcon = nullptr;
    m_editSourceIcon = nullptr;
    applyDisplayModel(buildRootFolderModel(), 0, false, {}, true);
    syncPageIndicator();
    m_grid->setPage(page);
    const int perPage = std::max(1, m_grid->iconsPerPage());
    if (m_grid->focusGlobalIndex(page * perPage, true))
        if (auto* cur = m_grid->focusManager().current())
            focusManager().setFocus(cur);
    for (const auto titleId : resized) {
        markThumbnailsStale(titleId);
        m_iconStreamer.reloadTitle(titleId, m_grid->currentPage(), perPage,
                                   app().gpu(), app().renderer(), m_grid->allIcons());
    }
    m_iconStreamer.onPageChanged(m_grid->currentPage(), perPage, app().gpu(),
                                 app().renderer(), m_grid->allIcons());
    updateCursor();
}

bool WiiUMenuApp::deletePageAvailable() const {
    if (m_pageMoveMode || !currentPageEmpty() || !m_grid)
        return false;
    return m_grid->totalPages() > 1;
}

nxui::Rect WiiUMenuApp::deletePageButtonRect() const {
    constexpr float kSize = 64.f;
    if (!m_grid)
        return {640.f - kSize * 0.5f, 360.f - kSize * 0.5f, kSize, kSize};
    const nxui::Rect content = m_grid->contentRect();
    return {
        content.x + content.width * 0.5f - kSize * 0.5f,
        content.y + content.height * 0.5f - kSize * 0.5f,
        kSize,
        kSize
    };
}

void WiiUMenuApp::createPage() {
    if (!addPageAvailable() || !m_grid)
        return;

    if (m_openFolderId != 0) {
        const auto* folder = m_folderStore.find(m_openFolderId);
        if (!folder)
            return;

        const auto [cols, rows] = folderGridDimensions(m_openFolderId);
        const int perPage = std::max(1, cols * rows);
        const int pages = std::max(folder->pageCount, m_grid->totalPages());
        if (pages >= switchu::folders::kMaxFolderPages)
            return;
        if (!m_folderStore.setPageCount(m_openFolderId, pages + 1))
            return;
        // Keep titleIds padded to the declared page count so empty trailing
        // pages are real slots (delete-all can see and remove them).
        if (auto* folderMut = m_folderStore.find(m_openFolderId))
            folderMut->titleIds.resize(
                static_cast<std::size_t>((pages + 1) * perPage), 0);
        if (!saveFoldersOrReport("add_folder_page"))
            return;

        applyDisplayModel(buildOpenFolderModel(m_openFolderId), 0, false);
        syncPageIndicator();

        const int target = pages;
        m_grid->setPage(target - 1);
        m_grid->startPageTransition(target);
        if (m_grid->focusGlobalIndex(target * perPage)) {
            if (auto* cur = m_grid->focusManager().current())
                focusManager().setFocus(cur);
        }
        kickPageArrow(+1);
        m_audio.playSfx(Sfx::ConfirmPositive);
        m_accessibility.announce(nxui::I18n::instance().tr(
            "folder.page_added", "Page added"), true, true);
        updateCursor();
        return;
    }

    const int cols = activeGridColumns();
    const int rows = activeGridRows();
    const int perPage = std::max(1, cols * rows);
    const int pages = m_grid->totalPages();
    if (pages >= kMaxHomePages)
        return;

    mutableLayoutSlots().resize(static_cast<std::size_t>((pages + 1) * perPage), 0);
    m_layoutDirty = true;
    saveMenuLayout();

    applyDisplayModel(buildRootFolderModel(), 0, false);
    syncPageIndicator();

    const int target = pages;
    m_grid->setPage(std::max(0, target - 1));
    m_grid->startPageTransition(target);
    if (m_grid->focusGlobalIndex(target * perPage)) {
        if (auto* cur = m_grid->focusManager().current())
            focusManager().setFocus(cur);
    }
    kickPageArrow(+1);
    m_audio.playSfx(Sfx::ConfirmPositive);
    m_accessibility.announce(nxui::I18n::instance().tr(
        "folder.page_added", "Page added"), true, true);
    updateCursor();
}

namespace {

bool pageSlotsEmpty(const std::vector<std::uint64_t>& slots, int page, int perPage) {
    if (perPage <= 0 || page < 0)
        return true;
    const int start = page * perPage;
    const int end = start + perPage;
    for (int index = start; index < end; ++index) {
        if (index < static_cast<int>(slots.size()) &&
            slots[static_cast<std::size_t>(index)] != 0)
            return false;
    }
    return true;
}

bool removeSlotPage(std::vector<std::uint64_t>& slots, int page, int perPage) {
    if (perPage <= 0 || page < 0)
        return false;
    const int pages = std::max(1,
        (static_cast<int>(slots.size()) + perPage - 1) / perPage);
    if (page >= pages || pages <= 1)
        return false;
    slots.resize(static_cast<std::size_t>(pages * perPage), 0);
    slots.erase(slots.begin() + page * perPage,
                slots.begin() + (page + 1) * perPage);
    return true;
}

int removeEmptySlotPages(std::vector<std::uint64_t>& slots, int perPage) {
    if (perPage <= 0)
        return 0;
    int pages = std::max(1,
        (static_cast<int>(slots.size()) + perPage - 1) / perPage);
    slots.resize(static_cast<std::size_t>(pages * perPage), 0);
    int removed = 0;
    for (int page = pages - 1; page >= 0 && pages - removed > 1; --page) {
        if (!pageSlotsEmpty(slots, page, perPage))
            continue;
        slots.erase(slots.begin() + page * perPage,
                    slots.begin() + (page + 1) * perPage);
        ++removed;
    }
    return removed;
}

} // namespace

void WiiUMenuApp::syncGiftWrapFromCatalog(const std::vector<std::uint64_t>& titleIds) {
    m_giftStore.noteCatalogTitles(titleIds, m_config.giftWrapNewInstalls);
}

void WiiUMenuApp::applyGiftPresentation(GlossyIcon& icon, std::uint64_t titleId,
                                        const std::string& realTitle) {
    auto& i18n = nxui::I18n::instance();
    (void)titleId;
    icon.setGiftTexture(&m_giftTex);
    icon.setGifted(true);
    icon.setPosterFrame(false);
    icon.setGridSpan(1, 1);
    icon.setWideGameTextures(nullptr, nullptr);
    icon.setTallGamePoster(nullptr);
    icon.setSuspended(false);
    icon.setTitle(i18n.tr("gift.title", "Gift"));
    icon.setAccessibilityLabel(i18n.tr("gift.title", "Gift"));
    icon.setAccessibilityRole(i18n.tr("accessibility.roles.gift", "gift"));
    icon.setAccessibilityHint(i18n.tr(
        "accessibility.hints.gift",
        "A to unwrap. Plus for gift options."));
    icon.setNotLaunchable(true);
    (void)realTitle;
}

void WiiUMenuApp::unwrapGift(std::uint64_t titleId, GlossyIcon* icon) {
    if (!m_giftStore.isGifted(titleId))
        return;
    if (icon && icon->isGiftUnwrapping())
        return;

    // Prefer the wiggle → pop → confetti beat when we still have the tile.
    if (icon && icon->isGifted()) {
        icon->startGiftUnwrap(
            [this, titleId, icon]() {
                finishUnwrapGift(titleId, icon);
            },
            [this]() {
                m_audio.playSfx(Sfx::GiftUnwrap);
            });
        return;
    }

    m_audio.playSfx(Sfx::GiftUnwrap);
    finishUnwrapGift(titleId, icon);
}

void WiiUMenuApp::finishUnwrapGift(std::uint64_t titleId, GlossyIcon* icon) {
    if (!m_giftStore.unwrap(titleId)) {
        // Already cleared (e.g. Open all raced a single unwrap) — still refresh UI.
        if (!icon)
            return;
    }

    const int idx = findTitleIndex(titleId);
    const std::string realTitle = (idx >= 0 && idx < m_model.count())
        ? m_model.at(idx).title : std::string{};

    // Larger saved spans need a layout rebuild once the wrap lifts.
    const bool needsReflow = [&]() {
        const auto found = m_gameSizes.find(titleId);
        if (found == m_gameSizes.end())
            return false;
        return found->second.columns > 1 || found->second.rows > 1;
    }();

    if (needsReflow && m_openFolderId == 0 && m_grid) {
        // A grid rebuild may complete an in-flight unwrap; skip nested apply —
        // the outer rebuild already seeds from the unwrapped gift store.
        if (!m_applyingDisplayModel) {
            applyDisplayModel(buildRootFolderModel(), titleId, false, {}, true);
            paceShelfAfterOverlayClose();
        }
        return;
    }

    if (icon) {
        icon->setGifted(false);
        icon->setNotLaunchable(false);
        if (!realTitle.empty()) {
            icon->setTitle(realTitle);
            icon->setAccessibilityLabel(realTitle);
        }
        auto& i18n = nxui::I18n::instance();
        icon->setAccessibilityRole(i18n.tr("accessibility.roles.game", "game"));
        icon->setAccessibilityHint(i18n.tr(
            "accessibility.hints.game_launchable",
            "A to launch. Plus for options. Y to move. ZL or ZR to change page."));
        const bool tallPosterTile = switchu::widgets::isTallPosterGameTile(
            icon->gridSpanColumns(), icon->gridSpanRows());
        icon->setPosterFrame(
            (preferSingleRowPosters() || tallPosterTile)
            && SteamGridDbManager::hasPoster(titleId));
        icon->startAppear(0.f);
        if (m_grid) {
            m_iconStreamer.reloadTitle(titleId, m_grid->currentPage(),
                                       m_grid->iconsPerPage(),
                                       app().gpu(), app().renderer(),
                                       m_grid->allIcons());
        }
    }
}

void WiiUMenuApp::unwrapAllGifts() {
    if (!m_giftStore.unwrapAll())
        return;
    m_audio.playSfx(Sfx::ConfirmPositive);
    const std::uint64_t focus = [&]() -> std::uint64_t {
        if (!m_grid)
            return 0;
        const int idx = m_grid->focusedGlobalIndex();
        if (idx >= 0 && idx < m_model.count())
            return m_model.at(idx).titleId;
        return 0;
    }();
    if (m_openFolderId == 0)
        applyDisplayModel(buildRootFolderModel(), focus, false, {}, true);
    paceShelfAfterOverlayClose();
}

void WiiUMenuApp::showGiftOptionsDialog(GlossyIcon* icon) {
    if (!icon || !m_dialog || !m_giftStore.isGifted(icon->titleId()))
        return;

    const std::uint64_t titleId = icon->titleId();
    // Real name from the model — the tile title is "Gift" while wrapped.
    std::string realTitle;
    const int idx = findTitleIndex(titleId);
    if (idx >= 0 && idx < m_model.count())
        realTitle = m_model.at(idx).title;
    if (realTitle.empty())
        realTitle = icon->title();

    auto& i18n = nxui::I18n::instance();
    m_audio.playSfx(Sfx::ModalShow);
    m_dialogReturnFocus = icon;
    const std::size_t giftCount = m_giftStore.giftedCount();

    std::vector<OverlayDialog::ButtonDef> buttons;
    buttons.push_back({
        i18n.tr("gift.open", "Open gift"),
        [this, titleId, icon]() {
            unwrapGift(titleId, icon);
            if (m_dialogReturnFocus)
                focusManager().setFocus(m_dialogReturnFocus);
            m_dialogReturnFocus = nullptr;
        },
        true});
    if (giftCount > 1) {
        buttons.push_back({
            i18n.tr("gift.open_all", "Open all gifts"),
            [this]() {
                unwrapAllGifts();
                m_dialogReturnFocus = nullptr;
            },
            true});
    }
    buttons.push_back({
        i18n.tr("button.delete", "Delete"),
        [this, titleId, realTitle]() {
            auto& localI18n = nxui::I18n::instance();
            m_dialog->show(
                localI18n.tr("game.uninstall_title", "Delete software"),
                localI18n.tr("game.delete_confirmation",
                             "The software will be deleted. Save data will remain.")
                    + std::string("\n") + realTitle,
                {
                    {localI18n.tr("button.cancel", "Cancel"), [this]() {
                        if (m_dialogReturnFocus)
                            focusManager().setFocus(m_dialogReturnFocus);
                        m_dialogReturnFocus = nullptr;
                    }, true},
                    {localI18n.tr("button.delete", "Delete"),
                     [this, titleId, realTitle]() {
                         m_giftStore.unwrap(titleId);
                         startSoftwareDeletion(titleId, realTitle, false);
                         m_dialogReturnFocus = nullptr;
                     }, true},
                },
                0,
                [this]() {
                    if (m_dialogReturnFocus)
                        focusManager().setFocus(m_dialogReturnFocus);
                    m_dialogReturnFocus = nullptr;
                });
            focusManager().setFocus(m_dialog.get());
        },
        true});
    buttons.push_back({
        i18n.tr("button.cancel", "Cancel"),
        [this]() {
            m_audio.playSfx(Sfx::ModalHide);
            if (m_dialogReturnFocus)
                focusManager().setFocus(m_dialogReturnFocus);
            m_dialogReturnFocus = nullptr;
        },
        true});

    m_dialog->show(
        i18n.tr("gift.options_title", "Gift"),
        i18n.tr("gift.options_message", "This software is still wrapped."),
        buttons,
        0,
        [this]() {
            if (m_dialogReturnFocus)
                focusManager().setFocus(m_dialogReturnFocus);
            m_dialogReturnFocus = nullptr;
        });
    focusManager().setFocus(m_dialog.get());
}

void WiiUMenuApp::showDeletePageDialog() {
    if (!deletePageAvailable() || !m_dialog)
        return;

    auto& i18n = nxui::I18n::instance();
    m_audio.playSfx(Sfx::ModalShow);
    m_dialogReturnFocus = focusManager().current();
    m_dialog->show(
        i18n.tr("page.delete_title", "Delete page"),
        i18n.tr("page.delete_message", "This page is empty. What would you like to remove?"),
        {
            {i18n.tr("page.delete_this", "Delete this page"), [this]() {
                m_audio.playSfx(Sfx::ConfirmPositive);
                deleteCurrentPage();
            }, true},
            {i18n.tr("page.delete_unused", "Delete all unused pages"), [this]() {
                m_audio.playSfx(Sfx::ConfirmPositive);
                deleteAllUnusedPages();
            }, true},
            {i18n.tr("button.cancel", "Cancel"), [this]() {
                m_audio.playSfx(Sfx::ModalHide);
                if (m_dialogReturnFocus)
                    focusManager().setFocus(m_dialogReturnFocus);
                m_dialogReturnFocus = nullptr;
            }, true},
        },
        0,
        [this]() {
            if (m_dialogReturnFocus)
                focusManager().setFocus(m_dialogReturnFocus);
            m_dialogReturnFocus = nullptr;
        });
    focusManager().setFocus(m_dialog.get());
}

void WiiUMenuApp::deleteCurrentPage() {
    if (!m_grid || m_grid->totalPages() <= 1)
        return;
    m_dialogReturnFocus = nullptr;

    const int page = m_grid->currentPage();
    const int perPage = std::max(1, m_grid->iconsPerPage());

    if (m_openFolderId != 0) {
        auto* folder = m_folderStore.find(m_openFolderId);
        if (!folder)
            return;
        const int pages = std::max(folder->pageCount, m_grid->totalPages());
        folder->titleIds.resize(static_cast<std::size_t>(pages * perPage), 0);
        if (!removeSlotPage(folder->titleIds, page, perPage))
            return;
        folder->pageCount = std::max(1,
            (static_cast<int>(folder->titleIds.size()) + perPage - 1) / perPage);
        if (!saveFoldersOrReport("delete_folder_page"))
            return;

        const int focusPage = std::min(page, folder->pageCount - 1);
        applyDisplayModel(buildOpenFolderModel(m_openFolderId), 0, false);
        syncPageIndicator();
        m_grid->setPage(focusPage);
        if (m_grid->focusGlobalIndex(focusPage * perPage)) {
            if (auto* cur = m_grid->focusManager().current())
                focusManager().setFocus(cur);
        }
        m_accessibility.announce(nxui::I18n::instance().tr(
            "page.deleted", "Page deleted"), true, true);
        updateCursor();
        return;
    }

    if (!removeSlotPage(m_layoutSlots, page, perPage))
        return;
    m_layoutDirty = true;
    saveMenuLayout();

    const int newPages = std::max(1,
        (static_cast<int>(m_layoutSlots.size()) + perPage - 1) / perPage);
    const int focusPage = std::min(page, newPages - 1);
    applyDisplayModel(buildRootFolderModel(), 0, false);
    syncPageIndicator();
    m_grid->setPage(focusPage);
    if (m_grid->focusGlobalIndex(focusPage * perPage)) {
        if (auto* cur = m_grid->focusManager().current())
            focusManager().setFocus(cur);
    }
    m_accessibility.announce(nxui::I18n::instance().tr(
        "page.deleted", "Page deleted"), true, true);
    updateCursor();
}

void WiiUMenuApp::deleteAllUnusedPages() {
    if (!m_grid || m_grid->totalPages() <= 1)
        return;
    m_dialogReturnFocus = nullptr;

    const int perPage = std::max(1, m_grid->iconsPerPage());
    const int stayPage = m_grid->currentPage();

    if (m_openFolderId != 0) {
        auto* folder = m_folderStore.find(m_openFolderId);
        if (!folder)
            return;
        // Uninstalled titles still occupy slots in folders.json, so the page
        // looks empty in the UI while pageSlotsEmpty() saw it as occupied —
        // "delete all unused" then no-op'd until a second try. Drop missing
        // titles first so empty pages are actually empty.
        bool purgedMissing = false;
        for (auto& titleId : folder->titleIds) {
            if (titleId == 0)
                continue;
            const bool known = std::any_of(
                m_allApps.begin(), m_allApps.end(),
                [titleId](const AppEntry& app) { return app.titleId == titleId; });
            if (!known) {
                titleId = 0;
                purgedMissing = true;
            }
        }
        const int pages = std::max({
            folder->pageCount,
            m_grid->totalPages(),
            std::max(1, (static_cast<int>(folder->titleIds.size()) + perPage - 1) / perPage)
        });
        folder->titleIds.resize(static_cast<std::size_t>(pages * perPage), 0);

        // Count how many empty pages before stayPage so focus can shift left.
        int removedBefore = 0;
        for (int page = 0; page < stayPage; ++page) {
            if (pageSlotsEmpty(folder->titleIds, page, perPage))
                ++removedBefore;
        }
        const int removed = removeEmptySlotPages(folder->titleIds, perPage);
        const int newPageCount = std::max(1,
            (static_cast<int>(folder->titleIds.size()) + perPage - 1) / perPage);
        // pageCount alone can keep phantom empty pages alive even when titleIds
        // was already compact — always sync it. Also persist purged missing
        // titles even when no page was removed.
        const bool changed = removed > 0 || purgedMissing
            || folder->pageCount != newPageCount;
        folder->pageCount = newPageCount;
        if (!changed)
            return;
        if (!saveFoldersOrReport("delete_unused_folder_pages"))
            return;

        const int focusPage = std::clamp(stayPage - removedBefore, 0, folder->pageCount - 1);
        applyDisplayModel(buildOpenFolderModel(m_openFolderId), 0, false);
        syncPageIndicator();
        m_grid->setPage(focusPage);
        if (m_grid->focusGlobalIndex(focusPage * perPage)) {
            if (auto* cur = m_grid->focusManager().current())
                focusManager().setFocus(cur);
        }
        m_accessibility.announce(nxui::I18n::instance().tr(
            "page.unused_deleted", "Unused pages deleted"), true, true);
        updateCursor();
        return;
    }

    int removedBefore = 0;
    {
        auto& slots = mutableLayoutSlots();
        const int pages = std::max(1,
            (static_cast<int>(slots.size()) + perPage - 1) / perPage);
        slots.resize(static_cast<std::size_t>(pages * perPage), 0);
        for (int page = 0; page < stayPage; ++page) {
            if (pageSlotsEmpty(slots, page, perPage))
                ++removedBefore;
        }
    }
    const int removed = removeEmptySlotPages(mutableLayoutSlots(), perPage);
    if (removed <= 0)
        return;
    m_layoutDirty = true;
    saveMenuLayout();

    const int newPages = std::max(1,
        (static_cast<int>(mutableLayoutSlots().size()) + perPage - 1) / perPage);
    const int focusPage = std::clamp(stayPage - removedBefore, 0, newPages - 1);
    applyDisplayModel(buildRootFolderModel(), 0, false);
    syncPageIndicator();
    m_grid->setPage(focusPage);
    if (m_grid->focusGlobalIndex(focusPage * perPage)) {
        if (auto* cur = m_grid->focusManager().current())
            focusManager().setFocus(cur);
    }
    m_accessibility.announce(nxui::I18n::instance().tr(
        "page.unused_deleted", "Unused pages deleted"), true, true);
    updateCursor();
}

bool WiiUMenuApp::flipDynamicLinePage(int dir) {
    if (!m_grid || dir == 0 || m_layoutTransition.kind != LayoutTransitionKind::Idle)
        return false;

    const int perPage = std::max(1, m_grid->iconsPerPage());
    const int focus = m_grid->focusedGlobalIndex();
    if (focus < 0)
        return false;

    const auto& icons = m_grid->allIcons();
    const int totalIcons = static_cast<int>(icons.size());
    if (totalIcons <= 0)
        return false;

    auto nearestFocusable = [&](int prefer) -> int {
        if (prefer < 0) prefer = 0;
        if (prefer >= totalIcons) prefer = totalIcons - 1;
        if (icons[static_cast<std::size_t>(prefer)]
            && icons[static_cast<std::size_t>(prefer)]->isFocusable())
            return prefer;
        for (int dist = 1; dist < totalIcons; ++dist) {
            const int right = prefer + dist;
            if (right < totalIcons && icons[static_cast<std::size_t>(right)]
                && icons[static_cast<std::size_t>(right)]->isFocusable())
                return right;
            const int left = prefer - dist;
            if (left >= 0 && icons[static_cast<std::size_t>(left)]
                && icons[static_cast<std::size_t>(left)]->isFocusable())
                return left;
        }
        return -1;
    };

    // Predictable half-page landmarks: page start, page mid, … last title.
    // Shorter hops than a full page, and always landing on the same spots.
    std::vector<int> landmarks;
    landmarks.reserve(static_cast<std::size_t>(
        (totalIcons + perPage - 1) / perPage * 2 + 1));
    const int totalPages = std::max(1, (totalIcons + perPage - 1) / perPage);
    for (int page = 0; page < totalPages; ++page) {
        const int pageStart = page * perPage;
        const int pageEnd = std::min(totalIcons, pageStart + perPage);
        if (pageStart >= pageEnd)
            break;
        const int start = nearestFocusable(pageStart);
        if (start >= 0
            && (landmarks.empty() || landmarks.back() != start))
            landmarks.push_back(start);
        const int midPrefer = std::min(pageStart + perPage / 2, pageEnd - 1);
        const int mid = nearestFocusable(midPrefer);
        if (mid >= 0 && mid != start
            && (landmarks.empty() || landmarks.back() != mid))
            landmarks.push_back(mid);
    }
    const int last = nearestFocusable(totalIcons - 1);
    if (last >= 0
        && (landmarks.empty() || landmarks.back() != last))
        landmarks.push_back(last);
    if (landmarks.empty())
        return false;

    int best = -1;
    if (dir < 0) {
        for (int i = static_cast<int>(landmarks.size()) - 1; i >= 0; --i) {
            if (landmarks[static_cast<std::size_t>(i)] < focus) {
                best = landmarks[static_cast<std::size_t>(i)];
                break;
            }
        }
    } else {
        for (int landmark : landmarks) {
            if (landmark > focus) {
                best = landmark;
                break;
            }
        }
    }
    if (best < 0 || best == focus)
        return false;

    // Slightly slower than D-pad steps so the half-page glide reads clearly.
    constexpr float kTriggerScrollDuration = 0.48f;
    if (!m_grid->focusGlobalIndex(best, false, kTriggerScrollDuration))
        return false;
    if (auto* focused = m_grid->focusManager().current())
        focusManager().setFocus(focused);

    m_iconStreamer.onPageChanged(best, 1, app().gpu(), app().renderer(),
                                 m_grid->allIcons());
    m_audio.playSfx(Sfx::PageChange);
    kickPageArrow(dir);
    updateCursor();
    syncSteamGridDbLogoArea();
    showFocusedSteamGridDbArtwork(false);
    return true;
}

bool WiiUMenuApp::snapGridRowEdge(int dir) {
    if (!m_grid || dir == 0 || m_appLayoutMode == AppLayoutMode::DynamicLine)
        return false;
    const int cols = std::max(1, m_grid->columns());
    const int perPage = std::max(1, m_grid->iconsPerPage());
    const int page = m_grid->currentPage();
    const int focus = m_grid->focusedGlobalIndex();
    if (focus < 0)
        return false;

    const auto& icons = m_grid->allIcons();
    const int totalIcons = static_cast<int>(icons.size());
    if (totalIcons <= 0)
        return false;

    const int local = focus - page * perPage;
    const int row = std::clamp(local / cols, 0, std::max(0, m_grid->rowsPerPage() - 1));
    const int rowStart = page * perPage + row * cols;
    const int rowEnd = std::min(totalIcons - 1, rowStart + cols - 1);

    auto nearestFocusableInRow = [&](int prefer, int lo, int hi) -> int {
        prefer = std::clamp(prefer, lo, hi);
        if (prefer >= 0 && prefer < totalIcons
            && icons[static_cast<std::size_t>(prefer)]
            && icons[static_cast<std::size_t>(prefer)]->isFocusable())
            return prefer;
        for (int dist = 1; dist <= (hi - lo); ++dist) {
            const int right = prefer + dist;
            if (right <= hi && right < totalIcons
                && icons[static_cast<std::size_t>(right)]
                && icons[static_cast<std::size_t>(right)]->isFocusable())
                return right;
            const int left = prefer - dist;
            if (left >= lo
                && icons[static_cast<std::size_t>(left)]
                && icons[static_cast<std::size_t>(left)]->isFocusable())
                return left;
        }
        return -1;
    };

    const int target = (dir < 0)
        ? nearestFocusableInRow(rowStart, rowStart, rowEnd)
        : nearestFocusableInRow(rowEnd, rowStart, rowEnd);
    if (target < 0 || target == focus)
        return false;

    if (!m_grid->focusGlobalIndex(target, true))
        return false;
    if (auto* focused = m_grid->focusManager().current())
        focusManager().setFocus(focused);
    if (m_editMode)
        m_editTargetIndex = target;

    m_iconStreamer.onPageChanged(page, perPage, app().gpu(), app().renderer(),
                                 m_grid->allIcons());
    m_audio.playSfx(Sfx::PageChange);
    kickPageArrow(dir);
    updateCursor();
    return true;
}

bool WiiUMenuApp::flipPage(int dir) {
    if (!m_grid || m_grid->isTransitioning())
        return false;
    if (m_layoutTransition.kind != LayoutTransitionKind::Idle)
        return false;
    if (m_appLayoutMode == AppLayoutMode::DynamicLine)
        return flipDynamicLinePage(dir);

    const int p = m_grid->currentPage() + dir;
    if (p < 0 || p >= m_grid->totalPages()) {
        // Already on first/last page: ZL → row start, ZR → row end.
        return snapGridRowEdge(dir);
    }
    if (m_editMode && m_editTargetIndex >= 0) {
        const int perPage = std::max(1, m_grid->iconsPerPage());
        m_editTargetIndex = p * perPage + (m_editTargetIndex % perPage);
        if (m_editTargetIndex >= m_model.count())
            m_editTargetIndex = std::max(0, m_model.count() - 1);
    }
    m_grid->startPageTransition(p);
    m_audio.playSfx(Sfx::PageChange);
    kickPageArrow(dir);
    return true;
}

void WiiUMenuApp::renderPageArrows(nxui::Renderer& ren) {
    // Match hint-bar glyph size; default chevron uses soft textPrimary tint.
    constexpr float kGlyphScale = kHintIconScale;

    auto drawArrow = [&](bool left, const nxui::Texture& tex,
                         const PageArrowAnim& anim, const std::string& glyph,
                         bool plus) {
        // Hard gate: never paint chevrons when the option is off (add-page + ok).
        if (!plus && !m_config.showPageArrows)
            return;
        if (anim.show <= 0.002f || (!plus && !tex.valid()))
            return;

        const float e = anim.show * anim.show * (3.f - 2.f * anim.show);
        const float bump = anim.press * anim.press;
        const nxui::Rect base = pageArrowRect(left);
        const float outward = (left ? -1.f : 1.f) * ((1.f - e) * 16.f + bump * 9.f);
        const float grow = plus ? 0.10f * m_addPageHold : 0.f;
        const float scale = (0.86f + 0.14f * e) * (1.f + 0.18f * bump + grow);

        const float cx = base.x + base.width * 0.5f + outward;
        const float cy = base.y + base.height * 0.5f;
        const float w = base.width * scale;
        const float h = base.height * scale;

        if (plus) {
            const float ring = std::min(w, h) * 0.40f;
            ren.drawCircle({cx, cy + 2.f}, ring,
                           nxui::Color(0.02f, 0.04f, 0.06f, 0.32f * e), 28);
            ren.drawCircle({cx, cy}, ring,
                           m_theme.panelBase.withAlpha(0.88f * e), 28);
            ren.drawCircle({cx, cy}, ring - 1.6f,
                           m_theme.panelHighlight.withAlpha(0.10f * e), 28);

            const float bar = ring * 0.92f;
            const float thick = std::max(2.f, ring * 0.17f);
            const nxui::Color ink = m_theme.textPrimary.withAlpha(0.92f * e);
            ren.drawRoundedRect({cx - bar * 0.5f, cy - thick * 0.5f, bar, thick},
                                ink, thick * 0.5f);
            ren.drawRoundedRect({cx - thick * 0.5f, cy - bar * 0.5f, thick, bar},
                                ink, thick * 0.5f);

            if (m_addPageHold > 0.002f) {
                constexpr int kSegments = 44;
                const float rr = ring + 3.5f;
                const int lit = std::max(1, (int)std::ceil(kSegments * m_addPageHold));
                const nxui::Color arc = m_theme.cursorNormal.withAlpha(0.95f * e);
                for (int i = 0; i < lit; ++i) {
                    const float a0 = -1.5707963f + 6.2831853f * (float)i / kSegments;
                    const float a1 = -1.5707963f + 6.2831853f * (float)(i + 1) / kSegments;
                    ren.drawLine({cx + std::cos(a0) * rr, cy + std::sin(a0) * rr},
                                 {cx + std::cos(a1) * rr, cy + std::sin(a1) * rr},
                                 arc, 3.f);
                }
            }
        } else {
            ren.drawTexture(&tex, {cx - w * 0.5f, cy - h * 0.5f, w, h},
                            m_theme.textPrimary.withAlpha(0.70f * e));
        }

        const nxui::Vec2 gs = m_fontIcons.measure(glyph);
        ren.drawText(glyph, {cx - gs.x * kGlyphScale * 0.5f, cy + h * 0.5f + 6.f},
                     &m_fontIcons, m_theme.textPrimary.withAlpha(0.9f * e), kGlyphScale);
    };

    drawArrow(true, m_arrowTexLeft, m_arrowAnimLeft, buttonGlyph(nxui::Button::ZL), false);
    drawArrow(false, m_arrowTexRight, m_arrowAnimRight, buttonGlyph(nxui::Button::ZR),
              m_addPageMode);
}

void WiiUMenuApp::renderDeletePageButton(nxui::Renderer& ren) {
    if (m_deletePageShow <= 0.002f)
        return;
    if ((m_dialog && m_dialog->isActive()) ||
        (m_progressDialog && m_progressDialog->isActive()) ||
        (m_contextMenu && m_contextMenu->isActive()) ||
        (m_textEntry && m_textEntry->isActive()) ||
        (m_userSelect && m_userSelect->isActive()) ||
        (m_settings && m_settings->isActive()) ||
        (m_themeShop && m_themeShop->isActive()) ||
        (m_gameOptions && m_gameOptions->isActive()) ||
        (m_folderOptions && m_folderOptions->isActive()) ||
        (m_quickSettings && m_quickSettings->isActive()) ||
        (m_steamGridDbPicker && m_steamGridDbPicker->isActive()) ||
        (m_profileCarousel && m_profileCarousel->isActive()))
        return;

    const float e = m_deletePageShow * m_deletePageShow * (3.f - 2.f * m_deletePageShow);
    const nxui::Rect base = deletePageButtonRect();
    const float grow = 0.10f * m_deletePageHold;
    const float scale = 1.f + grow;
    const float cx = base.x + base.width * 0.5f;
    const float cy = base.y + base.height * 0.5f;
    const float ring = std::min(base.width, base.height) * 0.42f * scale;

    ren.drawCircle({cx, cy + 2.f}, ring,
                   nxui::Color(0.02f, 0.04f, 0.06f, 0.32f * e), 28);
    ren.drawCircle({cx, cy}, ring,
                   m_theme.panelBase.withAlpha(0.88f * e), 28);
    ren.drawCircle({cx, cy}, ring - 1.6f,
                   m_theme.panelHighlight.withAlpha(0.10f * e), 28);

    const float bar = ring * 0.92f;
    const float thick = std::max(2.f, ring * 0.17f);
    const nxui::Color ink = m_theme.textPrimary.withAlpha(0.92f * e);
    ren.drawRoundedRect({cx - bar * 0.5f, cy - thick * 0.5f, bar, thick},
                        ink, thick * 0.5f);

    if (m_deletePageHold > 0.002f) {
        constexpr int kSegments = 44;
        const float rr = ring + 3.5f;
        const int lit = std::max(1, (int)std::ceil(kSegments * m_deletePageHold));
        const nxui::Color arc = m_theme.cursorNormal.withAlpha(0.95f * e);
        for (int i = 0; i < lit; ++i) {
            const float a0 = -1.5707963f + 6.2831853f * (float)i / kSegments;
            const float a1 = -1.5707963f + 6.2831853f * (float)(i + 1) / kSegments;
            ren.drawLine({cx + std::cos(a0) * rr, cy + std::sin(a0) * rr},
                         {cx + std::cos(a1) * rr, cy + std::sin(a1) * rr},
                         arc, 3.f);
        }
    }

    // Match the on-screen −: Minus glyph sits under the circle (hold to delete).
    constexpr float kGlyphScale = 0.70f;
    const std::string glyph = buttonGlyph(nxui::Button::Minus);
    const nxui::Vec2 gs = m_fontIcons.measure(glyph);
    ren.drawText(glyph, {cx - gs.x * kGlyphScale * 0.5f, cy + ring + 6.f},
                 &m_fontIcons, m_theme.textPrimary.withAlpha(0.9f * e), kGlyphScale);
}

void WiiUMenuApp::onRender(nxui::Renderer& ren) {
    g_uiStage.store("render");
    if (m_profFrames < 5) {
        // The widget tree is drawn before this: its time is since the update.
        DebugLog::log("[startup] frame=%d widget tree render %lums (new text since last: %u strings, %lums, of it drawing letters %lums)",
                      m_profFrames,
                      static_cast<unsigned long>(
                          armTicksToNs(armGetSystemTick() - m_profUpdateEndTick) / 1'000'000ULL),
                      nxui::Font::s_renderCount - m_profTextCount,
                      static_cast<unsigned long>((nxui::Font::s_renderMicros - m_profTextMicros) / 1000ULL),
                      static_cast<unsigned long>((nxui::Font::s_ttfMicros - m_profTtfMicros) / 1000ULL));
        m_profTtfMicros = nxui::Font::s_ttfMicros;
        m_profTextCount = nxui::Font::s_renderCount;
        m_profTextMicros = nxui::Font::s_renderMicros;
        ++m_profFrames;
        if (m_profFrames == 5 && m_fastReturnRequested)
            saveStartupGlyphs();
    }
    if (m_folderCaptureRequested) {
        if (ren.gpu().offscreenReady()) {
            // Cache one complete HOME frame, then use the fork's compact,
            // overlapping blur kernel. Keeping the sample spread below 2.5
            // avoids the visible square lattice produced by wide taps.
            ren.captureToOffscreen(false);
            ren.applyBlur(4.f, 2);
            ren.copyOffscreen(0, 2);
        }
        m_folderCaptureRequested = false;
        m_folderCaptureReady = true;
    }
    // Same layer the snapshot was taken at (under arrows / hints).
    if (m_folderBackdrop) m_folderBackdrop->renderOnTop(ren);
    if (m_fastReturnStartupTick != 0) {
        const auto elapsedMs = static_cast<unsigned long>(
            armTicksToNs(armGetSystemTick() - m_fastReturnStartupTick) / 1'000'000ULL);
        DebugLog::log("[first-frame] fast HOME return rendered in %lums", elapsedMs);
        m_fastReturnStartupTick = 0;
    }
    if (m_returnFadeTimer > 0.f) {
        float alpha = m_returnFadeTimer / kReturnFadeInDur;
        ren.drawRect({0, 0, 1280, 720}, nxui::Color(0, 0, 0, alpha));
    }
    if (m_nativeLeaveT >= 0.f)
        ren.drawRect({0, 0, 1280, 720},
                     nxui::Color(0, 0, 0, nxui::Easing::inOutQuad(m_nativeLeaveT)));
    if (m_tutorialStartupFadeTimer > 0.f &&
        (m_tutorialStartupFadeDeadlineTick == 0 ||
         armGetSystemTick() < m_tutorialStartupFadeDeadlineTick)) {
        float t = std::clamp(m_tutorialStartupFadeTimer / kTutorialStartupFadeDur, 0.f, 1.f);
        float alpha = nxui::Easing::outCubic(t);
        ren.drawRect({0, 0, 1280, 720}, nxui::Color(1.f, 1.f, 1.f, alpha));
    } else if (m_tutorialStartupFadeTimer > 0.f) {
        m_tutorialStartupFadeTimer = 0.f;
        m_tutorialStartupFadeDeadlineTick = 0;
    }

    if (m_touchHitIndex >= 0 && !m_touchOnFocused && app().input().isTouching()) {
        auto icons = m_grid->pageIcons();
        if (m_touchHitIndex < (int)icons.size()) {
            nxui::Rect r = icons[m_touchHitIndex]->focusRect();
            float cr = icons[m_touchHitIndex]->cornerRadius();
            ren.drawRoundedRect(r, nxui::Color(1.f, 1.f, 1.f, 0.18f), cr);
        }
    }

    syncPageIndicator();

    if (m_themeRenderDebugFrames > 0) {
        nxui::Widget* focus = focusManager().current();
        nxui::Widget* focusParent = focus ? focus->parent() : nullptr;
        std::vector<GlossyIcon*> pageIcons = m_grid ? m_grid->pageIcons() : std::vector<GlossyIcon*>();
        GlossyIcon* firstPageIcon = pageIcons.empty() ? nullptr : pageIcons.front();
        const nxui::Texture* firstTexture = firstPageIcon ? firstPageIcon->texture() : nullptr;

        DebugLog::log("[theme-render] preset=%s focus=%s parent=%s rootChildren=%zu contentChildren=%zu overlayChildren=%zu grid(all=%zu page=%zu vis=%d op=%.2f firstTex=%d firstIconVis=%d firstIconOp=%.2f) settings(active=%d vis=%d op=%.2f) themeshop(active=%d vis=%d op=%.2f)",
                      m_activePresetName.c_str(),
                      safeTag(focus),
                      safeTag(focusParent),
                      rootBox().children().size(),
                      m_contentLayer ? m_contentLayer->children().size() : 0,
                      m_overlayLayer ? m_overlayLayer->children().size() : 0,
                      m_grid ? m_grid->allIcons().size() : 0,
                      pageIcons.size(),
                      m_grid && m_grid->isVisible() ? 1 : 0,
                      m_grid ? m_grid->opacity() : 0.f,
                      (firstTexture && firstTexture->valid()) ? 1 : 0,
                      (firstPageIcon && firstPageIcon->isVisible()) ? 1 : 0,
                      firstPageIcon ? firstPageIcon->opacity() : 0.f,
                      (m_settings && m_settings->isActive()) ? 1 : 0,
                      (m_settings && m_settings->isVisible()) ? 1 : 0,
                      m_settings ? m_settings->opacity() : 0.f,
                      (m_themeShop && m_themeShop->isActive()) ? 1 : 0,
                      (m_themeShop && m_themeShop->isVisible()) ? 1 : 0,
                      m_themeShop ? m_themeShop->opacity() : 0.f);
        --m_themeRenderDebugFrames;
    }

    // Final topmost pass for move-mode ghost.
    if (m_editMode && m_editGhostIcon) {
        const nxui::Rect gr = m_editGhostIcon->rect();
        ren.drawRoundedRect({gr.x + 2.f, gr.y + 12.f, gr.width, gr.height},
                            nxui::Color(0.02f, 0.04f, 0.06f, 0.32f),
                            m_editGhostIcon->cornerRadius() + 2.f);
        m_editGhostIcon->render(ren);
    }

    if (!m_lockViewActive) {
        renderPageArrows(ren);
        renderDeletePageButton(ren);
        if (m_config.actionHintStyle == "panel")
            renderActionHintPanel(ren);
        else
            renderActionHintBar(ren);
    }

    // Leave splash last (under debug only) so bottom-right action hints /
    // arrows do not pop on top of the frosted cover before the crossfade.
    if (leaveSplashActive() && m_leaveSplashTex.valid()) {
        const float alpha = (m_leaveSplashPhase == LeaveSplashPhase::Hold)
            ? 1.f
            : m_leaveSplashFade;
        // 1:1 with the live grid under it (the reveal already settled at 1.0).
        // FB-captured splash — map into the current layout so portrait stays tall.
        ren.drawTextureFramebufferCover(&m_leaveSplashTex,
                                        nxui::Color::white().withAlpha(alpha),
                                        1.f);
    }
    renderLockScreen(ren);

#ifdef SWITCHU_DEBUG_UI
    if (m_debugOverlay) {
        m_debugOverlay->render(ren, app().input(), m_showDebugOverlay);
    }
#endif
}
