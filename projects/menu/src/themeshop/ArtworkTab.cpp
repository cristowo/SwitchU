#include "ThemeShopTabBuilders.hpp"

#include <nxui/core/I18n.hpp>

#include <algorithm>
#include <cmath>

ThemeShopScreen::Tab themeshop::tabs::ArtworkTab::build(ThemeShopScreen& screen) {
    using ItemType = ThemeShopScreen::ItemType;
    using SettingItem = ThemeShopScreen::SettingItem;
    auto& i18n = nxui::I18n::instance();

    ThemeShopScreen::Tab tab;
    tab.name = i18n.tr("themeshop.tabs.artwork", "Artwork");
    tab.glyph = ThemeShopScreen::TabGlyph::SteamGridDb;

    SettingItem section;
    section.type = ItemType::Section;
    section.label = i18n.tr("settings.steamgriddb.section", "Game artwork");
    tab.items.push_back(std::move(section));

    SettingItem enabled;
    enabled.type = ItemType::Toggle;
    enabled.label = i18n.tr("settings.steamgriddb.enabled", "Display SteamGridDB artwork");
    enabled.description = i18n.tr("settings.steamgriddb.enabled_desc",
        "Where artwork appears.");
    enabled.boolVal = screen.m_steamGridDbEnabled;
    enabled.anim01 = enabled.boolVal ? 1.f : 0.f;
    enabled.onChange = [&screen](SettingItem& item) {
        screen.m_steamGridDbEnabled = item.boolVal;
        if (screen.m_steamGridDbEnabledCb)
            screen.m_steamGridDbEnabledCb(item.boolVal);
    };
    tab.items.push_back(std::move(enabled));

    auto addViewToggle = [&](const char* labelKey, const char* label,
                             const char* descKey, const char* desc,
                             bool& flag) {
        SettingItem item;
        item.type = ItemType::Toggle;
        item.label = i18n.tr(labelKey, label);
        item.description = i18n.tr(descKey, desc);
        item.boolVal = flag;
        item.anim01 = item.boolVal ? 1.f : 0.f;
        item.indentLevel = 1;
        item.enabled = screen.m_steamGridDbEnabled;
        item.onChange = [&screen, &flag](SettingItem& self) {
            if (!screen.m_steamGridDbEnabled)
                return;
            flag = self.boolVal;
            if (screen.m_steamGridDbViewFlagsCb) {
                screen.m_steamGridDbViewFlagsCb(screen.m_steamGridDbShowInGrid,
                                                screen.m_steamGridDbShowInDynamicLine,
                                                screen.m_steamGridDbShowInFolders);
            }
        };
        tab.items.push_back(std::move(item));
    };

    addViewToggle("settings.steamgriddb.show_grid", "Show on grid menu",
                  "settings.steamgriddb.show_grid_desc",
                  "Behind the grid.",
                  screen.m_steamGridDbShowInGrid);
    addViewToggle("settings.steamgriddb.show_line", "Show on single-row menu",
                  "settings.steamgriddb.show_line_desc",
                  "Behind the carousel.",
                  screen.m_steamGridDbShowInDynamicLine);
    addViewToggle("settings.steamgriddb.show_folders", "Show inside folders",
                  "settings.steamgriddb.show_folders_desc",
                  "Inside open folders.",
                  screen.m_steamGridDbShowInFolders);

    SettingItem quality;
    quality.type = ItemType::Selector;
    quality.label = i18n.tr("settings.steamgriddb.hero_quality", "Hero backdrop quality");
    quality.options = {
        i18n.tr("settings.steamgriddb.hero_quality_off", "Off (don't store files)"),
        i18n.tr("settings.steamgriddb.hero_quality_low", "Low (320, 4×)"),
        i18n.tr("settings.steamgriddb.hero_quality_medium", "Medium (640, 2×)"),
        i18n.tr("settings.steamgriddb.hero_quality_high", "High (full 1280)")
    };
    quality.intVal = std::clamp(screen.m_steamGridDbHeroQuality, 0, 3);
    quality.indentLevel = 1;
    quality.enabled = screen.m_steamGridDbEnabled;
    auto applyHeroQualityDesc = [](SettingItem& self) {
        auto& i18n = nxui::I18n::instance();
        if (self.intVal >= 3) {
            self.description = i18n.tr("settings.steamgriddb.hero_quality_high_warn",
                "High uses full-resolution heroes and can hurt HOME performance / hitching.");
            self.descriptionAlert = true;
        } else {
            self.description = i18n.tr("settings.steamgriddb.hero_quality_desc",
                "Adjust hero backdrop for quality/performance.");
            self.descriptionAlert = false;
        }
    };
    applyHeroQualityDesc(quality);
    quality.onChange = [&screen, applyHeroQualityDesc](SettingItem& self) {
        if (!screen.m_steamGridDbEnabled)
            return;
        screen.m_steamGridDbHeroQuality = std::clamp(self.intVal, 0, 3);
        applyHeroQualityDesc(self);
        if (screen.m_steamGridDbHeroQualityCb)
            screen.m_steamGridDbHeroQualityCb(screen.m_steamGridDbHeroQuality);
    };
    tab.items.push_back(std::move(quality));

    SettingItem blur;
    blur.type = ItemType::Slider;
    blur.label = i18n.tr("settings.steamgriddb.hero_blur", "Hero backdrop blur");
    blur.description = i18n.tr("settings.steamgriddb.hero_blur_desc",
        "Adjust Hero blur (hides low quality well).");
    blur.sliderSteps = 10;
    blur.floatVal = std::clamp(screen.m_steamGridDbHeroBlur, 0, 10) / 10.f;
    blur.anim01 = blur.floatVal;
    blur.indentLevel = 1;
    // HOME's background in small: the panel covers the real one.
    blur.extraHeight = 150.f;
    blur.drawExtra = [&screen](nxui::Renderer& ren, const nxui::Rect& area,
                               const nxui::Theme& theme, float opacity) {
        const nxui::Texture* hero = screen.m_heroPreview ? screen.m_heroPreview() : nullptr;
        const float aspect = hero ? static_cast<float>(hero->width()) / static_cast<float>(hero->height())
                                  : 16.f / 9.f;
        const float w = std::min(area.width, area.height * aspect), h = w / aspect;
        const nxui::Rect box{area.x + (area.width - w) * 0.5f, area.y + (area.height - h) * 0.5f, w, h};
        if (hero) ren.drawTextureRounded(hero, box, 12.f, nxui::Color::white().withAlpha(opacity));
        else ren.drawRoundedRect(box, theme.textSecondary.withAlpha(0.14f * opacity), 12.f);
    };
    blur.enabled = screen.m_steamGridDbEnabled && screen.m_steamGridDbHeroQuality != 0;
    blur.onChange = [&screen](SettingItem& self) {
        if (!screen.m_steamGridDbEnabled)
            return;
        screen.m_steamGridDbHeroBlur = std::clamp(
            static_cast<int>(std::lround(self.floatVal * 10.f)), 0, 10);
        if (screen.m_steamGridDbHeroBlurCb)
            screen.m_steamGridDbHeroBlurCb(screen.m_steamGridDbHeroBlur);
    };
    tab.items.push_back(std::move(blur));

    SettingItem apiKey;
    apiKey.type = ItemType::Action;
    apiKey.label = i18n.tr("settings.steamgriddb.api_key", "API key");
    apiKey.buttonLabel = i18n.tr("button.configure", "Configure");
    apiKey.description = screen.m_steamGridDbHasApiKey
        ? i18n.tr("settings.steamgriddb.api_key_set", "Configured (hidden)")
        : i18n.tr("settings.steamgriddb.api_key_missing", "Not configured");
    apiKey.onChange = [&screen](SettingItem&) {
        if (screen.m_steamGridDbApiKeyCb) screen.m_steamGridDbApiKeyCb();
    };
    tab.items.push_back(std::move(apiKey));

    SettingItem scanSection;
    scanSection.type = ItemType::Section;
    scanSection.label = i18n.tr("settings.steamgriddb.scan_section", "Covers for every game");
    tab.items.push_back(std::move(scanSection));

    // What to download: a row of boxes per kind of tile. They write to the bools.
    // crop_square, image, panorama, wallpaper, crop_portrait, title (Material Icons)
    struct Box { bool* on; std::uint32_t glyph; std::string name; };
    const auto addBoxes = [&](std::string label, std::string desc, std::vector<Box> boxes) {
        SettingItem item;
        item.type = ItemType::Toggle;
        item.label = std::move(label);
        item.description = std::move(desc);
        item.extraHeight = 54.f;
        std::vector<bool*> flags;
        for (std::size_t i = 0; i < boxes.size(); ++i) {
            flags.push_back(boxes[i].on);
            item.checkGlyphs.push_back(boxes[i].glyph);
            item.options.push_back(std::move(boxes[i].name));
            item.intVal |= *boxes[i].on << i;
        }
        item.onChange = [&screen, flags](SettingItem& self) {
            for (std::size_t i = 0; i < flags.size(); ++i)
                *flags[i] = (self.intVal >> i) & 1;
            if (screen.m_steamGridDbScanKindsCb)
                screen.m_steamGridDbScanKindsCb(screen.m_steamGridDbScan);
        };
        tab.items.push_back(std::move(item));
    };
    auto& wanted = screen.m_steamGridDbScan;
    addBoxes(i18n.tr("settings.steamgriddb.scan_square", "Square tiles"),
             i18n.tr("settings.steamgriddb.scan_square_desc", "1×1 and 2×2. With both, the cover is shown."),
             {{&wanted.square, 0xE3C6, i18n.tr("game.cover_square", "Square cover")},
              {&wanted.icon, 0xE3F4, i18n.tr("game.cover_icon", "Replacement icon")}});
    addBoxes(i18n.tr("settings.steamgriddb.scan_wide", "Wide tiles"),
             i18n.tr("settings.steamgriddb.scan_wide_desc", "2×1 and 4×2. With both, the cover is shown."),
             {{&wanted.wide, 0xE40B, i18n.tr("game.cover_wide", "Wide cover")},
              {&wanted.heroTile, 0xE1BC, i18n.tr("game.cover_hero", "Background with the logo")}});
    addBoxes(i18n.tr("settings.steamgriddb.scan_other", "Tall tiles and HOME"),
             i18n.tr("settings.steamgriddb.scan_other_desc",
                     "The background isn't downloaded with its quality Off."),
             {{&wanted.posters, 0xE3C5, i18n.tr("game.cover_tall", "Vertical cover")},
              {&wanted.heroes, 0xE1BC, i18n.tr("settings.steamgriddb.scan_heroes", "HOME background")},
              {&wanted.logos, 0xE264, i18n.tr("settings.steamgriddb.scan_logos", "Logos")}});

    SettingItem all;
    all.type = ItemType::Toggle;
    all.label = i18n.tr("settings.steamgriddb.scan_all", "Also games that already have a cover");
    all.description = i18n.tr("settings.steamgriddb.scan_all_desc",
        "They switch to the kind chosen here; nothing you have is deleted.");
    all.boolVal = wanted.all;
    all.anim01 = all.boolVal ? 1.f : 0.f;
    all.onChange = [&screen](SettingItem& self) {
        screen.m_steamGridDbScan.all = self.boolVal;
        if (screen.m_steamGridDbScanKindsCb)
            screen.m_steamGridDbScanKindsCb(screen.m_steamGridDbScan);
    };
    tab.items.push_back(std::move(all));

    SettingItem scan;
    scan.type = ItemType::Action;
    scan.label = i18n.tr("settings.steamgriddb.scan", "Download for every game");
    scan.buttonLabel = i18n.tr("button.download", "Download");
    scan.description = i18n.tr("settings.steamgriddb.scan_desc",
        "What is ticked above. Found by name; the first one SteamGridDB shows.");
    scan.onChange = [&screen](SettingItem&) {
        if (screen.m_steamGridDbRunning) {
            screen.requestToast(nxui::I18n::instance().tr(
                "settings.steamgriddb.already_running", "A scan is already running."));
            return;
        }
        if (!screen.m_steamGridDbHasApiKey) {
            screen.requestToast(nxui::I18n::instance().tr(
                "settings.steamgriddb.need_key", "Configure an API key first."));
            return;
        }
        auto kinds = screen.m_steamGridDbScan;
        kinds.heroes = kinds.heroes && screen.m_steamGridDbHeroQuality != 0;
        if (!kinds.any()) {
            screen.requestToast(nxui::I18n::instance().tr(
                "settings.steamgriddb.scan_none", "Enable at least one artwork kind."));
            return;
        }
        if (screen.m_steamGridDbScrapeCb) screen.m_steamGridDbScrapeCb();
    };
    tab.items.push_back(std::move(scan));

    SettingItem clearAll;
    clearAll.type = ItemType::Action;
    clearAll.label = i18n.tr("settings.steamgriddb.clear_all", "Delete every cover");
    clearAll.buttonLabel = i18n.tr("button.delete", "Delete");
    clearAll.description = i18n.tr("settings.steamgriddb.clear_all_desc",
        "Covers, backgrounds and logos of every game and folder. Asks first.");
    clearAll.destructive = true;
    clearAll.onChange = [&screen](SettingItem&) {
        if (screen.m_steamGridDbClearAllCb)
            screen.m_steamGridDbClearAllCb();
    };
    tab.items.push_back(std::move(clearAll));

    SettingItem storageSection;
    storageSection.type = ItemType::Section;
    storageSection.label = i18n.tr("settings.steamgriddb.storage_section", "Artwork storage");
    tab.items.push_back(std::move(storageSection));

    SettingItem clearCaches;
    clearCaches.type = ItemType::Action;
    clearCaches.label = i18n.tr("settings.steamgriddb.clear_decode_caches",
                                "Rebuild image caches");
    clearCaches.buttonLabel = i18n.tr("button.clear", "Clear");
    clearCaches.description = i18n.tr("settings.steamgriddb.clear_decode_caches_desc",
        "Refresh cached previews; downloaded artwork is kept.");
    clearCaches.onChange = [&screen](SettingItem&) {
        if (screen.m_steamGridDbClearDecodeCachesCb)
            screen.m_steamGridDbClearDecodeCachesCb();
    };
    tab.items.push_back(std::move(clearCaches));

    SettingItem clearUnused;
    clearUnused.type = ItemType::Action;
    clearUnused.label = i18n.tr("settings.steamgriddb.clear_unused",
                                "Remove unused artwork");
    clearUnused.buttonLabel = i18n.tr("button.remove", "Remove");
    clearUnused.description = i18n.tr("settings.steamgriddb.clear_unused_desc",
        "Delete SteamGridDB folders for titles not in your library.");
    clearUnused.destructive = true;
    clearUnused.onChange = [&screen](SettingItem&) {
        if (screen.m_steamGridDbClearUnusedCb)
            screen.m_steamGridDbClearUnusedCb();
    };
    tab.items.push_back(std::move(clearUnused));

    tab.onUpdate = [](ThemeShopScreen::Tab& current, TabbedOverlayScreen& base) {
        auto& owner = static_cast<ThemeShopScreen&>(base);
        // 0 section, 1 master, 2-6 views/quality/blur, 7 API key, then the download.
        for (std::size_t i = 2; i <= 6; ++i)
            current.items[i].enabled = owner.m_steamGridDbEnabled;
        current.items[6].enabled = owner.m_steamGridDbEnabled
            && owner.m_steamGridDbHeroQuality != 0;
        current.items[7].description = owner.m_steamGridDbHasApiKey
            ? nxui::I18n::instance().tr("settings.steamgriddb.api_key_set", "Configured (hidden)")
            : nxui::I18n::instance().tr("settings.steamgriddb.api_key_missing", "Not configured");
    };

    return tab;
}
