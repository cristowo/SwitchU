#include "switube_service.hpp"
#include <switchu/time_budget.hpp>
#include <switchu/network_hold.hpp>
#include "yt_music_client.hpp"
#include "yt_audio_player.hpp"
#include "pcm_output.hpp"
#include "download_catalog.hpp"
#include "playlists.hpp"
#include "NXConsoleLog.h"
#include <curl/curl.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <new>
#include <malloc.h>

extern "C" {
u32 __nx_fs_num_sessions = 1;
u32 __nx_applet_type = AppletType_None;
// Back newlib with memory accounted for when Horizon loads this sysmodule.
void __libnx_initheap() {
    alignas(4096) static char heap[8 * 1024 * 1024];
    extern char* fake_heap_start;
    extern char* fake_heap_end;
    fake_heap_start = heap;
    fake_heap_end = heap + sizeof(heap);
}

void __libnx_init_time();

void __appInit() {
    Result rc = smInitialize();
    if (R_FAILED(rc)) diagAbortWithResult(rc);
    if (R_SUCCEEDED(setsysInitialize())) {
        SetSysFirmwareVersion version{};
        if (R_SUCCEEDED(setsysGetFirmwareVersion(&version)))
            hosversionSet(MAKEHOSVERSION(version.major, version.minor, version.micro));
        setsysExit();
    }
}

void __appExit() {
    smExit();
}
}

namespace {
using namespace switube;
using namespace switube::phase2;
ServiceCore core;
uint64_t milliseconds() { return armTicksToNs(armGetSystemTick()) / 1000000; }

// Out of memory, with how much was in use: the next report says what to fix.
std::string outOfMemory() {
    const struct mallinfo info = mallinfo();
    char text[96];
    std::snprintf(text, sizeof(text), "Out of memory (%u KB in use, %u KB taken of 8192)",
                  static_cast<unsigned>(info.uordblks / 1024), static_cast<unsigned>(info.arena / 1024));
    return text;
}

// The sysmodule needs only stereo PCM. Using audout directly keeps SDL's
// window system and Mesa out of the resident process.
alignas(4096) int16_t samples[2][2048];
AudioOutBuffer buffers[2]{};
Thread outputThread{};
std::atomic<bool> outputRunning{false};

void pumpAudio(void*) {
    while (true) {
        AudioOutBuffer* released = nullptr;
        u32 count = 0;
        if (R_FAILED(audoutWaitPlayFinish(&released, &count, UINT64_MAX))) break;
        if (!count || !released) continue;
        std::memset(released->buffer, 0, released->data_size);
        native::pcm::mix(static_cast<int16_t*>(released->buffer), released->data_size / 4);
        native::pcm::analyze(static_cast<int16_t*>(released->buffer), released->data_size / 4);
        if (R_FAILED(audoutAppendAudioOutBuffer(released))) break;
    }
    native::pcm::setOutputRate(0);
    outputRunning = false;
}

bool openAudio() {
    if (outputRunning) return true;
    if (outputThread.handle) {
        threadWaitForExit(&outputThread);
        threadClose(&outputThread);
        outputThread = {};
        audoutStopAudioOut();
        audoutExit();
    }
    if (R_FAILED(audoutInitialize())) return false;
    Result rc = audoutStartAudioOut();
    for (unsigned i = 0; i < 2 && R_SUCCEEDED(rc); ++i) {
        std::memset(samples[i], 0, sizeof(samples[i]));
        buffers[i] = {nullptr, samples[i], sizeof(samples[i]), sizeof(samples[i]), 0};
        rc = audoutAppendAudioOutBuffer(&buffers[i]);
    }
    if (R_SUCCEEDED(rc)) rc = threadCreate(&outputThread, pumpAudio, nullptr, nullptr, 32*1024, 42, -2);
    if (R_SUCCEEDED(rc)) {
        native::pcm::setOutputRate(audoutGetSampleRate());
        outputRunning = true;
        rc = threadStart(&outputThread);
        if (R_SUCCEEDED(rc)) return true;
        threadClose(&outputThread);
    }
    outputThread = {};
    native::pcm::setOutputRate(0);
    outputRunning = false;
    audoutStopAudioOut();
    audoutExit();
    return false;
}

class Music {
    YtMusicClient client;
    YtAudioPlayer& player = YtAudioPlayer::getInstance();
    std::vector<YtTrack> results, queue;
    std::string queueKey; // the playlist the queue came from (none: a search, downloads)
    uint64_t generation = 0;
    unsigned index = 0;
    bool shuffle = false;
    bool autoAdvance = true; // the menu never sends SetAutoAdvance: a song ends, the next one plays
    u32 repeat = SwitubeRepeatMode_Off;
    std::atomic<bool> completed{false};
    uint32_t releasedAt = 0; // a paused song let go of its stream for memory: where it was (ms + 1)
    uint64_t pausedSince = 0;

    // ponytail: an 8 MB heap. A paused song's stream (decoder, TLS, threads)
    // goes, and the song shows paused where it was; play opens it there again.
    // Switching to Spotify pauses it: its memory comes back for the pages.
    void release() {
        if (!player.isPaused()) return;
        releasedAt = player.getPositionMs() + 1;
        player.stop();
    }
    NetworkHold network; // the Wi-Fi stays up while it plays, in a game too

    bool sdMounted = false;
    bool networkReady = false;
    void ensureStorage() {
        if (!sdMounted) {
            Result rc = fsInitialize();
            if (R_FAILED(rc)) throw std::runtime_error("Filesystem unavailable");
            rc = fsdevMountSdmc();
            if (R_FAILED(rc)) {
                fsExit();
                throw std::runtime_error("Could not mount the SD card");
            }
            sdMounted = true;
        }
    }
    void ensureNetwork() {
        if (networkReady) return;
        ensureStorage();
        if (!switchu::timebudget::syncBootTime()) throw std::runtime_error("Clock service unavailable");
        if (R_FAILED(socketInitializeDefault())) throw std::runtime_error("Network service unavailable");
        if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
            socketExit();
            throw std::runtime_error("Could not initialize HTTPS");
        }
        networkReady = true;
    }

    static constexpr const char* playlistDir = "sdmc:/config/SwitchU/ytmusic/playlists";
    static constexpr const char* linksFile = "sdmc:/config/SwitchU/ytmusic/links.txt";
    std::string pageTitle;
    // What the page is, sent as its subtitle so the menu knows what Y does:
    // "playlists" (yours), "found" (a playlist search), "online" (one open).
    std::string context;
    std::string openId; // the playlist that is open, by its key (playlist_key.hpp)
    std::string moreToken; // where its next songs start (empty: all of them are here)
    size_t offset = 0;
    // The pages a playlist was opened from (a search's, or yours): back shows
    // the one it came from as it was, its page and all, as Spotify's does.
    struct Page { std::vector<YtTrack> results; size_t offset; std::string title, context, openId, moreToken; };
    std::vector<Page> history; // ponytail: a playlist opens only from a list, so 1 deep; 4 kept at most
    uint32_t depth() const { return static_cast<uint32_t>(history.size()); }

    // ponytail: 1000 songs at most (about 300 KB); a page more if anyone has more.
    static constexpr size_t kMaxResults = 1000;
    // The open online playlist's next songs, about 100 (none: it has no more).
    bool fetchMore() {
        if (moreToken.empty() || results.size() >= kMaxResults) return false;
        std::vector<YtTrack> tracks;
        std::string next;
        if (!client.getPlaylistTracks(openId, tracks, next, moreToken)) return false;
        moreToken = std::move(next);
        std::erase_if(tracks, [](const auto& t) { return !validTrackId(t.id); });
        const size_t before = results.size();
        for (auto& track : tracks) {
            if (results.size() >= kMaxResults) break;
            results.push_back(std::move(track));
        }
        if (results.size() >= kMaxResults) moreToken.clear();
        return results.size() > before;
    }
    void browse(const std::string& query, bool downloads = false, bool playlists = false) {
        generation = core.beginBrowse("YouTube Music", query, 0, milliseconds());
        history.clear();
        context = playlists ? "found" : "";
        openId.clear();
        moreToken.clear(); // the last playlist's: its songs came as this search's next page
        pageTitle = downloads ? "Downloads" : playlists ? query : "Background music";
        results.clear();
        offset = 0;
        if (downloads) {
            ensureStorage();
            results = loadDownloads();
        } else {
            ensureNetwork();
        }
        if (!downloads) {
            // Keep Discover to one bounded song search. The full home feed
            // builds several shelves and continuation responses in memory.
            std::string continuation;
            const std::string search = query.empty() ? "Top Hits" : query;
            if (!client.searchTracks(search, playlists ? YtSearchFilter::Playlists : YtSearchFilter::Songs,
                                     results, continuation, "", 24))
                throw std::runtime_error(query.empty() ? "Could not load Discover" : "Search failed");
            std::erase_if(results, [playlists](const auto& t) {
                return playlists ? !t.isPlaylist || t.id.empty() : !validTrackId(t.id);
            });
            if (results.size() > 32) results.resize(32);
        }
        if (results.empty()) throw std::runtime_error(playlists ? "No playlists found" : "No songs found");
        publishPage();
    }

    // A playlist's songs, by its key: an online one's first (about 100), and
    // where the next ones start.
    std::vector<YtTrack> songsOf(const std::string& key, std::string& next) {
        ensureStorage();
        std::vector<YtTrack> tracks;
        if (key.starts_with(kQueueKey)) {
            tracks = playlists::load(playlistDir, key.substr(kQueueKey.size()));
        } else {
            ensureNetwork();
            if (!client.getPlaylistTracks(key, tracks, next, ""))
                throw std::runtime_error("Could not open this playlist");
            std::erase_if(tracks, [](const auto& t) { return !validTrackId(t.id); });
            try {
                if (!tracks.empty()) playlists::noteFirstSong(playlistDir, key, tracks.front().id);
            } catch (const std::exception& e) { // only its cover on HOME
                nxlog::pushf("[error] cover of %s: %s", key.c_str(), e.what());
            }
        }
        if (tracks.empty()) throw std::runtime_error("This playlist has no songs");
        return tracks;
    }

    // Yours (saved songs, or a favourite online one, read afresh) or one found.
    void openPlaylist(YtTrack item) { // a copy: results gets replaced
        pageTitle = item.title;
        generation = core.beginBrowse(pageTitle, "", depth(), milliseconds());
        offset = 0;
        context.clear();
        openId.clear();
        moreToken.clear();
        // Its first songs show at once; the rest come as the pages get near
        // them (fetchMore).
        std::string next;
        results = songsOf(playlists::keyOf(item), next);
        openId = playlists::keyOf(item);
        moreToken = std::move(next);
        if (!item.id.empty()) {
            // Already one of yours: nothing to save (Y offers it only when not).
            const auto saved = playlists::list(playlistDir);
            context = std::any_of(saved.begin(), saved.end(), [&](const auto& p) { return p.id == item.id; })
                ? "saved" : "online";
        }
        publishPage();
    }

    void listPlaylists() {
        generation = core.beginBrowse("Playlists", "", 0, milliseconds());
        history.clear();
        pageTitle = "Playlists";
        context = "playlists";
        openId.clear();
        moreToken.clear();
        offset = 0;
        results.clear();
        ensureStorage();
        playlists::importLinks(playlistDir, linksFile);
        results = playlists::list(playlistDir);
        publishPage();
    }

    // A row shown on this page (not its page links).
    const YtTrack* rowAt(uint32_t value) const {
        const size_t count = std::min<size_t>(30, results.size() - offset);
        return value < count ? &results[offset + value] : nullptr;
    }
    const YtTrack* row(const ControlMessage& msg) const {
        return msg.generation == generation ? rowAt(msg.value) : nullptr;
    }

    void publishPage() {
        const size_t count = std::min<size_t>(30, results.size() - offset);
        std::vector<SwitubeIpcBrowseItem> items(count);
        for (size_t i = 0; i < count; ++i) {
            items[i].kind = results[offset+i].isPlaylist ? SwitubeBrowseItemKind_Playlist : SwitubeBrowseItemKind_Track;
            const auto& track = results[offset+i];
            std::snprintf(items[i].name, sizeof(items[i].name), "%s", track.title.c_str());
            std::snprintf(items[i].subtitle, sizeof(items[i].subtitle), "%s", track.artist.c_str());
        }
        auto link = [&](const char* label) { // opens like a playlist; Y passes it by
            items.emplace_back();
            items.back().kind = SwitubeBrowseItemKind_Section;
            std::snprintf(items.back().name, sizeof(items.back().name), "%s", label);
        };
        if (offset + count < results.size() || !moreToken.empty()) link("Next page");
        if (offset) link("Previous page");
        // Where in the list this page is: "31-60 / 200" ("+": more to come).
        std::string title = pageTitle;
        if (offset || !moreToken.empty() || results.size() > count)
            title += " \u00B7 " + std::to_string(offset + 1) + "-" + std::to_string(offset + count) +
                     " / " + std::to_string(results.size()) + (moreToken.empty() ? "" : "+");
        core.publishBrowse(generation, title, context, items.data(), items.size(), depth(), milliseconds());
    }

    void publishQueue(unsigned selected) {
        std::vector<SwitubeIpcBrowseItem> items(queue.size());
        for (size_t i = 0; i < queue.size(); ++i) {
            items[i].struct_size = sizeof(items[i]);
            items[i].abi_version = SWITUBE_IPC_BROWSE_ABI_VERSION;
            items[i].kind = SwitubeBrowseItemKind_Track;
            items[i].index = i;
            std::snprintf(items[i].name, sizeof(items[i].name), "%s", queue[i].title.c_str());
            std::snprintf(items[i].subtitle, sizeof(items[i].subtitle), "%s", queue[i].artist.c_str());
            std::snprintf(items[i].detail, sizeof(items[i].detail), "%s", queue[i].id.c_str());
        }
        core.replaceQueue(std::move(items), selected, milliseconds());
    }

    void play(const std::vector<YtTrack>& tracks, unsigned selected, std::string key = {}) {
        if (selected >= tracks.size()) return;
        const auto track = tracks[selected];
        // The new song shows (and the old one stops) at the press, not seconds
        // later once its stream resolves: with no answer, skips got pressed
        // again and stacked up.
        player.stop();
        completed = false;
        releasedAt = 0;
        if (&tracks != &queue) {
            // The queue holds 256: those around the chosen one, of a longer list.
            const size_t start = tracks.size() <= 256 ? 0
                : std::min<size_t>(selected > 128 ? selected - 128 : 0, tracks.size() - 256);
            queue.assign(tracks.begin() + start, tracks.begin() + std::min<size_t>(start + 256, tracks.size()));
            selected -= start;
            queueKey = std::move(key);
            publishQueue(selected);
        }
        index = selected;
        core.publishTrack(track.title, track.artist, queueKey.empty() ? "" : playlistMark(queueKey), milliseconds());
        core.publishQueue(index, queue.size(), milliseconds());
        core.publishPlaybackState(SwitubePlaybackState_Buffering, 0, track.durationMs, milliseconds());
        AudioStreamUrl stream;
        if (track.id.starts_with("native:") || track.id.starts_with("switube:")) {
            const bool native = track.id.starts_with("native:");
            stream.url = downloadedTrackPath(track.id.substr(native ? 7 : 8),
                native ? kNativeDownloadsDirectory : kDownloadsDirectory);
            if (stream.url.empty()) throw std::runtime_error("Download no longer on SD card");
        } else {
            ensureNetwork();
            if (!client.resolveAudioStream(track.id, stream) || !stream.url.starts_with("https://"))
                throw std::runtime_error("Stream unavailable");
        }
        if (!openAudio()) throw std::runtime_error("Audio output unavailable");
        player.play(stream.url, stream.approxDurationMs ? stream.approxDurationMs : track.durationMs, stream.contentLength);
        core.publishSeekable(true, milliseconds());
    }

    void advance(bool automatic) {
        if (queue.empty()) return;
        if (automatic && repeat == SwitubeRepeatMode_One) play(queue, index);
        else if (shuffle && queue.size() > 1)
            play(queue, (index + 1 + armGetSystemTick() % (queue.size()-1)) % queue.size());
        else if (index + 1 < queue.size()) play(queue, index+1);
        else if (repeat == SwitubeRepeatMode_All) play(queue, 0);
    }

    // The song again from its start, then to where it was.
    void reopen(uint32_t at) {
        play(queue, index);
        if (at) player.seekTo(at);
    }

    // Y in the queue: a song to another place; the one playing keeps playing.
    void moveQueued(unsigned from, unsigned to) {
        if (from >= queue.size() || to >= queue.size() || from == to) return;
        auto track = std::move(queue[from]);
        queue.erase(queue.begin() + from);
        queue.insert(queue.begin() + to, std::move(track));
        if (index == from) index = to;
        else if (from < index && to >= index) --index;
        else if (from > index && to <= index) ++index;
        publishQueue(index);
    }

    void removeQueued(unsigned selected) {
        if (selected >= queue.size()) return;
        const bool removedCurrent = selected == index;
        if (removedCurrent) {
            player.stop();
            completed = false;
            releasedAt = 0;
        }
        queue.erase(queue.begin() + selected);
        if (queue.empty()) {
            index = 0;
            core.replaceQueue({}, SWITUBE_IPC_INVALID_INDEX, milliseconds());
            core.clearTrack(milliseconds());
            return;
        }
        if (selected < index) --index;
        else if (removedCurrent) index = std::min<unsigned>(selected, queue.size() - 1);
        publishQueue(index);
        if (removedCurrent) core.clearTrack(milliseconds());
    }

    void handle(const ControlMessage& msg) {
        nxlog::pushf("[cmd] %d value=%u gen=%llu offset=%zu of %zu", static_cast<int>(msg.command),
                     static_cast<unsigned>(msg.value), static_cast<unsigned long long>(msg.generation),
                     offset, results.size());
        switch (msg.command) {
        case SwitubeIpcCommand_QueueOnlineTrack:
        case SwitubeIpcCommand_PlayOnlineTrack: {
            YtTrack track;
            track.id = msg.track.id;
            if (!validTrackId(track.id)) throw std::runtime_error("Invalid song ID");
            track.title = msg.track.title;
            track.artist = msg.track.artist;
            track.durationMs = msg.track.duration_ms;
            if (queue.size() >= 256) throw std::runtime_error("Music queue is full");
            if (msg.command == SwitubeIpcCommand_QueueOnlineTrack) {
                queue.push_back(std::move(track));
                publishQueue(index);
            } else {
                auto tracks = queue;
                unsigned position = tracks.empty() ? 0 : index + 1;
                tracks.insert(tracks.begin() + position, std::move(track));
                play(tracks, position, queueKey);
            }
            break;
        }
        case SwitubeIpcCommand_SavePlaylist:
            ensureStorage();
            playlists::save(playlistDir, msg.query.data(), queue);
            listPlaylists();
            break;
        case SwitubeIpcCommand_ListPlaylists: listPlaylists(); break;
        case SwitubeIpcCommand_FavoritePlaylist: {
            // A row found, or (any song of it) the online one that is open.
            // A plain command (the row's index): the page stays as it is.
            const YtTrack* item = rowAt(msg.value);
            std::string id = item && item->isPlaylist ? item->id : std::string();
            std::string name = id.empty() ? std::string() : item->title;
            if (id.empty() && context == "online") {
                id = openId;
                name = pageTitle;
            }
            if (!id.empty()) {
                ensureStorage();
                playlists::saveLink(playlistDir, name, id);
            }
            break;
        }
        case SwitubeIpcCommand_RenamePlaylist:
        case SwitubeIpcCommand_DeletePlaylist: {
            const YtTrack* item = context == "playlists" ? row(msg) : nullptr;
            if (item && msg.command == SwitubeIpcCommand_DeletePlaylist)
                playlists::remove(playlistDir, *item);
            else if (item)
                playlists::rename(playlistDir, *item, msg.query.data());
            listPlaylists();
            break;
        }
        case SwitubeIpcCommand_SearchPlaylists: browse(msg.query.data(), false, true); break;
        case SwitubeIpcCommand_BrowseLibrary: browse("", true); break;
        case SwitubeIpcCommand_BrowseOpen: {
            if (msg.generation != generation) break;
            const size_t count = std::min<size_t>(30, results.size()-offset);
            const bool more = offset + count < results.size() || !moreToken.empty();
            if (msg.value < count && results[offset + msg.value].isPlaylist) {
                if (history.size() == 4) history.erase(history.begin());
                history.push_back({results, offset, pageTitle, context, openId, moreToken});
                openPlaylist(results[offset + msg.value]);
                break;
            }
            // Pages are 30 rows each, always: back is the page before, exactly.
            // (Forward used to step by what a page held, 7 when YouTube sent the
            // songs in sevens; back took 30, and 7 - 30 wrapped round to a row far
            // past the list: the module read there and crashed.)
            if (more && msg.value == count) {
                // Fill the next page first, as far as the playlist goes.
                while (results.size() < offset + 60 && fetchMore()) {}
                // None after all (or no connection): the same page, answered.
                if (offset + 30 < results.size()) offset += 30;
            }
            else if (offset && msg.value == count + more) offset = offset >= 30 ? offset - 30 : 0;
            else break;
            generation = core.beginBrowse("Music", "", depth(), milliseconds());
            publishPage();
            break;
        }
        case SwitubeIpcCommand_BrowseBack: {
            if (history.empty()) break; // the menu goes to its own at depth 0
            Page page = std::move(history.back());
            history.pop_back();
            results = std::move(page.results);
            offset = page.offset;
            pageTitle = std::move(page.title);
            context = std::move(page.context);
            openId = std::move(page.openId);
            moreToken = std::move(page.moreToken);
            generation = core.beginBrowse(pageTitle, "", depth(), milliseconds());
            publishPage();
            break;
        }
        case SwitubeIpcCommand_BrowseHome: browse(""); break;
        case SwitubeIpcCommand_BrowseSearch: browse(msg.query.data()); break;
        case SwitubeIpcCommand_BrowsePlay:
            if (const YtTrack* item = row(msg); item && !item->isPlaylist) play(results, offset + msg.value, openId);
            break;
        case SwitubeIpcCommand_PlayPlaylist: {
            // One pinned on HOME: the page someone has open stays as it is.
            const std::string key = msg.query.data();
            std::vector<YtTrack> tracks;
            try {
                std::string next; // ponytail: its first songs (about 100), as opening it and pressing one plays
                tracks = songsOf(key, next);
            } catch (const std::bad_alloc&) {
                throw;
            } catch (const std::exception& e) {
                nxlog::pushf("[error] pinned playlist: %s", e.what());
                core.publishResult(SwitubeControlResult_PlaylistFailed, milliseconds());
                break;
            }
            if (msg.value == 0) play(tracks, shuffle ? armGetSystemTick() % tracks.size() : 0, key);
            break;
        }
        case SwitubeIpcCommand_Pause:
            if (player.isPlaying()) player.pause();
            break;
        case SwitubeIpcCommand_Resume:
            if (player.isPaused()) player.resume();
            else if (releasedAt) reopen(releasedAt - 1);
            break;
        case SwitubeIpcCommand_Reload:
            // Sleep cut its stream: open it again and go back to where it was.
            reopen(releasedAt ? releasedAt - 1 : player.getPositionMs());
            break;
        case SwitubeIpcCommand_PlayPause:
            if (player.isPaused()) player.resume();
            else if (player.isPlaying()) player.pause();
            else if (releasedAt) reopen(releasedAt - 1);
            else play(queue, index);
            break;
        case SwitubeIpcCommand_PlayQueueItem:
            if (msg.generation == core.snapshot().reserved0) play(queue, msg.value);
            break;
        case SwitubeIpcCommand_SetShuffle:
            shuffle = msg.value != 0;
            core.publishPlaybackOptions(shuffle, repeat, milliseconds());
            break;
        case SwitubeIpcCommand_SetRepeatMode:
            if (msg.value <= SwitubeRepeatMode_All) repeat = msg.value;
            core.publishPlaybackOptions(shuffle, repeat, milliseconds());
            break;
        case SwitubeIpcCommand_Seek:
            if (player.isPlaying() || player.isPaused()) player.seekTo(msg.value);
            else if (releasedAt) releasedAt = std::min(msg.value, player.getDurationMs()) + 1;
            break;
        case SwitubeIpcCommand_RemoveQueueItem:
            removeQueued(msg.value);
            break;
        case SwitubeIpcCommand_MoveQueueItem:
            moveQueued(msg.value >> 16, msg.value & 0xFFFF);
            break;
        case SwitubeIpcCommand_SetAutoAdvance:
            autoAdvance = msg.value != 0;
            core.publishAutoAdvance(autoAdvance, milliseconds());
            break;
        case SwitubeIpcCommand_Previous: {
            // As Spotify and the songs on the SD do: past 3 s, this one from its start.
            const uint32_t at = releasedAt ? releasedAt - 1 : player.getPositionMs();
            play(queue, index && at <= 3000 ? index - 1 : index);
            break;
        }
        case SwitubeIpcCommand_Next: advance(false); break;
        case SwitubeIpcCommand_SetVolume:
            player.setVolume(msg.value / 1000.f);
            core.publishVolume(msg.value, milliseconds());
            break;
        default: break;
        }
    }
public:
    void run() {
        try {
            ensureStorage();
            // What it was asked and what failed: the menu's log doesn't see in here.
            nxlog::setLogFile("sdmc:/config/SwitchU/ytmusic/module.log", 256 * 1024);
        } catch (const std::exception&) {
        }
        client.init();
        player.setCompletionCallback([this] { completed = true; });
        player.setVolume(.8f);
        core.publishVolume(800, milliseconds());
        core.publishAutoAdvance(autoAdvance, milliseconds());
        for (;;) {
            try {
                ControlMessage msg;
                // All of them: one per 100 ms filled the queue while a seek bar was dragged (Busy).
                while (core.tryPop(msg)) {
                    try {
                        handle(msg);
                    } catch (const std::bad_alloc&) {
                        if (!player.isPaused()) throw;
                        release();
                        handle(msg);
                    }
                }
                // Paused a few seconds (another source plays, or just paused): let it go.
                if (!player.isPaused()) pausedSince = 0;
                else if (!pausedSince) pausedSince = milliseconds();
                else if (milliseconds() - pausedSince > 5000) release();
                if (completed.exchange(false) && (autoAdvance || repeat != SwitubeRepeatMode_Off))
                    advance(true); // (repeat goes on even with auto-next off: One plays it again, All moves on and loops)
                auto error = player.takeError();
                if (error == "std::bad_alloc") error = outOfMemory();
                if (!error.empty()) core.publishBrowseError(generation, error, milliseconds());
            } catch (const std::bad_alloc&) {
                core.publishBrowseError(generation, outOfMemory(), milliseconds());
            } catch (const std::exception& e) {
                nxlog::pushf("[error] %s", e.what());
                core.publishBrowseError(generation, e.what(), milliseconds());
            }
            // Playing at 0 ms: the stream is still opening (the menu shows it loading).
            // Let go of for memory, it still shows paused where it was.
            core.publishPlaybackState(player.isPaused() || releasedAt ? SwitubePlaybackState_Paused :
                player.isPlaying() ? (player.getPositionMs() ? SwitubePlaybackState_Playing
                                                             : SwitubePlaybackState_Buffering)
                                   : SwitubePlaybackState_Stopped,
                releasedAt ? releasedAt - 1 : player.getPositionMs(), player.getDurationMs(), milliseconds());
            network.want(player.isPlaying());
            svcSleepThread(100000000);
        }
    }
};
}

int main() {
    nxlog::setQueueEnabled(false);
    Result rc = switch_service::initialize(core, HOMENX_MUSIC_SERVICE);
    if (R_FAILED(rc)) diagAbortWithResult(rc);
    core.configureCommands(true, SwitubeIpcCapability_Status | SwitubeIpcCapability_PlaybackControl |
        SwitubeIpcCapability_Queue | SwitubeIpcCapability_Search | SwitubeIpcCapability_Browsing, milliseconds());
    Thread thread{};
    rc = threadCreate(&thread, [](void*) { Music music; music.run(); }, nullptr,
            nullptr, 512 * 1024, 49, -2);
    if (R_SUCCEEDED(rc)) rc = threadStart(&thread);
    if (R_FAILED(rc)) diagAbortWithResult(rc);
    for (;;) {
        Waiter waiters[switch_service::MaxWaiters];
        const int count = switch_service::appendWaiters(waiters);
        int ready;
        if (R_SUCCEEDED(waitObjects(&ready, waiters, count, UINT64_MAX))) switch_service::poll();
    }
}
