#include "ThemeShopTabBuilders.hpp"
#include "core/FolderStore.hpp"

#include <nxui/core/I18n.hpp>
#include <algorithm>

ThemeShopScreen::Tab themeshop::tabs::FoldersTab::build(ThemeShopScreen& screen) {
    using Tab = ThemeShopScreen::Tab;
    using SettingItem = ThemeShopScreen::SettingItem;
    using ItemType = ThemeShopScreen::ItemType;
    auto& i18n = nxui::I18n::instance();

    Tab t;
    t.name = i18n.tr("themeshop.tabs.folders", "Folders");
    t.glyph = ThemeShopScreen::TabGlyph::Folders;

    {
        SettingItem it;
        it.label = i18n.tr("folder.style", "Folder style");
        it.description = i18n.tr("folder.style_desc", "Change look and feel (of all folders)");
        it.type = ItemType::Selector;
        it.options = {
            i18n.tr("folder.style_classic", "Classic"),
            i18n.tr("folder.style_simple", "Simple"),
            i18n.tr("folder.style_minimal", "Minimal"),
            i18n.tr("folder.style_tab", "Tab"),
            i18n.tr("folder.style_ring", "Ring"),
            i18n.tr("folder.style_manila", "Manila"),
            i18n.tr("folder.style_label", "Label"),
        };
        it.intVal = std::clamp(screen.m_folderStyle, 0, switchu::folders::kFolderStyleCount - 1);
        it.onChange = [&screen](SettingItem& self) {
            screen.m_folderStyle = std::clamp(self.intVal, 0, switchu::folders::kFolderStyleCount - 1);
            if (screen.m_folderStyleCb) screen.m_folderStyleCb(screen.m_folderStyle);
        };
        t.items.push_back(std::move(it));
    }

    {
        SettingItem it;
        it.label = i18n.tr("folder.show_cover", "Show cover");
        it.description = i18n.tr("folder.show_cover_desc", "Show first apps icon on folders.");
        it.type = ItemType::Toggle;
        it.boolVal = screen.m_folderShowCover;
        it.anim01 = it.boolVal ? 1.f : 0.f;
        it.onChange = [&screen](SettingItem& self) {
            screen.m_folderShowCover = self.boolVal;
            if (screen.m_folderCoverCb) screen.m_folderCoverCb(self.boolVal);
        };
        t.items.push_back(std::move(it));
    }

    {
        SettingItem it;
        it.label = i18n.tr("folder.default_view", "Default folder view");
        it.description = i18n.tr("folder.default_view_desc", "Layout used when any folder is opened.");
        it.type = ItemType::Selector;
        it.options = {
            i18n.tr("folder.default_view_auto", "Auto"),
            i18n.tr("folder.default_view_grid", "Grid"),
            i18n.tr("folder.default_view_line", "Single-row"),
        };
        it.intVal = std::clamp(screen.m_folderView, 0, 2);
        it.onChange = [&screen](SettingItem& self) {
            screen.m_folderView = std::clamp(self.intVal, 0, 2);
            if (screen.m_folderViewCb) screen.m_folderViewCb(screen.m_folderView);
        };
        t.items.push_back(std::move(it));
    }

    return t;
}
