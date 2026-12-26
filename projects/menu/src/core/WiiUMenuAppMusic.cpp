// Music sources: songs on the SD card (AudioManager) or Spotify through the
// Switify background service. Quick Settings (L), the "Now playing" widget
// and HOME's own BGM all go through these functions so that exactly one
// source plays at a time.
#include <netdb.h>
#include <sys/socket.h>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#include <cerrno>
#include "WiiUMenuApp.hpp"
#include "widgets/GlossyIcon.hpp"
#include "CoverColor.hpp"
#include "DebugLog.hpp"
#ifdef SWITCHU_MENU
#include "smi_commands.hpp"
#include "themeshop/ThemeHttp.hpp"
#endif

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <nxui/core/I18n.hpp>
#include <nxui/core/ImageDecode.hpp>
#include <nxui/third_party/stb/stb_image.h>

namespace sw = switchu::switify;

namespace {

// "2/8" from a page's range ("Songs 26-50 of 200", "31-60 / 200+"); "3/3+"
// when more are still to come. ponytail: the services' page sizes, fixed
// (YouTube 30, Switify 25); a total they do not say counts what is loaded.
std::string musicPageLabel(const std::string& range, int pageSize) {
    int n[3] = {};
    int count = 0;
    for (std::size_t i = 0; i < range.size() && count < 3; ++i) {
        if (range[i] < '0' || range[i] > '9') continue;
        int value = 0;
        for (; i < range.size() && range[i] >= '0' && range[i] <= '9'; ++i)
            value = value * 10 + (range[i] - '0');
        n[count++] = value;
    }
    if (count < 2 || n[0] < 1) return {};
    const int known = count == 3 ? n[2] : n[1];
    const int page = (n[0] - 1) / pageSize + 1;
    const int pages = std::max(page, (known + pageSize - 1) / pageSize);
    return std::to_string(page) + "/" + std::to_string(pages) +
           (range.find('+') != std::string::npos ? "+" : "");
}

constexpr float kMusicLinkPeriod = 0.25f;

// A name looked up and a connection opened, 3 s at most: what Spotify and
// YouTube need, not just what nifm reports.
bool networkGetsThrough() {
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* found = nullptr;
    if (getaddrinfo("apresolve.spotify.com", "443", &hints, &found) != 0 || !found)
        return false;
    bool ok = false;
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd >= 0) {
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
        if (connect(fd, found->ai_addr, found->ai_addrlen) == 0) {
            ok = true;
        } else if (errno == EINPROGRESS) {
            pollfd p{fd, POLLOUT, 0};
            int err = 0;
            socklen_t len = sizeof(err);
            ok = poll(&p, 1, 3000) == 1 && getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) == 0 && err == 0;
        }
        close(fd);
    }
    freeaddrinfo(found);
    return ok;
}
constexpr auto kPendingVolumeHold = std::chrono::milliseconds(1500);

enum SpotifyRootRow { RootQueue, RootPlaylist, RootLibrary, RootHome, RootSearch, RootCount };
// YouTube Music has no library or current playlist: its queue, top hits, search.
enum YouTubeRootRow { YtRootQueue, YtRootPlaylists, YtRootHome, YtRootSearch, YtRootSearchPlaylists };

std::string switifyStatusText(const sw::NowPlaying& now, bool youtube = false) {
    auto& i18n = nxui::I18n::instance();
    if (youtube && now.state != sw::ServiceState::Ready) {
        if (now.state == sw::ServiceState::NotInstalled)
            return i18n.tr("ytmusic.not_installed", "YouTube Music is not installed");
        if (now.state == sw::ServiceState::NotRunning)
            return i18n.tr("ytmusic.not_running", "YouTube Music is not running");
        return i18n.tr("ytmusic.starting", "Starting YouTube Music...");
    }
    switch (now.state) {
        case sw::ServiceState::NotInstalled:
            return i18n.tr("switify.not_installed", "Switify is not installed");
        case sw::ServiceState::NotRunning:
            return i18n.tr("switify.not_running", "Switify is not running");
        case sw::ServiceState::Starting:
            return i18n.tr("switify.starting", "Starting Switify...");
        case sw::ServiceState::WaitingForCredentials:
            return i18n.tr("switify.sign_in", "Sign in with the Switify app");
        case sw::ServiceState::Connecting:
            return i18n.tr("switify.connecting", "Connecting...");
        case sw::ServiceState::Ready:
            break;
    }
    return now.hasTrack ? std::string() : i18n.tr("switify.nothing", "Nothing playing");
}

// Spotify keeps the song's sound to itself: say so, or it just looks broken.
bool refusedNow(const sw::NowPlaying& now) { return now.refused && now.playing; }

std::string refusedText() {
    return nxui::I18n::instance().tr("switify.refused", "Spotify won't send the sound. Trying again...");
}

std::string songLine(const sw::NowPlaying& now) {
    if (refusedNow(now)) return now.title + " \u00B7 " + refusedText();
    return now.artist.empty() ? now.title : now.artist + " - " + now.title;
}

std::string clockText(float seconds) {
    const int total = std::max(0, static_cast<int>(seconds));
    const int rest = total % 60;
    return std::to_string(total / 60) + (rest < 10 ? ":0" : ":") + std::to_string(rest);
}

// "1:23 / 4:50" and how far along, for the 2x2 widget.
template <class View>
void setProgress(View& view, float position, float duration) {
    if (duration <= 0.f) return;
    view.progress = std::clamp(position / duration, 0.f, 1.f);
    view.time = clockText(position) + " / " + clockText(duration);
}

} // namespace

// SD writes take 30 to 70 ms: never on the frame that asked. Settings and
// layout go out from a worker, one write at a time; what changes meanwhile is
// written once, afterwards, as it is then.
void WiiUMenuApp::queueConfigSave() { m_configSaveWanted = true; }

void WiiUMenuApp::pumpSaves() {
    if (!m_configSaveWanted && !m_layoutSaveWanted && m_pinTexts.empty()) return;
    if (m_saveFuture.valid()) {
        if (m_saveFuture.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        try { m_saveFuture.get(); } catch (...) {}
    }
    m_saveFuture = m_threadPool.submit(takeSaves(), true);
}

// What is waiting to be written, as a task holding its own copy.
std::function<void()> WiiUMenuApp::takeSaves() {
    std::shared_ptr<const AppConfig> config;
    if (std::exchange(m_configSaveWanted, false)) config = std::make_shared<const AppConfig>(m_config);
    std::function<void()> layout;
    if (std::exchange(m_layoutSaveWanted, false)) layout = menuLayoutWriter();
    return [config, layout, pins = std::exchange(m_pinTexts, {})]() {
        if (config && !config->save()) DebugLog::log("[config] save failed");
        if (layout) layout();
        for (const auto& [path, text] : pins) {
            std::error_code error;
            std::filesystem::create_directories(std::filesystem::path(path).parent_path(), error);
            std::ofstream(path, std::ios::trunc) << text;
        }
    };
}

// Leaving or powering off: everything on the card before going on.
void WiiUMenuApp::flushSaves() {
    if (m_saveFuture.valid()) {
        m_saveFuture.wait();
        try { m_saveFuture.get(); } catch (...) {}
    }
    if (m_layoutDirty) saveMenuLayout();
    if (m_configSaveWanted || m_layoutSaveWanted || !m_pinTexts.empty()) takeSaves()();
}

void WiiUMenuApp::pauseLocalForSpotify() {
    if (!m_audio.isPlaying()) return;
    m_audio.pause();
    m_config.musicEnabled = false;
    persistMusicPlaybackState(false);
    queueConfigSave();
}

void WiiUMenuApp::pauseSpotifyForLocal() {
    for (sw::Client* client : {&m_switify, &m_youtube})
        if (client->status().playing)
            client->send(sw::IpcCommand::Pause);
}

void WiiUMenuApp::setMusicSource(int source) {
    source = std::clamp(source, 0, 2);
    if (m_config.musicSource == source) return;
    // One source at a time: the one that played stops.
    if (remoteSource()) {
        if (remote().status().playing) remote().send(sw::IpcCommand::Pause);
    } else {
        pauseLocalForSpotify();
    }
    m_config.musicSource = source;
    queueConfigSave();
    m_spotifyBrowseRoot = true;
    static constexpr const char* kNames[] = {"local", "spotify", "youtube"};
    DebugLog::log("[music] source=%s", kNames[source]);
    m_accessibility.announce(musicSourceName(source));
    // Our own module: no account to set up, so it starts as soon as chosen and
    // its pages are there when the list opens.
    if (youtubeSource() && m_youtube.status().state == sw::ServiceState::NotRunning)
        m_youtube.launchService();
    m_musicLinkPollIn = 0.f;
}

std::string WiiUMenuApp::musicSourceName(int source) {
    auto& i18n = nxui::I18n::instance();
    if (source == 1) return i18n.tr("quicksettings.source_spotify", "Spotify");
    if (source == 2) return i18n.tr("quicksettings.source_youtube_full", "YouTube Music");
    return i18n.tr("quicksettings.source_local", "Songs");
}

void WiiUMenuApp::requestSwitifyPlayback() {
    const auto now = remote().status();
    auto& i18n = nxui::I18n::instance();
    auto showInfo = [this](const std::string& title, const std::string& text) {
        if (!m_dialog) return;
        m_dialogReturnFocus = focusManager().current();
        m_dialog->show(title, text,
            {{nxui::I18n::instance().tr("button.ok", "OK"), []() {}, true}});
        focusManager().setFocus(m_dialog.get());
    };
    if (youtubeSource()) {
        switch (now.state) {
            case sw::ServiceState::NotInstalled:
                showInfo(i18n.tr("ytmusic.not_installed", "YouTube Music is not installed"),
                    i18n.tr("ytmusic.not_installed_desc",
                        "Copy SwitchU's YouTube Music module (atmosphere/contents/420000000059544D) to the SD card and restart."));
                return;
            case sw::ServiceState::NotRunning:
                m_youtube.launchService();
                m_musicLinkPollIn = 0.f;
                return;
            case sw::ServiceState::Ready:
                if (!now.playing) pauseLocalForSpotify();
                m_youtube.send(sw::IpcCommand::PlayPause);
                return;
            default:
                return;
        }
    }
    switch (now.state) {
        case sw::ServiceState::NotInstalled:
            showInfo(i18n.tr("switify.not_installed", "Switify is not installed"),
                i18n.tr("switify.not_installed_desc",
                    "Install the Switify overlay and its background service to play Spotify here."));
            return;
        case sw::ServiceState::WaitingForCredentials:
            showInfo(i18n.tr("switify.sign_in", "Sign in with the Switify app"),
                i18n.tr("switify.sign_in_desc",
                    "Open the Switify app once and sign in to Spotify. The background service reuses that session."));
            return;
        case sw::ServiceState::NotRunning:
            if (!m_dialog) return;
            m_dialogReturnFocus = focusManager().current();
            m_dialog->show(i18n.tr("switify.start_title", "Start Switify?"),
                i18n.tr("switify.start_desc",
                    "Switify's background service will start and keep playing Spotify while you play. You can stop it from the Switify overlay."),
                {{i18n.tr("button.cancel", "Cancel"), []() {}, true},
                 {i18n.tr("switify.start", "Start"), [this]() {
                     m_switify.launchService();
                     m_musicLinkPollIn = 0.f;
                     m_switifyAutoPlay = true;
                     m_switifyAutoPlayElapsed = 0.f;
                     m_switifyAutoPlayRetry = 0.f;
                 }, true}}, 1, {});
            focusManager().setFocus(m_dialog.get());
            return;
        case sw::ServiceState::Starting:
        case sw::ServiceState::Connecting:
            return;
        case sw::ServiceState::Ready:
            if (!now.playing) pauseLocalForSpotify();
            m_switify.send(sw::IpcCommand::PlayPause);
            return;
    }
}

void WiiUMenuApp::toggleActiveMusic() {
    if (remoteSource()) {
        requestSwitifyPlayback();
        return;
    }
    m_audio.togglePlayPause();
    if (m_audio.isPlaying()) pauseSpotifyForLocal();
    m_config.musicEnabled = m_audio.isPlaying();
    persistMusicPlaybackState(false);
    queueConfigSave();
}

void WiiUMenuApp::stepActiveMusic(bool next) {
    DebugLog::log("[music] step %s source=%d lock=%d", next ? "next" : "previous",
                  m_config.musicSource, m_lockScreenActive ? 1 : 0);
    m_musicChangeAge = 0.f; // the change shows at the press, before the new song reports
    // Spotify reports the new song a second later and plays the old one till
    // then: the record stays in until it does (or it was heard as loaded).
    m_musicAwaitTrack = remoteSource();
    if (remoteSource()) {
        if (remote().status().controllable())
            remote().send(next ? sw::IpcCommand::Next : sw::IpcCommand::Previous);
        return;
    }
    if (next) m_audio.nextTrack(); else m_audio.prevTrack();
    pauseSpotifyForLocal();
    persistMusicPlaybackState(false);
    m_config.musicEnabled = true;
    queueConfigSave();
}

// Of what plays now: with a streaming source, its own.
void WiiUMenuApp::setMusicVolume(float volume) {
    if (remoteSource()) {
        setSpotifyVolume(volume);
        return;
    }
    m_config.musicVolume = volume;
    m_audio.setVolume(volume);
}

float WiiUMenuApp::musicVolume() {
    if (!remoteSource()) return m_audio.volume();
    if (m_spotifyPendingVolume >= 0.f &&
        std::chrono::steady_clock::now() - m_spotifyPendingVolumeAt < kPendingVolumeHold)
        return m_spotifyPendingVolume;
    const auto now = remote().nowPlaying();
    return now.controllable() ? static_cast<float>(now.volumePermille) / 1000.f : m_config.musicVolume;
}

void WiiUMenuApp::setSpotifyVolume(float volume) {
    volume = std::clamp(volume, 0.f, 1.f);
    m_spotifyPendingVolume = volume;
    m_spotifyPendingVolumeAt = std::chrono::steady_clock::now();
    remote().send(sw::IpcCommand::SetVolume,
                  static_cast<std::uint32_t>(volume * 1000.f + 0.5f));
}

QuickSettingsOverlay::MusicUiState WiiUMenuApp::spotifyMusicState() {
    auto& i18n = nxui::I18n::instance();
    const bool youtube = youtubeSource();
    const auto now = remote().nowPlaying();
    QuickSettingsOverlay::MusicUiState state;
    state.spotify = true;
    state.source = m_config.musicSource;
    state.currentIndex = -1;
    if (now.controllable() && now.hasTrack)
        state.nowPlaying = songLine(now);
    else if (now.state == sw::ServiceState::NotRunning)
        state.nowPlaying = switifyStatusText(now, youtube) + " · "
            + i18n.tr("switify.press_play", "Press Play to start it");
    else
        state.nowPlaying = switifyStatusText(now, youtube);
    state.playing = now.playing;
    state.shuffle = now.shuffle;
    state.repeat = static_cast<MusicRepeatMode>(now.repeat);
    state.positionSeconds = static_cast<float>(now.positionMs) / 1000.f;
    state.durationSeconds = now.canSeek || now.durationMs > 0
        ? static_cast<float>(now.durationMs) / 1000.f : 0.f;
    state.volume = musicVolume();
    if (const auto cover = remote().cover())
        state.coverKey = cover->key;
    state.playlistHeader = musicSourceName(state.source);
    if (!now.controllable()) {
        state.listStatus = switifyStatusText(now, youtube);
        if (now.state == sw::ServiceState::NotRunning)
            state.listStatus += " \u00B7 " + i18n.tr("switify.start", "Start");
        return state;
    }

    auto addRow = [&state](std::string title, std::string key) {
        state.playlistTitles.push_back(std::move(title));
        state.playlistOrderKeys.push_back(std::move(key));
    };
    if (m_spotifyBrowseRoot) {
        state.focusRow = std::exchange(m_musicFocusRow, -1);
        m_musicOpenedRows.clear(); // its menu: nothing below it is open
    }
    if (m_spotifyBrowseRoot && youtube) {
        addRow(i18n.tr("switify.queue", "Queue"), "root:queue");
        addRow(i18n.tr("ytmusic.playlists", "Playlists"), "root:playlists");
        addRow(i18n.tr("ytmusic.top_hits", "Top hits"), "root:home");
        addRow(i18n.tr("switify.search", "Search..."), "root:search");
        addRow(i18n.tr("ytmusic.search_playlists", "Search playlists..."), "root:search_playlists");
        return state;
    }
    if (m_spotifyBrowseRoot) {
        addRow(i18n.tr("switify.queue", "Queue"), "root:queue");
        addRow(i18n.tr("switify.current_playlist", "Current playlist"), "root:playlist");
        addRow(i18n.tr("switify.library", "Your Library"), "root:library");
        addRow(i18n.tr("switify.home", "Home"), "root:home");
        addRow(i18n.tr("switify.search", "Search..."), "root:search");
        return state;
    }

    state.canGoBack = true; // below its menu: B goes back, not out
    const auto page = remote().browsePage();
    if (page.state == sw::kBrowseIdle) {
        // Nothing requested yet (or the service restarted): back to the menu.
        m_spotifyBrowseRoot = true;
        return spotifyMusicState();
    }
    if (!page.title.empty()) state.playlistHeader = page.title;
    // YouTube's pages say what they are (subtitle): what Y does on them.
    // One thing per page: moving songs in the queue, saving a playlist found
    // (its rows only) or the open one (the page: no row glyph), editing yours.
    if (youtube && page.state == sw::kBrowseReady && !page.items.empty()) {
        if (m_youtube.queuePage()) {
            state.canMove = page.items.size() > 1;
        } else if (page.subtitle == "found") {
            state.rowAction = i18n.tr("ytmusic.save_playlist", "Save playlist");
            for (const auto& item : page.items)
                state.rowActionRows.push_back(item.kind == sw::kBrowseKindPlaylist);
        } else if (page.subtitle == "online" && page.generation != m_ytSavedPage) {
            state.rowAction = i18n.tr("ytmusic.save_playlist", "Save playlist");
        } else if (page.subtitle == "playlists") {
            state.rowAction = i18n.tr("ytmusic.edit", "Edit");
            state.rowActionRows.assign(page.items.size(), true);
        }
    }
    if (youtube && std::chrono::steady_clock::now() - m_ytSavedAt < std::chrono::seconds(2))
        state.playlistHeader = "\u2713 " + i18n.tr("ytmusic.saved", "Saved to Playlists");
    const std::string generation = std::to_string(page.generation);
    if (page.state == sw::kBrowseLoading) {
        addRow(i18n.tr("switify.loading", "Loading..."), "loading:" + generation);
    } else if (page.state == sw::kBrowseError) {
        m_musicFocusRow = -1;
        addRow(page.message.empty()
                   ? i18n.tr("switify.load_failed", "Could not load this page")
                   : page.message,
               "error:" + generation);
    } else {
        state.focusRow = std::exchange(m_musicFocusRow, -1);
        for (std::size_t i = 0; i < page.items.size(); ++i) {
            const auto& item = page.items[i];
            if (item.current) state.currentIndex = static_cast<int>(i);
            // Both services name their page links so (Switify: "Next Songs").
            if (!item.track && item.kind == sw::kBrowseKindSection) {
                if (item.name.rfind("Next ", 0) == 0) state.pageNext = static_cast<int>(i);
                if (item.name.rfind("Previous ", 0) == 0) state.pagePrev = static_cast<int>(i);
            }
            std::string title;
            if (item.track) {
                title = item.subtitle.empty() ? item.name : item.name + " - " + item.subtitle;
            } else {
                title = "▶ " + item.name;
                if (!item.detail.empty()) title += "  (" + item.detail + ")";
                else if (!item.subtitle.empty()) title += "  (" + item.subtitle + ")";
            }
            addRow(std::move(title), generation + ":" + std::to_string(i));
        }
        // Where in the list this page is: YouTube's title ends in it
        // ("Mix · 31-60 / 200+"), Spotify's subtitle is it ("Songs 26-50 of 200").
        if (state.pageNext >= 0 || state.pagePrev >= 0) {
            std::string range = page.subtitle;
            if (youtube) {
                const auto dot = state.playlistHeader.rfind(" \u00B7 ");
                range = dot == std::string::npos ? std::string() : state.playlistHeader.substr(dot);
                if (dot != std::string::npos) state.playlistHeader.resize(dot);
            }
            state.pageLabel = musicPageLabel(range, youtube ? 30 : 25);
        }
    }
    return state;
}

void WiiUMenuApp::activateSpotifyRow(int index) {
    if (!remote().status().controllable()) {
        requestSwitifyPlayback();
        return;
    }
    if (m_spotifyBrowseRoot) {
        const bool youtube = youtubeSource();
        const int search = youtube ? YtRootSearch : RootSearch;
        if (index == search || (youtube && index == YtRootSearchPlaylists)) {
            openMusicSearch(index != search);
            return;
        }
        static constexpr sw::IpcCommand kRootCommands[] = {
            sw::IpcCommand::BrowseQueue, sw::IpcCommand::BrowseCurrentPlaylist,
            sw::IpcCommand::BrowseLibrary, sw::IpcCommand::BrowseHome};
        static constexpr sw::IpcCommand kYouTubeRootCommands[] = {
            sw::IpcCommand::BrowseQueue, sw::IpcCommand::YtListPlaylists, sw::IpcCommand::BrowseHome};
        if (index < 0 || index >= search) return;
        m_spotifyBrowseRoot = false;
        m_musicOpenedRows.assign(1, index);
        remote().browse((youtube ? kYouTubeRootCommands : kRootCommands)[index]);
        return;
    }

    const auto page = remote().browsePage();
    if (page.state != sw::kBrowseReady || index < 0 ||
        index >= static_cast<int>(page.items.size()))
        return;
    const auto position = static_cast<std::uint32_t>(index);
    if (page.items[static_cast<std::size_t>(index)].track) {
        pauseLocalForSpotify();
        remote().browse(sw::IpcCommand::BrowsePlay, page.generation, position);
    } else {
        // A page link turns this page; anything else opens one below it.
        const auto& item = page.items[static_cast<std::size_t>(index)];
        if (item.kind != sw::kBrowseKindSection ||
            (item.name.rfind("Next ", 0) != 0 && item.name.rfind("Previous ", 0) != 0))
            m_musicOpenedRows.push_back(index);
        remote().browse(sw::IpcCommand::BrowseOpen, page.generation, position);
    }
}

void WiiUMenuApp::musicRowAction(int index) {
    if (!youtubeSource() || m_spotifyBrowseRoot || !m_dialog) return;
    const auto page = m_youtube.browsePage();
    if (page.state != sw::kBrowseReady || index < 0 || index >= static_cast<int>(page.items.size()))
        return;
    auto& i18n = nxui::I18n::instance();
    const auto& item = page.items[static_cast<std::size_t>(index)];
    const auto position = static_cast<std::uint32_t>(index);
    // Found (a playlist row) or open (any of its songs): to your Playlists.
    if ((page.subtitle == "online" && page.generation != m_ytSavedPage) ||
        (page.subtitle == "found" && item.kind == sw::kBrowseKindPlaylist)) {
        if (page.subtitle == "online") m_ytSavedPage = page.generation;
        m_youtube.send(sw::IpcCommand::YtFavoritePlaylist, position);
        m_ytSavedAt = std::chrono::steady_clock::now();
        m_audio.playSfx(Sfx::Activate);
        m_accessibility.announce(i18n.tr("ytmusic.saved", "Saved to Playlists"));
        return;
    }
    if (page.subtitle != "playlists" || item.kind != sw::kBrowseKindPlaylist) return;
    // One of yours: rename it or take it off (its file on the SD goes).
    const std::uint64_t generation = page.generation;
    m_dialogReturnFocus = focusManager().current();
    m_dialog->show(item.name, i18n.tr("ytmusic.edit_desc", "Rename this playlist or remove it from your playlists."),
        {{i18n.tr("button.cancel", "Cancel"), []() {}, true},
         {i18n.tr("ytmusic.remove", "Remove"), [this, generation, position]() {
              m_youtube.browse(sw::IpcCommand::YtDeletePlaylist, generation, position);
          }, true},
         {i18n.tr("ytmusic.rename", "Rename"), [this, generation, position, name = item.name]() {
              const std::string title = nxui::I18n::instance().tr("ytmusic.rename_title", "Rename playlist");
              requestTextEntry(title, title, name, 60, false, [this, generation, position, name](const std::string& to) {
                  if (to.empty()) return;
                  // A queue goes by its file, which changes with it: its pin follows.
                  const std::string queue(switube::kQueueKey);
                  m_ytRenames[queue + name] = queue + switube::playlists::fileName(to);
                  m_youtube.browse(sw::IpcCommand::YtRenamePlaylist, generation, position, to);
              });
          }, true}}, 2, {});
    focusManager().setFocus(m_dialog.get());
    m_audio.playSfx(Sfx::Activate);
}

void WiiUMenuApp::openMusicSearch(bool playlists) {
    auto& i18n = nxui::I18n::instance();
    if (!remoteSource()) {
        // Songs: no service to ask, the player's list narrows to the matches.
        const std::string title = i18n.tr("music.search_songs", "Search songs");
        requestTextEntry(title, title, {}, 100, false, [this](const std::string& query) {
            if (m_quickSettings && m_quickSettings->isPlayerMode())
                m_quickSettings->setPlayerFilter(query);
        });
        return;
    }
    const std::string title = youtubeSource()
        ? (playlists ? i18n.tr("ytmusic.search_playlists_title", "Search YouTube Music playlists")
                     : i18n.tr("ytmusic.search_title", "Search YouTube Music"))
        : i18n.tr("switify.search_title", "Search Spotify");
    // The keyboard answers later: by then the tab may lend another source.
    requestTextEntry(title, title, {}, 100, false, [this, playlists, source = m_config.musicSource](const std::string& query) {
        withMusicSource(source, [&]() {
            if (query.empty() || !remoteSource()) return;
            m_spotifyBrowseRoot = false;
            // Back from what it found: the menu, on the row that searched.
            m_musicOpenedRows.assign(1, !youtubeSource() ? RootSearch
                                        : playlists ? YtRootSearchPlaylists : YtRootSearch);
            remote().browse(playlists && youtubeSource() ? sw::IpcCommand::YtSearchPlaylists
                                                         : sw::IpcCommand::BrowseSearch, 0, 0, query);
        });
    });
}

void WiiUMenuApp::setMusicView(int source) {
    source = std::clamp(source, 0, 2);
    if (source == musicView()) return;
    m_musicView = source == m_config.musicSource ? -1 : source;
    m_spotifyBrowseRoot = true;
    m_musicFocusRow = -1;
    m_accessibility.announce(musicSourceName(source));
    // Our own module starts as soon as it is looked at, so its pages are there.
    if (source == 2 && m_youtube.status().state == sw::ServiceState::NotRunning)
        m_youtube.launchService();
    m_musicLinkPollIn = 0.f;
}

bool WiiUMenuApp::musicRowStartsSong(int source, int index) {
    if (source == 0) return true;
    if (m_spotifyBrowseRoot) return false; // its menu: pages
    const auto page = (source == 2 ? m_youtube : m_switify).browsePage();
    return page.state == sw::kBrowseReady && index >= 0
        && index < static_cast<int>(page.items.size())
        && page.items[static_cast<std::size_t>(index)].track;
}

void WiiUMenuApp::fillPlayingFields(QuickSettingsOverlay::MusicUiState& state) {
    state.playingSource = m_config.musicSource;
    if (!remoteSource()) {
        state.playing = m_audio.isPlaying();
        state.shuffle = m_audio.shuffle();
        state.repeat = m_audio.repeatMode();
        state.volume = m_audio.volume();
        state.positionSeconds = m_audio.positionSeconds();
        state.durationSeconds = m_audio.durationSeconds();
        state.nowPlaying = m_audio.currentDisplayTitle();
        // Its list is not the one shown: the key tells the cover it changed.
        state.coverKey = "local:" + std::to_string(m_audio.currentIndex());
        return;
    }
    const auto now = remote().nowPlaying();
    state.playing = now.playing;
    state.shuffle = now.shuffle;
    state.repeat = static_cast<MusicRepeatMode>(now.repeat);
    state.positionSeconds = static_cast<float>(now.positionMs) / 1000.f;
    state.durationSeconds = now.canSeek || now.durationMs > 0
        ? static_cast<float>(now.durationMs) / 1000.f : 0.f;
    if (now.controllable())
        state.volume = static_cast<float>(now.volumePermille) / 1000.f;
    if (now.controllable() && now.hasTrack)
        state.nowPlaying = songLine(now);
    const auto cover = remote().cover();
    state.coverKey = cover ? cover->key : std::string();
}

bool WiiUMenuApp::spotifyBrowseBack() {
    if (!remoteSource() || m_spotifyBrowseRoot) return false;
    const auto page = remote().browsePage();
    // Both keep the pages a page was opened from (depth): back is the one
    // before, on the row it was left from. Still loading: the menu, as before.
    if (page.state == sw::kBrowseLoading || page.depth == 0) {
        m_musicFocusRow = m_musicOpenedRows.empty() ? -1 : m_musicOpenedRows.front();
        m_spotifyBrowseRoot = true;
        return true;
    }
    if (!m_musicOpenedRows.empty()) {
        m_musicFocusRow = m_musicOpenedRows.back();
        m_musicOpenedRows.pop_back();
    }
    remote().browse(sw::IpcCommand::BrowseBack, page.generation);
    return true;
}

WiiUMenuApp::NowPlayingView WiiUMenuApp::currentNowPlayingView() const {
    auto& i18n = nxui::I18n::instance();
    NowPlayingView view;
    const std::string playingLabel = i18n.tr("widget.playing", "Playing");
    const std::string pausedLabel = i18n.tr("widget.paused", "Paused");
    if (remoteSource()) {
        const auto now = remote().nowPlaying();
        view.header = musicSourceName(m_config.musicSource);
        if (now.controllable() && now.hasTrack) {
            view.header += " · " + (now.playing ? playingLabel : pausedLabel);
            view.primary = now.title;
            view.secondary = refusedNow(now) ? refusedText() : now.artist;
            view.playing = now.playing;
            view.hasTrack = true;
            setProgress(view, m_musicAudioPending ? 0.f : static_cast<float>(now.positionMs) / 1000.f,
                        static_cast<float>(now.durationMs) / 1000.f);
            if (const auto cover = remote().cover())
                view.coverKey = cover->key;
        } else {
            view.primary = switifyStatusText(now, youtubeSource());
            if (now.state == sw::ServiceState::NotRunning)
                view.secondary = i18n.tr("switify.press_a", "Press A to start it");
        }
        return view;
    }

    view.header = i18n.tr("quicksettings.source_local", "Songs");
    const int index = m_audio.currentIndex();
    const auto& tracks = m_audio.tracks();
    // Not while its loader still fills the list (on its own thread), nor before
    // the saved song is back: the first one's cover was decoded for nothing.
    if (!m_audioStarted || (m_audioPlaybackRestorePending && !m_lockScreenActive)
        || index < 0 || index >= static_cast<int>(tracks.size())) {
        view.primary = i18n.tr("quicksettings.music_empty", "No music loaded");
        return view;
    }
    const auto& track = tracks[static_cast<std::size_t>(index)];
    view.header += " · " + (m_audio.isPlaying() ? playingLabel : pausedLabel);
    view.primary = track.title.empty() ? track.displayTitle() : track.title;
    view.secondary = track.title.empty() ? std::string() : track.artist;
    view.coverKey = "local:" + m_audio.currentTrackKey();
    view.playing = m_audio.isPlaying();
    view.hasTrack = true;
    setProgress(view, m_musicAudioPending ? 0.f : m_audio.positionSeconds(), m_audio.durationSeconds());
    return view;
}

// ── A playlist pinned on HOME ──

namespace {
constexpr const char* kPinRefPrefix = "widget:pins/";
constexpr const char* kYouTubePlaylists = "sdmc:/config/SwitchU/ytmusic/playlists";

std::string youtubeKey(const std::string& uri) { return uri.substr(8); } // after "youtube:"

// Beside the picture: URI, name, picture URL, and "gone" once Spotify has
// answered that it no longer exists for this account.
std::string pinTextPath(const std::string& picturePath) {
    const auto dot = picturePath.rfind('.');
    return (dot == std::string::npos ? picturePath : picturePath.substr(0, dot)) + ".txt";
}

} // namespace

// Spotify gives the same picture from one server or another.
static bool samePicture(const std::string& one, const std::string& other) {
    const auto path = [](const std::string& url) { return url.substr(std::min(url.find('/', 8), url.size())); };
    return path(one) == path(other);
}

bool WiiUMenuApp::isPlaylistPinRef(const std::string& assetRef) {
    return assetRef.rfind(kPinRefPrefix, 0) == 0;
}

bool WiiUMenuApp::loadPlaylistPin(const std::string& assetRef, PlaylistPin& pin) const {
    const auto [found, added] = m_pinFiles.try_emplace(assetRef);
    if (added) {
        if (std::ifstream file(pinTextPath(resolveWidgetAssetRef(assetRef))); file.is_open()) {
            PlaylistPin read;
            std::string state;
            std::getline(file, read.uri);
            std::getline(file, read.name);
            std::getline(file, read.imageUrl);
            std::getline(file, state);
            read.gone = state == "gone";
            if (!read.uri.empty()) found->second = std::move(read);
        }
    }
    if (!found->second) return false;
    pin = *found->second;
    return true;
}

void WiiUMenuApp::savePlaylistPin(const std::string& assetRef, const PlaylistPin& pin) {
    m_pinFiles[assetRef] = pin;
    m_pinTexts[pinTextPath(resolveWidgetAssetRef(assetRef))] = // written with the settings: takeSaves
        pin.uri + '\n' + pin.name + '\n' + pin.imageUrl + '\n' + (pin.gone ? "gone" : "") + '\n';
}

void WiiUMenuApp::refreshPlaylistPinWidgets() {
    for (const auto& widget : m_widgetStore.all())
        if (WidgetEditScreen::isPinned(widget)) refreshWidgetIcon(widget.id);
}

bool WiiUMenuApp::playlistCurrent(const std::string& uri) const {
    if (uri.empty() || m_config.musicSource != (isYouTubeList(uri) ? 2 : 1) || !remote().status().hasTrack)
        return false;
    if (youtubeSource()) return m_youtube.nowPlaying().album == switube::playlistMark(youtubeKey(uri));
    const auto info = m_switify.pinInfo();
    return info.state == sw::kPinStarted && info.current && info.uri == uri;
}

void WiiUMenuApp::playPlaylist(const std::string& uri, const std::string& name) {
    setMusicSource(isYouTubeList(uri) ? 2 : 1);
    pauseLocalForSpotify();
    // Shuffle and repeat are the service's own state (Quick Settings sets
    // them): it starts on a random song when shuffle is on.
    clientOf(uri).playUri(isYouTubeList(uri) ? youtubeKey(uri) : uri, name);
    DebugLog::log("[pin] play %s '%s'", uri.c_str(), name.c_str());
}

// Whether that is what plays now, and what its second line says of it.
void WiiUMenuApp::setPlaylistState(const switchu::widgets::Widget& widget, switchu::widgets::WidgetFace& face) const {
    auto& i18n = nxui::I18n::instance();
    const bool current = playlistCurrent(playlistUri(widget));
    face.playing = current && remote().status().playing;
    if (face.pinned && !face.dimmed)
        face.detail = !current ? i18n.tr("widget.playlists_a", "A to play")
            : face.playing ? i18n.tr("widget.playing", "Playing") : i18n.tr("widget.paused", "Paused");
}

void WiiUMenuApp::refreshPlayingPlaylists() {
    for (const auto& widget : m_widgetStore.all()) {
        const bool shelf = widget.type == switchu::widgets::WidgetType::SpotifyPlaylists;
        if (!shelf && !WidgetEditScreen::isPinned(widget)) continue;
        if (auto* icon = widgetIcon(widget.id)) setPlaylistState(widget, icon->widgetFace());
    }
}

std::string WiiUMenuApp::playlistUri(const switchu::widgets::Widget& widget) const {
    if (widget.type == switchu::widgets::WidgetType::SpotifyPlaylists) {
        const auto at = static_cast<std::size_t>(m_playlistShelf.index);
        return at < m_playlistShelf.uris.size() ? m_playlistShelf.uris[at] : std::string();
    }
    PlaylistPin pin;
    return loadPlaylistPin(widget.assetRef, pin) ? pin.uri : std::string();
}

// Yours on the SD, saved from the music player.
void WiiUMenuApp::showYouTubePinPicker(std::uint32_t widgetId, const nxui::Rect& anchor) {
    bool whole = false;
    std::vector<ContextMenu::Item> items;
    for (const auto& list : switchu::ytlists::read(kYouTubePlaylists, whole)) {
        PlaylistPin pin;
        pin.uri = "youtube:" + list.key;
        pin.name = list.title;
        pin.imageUrl = switchu::ytlists::coverUrl(list.firstSong);
        items.push_back({list.title, [this, widgetId, pin]() { changePlaylistPin(widgetId, pin); }, true, {}, 0xE03D}); // queue_music
    }
    m_contextMenu->show(anchor, "YouTube Music", std::move(items));
    focusManager().setFocus(m_contextMenu.get());
}

void WiiUMenuApp::startPlaylistPinPicker(std::uint32_t widgetId, const nxui::Rect& anchor) {
    auto& i18n = nxui::I18n::instance();
    // ponytail: read on the spot, a handful of small files; m_ytReading's
    // worker if someone keeps hundreds.
    if (bool whole = false; !switchu::ytlists::read(kYouTubePlaylists, whole).empty()) {
        m_contextMenu->show(anchor, i18n.tr("widget.pin_choose", "Choose playlist"),
            {{musicSourceName(1), [this, widgetId, anchor]() { startSpotifyPinPicker(widgetId, anchor); }, true, {}, 0xE030}, // library_music
             {musicSourceName(2), [this, widgetId, anchor]() { showYouTubePinPicker(widgetId, anchor); }, true, {}, 0xE064}}); // subscriptions
        focusManager().setFocus(m_contextMenu.get());
        return;
    }
    startSpotifyPinPicker(widgetId, anchor);
}

void WiiUMenuApp::startSpotifyPinPicker(std::uint32_t widgetId, const nxui::Rect& anchor) {
    auto& i18n = nxui::I18n::instance();
    if (!m_switify.status().controllable()) {
        nxui::Widget* returnFocus = m_contextMenuReturnFocus;
        m_contextMenu->hide();
        m_dialogReturnFocus = returnFocus;
        m_dialog->show(i18n.tr("widget.pin_not_ready_title", "Spotify is not ready"),
            i18n.tr("widget.pin_not_ready_desc",
                "Start Spotify first, from the music widget or Quick Settings, then add the playlist."),
            {{i18n.tr("button.ok", "OK"), {}, true}});
        focusManager().setFocus(m_dialog.get());
        return;
    }
    if (m_playlistShelf.step == PlaylistShelf::Step::Listing) { // the same pages: it reads them later
        m_playlistShelf.step = PlaylistShelf::Step::Idle;
        m_playlistShelf.listed = false;
    }
    m_pinPicker = {};
    m_pinPicker.anchor = anchor;
    m_pinPicker.widgetId = widgetId;
    m_switify.setDemand(sw::Client::Demand::Active);
    m_switify.browse(sw::IpcCommand::BrowseLibrary);
    showPlaylistPinPickerLoading();
}

void WiiUMenuApp::showPlaylistPinPickerLoading() {
    auto& i18n = nxui::I18n::instance();
    m_pinPicker.waiting = true;
    m_pinPicker.waited = 0.f;
    m_contextMenu->show(m_pinPicker.anchor, i18n.tr("widget.pin_choose", "Choose playlist"),
        {{i18n.tr("widget.playlists_loading", "Loading your library..."), {}, false}}, 0,
        [this]() { m_pinPicker.waiting = false; });
    focusManager().setFocus(m_contextMenu.get());
}

bool WiiUMenuApp::spotifyLibraryList(const sw::BrowsePage& page) {
    if (page.depth != 0) return page.depth == 1;
    int section = -1;
    for (std::size_t i = 0; i < page.items.size(); ++i) {
        const auto& item = page.items[i];
        if (item.track) continue;
        if (item.kind != sw::kBrowseKindSection) return true; // listed right here
        if (section < 0) section = static_cast<int>(i);
    }
    if (section < 0) return true; // nothing to open: an empty library
    // "Playlists and liked songs". The page reads "loading" until it comes.
    m_switify.browse(sw::IpcCommand::BrowseOpen, page.generation,
                     static_cast<std::uint32_t>(section));
    return false;
}

void WiiUMenuApp::pollPlaylistPinPicker() {
    auto& picker = m_pinPicker;
    if (!picker.waiting) return;
    if (!m_contextMenu || !m_contextMenu->isActive()) {
        picker.waiting = false; // closed meanwhile
        return;
    }
    auto& i18n = nxui::I18n::instance();
    const auto fail = [this, &picker, &i18n](const std::string& text) {
        picker.waiting = false;
        m_spotifyBrowseRoot = true; // Quick Settings opens at its own root
        nxui::Widget* returnFocus = m_contextMenuReturnFocus;
        m_contextMenu->hide();
        m_dialogReturnFocus = returnFocus;
        m_dialog->show(i18n.tr("widget.spotify_pin", "Spotify playlist"), text,
                       {{i18n.tr("button.ok", "OK"), {}, true}});
        focusManager().setFocus(m_dialog.get());
    };
    picker.waited += kMusicLinkPeriod;
    const auto page = m_switify.browsePage();
    if (page.state == sw::kBrowseError || picker.waited > 20.f) {
        fail(i18n.tr("widget.pin_library_failed",
                     "Your library could not be read. Check the internet connection and try again."));
        return;
    }
    if (page.state != sw::kBrowseReady || !spotifyLibraryList(page)) return;

    std::vector<ContextMenu::Item> items, pages;
    bool anyCollection = false;
    for (std::size_t i = 0; i < page.items.size(); ++i) {
        const auto& item = page.items[i];
        if (item.track) continue;
        if (item.kind == sw::kBrowseKindSection) {
            // More than a page of them: Switify's own "next" and "previous".
            if (page.depth == 0) continue;
            std::string label = item.name;
            if (!item.subtitle.empty()) label += " · " + item.subtitle;
            pages.push_back({std::move(label),
                [this, generation = page.generation, index = static_cast<std::uint32_t>(i)]() {
                    m_switify.browse(sw::IpcCommand::BrowseOpen, generation, index);
                    showPlaylistPinPickerLoading();
                }, true, {}, 0xE5CC, pages.empty()}); // chevron_right
            continue;
        }
        anyCollection = true;
        if (item.uri.empty()) continue;
        PlaylistPin pin;
        pin.uri = item.uri;
        pin.name = item.name;
        pin.imageUrl = item.imageUrl;
        std::string label = item.name;
        if (!item.detail.empty()) label += " · " + item.detail;
        items.push_back({std::move(label),
            [this, id = picker.widgetId, pin]() { changePlaylistPin(id, pin); },
            true, {}, 0xE03D}); // queue_music
    }
    DebugLog::log("[pin] library depth=%u items=%zu with a link=%zu pages=%zu",
                  static_cast<unsigned>(page.depth), page.items.size(), items.size(),
                  pages.size());
    if (!items.empty())
        items.insert(items.end(), std::make_move_iterator(pages.begin()),
                     std::make_move_iterator(pages.end()));
    if (items.empty()) {
        fail(anyCollection
            ? i18n.tr("widget.pin_old_switify",
                      "This needs the Switify build that comes with SwitchU. Update it and try again.")
            : i18n.tr("widget.playlists_empty", "No playlists found"));
        return;
    }
    picker.waiting = false;
    m_spotifyBrowseRoot = true;
    m_contextMenu->show(picker.anchor, i18n.tr("widget.pin_choose", "Choose playlist"),
        std::move(items));
    focusManager().setFocus(m_contextMenu.get());
}

std::string WiiUMenuApp::playlistPinRef(const std::string& uri) {
    // spotify:playlist:xyz -> pins/spotify_playlist_xyz.jpg. Two tiles of the
    // same playlist share the files. YouTube's keys tell upper case, "-" and
    // "_" apart, which file names would not.
    if (isYouTubeList(uri)) return kPinRefPrefix + ("youtube_" + switube::playlistMark(youtubeKey(uri))) + ".jpg";
    std::string key = uri;
    for (char& ch : key)
        if (!std::isalnum(static_cast<unsigned char>(ch))) ch = '_';
    return std::string(kPinRefPrefix) + key + ".jpg";
}

std::string WiiUMenuApp::preparePlaylistPin(const PlaylistPin& pin) {
    const std::string assetRef = playlistPinRef(pin.uri);
    PlaylistPin old;
    // The picture on the card may be the one it had before.
    const bool other = !loadPlaylistPin(assetRef, old) || !samePicture(old.imageUrl, pin.imageUrl);
    if (other || old.name != pin.name || old.gone) savePlaylistPin(assetRef, pin);
    requestPlaylistPinPicture(assetRef, pin, other);
    return assetRef;
}

void WiiUMenuApp::changePlaylistPin(std::uint32_t widgetId, const PlaylistPin& pin) {
    m_contextMenu->hide();
    const auto* now = m_widgetStore.find(widgetId);
    if (!now) return;
    auto widget = *now;
    if (widget.type == switchu::widgets::WidgetType::SpotifyPlaylists) { // it went through them all
        widget.type = switchu::widgets::WidgetType::ImagePin;
        widget.style = 1 - std::clamp(widget.style, 0, 1); // the same look, told the other way round
    }
    widget.assetRef = preparePlaylistPin(pin);
    DebugLog::log("[pin] widget %u now %s '%s'", static_cast<unsigned>(widgetId),
                  pin.uri.c_str(), pin.name.c_str());
    changeWidget(widget, true);
    if (isYouTubeList(pin.uri) && pin.imageUrl.empty()) { // our module finds out which its cover is
        if (m_youtube.status().state == sw::ServiceState::NotRunning) m_youtube.launchService();
        m_ytCoverTries = 10;
        m_ytReadIn = 0.f;
    }
}

void WiiUMenuApp::requestPlaylistPinPicture(const std::string& assetRef, const PlaylistPin& pin,
                                           bool again) {
    const std::string path = resolveWidgetAssetRef(assetRef);
    if (pin.imageUrl.empty() || path.empty()) return;
    if (!m_pinPicturesAsked.insert(pin.imageUrl).second) return;
    auto& client = clientOf(pin.uri);
    client.start(); // its worker does the download; the service need not run
    client.fetchImage(pin.imageUrl, path, !again);
}

void WiiUMenuApp::refreshPlaylistPin(std::uint32_t widgetId) {
    const auto* widget = m_widgetStore.find(widgetId);
    PlaylistPin pin;
    if (!widget || !loadPlaylistPin(widget->assetRef, pin)) return;
    if (isYouTubeList(pin.uri)) { // a file of ours
        m_ytCoversAsked.erase(youtubeKey(pin.uri));
        m_ytCoverTries = 10;
        m_ytReadIn = 0.f;
    } else if (!m_switify.status().controllable()) {
        auto& i18n = nxui::I18n::instance();
        m_dialogReturnFocus = m_widgetEdit && m_widgetEdit->isActive() ? m_widgetEdit.get() : m_contextMenuReturnFocus;
        m_dialog->show(i18n.tr("widget.pin_not_ready_title", "Spotify is not ready"),
            i18n.tr("widget.pin_refresh_not_ready",
                "Start Spotify first, from the music widget or Quick Settings, and try again."),
            {{i18n.tr("button.ok", "OK"), {}, true}});
        focusManager().setFocus(m_dialog.get());
        return;
    } else if (m_playlistShelf.step != PlaylistShelf::Step::Listing) {
        m_playlistShelf.listed = false; // the library tells: checkSpotifyPins
    }
    m_pinsRefreshing.insert(pin.uri);
    DebugLog::log("[pin] refresh '%s'", pin.name.c_str());
    refreshPlaylistPinWidgets();
}

void WiiUMenuApp::endPinRefresh(bool read) {
    if (m_pinsRefreshing.empty()) return;
    m_pinsRefreshing.clear();
    refreshPlaylistPinWidgets();
    auto& i18n = nxui::I18n::instance();
    if (read) {
        if (m_widgetEdit && m_widgetEdit->isActive())
            m_widgetEdit->requestToast(i18n.tr("widget.pin_refreshed", "Playlist refreshed"));
    } else if (m_dialog && !m_dialog->isActive() && !m_lockScreenActive) {
        m_dialogReturnFocus = focusManager().current();
        m_dialog->show(i18n.tr("widget.pin_refresh", "Refresh playlist"),
            i18n.tr("widget.pin_library_failed",
                    "Your library could not be read. Check the internet connection and try again."),
            {{i18n.tr("button.ok", "OK"), []() {}, true}});
        focusManager().setFocus(m_dialog.get());
    }
}

void WiiUMenuApp::playPlaylistPin(std::uint32_t widgetId) {
    const auto* widget = m_widgetStore.find(widgetId);
    PlaylistPin pin;
    if (!widget || !loadPlaylistPin(widget->assetRef, pin)) return;
    if (!clientOf(pin.uri).status().controllable()) {
        // Starting the service may ask first; the playlist starts once it is up.
        m_pinPlay = {};
        m_pinPlay.widgetId = widgetId;
        m_pinPlay.waitingForService = true;
        withMusicSource(isYouTubeList(pin.uri) ? 2 : 1, [this]() { requestSwitifyPlayback(); });
        return;
    }
    startPlaylistPin(widgetId);
}

void WiiUMenuApp::startPlaylistPin(std::uint32_t widgetId) {
    const auto* widget = m_widgetStore.find(widgetId);
    PlaylistPin pin;
    if (!widget || !loadPlaylistPin(widget->assetRef, pin)) return;
    // Already what plays: A is play/pause, like the song's widget.
    if (playlistCurrent(pin.uri)) {
        toggleActiveMusic();
        return;
    }
    playPlaylist(pin.uri, pin.name);
    m_pinPlay = {};
    m_pinPlay.widgetId = widgetId;
    m_pinPlay.uri = pin.uri;
    m_pinPlay.active = true;
    m_switify.setPinWatch(true);
    refreshWidgetIcon(widgetId); // "Starting..."
}

void WiiUMenuApp::pollPlaylistPins() {
    const auto& widgets = m_widgetStore.all();
    const auto isPin = [](const switchu::widgets::Widget& widget) {
        return widget.type == switchu::widgets::WidgetType::ImagePin &&
               isPlaylistPinRef(widget.assetRef);
    };
    const bool any = std::any_of(widgets.begin(), widgets.end(), isPin);
    auto& play = m_pinPlay;
    const bool shelf = widgetWanted(switchu::widgets::WidgetType::SpotifyPlaylists);
    m_switify.setPinWatch(any || shelf || play.active);
    if (any || shelf) refreshPlayingPlaylists();
    pollYouTubePins();
    removeGonePlaylists();
    // Pictures that arrived: the tiles showing that file load it again.
    for (sw::Client* client : {&m_switify, &m_youtube})
        for (const auto& path : client->takeFetched()) {
            if (m_grid)
                for (const auto& icon : m_grid->allIcons())
                    if (icon && icon->widgetImageAssetPath() == path) {
                        if (icon->isWidgetImageAssetLoaded())
                            icon->unloadWidgetImageAsset();
                        icon->allowWidgetImageAssetRetry();
                    }
            if (path == m_playlistCoverPath) m_playlistCoverPath.clear(); // the shelf's too
            DebugLog::log("[pin] picture arrived");
        }
    if (!any && !play.active && !play.waitingForService) return;
    auto& i18n = nxui::I18n::instance();

    // A picture lost from the card (or never downloaded): once a session.
    if (!m_pinPicturesChecked) {
        m_pinPicturesChecked = true;
        for (const auto& widget : widgets) {
            PlaylistPin pin;
            if (isPin(widget) && loadPlaylistPin(widget.assetRef, pin))
                requestPlaylistPinPicture(widget.assetRef, pin, false);
        }
    }

    if (play.waitingForService) {
        play.waited += kMusicLinkPeriod;
        const auto* waiting = m_widgetStore.find(play.widgetId);
        if (waiting && clientOf(playlistUri(*waiting)).status().controllable()) {
            const std::uint32_t widgetId = play.widgetId;
            play = {};
            startPlaylistPin(widgetId);
        } else if (play.waited > 90.f) {
            play = {};
        }
        return;
    }
    if (!play.active) return;

    play.waited += kMusicLinkPeriod;
    auto info = m_switify.pinInfo();
    if (isYouTubeList(play.uri)) { // its status says it
        info = {};
        info.uri = play.uri;
        if (playlistCurrent(play.uri)) info.state = sw::kPinStarted;
        // (2 s: the status may still be the one from before asking)
        else if (play.waited > 2.f && m_youtube.status().playlistFailed) info.state = sw::kPinFailed;
        if (info.state != sw::kPinIdle) m_ytReadIn = 0.f; // it noted its cover; or its file is gone
    }
    const bool answered = info.uri == play.uri &&
        (info.state == sw::kPinStarted || info.state == sw::kPinUnavailable ||
         info.state == sw::kPinFailed);
    if (!answered) {
        if (play.waited > 30.f) {
            DebugLog::log("[pin] no answer");
            play = {};
            refreshPlaylistPinWidgets();
        }
        return;
    }
    const std::uint32_t widgetId = play.widgetId;
    play = {};
    refreshPlaylistPinWidgets(); // its name back in place of "Starting..." 
    const auto* widget = m_widgetStore.find(widgetId);
    PlaylistPin pin;
    if (!widget || !loadPlaylistPin(widget->assetRef, pin)) return;
    const std::string assetRef = widget->assetRef;
    DebugLog::log("[pin] answer state=%u", static_cast<unsigned>(info.state));

    const auto tell = [this, &i18n](const std::string& title, const std::string& text,
                                    std::function<void()> remove) {
        if (!m_dialog || m_lockScreenActive) return;
        m_dialogReturnFocus = focusManager().current();
        if (remove)
            m_dialog->show(title, text,
                {{i18n.tr("button.ok", "OK"), []() {}, true},
                 {i18n.tr("widget.delete", "Delete widget"), remove}});
        else
            m_dialog->show(title, text, {{i18n.tr("button.ok", "OK"), []() {}, true}});
        focusManager().setFocus(m_dialog.get());
    };

    if (info.state == sw::kPinStarted) {
        // Renamed, or a new picture: the tile follows.
        bool changed = pin.gone;
        pin.gone = false;
        if (!info.name.empty() && info.name != pin.name) {
            pin.name = info.name;
            changed = true;
        }
        const bool newPicture = !info.imageUrl.empty() && info.imageUrl != pin.imageUrl;
        if (newPicture) {
            pin.imageUrl = info.imageUrl;
            changed = true;
        }
        if (changed) {
            savePlaylistPin(assetRef, pin);
            refreshPlaylistPinWidgets();
        }
        if (newPicture) requestPlaylistPinPicture(assetRef, pin, true);
    } else if (info.state == sw::kPinUnavailable) {
        if (!pin.gone) {
            pin.gone = true;
            savePlaylistPin(assetRef, pin);
            refreshPlaylistPinWidgets();
        }
        tell(i18n.tr("widget.pin_gone_title", "Playlist unavailable"),
             i18n.tr("widget.pin_gone_desc",
                     "Spotify no longer has this playlist for your account, or it is empty."),
             [this, widgetId]() { removeWidget(widgetId); });
    } else {
        tell(i18n.tr("widget.pin_failed_title", "Could not play"),
             i18n.tr("widget.pin_failed_desc",
                     "Check the internet connection and try again."), {});
    }
}

// ── Playlists deleted where they live ──

// YouTube's are files of ours: gone, renamed, or with another first song.
void WiiUMenuApp::pollYouTubePins() {
    const auto& widgets = m_widgetStore.all();
    const auto pinned = [this](const switchu::widgets::Widget& widget) {
        return WidgetEditScreen::isPinned(widget) && isYouTubeList(playlistUri(widget));
    };
    if (std::none_of(widgets.begin(), widgets.end(), pinned)) return;
    if (!m_ytReading) {
        m_ytReadIn -= kMusicLinkPeriod;
        if (m_quickSettings && m_quickSettings->isActive() && musicView() == 2) m_ytReadIn = std::min(m_ytReadIn, 2.f);
        if (m_ytReadIn > 0.f) return;
        m_ytReading = std::make_shared<YtRead>();
        m_threadPool.submit([state = m_ytReading]() {
            state->items = switchu::ytlists::read(kYouTubePlaylists, state->whole);
            state->done.store(true, std::memory_order_release);
        });
        return;
    }
    if (!m_ytReading->done.load(std::memory_order_acquire)) return;
    const auto read = std::move(m_ytReading);
    m_ytReadIn = 1e9f; // until something asks

    const auto find = [&read](const std::string& key) {
        return std::find_if(read->items.begin(), read->items.end(), [&key](const auto& list) { return list.key == key; });
    };
    std::vector<std::string> missing;
    bool coverAwaited = false;
    if (!m_pinsRefreshing.empty()) m_pinPicturesAsked.clear();
    const auto all = widgets; // (a rename changes them)
    for (const auto& widget : all) {
        PlaylistPin pin;
        if (!pinned(widget) || !loadPlaylistPin(widget.assetRef, pin)) continue;
        const std::string key = youtubeKey(pin.uri);
        auto list = find(key);
        const bool renamed = list == read->items.end() && m_ytRenames.contains(key);
        if (renamed) list = find(m_ytRenames[key]);
        if (list == read->items.end()) {
            missing.push_back(pin.uri);
            continue;
        }
        const PlaylistPin before = pin;
        pin.name = list->title;
        if (std::string url = switchu::ytlists::coverUrl(list->firstSong); !url.empty()) pin.imageUrl = std::move(url);
        if (renamed) {
            pin.uri = "youtube:" + list->key;
            std::error_code error; // the same picture, under its new name
            std::filesystem::copy_file(resolveWidgetAssetRef(widget.assetRef), resolveWidgetAssetRef(playlistPinRef(pin.uri)),
                                       std::filesystem::copy_options::overwrite_existing, error);
            auto changed = widget;
            changed.assetRef = preparePlaylistPin(pin);
            changeWidget(changed, true);
        } else if (pin.name != before.name || pin.imageUrl != before.imageUrl) {
            savePlaylistPin(widget.assetRef, pin);
            requestPlaylistPinPicture(widget.assetRef, pin, pin.imageUrl != before.imageUrl);
            refreshPlaylistPinWidgets();
        }
        if (m_pinsRefreshing.contains(before.uri)) requestPlaylistPinPicture(playlistPinRef(pin.uri), pin, true);
        if (pin.imageUrl.empty() && key.rfind(switube::kQueueKey, 0) != 0) {
            coverAwaited = true;
            if (m_youtube.status().controllable() && m_ytCoversAsked.insert(key).second) m_youtube.readPlaylist(key);
        }
    }
    if (std::any_of(m_pinsRefreshing.begin(), m_pinsRefreshing.end(), isYouTubeList)) endPinRefresh(true);
    if (coverAwaited && m_ytCoverTries-- > 0) m_ytReadIn = 3.f;
    if (read->whole) playlistsMissing(missing, true);
    else m_ytReadIn = 3.f; // one of them was being written
    if (!missing.empty()) m_ytReadIn = std::min(m_ytReadIn, 1.f);
}

// The library was just read: is any pin of it no longer there?
void WiiUMenuApp::checkSpotifyPins() {
    const auto& shelf = m_playlistShelf;
    // Renamed, or with another cover: the tiles follow.
    if (!m_pinsRefreshing.empty()) m_pinPicturesAsked.clear();
    bool changed = false;
    for (const auto& widget : m_widgetStore.all()) {
        PlaylistPin pin;
        if (!WidgetEditScreen::isPinned(widget) || !loadPlaylistPin(widget.assetRef, pin) || isYouTubeList(pin.uri))
            continue;
        const bool asked = m_pinsRefreshing.contains(pin.uri);
        const auto at = static_cast<std::size_t>(
            std::find(shelf.uris.begin(), shelf.uris.end(), pin.uri) - shelf.uris.begin());
        const PlaylistPin before = pin;
        if (at < shelf.uris.size()) {
            if (!shelf.names[at].empty()) pin.name = shelf.names[at];
            if (!shelf.images[at].empty() && !samePicture(shelf.images[at], pin.imageUrl)) pin.imageUrl = shelf.images[at];
            if (asked) pin.gone = false;
        }
        const bool picture = pin.imageUrl != before.imageUrl;
        if (picture || pin.name != before.name || pin.gone != before.gone) {
            savePlaylistPin(widget.assetRef, pin);
            changed = true;
        }
        if (picture || asked) requestPlaylistPinPicture(widget.assetRef, pin, true);
    }
    if (changed) refreshPlaylistPinWidgets();
    endPinRefresh(true);
    // Only when it is the whole library, and it is not an empty one.
    if (!shelf.whole || std::none_of(shelf.uris.begin(), shelf.uris.end(),
            [](const std::string& uri) { return uri.rfind("spotify:playlist:", 0) == 0; }))
        return;
    std::vector<std::string> missing;
    std::size_t pins = 0;
    for (const auto& widget : m_widgetStore.all()) {
        PlaylistPin pin;
        if (!WidgetEditScreen::isPinned(widget) || !loadPlaylistPin(widget.assetRef, pin)
            || pin.uri.rfind("spotify:playlist:", 0) != 0)
            continue;
        ++pins;
        if (std::find(shelf.uris.begin(), shelf.uris.end(), pin.uri) == shelf.uris.end()) missing.push_back(pin.uri);
    }
    if (missing.size() == pins && pins > 1) { // none of them: this is another account
        DebugLog::log("[pin] none of the %zu pins is in this library", pins);
        return;
    }
    playlistsMissing(missing, false);
    if (!missing.empty()) m_playlistShelf.again = 20.f;
}

// Twice in a row, some time apart, before anything is taken off HOME.
void WiiUMenuApp::playlistsMissing(const std::vector<std::string>& uris, bool youtube) {
    for (const auto& uri : uris)
        if (m_playlistsMissing.contains(uri)) m_playlistsGone.insert(uri);
    std::erase_if(m_playlistsMissing, [youtube](const std::string& uri) { return isYouTubeList(uri) == youtube; });
    std::erase_if(m_playlistsGone, [&uris, youtube](const std::string& uri) { // back again
        return isYouTubeList(uri) == youtube && std::find(uris.begin(), uris.end(), uri) == uris.end();
    });
    m_playlistsMissing.insert(uris.begin(), uris.end());
}

// Once nobody is in the middle of something.
void WiiUMenuApp::removeGonePlaylists() {
    if (m_playlistsGone.empty() || m_navigator.route() != switchu::navigation::Route::Home || m_lockScreenActive
        || m_editMode || m_openFolderId != 0 || (m_dialog && m_dialog->isActive())
        || menuOverHome() || (m_quickSettings && m_quickSettings->isActive())
        || (m_widgetEdit && m_widgetEdit->isActive()))
        return;
    auto& i18n = nxui::I18n::instance();
    std::string names;
    const auto all = m_widgetStore.all();
    for (const auto& widget : all) {
        PlaylistPin pin;
        if (!WidgetEditScreen::isPinned(widget) || !loadPlaylistPin(widget.assetRef, pin) || !m_playlistsGone.contains(pin.uri))
            continue;
        DebugLog::log("[pin] '%s' was deleted: its widget goes", pin.name.c_str());
        // YouTube's was deleted right here a moment ago: nothing to explain.
        if (!isYouTubeList(pin.uri) && names.find("«" + pin.name + "»") == names.npos)
            names += (names.empty() ? "«" : ", «") + pin.name + "»";
        removeWidget(widget.id, true);
    }
    m_playlistsGone.clear();
    if (names.empty()) return;
    m_dialogReturnFocus = focusManager().current();
    m_dialog->show(i18n.tr("widget.pin_removed_title", "Playlist removed from HOME"),
                   names + "\n" + i18n.tr("widget.pin_removed_desc", "It is no longer in your Spotify library."),
                   {{i18n.tr("button.ok", "OK"), []() {}, true}});
    focusManager().setFocus(m_dialog.get());
}

void WiiUMenuApp::syncPlaylistLive() {
    auto& i18n = nxui::I18n::instance();
    const auto& shelf = m_playlistShelf;
    auto& live = m_faceLive;
    live.listHeader = i18n.tr("widget.playlists_header", "Spotify · Your playlists");
    const auto now = m_switify.nowPlaying();
    if (!now.controllable()) {
        live.listName = switifyStatusText(now);
        live.listDetail = now.state == sw::ServiceState::NotRunning
            ? i18n.tr("switify.press_a", "Press A to start it") : std::string();
    } else if (shelf.names.empty()) {
        live.listName = shelf.listed && shelf.step == PlaylistShelf::Step::Idle
            ? i18n.tr("widget.playlists_empty", "No playlists found")
            : i18n.tr("widget.playlists_loading", "Loading your library...");
        live.listDetail = i18n.tr("widget.playlists_retry", "X to try again");
    } else {
        const auto index = static_cast<std::size_t>(shelf.index);
        live.listName = shelf.names[index];
        live.listDetail = std::to_string(shelf.index + 1) + " / " + std::to_string(shelf.names.size())
            + " · " + (!shelf.walking()
                ? i18n.tr("widget.playlists_a", "A to play")
                : i18n.tr("widget.playlists_starting", "Starting..."));
        if (!shelf.details[index].empty()) live.listDetail = shelf.details[index] + " · " + live.listDetail;
    }
}

// The picture of the playlist on show, kept beside the pinned ones'.
void WiiUMenuApp::pollPlaylistCover() {
    const auto& shelf = m_playlistShelf;
    const auto at = static_cast<std::size_t>(shelf.index);
    std::string path;
    if (at < shelf.uris.size() && !shelf.uris[at].empty()) {
        const std::string ref = playlistPinRef(shelf.uris[at]);
        path = resolveWidgetAssetRef(ref);
        if (path != m_playlistCoverPath && at < shelf.images.size() && !shelf.images[at].empty()) {
            PlaylistPin pin;
            pin.uri = shelf.uris[at];
            pin.name = shelf.names[at];
            pin.imageUrl = shelf.images[at];
            preparePlaylistPin(pin);
        }
    }
    auto& cover = m_playlistCover;
    if (path != m_playlistCoverPath) {
        m_playlistCoverPath = path;
        m_faceLive.listCover = nullptr;
        cover = {};
        if (path.empty()) return; // (not on the card yet: it says so when it arrives)
        cover.decode = std::make_shared<FolderCoverPrefetch>();
        m_threadPool.submit([state = cover.decode, path]() {
            state->pixels = nxui::image::decodeFile(path.c_str(), 384, state->w, state->h);
            if (state->pixels) // its record's
                switchu::coverColours(state->pixels, static_cast<std::size_t>(state->w) * state->h, state->one, state->two);
            state->done.store(true, std::memory_order_release);
        });
    } else if (cover.decode && cover.decode->done.load(std::memory_order_acquire)) {
        if (cover.decode->pixels) {
            auto texture = std::make_unique<nxui::Texture>();
            if (texture->loadFromPixels(app().gpu(), app().renderer(), cover.decode->pixels,
                                        cover.decode->w, cover.decode->h) && texture->valid())
                cover.texture = std::move(texture);
            m_faceLive.listOne = cover.decode->one;
            m_faceLive.listTwo = cover.decode->two;
        }
        cover.decode.reset();
        m_faceLive.listCover = cover.texture.get();
    }
}

void WiiUMenuApp::stepPlaylistShelf(int delta) {
    auto& shelf = m_playlistShelf;
    if (shelf.names.empty()) {
        shelf.listed = false; // ask the library again
    } else {
        const int count = static_cast<int>(shelf.names.size());
        shelf.index = ((shelf.index + delta) % count + count) % count;
        m_accessibility.announce(shelf.names[static_cast<std::size_t>(shelf.index)]);
    }
    syncPlaylistLive();
    m_widgetSecond = 0; // its picture
}

void WiiUMenuApp::playPlaylistShelf() {
    auto& shelf = m_playlistShelf;
    if (!m_switify.status().controllable()) {
        withMusicSource(1, [this]() { requestSwitifyPlayback(); }); // starting the service asks first
        return;
    }
    if (shelf.names.empty()) {
        shelf.listed = false;
        syncPlaylistLive();
        return;
    }
    if (shelf.step != PlaylistShelf::Step::Idle) return;
    const auto at = static_cast<std::size_t>(shelf.index);
    if (at < shelf.uris.size() && !shelf.uris[at].empty()) {
        if (playlistCurrent(shelf.uris[at])) toggleActiveMusic(); // A is play/pause, like the pinned ones
        else playPlaylist(shelf.uris[at], shelf.names[at]);
        return;
    }
    setMusicSource(1);
    shelf.target = shelf.names[static_cast<std::size_t>(shelf.index)];
    shelf.step = PlaylistShelf::Step::OpeningLibrary;
    shelf.waited = 0.f;
    m_switify.browse(sw::IpcCommand::BrowseLibrary);
    DebugLog::log("[playlists] play '%s'", shelf.target.c_str());
    syncPlaylistLive();
}

void WiiUMenuApp::pollPlaylistShelf() {
    auto& shelf = m_playlistShelf;
    const auto& widgets = m_widgetStore.all();
    if (!widgetWanted(switchu::widgets::WidgetType::SpotifyPlaylists) &&
        std::none_of(widgets.begin(), widgets.end(), [](const auto& widget) { return WidgetEditScreen::isPinned(widget); }))
        return;
    const bool browsingByHand = m_quickSettings && m_quickSettings->isActive();
    const auto now = m_switify.status();
    if (!now.controllable()) {
        shelf.step = PlaylistShelf::Step::Idle;
        if (std::any_of(m_pinsRefreshing.begin(), m_pinsRefreshing.end(),
                        [](const std::string& uri) { return !isYouTubeList(uri); }))
            endPinRefresh(false);
        return;
    }
    if (shelf.step == PlaylistShelf::Step::Idle) {
        // The list, once per session (Plus asks again), never under the user's
        // own browsing in Quick Settings.
        if (shelf.again > 0.f && (shelf.again -= kMusicLinkPeriod) <= 0.f) shelf.listed = false;
        if (!shelf.listed && !browsingByHand && !m_pinPicker.waiting) {
            shelf.listed = true;
            shelf.step = PlaylistShelf::Step::Listing;
            shelf.waited = 0.f;
            m_switify.browse(sw::IpcCommand::BrowseLibrary);
            syncPlaylistLive();
        }
        return;
    }

    if (browsingByHand && shelf.step == PlaylistShelf::Step::Listing) { // after them
        shelf.step = PlaylistShelf::Step::Idle;
        shelf.listed = false;
        return;
    }
    shelf.waited += kMusicLinkPeriod;
    const auto page = m_switify.browsePage();
    const auto finish = [this, &shelf](const char* why) {
        if (why) DebugLog::log("[playlists] %s", why);
        shelf.step = PlaylistShelf::Step::Idle;
        m_spotifyBrowseRoot = true; // Quick Settings opens at its own root
        syncPlaylistLive();
    };
    if (page.state == sw::kBrowseError || shelf.waited > 20.f) {
        if (shelf.step == PlaylistShelf::Step::Listing) endPinRefresh(false);
        finish(page.state == sw::kBrowseError ? "browse failed" : "browse timed out");
        return;
    }
    if (page.state != sw::kBrowseReady) return;

    const auto isCollection = [](const sw::BrowseItem& item) {
        return !item.track && item.kind != sw::kBrowseKindSection;
    };
    switch (shelf.step) {
        case PlaylistShelf::Step::Listing:
        case PlaylistShelf::Step::OpeningLibrary: {
            if (!spotifyLibraryList(page)) return;
            // Page after page (25 each); the first starts them afresh.
            auto& [names, details, uris, images] = shelf.pages;
            const auto link = [&page](const char* word) {
                return std::find_if(page.items.begin(), page.items.end(), [word](const sw::BrowseItem& item) {
                    return item.kind == sw::kBrowseKindSection && item.name.rfind(word, 0) == 0;
                });
            };
            if (link("Previous ") == page.items.end()) {
                shelf.pages = {};
                shelf.whole = true;
            }
            shelf.whole = shelf.whole && page.allPlaylists;
            int found = -1;
            for (std::size_t i = 0; i < page.items.size(); ++i) {
                const auto& item = page.items[i];
                if (!isCollection(item)) continue;
                if (item.name == shelf.target) found = static_cast<int>(i);
                names.push_back(item.name);
                details.push_back(item.detail.empty() ? item.subtitle : item.detail);
                uris.push_back(item.uri);
                images.push_back(item.imageUrl);
            }
            if (const auto next = link("Next "); next != page.items.end() && found < 0) {
                shelf.waited = 0.f;
                m_switify.browse(sw::IpcCommand::BrowseOpen, page.generation,
                                 static_cast<std::uint32_t>(next - page.items.begin()));
                return;
            }
            if (shelf.step == PlaylistShelf::Step::Listing) {
                // Keep the one on show where it was, if the library moved.
                const std::string shown = shelf.names.empty()
                    ? std::string() : shelf.names[static_cast<std::size_t>(shelf.index)];
                shelf.names = std::move(names);
                shelf.details = std::move(details);
                shelf.uris = std::move(uris);
                shelf.images = std::move(images);
                shelf.index = 0;
                for (std::size_t i = 0; i < shelf.names.size(); ++i)
                    if (shelf.names[i] == shown) shelf.index = static_cast<int>(i);
                DebugLog::log("[playlists] library has %zu%s", shelf.names.size(), shelf.whole ? ", all of them" : "");
                finish(nullptr);
                checkSpotifyPins();
                return;
            }
            if (found < 0) {
                finish("playlist gone from the library");
                return;
            }
            shelf.step = PlaylistShelf::Step::OpeningList;
            shelf.waited = 0.f;
            shelf.openedFrom = page.generation;
            m_switify.browse(sw::IpcCommand::BrowseOpen, page.generation,
                             static_cast<std::uint32_t>(found));
            return;
        }
        case PlaylistShelf::Step::OpeningList: {
            if (page.generation == shelf.openedFrom) return; // still the list
            std::vector<std::uint32_t> tracks;
            for (std::size_t i = 0; i < page.items.size(); ++i)
                if (page.items[i].track) tracks.push_back(static_cast<std::uint32_t>(i));
            if (tracks.empty()) {
                finish("playlist has no tracks");
                return;
            }
            // With shuffle on, not always its first song.
            const std::uint32_t pick = now.shuffle
                ? tracks[static_cast<std::size_t>(std::rand()) % tracks.size()] : tracks.front();
            pauseLocalForSpotify();
            m_switify.browse(sw::IpcCommand::BrowsePlay, page.generation, pick);
            finish(nullptr);
            return;
        }
        case PlaylistShelf::Step::Idle:
            return;
    }
}

void WiiUMenuApp::refreshNowPlayingWidgets(const NowPlayingView& view) {
    if (view.coverKey != m_nowPlayingCoverKey) {
        std::unique_ptr<nxui::Texture> cover;
        if (view.coverKey.rfind("local:", 0) == 0) {
            // ponytail: local covers decode here (as Quick Settings already
            // does); they only change on a track change inside HOME.
            const std::vector<uint8_t>* bytes = &m_audio.currentCoverArt();
            const int index = m_audio.currentIndex();
            if (bytes->empty() && index >= 0 && index < m_audio.trackCount())
                bytes = m_audio.folderCoverArt(
                    m_audio.tracks()[static_cast<std::size_t>(index)].albumFolder);
            if (bytes && !bytes->empty()) {
                cover = std::make_unique<nxui::Texture>();
                if (!cover->loadFromMemory(app().gpu(), app().renderer(), bytes->data(),
                                           bytes->size(), sw::Client::kCoverDecodeSide))
                    cover.reset();
            }
        } else if (const auto decoded = remote().cover();
                   decoded && decoded->key == view.coverKey && !decoded->rgba.empty()) {
            // Decoded on the Switify worker; only the upload happens here.
            cover = std::make_unique<nxui::Texture>();
            if (!cover->loadFromPixels(app().gpu(), app().renderer(), decoded->rgba.data(),
                                       decoded->width, decoded->height))
                cover.reset();
        }
        if (m_nowPlayingCover) {
            // The previous frame may still sample the old cover: Texture retires
            // it after the frames in flight, no GPU wait needed.
            m_faceLive.songCover = nullptr;
            if (m_musicChip) m_musicChip->setCover(nullptr);
            m_nowPlayingCover.reset();
        }
        m_nowPlayingCover = std::move(cover);
        m_nowPlayingCoverKey = view.coverKey;

        computeDiscColours();
    }
    m_nowPlayingView = view;
    auto& live = m_faceLive;
    live.songHeader = view.header;
    live.songTitle = view.primary;
    live.songArtist = view.secondary;
    live.songTime = view.time;
    live.songProgress = view.progress;
    live.songPlaying = view.playing;
    live.hasSong = view.hasTrack;
    live.songCover = m_nowPlayingCover.get();
    live.bars = m_musicBars.data();
    live.barCount = static_cast<int>(m_musicBars.size());
    placeMusicChip(); // the chip's song too
}

// The records (album lock screen, music widgets) wear the album's two main
// colours. Switify's covers come decoded; a song's own cover is decoded once
// for it, and only when something can show it. Without a cover, two colours of
// the song's own.
void WiiUMenuApp::computeDiscColours() {
    const std::string& key = m_nowPlayingCoverKey;
    m_lockDiscSeed = static_cast<std::uint32_t>(std::hash<std::string>{}(key));
    const auto hueColour = [](float degrees) {
        const float hue = std::fmod(degrees, 360.f) / 60.f;
        const float c = 0.75f, x = c * (1.f - std::fabs(std::fmod(hue, 2.f) - 1.f));
        const float rgb[6][3] = {{c, x, 0}, {x, c, 0}, {0, c, x}, {0, x, c}, {x, 0, c}, {c, 0, x}};
        const auto& h = rgb[static_cast<int>(hue) % 6];
        return nxui::Color(0.2f + h[0], 0.2f + h[1], 0.2f + h[2], 1.f);
    };
    m_lockDiscColor = hueColour(static_cast<float>(m_lockDiscSeed % 360u));
    m_lockDiscColor2 = hueColour(static_cast<float>(m_lockDiscSeed % 360u) + 150.f);
    m_discColoursKnown = true;
    if (const auto decoded = remote().cover(); decoded && decoded->key == key && !decoded->rgba.empty()) {
        switchu::coverColours(decoded->rgba.data(), decoded->rgba.size() / 4, m_lockDiscColor, m_lockDiscColor2);
    } else if (key.rfind("local:", 0) == 0) {
        m_discColoursKnown = (m_config.lockAlbumSources & kMusicSourceSongs)
            || widgetWanted(switchu::widgets::WidgetType::NowPlaying);
        const std::vector<uint8_t>* bytes = &m_audio.currentCoverArt();
        const int index = m_audio.currentIndex();
        if (bytes->empty() && index >= 0 && index < m_audio.trackCount())
            bytes = m_audio.folderCoverArt(m_audio.tracks()[static_cast<std::size_t>(index)].albumFolder);
        int width = 0, height = 0, channels = 0;
        if (m_discColoursKnown && bytes && !bytes->empty()) {
            if (stbi_uc* pixels = stbi_load_from_memory(bytes->data(), static_cast<int>(bytes->size()),
                                                        &width, &height, &channels, 4)) {
                switchu::coverColours(pixels, static_cast<std::size_t>(width) * height, m_lockDiscColor, m_lockDiscColor2);
                stbi_image_free(pixels);
            }
        }
    }
    m_faceLive.discOne = m_lockDiscColor;
    m_faceLive.discTwo = m_lockDiscColor2;
}

void WiiUMenuApp::resumeSpotifyAfterSleep() {
    if (m_youtubePausedForSleep) {
        m_youtubePausedForSleep = false;
        m_youtubeResumeWait = 45.f; // pollMusicLink sends it once the network is back
        m_youtubeResumePoll = 0.f;
    }
    if (!m_spotifyPausedForSleep) return;
    m_spotifyPausedForSleep = false;
    DebugLog::log("[power] resuming spotify");
    m_spotifyReconnecting = 45.f;
    m_spotifyWakeHold = 10.f;
    // Nursing the old stream back kept failing in new ways. Switify waits for the
    // connection and starts the same song afresh, where it was.
    m_switify.send(sw::IpcCommand::ReloadCurrent);
}

bool WiiUMenuApp::spotifyWaking() const {
    // Paused for the sleep, or sent back to play: Switify reports no song for
    // about a second after a wake while it gets ready again.
    // Not m_spotifyReconnecting: the levels from before the sleep end it on the
    // first frame, and the lock dropped to its plain look for that second.
    return (spotifySource() && (m_spotifyPausedForSleep || m_spotifyWakeHold > 0.f))
        || (youtubeSource() && (m_youtubePausedForSleep || m_youtubeResumeWait > 0.f));
}

void WiiUMenuApp::updateLockMusic() {
    bool hasTrack = false;
    m_lockMusicPlaying = false;
    if (lockMusicOn()) {
        // Only with a track: starting the service asks through a dialog the lock
        // would cover.
        if (remoteSource()) {
            const auto now = remote().status();
            // Waking, the song from before the sleep stays (the album look
            // dropped to the plain one for that second).
            hasTrack = (now.controllable() && now.hasTrack)
                || (spotifyWaking() && m_nowPlayingView.hasTrack);
            // Reconnecting after a wake counts as playing: the lock's idle rule
            // put the console back to sleep mid-reconnect, and the song stayed off.
            m_lockMusicPlaying = hasTrack && (now.playing || now.reloading || spotifyWaking());
        } else if (lockAllowsLocalMusic()) {
            const int index = m_audio.currentIndex();
            hasTrack = index >= 0 && index < m_audio.trackCount();
            m_lockMusicPlaying = hasTrack && m_audio.isPlaying();
        }
    }
    m_lockMusicShown = hasTrack && (m_lockMusicPlaying || m_lockMusicKeep || spotifyWaking());
    // Bars and shapes move; otherwise only the clock does. Saving power they
    // are still, and it is only while a song changes.
    const bool moves = m_config.batterySaver ? m_musicChanging || m_musicLoad > 0.01f
        : (m_lockMusicShown && !lockMusicHidden()) || (m_config.lockShapes && !m_lockGameBackdrop);
    app().setIdlePresentStride(moves ? 0 : 6);
}

void WiiUMenuApp::updateMusicBars(float dt) {
    bool onScreen = m_lockScreenActive && m_lockMusicShown && !lockMusicHidden();
    if (!m_lockScreenActive && widgetOnScreen(switchu::widgets::WidgetType::NowPlaying))
        onScreen = true;
    if (!m_lockScreenActive && m_musicChip && m_musicChip->isVisible() && m_musicChipSong)
        onScreen = true;
    if (m_quickSettings && m_quickSettings->isPlayerMode() && m_quickSettings->isActive())
        onScreen = true;
    if (m_screenOff || m_config.batterySaver)
        onScreen = false;

    m_spotifyReconnecting = std::max(0.f, m_spotifyReconnecting - dt);
    // Decided at the sleep, let go only once the song plays again.
    const auto now = m_switify.status();
    m_spotifyWakeHold = now.controllable() && now.hasTrack && now.playing
        ? 0.f : std::max(0.f, m_spotifyWakeHold - dt);
    // Slowly, while it plays.
    if (m_lockScreenActive) {
        if (m_lockMusicPlaying && !m_config.batterySaver)
            m_faceLive.discAngle = m_lockDiscAngle = std::fmod(m_lockDiscAngle + dt * 1.9f, 6.2831853f); // ~18 rpm
        m_faceLive.arm += ((m_lockMusicPlaying ? 1.f : 0.f) - m_faceLive.arm) * std::min(1.f, dt * 3.f);
    }
    // HOME's: the arm comes down and the record speeds up, and back.
    if (!m_lockScreenActive) {
        const bool turning = m_faceLive.songPlaying && !m_screenOff && !m_config.batterySaver;
        const float step = std::min(1.f, dt * 3.f);
        m_discSpeed += ((turning ? 1.9f : 0.f) - m_discSpeed) * step;
        m_faceLive.arm += ((m_faceLive.songPlaying ? 1.f : 0.f) - m_faceLive.arm) * step;
        m_lockDiscAngle = std::fmod(m_lockDiscAngle + dt * m_discSpeed, 6.2831853f);
        m_faceLive.discAngle = m_lockDiscAngle;
    }
    // One rule for all three sources: a new song shows the change for a moment,
    // and longer while its audio loads (YouTube says so) or its cover downloads.
    const std::string trackKey = m_nowPlayingView.hasTrack
        ? m_nowPlayingView.primary + '\n' + m_nowPlayingView.secondary : std::string();
    if (trackKey != m_musicTrackKey) {
        // (The first song after boot is no change: it was already there.)
        if (!m_musicTrackKey.empty()) m_musicChangeAge = 0.f;
        m_musicTrackKey = trackKey;
        m_musicAwaitTrack = false;
    }
    m_musicChangeAge += dt;
    constexpr float kChangeShow = 0.45f, kCoverPatience = 3.f, kAudioPatience = 4.f;
    // Its audio not there yet: the song's time stays at 0. YouTube says so
    // (it counts only what was played); Switify starts its clock at the
    // request, so its own measured output tells when the song really started.
    bool audioPending = m_nowPlayingView.hasTrack && m_musicChangeAge < kChangeShow;
    if (m_nowPlayingView.hasTrack && remoteSource()) {
        const auto status = remote().status();
        if (youtubeSource()) {
            audioPending = audioPending || status.loading;
        } else if (status.playing && m_switify.levelsAvailable() && m_musicChangeAge < kAudioPatience) {
            float levels[SpectrumAnalyzer::kBands]{};
            m_switify.levels(levels);
            float sum = 0.f;
            for (const float v : levels) sum += v;
            // The first moments still hold the last song's levels. Heard once,
            // it has started: a quiet bar must not put it back to loading.
            if (m_musicChangeAge < 0.3f) m_musicAudioHeard = false;
            else if (sum >= 0.05f) m_musicAudioHeard = true;
            audioPending = audioPending || !m_musicAudioHeard;
        }
    }
    if (m_musicAwaitTrack && m_musicChangeAge > kAudioPatience)
        m_musicAwaitTrack = false; // the same song again, or the skip got lost
    m_musicAudioPending = audioPending || m_musicAwaitTrack;
    m_musicChanging = m_musicAudioPending || (m_nowPlayingView.hasTrack
        && m_nowPlayingCoverKey.empty() && m_musicChangeAge < kCoverPatience);
    m_musicLoad += ((m_musicChanging ? 1.f : 0.f) - m_musicLoad) * std::min(1.f, dt * 8.f);
    m_musicLoadSpin = std::fmod(m_musicLoadSpin + dt * 6.f, 6.2831853f);
    const bool local = !remoteSource();
    const bool playing = onScreen && (local ? m_audio.isPlaying() : remote().status().playing);
    m_audio.setSpectrumEnabled(onScreen && local);
    // Spotify's audio is in Switify's process, so it measures it there. The
    // console's output recorder is not an option: it froze the console.
    // (Also while a new song may still be silent: that is how its start shows.)
    m_switify.setLevelsWanted(spotifySource() && (playing || m_musicAudioPending));
    m_youtube.setLevelsWanted(playing && youtubeSource());
    if (!onScreen) {
        m_musicBars.fill(0.f);
        return;
    }

    static_assert(sw::Client::kLevelBands == SpectrumAnalyzer::kBands);
    float levels[SpectrumAnalyzer::kBands]{};
    if (local) {
        m_audio.spectrum(levels);
    } else if (remote().levelsAvailable()) {
        remote().levels(levels);
    } else {
        // ponytail: no levels (YouTube, the official Switify): a calm made-up
        // dance, so the bars still say it plays. Real ones need the module to
        // measure its PCM like our Switify does.
        m_fakeBarsClock += dt;
        for (int i = 0; i < SpectrumAnalyzer::kBands; ++i) {
            const float f = static_cast<float>(i);
            const float wave = 0.5f + 0.5f * std::sin(m_fakeBarsClock * (2.1f + 0.37f * std::fmod(f * 7.f, 5.f)) + f * 1.3f);
            levels[i] = (0.18f + 0.42f * wave) * (1.f - 0.5f * f / SpectrumAnalyzer::kBands);
        }
    }
    // Sound means it is back, unless Switify says it still waits: then the sound
    // is what was loaded before the sleep.
    if (!now.reloading &&
        std::any_of(std::begin(levels), std::end(levels), [](float v) { return v > 0.01f; }))
        m_spotifyReconnecting = 0.f;
    // Up quickly, down slowly.
    for (int i = 0; i < SpectrumAnalyzer::kBands; ++i) {
        float& v = m_musicBars[static_cast<std::size_t>(i)];
        const float target = playing ? levels[i] : 0.f;
        v = target > v ? v + (target - v) * 0.6f : std::max(target, v - dt * 1.4f);
    }
}

bool WiiUMenuApp::lockAlbumStyle() const {
    // A password's prompt and dots need the middle: classic there.
    return (m_config.lockAlbumSources & activeMusicSource()) != 0 && m_lockMusicShown && !lockMusicHidden() &&
           !(usingLockPassword() && m_lockTask != LockTask::Preview);
}

bool WiiUMenuApp::lockMusic3d() const {
    return m_config.turntable3d && lockAlbumStyle() && !(m_lockGameBackdrop && m_lockGameIcon.valid());
}

void WiiUMenuApp::renderLockMusic(nxui::Renderer& ren, float y, float a, bool album, bool overGame) {
    constexpr float kW = 1280.f;
    constexpr float kMargin = 44.f;
    constexpr float kRowTop = 622.f;
    constexpr float kRowGap = 30.f;
    const nxui::Color ink(1.f, 1.f, 1.f, a);
    const nxui::Color soft(1.f, 1.f, 1.f, 0.72f * a);

    const auto model = static_cast<switchu::widgets::MusicStyle>(m_config.lockMusicModel);
    if (album && (m_config.turntable3d || model != switchu::widgets::MusicStyle::Sleeve)) {
        switchu::widgets::WidgetFace face;
        face.type = switchu::widgets::WidgetType::NowPlaying;
        face.style = m_config.lockMusicModel;
        face.columns = 2; // (not alone on a tile)
        face.accent = m_theme.cursorNormal;
        switchu::widgets::drawMusicMachine(ren, face, m_faceLive, {kW * 0.5f, 300.f + y},
            model == switchu::widgets::MusicStyle::Turntable ? 340.f : 418.f,
            m_lockMusicLean, m_musicLoad, m_musicLoadSpin, a);
    } else if (album) {
        // The sleeve in the middle, a record half out of it. The record is
        // the album's two main colours, split, so its turning shows.
        constexpr float kSide = 290.f;
        const nxui::Rect art{kW * 0.5f - kSide * 0.72f, 300.f - kSide * 0.5f + y, kSide, kSide};
        const float discR = kSide * 0.47f;
        // Loading the next song, the record slides back into the sleeve.
        const float out = 1.f - m_musicLoad * m_musicLoad * (3.f - 2.f * m_musicLoad);
        const nxui::Vec2 dc{art.x + kSide * 0.5f + kSide * 0.44f * out, art.y + kSide * 0.5f};
        const nxui::Color one = m_lockDiscColor, two = m_lockDiscColor2;
        // The album's colour as a soft glow behind it all.
        ren.drawCircle({kW * 0.5f, art.y + kSide * 0.5f}, kSide * 0.95f, one.withAlpha(0.06f * a), 72);
        ren.drawCircle({kW * 0.5f, art.y + kSide * 0.5f}, kSide * 0.75f, two.withAlpha(0.06f * a), 72);
        ren.drawCircle({dc.x + 4.f, dc.y + 8.f}, discR, nxui::Color(0.f, 0.f, 0.f, 0.40f * a), 72);
        // Two halves, turning: a fan of thin slices each.
        constexpr int kSlices = 36;
        constexpr float kPi = 3.14159265f;
        for (int i = 0; i < kSlices * 2; ++i) {
            const float t0 = m_lockDiscAngle + kPi * static_cast<float>(i) / kSlices;
            const float t1 = t0 + kPi / kSlices;
            const nxui::Color& c = i < kSlices ? one : two;
            ren.drawTriangle(dc, {dc.x + std::cos(t0) * discR, dc.y + std::sin(t0) * discR},
                             {dc.x + std::cos(t1) * discR, dc.y + std::sin(t1) * discR},
                             nxui::Color(c.r * 0.85f, c.g * 0.85f, c.b * 0.85f, a));
        }
        // Grooves pressed in: faint dark rings, the song's own spacing.
        const int rings = 5 + static_cast<int>(m_lockDiscSeed % 3u);
        for (int ring = 0; ring < rings; ++ring) {
            const float r = discR * (0.93f - 0.095f * static_cast<float>(ring)
                                     - static_cast<float>((m_lockDiscSeed >> (ring * 3)) % 4u) * 0.006f);
            ren.drawRoundedRectOutline({dc.x - r, dc.y - r, r * 2.f, r * 2.f},
                                       nxui::Color(0.f, 0.f, 0.f, 0.20f * a), r, 1.2f);
        }
        // The lamp's reflection stays put while the record turns under it.
        for (const float centre : {-2.25f, 0.89f}) {
            constexpr int kWedge = 6;
            constexpr float kSpread = 0.40f;
            for (int i = 0; i < kWedge; ++i) {
                const float t0 = centre - kSpread + kSpread * 2.f * static_cast<float>(i) / kWedge;
                const float t1 = t0 + kSpread * 2.f / kWedge;
                const float edge = 1.f - std::fabs((static_cast<float>(i) + 0.5f) / kWedge - 0.5f) * 2.f;
                const nxui::Color light(1.f, 1.f, 1.f, 0.10f * edge * a);
                const auto at = [&](float t, float r) {
                    return nxui::Vec2{dc.x + std::cos(t) * discR * r, dc.y + std::sin(t) * discR * r};
                };
                ren.drawTriangle(at(t0, 0.34f), at(t0, 0.97f), at(t1, 0.97f), light);
                ren.drawTriangle(at(t0, 0.34f), at(t1, 0.97f), at(t1, 0.34f), light);
            }
        }
        ren.drawRoundedRectOutline({dc.x - discR, dc.y - discR, discR * 2.f, discR * 2.f},
                                   nxui::Color(1.f, 1.f, 1.f, 0.12f * a), discR, 1.5f);
        // The label: paper white, ringed in the first colour, a mark in the
        // second riding round with it, then the spindle hole.
        ren.drawCircle(dc, discR * 0.30f, one.withAlpha(a), 48);
        ren.drawCircle(dc, discR * 0.26f, nxui::Color(0.94f, 0.93f, 0.90f, a), 48);
        ren.drawCircle({dc.x + std::cos(m_lockDiscAngle) * discR * 0.17f,
                        dc.y + std::sin(m_lockDiscAngle) * discR * 0.17f},
                       discR * 0.04f, two.withAlpha(a), 16);
        ren.drawCircle(dc, discR * 0.035f, nxui::Color(0.05f, 0.05f, 0.06f, a), 16);

        // The sleeve over it, with a shadow.
        ren.drawRoundedRect({art.x + 6.f, art.y + 10.f, art.width, art.height},
                            nxui::Color(0.f, 0.f, 0.f, 0.40f * a), 14.f);
        if (m_nowPlayingCover && m_nowPlayingCover->valid())
            ren.drawTextureRounded(m_nowPlayingCover.get(), art, 12.f, ink);
        else
            ren.drawRoundedRect(art, nxui::Color(0.17f, 0.18f, 0.20f, a), 12.f); // blank sleeve
        if (m_musicLoad > 0.01f)
            QuickSettingsOverlay::drawLoadingComet(ren, {art.x + kSide * 0.5f, art.y + kSide * 0.5f},
                                                   kSide * 0.5f + 26.f, m_musicLoadSpin,
                                                   nxui::Color(1.f, 1.f, 1.f, 0.9f * a * m_musicLoad));
    }

    // The bars, between the date and the dots; a password's prompt and dots sit
    // lower, so there they stay above it (look from HomeNX). Under the cover in
    // the album style.
    constexpr float kBarsW = 620.f;
    const bool low = album || overGame;
    const float kBarsBase = low ? 552.f
        : (usingLockPassword() && m_lockTask != LockTask::Preview ? 392.f : 490.f);
    constexpr int kBands = SpectrumAnalyzer::kBands;
    const float step = kBarsW / static_cast<float>(kBands);
    const float barW = step * 0.6f;
    // (The official Switify has no levels: no bars rather than flat ones.)
    const bool hasBars = !spotifySource() || m_switify.levelsAvailable();
    for (int i = 0; i < kBands && hasBars; ++i) {
        const float v = m_musicBars[static_cast<std::size_t>(i)];
        const float h = 3.f + (low ? 48.f : 60.f) * v;
        const float x = (kW - kBarsW) * 0.5f + step * static_cast<float>(i) + step * 0.2f;
        ren.drawRoundedRect({x, kBarsBase + y - h, barW, h},
                            nxui::Color(1.f, 1.f, 1.f, (0.35f + 0.5f * v) * a), barW * 0.5f);
        ren.drawRoundedRect({x, kBarsBase + y + 4.f, barW, h * 0.3f},
                            nxui::Color(1.f, 1.f, 1.f, 0.12f * a), barW * 0.5f);
    }

    // Top left, blinking: over the bars it hid them.
    if (m_spotifyReconnecting > 0.f && spotifySource()) {
        const std::string waiting = nxui::I18n::instance().tr(
            "lockscreen.music_reconnecting", "Reconnecting...");
        // The countdown runs every frame, so it doubles as the blink's clock.
        const float blink = 0.5f + 0.5f * std::cos(m_spotifyReconnecting * 2.f * 3.14159265f);
        ren.drawText(waiting, {kMargin, (low ? 118.f : 28.f) + y}, &m_fontSmall,
                     nxui::Color(1.f, 1.f, 1.f, (0.25f + 0.65f * blink) * a));
    }

    // The song, bottom right: name and band, then the cover.
    constexpr float kCover = 56.f;
    const nxui::Rect cover{kW - kMargin - kCover, kRowTop + y, kCover, kCover};
    if (!album) {
        if (m_nowPlayingCover && m_nowPlayingCover->valid())
            ren.drawTextureRounded(m_nowPlayingCover.get(), cover, 8.f, ink);
        else
            ren.drawRoundedRect(cover, nxui::Color(0.17f, 0.18f, 0.20f, a), 8.f);
        if (m_musicLoad > 0.01f)
            QuickSettingsOverlay::drawLoadingComet(ren, {cover.x + kCover * 0.5f, cover.y + kCover * 0.5f},
                                                   kCover * 0.5f + 12.f, m_musicLoadSpin,
                                                   nxui::Color(1.f, 1.f, 1.f, 0.9f * a * m_musicLoad));
    }
    constexpr float kTextW = 300.f;
    const float textRight = album ? kW - kMargin : cover.x - 12.f;
    const auto songLine = [&](const std::string& text, float top, const nxui::Color& color) {
        const float width = m_fontSmall.measure(text).x;
        const float scale = width > kTextW ? std::max(0.6f, kTextW / width) : 1.f;
        ren.drawText(text, {textRight - width * scale, top}, &m_fontSmall, color, scale);
    };
    // Long names are shrunk first and only then clipped.
    ren.pushClipRect({textRight - kTextW, kRowTop + y, kTextW, kCover});
    songLine(m_nowPlayingView.primary, kRowTop + y, ink);
    songLine(m_nowPlayingView.secondary, kRowTop + y + kRowGap, soft);
    ren.popClipRect();

    // The controls, bottom left.
    if (m_lockTask == LockTask::Unlock) {
        auto& i18n = nxui::I18n::instance();
        ren.drawText(i18n.tr("lockscreen.music_skip", "L/R: Previous/Next"),
                     {kMargin, kRowTop + y}, &m_fontSmall, soft);
        ren.drawText(i18n.tr("lockscreen.music_play", "ZR: Play/Pause"),
                     {kMargin, kRowTop + y + kRowGap}, &m_fontSmall, soft);
        if (lockMusic3d())
            ren.drawText(i18n.tr("lockscreen.music_volume", "ZL + right stick: Volume") + " "
                             + std::to_string(static_cast<int>(musicVolume() * 100.f + 0.5f)) + "%",
                         {kMargin, kRowTop + y - kRowGap}, &m_fontSmall, soft);
    }
}

void WiiUMenuApp::pollMusicLink(float dt) {
    m_switify.start();
    m_youtube.start();
    if (m_youtubeResumeWait > 0.f) {
        m_youtubeResumeWait -= dt;
        m_youtubeResumePoll -= dt;
        if (m_youtubeResumePoll <= 0.f) {
            m_youtubeResumePoll = 0.5f;
            if (themeshop::http::isInternetReadyForHttp()) {
                m_youtubeResumeWait = 0.f;
                DebugLog::log("[power] resuming youtube");
                m_youtube.send(sw::IpcCommand::ReloadCurrent);
            }
        }
    }
    // Pages are only read while someone browses: Quick Settings, the music
    // player, or the playlists widget walking to a playlist.
    // The player's tab is what is looked at, not what plays.
    const bool browsing = m_quickSettings && m_quickSettings->isActive();
    m_switify.setDemand((browsing && musicView() == 1) || m_pinPicker.waiting ||
                                m_playlistShelf.step != PlaylistShelf::Step::Idle
        ? sw::Client::Demand::Active : sw::Client::Demand::Background);
    m_youtube.setDemand(browsing && musicView() == 2
        ? sw::Client::Demand::Active : sw::Client::Demand::Background);

    // nifm is IPC: on the UI thread it waited out a title closing (0.4-0.6 s
    // freezes after "Close game"). Ask on a worker, use the answer when ready.
    m_networkPollIn -= dt;
    if (m_networkPollIn <= 0.f && m_battery && !m_netPoll.valid()) {
        // Saving power, with nobody there, less often.
        m_networkPollIn = m_config.batterySaver && m_sinceInput > 5.f ? 10.f : 2.f;
        m_netPoll = m_threadPool.submit([this]() {
            m_networkHold.want(true); // asks again by itself if the console lets go
            auto& r = m_netPollResult;
            r.ok = R_SUCCEEDED(nifmGetInternetConnectionStatus(&r.type, &r.strength, &r.status));
        });
    }
    if (m_netPoll.valid() && m_battery
        && m_netPoll.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        m_netPoll.get();
        const NifmInternetConnectionType type = m_netPollResult.type;
        const u32 strength = m_netPollResult.strength;
        bool online = m_netPollResult.ok
            && m_netPollResult.status == NifmInternetConnectionStatus_Connected;
        if (m_netProbe.valid()
            && m_netProbe.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            m_netProbe.get();
            const int got = m_netProbeResult->load();
            const bool through = got != 0; // no sockets to test with is not a miss
            if (!through && ++m_netProbeMisses == 2)
                DebugLog::log("[network] connected but nothing gets through");
            if (through && m_netProbeMisses >= 2)
                DebugLog::log("[network] gets through again");
            if (through) m_netProbeMisses = 0;
        }
        if (!online) m_netProbeMisses = 0;
        m_netProbeIn -= std::max(2.f, m_networkPollIn);
        if (online && !m_netProbe.valid() && m_netProbeIn <= 0.f) {
            m_netProbeIn = m_netProbeMisses > 0 ? 4.f : 20.f;
            m_netProbeResult = std::make_shared<std::atomic<int>>(-1);
            m_netProbe = m_threadPool.submit([result = m_netProbeResult]() {
                // The menu's sockets start with the Theme Shop's HTTP: start
                // them here too, or every test fails (it said offline while
                // Spotify played).
                result->store(!themeshop::http::initialize() ? 2 : networkGetsThrough() ? 1 : 0);
            });
        }
        online = online && m_netProbeMisses < 2;
        const int bars = !online ? -1
            : type == NifmInternetConnectionType_Ethernet ? 3 : static_cast<int>(std::min<u32>(strength, 3));
        if ((m_netBars == -1) != (bars < 0))
            DebugLog::log("[network] %s", bars < 0 ? "offline" : "online");
        if (m_network) m_network->setNetwork(m_netBars = bars);
    }

    m_musicLinkPollIn -= dt;
    if (m_musicLinkPollIn > 0.f) return;
    m_musicLinkPollIn = kMusicLinkPeriod;
    m_switify.watchdog();
    m_youtube.watchdog();

    // Linked sources: Spotify or YouTube starting (from here, or Spotify from
    // the Switify overlay) takes over, so nothing else plays on top of it.
    const auto adopt = [this](int source, sw::Client& other) {
        pauseLocalForSpotify();
        if (other.status().playing) other.send(sw::IpcCommand::Pause);
        if (m_config.musicSource == source) return;
        m_config.musicSource = source;
        queueConfigSave();
        m_spotifyBrowseRoot = true;
        DebugLog::log("[music] remote started; source=%d", source);
    };
    const bool spotifyPlaying = m_switify.status().playing;
    const bool youtubePlaying = m_youtube.status().playing;
    if (spotifyPlaying && !m_spotifyWasPlaying) adopt(1, m_youtube);
    if (youtubePlaying && !m_youtubeWasPlaying) adopt(2, m_switify);
    m_spotifyWasPlaying = spotifyPlaying;
    m_youtubeWasPlaying = youtubePlaying;
    const auto now = m_switify.status(); // the autoplay is Spotify's
    pollPlaylistShelf();
    pollPlaylistPinPicker();
    pollPlaylistPins();

    if (m_switifyAutoPlay) {
        constexpr float kGiveUpSeconds = 30.f;
        constexpr float kRetrySeconds = 2.f; // Ready can come before the player can start
        m_switifyAutoPlayElapsed += kMusicLinkPeriod;
        m_switifyAutoPlayRetry -= kMusicLinkPeriod;
        if (now.playing || m_switifyAutoPlayElapsed >= kGiveUpSeconds) {
            DebugLog::log("[music] spotify autoplay done playing=%d", now.playing ? 1 : 0);
            m_switifyAutoPlay = false;
        } else if (now.controllable() && m_switifyAutoPlayRetry <= 0.f) {
            m_switifyAutoPlayRetry = kRetrySeconds;
            pauseLocalForSpotify();
            m_switify.send(sw::IpcCommand::Play); // does nothing if already playing
        }
    }

#ifdef SWITCHU_MENU
    const bool screenOffWanted = !saverPausesMusic()
        && ((remotePlaying() && (m_config.screenOffMusicSources & activeMusicSource())) ||
            (m_audio.isPlaying() && (m_config.screenOffMusicSources & kMusicSourceSongs)));
    const int linkState = (screenOffWanted ? 1 : 0) | (remotePlaying() ? 2 : 0);
    // The system's own auto-sleep (Settings, Sleep) waits while music plays.
    // It belongs to this applet: it ends with HOME, and a game keeps its own.
    // Covers for every game take minutes with nobody touching the console.
    const bool keepAwake = m_steamGridDb.running() || (m_config.musicKeepsAwake &&
        (remotePlaying() || m_switify.status().reloading || m_audio.isPlaying()));
    // These are IPC into AM. Music starting as a title closes flipped them, and
    // the UI thread waited out the close (250-600 ms). One job at a time keeps
    // them in order; a change while one runs is sent on the next poll.
    const bool powerJobBusy = m_powerJob.valid()
        && m_powerJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready;
    if (!powerJobBusy && (linkState != m_screenOffWantedSent || keepAwake != m_autoSleepDisabled)) {
        const bool sendLink = linkState != m_screenOffWantedSent;
        const bool sendAwake = keepAwake != m_autoSleepDisabled;
        const bool remote = remotePlaying();
        m_screenOffWantedSent = linkState;
        m_autoSleepDisabled = keepAwake;
        m_powerJob = m_threadPool.submit([sendLink, sendAwake, screenOffWanted, remote, keepAwake]() {
            if (sendLink)
                switchu::menu::smi_cmd::setScreenOffMusic(screenOffWanted, remote);
            if (sendAwake) {
                const Result rc = appletSetAutoSleepDisabled(keepAwake);
                // Media playback also keeps the system from dimming the screen.
                const Result rcMedia = appletSetMediaPlaybackState(keepAwake);
                DebugLog::log("[power] auto-sleep %s rc=0x%X media=0x%X",
                              keepAwake ? "off" : "on", rc, rcMedia);
            }
        });
    }
    // Dark and silent is the worst of both: a short grace for a skip, then real sleep.
    constexpr float kDarkSilenceSeconds = 20.f;
    m_screenOffSilence = m_screenOff && !screenOffWanted
        ? m_screenOffSilence + kMusicLinkPeriod : 0.f;
    if (m_screenOffSilence >= kDarkSilenceSeconds) {
        m_screenOffSilence = 0.f;
        DebugLog::log("[power] dark and silent: sleeping");
        m_launcher.enterSleep();
    }
#endif

    // Always: the music tile in the top bar shows it too.
    const NowPlayingView view = currentNowPlayingView();
    // Waking: keep the song until Switify is ready to report it again.
    const bool hold = spotifyWaking() && !view.hasTrack && m_nowPlayingView.hasTrack;
    if (!hold && (!(view == m_nowPlayingView) || view.coverKey != m_nowPlayingCoverKey))
        refreshNowPlayingWidgets(view);
}
