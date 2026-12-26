#include <nxui/Application.hpp>
#include <nxui/Activity.hpp>
#include <nxui/core/Animation.hpp>
#include <nxui/core/GpuDevice.hpp>
#include <nxui/core/Renderer.hpp>
#include <nxui/core/Input.hpp>
#include <nxui/focus/FocusManager.hpp>
#include <switch.h>
#include <algorithm>
#include <cmath>

namespace nxui {

namespace {

constexpr float kIdleHalfRateSec  = 2.f;   // no input for this long → 30 Hz
constexpr float kIdleThirdRateSec = 30.f;  // → 20 Hz
constexpr float kSavingHalfRateSec = 1.f, kSavingThirdRateSec = 5.f; // saving power
constexpr float kSavingRestSec = 30.f; // and then → 10 Hz

constexpr uint64_t kAsleepTickNs     = 50'000'000ULL;
constexpr uint64_t kAsleepMaxWaitNs  = 500'000'000ULL;
constexpr uint64_t kAsleepInstantNs  = 1'000'000ULL;
constexpr int      kAsleepInstantMax = 3;

// Daemon messages (the wake notification among them) arrive as interactive
// in-data; the system signals this event while one is waiting and clears it
// once the activity has popped the last one.
Event g_inDataEvent{};
bool  g_inDataEventTried = false;
bool  g_inDataEventOk = false;
int   g_inDataInstantCount = 0;

// Park the asleep loop until the next daemon message instead of waking 20
// times a second. Falls back to the 50 ms tick when the event is unavailable
// (not a library applet) or keeps returning at once with nothing popped.
void waitWhileAsleep() {
    if (!g_inDataEventTried) {
        g_inDataEventTried = true;
        g_inDataEventOk = appletGetAppletType() == AppletType_LibraryApplet
            && R_SUCCEEDED(appletGetPopInteractiveInDataEvent(&g_inDataEvent));
    }
    if (g_inDataEventOk && g_inDataInstantCount < kAsleepInstantMax) {
        const uint64_t start = armGetSystemTick();
        const Result rc = eventWait(&g_inDataEvent, kAsleepMaxWaitNs);
        const bool instant = R_SUCCEEDED(rc)
            && armTicksToNs(armGetSystemTick() - start) < kAsleepInstantNs;
        g_inDataInstantCount = instant ? g_inDataInstantCount + 1 : 0;
        return;
    }
    g_inDataInstantCount = 0;
    svcSleepThread(kAsleepTickNs);
}

void closeSleepWaitEvent() {
    if (g_inDataEventOk)
        eventClose(&g_inDataEvent);
    g_inDataEventOk = false;
    g_inDataEventTried = false;
}

} // namespace

Application::~Application() {
    shutdown();
}

void Application::setActivity(std::unique_ptr<Activity> activity) {
    m_activity = std::move(activity);
    if (m_activity) m_activity->m_app = this;
}

void Application::requestActivity(std::unique_ptr<Activity> activity) {
    m_pendingActivity = std::move(activity);
    if (m_pendingActivity)
        m_pendingActivity->m_app = this;
}

bool Application::applyPendingActivity() {
    if (!m_pendingActivity)
        return true;

    AnimationManager::instance().clear();
    if (m_activity)
        m_activity->onDestroy();

    m_activity = std::move(m_pendingActivity);
    m_navHeldMask = 0;
    m_navHeldTime = 0.f;
    m_navRepeatIn = 0.f;

    if (m_activity) {
        m_activity->m_rootBox->setRect({0, 0, (float)m_gpu.width(), (float)m_gpu.height()});
        return m_activity->onCreate();
    }
    return true;
}

bool Application::initialize() {
    if (!m_gpu.initialize()) { m_initFailStep = "gpu"; return false; }

    m_renderer = std::make_unique<Renderer>(m_gpu);
    if (!m_renderer->initialize()) { m_initFailStep = "renderer"; return false; }

    m_input.initialize();

    // Present one clean frame immediately so that stale framebuffer
    // content from a previous process is never visible on screen.
    // Activities may replace the default black with a leave-frame splash.
    m_gpu.beginFrame();
    m_renderer->beginFrame();
    if (m_activity)
        m_activity->presentInitialFrame(*m_renderer);
    m_renderer->endFrame();
    m_gpu.endFrame();

    if (m_activity) {
        // Set the root box to cover the entire screen
        m_activity->m_rootBox->setRect({0, 0, (float)m_gpu.width(), (float)m_gpu.height()});
        if (!m_activity->onCreate()) { m_initFailStep = "activity"; return false; }
    }
    return true;
}

// ══════════════════════════════════════════════════════════════════════════════
// Automatic input dispatch
// ══════════════════════════════════════════════════════════════════════════════

void Application::dispatchInput() {
    if (!m_activity) return;

    Widget* root = m_activity->focusRoot();
    if (!root) return;      // nullptr = all input blocked this frame

    auto& fm = m_activity->focusManager();

    // Keep focus constrained to the currently active input root.
    // Without this, stale focus from another UI layer (e.g. home grid while
    // settings/dialog is active) can still receive A/button dispatches.
    auto isUnderRoot = [root](Widget* w) {
        for (Widget* it = w; it != nullptr; it = it->parent()) {
            if (it == root) return true;
        }
        return false;
    };
    Widget* curFocus = fm.current();
    if (!curFocus || !isUnderRoot(curFocus)) {
        if (root->isFocusable()) {
            fm.setFocus(root);
        } else {
            std::vector<Widget*> focusables;
            root->collectFocusable(focusables);
            if (!focusables.empty())
                fm.setFocus(focusables[0]);
        }
    }

    // Debounced D-pad and stick navigation.
    // For each direction: if the focused widget has an action for that
    // D-pad/stick button, fire it (consumed). Otherwise navigate spatially.
    constexpr uint64_t kNavMask =
        static_cast<uint64_t>(Button::DLeft)   | static_cast<uint64_t>(Button::DRight)  |
        static_cast<uint64_t>(Button::DUp)     | static_cast<uint64_t>(Button::DDown)   |
        static_cast<uint64_t>(Button::LStickL) | static_cast<uint64_t>(Button::LStickR) |
        static_cast<uint64_t>(Button::LStickU) | static_cast<uint64_t>(Button::LStickD) |
        static_cast<uint64_t>(Button::RStickL) | static_cast<uint64_t>(Button::RStickR) |
        static_cast<uint64_t>(Button::RStickU) | static_cast<uint64_t>(Button::RStickD);
    uint64_t heldMask = 0;
    uint64_t pressedMask = 0;
    for (Button button : {Button::DLeft, Button::DRight, Button::DUp, Button::DDown,
                          Button::LStickL, Button::LStickR, Button::LStickU, Button::LStickD,
                          Button::RStickL, Button::RStickR, Button::RStickU, Button::RStickD}) {
        const uint64_t bit = static_cast<uint64_t>(button);
        if (m_input.isHeld(button)) heldMask |= bit;
        if (m_input.isDown(button)) pressedMask |= bit;
    }
    const bool rightStick = !m_activity || m_activity->rightStickNavigates();
    if (!rightStick) {
        constexpr uint64_t kRightMask =
            static_cast<uint64_t>(Button::RStickL) | static_cast<uint64_t>(Button::RStickR) |
            static_cast<uint64_t>(Button::RStickU) | static_cast<uint64_t>(Button::RStickD);
        heldMask &= ~kRightMask;
        pressedMask &= ~kRightMask;
    }

    constexpr uint64_t kStickMask =
        static_cast<uint64_t>(Button::LStickL) | static_cast<uint64_t>(Button::LStickR) |
        static_cast<uint64_t>(Button::LStickU) | static_cast<uint64_t>(Button::LStickD) |
        static_cast<uint64_t>(Button::RStickL) | static_cast<uint64_t>(Button::RStickR) |
        static_cast<uint64_t>(Button::RStickU) | static_cast<uint64_t>(Button::RStickD);
    // Circling the stick changes the held direction every few frames and each
    // change used to be an immediate step. For the stick alone, a direction
    // change only moves again after a short gap since the last step.
    constexpr float kStickMinStep = 0.16f;
    const uint64_t tick = armGetSystemTick();
    const float dt = m_navLastTick == 0 ? 0.f
        : std::min(0.1f, static_cast<float>(tick - m_navLastTick) /
                             static_cast<float>(armGetSystemTickFreq()));
    m_navLastTick = tick;
    if (m_navSinceStep < 10.f) m_navSinceStep += dt;
    const bool stickOnly = heldMask != 0 && (heldMask & ~kStickMask) == 0;

    bool dispatchNavigation = false;
    if (heldMask == 0) {
        m_navHeldMask = 0;
        m_navHeldTime = 0.f;
        m_navRepeatIn = 0.f;
    } else if ((pressedMask != 0 || heldMask != m_navHeldMask) && stickOnly &&
               m_navSinceStep < kStickMinStep) {
        m_navHeldMask = heldMask;
    } else if (pressedMask != 0 || heldMask != m_navHeldMask) {
        // The first step is immediate, followed by a deliberate pause. This
        // keeps a normal press precise and makes the start of a hold calmer.
        m_navHeldMask = heldMask;
        m_navHeldTime = 0.f;
        {
            Widget* cur = fm.current();
            const bool fast = cur && cur->wantsFastNavRepeat();
            // Sliders: short pause then snappy ticks. Lists: a held press
            // starts repeating after 0.3 s (the console's own HOME feel).
            m_navRepeatIn = fast ? 0.13f : 0.30f;
        }
        dispatchNavigation = true;
    } else {
        m_navHeldTime += dt;
        m_navRepeatIn -= dt;
        if (m_navRepeatIn <= 0.f) {
            dispatchNavigation = true;
            Widget* cur = fm.current();
            const bool fast = cur && cur->wantsFastNavRepeat();
            const bool dpad = (heldMask & ~kStickMask) != 0;
            // ponytail: tuning knobs, felt on the console.
            if (fast) // a slider: ~8 to ~20 steps/s (D-pad), ~12 to ~30 (stick)
                m_navRepeatIn += dpad ? std::clamp(0.13f - m_navHeldTime * 0.025f, 0.05f, 0.13f)
                                      : std::clamp(0.08f - m_navHeldTime * 0.025f, 0.033f, 0.08f);
            else // lists: ~8 to ~12 moves/s held on the D-pad, ~5 to ~9 on the stick
                m_navRepeatIn += dpad ? std::clamp(0.125f - m_navHeldTime * 0.03f, 0.08f, 0.125f)
                                      : std::clamp(0.2f - m_navHeldTime * 0.05f, 0.11f, 0.2f);
            if (m_navRepeatIn < 0.f) m_navRepeatIn = 0.f; // a long stall: one step, not a burst
        }
    }

    if (dispatchNavigation) {
        m_navSinceStep = 0.f;

        Widget* cur = fm.current();

        // Hardware stick "buttons" light up on mild diagonals. Prefer the
        // dominant axis from the analog sample so a mostly-horizontal flick
        // with a little upward drift does not also step into top chrome.
        // D-pad is unaffected (always deliberate).
        // Ratio > 1 means vertical must clearly beat horizontal to count as UP.
        constexpr float kStickAxisDominance = 1.55f;
        const float lx = m_input.leftStickX();
        const float ly = m_input.leftStickY();
        const float rx = rightStick ? m_input.rightStickX() : 0.f;
        const float ry = rightStick ? m_input.rightStickY() : 0.f;
        const float ax = (std::abs(lx) >= std::abs(rx)) ? lx : rx;
        const float ay = (std::abs(ly) >= std::abs(ry)) ? ly : ry;
        const float absX = std::abs(ax);
        const float absY = std::abs(ay);
        const bool stickHorizOk = absX >= absY / kStickAxisDominance;
        const bool stickVertOk  = absY >= absX * kStickAxisDominance;

        auto tryDir = [&](Button dpad, Button leftStick, Button rightDir, FocusDirection dir) {
            bool dpadDown  = m_input.isHeld(dpad);
            bool leftStickDown = m_input.isHeld(leftStick);
            bool rightStickDown = rightStick && m_input.isHeld(rightDir);

            const bool vertical = (dir == FocusDirection::UP || dir == FocusDirection::DOWN);
            if (vertical) {
                if (!stickVertOk) {
                    leftStickDown = false;
                    rightStickDown = false;
                }
            } else if (!stickHorizOk) {
                leftStickDown = false;
                rightStickDown = false;
            }

            if (!dpadDown && !leftStickDown && !rightStickDown) return;

            // Focused widget's action takes priority (no bubbling for D-pad)
            if (cur) {
                if (dpadDown && cur->fireAction(static_cast<uint64_t>(dpad))) return;
                if (leftStickDown && cur->fireAction(static_cast<uint64_t>(leftStick))) return;
                if (rightStickDown && cur->fireAction(static_cast<uint64_t>(rightDir))) return;
            }
            // Activity may swallow spatial D-pad steps during HOME overlay chords
            // (Ultrahand L+R+Y+D-pad) without delaying solo stick browsing.
            if (dpadDown && m_activity && !m_activity->allowDpadFocusNavigation(dpad))
                dpadDown = false;
            if (!dpadDown && !leftStickDown && !rightStickDown) return;
            fm.navigate(dir, root);
        };

        tryDir(Button::DLeft,  Button::LStickL, Button::RStickL, FocusDirection::LEFT);
        tryDir(Button::DRight, Button::LStickR, Button::RStickR, FocusDirection::RIGHT);
        tryDir(Button::DUp,    Button::LStickU, Button::RStickU, FocusDirection::UP);
        tryDir(Button::DDown,  Button::LStickD, Button::RStickD, FocusDirection::DOWN);
    }

    // Dispatch non-D-pad actions with parent bubbling.
    // Exclude D-pad buttons so they aren't fired a second time.
    constexpr uint64_t kA = static_cast<uint64_t>(Button::A);
    uint64_t actionExcludeMask = kNavMask;

    uint64_t consumed = fm.dispatchActions(m_input, actionExcludeMask);

    // Auto-activate with A.
    // If the focused widget didn't register an explicit addAction(A, ...),
    // fall through to the legacy activate() / setOnActivate() mechanism.
    if (!(consumed & kA) && m_input.isDown(Button::A)) {
        if (auto* w = fm.current())
            w->activate();
    }

    // Touch-based focus navigation.
    // Some screens own richer touch handling locally (drag/scroll/menus) and
    // should not also receive the generic focus-manager tap model.
    if (root->frameworkTouchEnabled())
        fm.handleTouch(m_input, root);
}

// ══════════════════════════════════════════════════════════════════════════════
// Main loop
// ══════════════════════════════════════════════════════════════════════════════

void Application::run() {
    uint64_t prevTick = armGetSystemTick();
    float idleSeconds = 0.f;
    unsigned idleFrame = 0;
    bool docked = false;
    int dockCheckIn = 0;

    constexpr float kFrameStatsWindowSec = 10.f;
    constexpr float kSlowFrameWorkMs = 25.f;   // update + render past this is a visible hitch
    const float tickToMs = 1000.f / static_cast<float>(armGetSystemTickFreq());
    FrameStats window{};
    float windowIntervalSumMs = 0.f;
    uint64_t lastSlowReport = 0;

    while (m_running) {
        uint64_t nowTick = armGetSystemTick();
        float dt = static_cast<float>(nowTick - prevTick)
                 / static_cast<float>(armGetSystemTickFreq());
        prevTick = nowTick;
        if (dt > 0.1f) dt = 0.016f;

        if (m_sleeping) {
            // The console is asleep: nothing is on screen, so stop submitting
            // frames and stop touching input. The activity still gets a slow
            // tick because that is where the sleep/wake notification from the
            // daemon is read; anything else it does is skipped on its side.
            if (m_activity)
                m_activity->onUpdate(dt);
            // If onUpdate cleared sleeping (wake), fall through and present
            // immediately, without another 50 ms before the first frame.
            if (m_sleeping) {
                waitWhileAsleep();
                prevTick = armGetSystemTick();
                continue;
            }
            prevTick = armGetSystemTick();
        }

        m_input.update();
        if (m_input.hasUserActivity() || m_fullRateRequested) {
            m_fullRateRequested = false;
            idleSeconds = 0.f;
            idleFrame = 0;
        } else {
            idleSeconds += dt;
        }
        dispatchInput();
        const uint64_t inputDone = armGetSystemTick();

        if (m_activity) {
            m_activity->onUpdate(dt);
            if (!applyPendingActivity()) {
                m_running = false;
                break;
            }
            m_activity->m_rootBox->update(dt);

            if (m_renderEnabled) {
                // Static menus do not need a full GPU submission at 60 Hz.
                // Once the UI has been idle long enough for transitions to
                // settle, on battery present every second vblank (a steady
                // 30 Hz), and every third (20 Hz) after a longer idle. Docked
                // stays at 60 Hz. A moving tween or any new input restores
                // 60 Hz on the next frame. A stride the activity asks for
                // (a still lock screen) skips whole frames instead.
                const bool moving = AnimationManager::instance().anyMoving();
                unsigned stride = 1;
                if (m_idlePresentStride > 1) {
                    if (idleSeconds >= 0.3f)
                        stride = m_idlePresentStride;
                } else if (!moving && idleSeconds >= (m_savingPower ? kSavingHalfRateSec : kIdleHalfRateSec)) {
                    // appletGetOperationMode() is not refreshed without
                    // appletMainLoop, so ask AM, about once a second.
                    if (--dockCheckIn <= 0) {
                        dockCheckIn = 60;
                        u8 mode = AppletOperationMode_Handheld;
                        Service* session = appletGetServiceSession_CommonStateGetter();
                        docked = session
                            && R_SUCCEEDED(serviceDispatchOut(session, 5, mode))
                            && mode == AppletOperationMode_Console;
                    }
                    if (!docked)
                        stride = m_savingPower && idleSeconds >= kSavingRestSec ? 6
                            : idleSeconds >= (m_savingPower ? kSavingThirdRateSec : kIdleThirdRateSec) ? 3 : 2;
                }
                const bool idle = stride == 2 || stride == 3;
                const bool longIdle = stride == 3;
                const uint32_t interval = idle ? stride : 1u;
                m_gpu.setSwapInterval(interval);
                if (stride > 3 && ++idleFrame % stride != 0) {
                    svcSleepThread(16'000'000ULL);
                    continue;
                }
                const uint64_t updateDone = armGetSystemTick();
                m_gpu.beginFrame();
                const uint64_t acquireDone = armGetSystemTick();
                m_renderer->beginFrame();
                if (!m_activity->treeCovered())
                    m_activity->m_rootBox->render(*m_renderer);
                m_activity->onRender(*m_renderer);
                m_renderer->endFrame();
                const uint64_t renderDone = armGetSystemTick();
                m_gpu.endFrame();
                const uint64_t presentDone = armGetSystemTick();
                m_activity->onAfterPresent(*m_renderer);
                const uint64_t frameDone = armGetSystemTick();
                if (m_frameObserver) {
                    FrameTiming timing;
                    timing.inputMs = static_cast<float>(inputDone - nowTick) * tickToMs;
                    timing.updateMs = static_cast<float>(updateDone - inputDone) * tickToMs;
                    timing.acquireMs = static_cast<float>(acquireDone - updateDone) * tickToMs;
                    timing.renderMs = static_cast<float>(renderDone - acquireDone) * tickToMs;
                    timing.presentMs = static_cast<float>(presentDone - renderDone) * tickToMs;
                    timing.afterMs = static_cast<float>(frameDone - presentDone) * tickToMs;
                    timing.totalMs = static_cast<float>(frameDone - nowTick) * tickToMs;
                    timing.gpuMs = m_gpu.gpuMs();
                    timing.gpuWindowMs = m_gpu.partMs(0);
                    timing.gpuLookMs = m_gpu.partMs(1);
                    m_frameObserver(timing);
                }

                if (m_frameStatsSink) {
                    const float updateMs = static_cast<float>(updateDone - nowTick) * tickToMs;
                    const float renderMs = static_cast<float>(frameDone - acquireDone) * tickToMs;
                    const float intervalMs = dt * 1000.f;
                    ++window.frames;
                    if (idle) ++window.idleFrames;
                    if (longIdle) ++window.longIdleFrames;
                    window.seconds += dt;
                    windowIntervalSumMs += intervalMs;
                    window.maxMs = std::max(window.maxMs, intervalMs);
                    window.maxUpdateMs = std::max(window.maxUpdateMs, updateMs);
                    window.maxRenderMs = std::max(window.maxRenderMs, renderMs);
                    // Budget is one vblank per swap interval, plus half a vblank of slack.
                    if (intervalMs > 16.7f * static_cast<float>(interval) + 8.3f) ++window.missed;

                    if (updateMs + renderMs > kSlowFrameWorkMs
                        && static_cast<float>(frameDone - lastSlowReport) * tickToMs > 1000.f) {
                        lastSlowReport = frameDone;
                        FrameStats slow{};
                        slow.slowFrame = true;
                        slow.frames = 1;
                        slow.maxMs = intervalMs;
                        slow.maxUpdateMs = updateMs;
                        slow.maxRenderMs = renderMs;
                        m_frameStatsSink(slow);
                    }
                    if (window.seconds >= kFrameStatsWindowSec) {
                        window.avgMs = windowIntervalSumMs / static_cast<float>(window.frames);
                        m_frameStatsSink(window);
                        window = {};
                        windowIntervalSumMs = 0.f;
                    }
                }
            } else {
                // Yield CPU while another app owns the foreground.
                // Under the 0.1 s dt clamp above, or timers would crawl.
                svcSleepThread(50000000LL); // 50 ms
            }
        }
    }
}

void Application::shutdown() {
#ifndef NXUI_BACKEND_SDL2
    if (g_inDataEventOk) eventClose(&g_inDataEvent);
    g_inDataEventOk = false;
    g_inDataEventTried = false;
#endif
    // Clear all pending animations before destroying the activity so that
    // tween callbacks don't fire on already-destroyed widgets.
    AnimationManager::instance().clear();

    m_input.shutdown();

    if (m_activity) {
        m_activity->onDestroy();
        m_activity.reset();
    }
    m_pendingActivity.reset();
    m_renderer.reset();
    m_gpu.shutdown();
    closeSleepWaitEvent();
}

} // namespace nxui
