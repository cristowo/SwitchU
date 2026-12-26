// WiiUMenuApp: the groups of HOME. Each shows only what the player put in it, in
// the view in use; R, or a touch on its name, goes to the next one.

#include "WiiUMenuApp.hpp"
#include "DebugLog.hpp"
#include "HomeOrder.hpp"
#include "widgets/GlossyIcon.hpp"
#include <nxui/core/I18n.hpp>
#include <algorithm>

using switchu::widgets::isWidgetTitleId;
using switchu::widgets::widgetIdFromTitleId;
using switchu::widgets::widgetTitleId;

namespace {
constexpr int kMaxGroupName = 24;

std::string tr(const char* key, const char* english) { return nxui::I18n::instance().tr(key, english); }

std::string trimmed(const std::string& text) {
    const auto from = text.find_first_not_of(" \t\r\n");
    return from == std::string::npos ? std::string() : text.substr(from, text.find_last_not_of(" \t\r\n") - from + 1);
}
} // namespace

const AppConfig::Group* WiiUMenuApp::shownGroup() const {
    return m_group >= 0 && m_group < static_cast<int>(m_config.groups.size())
        ? &m_config.groups[static_cast<std::size_t>(m_group)] : nullptr;
}

std::string WiiUMenuApp::groupName(int group) const {
    return group >= 0 && group < static_cast<int>(m_config.groups.size())
        ? m_config.groups[static_cast<std::size_t>(group)].name : tr("groups.all", "All");
}

// Whether the view on screen can show this, that is (still) on the console.
bool WiiUMenuApp::groupShows(std::uint64_t id) const {
    if (isWidgetTitleId(id)) {
        const auto* widget = m_widgetStore.find(widgetIdFromTitleId(id));
        return widget && !switchu::widgets::supportedSizes(widget->type, m_appLayoutMode).empty();
    }
    return isFolderTitleId(id) ? m_folderStore.find(folderIdFromTitleId(id)) != nullptr : installedApp(id) != nullptr;
}

std::vector<std::uint64_t> WiiUMenuApp::groupTitles(bool folders) const {
    std::vector<std::uint64_t> found;
    const auto* group = shownGroup();
    if (!group) return found;
    const auto add = [&](std::uint64_t id) {
        if (!isWidgetTitleId(id) && isFolderTitleId(id) == folders && groupShows(id)) found.push_back(id);
    };
    for (const std::uint64_t id : group->titles) {
        add(id);
        if (const auto* folder = isFolderTitleId(id) ? m_folderStore.find(folderIdFromTitleId(id)) : nullptr; folder && !folders)
            for (const std::uint64_t inside : folder->titleIds) add(inside);
    }
    std::sort(found.begin(), found.end());
    found.erase(std::unique(found.begin(), found.end()), found.end());
    return found;
}

std::vector<AppEntry> WiiUMenuApp::groupEntries(const AppConfig::Group& group) {
    std::vector<AppEntry> entries;
    for (const std::uint64_t id : group.titles) {
        if (!groupShows(id)) continue;
        entries.push_back(isWidgetTitleId(id) ? widgetEntry(*m_widgetStore.find(widgetIdFromTitleId(id)))
            : isFolderTitleId(id) ? folderEntry(*m_folderStore.find(folderIdFromTitleId(id)))
            : appEntry(*installedApp(id)));
    }
    return entries;
}

GridModel WiiUMenuApp::buildGroupModel(const AppConfig::Group& group) {
    auto entries = groupEntries(group);
    sortHomeRow(entries, m_config.sortMode, [this](const AppEntry& entry) { return lastOpenedAt(entry); });
    GridModel model;
    if (m_appLayoutMode == AppLayoutMode::DynamicLine) {
        for (auto& entry : entries) model.addEntry(std::move(entry));
        return model;
    }
    std::vector<switchu::widgets::WidgetSize> sizes;
    for (const auto& entry : entries) sizes.push_back({entry.widgetColumns, entry.widgetRows});
    for (const int cell : switchu::widgets::packTiles(sizes, activeGridColumns(), activeGridRows())) {
        AppEntry entry;
        if (cell >= 0) entry = std::move(entries[static_cast<std::size_t>(cell)]);
        else if (cell == switchu::widgets::kCoveredCell) entry.kind = GridEntryKind::WidgetContinuation;
        model.addEntry(std::move(entry));
    }
    return model;
}

bool WiiUMenuApp::groupSwitchAvailable() {
    if (!m_grid || m_config.groups.empty() || m_openFolderId != 0 || m_folderCaptureRequested || m_editMode
        || m_pageMoveMode || m_sidebarMoving || m_navigator.route() != switchu::navigation::Route::Home
        || focusRoot() != &rootBox() || m_grid->isLayoutMorphing()
        || m_layoutTransition.kind != LayoutTransitionKind::Idle)
        return false;
    return m_group >= 0 || std::any_of(m_config.groups.begin(), m_config.groups.end(), [this](const auto& group) {
        return std::any_of(group.titles.begin(), group.titles.end(), [this](auto id) { return groupShows(id); });
    });
}

void WiiUMenuApp::nextGroup() {
    int next = m_group + 1;
    for (; next < static_cast<int>(m_config.groups.size()); ++next) { // the empty ones are passed by
        const auto& titles = m_config.groups[static_cast<std::size_t>(next)].titles;
        if (std::any_of(titles.begin(), titles.end(), [this](auto id) { return groupShows(id); })) break;
    }
    setGroup(next < static_cast<int>(m_config.groups.size()) ? next : -1);
    m_audio.playSfx(Sfx::PageChange);
    m_accessibility.announce(groupName(m_group), true, true);
}

// Shows it, on the same game if it is there too (or on the folder it is in).
void WiiUMenuApp::setGroup(int group) {
    if (!m_grid || m_openFolderId != 0) return;
    auto* current = focusManager().current();
    const int at = m_grid->focusedGlobalIndex();
    std::uint64_t focus = at >= 0 && at < m_model.count() ? m_model.at(at).titleId : 0;
    m_group = group;
    GridModel model = buildRootFolderModel();
    const auto has = [&model](std::uint64_t id) {
        return id != 0 && std::any_of(model.entries().begin(), model.entries().end(),
                                      [id](const AppEntry& entry) { return entry.titleId == id; });
    };
    if (!has(focus)) focus = folderTitleId(m_folderStore.folderForTitle(focus));
    if (!has(focus)) {
        const auto first = std::find_if(model.entries().begin(), model.entries().end(),
                                        [](const AppEntry& entry) { return entry.titleId != 0; });
        focus = first != model.entries().end() ? first->titleId : 0;
    }
    DebugLog::log("[groups] %d of %zu, %d cells", m_group, m_config.groups.size(), model.count());
    const bool onGrid = !current || current->tag() == "glossy_icon" || current == m_grid.get();
    applyDisplayModel(std::move(model), focus, false, {}, true);
    if (!onGrid && isCurrentFocusableWidget(current)) { // on the panel, or the bar: it stays
        m_suppressNextNavigateSfx = true;
        focusManager().setFocus(current);
        updateCursor();
    }
    syncPageIndicator();
    if (m_layoutDirty) saveMenuLayout();
}

std::vector<settings::shells::GroupTick> WiiUMenuApp::groupTicks(std::uint64_t id) const {
    std::vector<settings::shells::GroupTick> ticks;
    for (const auto& group : m_config.groups) ticks.push_back({group.name, group.has(id)});
    return ticks;
}

void WiiUMenuApp::setInGroup(std::uint64_t id, int group, bool in) {
    if (group < 0 || group >= static_cast<int>(m_config.groups.size())) return;
    auto& titles = m_config.groups[static_cast<std::size_t>(group)].titles;
    std::erase(titles, id);
    if (in) titles.push_back(id);
    m_groupsDirty |= group == m_group;
    queueConfigSave();
}

void WiiUMenuApp::joinShownGroup(std::uint64_t id) {
    if (shownGroup()) setInGroup(id, m_group, true);
}

void WiiUMenuApp::leaveGroups(std::uint64_t id) {
    for (int i = 0; i < static_cast<int>(m_config.groups.size()); ++i)
        if (m_config.groups[static_cast<std::size_t>(i)].has(id)) setInGroup(id, i, false);
}

// A folder or a widget that is no more: its number may be given to a new one, that
// nobody put there. (An uninstalled app stays: it may come back.)
void WiiUMenuApp::pruneGroups() {
    for (auto& group : m_config.groups)
        std::erase_if(group.titles, [this](std::uint64_t id) {
            return isWidgetTitleId(id) ? m_widgetStore.find(widgetIdFromTitleId(id)) == nullptr
                : isFolderTitleId(id) && m_folderStore.find(folderIdFromTitleId(id)) == nullptr;
        });
}

// The one on screen has changed, and nothing covers it any more.
void WiiUMenuApp::settleGroups() {
    if (m_groupsDirty) setGroup(m_group); // (in a folder, it is made again on the way out)
}

int WiiUMenuApp::tileAnchorAt(int cell) const {
    if (!m_grid || cell < 0 || cell >= m_model.count()) return -1;
    if (m_model.at(cell).titleId != 0) return cell;
    if (m_model.at(cell).kind != GridEntryKind::WidgetContinuation) return -1;
    const int columns = std::max(1, m_grid->columns()), perPage = columns * std::max(1, m_grid->rowsPerPage());
    const int start = cell / perPage * perPage, x = cell % perPage % columns, y = cell % perPage / columns;
    for (int at = start; at < cell; ++at) {
        const auto& entry = m_model.at(at);
        const int left = at % perPage % columns, top = at % perPage / columns;
        if (entry.titleId != 0 && x >= left && x < left + std::max(1, entry.widgetColumns)
            && y >= top && y < top + std::max(1, entry.widgetRows))
            return at;
    }
    return -1;
}

// A group has no empty cells to keep: the one in hand takes the place, in the
// order, of the one it is dropped on, and the rest close up.
bool WiiUMenuApp::placeInGroup(int target) {
    auto& group = m_config.groups[static_cast<std::size_t>(m_group)];
    std::vector<std::uint64_t> order;
    for (const std::uint64_t id : group.titles)
        if (groupShows(id)) order.push_back(id);
    const auto held = std::find(order.begin(), order.end(), m_editHeldTitleId);
    if (held == order.end()) return false;

    const int anchor = tileAnchorAt(target);
    std::size_t place = 0;
    if (anchor >= 0) {
        const auto other = std::find(order.begin(), order.end(), m_model.at(anchor).titleId);
        if (other == order.end()) return false;
        if (other == held) return true;
        place = static_cast<std::size_t>(other - order.begin());
    } else {
        for (int i = 0; i < target; ++i)
            place += m_model.at(i).titleId != 0 && m_model.at(i).titleId != m_editHeldTitleId;
    }
    order.erase(held);
    order.insert(order.begin() + static_cast<std::ptrdiff_t>(std::min(place, order.size())), m_editHeldTitleId);
    if (!storeRowOrder(group.titles, order)) return false;
    queueConfigSave();

    detachEditSourceIcon();
    unbindEditActions();
    GridModel model = buildRootFolderModel();
    for (int i = 0; i < model.count(); ++i)
        if (model.at(i).titleId == m_editHeldTitleId) m_editSourceIndex = m_editTargetIndex = i;
    applyDisplayModel(std::move(model), m_editHeldTitleId, false);
    reattachEditSourceIcon();
    if (auto* focused = m_grid->focusManager().current()) {
        focusManager().setFocus(focused);
        if (focused->tag() == "glossy_icon") bindEditActions(static_cast<GlossyIcon*>(focused));
    }
    return true;
}

void WiiUMenuApp::showMenuBesideGrid(std::string title, std::vector<ContextMenu::Item> items, int selected,
                                     std::function<void()> onCancel) {
    const nxui::Rect content = m_grid->contentRect();
    if (!m_contextMenu->isActive()) {
        m_contextMenuReturnFocus = focusManager().current();
        m_audio.playSfx(Sfx::ModalShow);
    }
    m_contextMenu->show({content.x, content.y + content.height * 0.5f, 1.f, 1.f}, std::move(title), std::move(items),
                        selected, std::move(onCancel));
    focusManager().setFocus(m_contextMenu.get());
}

// + > Groups: each one, to change it, and a new one.
void WiiUMenuApp::showGroupsMenu(int selected) {
    std::vector<ContextMenu::Item> items;
    const int count = static_cast<int>(m_config.groups.size());
    for (int i = 0; i < count; ++i) {
        const auto& group = m_config.groups[static_cast<std::size_t>(i)];
        const auto shown = std::count_if(group.titles.begin(), group.titles.end(),
            [this](auto id) { return groupShows(id) || isWidgetTitleId(id); });
        items.push_back({group.name, [this, i]() { showGroupMenu(i); }, true, shown == 0 ? tr("groups.empty", "Empty: add apps") : std::to_string(shown), 0xE892}); // label
    }
    items.push_back({tr("groups.new", "New group"), [this]() { createGroup(); },
                     count < static_cast<int>(AppConfig::kMaxGroups),
                     count < static_cast<int>(AppConfig::kMaxGroups) ? std::string() : tr("groups.full", "8 at most"),
                     0xE145, count > 0}); // add
    showMenuBesideGrid(tr("groups.title", "Groups"), std::move(items), selected,
                       [this]() { showPageMenu(m_pageMenuRow); });
}

void WiiUMenuApp::showGroupMenu(int group, int selected) {
    const int count = static_cast<int>(m_config.groups.size());
    if (group < 0 || group >= count) return;
    const std::string name = groupName(group);
    const auto move = [this, group](int by) {
        std::swap(m_config.groups[static_cast<std::size_t>(group)], m_config.groups[static_cast<std::size_t>(group + by)]);
        if (m_group == group) m_group += by;
        else if (m_group == group + by) m_group = group;
        queueConfigSave();
        showGroupsMenu(group + by); // where its new place is seen
    };
    std::vector<ContextMenu::Item> items;
    items.push_back({tr("groups.apps", "Choose apps"), [this, group]() { showGroupApps(group); }, true, {}, 0xE5C3}); // apps
    items.push_back({tr("groups.rename", "Rename"), [this, group, name]() {
        m_contextMenu->hide();
        requestTextEntry(tr("groups.rename", "Rename"), tr("groups.name", "Name of the group"), name, kMaxGroupName, false,
            [this, group](const std::string& typed) {
                if (const std::string text = trimmed(typed);
                    !text.empty() && group < static_cast<int>(m_config.groups.size())) {
                    m_config.groups[static_cast<std::size_t>(group)].name = freeGroupName(text, group);
                    queueConfigSave();
                    syncPageIndicator();
                }
                showGroupsMenu(group);
            });
    }, true, {}, 0xE3C9}); // edit
    items.push_back({tr("groups.up", "Move up"), [move]() { move(-1); }, group > 0, {}, 0xE5D8}); // arrow_upward
    items.push_back({tr("groups.down", "Move down"), [move]() { move(1); }, group + 1 < count, {}, 0xE5DB});
    items.push_back({tr("groups.delete", "Delete group"), [this, group]() { askDeleteGroup(group); },
                     true, {}, 0xE872, true, true}); // delete
    showMenuBesideGrid(name, std::move(items), selected, [this, group]() { showGroupsMenu(group); });
}

// Everything HOME can show, ticked if it is in the group.
void WiiUMenuApp::showGroupApps(int group, int selected) {
    if (group < 0 || group >= static_cast<int>(m_config.groups.size())) return;
    std::vector<ContextMenu::Item> items;
    const auto addSorted = [&](std::vector<std::pair<std::string, std::uint64_t>> some) {
        std::sort(some.begin(), some.end(), [](const auto& a, const auto& b) {
            return std::lexicographical_compare(a.first.begin(), a.first.end(), b.first.begin(), b.first.end(),
                [](unsigned char x, unsigned char y) { return std::tolower(x) < std::tolower(y); });
        });
        bool first = !items.empty();
        for (auto& [name, id] : some) {
            const bool in = m_config.groups[static_cast<std::size_t>(group)].has(id);
            items.push_back({std::move(name), [this, group, id, in, row = static_cast<int>(items.size())]() {
                setInGroup(id, group, !in);
                showGroupApps(group, row);
            }, true, {}, in ? 0xE834u : 0xE835u, std::exchange(first, false)}); // check_box, _outline_blank
        }
    };
    std::vector<std::pair<std::string, std::uint64_t>> apps, folders, widgets;
    for (const auto& app : m_allApps) apps.emplace_back(app.title, app.titleId);
    for (const auto& folder : m_folderStore.all()) folders.emplace_back(folder.name, folderTitleId(folder.id));
    for (const auto& widget : m_widgetStore.all()) widgets.emplace_back(widgetTitle(widget), widgetTitleId(widget.id));
    addSorted(std::move(apps));
    addSorted(std::move(folders));
    addSorted(std::move(widgets));
    if (items.empty()) return;
    showMenuBesideGrid(tr("groups.apps", "Choose apps"), std::move(items), selected,
                       [this, group]() { showGroupMenu(group); });
}

// Two with the same name could not be told apart: the second is "Name 2".
std::string WiiUMenuApp::freeGroupName(const std::string& text, int own) const {
    const auto taken = [&](const std::string& name) {
        if (name == groupName(-1)) return true;
        for (int i = 0; i < static_cast<int>(m_config.groups.size()); ++i)
            if (i != own && groupName(i) == name) return true;
        return false;
    };
    std::string name = text;
    for (int n = 2; taken(name); ++n) name = text + " " + std::to_string(n);
    return name;
}

void WiiUMenuApp::createGroup() {
    m_contextMenu->hide();
    requestTextEntry(tr("groups.new", "New group"), tr("groups.name", "Name of the group"), {}, kMaxGroupName, false,
        [this](const std::string& typed) {
            const std::string text = trimmed(typed);
            if (text.empty() || m_config.groups.size() >= AppConfig::kMaxGroups) return;
            m_config.groups.push_back({freeGroupName(text, -1), {}});
            queueConfigSave();
            syncPageIndicator();
            showGroupApps(static_cast<int>(m_config.groups.size()) - 1);
        });
}

void WiiUMenuApp::askDeleteGroup(int group) {
    m_contextMenu->hide();
    m_dialog->show(tr("groups.delete", "Delete group"),
        groupName(group) + "\n" + tr("groups.delete_desc", "Its apps stay on HOME."),
        {{tr("button.cancel", "Cancel"), {}, true},
         {tr("button.delete", "Delete"), [this, group]() {
              if (group >= static_cast<int>(m_config.groups.size())) return;
              m_config.groups.erase(m_config.groups.begin() + group);
              queueConfigSave();
              if (m_group == group) setGroup(-1);
              else if (m_group > group) --m_group;
              syncPageIndicator();
              m_audio.playSfx(Sfx::ConfirmPositive);
          }, true}}, 0, {});
    focusManager().setFocus(m_dialog.get());
    m_audio.playSfx(Sfx::ModalShow);
}
