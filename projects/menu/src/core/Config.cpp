#include "Config.hpp"
#include "FolderStore.hpp"
#include "widgets/FolderPalette.hpp"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <nlohmann/json.hpp>
#include <mutex>
#include <system_error>

namespace {

static constexpr const char* kLegacyConfigPath = "sdmc:/config/SwitchU/config.json";
static constexpr const char* kLegacyBackupPath = "sdmc:/config/SwitchU/config.json.bak";
std::mutex g_configSaveMutex;

template <typename T>
void readJsonOpt(const nlohmann::json& j, const char* key, T& out) {
    auto it = j.find(key);
    if (it != j.end() && !it->is_null()) {
        try {
            out = it->get<T>();
        } catch (...) {
        }
    }
}

} // namespace

bool AppConfig::load() {
    // The previous copy is tried when the current one is missing or unreadable.
    // A crash used to cost the player every setting they had ever chosen --
    // including tutorialCompleted, which is why the tutorial greeted them again
    // after the theme crash. Losing the last change is acceptable; losing the
    // whole file is not. Legacy paths remain last so existing installations
    // migrate without taking precedence over the new settings file.
    nlohmann::json j;
    bool parsed = false;
    for (const char* path : {kConfigPath, kBackupPath,
                             kLegacyConfigPath, kLegacyBackupPath}) {
        std::ifstream f(path);
        if (!f.is_open()) continue;
        try {
            f >> j;
            parsed = true;
            break;
        } catch (...) {
            // Truncated or half-written: fall through to the backup.
        }
    }
    if (!parsed) return false;

    readJsonOpt(j, "musicEnabled", musicEnabled);
    readJsonOpt(j, "musicVolume", musicVolume);
    readJsonOpt(j, "musicSource", musicSource);
    musicSource = std::clamp(musicSource, 0, 2);
    readJsonOpt(j, "sfxVolume", sfxVolume);
    readJsonOpt(j, "musicTrackIndex", musicTrackIndex);
    readJsonOpt(j, "musicTrackKey", musicTrackKey);
    readJsonOpt(j, "musicPositionSeconds", musicPositionSeconds);
    readJsonOpt(j, "musicResumePosition", musicResumePosition);
    readJsonOpt(j, "musicShuffle", musicShuffle);
    readJsonOpt(j, "musicRepeatMode", musicRepeatMode);
    musicPlaylistOrder.clear();
    if (auto it = j.find("musicPlaylistOrder"); it != j.end() && it->is_array()) {
        for (const auto& item : *it) {
            if (item.is_string())
                musicPlaylistOrder.push_back(item.get<std::string>());
        }
    }
    readJsonOpt(j, "gridColumns", gridColumns);
    readJsonOpt(j, "gridRows", gridRows);
    readJsonOpt(j, "cartridgeColumns", cartridgeColumns);
    readJsonOpt(j, "cartridgeRows", cartridgeRows);
    {
        std::string modeStr;
        readJsonOpt(j, "appLayoutMode", modeStr);
        if (modeStr == "dynamic_line" || modeStr == "line")
            appLayoutMode = AppLayoutMode::DynamicLine;
        else if (modeStr == "grid")
            appLayoutMode = AppLayoutMode::Grid;
    }
    {
        std::string orientStr;
        readJsonOpt(j, "homeOrientation", orientStr);
        if (!orientStr.empty())
            homeOrientation = homeOrientationFromString(orientStr);
    }
    readJsonOpt(j, "homeOrientationButton", homeOrientationButton);
    {
        int cycle = static_cast<int>(kHomeOrientationCycleAll);
        readJsonOpt(j, "homeOrientationCycle", cycle);
        homeOrientationCycle = sanitizeHomeOrientationCycle(
            static_cast<std::uint8_t>(std::clamp(cycle, 0, 15)),
            homeOrientation,
            homeOrientationButton);
    }
    readJsonOpt(j, "separatePortraitLayout", separatePortraitLayout);
    readJsonOpt(j, "actionHintStyle", actionHintStyle);
    readJsonOpt(j, "cursorMotionMode", cursorMotionMode);
    readJsonOpt(j, "pageTransitionMode", pageTransitionMode);
    readJsonOpt(j, "endlessScroll", endlessScroll);
    readJsonOpt(j, "rowSidesLow", rowSidesLow);
    readJsonOpt(j, "uiLanguageOverride", uiLanguageOverride);
    readJsonOpt(j, "soundPreset", soundPreset);
    readJsonOpt(j, "defaultProfileEnabled", defaultProfileEnabled);
    readJsonOpt(j, "defaultProfileUid", defaultProfileUid);
    readJsonOpt(j, "lastUserUid", lastUserUid);
    for (auto [key, list] : {std::pair{"sidebarLeft", &sidebarLeft}, std::pair{"sidebarRight", &sidebarRight}}) {
        list->clear();
        if (auto it = j.find(key); it != j.end() && it->is_array())
            for (const auto& item : *it)
                if (item.is_string()) list->push_back(item.get<std::string>());
    }
    sidebarIcons.clear();
    if (auto it = j.find("sidebarIcons"); it != j.end() && it->is_object())
        for (const auto& [id, path] : it->items())
            if (path.is_string()) sidebarIcons[id] = path.get<std::string>();
    readJsonOpt(j, "hiddenViews", hiddenViews);
    hiddenViews = hiddenHomeViews(hiddenViews);
    hiddenApps.clear();
    if (auto it = j.find("hiddenApps"); it != j.end()) {
        const auto hide = [this](const std::string& id, unsigned views) {
            const std::uint64_t titleId = std::strtoull(id.c_str(), nullptr, 16);
            if (titleId != 0 && (views & kEveryHomeView) != 0) hiddenApps[titleId] = views & kEveryHomeView;
        };
        if (it->is_object()) {
            for (const auto& [id, views] : it->items())
                if (views.is_number_unsigned()) hide(id, views.get<unsigned>());
        } else if (it->is_array()) { // a list, when it was from all of them
            for (const auto& item : *it)
                if (item.is_string()) hide(item.get<std::string>(), kEveryHomeView);
        }
    }
    groups.clear();
    if (auto it = j.find("groups"); it != j.end() && it->is_array())
        for (const auto& item : *it) {
            if (groups.size() >= kMaxGroups) break;
            if (!item.is_object() || !item.contains("name") || !item["name"].is_string()) continue;
            Group group{item["name"].get<std::string>(), {}};
            if (group.name.empty()) continue;
            if (const auto ids = item.find("titles"); ids != item.end() && ids->is_array())
                for (const auto& id : *ids)
                    if (id.is_string())
                        if (const std::uint64_t titleId = std::strtoull(id.get<std::string>().c_str(), nullptr, 16);
                            titleId != 0 && !group.has(titleId))
                            group.titles.push_back(titleId);
            groups.push_back(std::move(group));
        }
    readJsonOpt(j, "tutorialCompleted", tutorialCompleted);
    readJsonOpt(j, "clockUse12Hour", clockUse12Hour);
    readJsonOpt(j, "lockScreenEnabled", lockScreenEnabled);
    readJsonOpt(j, "lockSinglePress", lockSinglePress);
    if (j.contains("unlockAnimation")) {
        readJsonOpt(j, "unlockAnimation", unlockAnimation);
    } else {
        bool lockCascade = false; // the old on/off switch for the fall
        readJsonOpt(j, "lockCascade", lockCascade);
        unlockAnimation = lockCascade ? 1 : 0;
    }
    // Older settings had one switch for both sources.
    const auto sourcesOf = [&j](const char* key, const char* legacyKey, int& out) {
        bool legacy = false;
        readJsonOpt(j, legacyKey, legacy);
        out = legacy ? kMusicSourceAll : 0;
        readJsonOpt(j, key, out);
        out = std::clamp(out, 0, kMusicSourceAll);
    };
    sourcesOf("lockMusicSources", "lockMusic", lockMusicSources);
    readJsonOpt(j, "lockShapes", lockShapes);
    sourcesOf("screenOffMusicSources", "screenOffMusic", screenOffMusicSources);
    readJsonOpt(j, "musicKeepsAwake", musicKeepsAwake);
    {
        int legacyStyle = 0; // the build before had one style for both
        readJsonOpt(j, "lockStyle", legacyStyle);
        lockAlbumSources = legacyStyle == 1 ? kMusicSourceAll : 0;
        readJsonOpt(j, "lockAlbumSources", lockAlbumSources);
        lockAlbumSources = std::clamp(lockAlbumSources, 0, kMusicSourceAll);
    }
    readJsonOpt(j, "lockMusicModel", lockMusicModel);
    lockMusicModel = std::clamp(lockMusicModel, 1, 3);
    readJsonOpt(j, "lockHiddenSources", lockHiddenSources);
    lockHiddenSources = std::clamp(lockHiddenSources, 0, kMusicSourceAll) & ~(lockMusicSources | lockAlbumSources);
    readJsonOpt(j, "musicChipSources", musicChipSources);
    readJsonOpt(j, "turntable3d", turntable3d);
    musicChipSources = std::clamp(musicChipSources, 0, kMusicSourceAll);
    // YouTube had Spotify's bit before it had its own: it keeps what it had.
    if (!j.contains("musicSourcesYouTube"))
        for (int* mask : {&lockMusicSources, &screenOffMusicSources, &lockAlbumSources, &musicChipSources})
            if (*mask & kMusicSourceSpotify) *mask |= kMusicSourceYouTube;
    readJsonOpt(j, "glassEffects", glassEffects);
    readJsonOpt(j, "lockPicturePath", lockPicturePath);
    readJsonOpt(j, "actionHintsVisible", actionHintsVisible);
    readJsonOpt(j, "showPageArrows", showPageArrows);
    readJsonOpt(j, "homeStripRow", homeStripRow);
    homeStripRow = std::clamp(homeStripRow, 0, 1);
    readJsonOpt(j, "homeStripAlign", homeStripAlign);
    homeStripAlign = std::clamp(homeStripAlign, 0, 2);
    readJsonOpt(j, "giftWrapNewInstalls", giftWrapNewInstalls);
    readJsonOpt(j, "webClockSyncEnabled", webClockSyncEnabled);
    readJsonOpt(j, "accessibilityEnabled", accessibilityEnabled);
    readJsonOpt(j, "accessibilitySpeakHints", accessibilitySpeakHints);
    readJsonOpt(j, "accessibilitySpeakContextEveryFocus", accessibilitySpeakContextEveryFocus);
    readJsonOpt(j, "accessibilitySpeakPosition", accessibilitySpeakPosition);
    readJsonOpt(j, "accessibilitySpeechRate", accessibilitySpeechRate);
    readJsonOpt(j, "steamGridDbEnabled", steamGridDbEnabled);
    readJsonOpt(j, "steamGridDbShowInGrid", steamGridDbShowInGrid);
    readJsonOpt(j, "steamGridDbShowInDynamicLine", steamGridDbShowInDynamicLine);
    readJsonOpt(j, "steamGridDbShowInFolders", steamGridDbShowInFolders);
    {
        // It was a SteamGridDB switch: posters or squares.
        bool posters = true;
        readJsonOpt(j, "steamGridDbShowPosterInDynamicLine", posters);
        int shape = posters && steamGridDbEnabled ? 1 : 0;
        readJsonOpt(j, "rowShape", shape);
        rowShape = static_cast<RowShape>(std::clamp(shape, 0, kRowShapes - 1));
        const auto color = [](int value, int least) {
            return value < 0 ? std::max(value, least) : switchu::folders::sanitizeColorIndex(value);
        };
        shellColors.fill(kShellOwnColor);
        readJsonOpt(j, "caseColor", shellColors[static_cast<std::size_t>(RowShape::Case)]); // it was the only one
        if (auto it = j.find("shellColors"); it != j.end() && it->is_array())
            for (std::size_t i = 0; i < shellColors.size() && i < it->size(); ++i)
                if ((*it)[i].is_number_integer()) shellColors[i] = (*it)[i].get<int>();
        for (int& value : shellColors) value = color(value, kShellCoverColor);
        readJsonOpt(j, "themeColors", themeColors);
        myColors.clear();
        if (auto it = j.find("myColors"); it != j.end() && it->is_array())
            for (const auto& own : *it) {
                if (!own.is_number_integer() || myColors.size() >= 10) continue;
                const int value = own.get<int>();
                if (value < 0 || !switchu::folders::isCustomColor(value)) continue;
                const int clean = switchu::folders::sanitizeColorIndex(value);
                if (std::find(myColors.begin(), myColors.end(), clean) == myColors.end()) myColors.push_back(clean);
            }
        const auto gameShell = [](int shell) {
            return shell >= static_cast<int>(RowShape::Cartridge) && shell < kRowShapes
                && shell != static_cast<int>(RowShape::Mixed);
        };
        int usual = static_cast<int>(RowShape::Cartridge);
        readJsonOpt(j, "usualShell", usual);
        usualShell = gameShell(usual) ? static_cast<RowShape>(usual) : RowShape::Cartridge;
        gameShells.clear();
        if (auto it = j.find("gameShells"); it != j.end() && it->is_object())
            for (const auto& [id, own] : it->items()) {
                if (!own.is_array() || own.size() != 2 || !own[0].is_number_integer() || !own[1].is_number_integer())
                    continue;
                const int shell = own[0].get<int>();
                const std::uint64_t titleId = std::strtoull(id.c_str(), nullptr, 16);
                if (titleId != 0 && gameShell(shell))
                    gameShells[titleId] = {static_cast<RowShape>(shell), color(own[1].get<int>(), kShellSameColor)};
            }
        if (auto it = j.find("launchMotions"); it != j.end() && it->is_array())
            for (std::size_t i = 0; i < launchMotions.size() && i < it->size(); ++i) {
                const auto all = launchMotionsOf(static_cast<LaunchKind>(i));
                const int motion = (*it)[i].is_number_integer() ? (*it)[i].get<int>() : -1;
                for (const LaunchMotion each : all)
                    if (static_cast<int>(each) == motion) launchMotions[i] = each;
            }
        int close = static_cast<int>(launchClose);
        readJsonOpt(j, "launchClose", close);
        if (close >= 0 && close <= static_cast<int>(LaunchClose::Fade)) launchClose = static_cast<LaunchClose>(close);
        boxInside.clear();
        int inBoxes = static_cast<int>(BoxInside::Cartridge);
        readJsonOpt(j, "usualInside", inBoxes);
        usualInside = inBoxes == static_cast<int>(BoxInside::Disc) ? BoxInside::Disc : BoxInside::Cartridge;
        if (auto it = j.find("boxInside"); it != j.end() && it->is_object())
            for (const auto& [id, inside] : it->items()) {
                const std::uint64_t titleId = std::strtoull(id.c_str(), nullptr, 16);
                const int what = inside.is_number_integer() ? inside.get<int>() : 0;
                if (titleId != 0 && (what == static_cast<int>(BoxInside::Disc) || what == static_cast<int>(BoxInside::Cartridge)))
                    boxInside[titleId] = static_cast<BoxInside>(what);
            }
        std::erase_if(boxInside, [this](const auto& own) { return own.second == usualInside; });
    }
    readJsonOpt(j, "steamGridDbShowLogoInDynamicLine", steamGridDbShowLogoInDynamicLine);
    readJsonOpt(j, "steamGridDbHeroQuality", steamGridDbHeroQuality);
    {
        int qualityScale = 0;
        readJsonOpt(j, "steamGridDbHeroQualityScale", qualityScale);
        if (qualityScale < 4) {
            // v1: 0 Standard, 1 Sharp → Medium / High.
            steamGridDbHeroQuality = (steamGridDbHeroQuality == 1) ? 3 : 2;
        }
        steamGridDbHeroQuality = std::clamp(steamGridDbHeroQuality, 0, 3);
    }
    if (auto it = j.find("steamGridDbHeroBlur"); it != j.end() && !it->is_null()) {
        try {
            if (it->is_boolean())
                steamGridDbHeroBlur = it->get<bool>() ? 6 : 0;
            else
                steamGridDbHeroBlur = it->get<int>();
        } catch (...) {
        }
    }
    {
        int blurSteps = 0;
        readJsonOpt(j, "steamGridDbHeroBlurSteps", blurSteps);
        if (blurSteps != 10) {
            static constexpr int kMap[] = {0, 3, 6, 10};
            steamGridDbHeroBlur = kMap[std::clamp(steamGridDbHeroBlur, 0, 3)];
        }
        steamGridDbHeroBlur = std::clamp(steamGridDbHeroBlur, 0, 10);
    }
    readJsonOpt(j, "steamGridDbScanHeroes", steamGridDbScanHeroes);
    readJsonOpt(j, "steamGridDbScanLogos", steamGridDbScanLogos);
    readJsonOpt(j, "steamGridDbScanPosters", steamGridDbScanPosters);
    readJsonOpt(j, "steamGridDbScanSquare", steamGridDbScanSquare);
    readJsonOpt(j, "steamGridDbScanWide", steamGridDbScanWide);
    readJsonOpt(j, "steamGridDbScanAll", steamGridDbScanAll);
    steamGridDbScanSquare = std::clamp(steamGridDbScanSquare, 0, 3);
    steamGridDbScanWide = std::clamp(steamGridDbScanWide, 0, 3);
    readJsonOpt(j, "steamGridDbApiKey", steamGridDbApiKey);
    readJsonOpt(j, "sortMode", sortMode);
    readJsonOpt(j, "sortLargeTiles", sortLargeTiles);
    readJsonOpt(j, "iconContrastAdapt", iconContrastAdapt);
    readJsonOpt(j, "batterySaver", batterySaver);
    readJsonOpt(j, "saverPausesMusic", saverPausesMusic);
    readJsonOpt(j, "lockScreenEnabled", lockScreenEnabled);
    readJsonOpt(j, "themeIconPackOverride", themeIconPackOverride);
    readJsonOpt(j, "themeMusicOverride", themeMusicOverride);
    readJsonOpt(j, "themeMusicAddToPlaylist", themeMusicAddToPlaylist);
    readJsonOpt(j, "themeMusicPlayOnApply", themeMusicPlayOnApply);
    iconPackTints.clear();
    if (auto it = j.find("iconPackTints"); it != j.end() && it->is_object()) {
        for (auto& [packId, value] : it->items()) {
            if (!value.is_object() || packId.empty())
                continue;
            IconPackTint tint;
            readJsonOpt(value, "enabled", tint.enabled);
            readJsonOpt(value, "flatten", tint.flatten);
            readJsonOpt(value, "grayscale", tint.grayscale);
            readJsonOpt(value, "matchTheme", tint.matchTheme);
            readJsonOpt(value, "hue", tint.hue);
            readJsonOpt(value, "sat", tint.sat);
            readJsonOpt(value, "light", tint.light);
            readJsonOpt(value, "color", tint.color);
            tint.color = tint.color > 0 && switchu::folders::isCustomColor(tint.color)
                ? switchu::folders::sanitizeColorIndex(tint.color) : 0;
            if (tint.matchTheme)
                tint.enabled = true;
            tint.hue = std::clamp(tint.hue, 0.f, 1.f);
            tint.sat = std::clamp(tint.sat, 0.f, 1.f);
            tint.light = std::clamp(tint.light, 0.f, 1.f);
            // Legacy pack ids (grayscale/solid/tinted) → atmos.
            std::string id = packId;
            if (id == "tinted" || id == "grayscale" || id == "solid")
                id = "atmos";
            iconPackTints[id] = tint;
        }
    } else {
        bool legacyEnabled = false;
        float legacyHue = 0.5f, legacySat = 0.5f, legacyLight = 0.5f;
        readJsonOpt(j, "iconCustomTint", legacyEnabled);
        readJsonOpt(j, "iconTintHue", legacyHue);
        readJsonOpt(j, "iconTintSat", legacySat);
        readJsonOpt(j, "iconTintLight", legacyLight);
        if (legacyEnabled
            || std::fabs(legacyHue - 0.5f) > 0.0005f
            || std::fabs(legacySat - 0.5f) > 0.0005f
            || std::fabs(legacyLight - 0.5f) > 0.0005f) {
            IconPackTint tint;
            tint.enabled = legacyEnabled;
            tint.hue = std::clamp(legacyHue, 0.f, 1.f);
            tint.sat = std::clamp(legacySat, 0.f, 1.f);
            tint.light = std::clamp(legacyLight, 0.f, 1.f);
            std::string packId = "default";
            readJsonOpt(j, "iconPack", packId);
            if (packId.empty())
                packId = "default";
            iconPackTints[packId] = tint;
        }
    }
    readJsonOpt(j, "lastOpenedSequence", lastOpenedSequence);
    lastOpened.clear();
    if (auto it = j.find("lastOpened"); it != j.end() && it->is_object()) {
        for (auto& [key, value] : it->items()) {
            if (!value.is_number_unsigned()) continue;
            const auto titleId = std::strtoull(key.c_str(), nullptr, 16);
            if (titleId != 0)
                lastOpened.emplace_back(titleId, value.get<std::uint64_t>());
        }
    }
    readJsonOpt(j, "themePreset", themePreset);
    readJsonOpt(j, "iconPack", iconPack);
    if (iconPack.empty())
        iconPack = "default";
    else if (iconPack == "tinted" || iconPack == "grayscale" || iconPack == "solid")
        iconPack = "atmos";
    readJsonOpt(j, "autoThemeMode", autoThemeMode);
    readJsonOpt(j, "autoThemeRotation", autoThemeRotation);
    readJsonOpt(j, "autoThemeRotationHours", autoThemeRotationHours);
    readJsonOpt(j, "autoThemeRotationBag", autoThemeRotationBag);
    autoThemeRotationHours.resize(autoThemeRotation.size(), 0);
    readJsonOpt(j, "autoThemeDayPreset", autoThemeDayPreset);
    readJsonOpt(j, "autoThemeNightPreset", autoThemeNightPreset);
    readJsonOpt(j, "autoThemeDayStartHour", autoThemeDayStartHour);
    readJsonOpt(j, "autoThemeNightStartHour", autoThemeNightStartHour);
    readJsonOpt(j, "autoThemeGeoResolved", autoThemeGeoResolved);
    readJsonOpt(j, "autoThemeGeoLat", autoThemeGeoLat);
    readJsonOpt(j, "autoThemeGeoLon", autoThemeGeoLon);
    readJsonOpt(j, "autoThemeGeoCity", autoThemeGeoCity);
    readJsonOpt(j, "folderStyle", folderStyle);
    const bool hasShowCoverKey = j.find("folderShowCover") != j.end();
    readJsonOpt(j, "folderShowCover", folderShowCover);
    readJsonOpt(j, "folderCaseOpen", folderCaseOpen);
    readJsonOpt(j, "folderCaseShell", folderCaseShell);
    folderCaseShell = std::clamp(folderCaseShell, 0, kFolderShells - 1);
    readJsonOpt(j, "folderDefaultView", folderDefaultView);
    folderDefaultView = std::clamp(folderDefaultView, 0, 3);

    if (musicVolume < 0.f) musicVolume = 0.f;
    if (musicVolume > 1.f) musicVolume = 1.f;
    if (sfxVolume   < 0.f) sfxVolume   = 0.f;
    if (sfxVolume   > 1.f) sfxVolume   = 1.f;
    gridColumns = std::clamp(gridColumns, 1, 8);
    gridRows = std::clamp(gridRows, 1, 5);
    cartridgeColumns = std::clamp(cartridgeColumns, 1, 8);
    cartridgeRows = std::clamp(cartridgeRows, 1, 5);
    if (actionHintStyle != "panel" && actionHintStyle != "capsules")
        actionHintStyle = "capsules";
    cursorMotionMode = std::clamp(cursorMotionMode, 0, 1);
    pageTransitionMode = std::clamp(pageTransitionMode, 0, 4);
    unlockAnimation = std::clamp(unlockAnimation, 0, 3);
    if (uiLanguageOverride.empty()) uiLanguageOverride = "auto";
    if (soundPreset.empty()) soundPreset = "wiiu";
    if (!defaultProfileEnabled) defaultProfileUid.clear();
    accessibilitySpeechRate = std::clamp(accessibilitySpeechRate, 120, 320);
    sortMode = std::clamp(sortMode, 0, 2);
    if (themePreset.empty()) themePreset = "Default Light";
    if (!hasShowCoverKey) {
        // Local 9-style table used while vetting Cover/Plate as separate styles.
        switch (folderStyle) {
            case 0: // Classic
            case 1: // Simple
                break;
            case 2: // Cover → Simple + cover
                folderStyle = switchu::folders::kFolderStyleSimple;
                folderShowCover = true;
                break;
            case 3: folderStyle = switchu::folders::kFolderStyleMinimal; break;
            case 4: folderStyle = switchu::folders::kFolderStyleTab; break;
            case 5: folderStyle = switchu::folders::kFolderStyleRing; break;
            case 6: folderStyle = switchu::folders::kFolderStyleManila; break;
            case 7: folderStyle = switchu::folders::kFolderStyleClassic; break; // Plate
            case 8: folderStyle = switchu::folders::kFolderStyleLabel; break;
            default:
                folderStyle = switchu::folders::kDefaultFolderStyle;
                break;
        }
    }
    folderStyle = std::clamp(folderStyle, 0, switchu::folders::kFolderStyleCount - 1);

    if (autoThemeMode != "off" && autoThemeMode != "manual" && autoThemeMode != "geo" &&
        autoThemeMode != "random" && autoThemeMode != "schedule")
        autoThemeMode = "off";
    autoThemeDayStartHour = std::clamp(autoThemeDayStartHour, 0, 23);
    autoThemeNightStartHour = std::clamp(autoThemeNightStartHour, 0, 23);
    if (autoThemeGeoLat < -90.0 || autoThemeGeoLat > 90.0
        || autoThemeGeoLon < -180.0 || autoThemeGeoLon > 180.0) {
        autoThemeGeoResolved = false;
        autoThemeGeoLat = 0.0;
        autoThemeGeoLon = 0.0;
        autoThemeGeoCity.clear();
    }

    return true;
}

bool writeFileSwapped(const char* path, const char* backup, const std::string& text) {
    // Written beside the real file and swapped in, never over it. Truncating
    // the live config and then dying mid-write is how a crash used to reset
    // every setting to its default: load() found a half-written file, failed to
    // parse it, and started from scratch. The staging file absorbs that risk.
    const std::string staging = std::string(path) + ".part";

    {
        std::ofstream f(staging, std::ios::trunc);
        if (!f.is_open()) return false;
        f << text;
        f.flush();
        if (!f.good()) {
            f.close();
            std::remove(staging.c_str());
            return false;
        }
    }

    // The outgoing copy becomes the backup rather than being deleted, so the
    // window in which neither file is complete costs nothing.
    std::remove(backup);
    std::rename(path, backup);   // absent on the very first save
    if (std::rename(staging.c_str(), path) != 0) {
        std::remove(staging.c_str());
        std::rename(backup, path);
        return false;
    }
    // No commit here: save() is submitted to the thread pool, so this ran on a
    // worker while the main thread was also writing. Committing an fs session
    // from two threads at once is its own hazard, and the author's build -
    // which does not corrupt - commits nowhere.
    return true;
}

bool AppConfig::save() const {
    // Settings closes are persisted by a worker while launch actions
    // can save on the UI thread. Both use the same staging filename, so those
    // writes must never overlap.
    const std::lock_guard<std::mutex> saveLock(g_configSaveMutex);
    std::error_code ec;
    std::filesystem::create_directory("sdmc:/config", ec);
    ec.clear();
    std::filesystem::create_directory(kConfigDir, ec);

    nlohmann::json j;
    j["musicEnabled"] = musicEnabled;
    j["musicVolume"] = musicVolume;
    j["musicSource"] = musicSource;
    j["sfxVolume"] = sfxVolume;
    j["musicTrackIndex"] = musicTrackIndex;
    j["musicTrackKey"] = musicTrackKey;
    j["musicPositionSeconds"] = musicPositionSeconds;
    j["musicResumePosition"] = musicResumePosition;
    j["musicShuffle"] = musicShuffle;
    j["musicRepeatMode"] = std::clamp(musicRepeatMode, 0, 2);
    j["musicPlaylistOrder"] = musicPlaylistOrder;
    j["gridColumns"] = std::clamp(gridColumns, 1, 8);
    j["gridRows"] = std::clamp(gridRows, 1, 5);
    j["cartridgeColumns"] = std::clamp(cartridgeColumns, 1, 8);
    j["cartridgeRows"] = std::clamp(cartridgeRows, 1, 5);
    j["appLayoutMode"] = (appLayoutMode == AppLayoutMode::DynamicLine) ? "dynamic_line" : "grid";
    j["homeOrientation"] = homeOrientationToString(homeOrientation);
    j["homeOrientationButton"] = homeOrientationButton;
    j["homeOrientationCycle"] = static_cast<int>(sanitizeHomeOrientationCycle(
        homeOrientationCycle, homeOrientation, homeOrientationButton));
    j["separatePortraitLayout"] = separatePortraitLayout;
    j["actionHintStyle"] = actionHintStyle == "panel" ? "panel" : "capsules";
    j["cursorMotionMode"] = std::clamp(cursorMotionMode, 0, 1);
    j["pageTransitionMode"] = std::clamp(pageTransitionMode, 0, 4);
    j["endlessScroll"] = endlessScroll;
    j["rowSidesLow"] = rowSidesLow;
    j["uiLanguageOverride"] = uiLanguageOverride;
    j["soundPreset"] = soundPreset;
    j["defaultProfileEnabled"] = defaultProfileEnabled;
    j["defaultProfileUid"] = defaultProfileEnabled ? defaultProfileUid : std::string();
    j["lastUserUid"] = lastUserUid;
    j["sidebarLeft"] = sidebarLeft;
    j["sidebarRight"] = sidebarRight;
    j["sidebarIcons"] = sidebarIcons;
    j["hiddenViews"] = hiddenViews;
    {
        auto hidden = nlohmann::json::object();
        for (const auto& [id, views] : hiddenApps) {
            char hex[17];
            std::snprintf(hex, sizeof(hex), "%016llX", static_cast<unsigned long long>(id));
            hidden[hex] = views;
        }
        j["hiddenApps"] = std::move(hidden);
    }
    j["groups"] = nlohmann::json::array();
    for (const auto& group : groups) {
        auto titles = nlohmann::json::array();
        for (const std::uint64_t id : group.titles) {
            char hex[17];
            std::snprintf(hex, sizeof(hex), "%016llX", static_cast<unsigned long long>(id));
            titles.push_back(hex);
        }
        j["groups"].push_back({{"name", group.name}, {"titles", std::move(titles)}});
    }
    j["tutorialCompleted"] = tutorialCompleted;
    j["clockUse12Hour"] = clockUse12Hour;
    j["lockScreenEnabled"] = lockScreenEnabled;
    j["lockSinglePress"] = lockSinglePress;
    j["unlockAnimation"] = std::clamp(unlockAnimation, 0, 3);
    j["lockMusicSources"] = lockMusicSources;
    j["lockShapes"] = lockShapes;
    j["screenOffMusicSources"] = screenOffMusicSources;
    j["musicKeepsAwake"] = musicKeepsAwake;
    j["lockAlbumSources"] = lockAlbumSources;
    j["lockMusicModel"] = lockMusicModel;
    j["lockHiddenSources"] = lockHiddenSources;
    j["musicChipSources"] = musicChipSources;
    j["turntable3d"] = turntable3d;
    j["musicSourcesYouTube"] = true;
    j["glassEffects"] = glassEffects;
    j["lockPicturePath"] = lockPicturePath;
    j["actionHintsVisible"] = actionHintsVisible;
    j["showPageArrows"] = showPageArrows;
    j["homeStripRow"] = homeStripRow;
    j["homeStripAlign"] = homeStripAlign;
    j["giftWrapNewInstalls"] = giftWrapNewInstalls;
    j["webClockSyncEnabled"] = webClockSyncEnabled;
    j["accessibilityEnabled"] = accessibilityEnabled;
    j["accessibilitySpeakHints"] = accessibilitySpeakHints;
    j["accessibilitySpeakContextEveryFocus"] = accessibilitySpeakContextEveryFocus;
    j["accessibilitySpeakPosition"] = accessibilitySpeakPosition;
    j["accessibilitySpeechRate"] = std::clamp(accessibilitySpeechRate, 120, 320);
    j["steamGridDbEnabled"] = steamGridDbEnabled;
    j["steamGridDbShowInGrid"] = steamGridDbShowInGrid;
    j["steamGridDbShowInDynamicLine"] = steamGridDbShowInDynamicLine;
    j["steamGridDbShowInFolders"] = steamGridDbShowInFolders;
    j["rowShape"] = static_cast<int>(rowShape);
    j["shellColors"] = shellColors;
    j["usualShell"] = static_cast<int>(usualShell);
    j["themeColors"] = themeColors;
    j["myColors"] = myColors;
    {
        auto own = nlohmann::json::object();
        for (const auto& [id, shell] : gameShells) {
            char hex[17];
            std::snprintf(hex, sizeof(hex), "%016llX", static_cast<unsigned long long>(id));
            own[hex] = {static_cast<int>(shell.shell), shell.color};
        }
        j["gameShells"] = std::move(own);
    }
    j["launchMotions"] = nlohmann::json::array();
    for (const LaunchMotion motion : launchMotions) j["launchMotions"].push_back(static_cast<int>(motion));
    j["launchClose"] = static_cast<int>(launchClose);
    j["usualInside"] = static_cast<int>(usualInside);
    {
        auto known = nlohmann::json::object();
        for (const auto& [id, inside] : boxInside) {
            char hex[17];
            std::snprintf(hex, sizeof(hex), "%016llX", static_cast<unsigned long long>(id));
            known[hex] = static_cast<int>(inside);
        }
        j["boxInside"] = std::move(known);
    }
    j["steamGridDbShowLogoInDynamicLine"] = steamGridDbShowLogoInDynamicLine;
    j["steamGridDbHeroQuality"] = std::clamp(steamGridDbHeroQuality, 0, 3);
    j["steamGridDbHeroQualityScale"] = 4;
    j["steamGridDbHeroBlur"] = std::clamp(steamGridDbHeroBlur, 0, 10);
    j["steamGridDbHeroBlurSteps"] = 10;
    j["steamGridDbScanHeroes"] = steamGridDbScanHeroes;
    j["steamGridDbScanLogos"] = steamGridDbScanLogos;
    j["steamGridDbScanPosters"] = steamGridDbScanPosters;
    j["steamGridDbScanSquare"] = steamGridDbScanSquare;
    j["steamGridDbScanWide"] = steamGridDbScanWide;
    j["steamGridDbScanAll"] = steamGridDbScanAll;
    j["steamGridDbApiKey"] = steamGridDbApiKey;
    j["sortMode"] = std::clamp(sortMode, 0, 2);
    j["sortLargeTiles"] = sortLargeTiles;
    j["iconContrastAdapt"] = iconContrastAdapt;
    j["batterySaver"] = batterySaver;
    j["saverPausesMusic"] = saverPausesMusic;
    j["lockScreenEnabled"] = lockScreenEnabled;
    j["themeIconPackOverride"] = themeIconPackOverride;
    j["themeMusicOverride"] = themeMusicOverride;
    j["themeMusicAddToPlaylist"] = themeMusicAddToPlaylist;
    j["themeMusicPlayOnApply"] = themeMusicPlayOnApply;
    {
        nlohmann::json tints = nlohmann::json::object();
        for (const auto& [packId, tint] : iconPackTints) {
            if (packId.empty())
                continue;
            tints[packId] = {
                {"enabled", tint.enabled},
                {"flatten", tint.flatten},
                {"grayscale", tint.grayscale},
                {"matchTheme", tint.matchTheme},
                {"hue", std::clamp(tint.hue, 0.f, 1.f)},
                {"sat", std::clamp(tint.sat, 0.f, 1.f)},
                {"light", std::clamp(tint.light, 0.f, 1.f)},
                {"color", tint.color},
            };
        }
        j["iconPackTints"] = std::move(tints);
    }
    j["lastOpenedSequence"] = lastOpenedSequence;
    {
        nlohmann::json opened = nlohmann::json::object();
        char key[17];
        for (const auto& entry : lastOpened) {
            std::snprintf(key, sizeof(key), "%016llX",
                          static_cast<unsigned long long>(entry.first));
            opened[key] = entry.second;
        }
        j["lastOpened"] = std::move(opened);
    }
    j["themePreset"] = themePreset;
    j["iconPack"] = iconPack.empty() ? "default" : iconPack;
    j["autoThemeMode"] = (autoThemeMode == "manual" || autoThemeMode == "geo" ||
                          autoThemeMode == "random" || autoThemeMode == "schedule")
        ? autoThemeMode : "off";
    j["autoThemeRotation"] = autoThemeRotation;
    j["autoThemeRotationHours"] = autoThemeRotationHours;
    j["autoThemeRotationBag"] = autoThemeRotationBag;
    j["autoThemeDayPreset"] = autoThemeDayPreset;
    j["autoThemeNightPreset"] = autoThemeNightPreset;
    j["autoThemeDayStartHour"] = std::clamp(autoThemeDayStartHour, 0, 23);
    j["autoThemeNightStartHour"] = std::clamp(autoThemeNightStartHour, 0, 23);
    j["autoThemeGeoResolved"] = autoThemeGeoResolved;
    j["autoThemeGeoLat"] = autoThemeGeoLat;
    j["autoThemeGeoLon"] = autoThemeGeoLon;
    j["autoThemeGeoCity"] = autoThemeGeoCity;
    j["folderStyle"] = std::clamp(folderStyle, 0, switchu::folders::kFolderStyleCount - 1);
    j["folderShowCover"] = folderShowCover;
    j["folderCaseOpen"] = folderCaseOpen;
    j["folderCaseShell"] = folderCaseShell;
    j["folderDefaultView"] = std::clamp(folderDefaultView, 0, 3);

    return writeFileSwapped(kConfigPath, kBackupPath, j.dump(2));
}
