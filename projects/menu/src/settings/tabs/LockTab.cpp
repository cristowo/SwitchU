#include "TabBuilders.hpp"
#include <nxui/core/I18n.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <switchu/lock_picture.hpp>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

// Everything about the lock screen. Customize shows it; the values stay here,
// in the Settings screen.

void SettingsScreen::startLockPictures() {
    // A list nobody looked at is read again: there may be newer pictures.
    if (m_lockPicturesTask.valid() &&
        m_lockPicturesTask.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    m_lockPicturesTask = std::async(std::launch::async, []() {
        nxui::moveToWorkerCores();
        return switchu::lockpicture::newestScreenshots(12);
    });
}

// The newest screenshots of every Album, by date: the file names start with it.
void settings::tabs::LockTab::fillPictures(SettingsScreen& screen, SettingsScreen::SettingItem& it) {
    std::vector<std::string> paths{std::string()};
    std::vector<std::string> labels{nxui::I18n::instance().tr("settings.sleep.lock_picture_none", "HOME, frosted")};
    for (const std::string& path : screen.m_lockPictures) {
        const std::string name = std::filesystem::path(path).filename().string();
        paths.push_back(path);
        labels.push_back(name.size() >= 12
            ? name.substr(0, 4) + "-" + name.substr(4, 2) + "-" + name.substr(6, 2) + " "
                + name.substr(8, 2) + ":" + name.substr(10, 2)
            : name);
    }
    auto current = std::find(paths.begin(), paths.end(), screen.m_lockPicturePath);
    if (current == paths.end()) {
        paths.push_back(screen.m_lockPicturePath);
        labels.push_back(std::filesystem::path(screen.m_lockPicturePath).filename().string());
        current = paths.end() - 1;
    }
    it.options = std::move(labels);
    it.intVal = static_cast<int>(current - paths.begin());
    it.onChange = [&screen, paths = std::move(paths)](SettingsScreen::SettingItem& self) {
        screen.m_lockPicturePath = paths[std::clamp(self.intVal, 0, static_cast<int>(paths.size()) - 1)];
        if (screen.m_lockPictureCb)
            screen.m_lockPictureCb(screen.m_lockPicturePath);
    };
}

SettingsScreen::Tab settings::tabs::LockTab::build(SettingsScreen& screen) {
    using Tab = SettingsScreen::Tab;
    using SettingItem = SettingsScreen::SettingItem;
    using ItemType = SettingsScreen::ItemType;
    auto& i18n = nxui::I18n::instance();
    Tab t;
    t.name = i18n.tr("themeshop.tabs.lock_screen", "Lock Screen");
    t.glyph = SettingsScreen::TabGlyph::LockScreen;

    addSection(t, i18n.tr("settings.sections.lock_unlock", "Lock and unlock"));

    {
        SettingItem it; it.label = i18n.tr("settings.sleep.lock_screen", "Lock Screen"); it.type = ItemType::Toggle;
        it.description = i18n.tr("settings.sleep.lock_screen_desc",
            "Show the lock screen when the console wakes from sleep.");
        it.boolVal = screen.m_lockScreenEnabled;
        it.anim01 = it.boolVal ? 1.f : 0.f;
        it.onChange = [&screen](SettingItem& self) {
            screen.m_lockScreenEnabled = self.boolVal;
            if (screen.m_lockScreenCb)
                screen.m_lockScreenCb(self.boolVal);
        };
        t.items.push_back(std::move(it));
    }

    {
        SettingItem it; it.label = i18n.tr("settings.sleep.lock_single", "Unlock With One Press"); it.type = ItemType::Toggle;
        it.description = i18n.tr("settings.sleep.lock_single_desc",
            "Press A once instead of the same button three times.");
        it.boolVal = screen.m_lockSinglePress;
        it.anim01 = it.boolVal ? 1.f : 0.f;
        it.onChange = [&screen](SettingItem& self) {
            screen.m_lockSinglePress = self.boolVal;
            if (screen.m_lockSinglePressCb)
                screen.m_lockSinglePressCb(self.boolVal);
        };
        t.items.push_back(std::move(it));
    }

    {
        SettingItem it; it.label = i18n.tr("settings.sleep.lock_password", "Lock Password");
        it.type = ItemType::Action;
        it.buttonLabel = screen.m_lockPasswordSet
            ? i18n.tr("button.remove", "Remove")
            : i18n.tr("button.create", "Create");
        it.description = i18n.tr("settings.sleep.lock_password_desc",
            "4 to 8 D-pad presses. Forgot it? Delete config/SwitchU/lock_password from the SD card.");
        it.onChange = [&screen](SettingItem&) {
            if (screen.m_lockPasswordCb)
                screen.m_lockPasswordCb();
        };
        t.items.push_back(std::move(it));
    }

    addSection(t, i18n.tr("settings.sections.lock_look", "Look"));

    const std::size_t picture = t.items.size();
    {
        SettingItem it; it.label = i18n.tr("settings.sleep.lock_picture", "Lock Picture"); it.type = ItemType::Selector;
        it.description = i18n.tr("settings.sleep.lock_picture_desc",
            "A screenshot from the Album, or what is on screen, frosted.");
        fillPictures(screen, it);
        t.items.push_back(std::move(it));
    }

    {
        SettingItem it; it.label = i18n.tr("settings.sleep.lock_shapes", "Animated Theme on Lock Screen"); it.type = ItemType::Toggle;
        it.description = i18n.tr("settings.sleep.lock_shapes_desc",
            "Shows the theme's moving shapes, like its fireflies, on the lock screen. Uses a little more battery.");
        it.boolVal = screen.m_lockShapes;
        it.anim01 = it.boolVal ? 1.f : 0.f;
        it.onChange = [&screen](SettingItem& self) {
            screen.m_lockShapes = self.boolVal;
            if (screen.m_lockShapesCb)
                screen.m_lockShapesCb(self.boolVal);
        };
        t.items.push_back(std::move(it));
    }

    {
        SettingItem it; it.label = i18n.tr("settings.sleep.unlock_animation", "Unlock Animation"); it.type = ItemType::Selector;
        it.description = i18n.tr("settings.sleep.unlock_animation_desc",
            "How the icons come back when you unlock. With an animation, the lock screen shows only the theme's background.");
        it.options = {
            i18n.tr("settings.display.anim_none", "None"),
            i18n.tr("settings.display.anim_fall", "Fall"),
            i18n.tr("settings.display.anim_pop", "Pop In"),
            i18n.tr("settings.display.anim_fade", "Fade"),
        };
        it.intVal = std::clamp(screen.m_unlockAnimation, 0, 3);
        it.onChange = [&screen](SettingItem& self) {
            screen.m_unlockAnimation = std::clamp(self.intVal, 0, 3);
            if (screen.m_unlockAnimationCb)
                screen.m_unlockAnimationCb(screen.m_unlockAnimation);
        };
        t.items.push_back(std::move(it));
    }

    {
        SettingItem it; it.label = i18n.tr("settings.sleep.lock_preview", "Preview Lock Screen");
        it.type = ItemType::Action;
        it.buttonLabel = i18n.tr("button.show", "Show");
        it.description = i18n.tr("settings.sleep.lock_preview_desc", "See the lock screen as it is set now.");
        it.onChange = [&screen](SettingItem&) {
            if (screen.m_lockPreviewCb)
                screen.m_lockPreviewCb();
        };
        t.items.push_back(std::move(it));
    }

    addSection(t, i18n.tr("settings.tabs.music", "Music"));

    addSourceSelector(t, i18n.tr("settings.sleep.lock_music", "Music on the Lock Screen"),
        i18n.tr("settings.sleep.lock_music_desc",
            "While a song plays on the lock screen: bars, its name and cover, and controls on L, R and ZR. The screen stays on while it plays."),
        screen.m_lockMusic, screen.m_lockMusicCb);
    addSourceSelector(t, i18n.tr("settings.sleep.lock_album", "Cover on the Lock Screen"),
        i18n.tr("settings.sleep.lock_album_desc",
            "While it plays, the song's cover takes the middle of the lock screen, with a spinning record and the bars below. Not with a password, which needs the middle."),
        screen.m_lockStyle, screen.m_lockStyleCb);
    addSourceSelector(t, i18n.tr("settings.sleep.lock_hidden", "Lock Screen Without the Song"),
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
        addTurntableRow(t, screen.m_turntable3d, screen.m_turntable3dCb);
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
        t.onUpdate = [&screen, hidden, picture](Tab& tab, TabbedOverlayScreen& base) {
            tab.items[hidden - 2].intVal = screen.m_lockMusic;
            tab.items[hidden - 1].intVal = screen.m_lockStyle;
            tab.items[hidden].intVal = screen.m_lockHidden;
            tab.items[hidden + 1].boolVal = screen.m_turntable3d;
            // The Album's pictures, once read (startLockPictures).
            if (screen.m_lockPicturesTask.valid() && !base.dropdownOpen() &&
                screen.m_lockPicturesTask.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                screen.m_lockPictures = screen.m_lockPicturesTask.get();
                fillPictures(screen, tab.items[picture]);
            }
        };
    }

    return t;
}
