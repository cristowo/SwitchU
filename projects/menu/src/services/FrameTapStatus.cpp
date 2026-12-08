#include "FrameTapStatus.hpp"

#include <nxui/core/ThreadPool.hpp>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <thread>

namespace switchu::services {

namespace {

// FT's flag files are checked on a worker thread. fopen shares one SD session
// with the icon/image workers, so on the UI thread even a miss could wait
// behind a whole read of theirs: the recurring 15-25 ms HOME hitches.
struct SdFlags {
    std::atomic<bool> fast{false};        // 100 ms instead of 500 ms
    std::atomic<bool> needHeadroom{false};
    std::atomic<unsigned> needHeadroomMb{0};
    std::atomic<bool> captureRemount{false};
    std::atomic<bool> forceLight{false};
    std::atomic<unsigned> clearGen{0};    // bumped when the UI deletes a flag file
};
SdFlags g_flags;

bool fileExists(const char* path) {
    FILE* f = std::fopen(path, "rb");
    if (!f)
        return false;
    std::fclose(f);
    return true;
}

void sdFlagLoop() {
    nxui::moveToWorkerCores();
    u64 forceCheckedAt = 0;
    for (;;) {
        const unsigned gen = g_flags.clearGen.load();
        bool need = false;
        unsigned mb = 0;
        if (FILE* f = std::fopen(FrameTapStatus::kNeedHeadroomFile, "rb")) {
            need = true;
            if (std::fscanf(f, "%u", &mb) != 1)
                mb = 0;
            std::fclose(f);
        }
        const bool remount = fileExists(FrameTapStatus::kCaptureRemountFile);
        // A UI delete in between means what we read may predate it.
        if (g_flags.clearGen.load() == gen) {
            g_flags.needHeadroomMb = mb;
            g_flags.needHeadroom = need;
            g_flags.captureRemount = remount;
        }
        // Debug flag: every 5 s is plenty.
        const u64 now = armGetSystemTick();
        if (forceCheckedAt == 0 || armTicksToNs(now - forceCheckedAt) >= 5'000'000'000ULL) {
            forceCheckedAt = now;
            g_flags.forceLight = fileExists(FrameTapStatus::kForceLightPath);
        }
        svcSleepThread(g_flags.fast ? 100'000'000LL : 500'000'000LL);
    }
}

void startSdFlagWatcher() {
    static std::atomic<bool> started{false};
    if (!started.exchange(true))
        std::thread(sdFlagLoop).detach(); // ponytail: lives as long as the process
}

// sm defers GetService for a name nobody has registered: the call blocks until
// the service appears. Without Frame Tap installed that is forever, and the
// first probe runs at the top of WiiUMenuApp::onCreate, so HOME hangs on a
// black screen before its first frame. Ask Atmosphere's sm whether "sftap"
// exists first (tipc 65100, the same call libstratosphere's
// smAtmosphereHasService makes; libnx no longer ships it) and treat any
// failure as "not installed".
bool sftapRegistered() {
    u8 has = 0;
    const SmServiceName name = smEncodeName("sftap");
    const Result rc = tipcDispatchInOut(smGetServiceSessionTipc(), 65100, name, has);
    return R_SUCCEEDED(rc) && (has & 1) != 0;
}

} // namespace

bool FrameTapStatus::asksCaptureRemount() {
    return g_flags.captureRemount;
}

void FrameTapStatus::clearCaptureRemountAsk() {
    ++g_flags.clearGen;
    g_flags.captureRemount = false;
    std::remove(kCaptureRemountFile);
}

void FrameTapStatus::pollNeedHeadroomFile() {
    if (!g_flags.needHeadroom)
        return;
    m_needsHeadroom = true;
    if (m_headroomNeedMb == 0) {
        const unsigned mb = g_flags.needHeadroomMb;
        m_headroomNeedMb = mb > 0 ? mb : 30;
    }
}

bool FrameTapStatus::refresh() {
    m_forceLight = g_flags.forceLight;

    if (!m_serviceOpen) {
        m_retryAccumMs = 0.f;
        Service svc{};
        const Result rc = sftapRegistered() ? smGetService(&svc, "sftap")
                                            : MAKERESULT(Module_Libnx, LibnxError_NotFound);
        if (R_FAILED(rc)) {
            m_available = false;
            m_viewerConnected = m_forceLight;
            m_needsHeadroom = false;
            m_headroomNeedMb = 0;
            m_status = {};
            pollNeedHeadroomFile();
            return false;
        }
        m_service = svc;
        m_serviceOpen = true;
    }

    StreamStatus st{};
    const Result rc = serviceDispatchOut(&m_service, 0, st);
    if (R_FAILED(rc)) {
        serviceClose(&m_service);
        m_service = {};
        m_serviceOpen = false;
        m_available = false;
        m_viewerConnected = m_forceLight;
        m_needsHeadroom = false;
        m_headroomNeedMb = 0;
        m_status = {};
        pollNeedHeadroomFile();
        return false;
    }

    m_available = true;
    m_status = st;
    const bool netViewer = (st.reserved3 & kReserved3NetViewer) != 0;
    const bool streaming = st.state == LiveState_Streaming;
    // Net viewer bit is durable; Streaming covers USB / older FT. Also treat
    // WaitViewer with the net bit as connected (viewer present, not yet live).
    m_viewerConnected = m_forceLight || netViewer || streaming;
    m_needsHeadroom = (st.reserved3 & kReserved3NeedHeadroom) != 0;
    m_headroomNeedMb = 0;
    if (m_needsHeadroom) {
        // Requested MB via GetDonorCap (cmd 13) — not shot_fails (overlay/app).
        std::uint32_t mb = 0;
        if (R_SUCCEEDED(serviceDispatchOut(&m_service, 13, mb)) && mb > 0)
            m_headroomNeedMb = mb;
        else
            pollNeedHeadroomFile();
        if (m_headroomNeedMb == 0)
            m_headroomNeedMb = 30;
    } else {
        pollNeedHeadroomFile();
    }
    return true;
}

bool FrameTapStatus::probe(float dtSeconds, float pollIntervalMs) {
    startSdFlagWatcher();
    g_flags.fast = pollIntervalMs <= 150.f;
    m_pollAccumMs += dtSeconds * 1000.f;
    // File fallback must not wait on sftap open/backoff — FT often writes
    // need_headroom while detach-on-home briefly drops the service. Free now:
    // the watcher thread does the SD reads.
    if (!m_needsHeadroom)
        pollNeedHeadroomFile();
    if (!m_serviceOpen) {
        // Back off when FT is absent so we do not spam smGetService every frame.
        // Cap at pollIntervalMs so cold-boot remount (100ms poll) can catch FT
        // the moment sftap appears — before the viewer→seed race.
        m_retryAccumMs += dtSeconds * 1000.f;
        const float retryMs = pollIntervalMs > 0.f ? pollIntervalMs : 500.f;
        if (m_retryAccumMs < retryMs && m_pollAccumMs < pollIntervalMs)
            return false;
        m_retryAccumMs = 0.f;
        m_pollAccumMs = 0.f;
        return refresh();
    }
    if (m_pollAccumMs < pollIntervalMs)
        return false;
    m_pollAccumMs = 0.f;
    return refresh();
}

bool FrameTapStatus::ackHeadroom(std::uint32_t freeKb) {
    // File fallback when FT is old / service briefly unavailable.
    ++g_flags.clearGen;
    g_flags.needHeadroom = false;
    std::remove(kNeedHeadroomFile);
    {
        FILE* f = std::fopen(kHeadroomReadyFile, "wb");
        if (f) {
            std::fprintf(f, "%u\n", freeKb);
            std::fclose(f);
        }
    }

    if (!m_serviceOpen) {
        Service svc{};
        if (!sftapRegistered() || R_FAILED(smGetService(&svc, "sftap")))
            return false;
        m_service = svc;
        m_serviceOpen = true;
    }
    const Result rc = serviceDispatchIn(&m_service, 15, freeKb);
    if (R_FAILED(rc)) {
        serviceClose(&m_service);
        m_service = {};
        m_serviceOpen = false;
        return false;
    }
    m_needsHeadroom = false;
    return true;
}

} // namespace switchu::services
