#include "TabBuilders.hpp"
#include "core/Config.hpp"
#include <nxui/core/I18n.hpp>
#include <switch.h>
#include <algorithm>
#include <string>
#include <vector>

// One row per option, one box per music it applies to. The bits are the
// source mask (Config.hpp: 1 HOME's own songs, 2 Spotify, 4 YouTube).
void settings::tabs::addSourceSelector(SettingsScreen::Tab& tab, const std::string& label,
                                       const std::string& desc, int& sources,
                                       SettingsScreen::IntCb& callback) {
    auto& i18n = nxui::I18n::instance();
    SettingsScreen::SettingItem it;
    it.label = label;
    it.type = SettingsScreen::ItemType::Toggle;
    it.description = desc;
    it.options = {i18n.tr("quicksettings.source_local", "Songs"),
                  i18n.tr("quicksettings.source_spotify", "Spotify"),
                  i18n.tr("quicksettings.source_youtube", "YouTube")};
    // music_note, headphones, smart_display (Material Icons)
    it.checkGlyphs = {0xE405, 0xF01F, 0xF06A};
    it.extraHeight = 54.f; // the boxes go under the text, full width
    it.intVal = std::clamp(sources, 0, kMusicSourceAll);
    it.onChange = [&sources, &callback](SettingsScreen::SettingItem& self) {
        sources = std::clamp(self.intVal, 0, kMusicSourceAll);
        if (callback)
            callback(sources);
    };
    tab.items.push_back(std::move(it));
}

namespace {
void addTurntableRow(SettingsScreen::Tab& tab, bool& on, SettingsScreen::BoolCb& callback) {
    auto& i18n = nxui::I18n::instance();
    SettingsScreen::SettingItem it;
    it.label = i18n.tr("settings.sleep.turntable_3d", "Music in 3D");
    it.description = i18n.tr("settings.sleep.turntable_3d_desc",
        "A turntable in the music menu; the record and its sleeve on the lock screen, with its cover on; both in the music widget too. The right stick moves them; the volume is ZL + right stick.");
    it.type = SettingsScreen::ItemType::Toggle;
    it.boolVal = on;
    it.anim01 = on ? 1.f : 0.f;
    it.onChange = [&on, &callback](SettingsScreen::SettingItem& self) {
        on = self.boolVal;
        if (callback) callback(on);
    };
    tab.items.push_back(std::move(it));
}

void addVolume(SettingsScreen::Tab& tab, const std::string& label, float& volume,
               SettingsScreen::FloatCb& callback) {
    SettingsScreen::SettingItem it;
    it.label = label;
    it.type = SettingsScreen::ItemType::Slider;
    it.floatVal = std::clamp(volume, 0.f, 1.f);
    it.anim01 = it.floatVal;
    it.onChange = [&volume, &callback](SettingsScreen::SettingItem& self) {
        self.anim01 = self.floatVal;
        volume = std::clamp(self.floatVal, 0.f, 1.f);
        if (callback) callback(volume);
    };
    tab.items.push_back(std::move(it));
}
} // namespace

SettingsScreen::Tab settings::tabs::MusicTab::build(SettingsScreen& screen) {
    using Tab = SettingsScreen::Tab;
    using SettingItem = SettingsScreen::SettingItem;
    using ItemType = SettingsScreen::ItemType;
    auto& i18n = nxui::I18n::instance();
    Tab t;
    t.name = i18n.tr("settings.tabs.music", "Music");

    addSection(t, i18n.tr("page_tools.home", "HOME menu"));
    {
        SettingItem it; it.label = i18n.tr("settings.music.menu_music", "Menu Music"); it.type = ItemType::Toggle;
        it.boolVal = screen.m_musicEnabled;
        it.anim01 = it.boolVal ? 1.f : 0.f;
        it.onChange = [&screen](SettingItem& self) {
            screen.m_musicEnabled = self.boolVal;
            if (screen.m_musicEnabledCb) screen.m_musicEnabledCb(self.boolVal);
        };
        t.items.push_back(std::move(it));
    }
    addVolume(t, i18n.tr("settings.music.music_volume", "Music Volume"),
              screen.m_musicVolume, screen.m_musicVolumeCb);
    {
        SettingItem it; it.label = i18n.tr("settings.music.resume_on_home", "Resume music on return home");
        it.description = i18n.tr("settings.music.resume_on_home_desc",
            "When possible, continue mid-track after HOME or reboot.");
        it.type = ItemType::Toggle;
        it.boolVal = screen.m_musicResumePosition;
        it.anim01 = it.boolVal ? 1.f : 0.f;
        it.onChange = [&screen](SettingItem& self) {
            screen.m_musicResumePosition = self.boolVal;
            if (screen.m_musicResumePositionCb) screen.m_musicResumePositionCb(self.boolVal);
        };
        t.items.push_back(std::move(it));
    }

    addSection(t, i18n.tr("settings.music.while_playing", "While music plays"));
    addSourceSelector(t, i18n.tr("settings.sleep.music_chip", "Song Tile in HOME"),
        i18n.tr("settings.sleep.music_chip_desc",
            "At the top left of HOME, next to the profile: the cover and bars of the song that is playing."),
        screen.m_musicChip, screen.m_musicChipCb);
    addTurntableRow(t, screen.m_turntable3d, screen.m_turntable3dCb);
    t.items.push_back(screen.movedRow(i18n.tr("settings.sleep.lock_music", "Music on the Lock Screen"),
                                      SettingsScreen::kLockTab));
    addSourceSelector(t, i18n.tr("settings.sleep.screen_off_music", "Music With the Screen Off"),
        i18n.tr("settings.sleep.screen_off_music_desc",
            "In HOME, handheld: while music plays, the power button only turns the screen off. The console stays awake and uses more battery than in sleep mode."),
        screen.m_screenOffMusic, screen.m_screenOffMusicCb);

    {
        SettingItem it; it.label = i18n.tr("settings.sleep.music_keeps_awake", "No Auto-Sleep With Music"); it.type = ItemType::Toggle;
        it.description = i18n.tr("settings.sleep.music_keeps_awake_desc",
            "In HOME and on the lock screen: while music plays, the console does not go to sleep by itself. It still does with the power button.");
        it.boolVal = screen.m_musicKeepsAwake;
        it.anim01 = it.boolVal ? 1.f : 0.f;
        it.onChange = [&screen](SettingItem& self) {
            screen.m_musicKeepsAwake = self.boolVal;
            if (screen.m_musicKeepsAwakeCb)
                screen.m_musicKeepsAwakeCb(self.boolVal);
        };
        t.items.push_back(std::move(it));
    }

    addSection(t, i18n.tr("settings.music.services", "Spotify and YouTube"));
    // When Spotify or YouTube stops answering: its service starts over.
    for (const int source : {1, 2}) {
        SettingItem it;
        it.label = source == 1 ? i18n.tr("settings.sleep.restart_spotify", "Restart Spotify")
                               : i18n.tr("settings.sleep.restart_youtube", "Restart YouTube Music");
        it.description = i18n.tr("settings.sleep.restart_music_desc",
            "If it stops responding: its background service closes and starts again. The song stops.");
        it.type = ItemType::Action;
        it.buttonLabel = i18n.tr("settings.sleep.restart", "Restart");
        it.onChange = [&screen, source](SettingItem&) {
            if (screen.m_restartMusicServiceCb)
                screen.m_restartMusicServiceCb(source);
        };
        t.items.push_back(std::move(it));
    }

    return t;
}

SettingsScreen::Tab settings::tabs::AudioTab::build(SettingsScreen& screen) {
    using Tab = SettingsScreen::Tab;
    using SettingItem = SettingsScreen::SettingItem;
    using ItemType = SettingsScreen::ItemType;
    auto& i18n = nxui::I18n::instance();
    Tab t;
    t.name = i18n.tr("settings.tabs.audio", "Sound");

    addSection(t, i18n.tr("page_tools.home", "HOME menu"));
    addVolume(t, i18n.tr("settings.music.sfx_volume", "SFX Volume"),
              screen.m_sfxVolume, screen.m_sfxVolumeCb);

    addSection(t, i18n.tr("settings.audio.console_section", "Console"));

    {
        SettingItem it; it.label = i18n.tr("settings.audio.speaker_auto_mute", "Speaker Auto-Mute"); it.type = ItemType::Toggle;
        it.description = i18n.tr("settings.audio.speaker_auto_mute_desc", "Mute speakers automatically when headphones are connected.");
        bool val = false;
        setsysGetSpeakerAutoMuteFlag(&val);
        it.boolVal = val;
        it.anim01 = val ? 1.f : 0.f;
        it.onChange = [](SettingItem& self) {
            setsysSetSpeakerAutoMuteFlag(self.boolVal);
        };
        t.items.push_back(std::move(it));
    }

    {
        // OS shows a loud-headphone warning until the user acknowledges it
        // (count > 0). Expose as a toggle so you can reset it to show again.
        SettingItem it;
        it.label = i18n.tr("settings.audio.headphone_warning", "Headphone Volume Warning");
        it.description = i18n.tr(
            "settings.audio.headphone_warning_desc",
            "Warn when headphone volume is high. Turn off after you acknowledge it, or turn on to show the warning again.");
        it.type = ItemType::Toggle;
        u32 count = 0;
        setsysGetHeadphoneVolumeWarningCount(&count);
        // On = warning still active (not yet acknowledged).
        it.boolVal = (count == 0);
        it.anim01 = it.boolVal ? 1.f : 0.f;
        it.onChange = [](SettingItem& self) {
            setsysSetHeadphoneVolumeWarningCount(self.boolVal ? 0u : 1u);
        };
        t.items.push_back(std::move(it));
    }

    {
        SettingItem it; it.label = i18n.tr("settings.audio.tv_audio_output", "TV Audio Output"); it.type = ItemType::Selector;
        it.description = i18n.tr("settings.audio.tv_audio_output_desc", "Select audio format sent to TV over HDMI.");
        it.options = {
            i18n.tr("settings.audio.mono", "Mono"),
            i18n.tr("settings.audio.stereo", "Stereo"),
            i18n.tr("settings.audio.surround", "Surround")
        };

        SetSysAudioOutputMode mode = (SetSysAudioOutputMode)1;
        setsysGetAudioOutputMode(SetSysAudioOutputModeTarget_Unknown0, &mode);
        it.intVal = std::clamp((int)mode, 0, 2);
        it.onChange = [](SettingItem& self) {
            setsysSetAudioOutputMode(SetSysAudioOutputModeTarget_Unknown0,
                                     (SetSysAudioOutputMode)self.intVal);
        };
        t.items.push_back(std::move(it));
    }

    return t;
}
