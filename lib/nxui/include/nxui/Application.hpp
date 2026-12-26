#pragma once
#include <nxui/core/GpuDevice.hpp>
#include <nxui/core/Renderer.hpp>
#include <nxui/core/Input.hpp>
#include <functional>
#include <memory>

namespace nxui {

class Activity;

/// Main-loop timing, reported every kFrameStatsWindowSec and for single slow frames.
struct FrameStats {
    bool     slowFrame   = false; // one frame over budget, not a window summary
    uint32_t frames      = 0;     // presented frames in the window
    float    seconds     = 0.f;   // window length
    float    avgMs       = 0.f;   // average frame interval
    float    maxMs       = 0.f;   // worst frame interval
    uint32_t missed      = 0;     // intervals that missed their vblank
    float    maxUpdateMs = 0.f;   // input + activity/widget update
    float    maxRenderMs = 0.f;   // record + submit + present (vblank wait excluded)
    uint32_t idleFrames  = 0;     // frames presented at an idle rate (30 or 20 Hz)
    uint32_t longIdleFrames = 0;  // of those, frames at the long-idle 20 Hz
};

/// Top-level application object.
/// Owns the GPU device, Renderer, and Input, runs the main loop,
/// and delegates lifecycle events to the attached Activity.
///
/// Usage:
///   nxui::Application app;
///   app.setActivity(std::make_unique<MyActivity>());
///   if (app.initialize()) app.run();
///   app.shutdown();
/// Where one presented frame spent its time, in milliseconds.
struct FrameTiming {
    float inputMs = 0.f;
    float updateMs = 0.f;
    float acquireMs = 0.f; // beginFrame: includes waiting for a free swapchain image
    float renderMs = 0.f;
    float presentMs = 0.f;
    float afterMs = 0.f;
    float totalMs = 0.f;
    float gpuMs = 0.f;     // of a frame or two before this one
    float gpuWindowMs = 0.f, gpuLookMs = 0.f; // of it: an open window, the look in it
};

class Application {
public:
    Application() = default;
    ~Application();

    /// Attach the main activity. Must be called before initialize().
    void setActivity(std::unique_ptr<Activity> activity);

    /// Queue an activity change from inside the main loop.
    void requestActivity(std::unique_ptr<Activity> activity);

    /// Initialise GPU, Renderer, Input, then call activity->onCreate().
    bool initialize();
    /// What initialize() could not do, or nullptr.
    const char* initFailStep() const { return m_initFailStep; }

    /// Enter the main loop (blocks until requestExit() is called).
    void run();

    /// Shutdown: activity->onDestroy(), then GPU/Renderer cleanup.
    void shutdown();

    // Accessors used by Activity
    GpuDevice& gpu()       { return m_gpu; }
    Renderer&  renderer()  { return *m_renderer; }
    Input&     input()     { return m_input; }

    void requestExit()       { m_running = false; }
    bool isRunning() const   { return m_running; }

    /// Disable/enable GPU rendering.  When disabled the main loop still
    /// runs input + update, but skips beginFrame/endFrame so the GPU is
    /// free for whichever app currently owns the foreground.
    void setRenderEnabled(bool e) { m_renderEnabled = e; }
    bool renderEnabled() const    { return m_renderEnabled; }

    /// Low-power console sleep.  No frame is presented, no input is dispatched
    /// and the loop parks until the next daemon message (or a 50 ms tick where
    /// that wait is unavailable); the activity is still updated so it can read
    /// the wake notification and resume.
    void setSleeping(bool s) { m_sleeping = s; }
    bool sleeping() const    { return m_sleeping; }
    // Present the next frames at full rate even without input (idle throttle off).
    void requestFullRate()   { m_fullRateRequested = true; }
    // While idle, present only every Nth frame (static screens); 0 = normal rules.
    void setIdlePresentStride(unsigned stride) { m_idlePresentStride = stride; }
    // On battery, slow down sooner once idle.
    void setSavingPower(bool on) { m_savingPower = on; }
    void setFrameObserver(std::function<void(const FrameTiming&)> observer) {
        m_frameObserver = std::move(observer);
    }

    /// Receives frame timing (called on the main thread).
    void setFrameStatsSink(std::function<void(const FrameStats&)> sink) {
        m_frameStatsSink = std::move(sink);
    }

private:
    std::function<void(const FrameStats&)> m_frameStatsSink;
    void dispatchInput();
    bool applyPendingActivity();

    GpuDevice  m_gpu;
    std::unique_ptr<Renderer> m_renderer;
    Input      m_input;

    std::unique_ptr<Activity> m_activity;
    std::unique_ptr<Activity> m_pendingActivity;
    bool m_running = true;
    const char* m_initFailStep = nullptr;
    bool m_renderEnabled = true;
    bool m_sleeping = false;
    bool m_fullRateRequested = false;
    unsigned m_idlePresentStride = 0;
    bool m_savingPower = false;
    std::function<void(const FrameTiming&)> m_frameObserver;
    uint64_t m_navHeldMask = 0;
    // In seconds, so a slow frame does not stretch the repeat.
    float m_navHeldTime = 0.f;
    float m_navRepeatIn = 0.f;
    float m_navSinceStep = 10.f;
    uint64_t m_navLastTick = 0;
};

} // namespace nxui
