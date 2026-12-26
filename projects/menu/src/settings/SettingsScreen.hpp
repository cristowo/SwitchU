#pragma once

#include "TabbedOverlayScreen.hpp"
#include "core/HomeOrientation.hpp"
#include <cstdint>
#include <chrono>
#include <future>

namespace settings::tabs {
class SystemTab;
class AccessibilityTab;
class MusicTab;
class AudioTab;
class DisplayTab;
class InternetTab;
class ControllersTab;
class BluetoothTab;
class SleepTab;
class LockTab;
class HomeRows;
class StorageTab;
}

class SettingsScreen : public TabbedOverlayScreen {
public:
    SettingsScreen();
    ~SettingsScreen() override = default;

    // The tab it opens on next.
    void selectTab(TabGlyph glyph);
    void onWireframeChange(BoolCb cb)   { m_wireframeCb = std::move(cb); }
    void onHomeOrientationChange(std::function<void(HomeOrientation)> cb) {
        m_homeOrientationCb = std::move(cb);
    }
    void onHomeOrientationButtonChange(BoolCb cb) {
        m_homeOrientationButtonCb = std::move(cb);
    }
    void onHomeOrientationCycleChange(std::function<void(std::uint8_t)> cb) {
        m_homeOrientationCycleCb = std::move(cb);
    }
    void onSeparatePortraitLayoutChange(BoolCb cb) {
        m_separatePortraitLayoutCb = std::move(cb);
    }
    void setHomeOrientationState(HomeOrientation orientation, bool button,
                                 std::uint8_t cycle,
                                 bool separatePortraitLayout = false) {
        m_homeOrientation = orientation;
        m_homeOrientationButton = button;
        m_homeOrientationCycle = sanitizeHomeOrientationCycle(
            cycle, orientation, button);
        m_separatePortraitLayout = separatePortraitLayout;
    }
    void onGridColumnsChange(IntCb cb)  { m_gridColumnsCb = std::move(cb); }
    void onGridRowsChange(IntCb cb)     { m_gridRowsCb = std::move(cb); }
    void onUiLanguageChange(StringCb cb) { m_uiLanguageCb = std::move(cb); }
    void onClockUse12HourChange(BoolCb cb) { m_clockUse12HourCb = std::move(cb); }
    void onLockScreenChange(BoolCb cb) { m_lockScreenCb = std::move(cb); }
    void onLockSinglePressChange(BoolCb cb) { m_lockSinglePressCb = std::move(cb); }
    void onUnlockAnimationChange(IntCb cb) { m_unlockAnimationCb = std::move(cb); }
    void onLockMusicChange(IntCb cb) { m_lockMusicCb = std::move(cb); }
    void onLockShapesChange(BoolCb cb) { m_lockShapesCb = std::move(cb); }
    void onScreenOffMusicChange(IntCb cb) { m_screenOffMusicCb = std::move(cb); }
    void onMusicKeepsAwakeChange(BoolCb cb) { m_musicKeepsAwakeCb = std::move(cb); }
    void onMusicEnabledChange(BoolCb cb) { m_musicEnabledCb = std::move(cb); }
    void onMusicVolumeChange(FloatCb cb) { m_musicVolumeCb = std::move(cb); }
    void onSfxVolumeChange(FloatCb cb) { m_sfxVolumeCb = std::move(cb); }
    void onMusicResumePositionChange(BoolCb cb) { m_musicResumePositionCb = std::move(cb); }
    // 1 Spotify, 2 YouTube: stop its service and start it again.
    void onRestartMusicService(IntCb cb) { m_restartMusicServiceCb = std::move(cb); }
    void onLockStyleChange(IntCb cb) { m_lockStyleCb = std::move(cb); }
    void onLockModelChange(IntCb cb) { m_lockModelCb = std::move(cb); }
    void onLockHiddenChange(IntCb cb) { m_lockHiddenCb = std::move(cb); }
    void onMusicChipChange(IntCb cb) { m_musicChipCb = std::move(cb); }
    void onTurntable3dChange(BoolCb cb) { m_turntable3dCb = std::move(cb); }
    void onGlassEffectsChange(BoolCb cb) { m_glassEffectsCb = std::move(cb); }
    void onBatterySaverChange(BoolCb cb) { m_batterySaverCb = std::move(cb); }
    void onSaverPausesMusicChange(BoolCb cb) { m_saverPausesMusicCb = std::move(cb); }
    void onLockPictureChange(StringCb cb) { m_lockPictureCb = std::move(cb); }
    void onLockPasswordAction(VoidCb cb) { m_lockPasswordCb = std::move(cb); }
    void onLockPreview(VoidCb cb) { m_lockPreviewCb = std::move(cb); }
    void onWebClockSyncChange(BoolCb cb) { m_webClockSyncCb = std::move(cb); }
    using ExternalToastCb = std::function<void(const std::string& msg, float holdSeconds)>;
    void onExternalToast(ExternalToastCb cb) { m_externalToastCb = std::move(cb); }
    using ClockSyncBootRetryCb = std::function<void(const std::string& error)>;
    void onClockSyncBootRetry(ClockSyncBootRetryCb cb) {
        m_clockSyncBootRetryCb = std::move(cb);
    }

    void startWebClockSync(bool toastFailureOnly = false);
    void pollClockSync();
    void pollClockVerify();
    void openSettingDropdown(int rawIdx) { openDropdown(rawIdx); }
    void onAccessibilityEnabledChange(BoolCb cb) { m_accessibilityEnabledCb = std::move(cb); }
    void onAccessibilitySpeakHintsChange(BoolCb cb) { m_accessibilitySpeakHintsCb = std::move(cb); }
    void onAccessibilitySpeakContextEveryFocusChange(BoolCb cb) { m_accessibilitySpeakContextEveryFocusCb = std::move(cb); }
    void onAccessibilitySpeakPositionChange(BoolCb cb) { m_accessibilitySpeakPositionCb = std::move(cb); }
    void onAccessibilitySpeechRateChange(IntCb cb) { m_accessibilitySpeechRateCb = std::move(cb); }
    void onNetConnect(VoidCb cb)        { m_netConnectCb = std::move(cb); }
    void onControllerPairing(VoidCb cb) { m_controllerPairingCb = std::move(cb); }
    void onControllerRemapping(VoidCb cb) { m_controllerRemappingCb = std::move(cb); }
    void onControllerTest(VoidCb cb) { m_controllerTestCb = std::move(cb); }
    using SoftwareDeleteCb = std::function<void(uint64_t, const std::string&)>;
    void onSoftwareDelete(SoftwareDeleteCb cb) { m_softwareDeleteCb = std::move(cb); }
    void onSleepRequest(VoidCb cb)      { m_sleepCb = std::move(cb); }
    void onShutdownRequest(VoidCb cb)   { m_shutdownCb = std::move(cb); }
    void onRebootRequest(VoidCb cb)     { m_rebootCb = std::move(cb); }
    // Copies the settings (ConfigBackup.hpp); false when the card refused.
    void onBackup(std::function<bool()> cb) { m_backupCb = std::move(cb); }

    void setWireframeState(bool enabled) { m_wireframeEnabled = enabled; }
    // Opening keeps every tab already built and shows it at once. Each one is
    // rebuilt off the UI thread when next shown and swapped in when ready, so
    // "Loading..." only appears for a tab that never had data.
    void markTabsStale();
    // Tick while hidden (the overlay does not update then): finishes loads and,
    // after startPreload(), builds the remaining tabs one at a time.
    void backgroundTick();
    void startPreload() { m_preload = true; }

    void setUiLanguageOverride(const std::string& tag) {
        m_uiLanguageOverride = tag.empty() ? "auto" : tag;
    }
    void setClockUse12HourState(bool enabled) {
        m_clockUse12Hour = enabled;
    }
    void setLockScreenState(bool enabled) {
        m_lockScreenEnabled = enabled;
    }
    void setLockPasswordState(bool set) { m_lockPasswordSet = set; }
    void setLockSinglePressState(bool enabled) { m_lockSinglePress = enabled; }
    void setUnlockAnimationState(int mode) { m_unlockAnimation = mode; }
    // Source masks (kMusicSource*): HOME's songs, Spotify, YouTube.
    void setLockMusicState(int sources) { m_lockMusic = sources; }
    void setLockShapesState(bool enabled) { m_lockShapes = enabled; }
    void setScreenOffMusicState(int sources) { m_screenOffMusic = sources; }
    void setMusicKeepsAwakeState(bool enabled) { m_musicKeepsAwake = enabled; }
    void setMusicState(bool enabled, float musicVol, float sfxVol, bool resume) {
        m_musicEnabled = enabled; m_musicVolume = musicVol; m_sfxVolume = sfxVol; m_musicResumePosition = resume;
    }
    void setLockStyleState(int style) { m_lockStyle = style; }
    void setLockModelState(int model) { m_lockModel = model; }
    void setLockHiddenState(int sources) { m_lockHidden = sources; }
    void setMusicChipState(int sources) { m_musicChip = sources; }
    void setTurntable3dState(bool on) { m_turntable3d = on; }
    void setGlassEffectsState(bool enabled) { m_glassEffects = enabled; }
    void setBatterySaverState(bool enabled) { m_batterySaver = enabled; }
    void setSaverPausesMusicState(bool enabled) { m_saverPausesMusic = enabled; }
    void setFrameTapLiteEngaged(bool engaged) { m_frameTapLiteEngaged = engaged; }
    void startLockPictures(); // reads the Album off the UI thread
    void setLockPictureState(const std::string& path) { m_lockPicturePath = path; }
    void setWebClockSyncState(bool enabled) {
        m_webClockSyncEnabled = enabled;
    }
    bool webClockSyncEnabled() const { return m_webClockSyncEnabled; }
    void setAccessibilityEnabledState(bool enabled) {
        m_accessibilityEnabled = enabled;
        setAccessibilityVoiceEnabled(enabled);
    }
    void setAccessibilitySpeechState(bool speakHints, bool speakContextEveryFocus,
                                     bool speakPosition, int speechRate) {
        m_accessibilitySpeakHints = speakHints;
        m_accessibilitySpeakContextEveryFocus = speakContextEveryFocus;
        m_accessibilitySpeakPosition = speakPosition;
        m_accessibilitySpeechRate = std::clamp(speechRate, 120, 320);
        setAccessibilitySpeechPreferences(speakHints, speakPosition);
    }

protected:
    void buildTabs() override;
    void ensureTabLoaded(int tabIndex) override;
    void onContentUpdate(float dt) override;
    bool canApplyStashedFocusRestore() const override;
    void syncDisplayBrightnessFromSystem();

private:
    friend class settings::tabs::SystemTab;
    friend class settings::tabs::AccessibilityTab;
    friend class settings::tabs::MusicTab;
    friend class settings::tabs::AudioTab;
    friend class settings::tabs::DisplayTab;
    friend class settings::tabs::InternetTab;
    friend class settings::tabs::ControllersTab;
    friend class settings::tabs::BluetoothTab;
    friend class settings::tabs::SleepTab;
    friend class settings::tabs::LockTab;
    friend class settings::tabs::HomeRows;
    friend class settings::tabs::StorageTab;

    BoolCb m_wireframeCb;
    std::function<void(HomeOrientation)> m_homeOrientationCb;
    BoolCb m_homeOrientationButtonCb;
    std::function<void(std::uint8_t)> m_homeOrientationCycleCb;
    BoolCb m_separatePortraitLayoutCb;
    IntCb m_gridColumnsCb;
    IntCb m_gridRowsCb;
    StringCb m_uiLanguageCb;
    BoolCb m_clockUse12HourCb;
    BoolCb m_lockScreenCb;
    BoolCb m_lockSinglePressCb;
    IntCb m_unlockAnimationCb;
    IntCb m_lockMusicCb;
    BoolCb m_lockShapesCb;
    IntCb m_screenOffMusicCb;
    BoolCb m_musicKeepsAwakeCb;
    BoolCb m_musicEnabledCb;
    FloatCb m_musicVolumeCb;
    FloatCb m_sfxVolumeCb;
    BoolCb m_musicResumePositionCb;
    IntCb m_restartMusicServiceCb;
    IntCb m_lockStyleCb;
    IntCb m_lockModelCb;
    IntCb m_lockHiddenCb;
    IntCb m_musicChipCb;
    BoolCb m_turntable3dCb;
    BoolCb m_glassEffectsCb;
    BoolCb m_batterySaverCb;
    BoolCb m_saverPausesMusicCb;
    StringCb m_lockPictureCb;
    VoidCb m_lockPasswordCb;
    VoidCb m_lockPreviewCb;
    BoolCb m_webClockSyncCb;
    ExternalToastCb m_externalToastCb;
    ClockSyncBootRetryCb m_clockSyncBootRetryCb;
    BoolCb m_accessibilityEnabledCb;
    BoolCb m_accessibilitySpeakHintsCb;
    BoolCb m_accessibilitySpeakContextEveryFocusCb;
    BoolCb m_accessibilitySpeakPositionCb;
    IntCb m_accessibilitySpeechRateCb;
    VoidCb m_netConnectCb;
    VoidCb m_controllerPairingCb;
    VoidCb m_controllerRemappingCb;
    VoidCb m_controllerTestCb;
    SoftwareDeleteCb m_softwareDeleteCb;
    VoidCb m_sleepCb;
    VoidCb m_shutdownCb;
    VoidCb m_rebootCb;
    std::function<bool()> m_backupCb;

    bool m_wireframeEnabled = false;
    HomeOrientation m_homeOrientation = HomeOrientation::Landscape0;
    bool m_homeOrientationButton = false;
    std::uint8_t m_homeOrientationCycle = kHomeOrientationCycleAll;
    bool m_separatePortraitLayout = false;
    std::string m_uiLanguageOverride = "auto";
    bool m_clockUse12Hour = false;
    bool m_lockScreenEnabled = true;
    bool m_lockPasswordSet = false;
    bool m_lockSinglePress = false;
    int m_unlockAnimation = 0;
    int m_lockMusic = 0;
    bool m_lockShapes = false;
    int m_screenOffMusic = 0;
    bool m_musicKeepsAwake = true;
    bool m_musicEnabled = true;
    float m_musicVolume = 0.4f;
    float m_sfxVolume = 0.7f;
    bool m_musicResumePosition = true;
    int m_lockStyle = 0;
    int m_lockModel = 2;
    int m_lockHidden = 0;
    int m_musicChip = 3;
    bool m_turntable3d = false;
    bool m_glassEffects = true;
    bool m_batterySaver = false;
    bool m_saverPausesMusic = true;
    bool m_frameTapLiteEngaged = false;
    std::string m_lockPicturePath;
    std::vector<std::string> m_lockPictures; // the Album's newest, for its list
    std::future<std::vector<std::string>> m_lockPicturesTask;
    bool m_webClockSyncEnabled = false;
    bool m_clockSyncToastFailureOnly = false;
    bool m_accessibilityEnabled = true;
    bool m_accessibilitySpeakHints = true;
    bool m_accessibilitySpeakContextEveryFocus = false;
    bool m_accessibilitySpeakPosition = true;
    int m_accessibilitySpeechRate = 190;
    std::vector<bool> m_loadedTabs;
    std::vector<bool> m_loadingTabs;
    std::vector<std::future<Tab>> m_tabTasks;
    std::vector<bool> m_staleTabs;          // built, but may be out of date
    std::vector<unsigned> m_taskEditGen;    // m_contentEditGen when the load started
    std::vector<std::chrono::steady_clock::time_point> m_taskStart;
    int m_nextPrefetchTab = 0;
    bool m_preload = false;

    struct ClockSyncFetch {
        bool ok = false;
        std::uint64_t posixUtc = 0;
        std::string error;
    };
    std::future<ClockSyncFetch> m_clockSyncFuture;
    std::uint64_t m_clockVerifyPosix = 0;
    int m_clockVerifyFrames = 0;
    bool m_clockVerifyQuiet = false;
    bool m_clockVerifyAnnounced = false;
    float m_brightnessSyncTimer = 0.f;

    Tab buildTabNow(int tabIndex);
    Tab makeLoadingTab(int tabIndex) const;
    void startAsyncTabLoad(int tabIndex);
    void pollTabLoaders();
    void prefetchOneTab();
    void emitClockSyncToast(const std::string& msg, float holdSeconds = 2.5f);
};
