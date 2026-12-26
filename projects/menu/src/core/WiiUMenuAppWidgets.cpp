// HOME's widgets: what each one shows, does and asks for. How they look is
// widgets/WidgetFace.cpp; the screen that adds and changes them,
// settings/WidgetEditScreen.cpp. Music and playlists: WiiUMenuAppMusic.cpp.
#include <switchu/control_cache.hpp>
#include "WiiUMenuApp.hpp"
#include "DebugLog.hpp"
#include "settings/SettingItemWidgets.hpp" // tileFace
#include "settings/tabs/TabBuilders.hpp" // queryStorageSize
#include "widgets/GlossyIcon.hpp"
#include <nxui/core/I18n.hpp>
#include <nxui/core/ImageDecode.hpp>
#include <nxui/core/SharedFonts.hpp>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <random>
#include <unordered_set>

using namespace switchu::widgets;
using Ask = WidgetEditScreen::Ask;
using ArtKind = GameOptionsScreen::ArtworkKind;

namespace {

std::string tr(const char* key, const char* fallback) {
    return nxui::I18n::instance().tr(key, fallback);
}

bool isFile(const std::string& path) {
    std::error_code error;
    return !path.empty() && std::filesystem::is_regular_file(path, error);
}

std::string artPath(std::uint64_t titleId, ArtKind kind) {
    switch (kind) {
        case ArtKind::Hero: return SteamGridDbManager::heroPath(titleId);
        case ArtKind::PosterWide: return SteamGridDbManager::gridWidePath(titleId);
        case ArtKind::Poster: return SteamGridDbManager::posterPath(titleId);
        case ArtKind::SquareCover: return SteamGridDbManager::gridSquarePath(titleId);
        case ArtKind::Icon: return SteamGridDbManager::iconPath(titleId);
        default: return {};
    }
}

// Remembered: this is asked for each widget at every change of view.
bool hasArt(std::uint64_t titleId, ArtKind kind) {
    switch (kind) {
        case ArtKind::Hero: return SteamGridDbManager::hasHeroFile(titleId);
        case ArtKind::PosterWide: return SteamGridDbManager::hasGridWide(titleId);
        case ArtKind::Poster: return SteamGridDbManager::hasPoster(titleId);
        case ArtKind::SquareCover: return SteamGridDbManager::hasGridSquare(titleId);
        case ArtKind::Icon: return SteamGridDbManager::hasIcon(titleId);
        default: return false;
    }
}

ArtKind artKindOf(PhotoArt art) { // (Shape is each shape's own: photoArtKind)
    switch (art) {
        case PhotoArt::Icon: return ArtKind::Icon;
        case PhotoArt::Wide: return ArtKind::PosterWide;
        case PhotoArt::Hero: return ArtKind::Hero;
        case PhotoArt::Poster: return ArtKind::Poster;
        case PhotoArt::Square:
        case PhotoArt::Shape: break;
    }
    return ArtKind::SquareCover;
}

bool isMusic(const Widget& widget) {
    return widget.type == WidgetType::NowPlaying || widget.type == WidgetType::SpotifyPlaylists
        || WidgetEditScreen::isPinned(widget);
}

} // namespace

// ── What a widget is ──

std::string WiiUMenuApp::widgetTitle(const Widget& widget) const {
    if (WidgetEditScreen::isPinned(widget)) {
        PlaylistPin pin;
        if (loadPlaylistPin(widget.assetRef, pin) && !pin.name.empty()) return pin.name;
        return tr("widget.spotify_playlists", "Playlist");
    }
    if ((widget.type == WidgetType::ImagePin || widget.type == WidgetType::Countdown) && !widget.text.empty())
        return widget.text;
    return WidgetEditScreen::typeName(widget.type);
}

std::string WiiUMenuApp::widgetActionLabel(const Widget& widget) const {
    if (WidgetEditScreen::isPinned(widget)) return tr("widget.play_playlist", "Play");
    switch (widget.type) {
        case WidgetType::NowPlaying: return tr("widget.play_pause", "Play/Pause");
        case WidgetType::SpotifyPlaylists: return tr("widget.play_playlist", "Play");
        case WidgetType::RecentlyPlayed:
            return widget.launch && m_widgetStore.recentActivity().titleId != 0
                ? tr("hint.launch", "Launch") : std::string();
        case WidgetType::Pin:
            return widgetGame(widget) ? tr("hint.launch", "Launch") : std::string();
        case WidgetType::ImagePin:
            return widgetGame(widget) ? tr("hint.launch", "Launch") : tr("hint.open", "Open");
        case WidgetType::RandomGame: return tr("widget.random_roll", "Roll the die");
        case WidgetType::Note: return tr("widget.write", "Write");
        case WidgetType::Countdown: return tr("widget.edit", "Edit widget");
        case WidgetType::Storage:
        case WidgetType::Profile: return tr("hint.open", "Open");
        case WidgetType::Clock:
        case WidgetType::Calendar:
        case WidgetType::Batteries: break;
    }
    return {};
}

std::string WiiUMenuApp::widgetHint(const Widget& widget) const {
    if (widget.type == WidgetType::NowPlaying)
        return tr("accessibility.hints.now_playing_widget",
                  "A to play or pause. X for next, previous, music source and widget options. Y to move.");
    if (widget.type == WidgetType::SpotifyPlaylists)
        return tr("accessibility.hints.playlists_widget",
                  "A to play this playlist. X for the next or previous playlist and widget options. Y to move.");
    const std::string action = widgetActionLabel(widget);
    return (action.empty() ? std::string() : "A: " + action + ". ")
        + tr("accessibility.hints.widget", "X for widget options. Y to move.");
}

AppEntry* WiiUMenuApp::installedApp(std::uint64_t titleId) const {
    if (titleId == 0) return nullptr;
    for (const auto& app : m_allApps)
        if (app.titleId == titleId) return const_cast<AppEntry*>(&app);
    return nullptr;
}

GlossyIcon* WiiUMenuApp::widgetIcon(std::uint32_t id) const {
    if (!m_grid || id == 0) return nullptr;
    for (const auto& icon : m_grid->allIcons())
        if (icon && icon->titleId() == widgetTitleId(id)) return icon.get();
    return nullptr;
}

AppEntry* WiiUMenuApp::widgetGame(const Widget& widget) const {
    return widget.launch ? installedApp(widget.launchId != 0 ? widget.launchId : widget.gameId) : nullptr;
}

int WiiUMenuApp::photoShape(WidgetSize size) const {
    if (m_appLayoutMode == AppLayoutMode::DynamicLine)
        return preferSingleRowPosters() ? 2 : rowShape() == RowShape::Wide ? 1 : 0;
    return settings::widgets::tileFace(size);
}

// The art chosen for its shape, or the one that shape asks for.
ArtKind WiiUMenuApp::photoArtKind(const Widget& widget) const {
    const int shape = photoShape(widget.size);
    if (const auto art = widget.art[static_cast<std::size_t>(shape)]; art != PhotoArt::Shape) return artKindOf(art);
    if (shape != 1) return shape == 2 ? ArtKind::Poster : ArtKind::SquareCover;
    return widget.size.columns * 2 >= widget.size.rows * 5 ? ArtKind::Hero : ArtKind::PosterWide;
}

// Looks at the SD: when a widget is set up, never while drawing.
std::pair<std::string, std::string> WiiUMenuApp::widgetPicturePaths(const Widget& widget) const {
    if (widget.type != WidgetType::ImagePin && widget.type != WidgetType::Pin) return {};
    if (!widget.assetRef.empty()) return {resolveWidgetAssetRef(widget.assetRef), {}};
    if (widget.text.empty() && widget.gameId == 0) return {};
    std::pair<std::string, std::string> paths;
    const std::uint64_t own = widget.id != 0 ? widgetTitleId(widget.id) : 0;
    const ArtKind wanted = photoArtKind(widget);
    for (const std::uint64_t id : {own, widget.gameId}) {
        if (id == 0) continue;
        for (const ArtKind kind : {wanted, ArtKind::PosterWide, ArtKind::Hero, ArtKind::Poster, ArtKind::SquareCover, ArtKind::Icon})
            if (paths.first.empty() && hasArt(id, kind)) paths.first = artPath(id, kind);
        if (widget.logo && paths.second.empty() && SteamGridDbManager::hasLogoFile(id))
            paths.second = SteamGridDbManager::logoPath(id);
    }
    if (paths.first.empty() && widget.gameId != 0)
        paths.first = switchu::control_cache::iconPath(widget.gameId);
    return paths;
}

WidgetFace WiiUMenuApp::widgetFaceFor(const Widget& widget) const {
    WidgetFace face;
    face.type = widget.type;
    face.columns = widget.size.columns;
    face.rows = widget.size.rows;
    face.text = widget.text;
    face.date = widget.date;
    face.fill = widget.fill;
    face.zoom = widget.zoom;
    face.focusX = widget.focusX;
    face.focusY = widget.focusY;
    face.accent = m_theme.cursorNormal;
    face.light = m_theme.mode == nxui::ThemeMode::Light;
    face.poster = preferSingleRowPosters();
    face.pinned = WidgetEditScreen::isPinned(widget);
    face.style = std::clamp(widget.style, 0, styleCount(widget.type) - 1);
    if ((widget.type == WidgetType::Pin && widget.border != kPinNoBorder) || face.framed())
        face.border = switchu::folders::colorForIndex(switchu::tones::apply(widget.border, widget.id));
    if (face.pinned) {
        PlaylistPin pin;
        if (loadPlaylistPin(widget.assetRef, pin)) {
            face.caption = m_pinsRefreshing.contains(pin.uri) ? tr("widget.pin_refreshing", "Refreshing...") : pin.name;
            face.header = musicSourceName(isYouTubeList(pin.uri) ? 2 : 1);
            face.dimmed = pin.gone;
            if (pin.gone) face.detail = tr("widget.pin_unavailable", "Unavailable");
        } else {
            face.caption = tr("widget.spotify_playlists", "Playlist");
        }
        if (m_pinPlay.active && m_pinPlay.widgetId == widget.id)
            face.caption = tr("widget.playlists_starting", "Starting...");
    }
    if (face.pinned || widget.type == WidgetType::SpotifyPlaylists) {
        setPlaylistState(widget, face);
        face.recordOut = face.playing ? 1.f : 0.f;
    }
    return face;
}

void WiiUMenuApp::configureWidgetIcon(GlossyIcon& icon, const AppEntry& entry) {
    const auto* widget = m_widgetStore.find(entry.widgetId);
    if (!widget) return;
    Widget shown = *widget;
    shown.size = {entry.widgetColumns, entry.widgetRows}; // as this view shows it
    const auto [picture, logo] = widgetPicturePaths(shown);
    icon.setTitle(entry.title);
    icon.setPosterFrame(preferSingleRowPosters());
    icon.setWidget(widgetFaceFor(shown), &m_faceLive, picture, logo);
    icon.setAccessibilityLabel(entry.title);
    icon.setAccessibilityRole(tr("accessibility.roles.widget", "widget"));
    icon.setAccessibilityHint(widgetHint(*widget));
    icon.setOnActivate([this, id = entry.widgetId]() { activateWidget(id); });
}

// The tile again after its style or content changed; nothing moves.
void WiiUMenuApp::refreshWidgetIcon(std::uint32_t id) {
    const auto* widget = m_widgetStore.find(id);
    if (!widget || !m_grid) return;
    const auto& icons = m_grid->allIcons();
    for (int i = 0; i < m_model.count() && i < static_cast<int>(icons.size()); ++i) {
        auto& entry = m_model.at(i);
        if (!entry.isWidget() || entry.widgetId != id || !icons[static_cast<std::size_t>(i)]) continue;
        entry.widgetType = widget->type;
        entry.widgetAssetRef = widget->assetRef;
        entry.title = widgetTitle(*widget);
        configureWidgetIcon(*icons[static_cast<std::size_t>(i)], entry);
    }
}

// New files under the same names: read them again.
void WiiUMenuApp::reloadWidgetPicture(std::uint32_t id) {
    m_widgetPreviewArt.clear();
    m_widgetPreviewOf.reset();
    if (auto* icon = widgetIcon(id)) {
        if (icon->isWidgetImageAssetLoaded()) icon->unloadWidgetImageAsset();
        icon->allowWidgetImageAssetRetry();
    }
    refreshWidgetIcon(id);
}

// ── Where a widget goes: "My order", in cells ──

std::vector<bool> WiiUMenuApp::homeCellsTaken(
    std::uint64_t ignoring, const std::vector<std::uint64_t>& slots) const {
    const int columns = landscapeGridColumns(), rows = landscapeGridRows();
    const int count = static_cast<int>(slots.size());
    std::vector<bool> taken(slots.size(), false);
    for (int index = 0; index < count; ++index) {
        const std::uint64_t id = slots[static_cast<std::size_t>(index)];
        if (id == 0 || id == ignoring) continue;
        const auto span = layoutSlotSpan(id, columns, rows);
        taken[static_cast<std::size_t>(index)] = true;
        for (int y = 0; y < span.rows; ++y)
            for (int x = 0; x < span.columns; ++x)
                if (const int cell = index + y * columns + x; cell < count)
                    taken[static_cast<std::size_t>(cell)] = true;
    }
    return taken;
}

// `slot` if a tile of this size fits there, else the first place where it
// does, from the page on screen on; past the end, a new page.
int WiiUMenuApp::homeSlotFor(int slot, WidgetSize size, std::uint64_t ignoring) const {
    const int columns = landscapeGridColumns(), rows = landscapeGridRows();
    const int perPage = std::max(1, columns * rows);
    const auto taken = homeCellsTaken(ignoring, m_layoutSlots);
    const int count = static_cast<int>(taken.size());
    if (slot >= 0 && slot < count && slot % columns + size.columns <= columns
        && slot % perPage / columns + size.rows <= rows) {
        bool fits = true;
        for (int y = 0; y < size.rows; ++y)
            for (int x = 0; x < size.columns; ++x)
                if (const int cell = slot + y * columns + x; cell < count)
                    fits = fits && !taken[static_cast<std::size_t>(cell)];
        if (fits) return slot;
    }
    const int from = m_grid && m_appLayoutMode == AppLayoutMode::Grid && !m_homeLayout.isPortrait() && !shownGroup()
        ? std::max(0, m_grid->currentPage()) * perPage : 0;
    if (const int spot = freeSpot(taken, columns, rows, size, from); spot >= 0) return spot;
    return (count + perPage - 1) / perPage * perPage;
}

int WiiUMenuApp::reserveHomeSlot(WidgetSize size, int slot) {
    slot = homeSlotFor(slot, size, 0);
    const int perPage = std::max(1, landscapeGridColumns() * landscapeGridRows());
    if (slot >= static_cast<int>(m_layoutSlots.size()))
        m_layoutSlots.resize(static_cast<std::size_t>(slot + perPage), 0);
    return slot;
}

// ── Adding, changing, removing ──

bool WiiUMenuApp::saveWidgetsOrReport(const char* operation) {
    if (m_widgetStore.save()) return true;
    DebugLog::log("[widgets] operation failed op=%s", operation ? operation : "unknown");
    m_widgetStore.load();
    m_dialogReturnFocus = m_widgetEdit && m_widgetEdit->isActive() ? m_widgetEdit.get() : m_contextMenuReturnFocus;
    m_dialog->show(tr("widget.error_title", "Widget error"),
                   tr("widget.save_error", "The widget change could not be saved."),
                   {{tr("button.ok", "OK"), {}, true}});
    focusManager().setFocus(m_dialog.get());
    return false;
}

std::uint32_t WiiUMenuApp::createWidget(int slot, Widget widget) {
    widget.size = validatedSize(widget.type, widget.size, m_appLayoutMode);
    if (widget.size.columns <= 0 || widget.size.rows <= 0) return 0;
    const auto size = widget.size;
    const std::uint32_t id = m_widgetStore.create(std::move(widget));
    if (id == 0) {
        const std::string tooMany = tr("widget.too_many", "There are too many widgets already");
        if (m_widgetEdit && m_widgetEdit->isActive()) {
            m_widgetEdit->requestToast(tooMany);
        } else {
            m_dialogReturnFocus = m_grid ? m_grid->focusManager().current() : nullptr;
            m_dialog->show(tr("widget.error_title", "Widget error"), tooMany, {{tr("button.ok", "OK"), {}, true}});
            focusManager().setFocus(m_dialog.get());
        }
        return 0;
    }
    if (!saveWidgetsOrReport("create")) return 0;
    m_layoutSlots[static_cast<std::size_t>(reserveHomeSlot(size, slot))] = widgetTitleId(id);
    m_layoutDirty = true;
    joinShownGroup(widgetTitleId(id));
    saveMenuLayout();
    m_audio.playSfx(Sfx::ConfirmPositive);
    m_widgetSecond = 0; // what it shows, at once
    applyDisplayModel(buildRootFolderModel(), widgetTitleId(id), true);
    return id;
}

void WiiUMenuApp::removeWidget(std::uint32_t widgetId, bool byItself) {
    const auto* widget = m_widgetStore.find(widgetId);
    const auto pseudoId = widgetTitleId(widgetId);
    const bool ownArt = widget && widget->type == WidgetType::ImagePin && !widget->text.empty();
    if (!m_widgetStore.remove(widgetId) || !saveWidgetsOrReport("delete")) return;
    if (ownArt) SteamGridDbManager::clearArtwork(pseudoId, SteamGridDbManager::ArtworkKind::None);
    m_retainedImagePins.erase(pseudoId);
    m_pendingHiddenViews.erase(pseudoId);
    if (m_config.hiddenApps.erase(pseudoId) > 0) queueConfigSave();
    leaveGroups(pseudoId);
    std::replace(m_layoutSlots.begin(), m_layoutSlots.end(), pseudoId, std::uint64_t{0});
    m_layoutDirty = true;
    saveMenuLayout();
    if (m_contextMenu) m_contextMenu->hide();
    m_widgetEditId = 0;
    if (m_widgetEdit && m_widgetEdit->isActive()) m_widgetEdit->hide();
    std::uint64_t focused = 0; // by itself: the ring stays on what it is on
    if (auto* current = m_grid ? m_grid->focusManager().current() : nullptr; byItself && current && current->tag() == "glossy_icon")
        focused = static_cast<GlossyIcon*>(current)->titleId();
    applyDisplayModel(buildRootFolderModel(), focused == pseudoId ? 0 : focused, false);
    if (!byItself) m_audio.playSfx(Sfx::ConfirmPositive);
}

// Its size and style, as chosen in the widget screen.
void WiiUMenuApp::applyWidgetLook(const Widget& chosen) {
    const auto* now = m_widgetStore.find(chosen.id);
    if (!now) return;
    Widget changed = *now;
    changed.style = chosen.style;
    // One row shows them all the same size: the grid's stays as it was.
    const bool resized = m_appLayoutMode == AppLayoutMode::Grid && chosen.size != now->size;
    if (resized) changed.size = chosen.size;
    m_widgetStore.update(std::move(changed));
    if (!saveWidgetsOrReport("look")) return;
    m_widgetEditDirty = false;
    const std::uint64_t id = widgetTitleId(chosen.id);
    if (resized) {
        const auto moves = settleResizedTile(id);
        saveMenuLayout();
        applyDisplayModel(buildRootFolderModel(), id, false);
        for (const auto& [previous, current] : moves)
            m_grid->animateDisplacedTile(previous, current);
    } else {
        refreshWidgetIcon(chosen.id);
    }
    m_audio.playSfx(Sfx::ConfirmPositive);
    if (m_widgetEdit) m_widgetEdit->hide();
}

// Any other change to a widget that exists: its tile and the screen follow.
void WiiUMenuApp::changeWidget(const Widget& changed, bool save) {
    if (!m_widgetStore.update(changed)) return;
    if (save && !saveWidgetsOrReport("change")) return;
    m_widgetEditDirty = !save;
    refreshWidgetIcon(changed.id);
    m_widgetSecond = 0;
    if (save && m_widgetEdit && m_widgetEdit->isActive())
        if (const auto* widget = m_widgetStore.find(changed.id)) m_widgetEdit->refresh(*widget);
}

// ── The widget screen ──

void WiiUMenuApp::createWidgetEditScreen() {
    if (m_widgetEdit) return;
    m_widgetEdit = std::make_shared<WidgetEditScreen>();
    if (m_overlayLayer) {
        m_overlayLayer->addChild(m_widgetEdit);
        // What may open over it draws after it.
        for (const std::shared_ptr<nxui::Widget> over :
             std::initializer_list<std::shared_ptr<nxui::Widget>>{m_contextMenu, m_dialog, m_progressDialog, m_launchAnim})
            if (over) {
                m_overlayLayer->removeChild(over.get());
                m_overlayLayer->addChild(over);
            }
    }
    m_widgetEdit->setFont(&m_fontNormal);
    m_widgetEdit->setSmallFont(&m_fontSmall);
    m_widgetEdit->setIconFont(&m_fontMaterial);
    m_widgetEdit->setInstantCursorMotion(m_config.cursorMotionMode == 1);
    m_widgetEdit->setAccessibilityVoiceEnabled(m_config.accessibilityEnabled);
    m_widgetEdit->setAccessibilitySpeechPreferences(m_config.accessibilitySpeakHints,
                                                    m_config.accessibilitySpeakPosition);
    m_widgetEdit->onNavigateSfx([this]() { m_audio.playSfx(Sfx::Navigate); });
    m_widgetEdit->onActivateSfx([this]() { m_audio.playSfx(Sfx::Activate); });
    m_widgetEdit->onCloseSfx([this]() { m_audio.playSfx(Sfx::ModalHide); });
    m_widgetEdit->onAccessibilityAnnouncement([this](const std::string& text) { m_accessibility.announce(text); });
    m_widgetEdit->onAccessibilityStructuredAnnouncement(
        [this](const std::string& context, const std::string& position,
               const std::string& summary, bool forceRepeat, bool forceContext) {
            m_accessibility.announceStructuredFocus(context, position, summary, forceRepeat, forceContext);
        });
    m_widgetEdit->onClosed([this]() {
        m_navigator.routeDidClose(switchu::navigation::Route::WidgetEdit);
        m_widgetPreviewArt.clear();
        m_widgetPreviewOf.reset();
        if (std::exchange(m_widgetEditDirty, false)) m_threadPool.submit(m_widgetStore.saveTask());
        settleHiddenViews();
        // Another screen took over, or it is being moved already.
        if (m_navigator.route() != switchu::navigation::Route::Home || m_editMode) return;
        paceShelfAfterOverlayClose();
        if (m_widgetEditId != 0) focusTitle(widgetTitleId(m_widgetEditId));
        if (auto* focused = m_grid ? m_grid->focusManager().current() : nullptr)
            focusManager().setFocus(focused);
    });

    WidgetEditScreen::Host host;
    host.live = &m_faceLive;
    host.face = [this](const Widget& widget) { return widgetPreviewFace(widget); };
    host.photo = [this]() {
        const auto* widget = m_widgetStore.find(m_widgetEditId);
        return widget ? widgetPreviewArt(widgetPreviewPaths(*widget).first, 1280, nullptr) : nullptr;
    };
    host.place = [this](const Widget& widget) {
        const int columns = landscapeGridColumns(), rows = landscapeGridRows();
        const int perPage = std::max(1, columns * rows);
        m_widgetPlanSlots = m_layoutSlots;
        if (widget.id != 0) {
            // As settleResizedTile() will leave it, with the size on show.
            const std::uint64_t id = widgetTitleId(widget.id);
            const auto at = std::find(m_layoutSlots.begin(), m_layoutSlots.end(), id);
            std::vector<std::pair<int, int>> moves;
            const int slot = resizeTile(
                m_widgetPlanSlots, columns, rows,
                [&](std::uint64_t other) {
                    return other == id ? demoteWidgetTileToFit(widget.type, widget.size,
                                             AppLayoutMode::Grid, columns, rows)
                                       : layoutSlotSpan(other, columns, rows);
                },
                id, moves);
            if (slot >= 0)
                return WidgetEditScreen::Place{slot / perPage, slot % perPage,
                    slot / perPage != static_cast<int>(at - m_layoutSlots.begin()) / perPage};
        }
        const int slot = homeSlotFor(m_widgetSlot, widget.size, 0);
        return WidgetEditScreen::Place{slot / perPage, slot % perPage,
                                       m_widgetSlot >= 0 && slot != m_widgetSlot};
    };
    host.taken = [this](int page, std::uint32_t ignoring) {
        const std::size_t perPage = static_cast<std::size_t>(std::max(1, landscapeGridColumns() * landscapeGridRows()));
        const auto all = homeCellsTaken(ignoring != 0 ? widgetTitleId(ignoring) : 0, m_widgetPlanSlots);
        std::vector<bool> cells(perPage, false);
        for (std::size_t i = 0, first = static_cast<std::size_t>(page) * perPage;
             i < perPage && first + i < all.size(); ++i)
            cells[i] = all[first + i];
        return cells;
    };
    host.add = [this](const Widget& widget) {
        if (widget.type == WidgetType::Pin) {
            addPin(widget);
            return;
        }
        const std::uint32_t id = createWidget(m_widgetSlot, widget);
        if (id == 0) return;
        m_widgetEditId = id;
        focusManager().setFocus(m_widgetEdit.get()); // the grid took it
        // Those with something to choose go on to it.
        if (widget.type == WidgetType::ImagePin || widget.type == WidgetType::Note
            || widget.type == WidgetType::Countdown || widget.type == WidgetType::SpotifyPlaylists)
            m_widgetEdit->openToEdit(*m_widgetStore.find(id), true);
        else
            m_widgetEdit->hide();
    };
    host.gameTitle = [this](std::uint64_t id) {
        const auto* app = installedApp(id);
        return app ? app->title : std::string();
    };
    host.look = [this](const Widget& widget) { applyWidgetLook(widget); };
    host.change = [this](const Widget& widget) { changeWidget(widget, false); };
    host.ask = [this](Ask ask, const Widget& widget) { askWidget(ask, widget); };
    host.art = [this](const Widget& widget, WidgetEditScreen::Format format) {
        WidgetEditScreen::Art art;
        const ArtKind kind = format ? artKindOf(*format) : ArtKind::Logo;
        for (const std::uint64_t id : {widgetTitleId(widget.id), widget.gameId})
            if (std::string path = id != 0 ? artPath(id, kind) : std::string(); art.path.empty() && isFile(path)) {
                art.path = std::move(path);
                art.own = id != widget.gameId;
            }
        art.inUse = format && !art.path.empty() && widgetPicturePaths(widget).first == art.path;
        return art;
    };
    host.picture = [this](const std::string& path) { return widgetPreviewArt(path, 256, nullptr); };
    host.clearArt = [this](const Widget& widget, WidgetEditScreen::Format format) {
        clearSteamGridDbArtwork(widgetTitleId(widget.id), format ? artKindOf(*format) : ArtKind::Logo);
        reloadWidgetPicture(widget.id);
        m_widgetEdit->refresh(widget);
    };
    host.hiddenViews = [this](const Widget& widget) {
        const std::uint64_t id = widgetTitleId(widget.id);
        if (const auto chosen = m_pendingHiddenViews.find(id); chosen != m_pendingHiddenViews.end()) return chosen->second;
        const auto hidden = m_config.hiddenApps.find(id);
        return hidden == m_config.hiddenApps.end() ? 0u : hidden->second;
    };
    // As the screen closes, like a game's.
    host.hide = [this](const Widget& widget, unsigned views) {
        m_pendingHiddenViews = {{widgetTitleId(widget.id), views}};
    };
    host.groups = [this](const Widget& widget) { return groupTicks(widgetTitleId(widget.id)); };
    host.setGroup = [this](const Widget& widget, int group, bool in) { setInGroup(widgetTitleId(widget.id), group, in); };
    m_widgetEdit->setHost(std::move(host));
}

void WiiUMenuApp::showWidgetScreen(std::uint32_t widgetId, bool atContent, bool photo) {
    const auto* widget = m_widgetStore.find(widgetId);
    if (!widget && widgetId != 0) return;
    createWidgetEditScreen();
    if (m_widgetEdit->isActive()) return;
    if (m_contextMenu && m_contextMenu->isActive()) m_contextMenu->hide();
    m_widgetEditId = widgetId;
    m_widgetEditDirty = false;
    m_widgetSecond = 0;
    m_controllerBatteryAge = 8.f; // the batteries, at once
    m_widgetPreviewArt.clear();
    m_widgetPreviewOf.reset();
    m_widgetEdit->setTheme(&m_theme);
    m_widgetEdit->setCanvasSize(m_homeLayout.logicalW(), m_homeLayout.logicalH());
    // A widget wears no shell: square beside cartridges and cards.
    const auto tile = rowTile(preferSingleRowPosters() || !isShell(rowShape()) ? rowShape() : RowShape::Square);
    m_widgetEdit->setGrid(landscapeGridColumns(), landscapeGridRows(), m_appLayoutMode, tile.width / tile.height);
    m_audio.playSfx(Sfx::ModalShow);
    m_navigator.navigate(switchu::navigation::Route::WidgetEdit);
    if (photo) m_widgetEdit->openPhoto(*widget);
    else if (widget) m_widgetEdit->openToEdit(*widget, atContent);
    else m_widgetEdit->openToAdd();
    if (!m_discColoursKnown) computeDiscColours();
    updateWidgetLive(0.f); // before it is first drawn
    focusManager().setFocus(m_widgetEdit.get());
    updateCursor();
}

// Pictures of the widget on the screen: read on a worker, kept while it is up.
nxui::Texture* WiiUMenuApp::widgetPreviewArt(const std::string& path, int side, bool* loading) {
    if (path.empty()) return nullptr;
    // HOME has it already (moving pictures play there too).
    if (side <= 512)
        if (auto* icon = widgetIcon(m_widgetEditId);
            icon && icon->widgetImageAssetPath() == path && icon->isWidgetImageAssetLoaded())
            return icon->widgetFaceNow().picture;
    const auto [found, added] = m_widgetPreviewArt.try_emplace(path + "#" + std::to_string(side));
    auto& art = found->second;
    if (added) {
        art.decode = std::make_shared<FolderCoverPrefetch>();
        m_threadPool.submit([state = art.decode, path, side]() {
            state->pixels = nxui::image::decodeFile(path.c_str(), side, state->w, state->h);
            state->done.store(true, std::memory_order_release);
        });
    }
    if (loading) *loading = art.decode != nullptr;
    return art.texture.get();
}

const std::pair<std::string, std::string>& WiiUMenuApp::widgetPreviewPaths(const Widget& widget) {
    const auto same = [&widget](const Widget& of) {
        return of.id == widget.id && of.type == widget.type && of.size == widget.size && of.assetRef == widget.assetRef
            && of.gameId == widget.gameId && of.art == widget.art && of.logo == widget.logo && of.text == widget.text;
    };
    if (!m_widgetPreviewOf || !same(*m_widgetPreviewOf)) {
        m_widgetPreviewOf = widget;
        m_widgetPreviewFiles = widgetPicturePaths(widget);
    }
    return m_widgetPreviewFiles;
}

WidgetFace WiiUMenuApp::widgetPreviewFace(const Widget& widget) {
    auto face = widgetFaceFor(widget);
    if (isBare(face, m_faceLive)) face.lean.x = pinSwing(m_faceLive.time);
    if (face.playing) face.recordAngle = m_faceLive.discAngle;
    if (auto* icon = widgetIcon(widget.id); icon && face.pinned) { // its record's colours
        face.discOne = icon->widgetFace().discOne;
        face.discTwo = icon->widgetFace().discTwo;
    }
    if (widget.type == WidgetType::Pin) { // cut out already, on HOME
        if (auto* icon = widgetIcon(widget.id)) {
            const auto& now = icon->widgetFaceNow();
            face.picture = now.picture;
            face.logo = now.logo;
            face.loading = now.loading;
        }
        face.lean.x = pinSwing(m_faceLive.time);
        return face;
    }
    if (widget.type != WidgetType::ImagePin) return face;
    const auto& [picture, logo] = widgetPreviewPaths(widget);
    face.picture = widgetPreviewArt(picture, 512, &face.loading);
    face.logo = widgetPreviewArt(logo, 512, nullptr);
    return face;
}

// Its style and its border, for R's window.
ColorPalette::Request WiiUMenuApp::widgetLook(std::uint32_t widgetId) {
    auto& i18n = nxui::I18n::instance();
    Widget widget = *m_widgetStore.find(widgetId);
    if (m_appLayoutMode == AppLayoutMode::DynamicLine) widget.size = {1, 1}; // as that view shows it
    m_widgetEditId = widgetId; // (its picture is HOME's)
    m_widgetPreviewArt.clear();
    m_widgetPreviewOf.reset();
    ColorPalette::Look look;
    look.name = i18n.tr("palette.style", "Style");
    for (const auto& name : WidgetEditScreen::stylesOf(widget, true))
        look.shapes.emplace_back(static_cast<int>(look.shapes.size()), name);
    look.shape = widget.style;
    look.colored = [has = !WidgetEditScreen::borderChoices(widget).empty(), photo = !look.shapes.empty()](int style) {
        return has && !switchu::tones::s_on && (!photo || style == 1); // a photo's, of its frame
    };
    look.draw = [this, widget](nxui::Renderer& ren, const nxui::Rect& area, int style, int color, float opacity) {
        auto shown = widget;
        shown.style = style;
        shown.border = color;
        WidgetEditScreen::drawWidget(ren, shown, widgetPreviewFace(shown), m_faceLive, area, true, m_theme, opacity);
    };
    ColorPalette::Request ask;
    ask.title = i18n.tr("palette.widget_look", "Look of the widget");
    ask.first = WidgetEditScreen::borderChoices(widget);
    ask.value = widget.border;
    ask.preview = [this, draw = look.draw](nxui::Renderer& ren, const nxui::Rect& area, const nxui::Theme&, float opacity) {
        const auto& now = m_contextMenu->palette();
        draw(ren, area.shrunk(10.f), now.shape(), now.value(), opacity);
    };
    ask.look = std::move(look);
    return ask;
}

// ── What the screen asks for ──

void WiiUMenuApp::openWidgetArtPicker(const Widget& widget, ArtKind kind) {
    openSteamGridDbPickerForTitle(widgetTitleId(widget.id), widget.text, kind, widget.text);
}

// SteamGridDB brought a picture for this widget.
void WiiUMenuApp::widgetArtArrived(std::uint32_t id, SteamGridDbManager::ArtworkKind kind) {
    using Kind = SteamGridDbManager::ArtworkKind;
    const auto* now = m_widgetStore.find(id);
    if (!now) return;
    Widget widget = *now;
    if (kind == Kind::Logo) {
        widget.logo = true;
    } else {
        widget.assetRef.clear();
        widget.art[static_cast<std::size_t>(photoShape(widget.size))] =
            kind == Kind::GridSquare ? PhotoArt::Square : kind == Kind::Icon ? PhotoArt::Icon
            : kind == Kind::GridWide ? PhotoArt::Wide : kind == Kind::Poster ? PhotoArt::Poster : PhotoArt::Hero;
    }
    changeWidget(widget, true);
    reloadWidgetPicture(id);
}

// The photo is of something else now: what was chosen for the last one goes.
void WiiUMenuApp::startWidgetPhoto(Widget widget, std::string text, std::uint64_t gameId, std::string assetRef) {
    SteamGridDbManager::clearArtwork(widgetTitleId(widget.id), SteamGridDbManager::ArtworkKind::None);
    widget.text = std::move(text);
    widget.gameId = gameId;
    widget.assetRef = std::move(assetRef);
    widget.art = {};
    widget.zoom = 1.f;
    widget.focusX = widget.focusY = 0.5f;
    changeWidget(widget, true);
    reloadWidgetPicture(widget.id);
}

void WiiUMenuApp::askWidget(Ask ask, const Widget& widget) {
    const std::uint32_t id = widget.id;
    const auto back = [this]() {
        if (m_widgetEdit && m_widgetEdit->isActive()) focusManager().setFocus(m_widgetEdit.get());
    };
    // By the time a keyboard or a list answers, the widget as it is then.
    const auto current = [this, id]() -> std::optional<Widget> {
        const auto* now = m_widgetStore.find(id);
        return now ? std::optional<Widget>(*now) : std::nullopt;
    };
    switch (ask) {
        case Ask::InstalledGame:
        case Ask::LaunchGame: {
            std::vector<IconPickerScreen::Choice> choices;
            for (const auto& app : m_allApps)
                if (app.titleId != 0 && !m_giftStore.isGifted(app.titleId))
                    choices.push_back({switchu::control_cache::iconPath(app.titleId), app.title,
                                       std::to_string(app.titleId), {}});
            std::sort(choices.begin(), choices.end(), [](const auto& a, const auto& b) { return a.label < b.label; });
            auto& picker = iconPicker();
            picker.onPicked([this, current, ask](const std::string& key) {
                auto now = current();
                const auto* app = installedApp(std::strtoull(key.c_str(), nullptr, 10));
                if (!now || !app) return;
                if (ask == Ask::LaunchGame) {
                    now->launchId = app->titleId;
                    now->launch = true;
                    changeWidget(*now, true);
                    return;
                }
                now->launchId = 0; // A starts the game it shows
                startWidgetPhoto(*now, app->steamGridDbTitle(), app->titleId, {});
                m_widgetArtNext = !m_config.steamGridDbApiKey.empty(); // once the list is gone
            });
            picker.onClosed([this, back, current]() {
                back();
                if (std::exchange(m_widgetArtNext, false))
                    if (const auto now = current()) openWidgetArtPicker(*now, photoArtKind(*now));
            });
            picker.showChoices(ask == Ask::LaunchGame ? tr("widget.launch_game", "Which game it starts")
                                                      : tr("widget.photo_game", "Art of one of your games"),
                               std::move(choices),
                               std::to_string(ask == Ask::LaunchGame && widget.launchId != 0 ? widget.launchId : widget.gameId));
            focusManager().setFocus(&picker);
            m_audio.playSfx(Sfx::ModalShow);
            break;
        }
        case Ask::SearchName:
            if (m_config.steamGridDbApiKey.empty()) {
                m_widgetEdit->requestToast(tr("settings.steamgriddb.need_key", "Configure an API key first."), 2.6f);
                return;
            }
            requestTextEntry(tr("widget.photo_search", "Art of any other game"),
                             tr("widget.photo_search_desc", "Search SteamGridDB by name"),
                             widget.gameId == 0 ? widget.text : std::string(), 100, false,
                             [this, current](const std::string& name) {
                                 auto now = current();
                                 if (!now || name.empty()) return;
                                 startWidgetPhoto(*now, name, 0, {});
                                 if ((now = current())) openWidgetArtPicker(*now, photoArtKind(*now));
                             });
            break;
        case Ask::OtherPicture: openWidgetArtPicker(widget, photoArtKind(widget)); break;
        case Ask::Logo: openWidgetArtPicker(widget, ArtKind::Logo); break;
        case Ask::SdPicture: {
            openWidgetAssetPicker(widget.type == WidgetType::Pin, widget.assetRef,
                [this, current](const std::string& reference) {
                    if (const auto now = current()) startWidgetPhoto(*now, {}, 0, reference);
                }, back);
            break;
        }
        case Ask::FixPlaylist:
            m_contextMenuReturnFocus = m_widgetEdit.get();
            startPlaylistPinPicker(id, {m_homeLayout.logicalW() * 0.5f - 172.f, m_homeLayout.logicalH() * 0.5f, 0.f, 0.f});
            break;
        case Ask::RefreshPlaylist: refreshPlaylistPin(id); break;
        case Ask::AllPlaylists: {
            Widget changed = widget;
            changed.type = WidgetType::SpotifyPlaylists;
            changed.assetRef.clear();
            changed.style = 1 - std::clamp(widget.style, 0, 1); // the same look, told the other way round
            changeWidget(changed, true);
            m_audio.playSfx(Sfx::ConfirmPositive);
            break;
        }
        case Ask::Write:
        case Ask::Name:
            requestTextEntry(ask == Ask::Write ? tr("widget.note", "Note") : tr("widget.countdown_name", "Name"),
                             ask == Ask::Write ? tr("widget.note_guide", "What do you want to remember?")
                                               : tr("widget.countdown_guide", "What are you waiting for?"),
                             widget.text, ask == Ask::Write ? 200 : 40, false,
                             [this, current](const std::string& text) {
                                 if (auto now = current()) {
                                     now->text = text;
                                     changeWidget(*now, true);
                                 }
                             });
            break;
        case Ask::Date: {
            OverlayDialog::DateTimeValue date;
            date.year = widget.date != 0 ? widget.date / 10000 : m_faceLive.now.tm_year + 1900;
            date.month = widget.date != 0 ? widget.date / 100 % 100 : m_faceLive.now.tm_mon + 1;
            date.day = widget.date != 0 ? widget.date % 100 : m_faceLive.now.tm_mday;
            m_dialogReturnFocus = m_widgetEdit.get();
            m_dialog->showDateTimeEditor(date, [this, current](const OverlayDialog::DateTimeValue& chosen) {
                if (auto now = current()) {
                    now->date = chosen.year * 10000 + chosen.month * 100 + chosen.day;
                    changeWidget(*now, true);
                }
                return true;
            }, {}, tr("widget.countdown_date", "Date"));
            focusManager().setFocus(m_dialog.get());
            m_audio.playSfx(Sfx::ModalShow);
            break;
        }
        case Ask::Move:
            m_widgetEdit->hide();
            m_navigator.resetToHome();
            settleHiddenViews();
            if (!focusTitle(widgetTitleId(id))) return; // hidden from here just now
            if (auto* focused = m_grid->focusManager().current()) focusManager().setFocus(focused);
            enterEditMode();
            break;
        case Ask::Remove: removeWidget(id); break;
    }
}

// The pictures on the SD. `chosen` gets the reference of one; `closed` comes after it, or alone.
void WiiUMenuApp::openWidgetAssetPicker(bool forPins, const std::string& now,
                                        std::function<void(const std::string&)> chosen,
                                        std::function<void()> closed) {
    const auto assets = listWidgetAssets(forPins);
    if (assets.empty()) {
        m_dialogReturnFocus = m_widgetEdit && m_widgetEdit->isActive() ? m_widgetEdit.get() : m_contextMenuReturnFocus;
        m_dialog->show(tr("widget.no_assets_title", "No widget images"),
            tr("widget.no_assets_desc",
               "Add PNG, JPG, WebP or GIF files to sdmc:/config/SwitchU/widgets/assets/ or to the active theme's widgets folder."),
            {{tr("button.ok", "OK"), {}, true}});
        focusManager().setFocus(m_dialog.get());
        return;
    }
    std::vector<IconPickerScreen::Choice> choices;
    for (const auto& [label, reference] : assets) {
        std::string section;
        if (forPins)
            section = reference.starts_with("lilypad:") ? "LilyPad" : tr("widget.pin_yours", "Yours");
        choices.push_back({resolveWidgetAssetRef(reference), label, reference, std::move(section)});
    }
    auto& picker = iconPicker();
    picker.onPicked(std::move(chosen));
    picker.onClosed(std::move(closed));
    if (m_navigator.route() == switchu::navigation::Route::Home)
        m_navigator.navigate(switchu::navigation::Route::IconPicker);
    picker.showChoices(tr("widget.choose_image", "Choose image"), std::move(choices), now);
    focusManager().setFocus(&picker);
    m_audio.playSfx(Sfx::ModalShow);
}

// A pin is its picture: chosen first, so that leaving the list leaves nothing on HOME.
void WiiUMenuApp::addPin(Widget pin) {
    pin.type = WidgetType::Pin;
    if (m_contextMenu && m_contextMenu->isActive()) m_contextMenu->hide();
    const auto picked = std::make_shared<std::string>();
    openWidgetAssetPicker(true, {}, [picked](const std::string& reference) { *picked = reference; },
        [this, picked, pin]() mutable {
            using switchu::navigation::Route;
            const bool overScreen = m_widgetEdit && m_widgetEdit->isActive();
            if (!overScreen) {
                // Closed by HOME, the route is already back and focus elsewhere.
                if (m_navigator.route() != Route::IconPicker) return;
                m_navigator.routeDidClose(Route::IconPicker);
            }
            pin.assetRef = *picked;
            const std::uint32_t id = picked->empty() ? 0 : createWidget(m_widgetSlot, pin);
            if (id != 0 && !overScreen) {
                showWidgetScreen(id, true);
                return;
            }
            if (id != 0) {
                m_widgetEditId = id;
                m_widgetEdit->openToEdit(*m_widgetStore.find(id), true);
            }
            if (m_dialog && m_dialog->isActive()) return; // why it could not be
            if (overScreen) focusManager().setFocus(m_widgetEdit.get());
            else if (auto* tile = m_grid ? m_grid->focusManager().current() : nullptr)
                focusManager().setFocus(tile);
            updateCursor();
        });
}

// Files the user (or the theme) left for the widgets.
std::vector<std::pair<std::string, std::string>> WiiUMenuApp::listWidgetAssets(bool forPins) const {
    std::vector<std::pair<std::string, std::string>> result;
    std::unordered_set<std::string> seen;
    auto supported = [forPins](std::string extension) {
        std::transform(extension.begin(), extension.end(), extension.begin(),
            [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        if (forPins) return extension == ".png"; // the ones with a shape
        return extension == ".png" || extension == ".jpg" || extension == ".jpeg"
            || extension == ".webp" || extension == ".gif";
    };
    auto scan = [&](const std::string& root, const std::string& referencePrefix,
                    const std::string& relativeBase) {
        std::error_code ec;
        if (root.empty() || !std::filesystem::is_directory(root, ec)) return;
        std::filesystem::recursive_directory_iterator iterator(
            root, std::filesystem::directory_options::skip_permission_denied, ec);
        const std::filesystem::recursive_directory_iterator end;
        for (; !ec && iterator != end && result.size() < 64; iterator.increment(ec)) {
            if (!iterator->is_regular_file(ec) || !supported(iterator->path().extension().string()))
                continue;
            std::string relative = iterator->path().string().substr(root.size());
            while (!relative.empty() && relative.front() == '/') relative.erase(relative.begin());
            if (relative.empty()) continue;
            if (relative.rfind("pins/", 0) == 0) continue; // pinned playlists' pictures
            if (referencePrefix == "lilypad:" && relative == "preview.png") continue; // the pack's own cover
            std::string stored = referencePrefix + relativeBase + relative;
            if (!seen.insert(stored).second) continue;
            result.emplace_back(iterator->path().filename().string(), std::move(stored));
        }
    };
    scan(WidgetStore::kAssetRoot, "widget:", "");
    if (!m_effectivePreset.installPath.empty()) {
        scan(m_effectivePreset.installPath + "/widgets", "theme:", "widgets/");
        scan(m_effectivePreset.installPath + "/assets/widgets", "theme:", "assets/widgets/");
    }
    const auto byName = [](const auto& left, const auto& right) { return left.first < right.first; };
    std::sort(result.begin(), result.end(), byName);
    if (forPins) { // after theirs, the drawings of our icon pack
        const auto own = static_cast<std::ptrdiff_t>(result.size());
        scan(resolveWidgetAssetRef("lilypad:"), "lilypad:", "");
        std::sort(result.begin() + own, result.end(), byName);
    }
    return result;
}

// ── A and X ──

void WiiUMenuApp::activateWidget(std::uint32_t id) {
    const auto* found = m_widgetStore.find(id);
    auto* icon = widgetIcon(id);
    if (!found || !icon) return;
    const Widget widget = *found;
    if (WidgetEditScreen::isPinned(widget)) {
        m_audio.playSfx(Sfx::Activate);
        playPlaylistPin(id);
        return;
    }
    switch (widget.type) {
        case WidgetType::NowPlaying: {
            // The big one has its buttons: a finger may press any of them.
            const auto& input = app().input();
            const int control = widget.size.columns >= 4 && input.touchUp()
                ? musicControlAt(icon->rect().shrunk(10.f), {input.touchX(), input.touchY()}) : 0;
            if (control == 0) toggleActiveMusic();
            else stepActiveMusic(control > 0);
            m_audio.playSfx(Sfx::Activate);
            break;
        }
        case WidgetType::SpotifyPlaylists:
            playPlaylistShelf();
            m_audio.playSfx(Sfx::Activate);
            break;
        case WidgetType::RecentlyPlayed: {
#ifdef SWITCHU_MENU
            const auto recent = m_widgetStore.recentActivity();
            if (widget.launch && recent.titleId != 0)
                activateApplication(icon, installedApp(recent.titleId), recent.titleId, recent.title);
#endif
            break;
        }
        case WidgetType::ImagePin:
            if (auto* app = widgetGame(widget)) {
#ifdef SWITCHU_MENU
                activateApplication(icon, app, app->titleId, app->title);
#else
                (void)app;
#endif
            } else if (widgetPicturePaths(widget).first.empty()) {
                showWidgetScreen(id, true); // nothing yet: choose it
            } else {
                showWidgetScreen(id, false, true);
            }
            break;
        case WidgetType::Pin:
            if (auto* app = widgetGame(widget)) {
#ifdef SWITCHU_MENU
                activateApplication(icon, app, app->titleId, app->title);
#else
                (void)app;
#endif
            } else if (widget.assetRef.empty()) {
                showWidgetScreen(id, true); // nothing yet: choose it
            } else {
                icon->pulseJiggle(0.6f);
                m_audio.playSfx(Sfx::Activate);
            }
            break;
        case WidgetType::RandomGame:
            if (m_diceWait <= 0.f) {
                m_diceWidget = id;
                rollRandomGame();
            }
            break;
        case WidgetType::Note: askWidget(Ask::Write, widget); break;
        case WidgetType::Countdown: showWidgetScreen(id, true); break;
        case WidgetType::Storage:
            if (m_settings) m_settings->selectTab(SettingsScreen::TabGlyph::Storage);
            openSettings();
            break;
        case WidgetType::Profile:
            if (const auto uid = homeUser()) openAchievements(*uid);
            break;
        case WidgetType::Clock:
        case WidgetType::Calendar:
        case WidgetType::Batteries: break;
    }
}

// X. Music and playlists have more to do than being edited: a menu.
void WiiUMenuApp::showWidgetOptionsMenu(std::uint32_t widgetId, const nxui::Rect& anchor) {
    const auto* widget = m_widgetStore.find(widgetId);
    if (!widget || !m_contextMenu) return;
    if (!isMusic(*widget)) {
        showWidgetScreen(widgetId);
        return;
    }
    m_contextMenuReturnFocus = focusManager().current();
    std::vector<ContextMenu::Item> items;
    const auto add = [this, &items](std::uint32_t glyph, std::string label, std::function<void()> action) {
        items.push_back({std::move(label), [this, action = std::move(action)]() {
            m_contextMenu->hide();
            action();
        }, true, {}, glyph});
    };
    if (WidgetEditScreen::isPinned(*widget)) {
        add(0xE037, tr("widget.play_playlist", "Play"), [this, widgetId]() { playPlaylistPin(widgetId); }); // play_arrow
        items.push_back({tr("widget.pin_change", "Change playlist"),
            [this, widgetId, anchor]() { startPlaylistPinPicker(widgetId, anchor); }, true, {}, 0xE03D}); // queue_music
        add(0xE5D5, tr("widget.pin_refresh", "Refresh playlist"), [this, widgetId]() { refreshPlaylistPin(widgetId); }); // refresh
    } else if (widget->type == WidgetType::NowPlaying) {
        const int nextSource = (m_config.musicSource + 1) % 3;
        add(0xE044, tr("widget.next", "Next track"), [this]() { stepActiveMusic(true); });          // skip_next
        add(0xE045, tr("widget.previous", "Previous track"), [this]() { stepActiveMusic(false); }); // skip_previous
        add(0xE8D4, nextSource == 0 ? tr("widget.switch_to_songs", "Switch to songs")               // swap_horiz
                  : nextSource == 1 ? tr("widget.switch_to_spotify", "Switch to Spotify")
                                    : tr("widget.switch_to_youtube", "Switch to YouTube Music"),
            [this, nextSource]() { setMusicSource(nextSource); });
    } else {
        add(0xE044, tr("widget.next_playlist", "Next playlist"), [this]() { stepPlaylistShelf(1); });
        add(0xE045, tr("widget.previous_playlist", "Previous playlist"), [this]() { stepPlaylistShelf(-1); });
        add(0xE5D5, tr("widget.reload_playlists", "Reload your playlists"), [this]() { // refresh
            m_playlistShelf.names.clear();
            m_playlistShelf.details.clear();
            stepPlaylistShelf(0);
        });
    }
    items.push_back({tr("widget.edit", "Edit widget"), [this, widgetId]() { showWidgetScreen(widgetId); },
                     true, {}, 0xE3C9, true}); // edit
    items.push_back({tr("widget.delete", "Delete widget"), [this, widgetId]() { removeWidget(widgetId); },
                     true, {}, 0xE872, false, true}); // delete
    m_contextMenu->show(anchor, widgetTitle(*widget), std::move(items));
    m_audio.playSfx(Sfx::ModalShow);
    focusManager().setFocus(m_contextMenu.get());
}

// ── Which game? ──

void WiiUMenuApp::rollRandomGame() {
    m_faceLive.rollAge = 0.f;
    m_diceWait = 0.9f; // the die turns first
    m_audio.playSfx(Sfx::Activate);
}

// One of the installed games, the least played more often.
void WiiUMenuApp::offerRandomGame() {
    const auto uid = homeUser();
    const auto stats = uid ? playStatsFor(*uid) : nullptr;
    std::vector<const AppEntry*> games;
    std::vector<double> weights;
    for (const auto& app : m_allApps) {
        if (app.titleId == 0 || !app.isLaunchable() || isHiddenApp(app.titleId) || m_giftStore.isGifted(app.titleId))
            continue;
        std::uint64_t seconds = 0;
        if (stats)
            for (const auto& game : stats->games)
                if (game.titleId == app.titleId) seconds = game.seconds;
        games.push_back(&app);
        // Never the same one twice in a row.
        weights.push_back(app.titleId == m_diceGame ? 0.0 : 1.0 / (1.0 + static_cast<double>(seconds) / 3600.0));
    }
    if (games.empty()) return;
    if (games.size() == 1) weights.front() = 1.0;
    // Not std::random_device: here it is a fixed sequence, the same after every start.
    static std::mt19937 rng{static_cast<unsigned>(randomGet64())};
    const AppEntry& game = *games[std::discrete_distribution<std::size_t>(weights.begin(), weights.end())(rng)];
    m_diceGame = game.titleId;
    std::string question = tr("widget.random_ask", "How about %s?");
    if (const auto at = question.find("%s"); at != std::string::npos) question.replace(at, 2, game.title);
    m_dialogReturnFocus = focusManager().current();
    m_dialog->show(WidgetEditScreen::typeName(WidgetType::RandomGame), question,
        {{tr("widget.random_play", "Play it"), [this]() {
#ifdef SWITCHU_MENU
              auto* app = installedApp(m_diceGame);
              if (auto* icon = widgetIcon(m_diceWidget); icon && app)
                  activateApplication(icon, app, app->titleId, app->title);
#endif
          }, true},
         {tr("widget.random_again", "Another one"), [this]() { rollRandomGame(); }},
         {tr("button.cancel", "Cancel"), []() {}}});
    m_audio.playSfx(Sfx::ModalShow);
    focusManager().setFocus(m_dialog.get());
}

// ── What they show, kept up to date ──

void WiiUMenuApp::loadLargeFont() {
    if (m_fontLock.ptSize() != 0) return;
    const std::string fontPath = m_loadedRegularFontPath.empty()
        ? std::string(SD_ASSETS) + "/fonts/DejaVuSans.ttf"
        : m_loadedRegularFontPath;
    // "pl:shared" is no file: the system font opens from memory. Without
    // this the clock fell back to the 24 pt font drawn 3x (blurry).
    if (fontPath != "pl:shared"
        || !nxui::shared_fonts::loadUiFont(m_fontLock, app().gpu(), app().renderer(), 96))
        m_fontLock.load(app().gpu(), app().renderer(), fontPath, 96);
}

bool WiiUMenuApp::widgetWanted(WidgetType type) const {
    if (m_widgetEdit && m_widgetEdit->isActive()) return true; // any of them may be shown there
    const auto& widgets = m_widgetStore.all();
    return std::any_of(widgets.begin(), widgets.end(), [type](const Widget& widget) { return widget.type == type; });
}

// On HOME's page (or its row, near the ring) or in the widget screen.
bool WiiUMenuApp::widgetOnScreen(WidgetType type) const {
    if (m_widgetEdit && m_widgetEdit->isActive()) return true;
    if (!m_grid) return false;
    const auto& icons = m_grid->allIcons();
    const bool row = m_appLayoutMode == AppLayoutMode::DynamicLine;
    const int perPage = std::max(1, m_grid->iconsPerPage());
    const int start = row ? m_grid->focusedGlobalIndex() - 3 : m_grid->currentPage() * perPage;
    const int end = row ? start + 7 : std::min(start + perPage, static_cast<int>(icons.size()));
    for (int i = start; i < end; ++i)
        if (const int index = row ? m_grid->rowIndex(i) : i; index >= 0)
        if (const auto& icon = icons[static_cast<std::size_t>(index)];
            icon && icon->entryKind() == GridEntryKind::Widget && icon->widgetType() == type)
            return true;
    return false;
}

void WiiUMenuApp::updateWidgetLive(float dt) {
    auto& live = m_faceLive;
    for (auto& [key, art] : m_widgetPreviewArt) { // one upload a frame
        if (!art.decode || !art.decode->done.load(std::memory_order_acquire)) continue;
        if (art.decode->pixels) {
            auto loaded = std::make_unique<nxui::Texture>();
            if (loaded->loadFromPixels(app().gpu(), app().renderer(), art.decode->pixels,
                                       art.decode->w, art.decode->h) && loaded->valid())
                art.texture = std::move(loaded);
        }
        art.decode.reset();
        break;
    }
    if (m_screenOff || !m_grid) return;
    live.rollAge += dt;
    live.minuteAge += dt;
    live.music3d = m_config.turntable3d;
    if (!m_config.batterySaver && !m_lockScreenActive) live.time = std::fmod(live.time + dt, 3600.f);
    if (m_diceWait > 0.f && (m_diceWait -= dt) <= 0.f
        && m_navigator.route() == switchu::navigation::Route::Home && !m_lockScreenActive
        && !(m_dialog && m_dialog->isActive()) && !menuOverHome()
        && !(m_quickSettings && m_quickSettings->isActive()))
        offerRandomGame();

    if (m_playlistCover.decode) pollPlaylistCover();

    // The rest, once a second (or at once, when something says so).
    const std::time_t second = std::time(nullptr);
    if (second == m_widgetSecond) return;
    m_widgetSecond = second;
    const bool screen = m_widgetEdit && m_widgetEdit->isActive();
    if (m_widgetStore.all().empty() && !screen) return;

    loadLargeFont();
    live.font = &m_fontNormal;
    live.big = &m_fontLock;
    live.icons = &m_fontMaterial;
    live.consoleTex = &m_batteryConsoleTex;
    live.joyLeftTex = &m_batteryJoyconLeftTex;
    live.joyRightTex = &m_batteryJoyconRightTex;
    live.proTex = &m_batteryProTex;
    live.batteryPercent = m_consoleBatteryPercent;
    live.batteryCharging = m_consoleBatteryCharging;

    const int minute = live.now.tm_min, hour = live.now.tm_hour, day = live.now.tm_mday;
    if (const auto snapshot = m_clockService.refresh(); snapshot.valid) {
        live.now = {};
        live.now.tm_year = snapshot.calendar.year - 1900;
        live.now.tm_mon = snapshot.calendar.month - 1;
        live.now.tm_mday = snapshot.calendar.day;
        live.now.tm_hour = snapshot.calendar.hour;
        live.now.tm_min = snapshot.calendar.minute;
        live.now.tm_sec = snapshot.calendar.second;
        live.now.tm_wday = static_cast<int>(snapshot.additional.wday);
        live.now.tm_yday = static_cast<int>(snapshot.additional.yday);
        // The first reading (no day yet) is no change of the minute.
        if (day != 0 && (live.now.tm_min != minute || live.now.tm_hour != hour)) live.minuteAge = 0.f;
    }
    live.dates.clear();
    for (const auto& widget : m_widgetStore.all())
        if (widget.type == WidgetType::Countdown && widget.date != 0) live.dates.push_back(widget.date);

    if (widgetWanted(WidgetType::RecentlyPlayed)) syncRecentLive();
    if (widgetWanted(WidgetType::SpotifyPlaylists)) {
        syncPlaylistLive();
        pollPlaylistCover();
    }
    if (widgetWanted(WidgetType::NowPlaying))
        live.nextSong = remoteSource() ? std::string() : m_audio.nextTrackTitle();
    if (widgetWanted(WidgetType::Profile)) syncProfileLive();
    if (widgetWanted(WidgetType::Storage)) syncStorageLive();
}

std::string WiiUMenuApp::widgetDurationLabel(std::uint64_t seconds) const {
    if (seconds == 0) return tr("widget.no_playtime", "No recent playtime");
    const std::uint64_t hours = seconds / 3600;
    const std::uint64_t minutes = (seconds % 3600) / 60;
    if (hours > 0) return std::to_string(hours) + " h " + std::to_string(minutes) + " min";
    return std::to_string(std::max<std::uint64_t>(1, minutes)) + " min";
}

void WiiUMenuApp::syncRecentLive() {
    if (m_allApps.empty()) return; // HOME is still reading them
    const auto& recent = m_widgetStore.recentActivity();
    m_faceLive.gameTitle = recent.title;
    m_faceLive.gameTime = recent.titleId == 0 ? std::string()
        : widgetDurationLabel(recent.totalSeconds > 0 ? recent.totalSeconds : recent.recentSeconds);
    // The three before it, the last opened first.
    auto opened = m_config.lastOpened;
    std::sort(opened.begin(), opened.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    std::vector<std::uint64_t> ids{recent.titleId};
    for (const auto& [titleId, sequence] : opened) {
        if (ids.size() == 4) break;
        if (titleId != recent.titleId && installedApp(titleId) && !isHiddenApp(titleId) && !m_giftStore.isGifted(titleId))
            ids.push_back(titleId);
    }
    if (ids != m_recentWidgetIds) loadRecentWidgetArt(std::move(ids));
}

void WiiUMenuApp::loadRecentWidgetArt(std::vector<std::uint64_t> ids) {
    if (m_recentWidgetAssetDecode) m_recentWidgetAssetDecode->cancelled.store(true);
    m_recentWidgetAssetReady.reset();
    m_recentWidgetAssetUploadStage = 0;
    auto& live = m_faceLive;
    if (m_recentWidgetIds.empty() || m_recentWidgetIds.front() != ids.front()) { // another game's
        live.gameHero = live.gameLogo = live.gameIcon = nullptr;
        m_recentWidgetHero.reset();
        m_recentWidgetLogo.reset();
        m_recentWidgetIcon.reset();
    }
    live.past.clear();
    m_recentPastIcons.clear();
    for (std::size_t i = 1; i < ids.size(); ++i) {
        live.past.push_back({softwareName(ids[i]), nullptr});
        m_recentPastIcons.emplace_back();
    }
    m_recentWidgetIds = ids;
    if (ids.front() == 0) return;

    auto state = std::make_shared<RecentWidgetAssetDecodeState>();
    state->ids = std::move(ids);
    m_recentWidgetAssetDecode = state;
    const std::uint64_t titleId = state->ids.front();
    m_recentWidgetAssetFuture = m_threadPool.submit(
        [state, heroPath = SteamGridDbManager::heroPath(titleId), logoPath = SteamGridDbManager::logoPath(titleId)]() {
            const auto started = std::chrono::steady_clock::now();
            if (isFile(heroPath) && !state->cancelled.load())
                state->hero = steamgriddb::artwork::decode(heroPath, 640, 360, true);
            if (isFile(logoPath) && !state->cancelled.load())
                state->logo = steamgriddb::artwork::decode(logoPath, 384, 192, false);
            for (const std::uint64_t id : state->ids) {
                if (state->cancelled.load()) break;
                // The baked face HOME's own icon reads, not the full cover again (0.5 s each).
                state->icons.push_back(IconStreamer::decodeTitle(id, RowShape::Square,
                    [](std::uint64_t title) { return AppListLoader::loadIconData(title); }, {}, state->cancelled));
            }
            state->elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - started).count();
        });
    DebugLog::log("[widget-recent-assets] queued title=0x%016lX", static_cast<unsigned long>(titleId));
}

// Transfers at most one texture to the GPU a frame: returning HOME stays smooth.
void WiiUMenuApp::pollRecentWidgetAssets() {
    if (!m_recentWidgetAssetReady && m_recentWidgetAssetFuture.valid() &&
        m_recentWidgetAssetFuture.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        auto decoded = std::move(m_recentWidgetAssetDecode);
        try {
            m_recentWidgetAssetFuture.get();
            if (decoded && !decoded->cancelled.load() && decoded->ids == m_recentWidgetIds) {
                DebugLog::log("[widget-recent-assets] decoded title=0x%016lX hero=%zu logo=%zu icons=%zu in %ldms",
                              static_cast<unsigned long>(decoded->ids.front()), decoded->hero.rgba.size(),
                              decoded->logo.rgba.size(), decoded->icons.size(), static_cast<long>(decoded->elapsedMs));
                m_recentWidgetAssetReady = std::move(decoded);
                m_recentWidgetAssetUploadStage = 0;
            }
        } catch (const std::exception& ex) {
            DebugLog::log("[widget-recent-assets] decode failed: %s", ex.what());
        } catch (...) {
            DebugLog::log("[widget-recent-assets] decode failed: unknown exception");
        }
    }
    if (!m_recentWidgetAssetReady) return;

    auto& decoded = *m_recentWidgetAssetReady;
    auto& live = m_faceLive;
    const auto upload = [this](std::vector<std::uint8_t>& rgba, int width, int height,
                               std::unique_ptr<nxui::Texture>& into, nxui::Texture*& shown) {
        auto texture = std::make_unique<nxui::Texture>();
        if (rgba.empty() || !texture->loadFromPixels(app().gpu(), app().renderer(), rgba.data(), width, height))
            texture.reset();
        shown = texture.get();
        into = std::move(texture);
        rgba = {};
    };
    const std::size_t stage = static_cast<std::size_t>(m_recentWidgetAssetUploadStage++);
    if (stage == 0) {
        upload(decoded.hero.rgba, decoded.hero.width, decoded.hero.height, m_recentWidgetHero, live.gameHero);
    } else if (stage == 1) {
        upload(decoded.logo.rgba, decoded.logo.width, decoded.logo.height, m_recentWidgetLogo, live.gameLogo);
    } else if (const std::size_t at = stage - 2; at < decoded.icons.size()) {
        auto& icon = decoded.icons[at];
        if (at == 0) upload(icon.rgba, icon.w, icon.h, m_recentWidgetIcon, live.gameIcon);
        else if (at <= live.past.size()) upload(icon.rgba, icon.w, icon.h, m_recentPastIcons[at - 1], live.past[at - 1].icon);
    } else {
        DebugLog::log("[widget-recent-assets] upload complete title=0x%016lX",
                      static_cast<unsigned long>(decoded.ids.front()));
        m_recentWidgetAssetReady.reset();
    }
}

void WiiUMenuApp::forgetRecentWidgetArt(std::uint64_t titleId) {
    if (std::find(m_recentWidgetIds.begin(), m_recentWidgetIds.end(), titleId) == m_recentWidgetIds.end()) return;
    m_recentWidgetIds.clear(); // read again on the next second
    m_widgetSecond = 0;
}

void WiiUMenuApp::syncProfileLive() {
    const auto uid = homeUser();
    if (!uid) return;
    auto& live = m_faceLive;
    for (const auto& profile : m_profiles)
        if (profile.uid.uid[0] == uid->uid[0] && profile.uid.uid[1] == uid->uid[1]) {
            live.userName = profile.nickname;
            m_faceAvatar = profile.avatar; // held: the list may be read again
            live.userPicture = m_faceAvatar.get();
        }
    const auto stats = playStatsFor(*uid);
    live.level = stats ? stats->level() : 0;
    if (!stats) return;
    live.points = stats->points;
    live.medals = stats->medals;
    const auto next = switchu::medals::nextMedal(*stats);
    live.nextMedal = next.medal
        ? tr((std::string("medals.") + next.medal->key).c_str(), next.medal->name) : std::string();
    live.nextMedalProgress = next.progress;
}

void WiiUMenuApp::syncStorageLive() {
    if (m_storageJob.valid()) {
        if (m_storageJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        const auto read = m_storageJob.get();
        m_faceLive.sdFree = read[0];
        m_faceLive.sdTotal = read[1];
        m_faceLive.systemFree = read[2];
        m_faceLive.systemTotal = read[3];
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    if (now < m_storageAgainAt) return;
    m_storageAgainAt = now + std::chrono::seconds(60);
    m_storageJob = std::async(std::launch::async, []() {
        std::array<std::uint64_t, 4> read{};
        if (!queryStorageSize(NcmStorageId_SdCard, read[1], read[0])) read[0] = read[1] = 0;
        if (!queryStorageSize(NcmStorageId_BuiltInUser, read[3], read[2])) read[2] = read[3] = 0;
        return read;
    });
}
