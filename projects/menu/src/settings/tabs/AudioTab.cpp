#include "TabBuilders.hpp"
#include "core/Config.hpp"
#include <nxui/core/I18n.hpp>
#include <switch.h>
#include <algorithm>
#include <string>
#include <vector>

SettingsScreen::Tab settings::tabs::AudioTab::build(SettingsScreen& screen) {
    using Tab = SettingsScreen::Tab;
    using SettingItem = SettingsScreen::SettingItem;
    using ItemType = SettingsScreen::ItemType;
    auto& i18n = nxui::I18n::instance();
    Tab t;
    t.name = i18n.tr("settings.tabs.audio", "Audio");

    {
        SettingItem it; it.label = i18n.tr("settings.sleep.music_section", "Music"); it.type = ItemType::Section;
        t.items.push_back(std::move(it));
    }

    // HOME's own music and sounds (they were in the Theme Shop's Sounds tab).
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
    for (const bool sfx : {false, true}) {
        SettingItem it;
        it.label = sfx ? i18n.tr("settings.music.sfx_volume", "SFX Volume")
                       : i18n.tr("settings.music.music_volume", "Music Volume");
        it.type = ItemType::Slider;
        float& vol = sfx ? screen.m_sfxVolume : screen.m_musicVolume;
        it.floatVal = std::clamp(vol, 0.f, 1.f);
        it.anim01 = it.floatVal;
        it.onChange = [&screen, &vol, sfx](SettingItem& self) {
            self.anim01 = self.floatVal;
            vol = std::clamp(self.floatVal, 0.f, 1.f);
            auto& cb = sfx ? screen.m_sfxVolumeCb : screen.m_musicVolumeCb;
            if (cb) cb(vol);
        };
        t.items.push_back(std::move(it));
    }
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

    // One row per option, one box per music it applies to. The bits are the
    // source mask (Config.hpp: 1 HOME's own songs, 2 Spotify, 4 YouTube).
    const std::vector<std::string> sourceNames{
        i18n.tr("quicksettings.source_local", "Songs"),
        i18n.tr("quicksettings.source_spotify", "Spotify"),
        i18n.tr("quicksettings.source_youtube", "YouTube"),
    };
    // music_note, headphones, smart_display (Material Icons)
    const std::vector<std::uint32_t> sourceGlyphs{0xE405, 0xF01F, 0xF06A};
    const auto addSourceSelector = [&](const std::string& label, const std::string& desc,
                                       int& sources, auto& callback) {
        SettingItem it; it.label = label; it.type = ItemType::Toggle;
        it.description = desc;
        it.options = sourceNames;
        it.checkGlyphs = sourceGlyphs;
        it.extraHeight = 54.f; // the boxes go under the text, full width
        it.intVal = std::clamp(sources, 0, kMusicSourceAll);
        it.onChange = [&sources, &callback](SettingItem& self) {
            sources = std::clamp(self.intVal, 0, kMusicSourceAll);
            if (callback)
                callback(sources);
        };
        t.items.push_back(std::move(it));
    };

    addSourceSelector(i18n.tr("settings.sleep.music_chip", "Song Tile in HOME"),
        i18n.tr("settings.sleep.music_chip_desc",
            "At the top left of HOME, next to the profile: the cover and bars of the song that is playing."),
        screen.m_musicChip, screen.m_musicChipCb);
    addSourceSelector(i18n.tr("settings.sleep.lock_music", "Music on the Lock Screen"),
        i18n.tr("settings.sleep.lock_music_desc",
            "While a song plays on the lock screen: bars, its name and cover, and controls on L, R and ZR. The screen stays on while it plays."),
        screen.m_lockMusic, screen.m_lockMusicCb);
    addSourceSelector(i18n.tr("settings.sleep.lock_album", "Cover on the Lock Screen"),
        i18n.tr("settings.sleep.lock_album_desc",
            "While it plays, the song's cover takes the middle of the lock screen, with a spinning record and the bars below. Not with a password, which needs the middle."),
        screen.m_lockStyle, screen.m_lockStyleCb);
    addSourceSelector(i18n.tr("settings.sleep.lock_hidden", "Lock Screen Without the Song"),
        i18n.tr("settings.sleep.lock_hidden_desc",
            "It plays with nothing of the song on screen; L, R and ZR still control it. Turns off the two options above for that music, and they turn this off."),
        screen.m_lockHidden, screen.m_lockHiddenCb);
    // What shows the song and what hides it: ticking one clears the other's box.
    {
        const std::size_t hidden = t.items.size() - 1; // after "music" and "cover"
        const auto yields = [&screen](int SettingsScreen::* mask, SettingsScreen::IntCb SettingsScreen::* changed, int to) {
            if (!(screen.*mask & to)) return;
            screen.*mask &= ~to;
            if (screen.*changed) (screen.*changed)(screen.*mask);
        };
        for (std::size_t row = hidden - 2; row <= hidden; ++row)
            t.items[row].onChange = [yields, hides = row == hidden,
                                     set = std::move(t.items[row].onChange)](SettingItem& self) {
                if (hides) {
                    yields(&SettingsScreen::m_lockMusic, &SettingsScreen::m_lockMusicCb, self.intVal);
                    yields(&SettingsScreen::m_lockStyle, &SettingsScreen::m_lockStyleCb, self.intVal);
                } else {
                    yields(&SettingsScreen::m_lockHidden, &SettingsScreen::m_lockHiddenCb, self.intVal);
                }
                set(self);
            };
        t.onUpdate = [hidden](SettingsScreen::Tab& tab, TabbedOverlayScreen& base) {
            auto& owner = static_cast<SettingsScreen&>(base);
            tab.items[hidden - 2].intVal = owner.m_lockMusic;
            tab.items[hidden - 1].intVal = owner.m_lockStyle;
            tab.items[hidden].intVal = owner.m_lockHidden;
        };
    }
    addSourceSelector(i18n.tr("settings.sleep.screen_off_music", "Music With the Screen Off"),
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

    {
        SettingItem it; it.label = i18n.tr("settings.audio.console_section", "Console"); it.type = ItemType::Section;
        t.items.push_back(std::move(it));
    }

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
