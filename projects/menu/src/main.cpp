
#include <cerrno>
#include "core/WiiUMenuApp.hpp"
#include "core/DebugLog.hpp"
#include "core/Config.hpp"
#include "core/ConfigBackup.hpp"
#include "tutorial/TutorialActivity.hpp"
#include "screen_fit.hpp"
#include "usb/Mtp.hpp"
#include "services/SystemTime.hpp"
#include <nxui/Application.hpp>
#include <nxui/core/GpuDevice.hpp>
#include <fmt/format.h>
#ifdef SWITCHU_MENU
#include <nxui/core/Renderer.hpp>
#include <switchu/sd_commit.hpp>
#include <switchu/smi_protocol.hpp>
#include <switchu/file_log.hpp>
#endif
#include <switch.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <iterator>
#ifdef SWITCHU_MENU
#include <cstring>
#endif
#include <memory>
#include <malloc.h>

namespace {
constexpr size_t kMenuAppletHeapSize = 224u * 1024u * 1024u;
}

extern "C" {
#ifdef SWITCHU_HOMEBREW
    u32 __nx_applet_type = AppletType_Application;

    size_t __nx_heap_size = 0xD000000;
#else
    u32 __nx_applet_type = AppletType_LibraryApplet;
    u32 __nx_fs_num_sessions = 1;

    size_t __nx_heap_size = kMenuAppletHeapSize;

    TimeServiceType __nx_time_service_type = TimeServiceType_Menu;

    void __libnx_init_time(void);

    void __nx_win_init(void);
    void __nx_win_exit(void);

    // Weak in libnx (0): __nx_win_init opens this layer instead of creating one.
    extern u64 __nx_vi_layer_id;
#endif
}

namespace switchu::menu {

#ifdef SWITCHU_HOMEBREW
bool initScreenFitLayer(std::uint64_t) { return false; }
bool applyScreenUnderscan(int) { return true; }
bool applyHomeOrientation(HomeOrientation) { return true; }
bool isConsoleDocked() { return appletGetOperationMode() == AppletOperationMode_Console; }
std::uint32_t readTvUnderscan() { return 0; }
void requestTvOutputRefresh() {}
void updateTvOutput() {}
#else
namespace {
u64 g_managedLayerId = 0;
HomeOrientation g_homeOrientation = HomeOrientation::Landscape0;
// Daemon-forwarded Console/Handheld. Menu's appletGetOperationMode() cache is
// often frozen (library applet) — prefer this when callers pass -1 (#214).
int g_lastKnownOperationMode = -1;
u64 g_tvRefreshAt = 0;

u32 nativeTransformFor(HomeOrientation orientation) {
    switch (orientation) {
        // Portrait 90/270: Renderer projects logical 720x1280 into the FB.
        // Applying nwindow ROT_* as well double-transforms and cancels/squashes.
        case HomeOrientation::Rot90:
        case HomeOrientation::Rot270:
            return 0;
        case HomeOrientation::Rot180:
            return NATIVE_WINDOW_TRANSFORM_ROT_180;
        case HomeOrientation::Landscape0:
        default:
            return 0;
    }
}

}

bool initScreenFitLayer(std::uint64_t managedLayerId) {
    if (managedLayerId == 0)
        return false;
    g_managedLayerId = managedLayerId;
    const bool sized = applyScreenUnderscan(g_lastKnownOperationMode);
    readTvUnderscan(); // repairs what older versions saved
    applyHomeOrientation(g_homeOrientation);
    return sized;
}

bool applyHomeOrientation(HomeOrientation orientation) {
    g_homeOrientation = orientation;
    NWindow* win = nwindowGetDefault();
    if (!win)
        return false;
    const u32 transform = nativeTransformFor(orientation);
    const Result rc = nwindowSetTransform(win, transform);
    DebugLog::log("[menu] home orientation=%s transform=0x%X rc=0x%X",
                  homeOrientationToString(orientation), transform, rc);
    return R_SUCCEEDED(rc);
}

bool applyScreenUnderscan(int operationMode) {
    if (g_managedLayerId == 0)
        return false;

    ViLayer layer{};
    layer.initialized = true;
    layer.layer_id = g_managedLayerId;

    if (operationMode >= 0)
        g_lastKnownOperationMode = operationMode;

    int resolvedMode = operationMode;
    if (resolvedMode < 0)
        resolvedMode = g_lastKnownOperationMode;
    if (resolvedMode < 0)
        resolvedMode = static_cast<int>(appletGetOperationMode());
    else
        g_lastKnownOperationMode = resolvedMode;

    const AppletOperationMode mode = static_cast<AppletOperationMode>(resolvedMode);

    // The whole display either way: 1920x1080 docked, 1280x720 handheld (or a
    // prior dock pass leaves the LCD stuck on a TV-sized layer). The TV's own
    // reduction (tv.underscan) is the console's to apply.
    const bool docked = resolvedMode == static_cast<int>(AppletOperationMode_Console);
    const s32 w = docked ? 1920 : 1280;
    const s32 h = docked ? 1080 : 720;
    const Result rc = viSetLayerSize(&layer, w, h);
    if (R_SUCCEEDED(rc))
        viSetLayerPosition(&layer, 0.f, 0.f);
    DebugLog::log("[menu] display mode=%s layer %dx%d rc=0x%X",
                  docked ? "docked" : "handheld", w, h, rc);
    return R_SUCCEEDED(rc);
}

bool isConsoleDocked() {
    const int mode = g_lastKnownOperationMode >= 0
        ? g_lastKnownOperationMode : static_cast<int>(appletGetOperationMode());
    return mode == static_cast<int>(AppletOperationMode_Console);
}

std::uint32_t readTvUnderscan() {
    SetSysTvSettings tv{};
    if (R_FAILED(setsysGetTvSettings(&tv)))
        return 0;
    const u32 valid = validTvUnderscan(tv.underscan);
    if (valid != tv.underscan) {
        DebugLog::log("[tv] underscan %u -> %u", tv.underscan, valid);
        tv.underscan = valid;
        setsysSetTvSettings(&tv);
    }
    return valid;
}

void requestTvOutputRefresh() {
    // The TV goes dark for a moment: once, when the value has settled.
    g_tvRefreshAt = armGetSystemTick() + armNsToTicks(800'000'000ULL);
}

void updateTvOutput() {
    if (g_tvRefreshAt == 0 || armGetSystemTick() < g_tvRefreshAt)
        return;
    g_tvRefreshAt = 0;
    if (!isConsoleDocked())
        return; // saved; the console applies it when docked
    Service omm{};
    Result rc = smGetService(&omm, "omm");
    if (R_FAILED(rc)) {
        DebugLog::log("[tv] omm rc=0x%X", rc);
        return;
    }
    // DisableAudioVisual, EnableAudioVisual, UpdateDefaultDisplayResolution:
    // what re-reads the TV settings without undocking (PoloNX/SwitchU 9e70c2f).
    const Result offRc = serviceDispatch(&omm, 3);
    Result onRc = 0, updateRc = 0;
    if (R_SUCCEEDED(offRc)) {
        svcSleepThread(150'000'000ULL);
        onRc = serviceDispatch(&omm, 2);
        updateRc = serviceDispatch(&omm, 13);
    }
    serviceClose(&omm);
    DebugLog::log("[tv] output refreshed off=0x%X on=0x%X update=0x%X", offRc, onRc, updateRc);
}
#endif

} // namespace switchu::menu

#ifndef SWITCHU_HOMEBREW
extern "C" size_t g_switchuHeapSize;
extern "C" char* fake_heap_start;
extern "C" char* fake_heap_end;

namespace {
// Full ladder — used only after SD is up when Frame Tap is NOT installed.
constexpr size_t kHeapLadderFull[] = {
    416u * 1024u * 1024u,
    400u * 1024u * 1024u,
    384u * 1024u * 1024u,
    368u * 1024u * 1024u,
    352u * 1024u * 1024u,
    320u * 1024u * 1024u,
    288u * 1024u * 1024u,
    256u * 1024u * 1024u,
    kMenuAppletHeapSize,
    // Peak use is ~50-80 MiB. With a title suspended the applet pool can be
    // short (Spotify playing in a game): with no heap at all the menu could not
    // even open its log, and closed itself to a black screen.
    192u * 1024u * 1024u,
    160u * 1024u * 1024u,
    128u * 1024u * 1024u,
    96u * 1024u * 1024u,
};
// Boot lean: __libnx_initheap cannot see SD (sm/fs not up yet). Starting lean
// leaves ~42 MB Applet-pool free for FT's donor. Non-FT consoles grow via
// expandHeapIfNoFrameTap() once sdmc is mounted. Soak showed runtime shrink
// does not return pool pages (process total unchanged).
constexpr size_t kHeapLadderBootLean[] = {
    304u * 1024u * 1024u,
    288u * 1024u * 1024u,
    272u * 1024u * 1024u,
    256u * 1024u * 1024u,
    240u * 1024u * 1024u,
    kMenuAppletHeapSize,
    // With a title suspended the applet pool can be short: with no heap at all
    // the menu can't even open its log. Peak use is ~50-80 MiB.
    192u * 1024u * 1024u,
    160u * 1024u * 1024u,
    128u * 1024u * 1024u,
    96u * 1024u * 1024u,
};

// 64 MiB of the applet pool stay free (cristowo/SwitchU / HomeNX): a title or
// sysmodule using the pool leaves HOME enough to paint instead of a black screen.
constexpr size_t kHeapHeadroom = 64u * 1024u * 1024u;

size_t heapCeilingLeavingHeadroom() {
    u64 total = 0, used = 0;
    if (R_SUCCEEDED(svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0)) &&
        R_SUCCEEDED(svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0)) &&
        total > used) {
        const size_t available = static_cast<size_t>(total - used);
        return available > kHeapHeadroom ? available - kHeapHeadroom : 0;
    }
    return 0; // unknown → do not filter rungs
}

bool frameTapConfigPresent() {
    FILE* f = std::fopen("sdmc:/config/switch-frame-tap/config.ini", "rb");
    if (!f)
        return false;
    std::fclose(f);
    return true;
}

static size_t g_switchuHeapAvailable = 0;
// Kernel time to map + clear the heap; paid on every HOME (menu cold start).
static uint64_t g_switchuHeapInitNs = 0;

void expandHeapIfNoFrameTap() {
    if (frameTapConfigPresent()) {
        DebugLog::log("[ft-heap] boot lean kept (%zuKB) — FT config present",
                      g_switchuHeapSize / 1024u);
        return;
    }

    void* address = nullptr;
    size_t granted = 0;
    const size_t ceiling = heapCeilingLeavingHeadroom();
    const size_t lastRung = kHeapLadderFull[std::size(kHeapLadderFull) - 1];
    for (size_t requested : kHeapLadderFull) {
        if (requested <= g_switchuHeapSize)
            continue;
        if (ceiling != 0 && requested > ceiling && requested > lastRung)
            continue;
        if (R_SUCCEEDED(svcSetHeapSize(&address, requested)) && address) {
            granted = requested;
            break;
        }
    }
    if (granted == 0) {
        DebugLog::log("[ft-heap] no-FT grow skipped (already %zuKB or grant failed)",
                      g_switchuHeapSize / 1024u);
        return;
    }
    const size_t before = g_switchuHeapSize;
    g_switchuHeapSize = granted;
    fake_heap_start = static_cast<char*>(address);
    fake_heap_end = static_cast<char*>(address) + granted;
    DebugLog::log("[ft-heap] no-FT grow %zuKB -> %zuKB", before / 1024u, granted / 1024u);
}
}

size_t g_switchuHeapSize = 0;

extern "C" void __libnx_initheap(void) {
    void* address = nullptr;
    size_t granted = 0;
    const uint64_t startTick = armGetSystemTick();
    {
        u64 total = 0, used = 0;
        if (R_SUCCEEDED(svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0)) &&
            R_SUCCEEDED(svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0)) &&
            total > used)
            g_switchuHeapAvailable = static_cast<size_t>(total - used);
    }
    // Leave 64 MiB free for background apps / sysmodules in the applet pool.
    const size_t ceiling = heapCeilingLeavingHeadroom();
    const size_t lastRung = kHeapLadderBootLean[std::size(kHeapLadderBootLean) - 1];
    for (size_t requested : kHeapLadderBootLean) {
        if (ceiling != 0 && requested > ceiling && requested > lastRung)
            continue;
        if (R_SUCCEEDED(svcSetHeapSize(&address, requested))) {
            granted = requested;
            break;
        }
    }

    g_switchuHeapSize = granted;
    g_switchuHeapInitNs = armTicksToNs(armGetSystemTick() - startTick);
    fake_heap_start = static_cast<char*>(address);
    fake_heap_end = static_cast<char*>(address) + granted;
}
#endif

#ifdef SWITCHU_HOMEBREW
extern "C" void userAppInit(void) {
    timeInitialize();
    // pl:u — shared fonts (JP/CN/KO) are unavailable through pl:s on [16.0.0+].
    plInitialize(PlServiceType_User);
    setInitialize();
    setsysInitialize();
    hidsysInitialize();
    accountInitialize(AccountServiceType_Application);
    psmInitialize();
    lblInitialize();
    romfsInit();
}

extern "C" void userAppExit(void) {
    lblExit();
    psmExit();
    accountExit();
    hidsysExit();
    setsysExit();
    setExit();
    plExit();
    timeExit();
    romfsExit();
}
#else
namespace switchu::menu {
// Opens and closes a file the menu always has, through FS directly.
Result probeSdSession() {
    FsFileSystem* sd = fsdevGetDeviceFileSystem("sdmc");
    if (!sd)
        return MAKERESULT(Module_Libnx, LibnxError_NotFound);
    FsFile file{};
    const Result rc = fsFsOpenFile(sd, "/config/SwitchU/settings.json", FsOpenMode_Read, &file);
    if (R_SUCCEEDED(rc))
        fsFileClose(&file);
    return rc;
}

bool sdSessionClosed(Result rc) {
    return rc == MAKERESULT(Module_Kernel, KernelError_ConnectionClosed);
}

// A fresh FS session and SD mount, for when FS closed the one we had.
Result reopenSdSession() {
    fsdevUnmountAll();
    fsExit();
    svcSleepThread(200'000'000ULL);
    Result rc = fsInitialize();
    if (R_SUCCEEDED(rc))
        rc = fsdevMountSdmc();
    return rc;
}
} // namespace switchu::menu

extern "C" void __appInit(void) {
    Result rc;

    svcOutputDebugString("[SwitchU-menu] __appInit start", 30);

    rc = smInitialize();
    if (R_FAILED(rc)) diagAbortWithResult(MAKERESULT(Module_Libnx, 500));

    rc = fsInitialize();
    if (R_FAILED(rc)) diagAbortWithResult(MAKERESULT(Module_Libnx, 501));

    rc = appletInitialize();
    if (R_FAILED(rc)) {
        svcOutputDebugString("[SwitchU-menu] appletInitialize FAIL", 37);
        diagAbortWithResult(MAKERESULT(Module_Libnx, 502));
    }
    svcOutputDebugString("[SwitchU-menu] appletInitialize OK", 34);
    DebugLog::liveToDaemon().store(true);

    rc = hidInitialize();
    if (R_FAILED(rc)) svcOutputDebugString("[SwitchU-menu] hidInitialize FAIL", 33);

    // On a HOME return / wake→Lock this can fail or answer before the clocks
    // are set; services/SystemTime recovers both later (and the daemon may
    // push a POSIX seed via applet InData).
    Result timeRc = timeInitialize();
    if (R_FAILED(timeRc)) {
        for (int attempt = 0; attempt < 3 && R_FAILED(timeRc); ++attempt) {
            svcSleepThread(50'000'000ULL);
            timeExit();
            timeRc = timeInitialize();
        }
    }
    __libnx_init_time();
    setsysInitialize();
    setInitialize();
    hidsysInitialize();
    // pl:u — shared fonts (JP/CN/KO) are unavailable through pl:s on [16.0.0+].
    plInitialize(PlServiceType_User);
    psmInitialize();
    lblInitialize();
    splInitialize();
    accountInitialize(AccountServiceType_System);

    {
        SetSysFirmwareVersion fw = {};
        if (R_SUCCEEDED(setsysGetFirmwareVersion(&fw)))
            hosversionSet(MAKEHOSVERSION(fw.major, fw.minor, fw.micro) | BIT(31));
    }

    rc = fsdevMountSdmc();
    if (R_FAILED(rc)) {
        svcOutputDebugString("[SwitchU-menu] fsdevMountSdmc FAIL, retry", 42);
        svcSleepThread(100'000'000ULL);
        rc = fsdevMountSdmc();
    }

    // Returning HOME over a title with Spotify playing, FS closed this session on
    // the first file opened (2001-0123) and nothing loaded. Try a fresh session.
    Result probeRc[4] = {};
    int probeTries = 0;
    for (; probeTries < 4; ++probeTries) {
        FsFileSystem* sd = fsdevGetDeviceFileSystem("sdmc");
        FsFile file{};
        probeRc[probeTries] = sd
            ? fsFsOpenFile(sd, "/config/SwitchU/settings.json", FsOpenMode_Read, &file)
            : MAKERESULT(Module_Libnx, LibnxError_NotFound);
        if (R_SUCCEEDED(probeRc[probeTries]))
            fsFileClose(&file);
        if (probeRc[probeTries] != MAKERESULT(Module_Kernel, KernelError_ConnectionClosed))
            break;
        fsdevUnmountAll();
        fsExit();
        svcSleepThread(200'000'000ULL);
        fsInitialize();
        rc = fsdevMountSdmc();
    }

    switchu::FileLog::open("menu");
    DebugLog::openFileLog();
    DebugLog::log("[menu] __appInit complete (sd mount: 0x%X)", rc);
    DebugLog::log("[fs] early probe tries=%d rc=0x%X 0x%X 0x%X 0x%X", probeTries + 1,
                  probeRc[0], probeRc[1], probeRc[2], probeRc[3]);
    DebugLog::log("[time] timeInitialize rc=0x%X", timeRc);
    switchu::services::system_time::logBootState();
    if (R_FAILED(timeRc))
        switchu::services::system_time::tryRecoverNow("appInit-retry");
    // Grow off the boot-lean heap when Frame Tap is not installed.
    expandHeapIfNoFrameTap();

    rc = nsInitialize();
    if (R_FAILED(rc))
        DebugLog::log("[menu] nsInitialize FAILED: 0x%X", rc);
    else
        DebugLog::log("[menu] nsInitialize OK");

    // Single VI/layer probe before libnx's fatal BadGfxInit path.
    // Retrying viInitialize after a failure (e.g. 0xF601) was observed to panic VI
    // itself. Prefer an immediate clean exit; daemon delays at most one relaunch.
    {
        auto failGfxProbe = [](const char* step, Result rc) {
            // Sticky marker so daemon.log can correlate after a hard reboot.
            if (FILE* f = std::fopen("sdmc:/config/SwitchU/last_gfx_fail.txt", "w")) {
                std::fprintf(f, "step=%s rc=0x%X\n", step, rc);
                std::fflush(f);
                std::fclose(f);
                fsdevCommitDevice("sdmc");
            }
            switchu::FileLog::logCommit(
                "[menu] gfx probe %s fail rc=0x%X; clean exit (daemon may delay/skip relaunch)",
                step, rc);
            DebugLog::closeFileLog();
            switchu::FileLog::close();
            svcExitProcess();
        };

        Result lastRc = viInitialize(ViServiceType_Default);
        if (R_FAILED(lastRc))
            failGfxProbe("viInitialize", lastRc);

        ViDisplay display{};
        ViLayer layer{};
        bool gfxReady = false;
        bool haveDisplay = false;
        bool haveLayer = false;
        lastRc = viOpenDefaultDisplay(&display);
        if (R_FAILED(lastRc)) {
            viExit();
            failGfxProbe("viOpenDefaultDisplay", lastRc);
        }
        haveDisplay = true;
        lastRc = viCreateLayer(&display, &layer);
        if (R_SUCCEEDED(lastRc)) {
            haveLayer = true;
            gfxReady = true;
        }

        if (haveLayer)
            viCloseLayer(&layer);
        if (haveDisplay)
            viCloseDisplay(&display);
        viExit();

        if (!gfxReady) {
            // Avoid LibnxError_BadGfxInit (and the vi/omm cascade it caused).
            failGfxProbe("viCreateLayer", lastRc);
        }
    }

    // A library applet's managed layer is left at 1280x720 by libnx, so docked
    // the UI sat unscaled in the middle of the 1080p output. Open the managed
    // layer ourselves (its id is needed) and point libnx's default window at it,
    // then size it to the output.
    u64 managedLayerId = 0;
    if (R_SUCCEEDED(appletCreateManagedDisplayLayer(&managedLayerId)))
        __nx_vi_layer_id = managedLayerId;

    __nx_win_init();
    DebugLog::log("[menu] __nx_win_init done");

    if (managedLayerId)
        switchu::menu::initScreenFitLayer(managedLayerId);

    svcOutputDebugString("[SwitchU-menu] __appInit done", 29);
}

extern "C" void __appExit(void) {
    // The last lines logged go to the daemon, which writes them to its own log if
    // the menu closed before it was ready: then this process may have had no log.
    {
        const std::string tail = DebugLog::tailForExit();
        AppletStorage st{};
        if (!tail.empty() && R_SUCCEEDED(appletCreateStorage(&st, static_cast<s64>(tail.size())))) {
            if (R_SUCCEEDED(appletStorageWrite(&st, 0, tail.data(), tail.size())))
                appletPushOutData(&st);
            appletStorageClose(&st);
        }
    }
    DebugLog::closeFileLog();
    switchu::FileLog::close();

    __nx_win_exit();

    nsExit();
    accountExit();
    splExit();
    lblExit();
    psmExit();
    plExit();

    hidExit();
    appletExit();

    setExit();
    hidsysExit();
    setsysExit();
    timeExit();

    fsdevUnmountAll();
    fsExit();
    smExit();
}

static switchu::smi::MenuStartMode readStartMode() {
    LibAppletArgs args{};
    AppletStorage stor{};
    if (R_SUCCEEDED(appletPopInData(&stor))) {
        s64 sz = 0;
        appletStorageGetSize(&stor, &sz);
        if (sz >= (s64)sizeof(LibAppletArgs)) {
            appletStorageRead(&stor, 0, &args, sizeof(args));
        }
        appletStorageClose(&stor);
    }
    return static_cast<switchu::smi::MenuStartMode>(args.LaVersion);
}

static switchu::smi::SystemStatus readSystemStatus() {
    switchu::smi::SystemStatus status{};
    AppletStorage stor{};
    if (R_SUCCEEDED(appletPopInData(&stor))) {
        s64 sz = 0;
        appletStorageGetSize(&stor, &sz);
        if (sz >= (s64)sizeof(switchu::smi::SystemStatus)) {
            appletStorageRead(&stor, 0, &status, sizeof(status));
        }
        appletStorageClose(&stor);
    }
    return status;
}

// Optional third InData from the daemon: POSIX UTC (+ TZ) for wall-clock
// seeding when time:s failed at __appInit (wake→Lock path).
static void readAndApplyDaemonPosixSeed() {
    AppletStorage stor{};
    if (R_FAILED(appletPopInData(&stor)))
        return;
    s64 sz = 0;
    appletStorageGetSize(&stor, &sz);
    switchu::smi::MenuTimeSeed seed{};
    if (sz >= (s64)sizeof(seed))
        appletStorageRead(&stor, 0, &seed, sizeof(seed));
    else if (sz >= (s64)sizeof(seed.posix_utc))
        appletStorageRead(&stor, 0, &seed.posix_utc, sizeof(seed.posix_utc));
    appletStorageClose(&stor);
    if (seed.posix_utc == 0)
        return;
    if (switchu::services::system_time::wallClockAvailable()) {
        DebugLog::log("[time] daemon time seed ignored (wall already ok) posix=%llu",
                      static_cast<unsigned long long>(seed.posix_utc));
        return;
    }
    switchu::services::system_time::seedFromDaemonPosix(
        seed.posix_utc, seed.tz_offset_sec, "applet-indata");
}
#endif

int main(int argc, char* argv[]) {
    (void)argc; (void)argv;

    std::srand(static_cast<unsigned>(std::time(nullptr)));

#ifdef SWITCHU_HOMEBREW
    DebugLog::openFileLog();
    DebugLog::log("[hb] main() entry");
    DebugLog::log("[main] applet config...");
#else
    DebugLog::log("[menu] main() entry tick_ms=%lu",
                  static_cast<unsigned long>(armTicksToNs(armGetSystemTick()) / 1'000'000ULL));
    DebugLog::log("[mem] heap granted=%zuMiB available=%zuMiB init=%lums",
                  g_switchuHeapSize >> 20, g_switchuHeapAvailable >> 20,
                  static_cast<unsigned long>(g_switchuHeapInitNs / 1000000ULL));

    auto startMode = readStartMode();
    auto sysStatus = readSystemStatus();
    readAndApplyDaemonPosixSeed();

    DebugLog::log("[menu] start mode=%d lock_wake=%u parental=%u suspended=0x%016lX running=%d",
                  (int)startMode, static_cast<unsigned>(sysStatus.lock_wake),
                  static_cast<unsigned>(sysStatus.parental_lock),
                  sysStatus.suspended_app_id, sysStatus.app_running);

    {
        std::string sdPath = fmt::format("{}/shaders/", SD_ASSETS);
        nxui::Renderer::setShaderBasePath(sdPath);
        DebugLog::log("[menu] shader path: %s", sdPath.c_str());
    }
    {
        // Returning HOME over a title with Spotify playing, FS had closed this
        // session by now (2001-0123): nothing could be read and the menu closed.
        // A fresh session, and the log reopened on it.
        const Result readRc = switchu::menu::probeSdSession();
        if (switchu::menu::sdSessionClosed(readRc)) {
            Result reopenRc = 0, retryRc = readRc;
            for (int i = 0; i < 3 && switchu::menu::sdSessionClosed(retryRc); ++i) {
                reopenRc = switchu::menu::reopenSdSession();
                retryRc = switchu::menu::probeSdSession();
            }
            // Not the log file again: writing it was what closed the session.
            DebugLog::log("[fs] session was closed; reopened rc=0x%X probe=0x%X", reopenRc, retryRc);
        }
        errno = 0;
        FILE* fp = std::fopen("sdmc:/switch/SwitchU/shaders/basic_vsh.dksh", "rb");
        const int shaderErrno = fp ? 0 : errno;
        if (fp)
            std::fclose(fp);
        DebugLog::log("[fs] probe settings rc=0x%X (%u-%04u) shader errno=%d",
                      readRc, R_MODULE(readRc) + 2000, R_DESCRIPTION(readRc), shaderErrno);
    }
#endif

    nxui::GpuDevice::setLogSink([](const char* msg) { DebugLog::log("%s", msg); });

    DebugLog::log("[main] SDL_Init");
    if (SDL_Init(SDL_INIT_AUDIO) < 0)
        DebugLog::log("[main] SDL_Init FAILED: %s", SDL_GetError());

    DebugLog::log("[main] TTF_Init");
    if (TTF_Init() < 0)
        DebugLog::log("[main] TTF_Init FAILED: %s", TTF_GetError());

    if (switchu::backup::restoreIfAsked()) {
        switchu::commitSdCard("backup restored");
        DebugLog::log("[backup] copy of %s restored", switchu::backup::date().c_str());
    }

    DebugLog::log("[main] creating app...");
    {
        nxui::Application app;
#ifdef SWITCHU_HOMEBREW
        auto makeMenuActivity = [](bool fromTutorial = false) -> std::unique_ptr<nxui::Activity> {
            auto activity = std::make_unique<WiiUMenuApp>();
            activity->setTutorialStartupFade(fromTutorial);
            return activity;
        };
        AppConfig startupConfig;
        startupConfig.load();
        if (startupConfig.tutorialCompleted)
            app.setActivity(makeMenuActivity(false));
        else
            app.setActivity(std::make_unique<TutorialActivity>(makeMenuActivity));
        DebugLog::log("[hb] app.initialize...");
        if (app.initialize()) {
            DebugLog::log("[hb] app.run...");
            app.run();
        } else {
            DebugLog::log("[hb] app.initialize FAILED");
        }
        DebugLog::log("[hb] app.shutdown...");
        app.shutdown();
#else
        auto makeMenuActivity = [sysStatus, startMode](bool fromTutorial = false) -> std::unique_ptr<nxui::Activity> {
            auto activity = std::make_unique<WiiUMenuApp>();
            const bool startLocked =
                startMode == switchu::smi::MenuStartMode::LockScreen
                || sysStatus.lock_wake != 0
                || sysStatus.parental_lock != 0;
            activity->setStartupStatus(sysStatus,
                startMode == switchu::smi::MenuStartMode::AppletReturn,
                startLocked || startMode == switchu::smi::MenuStartMode::LockSleep,
                startMode == switchu::smi::MenuStartMode::StartupBoot && !fromTutorial);
            activity->setTutorialStartupFade(fromTutorial);
            activity->setSleepPrepare(startMode == switchu::smi::MenuStartMode::LockSleep);
            return activity;
        };
        AppConfig startupConfig;
        startupConfig.load();
        if (startupConfig.tutorialCompleted)
            app.setActivity(makeMenuActivity(false));
        else
            app.setActivity(std::make_unique<TutorialActivity>(makeMenuActivity));
        DebugLog::log("[menu] app.initialize...");
        if (app.initialize()) {
            DebugLog::log("[menu] starting USB MTP server...");
            switchu::usb::mtpStart();
            DebugLog::log("[menu] app.run...");
            app.run();
        } else {
            DebugLog::log("[menu] app.initialize FAILED at %s",
                          app.initFailStep() ? app.initFailStep() : "?");
        }
        DebugLog::log("[menu] stopping USB MTP server...");
        switchu::usb::mtpStop();
        DebugLog::log("[menu] app.shutdown...");
        app.shutdown();
#endif
    }

    TTF_Quit();
    SDL_Quit();
#ifdef SWITCHU_HOMEBREW
    DebugLog::log("[hb] exit");
    DebugLog::closeFileLog();
#endif
#ifdef SWITCHU_MENU
    // newlib never gives sbrk memory back: arena is the peak heap this
    // session really needed, to compare against what the ladder reserved.
    DebugLog::log("[mem] heap peak=%zuMiB of %zuMiB",
                  static_cast<size_t>(mallinfo().arena) >> 20, g_switchuHeapSize >> 20);
    DebugLog::log("[menu] exit");
#endif
    return 0;
}
