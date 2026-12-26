#pragma once

#include "SwitifyProtocol.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// Client for the Switify background service. Every IPC call, SD read, cover
// download and JPEG decode happens on one worker thread, so a stuck or absent
// service can never freeze HOME. The UI only reads snapshots and queues
// commands.
namespace switchu::switify {

enum class ServiceState : std::uint8_t {
    NotInstalled,
    NotRunning,
    Starting,
    WaitingForCredentials,
    Connecting,
    Ready,
};

// The flags alone: what the per-frame checks read, without the strings.
struct PlayStatus {
    ServiceState state = ServiceState::NotRunning;
    bool hasTrack = false;
    bool playing = false;
    bool shuffle = false;
    bool canSeek = false;
    bool reloading = false; // waiting for the connection to load the song again
    bool refused = false;   // Spotify does not hand over the song's sound
    bool loading = false;   // a song picked, its audio not there yet
    bool playlistFailed = false; // YouTube: the last one asked for could not be read
    int repeat = 0; // SwitchU MusicRepeatMode numbering

    bool controllable() const { return state == ServiceState::Ready; }
};

struct NowPlaying : PlayStatus {
    std::uint32_t positionMs = 0;
    std::uint32_t durationMs = 0;
    std::uint32_t volumePermille = 0;
    std::string title;
    std::string artist;
    std::string album; // YouTube's: which playlist it is from (playlistMark)
};

struct BrowseItem {
    bool track = false;
    bool current = false; // YouTube's queue: what plays now
    std::uint32_t kind = 0; // kBrowseKind*
    std::string name;
    std::string subtitle;
    std::string detail;
    std::uint32_t durationMs = 0;
    // Collections only, and only from our Switify build: what pins one.
    std::string uri;
    std::string imageUrl;
};

// What became of the last playUri().
struct PinInfo {
    std::uint32_t state = kPinIdle;
    bool current = false; // it is what plays now
    std::string uri;
    std::string name;     // as Spotify has them now (once started)
    std::string imageUrl;
};

struct BrowsePage {
    std::uint64_t generation = 0;
    std::uint32_t state = kBrowseIdle;
    std::uint32_t depth = 0;
    bool allPlaylists = false; // kBrowseFlagAllPlaylists
    std::string title;
    std::string subtitle;
    std::string message;
    std::vector<BrowseItem> items;
};

struct Cover {
    std::string key;                 // artwork URL
    std::vector<std::uint8_t> bytes; // encoded JPEG
    std::vector<std::uint8_t> rgba;  // decoded, at most kCoverDecodeSide
    int width = 0;
    int height = 0;
};

// Which service: Switify (Spotify), or SwitchU's YouTube Music module, which
// speaks the same protocol (see SwitifyProtocol.hpp for where they part).
struct Target {
    const char* serviceName;
    std::uint64_t programId;
    const char* exefsPath;
    const char* tag; // log prefix
    bool youtube;
};
inline constexpr Target kSwitifyTarget{kServiceName, kProgramId, kExefsPath, "[switify]", false};
inline constexpr Target kYouTubeTarget{"swuytm", 0x420000000059544DULL,
    "sdmc:/atmosphere/contents/420000000059544D/exefs.nsp", "[ytmusic]", true};

class Client {
public:
    static constexpr int kCoverDecodeSide = 256;

    enum class Demand : std::uint8_t { Background, Active };

    // YouTube has no levels and no pins: both are off from the start.
    explicit Client(const Target& target = kSwitifyTarget)
        : m_target(target), m_levelsAvailable(true), m_pinCommands(!target.youtube) {}
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;
    ~Client() { stop(); }

    void start();
    void stop();
    void setDemand(Demand demand);

    // The bars. Levels need our Switify build: with the official one the first
    // request fails and levelsAvailable() turns false.
    static constexpr int kLevelBands = 32;
    void setLevelsWanted(bool wanted);
    bool levelsAvailable() const { return m_levelsAvailable.load(); }
    void levels(float* out) const;

    NowPlaying nowPlaying() const;
    PlayStatus status() const;
    BrowsePage browsePage() const;
    bool queuePage() const { return m_queuePage; } // YouTube: the queue is what the page shows
    std::shared_ptr<const Cover> cover() const;

    void send(IpcCommand command, std::uint32_t value = 0);
    void browse(IpcCommand command, std::uint64_t generation = 0,
                std::uint32_t index = 0, std::string query = {});
    void launchService();
    // Stops the service's process and starts it again (when it hangs). The
    // stop happens on the calling thread: a worker stuck in a call to the
    // service gets its answer (an error) once the process is gone.
    void restartService();
    // From the UI thread, often: restarts a service that stopped answering.
    void watchdog();

    // A pinned playlist (album, artist). Needs our Switify build. YouTube's
    // goes by its key; readPlaylist only looks at it, so its file on the SD
    // says which song's picture is its cover.
    void playUri(const std::string& uri, const std::string& name);
    void readPlaylist(const std::string& key);
    void setPinWatch(bool wanted) { m_pinWatch.store(wanted); }
    PinInfo pinInfo() const;
    // A picture to a file (JPEG, at most 512 KiB), or only if it has none; and
    // those that arrived since the last time.
    void fetchImage(std::string url, std::string path, bool onlyMissing);
    std::vector<std::string> takeFetched();

private:
    struct Request {
        IpcCommand command = IpcCommand::GetStatus;
        std::uint32_t value = 0;
        std::uint64_t generation = 0;
        std::uint32_t index = 0;
        std::string query;
        bool isBrowse = false;
        bool isLaunch = false;
        bool isRestart = false;
        bool isFetch = false; // query: URL, path: the file
        bool onlyMissing = false;
        std::string path;
    };

    void run();
    void queue(Request request);
    bool pendingRequests() const;
    bool connect();
    void disconnect();
    void execute(const Request& request);
    void pollStatus();
    void pollBrowse();
    void pollCover(bool hasTrack);
    void pollLevels();
    void pollPin();
    void pollQueuePage();
    std::string youtubeCoverUrl();
    bool claimAutoRestart();

    const Target m_target;
    mutable std::mutex m_mutex;
    std::condition_variable m_wake;
    std::thread m_thread;
    std::atomic<bool> m_stop{false};
    std::atomic<Demand> m_demand{Demand::Background};
    std::atomic<bool> m_levelsWanted{false};
    std::atomic<bool> m_levelsAvailable;
    std::array<std::uint8_t, kLevelBands> m_levels{};
    std::vector<Request> m_requests;
    std::vector<std::string> m_fetched;
    NowPlaying m_now;
    BrowsePage m_browse;
    std::shared_ptr<const Cover> m_cover;
    PinInfo m_pin;
    std::atomic<bool> m_pinWatch{false};
    bool m_awaitingBrowse = false;
    std::uint64_t m_staleGeneration = 0;
    std::chrono::steady_clock::time_point m_awaitingBrowseSince{};
    // When the worker went into a call to the service (ms, 0: not in one).
    std::atomic<std::int64_t> m_ipcSince{0};
    std::atomic<std::int64_t> m_autoRestartAt{0};

    // Worker-only state.
    bool m_connected = false;
    bool m_installed = false;
    std::chrono::steady_clock::time_point m_launchedAt{};
    bool m_launchPending = false;
    // YouTube's status time moves every 100 ms while its worker runs.
    std::uint64_t m_beat = 0;
    std::chrono::steady_clock::time_point m_beatAt{};
    bool m_pinCommands; // false once Switify says it does not know them
    // YouTube only: its queue (the status' index, count and revision), shown as
    // a browse page of our own, and the cover of what plays.
    std::atomic<bool> m_queuePage{false}; // set by the worker, read by the menu
    std::uint32_t m_queueIndex = 0, m_queueCount = 0, m_queueRevision = 0;
    std::uint64_t m_coverQueueKey = ~0ull;
    std::string m_youtubeCoverUrl;
    std::string m_coverUrl;
    std::string m_failedCoverUrl;
    std::chrono::steady_clock::time_point m_coverRetryAt{};
};

} // namespace switchu::switify
