#include "SwitifyClient.hpp"

#include "DebugLog.hpp"
#include "YtPlaylists.hpp"
#include "themeshop/ThemeHttp.hpp"

#include <nxui/third_party/stb/stb_image.h>
#include <nxui/third_party/stb/stb_image_write.h>
#include <switch.h>

#include <algorithm>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sys/stat.h>
#include <utility>

namespace switchu::switify {
namespace {

using Clock = std::chrono::steady_clock;

constexpr auto kActivePeriod = std::chrono::milliseconds(250);
constexpr auto kBackgroundPeriod = std::chrono::milliseconds(1000);
constexpr auto kLevelsPeriod = std::chrono::milliseconds(50);
constexpr auto kStartupGrace = std::chrono::seconds(25);
constexpr auto kCoverRetry = std::chrono::seconds(20);
constexpr std::size_t kMaxCoverBytes = 512 * 1024;
constexpr std::uint32_t kMaxBrowseItems = 64;
constexpr auto kBrowseAcceptTimeout = std::chrono::seconds(5);
// ponytail: tuning knobs. A call to the service answers in milliseconds; the
// longest honest wait for YouTube's worker is a playlist page (2 requests of
// at most 15 s each, plus a song's stream).
constexpr std::int64_t kIpcHungMs = 30'000;
constexpr auto kBeatHung = std::chrono::seconds(60);
constexpr std::int64_t kAutoRestartGapMs = 120'000; // a broken service never loops

std::int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        Clock::now().time_since_epoch()).count();
}

// The worker is inside a call to the service while one of these lives.
struct IpcScope {
    std::atomic<std::int64_t>& since;
    bool owner;
    explicit IpcScope(std::atomic<std::int64_t>& value)
        : since(value), owner(value.load() == 0) { if (owner) since = nowMs(); }
    ~IpcScope() { if (owner) since = 0; }
};

// Only each client's worker thread touches its session.
Service g_services[2]{};
Service* sessionOf(const Target& target) { return &g_services[target.youtube ? 1 : 0]; }

const char* stateName(ServiceState state) {
    switch (state) {
        case ServiceState::NotInstalled: return "not-installed";
        case ServiceState::NotRunning: return "not-running";
        case ServiceState::Starting: return "starting";
        case ServiceState::WaitingForCredentials: return "credentials";
        case ServiceState::Connecting: return "connecting";
        case ServiceState::Ready: return "ready";
    }
    return "?";
}

bool fileExists(const std::string& path) {
    struct stat info{};
    return stat(path.c_str(), &info) == 0 && info.st_size > 0;
}

std::vector<std::uint8_t> readFile(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) return {};
    std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
    if (bytes.size() > kMaxCoverBytes) bytes.clear();
    return bytes;
}

bool isJpeg(const std::vector<std::uint8_t>& bytes) {
    return bytes.size() >= 3 && bytes[0] == 0xFF && bytes[1] == 0xD8 && bytes[2] == 0xFF;
}

// YouTube's 4:3 picture holds a 16:9 one between black bands, a song's square
// art in its middle: that middle square is the cover.
std::vector<std::uint8_t> centreSquare(const std::vector<std::uint8_t>& bytes) {
    int width = 0, height = 0, channels = 0;
    stbi_uc* pixels = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()),
                                            &width, &height, &channels, 3);
    if (!pixels) return bytes;
    const int side = std::min(width, height * 3 / 4);
    const stbi_uc* first = pixels + ((height - side) / 2 * width + (width - side) / 2) * 3;
    for (int y = 1; y < side; ++y) // the square's rows, one after the other
        std::copy_n(first + y * width * 3, side * 3, const_cast<stbi_uc*>(first) + y * side * 3);
    std::vector<std::uint8_t> square;
    stbi_write_jpg_to_func([](void* out, void* data, int size) {
        auto* bytesOut = static_cast<std::vector<std::uint8_t>*>(out);
        const auto* from = static_cast<const std::uint8_t*>(data);
        bytesOut->insert(bytesOut->end(), from, from + size);
    }, &square, side, side, 3, first, 92);
    stbi_image_free(pixels);
    return square.empty() ? bytes : square;
}

void writeFileAtomically(const std::string& path, const std::vector<std::uint8_t>& bytes) {
    mkdir("sdmc:/config", 0755);
    mkdir("sdmc:/config/SwitchU", 0755);
    mkdir("sdmc:/config/SwitchU/cache", 0755);
    mkdir(kOwnCoverCacheDir, 0755);
    const std::string temporary = path + ".tmp";
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        if (!file.is_open()) return;
        file.write(reinterpret_cast<const char*>(bytes.data()),
                   static_cast<std::streamsize>(bytes.size()));
        if (!file.good()) {
            file.close();
            std::remove(temporary.c_str());
            return;
        }
    }
    std::remove(path.c_str());
    if (std::rename(temporary.c_str(), path.c_str()) != 0)
        std::remove(temporary.c_str());
}

// Atmosphere defers GetService for an unregistered name, which would block
// this thread until Switify starts. sm:AtmosphereHasService (65100) answers
// immediately.
bool serviceRegistered(const char* service) {
    std::uint8_t present = 0;
    const SmServiceName name = smEncodeName(service);
    if (R_FAILED(tipcDispatchInOut(smGetServiceSessionTipc(), 65100, name, present)))
        return false;
    return (present & 1) != 0;
}

} // namespace

void Client::start() {
    // stop() is final: HOME is shutting down.
    if (m_thread.joinable() || m_stop) return;
    m_thread = std::thread([this]() { run(); });
}

void Client::stop() {
    m_stop = true;
    if (!m_thread.joinable()) return;
    m_wake.notify_all();
    m_thread.join();
}

void Client::setDemand(Demand demand) {
    if (m_demand.exchange(demand) != demand && demand == Demand::Active)
        m_wake.notify_all();
}

void Client::setLevelsWanted(bool wanted) {
    if (m_levelsWanted.exchange(wanted) != wanted)
        m_wake.notify_all();
}

void Client::levels(float* out) const {
    std::lock_guard lock(m_mutex);
    for (std::size_t i = 0; i < m_levels.size(); ++i)
        out[i] = static_cast<float>(m_levels[i]) / 255.f;
}

void Client::pollLevels() {
    if (!m_connected) return;
    IpcScope inCall(m_ipcSince);
    std::array<std::uint8_t, kLevelBands> levels{};
    static bool firstRequest = true;
    if (firstRequest) DebugLog::log("%s first audio levels request", m_target.tag);
    if (R_FAILED(serviceDispatchOut(sessionOf(m_target),
            static_cast<std::uint32_t>(m_target.youtube ? IpcCommand::YtGetAudioLevels
                                                         : IpcCommand::GetAudioLevels), levels))) {
        m_levelsAvailable.store(false);
        DebugLog::log("%s this build has no audio levels", m_target.tag);
        return;
    }
    if (firstRequest) DebugLog::log("%s first audio levels received", m_target.tag);
    firstRequest = false;
    std::lock_guard lock(m_mutex);
    m_levels = levels;
}

NowPlaying Client::nowPlaying() const {
    std::lock_guard lock(m_mutex);
    return m_now;
}

PlayStatus Client::status() const {
    std::lock_guard lock(m_mutex);
    return m_now;
}

BrowsePage Client::browsePage() const {
    std::lock_guard lock(m_mutex);
    return m_browse;
}

std::shared_ptr<const Cover> Client::cover() const {
    std::lock_guard lock(m_mutex);
    return m_cover;
}

void Client::queue(Request request) {
    {
        std::lock_guard lock(m_mutex);
        m_requests.push_back(std::move(request));
    }
    m_wake.notify_all();
}

bool Client::pendingRequests() const {
    std::lock_guard lock(m_mutex);
    return !m_requests.empty();
}

void Client::send(IpcCommand command, std::uint32_t value) {
    Request request;
    request.command = command;
    request.value = value;
    queue(std::move(request));
}

void Client::browse(IpcCommand command, std::uint64_t generation,
                    std::uint32_t index, std::string query) {
    Request request;
    request.command = command;
    request.generation = generation;
    request.index = index;
    request.query = std::move(query);
    request.isBrowse = true;
    // Show "loading" at once instead of the previous page for one poll.
    // Playing an item keeps the page where it is.
    if (command != IpcCommand::BrowsePlay) {
        std::lock_guard lock(m_mutex);
        m_staleGeneration = m_browse.generation;
        m_awaitingBrowseSince = Clock::now();
        m_awaitingBrowse = true;
        m_browse.state = kBrowseLoading;
        m_browse.items.clear();
    }
    queue(std::move(request));
}

void Client::playUri(const std::string& uri, const std::string& name) {
    Request request;
    request.command = m_target.youtube ? IpcCommand::YtPlayPlaylist : IpcCommand::PlayUri;
    // "uri\nname": the name is Switify's label for what plays.
    request.query = m_target.youtube ? uri : uri + "\n" + name;
    request.isBrowse = true; // same wire shape; the browse page stays as it is
    queue(std::move(request));
}

void Client::readPlaylist(const std::string& key) {
    Request request;
    request.command = IpcCommand::YtPlayPlaylist;
    request.query = key;
    request.index = 1;
    request.isBrowse = true;
    queue(std::move(request));
}

PinInfo Client::pinInfo() const {
    std::lock_guard lock(m_mutex);
    return m_pin;
}

std::vector<std::string> Client::takeFetched() {
    std::lock_guard lock(m_mutex);
    return std::exchange(m_fetched, {});
}

void Client::fetchImage(std::string url, std::string path, bool onlyMissing) {
    Request request;
    request.isFetch = true;
    request.onlyMissing = onlyMissing;
    request.query = std::move(url);
    request.path = std::move(path);
    queue(std::move(request));
}

void Client::launchService() {
    Request request;
    request.isLaunch = true;
    queue(std::move(request));
}

void Client::restartService() {
    if (R_SUCCEEDED(pmshellInitialize())) {
        const Result rc = pmshellTerminateProgram(m_target.programId);
        pmshellExit();
        DebugLog::log("%s terminate rc=0x%X", m_target.tag, static_cast<unsigned>(rc));
    }
    Request request;
    request.isRestart = true;
    queue(std::move(request));
}

bool Client::claimAutoRestart() {
    const std::int64_t now = nowMs();
    std::int64_t last = m_autoRestartAt.load();
    return (last == 0 || now - last >= kAutoRestartGapMs) &&
           m_autoRestartAt.compare_exchange_strong(last, now);
}

void Client::watchdog() {
    const std::int64_t since = m_ipcSince.load();
    if (since == 0 || nowMs() - since < kIpcHungMs || !claimAutoRestart()) return;
    DebugLog::log("%s no answer for %lld ms: restarting it", m_target.tag,
                  static_cast<long long>(nowMs() - since));
    restartService();
}

bool Client::connect() {
    if (m_connected) return true;
    if (!serviceRegistered(m_target.serviceName)) return false;
    if (R_FAILED(smGetService(sessionOf(m_target), m_target.serviceName))) return false;
    m_connected = true;
    m_beatAt = Clock::now();
    m_levelsAvailable.store(true);
    m_coverQueueKey = ~0ull;
    DebugLog::log("%s connected", m_target.tag);
    return true;
}

void Client::disconnect() {
    if (!m_connected) return;
    serviceClose(sessionOf(m_target));
    m_connected = false;
    DebugLog::log("%s disconnected", m_target.tag);
}

void Client::execute(const Request& request) {
    if (request.isRestart) {
        // restartService() already stopped it; this waits for its service
        // name to go with the process (2 s at most), then starts it again.
        disconnect();
        for (int i = 0; i < 40 && serviceRegistered(m_target.serviceName); ++i)
            svcSleepThread(50'000'000);
        Request launch;
        launch.isLaunch = true;
        execute(launch);
        return;
    }
    if (request.isLaunch) {
        if (m_connected || serviceRegistered(m_target.serviceName)) return;
        Result rc = pmshellInitialize();
        if (R_SUCCEEDED(rc)) {
            NcmProgramLocation location{};
            location.program_id = m_target.programId;
            location.storageID = NcmStorageId_None;
            u64 pid = 0;
            rc = pmshellLaunchProgram(0, &location, &pid);
            pmshellExit();
        }
        DebugLog::log("%s launch rc=0x%X", m_target.tag, static_cast<unsigned>(rc));
        // An already-running process (still registering) also fails here;
        // either way the next polls report Starting until it registers.
        m_launchPending = true;
        m_launchedAt = Clock::now();
        return;
    }

    if (request.isFetch) {
        if (request.onlyMissing && fileExists(request.path)) return;
        // Plain HTTPS: Switify does not have to be running.
        try {
            auto bytes = themeshop::http::getBytes(request.query, {}, {}, [this]() {
                return m_stop.load();
            });
            if (isJpeg(bytes) && bytes.size() <= kMaxCoverBytes) {
                if (m_target.youtube) bytes = centreSquare(bytes);
                std::error_code error;
                std::filesystem::create_directories(
                    std::filesystem::path(request.path).parent_path(), error);
                writeFileAtomically(request.path, bytes);
                std::lock_guard lock(m_mutex);
                m_fetched.push_back(request.path);
            } else {
                DebugLog::log("%s picture refused (%zu bytes)", m_target.tag, bytes.size());
            }
        } catch (const std::exception& error) {
            DebugLog::log("%s picture download failed: %s", m_target.tag, error.what());
        }
        return;
    }

    if (!connect()) return;
    IpcScope inCall(m_ipcSince);
    Result rc = 0;
    auto id = static_cast<std::uint32_t>(request.command);
    if (m_target.youtube) {
        // Its Play does nothing, and 39 is a different command there.
        if (request.command == IpcCommand::Play)
            id = static_cast<std::uint32_t>(IpcCommand::YtResume);
        if (request.command == IpcCommand::ReloadCurrent)
            id = static_cast<std::uint32_t>(IpcCommand::YtReload);
        if (request.isBrowse) {
            // The queue is a page of ours (pollQueuePage); playing from it
            // goes by the queue's revision, which that page carries.
            const bool playFromQueue = m_queuePage && request.command == IpcCommand::BrowsePlay;
            if (request.command == IpcCommand::BrowseQueue) {
                m_queuePage = true;
                return;
            }
            if (playFromQueue) id = static_cast<std::uint32_t>(IpcCommand::YtPlayQueueItem);
            else if (request.command != IpcCommand::BrowsePlay &&
                     request.command != IpcCommand::YtPlayPlaylist) m_queuePage = false;
        }
    }
    if (request.isBrowse) {
        if (request.command != IpcCommand::BrowsePlay &&
            request.command != IpcCommand::PlayUri &&
            request.command != IpcCommand::YtPlayPlaylist && !m_queuePage) {
            // The page the service shows now is not the answer, whatever this
            // client last read (nothing, in a menu that has just started).
            IpcBrowseHeader header{};
            if (R_SUCCEEDED(serviceDispatchOut(sessionOf(m_target),
                    static_cast<std::uint32_t>(IpcCommand::GetBrowseHeader), header)) &&
                header.structSize == sizeof(header)) {
                std::lock_guard lock(m_mutex);
                m_staleGeneration = header.generation;
            }
        }
        IpcBrowseRequest body{};
        body.generation = request.generation;
        body.index = request.index;
        request.query.copy(body.query, sizeof(body.query) - 1);
        rc = serviceDispatchIn(sessionOf(m_target), id, body);
    } else if (request.command == IpcCommand::SetVolume ||
               request.command == IpcCommand::Seek ||
               request.command == IpcCommand::SetShuffle ||
               request.command == IpcCommand::SetRepeatMode ||
               (m_target.youtube && (request.command == IpcCommand::YtFavoritePlaylist ||
                                     request.command == IpcCommand::YtMoveQueueItem))) {
        rc = serviceDispatchIn(sessionOf(m_target), id, request.value);
    } else {
        rc = serviceDispatch(sessionOf(m_target), id);
    }
    // The official Switify does not know it: the best it can do is carry on.
    if (R_FAILED(rc) && request.command == IpcCommand::ReloadCurrent)
        rc = serviceDispatch(sessionOf(m_target), static_cast<std::uint32_t>(IpcCommand::Play));
    if (R_FAILED(rc)) {
        DebugLog::log("%s command %u failed rc=0x%X", m_target.tag, static_cast<unsigned>(id),
                      static_cast<unsigned>(rc));
        // A control rejection (module 0x1A0 range) keeps the session; a
        // transport error means the service went away.
        if (R_MODULE(rc) == Module_Libnx || R_MODULE(rc) == Module_Kernel)
            disconnect();
    }
}

void Client::pollStatus() {
    IpcScope inCall(m_ipcSince);
    NowPlaying now;
    IpcStatus status{};
    const bool ok = connect() &&
        R_SUCCEEDED(serviceDispatchOut(sessionOf(m_target),
            static_cast<std::uint32_t>(IpcCommand::GetStatus), status)) &&
        status.structSize == sizeof(status) && status.abiVersion == 1;

    if (!ok) {
        disconnect();
        m_installed = fileExists(m_target.exefsPath);
        if (m_launchPending && Clock::now() - m_launchedAt < kStartupGrace)
            now.state = ServiceState::Starting;
        else
            now.state = m_installed ? ServiceState::NotRunning : ServiceState::NotInstalled;
    } else {
        m_launchPending = false;
        if (m_target.youtube) {
            if (status.monotonicMs != m_beat) {
                m_beat = status.monotonicMs;
                m_beatAt = Clock::now();
            } else if (Clock::now() - m_beatAt > kBeatHung && claimAutoRestart()) {
                // It answers, but its worker stopped: what it says is old.
                DebugLog::log("%s status frozen: restarting it", m_target.tag);
                restartService();
                return;
            }
        }
        switch (status.serviceState) {
            case 1: case 2: now.state = ServiceState::WaitingForCredentials; break;
            case 4: now.state = ServiceState::Ready; break;
            case 5: case 6: now.state = ServiceState::NotRunning; break;
            default: now.state = ServiceState::Connecting; break;
        }
        now.hasTrack = (status.flags & kStatusFlagHasTrack) != 0;
        // Buffering (1) counts as playing so labels do not flicker.
        now.playing = now.hasTrack &&
            (status.playbackState == 1 || status.playbackState == 2);
        now.shuffle = (status.flags & kStatusFlagShuffle) != 0;
        now.canSeek = (status.flags & kStatusFlagCanSeek) != 0;
        now.reloading = (status.flags & kStatusFlagReloading) != 0;
        now.refused = !m_target.youtube && (status.flags & kStatusFlagRefused) != 0;
        now.loading = now.hasTrack && status.playbackState == 1;
        if (m_target.youtube) {
            if (status.queueIndex != m_queueIndex || status.reserved0 != m_queueRevision)
                DebugLog::log("%s queue %u -> %u of %u (rev %u)", m_target.tag, m_queueIndex,
                              status.queueIndex, status.queueCount, status.reserved0);
            // It never leaves Booting, and bit 8 is its auto-next there.
            now.state = ServiceState::Ready;
            now.reloading = false;
            now.playlistFailed = status.lastResult == kResultPlaylistFailed;
            m_queueIndex = status.queueIndex;
            m_queueCount = status.queueCount;
            m_queueRevision = status.reserved0;
        }
        now.repeat = menuRepeatFromFlags(status.flags);
        now.positionMs = status.positionMs;
        now.durationMs = status.durationMs;
        now.volumePermille = std::min<std::uint32_t>(status.volumePermille, 1000);
        if (now.hasTrack) {
            now.title = boundedString(status.title);
            now.artist = boundedString(status.artist);
            now.album = boundedString(status.album);
        }
    }

    std::lock_guard lock(m_mutex);
    if (now.state != m_now.state)
        DebugLog::log("%s state %s -> %s", m_target.tag, stateName(m_now.state), stateName(now.state));
    m_now = std::move(now);
}

void Client::pollBrowse() {
    if (!m_connected) return;
    IpcScope inCall(m_ipcSince);
    if (m_queuePage) {
        pollQueuePage();
        return;
    }
    IpcBrowseHeader header{};
    if (R_FAILED(serviceDispatchOut(sessionOf(m_target),
            static_cast<std::uint32_t>(IpcCommand::GetBrowseHeader), header)) ||
        header.structSize != sizeof(header) || header.abiVersion != 1)
        return;

    {
        std::lock_guard lock(m_mutex);
        if (m_awaitingBrowse) {
            // Until the service starts the requested page it still reports the
            // previous one; showing it again would look like the press failed.
            if (header.generation == m_staleGeneration &&
                Clock::now() - m_awaitingBrowseSince < kBrowseAcceptTimeout)
                return;
            m_awaitingBrowse = false;
        }
        if (header.generation == m_browse.generation && header.state == m_browse.state &&
            header.itemCount == m_browse.items.size() && header.state != kBrowseLoading)
            return;
    }

    BrowsePage page;
    page.generation = header.generation;
    page.state = header.state;
    page.depth = header.depth;
    page.allPlaylists = !m_target.youtube && (header.flags & kBrowseFlagAllPlaylists) != 0;
    page.title = boundedString(header.title);
    page.subtitle = boundedString(header.subtitle);
    page.message = boundedString(header.message);
    if (header.state == kBrowseError)
        DebugLog::log("%s page error: \"%s\" (%s): %s", m_target.tag, page.title.c_str(),
                      page.subtitle.c_str(), page.message.c_str());
    if (header.state == kBrowseReady) {
        const std::uint32_t count = std::min(header.itemCount, kMaxBrowseItems);
        page.items.reserve(count);
        for (std::uint32_t index = 0; index < count; ++index) {
            IpcBrowseItem item{};
            if (R_FAILED(serviceDispatchInOut(sessionOf(m_target),
                    static_cast<std::uint32_t>(IpcCommand::GetBrowseItem), index, item)) ||
                item.generation != header.generation)
                return; // The page moved on; the next poll reads the new one.
            BrowseItem entry;
            entry.track = item.kind == kBrowseKindTrack;
            entry.kind = item.kind;
            entry.name = boundedString(item.name);
            entry.subtitle = boundedString(item.subtitle);
            entry.detail = boundedString(item.detail);
            entry.durationMs = item.durationMs;
            // A collection's URI and picture, for pinning it. The official
            // Switify rejects the commands: asked once, then never again.
            if (m_pinCommands && !entry.track && item.kind != kBrowseKindSection) {
                for (const bool image : {false, true}) {
                    IpcBrowseText text{};
                    const Result rc = serviceDispatchInOut(sessionOf(m_target),
                        static_cast<std::uint32_t>(image ? IpcCommand::GetBrowseItemImage
                                                         : IpcCommand::GetBrowseItemUri),
                        index, text);
                    if (R_FAILED(rc)) {
                        if (R_MODULE(rc) == kControlResultModule) {
                            m_pinCommands = false;
                            DebugLog::log("%s this build cannot pin playlists", m_target.tag);
                        }
                        break;
                    }
                    if (text.structSize != sizeof(text) || text.generation != header.generation)
                        break;
                    (image ? entry.imageUrl : entry.uri) = boundedString(text.text);
                }
            }
            page.items.push_back(std::move(entry));
        }
    }
    std::lock_guard lock(m_mutex);
    m_browse = std::move(page);
}

void Client::pollQueuePage() {
    {
        std::lock_guard lock(m_mutex);
        if (!m_awaitingBrowse && m_browse.state == kBrowseReady &&
            m_browse.generation == m_queueRevision && m_browse.items.size() ==
                std::min(m_queueCount, kMaxBrowseItems)) {
            for (std::size_t i = 0; i < m_browse.items.size(); ++i)
                m_browse.items[i].current = i == m_queueIndex;
            return;
        }
    }
    BrowsePage page;
    page.generation = m_queueRevision;
    page.state = kBrowseReady;
    const std::uint32_t count = std::min(m_queueCount, kMaxBrowseItems);
    for (std::uint32_t index = 0; index < count; ++index) {
        IpcBrowseItem item{};
        if (R_FAILED(serviceDispatchInOut(sessionOf(m_target),
                static_cast<std::uint32_t>(IpcCommand::GetQueueItem), index, item)) ||
            item.generation != m_queueRevision)
            return; // it changed meanwhile: the next poll
        BrowseItem entry;
        entry.track = true;
        entry.kind = kBrowseKindTrack;
        entry.current = index == m_queueIndex;
        entry.name = boundedString(item.name);
        entry.subtitle = boundedString(item.subtitle);
        entry.durationMs = item.durationMs;
        page.items.push_back(std::move(entry));
    }
    std::lock_guard lock(m_mutex);
    m_awaitingBrowse = false;
    m_browse = std::move(page);
}

// The video's own picture: the queue item's detail is its id. Downloads
// ("native:", "switube:") have none.
std::string Client::youtubeCoverUrl() {
    const std::uint64_t key = (static_cast<std::uint64_t>(m_queueRevision) << 32) | m_queueIndex;
    if (key == m_coverQueueKey) return m_youtubeCoverUrl;
    IpcScope inCall(m_ipcSince);
    IpcBrowseItem item{};
    if (R_FAILED(serviceDispatchInOut(sessionOf(m_target),
            static_cast<std::uint32_t>(IpcCommand::GetQueueItem), m_queueIndex, item)) ||
        item.generation != m_queueRevision)
        return m_youtubeCoverUrl; // a new queue (a playlist started): read once the status has it
    m_coverQueueKey = key;
    const std::string id = boundedString(item.detail);
    m_youtubeCoverUrl = ytlists::coverUrl(id);
    return m_youtubeCoverUrl;
}

void Client::pollPin() {
    if (!m_connected || !m_pinCommands) return;
    IpcScope inCall(m_ipcSince);
    const auto ask = [this](std::uint32_t what, IpcBrowseText& text) {
        const Result rc = serviceDispatchInOut(sessionOf(m_target),
            static_cast<std::uint32_t>(IpcCommand::GetPinInfo), what, text);
        if (R_FAILED(rc) && R_MODULE(rc) == kControlResultModule)
            m_pinCommands = false;
        return R_SUCCEEDED(rc) && text.structSize == sizeof(text);
    };
    IpcBrowseText text{};
    if (!ask(kPinInfoUri, text)) return;
    PinInfo info;
    info.state = text.kind;
    info.current = (text.flags & kPinFlagCurrent) != 0;
    info.uri = boundedString(text.text);
    if (info.state == kPinStarted) {
        if (ask(kPinInfoName, text)) info.name = boundedString(text.text);
        if (ask(kPinInfoImage, text)) info.imageUrl = boundedString(text.text);
    }
    std::lock_guard lock(m_mutex);
    m_pin = std::move(info);
}

void Client::pollCover(bool hasTrack) {
    std::string url;
    if (hasTrack && m_target.youtube) {
        if (m_connected) url = youtubeCoverUrl();
    } else if (hasTrack) {
        std::ifstream file(kArtworkUrlPath);
        if (file.is_open()) url.assign(std::istreambuf_iterator<char>(file), {});
    }
    if (url == m_coverUrl) return;
    if (url.empty()) {
        m_coverUrl.clear();
        std::lock_guard lock(m_mutex);
        m_cover.reset();
        return;
    }
    if (url == m_failedCoverUrl && Clock::now() < m_coverRetryAt) return;

    std::vector<std::uint8_t> bytes = readFile(switifyCoverPath(url));
    if (!isJpeg(bytes)) bytes = readFile(ownCoverPath(url));
    if (!isJpeg(bytes) && url.rfind("http", 0) == 0) {
        // The song changed already: no cover beats the last song's while this one downloads.
        if (!m_coverUrl.empty()) {
            m_coverUrl.clear();
            std::lock_guard lock(m_mutex);
            m_cover.reset();
        }
        try {
            // Abort as soon as a control command is waiting: covers are nice
            // to have, play/pause must stay responsive.
            bytes = themeshop::http::getBytes(url, {}, {}, [this]() {
                return m_stop.load() || pendingRequests();
            });
            if (isJpeg(bytes) && bytes.size() <= kMaxCoverBytes)
                writeFileAtomically(ownCoverPath(url), bytes);
        } catch (const std::exception& error) {
            DebugLog::log("%s cover download failed: %s", m_target.tag, error.what());
            bytes.clear();
        }
    }
    if (!isJpeg(bytes)) {
        m_failedCoverUrl = url;
        m_coverRetryAt = Clock::now() + kCoverRetry;
        return;
    }

    if (m_target.youtube) bytes = centreSquare(bytes);
    auto cover = std::make_shared<Cover>();
    cover->key = url;
    int width = 0, height = 0, channels = 0;
    if (stbi_uc* pixels = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()),
                                                &width, &height, &channels, 4)) {
        const float scale = std::min(1.f, static_cast<float>(kCoverDecodeSide) /
                                              static_cast<float>(std::max(width, height)));
        cover->width = std::max(1, static_cast<int>(width * scale));
        cover->height = std::max(1, static_cast<int>(height * scale));
        cover->rgba.resize(static_cast<std::size_t>(cover->width) * cover->height * 4);
        for (int y = 0; y < cover->height; ++y) {
            const int sy = y * height / cover->height;
            for (int x = 0; x < cover->width; ++x) {
                const int sx = x * width / cover->width;
                std::copy_n(pixels + (static_cast<std::size_t>(sy) * width + sx) * 4, 4,
                            cover->rgba.data() +
                                (static_cast<std::size_t>(y) * cover->width + x) * 4);
            }
        }
        stbi_image_free(pixels);
    }
    cover->bytes = std::move(bytes);
    m_coverUrl = url;
    std::lock_guard lock(m_mutex);
    m_cover = std::move(cover);
}

void Client::run() {
    DebugLog::log("%s worker started", m_target.tag);
    auto nextFullPoll = Clock::now();
    while (!m_stop) {
        std::vector<Request> requests;
        {
            std::lock_guard lock(m_mutex);
            requests.swap(m_requests);
        }
        for (const auto& request : requests)
            execute(request);

        const bool active = m_demand.load() == Demand::Active;
        const auto period = active ? std::chrono::milliseconds(kActivePeriod)
                                   : std::chrono::milliseconds(kBackgroundPeriod);
        if (!requests.empty() || Clock::now() >= nextFullPoll) {
            pollStatus();
            if (active) pollBrowse();
            pollCover(status().hasTrack);
            if (m_pinWatch.load()) pollPin();
            nextFullPoll = Clock::now() + period;
        }

        // Faster than the status, and only while bars are on screen.
        const bool wanted = m_levelsWanted.load();
        const bool polling = wanted && m_levelsAvailable.load();
        if (polling) pollLevels();

        std::unique_lock lock(m_mutex);
        m_wake.wait_for(lock, polling ? kLevelsPeriod : period, [this, wanted]() {
            return m_stop.load() || !m_requests.empty() || m_levelsWanted.load() != wanted;
        });
    }
    disconnect();
    DebugLog::log("%s worker stopped", m_target.tag);
}

} // namespace switchu::switify
