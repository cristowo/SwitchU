#include "WiiUMenuApp.hpp"
#include "widgets/GlossyIcon.hpp"
#include "widgets/FolderPalette.hpp"
#include "widgets/ThemeTone.hpp"
#include "DebugLog.hpp"
#include "settings/tabs/TabBuilders.hpp" // queryApplicationSize
#include "settings/ShellRows.hpp"
#include "screen_fit.hpp"
#include "steamgriddb/ArtworkCache.hpp"
#include <switchu/control_cache.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <limits>
#include <unordered_set>
#include <utility>
#include <vector>
#include <nxui/core/I18n.hpp>
#include <nxui/core/ImageDecode.hpp>

namespace {
constexpr float kEditGhostMoveDuration = 0.20f;
// How long a dragged game must rest on a folder tile before it opens.
constexpr float kEditDragFolderHoldDelay = 0.55f;

// True when another meaningful button is down/held with a HOME shortcut —
// overlays like Ultrahand use L+R (+ face / D-pad) chords that should not
// fire Quick Settings / sort / move / launch / page / Plus / Minus taps.
bool homeChordHasCompanions(const nxui::Input& input, nxui::Button self,
                            nxui::Button alsoIgnore) {
    static constexpr nxui::Button kCompanions[] = {
        nxui::Button::A, nxui::Button::B, nxui::Button::X, nxui::Button::Y,
        nxui::Button::Plus, nxui::Button::Minus,
        nxui::Button::L, nxui::Button::R, nxui::Button::ZL, nxui::Button::ZR,
        nxui::Button::DLeft, nxui::Button::DRight, nxui::Button::DUp, nxui::Button::DDown,
        nxui::Button::LStick, nxui::Button::RStick,
    };
    for (nxui::Button b : kCompanions) {
        if (b == self || b == alsoIgnore)
            continue;
        if (input.isHeld(b) || input.isDown(b))
            return true;
    }
    return false;
}

bool homeChordHasCompanions(const nxui::Input& input, nxui::Button self) {
    return homeChordHasCompanions(input, self, self);
}

// Face / shoulder modifiers used by Ultrahand-style chords. Excludes D-pad so
// diagonals and solo browsing stay responsive; HOME spatial D-pad is gated when
// any of these are held.
bool homeChordHasOverlayModifiers(const nxui::Input& input) {
    static constexpr nxui::Button kModifiers[] = {
        nxui::Button::A, nxui::Button::B, nxui::Button::X, nxui::Button::Y,
        nxui::Button::Plus, nxui::Button::Minus,
        nxui::Button::L, nxui::Button::R, nxui::Button::ZL, nxui::Button::ZR,
        nxui::Button::LStick, nxui::Button::RStick,
    };
    for (nxui::Button b : kModifiers) {
        if (input.isHeld(b) || input.isDown(b))
            return true;
    }
    return false;
}

}

bool WiiUMenuApp::isEditableIcon(nxui::Widget* w) const {
    if (!w || w->tag() != "glossy_icon")
        return false;
    auto* icon = static_cast<GlossyIcon*>(w);
    const int index = findTitleIndex(icon->titleId());
    if (index < 0)
        return false;
    return m_openFolderId != 0
        ? m_model.at(index).isApplication()
        : (m_model.at(index).isApplication() || m_model.at(index).isFolder() ||
           m_model.at(index).isWidget());
}

std::string WiiUMenuApp::accessibilityContextFor(nxui::Widget* w) const {
    auto& i18n = nxui::I18n::instance();
    if (!w)
        return {};
    if (m_dialog && m_dialog->isActive() && w == m_dialog.get())
        return i18n.tr("accessibility.context.dialog", "Dialog");
    if (m_contextMenu && m_contextMenu->isActive() && w == m_contextMenu.get())
        return i18n.tr("accessibility.context.menu", "Context menu");
    if (m_userSelect && m_userSelect->isActive() && w == m_userSelect.get())
        return i18n.tr("accessibility.context.profile_selection", "Profile selection");
    if (m_settings && m_settings->isActive() && w == m_settings.get())
        return i18n.tr("accessibility.context.settings", "Settings");
    if (m_themeShop && m_themeShop->isActive() && w == m_themeShop.get())
        return i18n.tr("sidebar.customize", "Customize");
    if (w->tag() == "glossy_icon" && m_grid) {
        if (m_appLayoutMode == AppLayoutMode::DynamicLine)
            return i18n.tr("accessibility.context.main_menu", "Main menu")
                 + ", " + i18n.tr("accessibility.context.dynamic_line", "Center line");
        return i18n.tr("accessibility.context.main_menu", "Main menu")
             + ", " + i18n.tr("accessibility.context.page", "page") + " "
             + std::to_string(m_grid->currentPage() + 1)
             + " " + i18n.tr("accessibility.context.of", "of") + " "
             + std::to_string(m_grid->totalPages());
    }
    for (const auto& btn : m_sidebar.leftButtons())
        if (btn.get() == w) return i18n.tr("accessibility.context.left_sidebar", "Left sidebar");
    for (const auto& btn : m_sidebar.rightButtons())
        if (btn.get() == w) return i18n.tr("accessibility.context.right_sidebar", "Right sidebar");
    if (m_profileLock && m_profileLock.get() == w)
        return i18n.tr("accessibility.context.user_profiles", "User profiles");
    if (m_layoutFlip && m_layoutFlip.get() == w)
        return i18n.tr("accessibility.context.main_menu", "Main menu");
    if (m_musicChip && m_musicChip.get() == w)
        return i18n.tr("accessibility.context.main_menu", "Main menu");
    if (m_orientationBtn && m_orientationBtn.get() == w)
        return i18n.tr("accessibility.context.main_menu", "Main menu");
    if (m_battery && m_battery.get() == w)
        return i18n.tr("accessibility.context.main_menu", "Main menu");
    if (m_network && m_network.get() == w)
        return i18n.tr("accessibility.context.main_menu", "Main menu");
    return {};
}

std::string WiiUMenuApp::accessibilityActionsFor(nxui::Widget* w) const {
    auto& i18n = nxui::I18n::instance();
    if (!w)
        return {};
    if (m_editMode && w->tag() == "glossy_icon")
        return m_openFolderId != 0
            ? i18n.tr("accessibility.actions.edit_mode_folder", "Directional pad to choose the position. A to place. B to leave the folder while keeping the software selected.")
            : i18n.tr("accessibility.actions.edit_mode", "Directional pad to choose the new position. A to place or enter a folder. B to cancel.");
    if (w->tag() == "glossy_icon") {
        auto* icon = static_cast<GlossyIcon*>(w);
        if (icon->titleId() == 0)
            return i18n.tr("accessibility.actions.empty_slot", "Directional pad to navigate. Plus opens the HOME menu. Minus to change view.");
        const int index = findTitleIndex(icon->titleId());
        if (index >= 0 && m_model.at(index).isFolder())
            return i18n.tr("folder.open_hint", "A to open. X for folder options. Y to move. Minus to change view.");
        if (index >= 0 && m_model.at(index).isWidget()) {
            const auto* widget = m_widgetStore.find(m_model.at(index).widgetId);
            return widget ? widgetHint(*widget) : std::string();
        }
        return icon->isNotLaunchable()
            ? i18n.tr("accessibility.actions.game_blocked", "A to show the reason. X for options. Y to move. Minus to change view.")
            : i18n.tr("accessibility.actions.game_launchable", "A to launch. X for options. Y to move. Minus to change view.");
    }
    if (m_settings && w == m_settings.get())
        return i18n.tr("accessibility.actions.settings", "Up and down to choose a category. A or right to enter. B to close.");
    if (m_themeShop && w == m_themeShop.get())
        return i18n.tr("accessibility.actions.themes", "Up and down to navigate. A to choose. B to close.");
    if ((m_dialog && w == m_dialog.get()) || (m_userSelect && w == m_userSelect.get()))
        return i18n.tr("accessibility.actions.dialog", "Left and right to change choice. A to confirm. B to cancel.");
    if (m_contextMenu && w == m_contextMenu.get())
        return i18n.tr("accessibility.actions.context_menu", "Up and down to choose. A to confirm. B to close.");
    return {};
}

std::string WiiUMenuApp::accessibilityPositionFor(nxui::Widget* w) const {
    if (!w || !m_config.accessibilitySpeakPosition)
        return {};

    auto& i18n = nxui::I18n::instance();
    if (w->tag() == "glossy_icon" && m_grid) {
        const int global = m_grid->focusedGlobalIndex();
        if (global >= 0) {
            if (m_appLayoutMode == AppLayoutMode::DynamicLine) {
                const int total = (int)m_grid->allIcons().size();
                return i18n.tr("accessibility.context.dynamic_line", "Center line") + ", "
                     + i18n.tr("accessibility.position.item", "item") + " " + std::to_string(global + 1)
                     + " " + i18n.tr("accessibility.context.of", "of") + " " + std::to_string(total);
            }
            const int cols = std::max(1, m_grid->columns());
            const int rows = std::max(1, m_grid->rowsPerPage());
            const int local = global % std::max(1, m_grid->iconsPerPage());
            const int row = local / cols + 1;
            const int col = local % cols + 1;
            return i18n.tr("accessibility.position.row", "row") + " " + std::to_string(row)
                 + " " + i18n.tr("accessibility.context.of", "of") + " " + std::to_string(rows)
                 + ". " + i18n.tr("accessibility.position.column", "column") + " " + std::to_string(col)
                 + " " + i18n.tr("accessibility.context.of", "of") + " " + std::to_string(cols);
        }
    }

    auto describeLinear = [&](const auto& buttons) -> std::string {
        for (int i = 0; i < (int)buttons.size(); ++i) {
            if (buttons[(size_t)i].get() == w) {
                return std::to_string(i + 1) + " "
                     + i18n.tr("accessibility.context.of", "of") + " "
                     + std::to_string((int)buttons.size());
            }
        }
        return {};
    };

    if (auto text = describeLinear(m_sidebar.leftButtons()); !text.empty())
        return text;
    if (auto text = describeLinear(m_sidebar.rightButtons()); !text.empty())
        return text;

    return {};
}

void WiiUMenuApp::announceFocusedWidget(nxui::Widget* w) {
    if (!w)
        return;

    std::string hint = accessibilityActionsFor(w);
    std::string position = accessibilityPositionFor(w);

    std::string originalHint = w->accessibilityHint();
    if (m_accessibility.speakHints()) {
        if (!hint.empty())
            w->setAccessibilityHint(hint);
    } else {
        w->setAccessibilityHint({});
    }
    const bool forceRepeat = w->tag() == "glossy_icon";
    std::string summary = w->accessibilitySummary();
    if (summary.empty())
        summary = w->tag();
    m_accessibility.announceStructuredFocus(accessibilityContextFor(w),
                                            position,
                                            summary,
                                            forceRepeat);
    if ((m_accessibility.speakHints() && !hint.empty()) || !m_accessibility.speakHints())
        w->setAccessibilityHint(originalHint);
}

nxui::Texture* WiiUMenuApp::adoptEditGhostTexture(GlossyIcon* sourceIcon) {
    m_editGhostTexture.reset();
    m_editGhostDecode.reset();
    if (!sourceIcon)
        return nullptr;

    // The held tile crosses between two unrelated streamer models when it
    // enters or leaves a folder. A borrowed pool texture can be detached or
    // recycled at that point, replacing the carried icon with a spinner (or,
    // worse, another game's icon). Give the ghost one stable texture for the
    // complete edit operation. The source bytes include custom SGDB icons.
    // Match on-tile art: grid 2x3 / 4x2 dedicated faces, else streamer poster.
    // Decoding a hero or poster here froze the pick-up frame for 100-320 ms,
    // so it decodes on a worker and pollEditGhostDecode installs it.
    const std::uint64_t titleId = sourceIcon->titleId();
    std::string path;
    int artW = 0, artH = 0;
    if (sourceIcon->entryKind() == GridEntryKind::Application) {
        if (sourceIcon->hasTallFace()
            && SteamGridDbManager::hasPoster(titleId)) {
            path = SteamGridDbManager::posterPath(titleId);
            artW = 400; artH = 600;
        } else if (gameArt(titleId) == RowShape::Wide
                   || sourceIcon->hasWideFace()) {
            if (SteamGridDbManager::wideFace(titleId) == SteamGridDbManager::ArtworkKind::GridWide) {
                path = SteamGridDbManager::gridWidePath(titleId);
                artW = 460; artH = 215;
            } else if (SteamGridDbManager::hasArtwork(titleId)) {
                path = SteamGridDbManager::heroPath(titleId);
                artW = 640; artH = 360;
            }
        }
    }
    const bool preferPoster = sourceIcon->entryKind() == GridEntryKind::Application
        && gameArt(titleId) == RowShape::Tall;
    auto state = std::make_shared<EditGhostDecode>();
    m_editGhostDecode = state;
    m_threadPool.submit([state, path, artW, artH, titleId, preferPoster]() {
        if (!path.empty()) {
            auto decoded = steamgriddb::artwork::decode(path, artW, artH, true);
            state->rgba = std::move(decoded.rgba);
            state->w = decoded.width;
            state->h = decoded.height;
        }
        if (state->rgba.empty()) {
            const auto bytes = AppListLoader::loadIconData(titleId, preferPoster);
            int w = 0, h = 0;
            if (std::uint8_t* pixels = bytes.empty() ? nullptr
                    : nxui::image::decodeMemory(bytes.data(), bytes.size(), 192, w, h)) {
                state->rgba.assign(pixels, pixels + static_cast<std::size_t>(w) * h * 4);
                state->w = w;
                state->h = h;
                std::free(pixels);
            }
        }
        state->done.store(true, std::memory_order_release);
    });
    return sourceIcon->texture();
}

void WiiUMenuApp::pollEditGhostDecode() {
    const auto state = m_editGhostDecode;
    if (!state || !state->done.load(std::memory_order_acquire))
        return;
    m_editGhostDecode.reset();
    if (!m_editGhostIcon || state->rgba.empty())
        return;
    auto owned = std::make_unique<nxui::Texture>();
    if (!owned->loadFromPixels(app().gpu(), app().renderer(), state->rgba.data(),
                               state->w, state->h))
        return;
    m_editGhostTexture = std::move(owned);
    if (!m_editGhostIcon->isGifted())
        m_editGhostIcon->setTexture(m_editGhostTexture.get());
}

void WiiUMenuApp::startEditGhost(GlossyIcon* sourceIcon) {
    stopEditGhost();
    if (!sourceIcon)
        return;

    if (m_editSourceIndex >= 0)
        m_iconStreamer.setPinnedIndex(m_editSourceIndex);

    m_editSourceIcon = sourceIcon;
    m_editSourceIcon->setOpacity(0.10f);

    auto ghost = std::make_shared<GlossyIcon>();
    ghost->setTag("edit_ghost");
    ghost->setFocusable(false);
    ghost->setTitle(sourceIcon->title());
    ghost->setTitleId(sourceIcon->titleId());
    ghost->copyWidgetPresentationFrom(*sourceIcon);
    // copyWidgetPresentationFrom also copies the source's borrowed streamer
    // pointer. Install the owned texture afterwards so leaving a folder cannot
    // make the ghost inherit the first remaining game's recycled pool slot.
    // Wrapped gifts keep the gift face while dragging — never flash real art.
    if (sourceIcon->isGifted()) {
        ghost->setGiftTexture(sourceIcon->giftTexture()
                                  ? sourceIcon->giftTexture()
                                  : &m_giftTex);
        ghost->setGifted(true);
        ghost->setTexture(nullptr);
        ghost->setGridSpan(1, 1);
        ghost->setWideGameTextures(nullptr, nullptr);
        ghost->setTallGamePoster(nullptr);
        ghost->setPosterFrame(false);
    } else {
        ghost->setGifted(false);
        ghost->setTexture(adoptEditGhostTexture(sourceIcon));
    }
    ghost->setIsGameCard(sourceIcon->isGameCard());
    ghost->setGameCardTexture(sourceIcon->gameCardTexture());
    ghost->setNotLaunchable(sourceIcon->isNotLaunchable());
    ghost->setCornerRadius(sourceIcon->cornerRadius());
    ghost->setBlurEnabled(false);
    ghost->setPanelOpacity(0.84f);
    ghost->setOpacity(0.84f);
    ghost->setScale(1.06f);
    ghost->forceVisible();

    m_editGhostTargetRect = m_grid
        ? m_grid->gridSpanRect(m_editSourceIndex, *ghost)
        : sourceIcon->focusRect();
    ghost->setRect(m_editGhostTargetRect);
    m_editGhostRect.setImmediate(m_editGhostTargetRect);
    m_editGhostRectInit = true;
    m_editGhostPulse = 0.f;

    m_editGhostIcon = ghost;
    DebugLog::log("[edit] ghost started index=%d title=0x%016lX ownedTexture=%d",
                  m_editSourceIndex,
                  static_cast<unsigned long>(sourceIcon->titleId()),
                  m_editGhostTexture ? 1 : 0);
}

void WiiUMenuApp::stopEditGhost() {
    if (m_editGhostIcon || m_editGhostTexture) {
        DebugLog::log("[edit] ghost stopping index=%d ownedTexture=%d",
                      m_editSourceIndex, m_editGhostTexture ? 1 : 0);
    }
    detachEditSourceIcon();

    m_editGhostIcon.reset();
    m_editGhostTexture.reset();
    m_editGhostDecode.reset();
    m_editGhostRectInit = false;
    m_editGhostPulse = 0.f;
    m_editGhostTouchFollow = false;
    m_editDragEdgeDir = 0;
    m_editDragEdgeHold = 0.f;
    m_editDragFolderHold = 0.f;
    m_editDragFolderOpenWait = 0.f;
}

void WiiUMenuApp::detachEditSourceIcon() {
    m_iconStreamer.clearPinnedIndex();
    if (m_editSourceIcon)
        m_editSourceIcon->setOpacity(1.f);
    m_editSourceIcon = nullptr;
    if (m_editGhostIcon && !m_editGhostTexture)
        m_editGhostIcon->setTexture(nullptr);
    syncEditJiggle();
}

void WiiUMenuApp::syncEditJiggle() {
    if (!m_grid)
        return;
    const auto& icons = m_grid->allIcons();
    for (std::size_t i = 0; i < icons.size(); ++i) {
        if (!icons[i])
            continue;
        const bool on = (m_editMode && icons[i].get() != m_editSourceIcon) || m_pageMoveMode;
        icons[i]->setJiggle(on, static_cast<float>(i) * 1.7f);
    }
}

void WiiUMenuApp::reattachEditSourceIcon() {
    if (!m_editMode || !m_grid || m_editHeldTitleId == 0)
        return;
    const int index = findTitleIndex(m_editHeldTitleId);
    if (index < 0 || index >= static_cast<int>(m_grid->allIcons().size())) {
        m_editSourceIndex = -1;
        return;
    }
    auto& icon = m_grid->allIcons()[static_cast<std::size_t>(index)];
    if (!icon)
        return;
    m_editSourceIndex = index;
    m_editSourceIcon = icon.get();
    m_editSourceIcon->setOpacity(0.10f);
    syncEditJiggle();
    m_iconStreamer.setPinnedIndex(index);
    if (m_editGhostIcon && !m_editGhostTexture) {
        if (m_editSourceIcon->isGifted()) {
            m_editGhostIcon->setGiftTexture(m_editSourceIcon->giftTexture()
                                                ? m_editSourceIcon->giftTexture()
                                                : &m_giftTex);
            m_editGhostIcon->setGifted(true);
            m_editGhostIcon->setTexture(nullptr);
        } else {
            m_editGhostIcon->setGifted(false);
            m_editGhostIcon->setTexture(m_editSourceIcon->texture());
        }
    }
}

void WiiUMenuApp::syncEditPlacementAfterModelChange(bool preferEmptySlot) {
    if (!m_editMode || !m_grid || m_model.count() <= 0)
        return;

    const int count = m_model.count();
    int target = m_editTargetIndex;
    const bool stale = target < 0 || target >= count;

    if (preferEmptySlot || stale) {
        target = 0;
        if (preferEmptySlot) {
            // Stay on the page the user is looking at. Scanning the whole
            // model yanked full folders onto a later blank page (jarring).
            const int perPage = std::max(1, m_grid->iconsPerPage());
            const int page = m_grid->currentPage();
            const int pageStart = page * perPage;
            const int pageEnd = std::min(pageStart + perPage, count);
            bool foundEmpty = false;
            for (int i = pageStart; i < pageEnd; ++i) {
                const auto& entry = m_model.at(i);
                if (entry.kind == GridEntryKind::Empty ||
                    (entry.titleId == 0 &&
                     entry.kind != GridEntryKind::WidgetContinuation)) {
                    target = i;
                    foundEmpty = true;
                    break;
                }
            }
            if (!foundEmpty) {
                target = pageStart;
                const auto& icons = m_grid->allIcons();
                for (int i = pageStart; i < pageEnd && i < static_cast<int>(icons.size()); ++i) {
                    if (icons[static_cast<std::size_t>(i)]
                        && icons[static_cast<std::size_t>(i)]->isFocusable()) {
                        target = i;
                        break;
                    }
                }
            }
        } else {
            const int focused = m_grid->focusedGlobalIndex();
            if (focused >= 0 && focused < count)
                target = focused;
        }
    }

    m_editTargetIndex = std::clamp(target, 0, count - 1);
    if (m_grid->focusGlobalIndex(m_editTargetIndex)) {
        if (auto* focused = m_grid->focusManager().current()) {
            focusManager().setFocus(focused);
            if (focused->tag() == "glossy_icon")
                bindEditActions(static_cast<GlossyIcon*>(focused));
        }
    }

    // Prefer-empty (and other retargets) can setPage onto a slot whose page
    // never received startAppear — GlossyIcons default to opacity 0, so a
    // reopen-while-moving folder looks empty. Snap the landing page visible.
    for (GlossyIcon* icon : m_grid->pageIcons()) {
        if (icon)
            icon->forceVisible();
    }

    m_editGhostTargetRect = m_editGhostIcon
        ? m_grid->gridSpanRect(m_editTargetIndex, *m_editGhostIcon)
        : m_grid->gridSpanRect(m_editTargetIndex, 1, 1);
    if (m_editGhostIcon)
        m_editGhostIcon->setRect(m_editGhostTargetRect);
    updateCursor();
    DebugLog::log("[edit] sync placement target=%d preferEmpty=%d stale=%d page=%d",
                  m_editTargetIndex, preferEmptySlot ? 1 : 0, stale ? 1 : 0,
                  m_grid->currentPage());
}

void WiiUMenuApp::updateEditGhost(float dt) {
    if (!m_editMode || !m_editGhostIcon)
        return;
    pollEditGhostDecode();
    if (m_grid)
        m_grid->dress(*m_editGhostIcon);

    if (m_editGhostTouchFollow) {
        // Free touch drag: keep the tile under the finger instead of snapping it
        // to the grid slots (the tracked slot still drives the drop target and
        // the cursor). Dragging past the grid's side edge flips pages, and
        // holding there keeps flipping.
        float w = m_editGhostTargetRect.width;
        float h = m_editGhostTargetRect.height;
        if (w <= 1.f || h <= 1.f) {
            const nxui::Rect cur = m_editGhostIcon->rect();
            w = cur.width;
            h = cur.height;
        }
        const nxui::Rect r{m_editGhostTouchPos.x - w * 0.5f,
                           m_editGhostTouchPos.y - h * 0.5f, w, h};
        m_editGhostRect.setImmediate(r);
        m_editGhostRectInit = true;
        m_editGhostPulse += dt;
        const float pulse = 0.80f + 0.08f * std::sin(m_editGhostPulse * 8.f);
        m_editGhostIcon->setOpacity(pulse);
        m_editGhostIcon->setPanelOpacity(std::min(1.f, pulse + 0.12f));
        m_editGhostIcon->setScale(1.07f + 0.025f * std::sin(m_editGhostPulse * 7.f));
        m_editGhostIcon->setRect(r);

        if (m_grid && m_appLayoutMode != AppLayoutMode::DynamicLine) {
            const nxui::Rect content = m_grid->contentRect();
            constexpr float kEdgeZone = 48.f;
            int dir = 0;
            if (content.width > 0.f) {
                if (m_editGhostTouchPos.x < content.x + kEdgeZone)
                    dir = -1;
                else if (m_editGhostTouchPos.x > content.x + content.width - kEdgeZone)
                    dir = +1;
            }
            if (dir == 0) {
                m_editDragEdgeDir = 0;
                m_editDragEdgeHold = 0.f;
            } else {
                if (dir != m_editDragEdgeDir) {
                    m_editDragEdgeDir = dir;
                    m_editDragEdgeHold = 0.f;
                }
                m_editDragEdgeHold += dt;
                constexpr float kEdgeHoldDelay = 0.45f;
                if (m_editDragEdgeHold >= kEdgeHoldDelay) {
                    m_editDragEdgeHold = 0.f;
                    flipPage(dir);
                }
            }
        }

        // Resting a dragged *game* on a folder tile opens it for slot pick.
        // Dragging a folder onto a folder must not open — nesting finishes on
        // drop without entering the destination.
        if (m_editDragFolderOpenWait > 0.f) {
            m_editDragFolderOpenWait -= dt;
            if (m_openFolderId != 0)
                m_editDragFolderOpenWait = 0.f;
        }
        const bool folderOpening = m_editDragFolderOpenWait > 0.f;
        const bool heldIsNestableTitle =
            m_editHeldTitleId != 0
            && !isFolderTitleId(m_editHeldTitleId)
            && !switchu::widgets::isWidgetTitleId(m_editHeldTitleId);
        const bool canHoverOpen =
            m_openFolderId == 0 && !shownGroup() && !folderOpening && !m_folderCaptureRequested &&
            heldIsNestableTitle &&
            m_editTargetIndex >= 0 && m_editTargetIndex < m_model.count();
        if (canHoverOpen) {
            const int folderAnchor = resolveEditFolderDropAnchor(m_editTargetIndex);
            const AppEntry& hovered = m_model.at(
                folderAnchor >= 0 ? folderAnchor : m_editTargetIndex);
            if (hovered.isFolder()) {
                m_editDragFolderHold += dt;
                if (m_editDragFolderHold >= kEditDragFolderHoldDelay) {
                    m_editDragFolderHold = 0.f;
                    m_editDragFolderOpenWait = 0.75f;
                    // The slot index belongs to the root model that is about to
                    // be replaced; clearing it lets the folder's rebuild pick
                    // the first free slot for the carried ghost.
                    m_editTargetIndex = -1;
                    detachEditSourceIcon();
                    unbindEditActions();
                    requestOpenFolder(hovered.folderId);
                }
            } else {
                m_editDragFolderHold = 0.f;
            }
        } else {
            m_editDragFolderHold = 0.f;
        }
        return;
    }

    bool discreteTarget = false;
    if (m_grid && m_editTargetIndex >= 0) {
        m_editGhostTargetRect = m_grid->gridSpanRect(m_editTargetIndex, *m_editGhostIcon);
        discreteTarget = !m_grid->isLayoutMorphing();
    } else if (m_cursor && m_cursor->isVisible()) {
        m_editGhostTargetRect = m_cursor->currentRect();
    } else if (auto* cur = focusManager().current()) {
        if (cur->tag() == "glossy_icon")
            m_editGhostTargetRect = cur->focusRect().expanded(4.f);
    }

    m_editGhostPulse += dt;
    float pulse = 0.80f + 0.08f * std::sin(m_editGhostPulse * 8.f);
    m_editGhostIcon->setOpacity(pulse);
    m_editGhostIcon->setPanelOpacity(std::min(1.f, pulse + 0.12f));
    m_editGhostIcon->setScale(1.07f + 0.025f * std::sin(m_editGhostPulse * 7.f));

    if (!m_editGhostRectInit) {
        m_editGhostRect.setImmediate(m_editGhostTargetRect);
        m_editGhostRectInit = true;
    } else if (!discreteTarget) {
        m_editGhostRect.setImmediate(m_editGhostTargetRect);
    } else {
        const nxui::Rect cur = m_editGhostRect.target();
        constexpr float eps = 0.5f;
        if (std::abs(cur.x - m_editGhostTargetRect.x) >= eps ||
            std::abs(cur.y - m_editGhostTargetRect.y) >= eps ||
            std::abs(cur.width - m_editGhostTargetRect.width) >= eps ||
            std::abs(cur.height - m_editGhostTargetRect.height) >= eps) {
            const nxui::Vec2 from = m_editGhostRect.value().center();
            const nxui::Vec2 to = m_editGhostTargetRect.center();
            const float dist = (to - from).length();
            const float dur = kEditGhostMoveDuration
                            * (1.f + std::clamp(dist / 320.f, 0.f, 2.4f) * 0.50f);
            m_editGhostRect.set(m_editGhostTargetRect, dur, nxui::Easing::outCubic);
        }
    }

    m_editGhostIcon->setRect(m_editGhostRect.value());
}

void WiiUMenuApp::unbindEditActions() {
    if (!m_editBoundIcon)
        return;
    m_editBoundIcon->clearActions();
    m_editBoundIcon = nullptr;
}

void WiiUMenuApp::bindEditActions(GlossyIcon* icon) {
    if (!icon)
        return;
    if (m_editBoundIcon == icon)
        return;

    unbindEditActions();
    m_editBoundIcon = icon;

    icon->addAction(static_cast<uint64_t>(nxui::Button::A), [this]() {
        // Placement exits edit mode before bubbled root A runs in the same
        // dispatch. Mark this press consumed so root does not arm Activate
        // (which would open the folder / launch the game we just placed).
        if (!activateEditModeTarget())
            m_audio.playSfx(Sfx::ModalHide); // no room: still in hand
        m_editPlacementConsumedA = true;
        cancelHomeChordShortcuts();
    });
    icon->addAction(static_cast<uint64_t>(nxui::Button::B), [this]() {
        if (m_openFolderId != 0) {
            closeFolder(true);
        } else {
            // Cancel: the ring goes back to the held game, not the hovered cell.
            const std::uint64_t held = m_editHeldTitleId;
            exitEditMode();
            const int index = held != 0 ? findTitleIndex(held) : -1;
            if (m_grid && index >= 0 && m_grid->focusGlobalIndex(index)) {
                if (auto* cur = m_grid->focusManager().current()) {
                    focusManager().setFocus(cur);
                    if (isEditableIcon(cur))
                        m_titlePill->setText(static_cast<GlossyIcon*>(cur)->title());
                }
                updateCursor();
            }
            m_audio.playSfx(Sfx::ModalHide);
        }
    });
    icon->addDirectionAction(nxui::FocusDirection::LEFT, [this]() {
        moveFocusedIcon(nxui::FocusDirection::LEFT);
    });
    icon->addDirectionAction(nxui::FocusDirection::RIGHT, [this]() {
        moveFocusedIcon(nxui::FocusDirection::RIGHT);
    });
    icon->addDirectionAction(nxui::FocusDirection::UP, [this]() {
        moveFocusedIcon(nxui::FocusDirection::UP);
    });
    icon->addDirectionAction(nxui::FocusDirection::DOWN, [this]() {
        moveFocusedIcon(nxui::FocusDirection::DOWN);
    });
}

void WiiUMenuApp::enterEditMode() {
    auto* cur = focusManager().current();
    if (!isEditableIcon(cur))
        return;

    auto* icon = static_cast<GlossyIcon*>(cur);
    // A sorted HOME (A-Z / Recent) is only a view of "My order": moves resolve
    // against the personal slots. Show "My order" and pick the same tile up
    // there; the sorted view never overwrites it.
    if (m_openFolderId == 0 && m_config.sortMode != 0) {
        const std::uint64_t held = icon->titleId();
        DebugLog::log("[edit] sort %d -> My order to move 0x%016lX",
                      m_config.sortMode, static_cast<unsigned long>(held));
        m_config.sortMode = 0;
        queueConfigSave();
        reflowHomeGrid(); // icons are rebuilt: `icon` is stale from here
        if (!focusTitle(held, true))
            return;
        cur = focusManager().current();
        if (!isEditableIcon(cur))
            return;
        icon = static_cast<GlossyIcon*>(cur);
    }
    m_editMode = true;
    m_editSourceIndex = m_grid ? m_grid->focusedGlobalIndex() : -1;
    m_editTargetIndex = m_editSourceIndex;
    m_editHeldTitleId = icon->titleId();
    m_editOriginFolderId = m_openFolderId;
    m_editOriginFolderIndex = m_openFolderId != 0 ? m_editSourceIndex : -1;
    m_editHeldTitle = icon->title();
    startEditGhost(icon);
    bindEditActions(icon);
    syncEditJiggle();
    m_titlePill->setText(nxui::I18n::instance().tr("game.move_prefix", "Move: ") + m_editHeldTitle);
    m_titlePill->setVisible(true);
    m_accessibility.announce(nxui::I18n::instance().tr(
        "accessibility.move_mode.enter",
        "Moving game: ") + m_editHeldTitle, true, true);
}

void WiiUMenuApp::exitEditMode() {
    if (!m_editMode)
        return;

    m_editMode = false;
    unbindEditActions();
    m_editSourceIndex = -1;
    m_editTargetIndex = -1;
    m_editOriginFolderIndex = -1;
    m_editOriginFolderId = 0;
    m_editHeldTitleId = 0;
    m_editHeldTitle.clear();
    stopEditGhost();
    syncEditJiggle();

    auto* cur = focusManager().current();
    if (isEditableIcon(cur)) {
        auto* icon = static_cast<GlossyIcon*>(cur);
        m_titlePill->setText(icon->title());
        m_titlePill->setVisible(true);
    } else {
        m_titlePill->hideAnimated();
    }

    if (m_layoutDirty)
        saveMenuLayout();
}

bool WiiUMenuApp::commitEditModePlacement() {
    if (!m_editMode || !m_grid)
        return false;

    int from = m_editSourceIndex;
    int target = m_editTargetIndex;
    if (from < 0 || target < 0 || from >= m_model.count() || target >= m_model.count()) {
        DebugLog::log("[edit] commit failed: from=%d target=%d count=%d",
                      from, target, m_model.count());
        return false;
    }
    if (m_model.at(from).titleId == 0) {
        DebugLog::log("[edit] commit failed: source slot %d is empty", from);
        return false;
    }

    int oldPage = m_grid->currentPage();
    bool changed = (from != target);
    DebugLog::log("[edit] commit from=%d target=%d changed=%d", from, target,
                  changed ? 1 : 0);
    if (m_openFolderId == 0 && shownGroup())
        return !changed || placeInGroup(target);
    if (m_appLayoutMode == AppLayoutMode::DynamicLine) {
        if (!changed)
            return true;

        std::vector<std::uint64_t> visibleOrder;
        visibleOrder.reserve(static_cast<std::size_t>(m_model.count()));
        for (const auto& entry : m_model.entries()) {
            if (entry.titleId != 0 && entry.kind != GridEntryKind::WidgetContinuation)
                visibleOrder.push_back(entry.titleId);
        }
        auto sourceIt = std::find(visibleOrder.begin(), visibleOrder.end(),
                                  m_editHeldTitleId);
        if (sourceIt == visibleOrder.end()) {
            DebugLog::log("[edit] commit failed: held title %016lX not in the row",
                          static_cast<unsigned long>(m_editHeldTitleId));
            return false;
        }
        const std::size_t sourceOrder = static_cast<std::size_t>(
            std::distance(visibleOrder.begin(), sourceIt));
        const std::uint64_t targetTitleId = m_model.at(target).titleId;
        // A single row moves the held title to the drop position and shifts the
        // titles in between. (A swap sent the displaced title back to where the
        // held one came from, and an empty slot sent the held title to the end.)
        std::size_t destinationOrder = 0;
        if (targetTitleId != 0) {
            const auto destinationIt = std::find(visibleOrder.begin(), visibleOrder.end(),
                                                 targetTitleId);
            if (destinationIt == visibleOrder.end()) {
                DebugLog::log("[edit] commit failed: target title %016lX not in the row",
                              static_cast<unsigned long>(targetTitleId));
                return false;
            }
            destinationOrder = static_cast<std::size_t>(
                std::distance(visibleOrder.begin(), destinationIt));
        } else {
            // Empty slot: land after the titles that come before it.
            for (int i = 0; i < target; ++i) {
                const auto& entry = m_model.at(i);
                if (entry.titleId != 0 && entry.kind != GridEntryKind::WidgetContinuation
                    && entry.titleId != m_editHeldTitleId)
                    ++destinationOrder;
            }
        }
        const auto held = visibleOrder[sourceOrder];
        visibleOrder.erase(visibleOrder.begin() + static_cast<std::ptrdiff_t>(sourceOrder));
        destinationOrder = std::min(destinationOrder, visibleOrder.size());
        visibleOrder.insert(visibleOrder.begin() + static_cast<std::ptrdiff_t>(destinationOrder),
                            held);

        if (m_openFolderId != 0) {
            auto* folder = m_folderStore.find(m_openFolderId);
            if (!folder) {
                DebugLog::log("[edit] commit failed: folder %u not found", m_openFolderId);
                return false;
            }
            folder->titleIds = visibleOrder;
            if (!saveFoldersOrReport("move_single_row"))
                return false;
            refreshFolderPeekComposite(m_openFolderId);
        } else if (!storeRowOrder(m_rowOrder, visibleOrder)) {
            DebugLog::log("[edit] commit failed: a title of the row has no place in its order");
            return false;
        }

        detachEditSourceIcon();
        unbindEditActions();
        if (m_openFolderId != 0) {
            m_editSourceIndex = static_cast<int>(destinationOrder);
            m_editTargetIndex = m_editSourceIndex;
            applyDisplayModel(buildOpenFolderModel(m_openFolderId),
                              m_editHeldTitleId, false);
        } else {
            m_editSourceIndex = static_cast<int>(destinationOrder);
            m_editTargetIndex = m_editSourceIndex;
            m_layoutDirty = true;
            applyDisplayModel(buildRootFolderModel(), m_editHeldTitleId, false);
        }
        reattachEditSourceIcon();
        if (auto* focused = m_grid->focusManager().current()) {
            focusManager().setFocus(focused);
            if (focused->tag() == "glossy_icon")
                bindEditActions(static_cast<GlossyIcon*>(focused));
        }
        return true;
    }

    if (m_openFolderId == 0) {
        // Dropping out of a folder is handled earlier and only accepts a free
        // cell; anything else must not slip into the root layout, which would
        // leave the title in the folder as well.
        if (m_editOriginFolderId != 0)
            return false;

        if (!changed)
            return true; // put back where it was

        // On a copy: a refused placement leaves the layout untouched.
        std::vector<std::uint64_t> slots = mutableLayoutSlots();
        std::vector<std::pair<int, int>> moves;
        const int placeAt = switchu::widgets::placeTile(
            slots, activeGridColumns(), activeGridRows(),
            [this](std::uint64_t id) {
                return layoutSlotSpan(id, activeGridColumns(), activeGridRows());
            },
            m_editHeldTitleId, target, moves);
        DebugLog::log("[edit] placed at=%d stepped aside=%d", placeAt,
                      static_cast<int>(moves.size()));
        if (placeAt < 0)
            return false;

        if (from != placeAt || !moves.empty()) {
            detachEditSourceIcon();
            unbindEditActions();
            mutableLayoutSlots() = std::move(slots);
            m_editSourceIndex = placeAt;
            m_layoutDirty = true;
            applyDisplayModel(buildRootFolderModel(), m_editHeldTitleId, false);
            reattachEditSourceIcon();
            // Only pushed-out tiles travel; the held tile already sits at placeAt.
            for (const auto& [previous, current] : moves)
                m_grid->animateDisplacedTile(previous, current);
            if (auto* focused = m_grid->focusManager().current()) {
                focusManager().setFocus(focused);
                if (focused->tag() == "glossy_icon")
                    bindEditActions(static_cast<GlossyIcon*>(focused));
            }
        }
        return true;
    }
    if (changed) {
        // Keep the three index-based stores atomic. A catalogue refresh can
        // resize the streamer between entering move mode and committing it;
        // partially swapping the model used to leave texture/index pointers
        // inconsistent for the next render.
        if (!m_iconStreamer.swapIndices(from, target)) {
            DebugLog::log("[edit] rejected stale streamer swap from=%d target=%d", from, target);
            return false;
        }
        if (!m_model.swapEntries(from, target)) {
            m_iconStreamer.swapIndices(from, target);
            return false;
        }
        if (!m_grid->swapSlots(from, target)) {
            m_model.swapEntries(from, target);
            m_iconStreamer.swapIndices(from, target);
            return false;
        }
        if (!mutableLayoutSlots().empty() && from < (int)mutableLayoutSlots().size() && target < (int)mutableLayoutSlots().size())
            std::swap(mutableLayoutSlots()[from], mutableLayoutSlots()[target]);

        m_editSourceIndex = target;
        m_iconStreamer.setPinnedIndex(m_editSourceIndex);
        m_layoutDirty = true;
    }

    m_grid->focusGlobalIndex(target);

    int newPage = m_grid->currentPage();
    if (changed || newPage != oldPage) {
        m_iconStreamer.onPageChanged(newPage, m_grid->iconsPerPage(),
                                     app().gpu(), app().renderer(),
                                     m_grid->allIcons());
    }
    for (auto* icon : m_grid->pageIcons()) {
        if (icon)
            icon->forceVisible();
    }
    // Same-page swap inside a folder: the tile that was pushed out glides into
    // the slot the held one left. The held tile itself is already drawn at its
    // destination (the ghost sits on it), so it must not glide from its origin.
    if (changed)
        m_grid->animateDisplacedTile(target, from);

    if (auto* cur = m_grid->focusManager().current())
        focusManager().setFocus(cur);

    if (m_editGhostIcon) {
        if (auto* focused = m_grid->focusManager().current())
            m_editGhostTargetRect = focused->focusRect().expanded(4.f);
    }

    updateCursor();
    return true;
}

int WiiUMenuApp::resolveEditFolderDropAnchor(int cell) const {
    const int at = m_openFolderId == 0 ? tileAnchorAt(cell) : -1;
    return at >= 0 && m_model.at(at).isFolder() ? at : -1;
}

bool WiiUMenuApp::activateEditModeTarget() {
    if (!m_editMode || !m_grid)
        return false;

    if (m_editHeldTitleId == 0)
        return false;

    int target = m_editTargetIndex;
    if (target < 0 || target >= m_model.count()) {
        // A touch release can arrive before the rebuilt model has claimed a slot
        // for the carried ghost. Fall back to the first free slot so the gesture
        // ends with a placement instead of stranding the move.
        if (!m_touchEditDragActive && !m_editGhostTouchFollow)
            return false;
        // While the hover-opened folder is still swapping in, the model in hand
        // is the old root one: any index read from it would be the wrong
        // destination, so let the caller put the tile back instead.
        if (m_editDragFolderOpenWait > 0.f)
            return false;
        target = -1;
        for (int i = 0; i < m_model.count(); ++i) {
            const auto& entry = m_model.at(i);
            if (entry.kind == GridEntryKind::Empty ||
                (entry.titleId == 0 &&
                 entry.kind != GridEntryKind::WidgetContinuation)) {
                target = i;
                break;
            }
        }
        if (target < 0)
            return false;
        m_editTargetIndex = target;
    }

    // Multi-cell folders: drop on any spanned cell, not only the top-left.
    const int folderAnchor = resolveEditFolderDropAnchor(target);
    const AppEntry targetEntry = m_model.at(folderAnchor >= 0 ? folderAnchor : target);
    // Games dropped on a folder open it for slot pick. Folders dropped on a
    // folder fall through to commitEditModePlacement and swap like any tile.
    // (In a group it only changes places: what a folder has is of the whole HOME.)
    if (m_openFolderId == 0 && !shownGroup() && targetEntry.isFolder()
        && m_editHeldTitleId != 0
        && !isFolderTitleId(m_editHeldTitleId)
        && !switchu::widgets::isWidgetTitleId(m_editHeldTitleId)) {
        // Drop the root-grid index before the folder model loads. Leaving it
        // intact made page-2+ folders keep an out-of-range target, which pinned
        // the edit ghost at (0,0) and blocked further movement (#95).
        m_editTargetIndex = -1;
        // Open the folder and keep Move mode — placement is chosen inside
        // (same as hover-open). Auto-placing at slot 0 was a regression.
        detachEditSourceIcon();
        unbindEditActions();
        requestOpenFolder(targetEntry.folderId);
        return true;
    }

    if (m_openFolderId != 0 && !isFolderTitleId(m_editHeldTitleId)
        && !switchu::widgets::isWidgetTitleId(m_editHeldTitleId)
        && m_editHeldTitleId != 0) {
        // Folder order lives in folders.json, not the HOME layoutSlots swap.
        // Same-folder drops swap; inbound drops place without insert-shifting.
        const std::uint32_t targetFolderId = m_openFolderId;
        // Same rules as HOME, with the sizes shown here. Without room for them
        // the store swaps, and the tiles shrink to fit.
        std::vector<std::uint64_t> slots;
        std::vector<std::pair<int, int>> moves;
        const auto [folderColumns, folderRows] = folderGridDimensions(targetFolderId);
        const auto* folder = m_folderStore.find(targetFolderId);
        bool planned = folder && m_appLayoutMode == AppLayoutMode::Grid
            && m_grid->columns() == folderColumns && m_grid->rowsPerPage() == folderRows;
        if (planned) {
            slots = folder->titleIds;
            slots.resize(std::max(slots.size(), static_cast<std::size_t>(m_model.count())), 0);
            planned = switchu::widgets::placeTile(
                slots, folderColumns, folderRows,
                [this](std::uint64_t id) {
                    if (const int index = findTitleIndex(id); index >= 0)
                        return switchu::widgets::WidgetSize{m_model.at(index).widgetColumns,
                                                            m_model.at(index).widgetRows};
                    return id == m_editHeldTitleId && m_editGhostIcon
                        ? switchu::widgets::WidgetSize{m_editGhostIcon->gridSpanColumns(),
                                                       m_editGhostIcon->gridSpanRows()}
                        : switchu::widgets::WidgetSize{1, 1};
                },
                m_editHeldTitleId, target, moves) >= 0;
        }
        if (!m_folderStore.placeTitle(targetFolderId, m_editHeldTitleId,
                                      static_cast<std::size_t>(target)))
            return false;
        if (planned) {
            while (!slots.empty() && slots.back() == 0)
                slots.pop_back();
            m_folderStore.find(targetFolderId)->titleIds = std::move(slots);
        } else {
            moves.clear();
        }
        if (!saveFoldersOrReport("place_in_folder"))
            return false;
        refreshFolderPeekComposite(targetFolderId);

        if (m_editOriginFolderId == 0) {
            // By id: in the one-row view the tile's index is not its slot.
            auto& slots = mutableLayoutSlots();
            std::replace(slots.begin(), slots.end(), m_editHeldTitleId, std::uint64_t{0});
            m_layoutDirty = true;
        }
        const std::uint64_t titleId = m_editHeldTitleId;
        exitEditMode();
        applyDisplayModel(buildOpenFolderModel(targetFolderId), titleId, false);
        for (const auto& [previous, current] : moves)
            m_grid->animateDisplacedTile(previous, current);
        m_audio.playSfx(Sfx::ConfirmPositive);
        return true;
    }

    // Dropping a game carried out of a folder back onto HOME takes it out of
    // the folder. In the grid its whole tile has to find room on the page; any
    // place in the single row will do.
    const bool dropAtRootRow = m_appLayoutMode == AppLayoutMode::DynamicLine;
    if (m_openFolderId == 0 && m_editOriginFolderId != 0 &&
        m_editHeldTitleId < kFolderTitleIdPrefix) {
        std::vector<std::uint64_t> slots;
        std::vector<std::pair<int, int>> moves;
        if (!dropAtRootRow) {
            slots = mutableLayoutSlots();
            if (switchu::widgets::placeTile(
                    slots, activeGridColumns(), activeGridRows(),
                    [this](std::uint64_t id) {
                return layoutSlotSpan(id, activeGridColumns(), activeGridRows());
            },
                    m_editHeldTitleId, target, moves) < 0)
                return false;
        }
        if (!m_folderStore.removeTitle(m_editOriginFolderId, m_editHeldTitleId) ||
            !saveFoldersOrReport("move_out_of_folder"))
            return false;
        refreshFolderPeekComposite(m_editOriginFolderId);
        const std::uint64_t titleId = m_editHeldTitleId;
        if (dropAtRootRow) {
            // Before the tile it was dropped on. Its place in the grid comes
            // from buildRootFolderModel()'s first-free-slot pass.
            std::erase(m_rowOrder, titleId);
            m_rowOrder.insert(std::find(m_rowOrder.begin(), m_rowOrder.end(),
                                        targetEntry.titleId), titleId);
        } else {
            mutableLayoutSlots() = std::move(slots);
        }
        m_layoutDirty = true;
        exitEditMode();
        applyDisplayModel(buildRootFolderModel(), titleId, false);
        for (const auto& [previous, current] : moves)
            m_grid->animateDisplacedTile(previous, current);
        m_audio.playSfx(Sfx::ConfirmPositive);
        return true;
    }

    if (m_editSourceIndex < 0)
        return false;
    if (!commitEditModePlacement())
        return false;
    exitEditMode();
    m_audio.playSfx(Sfx::ConfirmPositive);
    return true;
}

bool WiiUMenuApp::moveFocusedIcon(nxui::FocusDirection dir) {
    if (!m_editMode || !m_grid)
        return false;

    const int from = m_editTargetIndex;
    if (from < 0 || from >= m_model.count())
        return false;

    if (m_grid->isDynamicLine()) {
        int target = from;
        if (dir == nxui::FocusDirection::LEFT)
            --target;
        else if (dir == nxui::FocusDirection::RIGHT)
            ++target;
        else
            return false;
        if (target < 0 || target >= m_model.count() ||
            !m_grid->focusGlobalIndex(target))
            return false;
        m_editTargetIndex = target;
        if (auto* focused = m_grid->focusManager().current())
            focusManager().setFocus(focused);
        m_editGhostTargetRect = m_grid->gridSpanRect(target, 1, 1);
        updateCursor();
        return true;
    }

    const int cols = std::max(1, m_grid->columns());
    const int rows = std::max(1, m_grid->rowsPerPage());
    const int perPage = std::max(1, m_grid->iconsPerPage());
    const int totalPages = std::max(1, m_grid->totalPages());

    const int page = from / perPage;
    const int local = from % perPage;
    const int col = local % cols;
    const int row = local / cols;
    const int spanColumns = m_editGhostIcon
        ? std::max(1, m_editGhostIcon->gridSpanColumns()) : 1;
    const int spanRows = m_editGhostIcon
        ? std::max(1, m_editGhostIcon->gridSpanRows()) : 1;

    int target = from;
    switch (dir) {
        case nxui::FocusDirection::LEFT:
            if (col > 0)
                target = from - 1;
            else if (page > 0)
                // A wide tile cannot be anchored in the last column: land on the
                // rightmost column where its whole footprint still fits.
                target = (page - 1) * perPage + row * cols +
                         std::max(0, cols - spanColumns);
            else
                return false;
            break;
        case nxui::FocusDirection::RIGHT:
            if (col + spanColumns < cols)
                target = from + 1;
            else if (page + 1 < totalPages)
                target = (page + 1) * perPage + row * cols;
            else
                return false;
            break;
        case nxui::FocusDirection::UP:
            if (row > 0)
                target = from - cols;
            else
                return false;
            break;
        case nxui::FocusDirection::DOWN:
            if (row + spanRows < rows)
                target = from + cols;
            else
                return false;
            break;
    }

    if (target < 0 || target >= m_model.count() || target == from)
        return false;

    m_editTargetIndex = target;
    const int targetPage = target / perPage;
    if (targetPage != m_grid->currentPage()) {
        m_grid->startPageTransition(targetPage);
        m_iconStreamer.onPageChanged(targetPage, perPage,
                                     app().gpu(), app().renderer(),
                                     m_grid->allIcons());
    }
    // Focus the underlying selectable item when possible, but the edit anchor
    // remains valid even over an invisible continuation cell.
    if (m_grid->focusGlobalIndex(target)) {
        if (auto* focused = m_grid->focusManager().current())
            focusManager().setFocus(focused);
    } else if (const int folderAnchor = resolveEditFolderDropAnchor(target);
               folderAnchor >= 0 && m_grid->focusGlobalIndex(folderAnchor)) {
        if (auto* focused = m_grid->focusManager().current())
            focusManager().setFocus(focused);
    }
    m_editGhostTargetRect = m_editGhostIcon
        ? m_grid->gridSpanRect(m_editTargetIndex, *m_editGhostIcon)
        : m_grid->gridSpanRect(m_editTargetIndex, 1, 1);
    updateCursor();
    return true;
}

void WiiUMenuApp::wireFocusCallback() {
    focusManager().onFocusChanged([this](nxui::Widget*, nxui::Widget* cur) {
        updateCursor();
        if (m_pageMoveMode)
            return;
        announceFocusedWidget(cur);

        // Moving a page: the page strip sits where the title would, and the
        // title is the focused game's, not the page's.
        if (m_pageMoveMode) {
            m_titlePill->hideAnimated();
            return;
        }

        if ((m_contextMenu && m_contextMenu->isActive()) ||
            (m_dialog && m_dialog->isActive()) ||
            (m_themeShop && m_themeShop->isActive()) ||
            (m_settings && m_settings->isActive()) ||
            (m_steamGridDbPicker && m_steamGridDbPicker->isActive()) ||
            (m_userSelect && m_userSelect->isActive()))
            return;

        bool suppressSfx = m_suppressNextNavigateSfx;
        m_suppressNextNavigateSfx = false;
        if (!suppressSfx)
            m_audio.playSfx(Sfx::Navigate);

        if (cur && cur->tag() == "glossy_icon") {
            m_grid->focusManager().setFocus(cur);
            auto* icon = static_cast<GlossyIcon*>(cur);
            if (m_appLayoutMode == AppLayoutMode::DynamicLine) {
                const int focusedIndex = m_grid->focusedGlobalIndex();
                if (focusedIndex >= 0) {
                    m_iconStreamer.onPageChanged(focusedIndex, 1,
                                                 app().gpu(), app().renderer(),
                                                 m_grid->allIcons());
                    // Blank albums: fill peeks as soon as the user lands on a
                    // folder (focus first; ±1 once soft-land gates are open).
                    if (preferSingleRowPosters()
                        && focusedIndex < m_model.count()
                        && m_model.at(focusedIndex).isFolder()) {
                        m_lastFolderPeekWarmFocus = focusedIndex;
                        warmFolderPeeksAroundFocus(1);
                    }
                }
            }
            // While carrying a title, never flash the hovered tile's hero —
            // pin the held title before any showTitle(hover) path.
            if (m_steamGridDbBackdrop) {
                if (m_editMode && m_editHeldTitleId != 0
                    && m_editHeldTitleId < kFolderTitleIdPrefix
                    && !switchu::widgets::isWidgetTitleId(m_editHeldTitleId)) {
                    m_steamGridDbBackdrop->showTitle(m_editHeldTitleId);
                } else if (icon->titleId() != 0
                           && icon->titleId() < kFolderTitleIdPrefix) {
                    m_steamGridDbBackdrop->showTitle(icon->titleId());
                }
            }
            auto& i18n = nxui::I18n::instance();
            if (m_editMode) {
                bindEditActions(icon);
                if (m_editGhostIcon)
                    m_editGhostTargetRect = m_grid->gridSpanRect(m_editTargetIndex, *m_editGhostIcon);
                else
                    m_editGhostTargetRect = icon->focusRect();
                if (!m_editHeldTitle.empty())
                    m_titlePill->setText(i18n.tr("game.move_prefix", "Move: ") + m_editHeldTitle);
                else if (icon->titleId() != 0)
                    m_titlePill->setText(i18n.tr("game.move_prefix", "Move: ") + icon->title());
                else
                    m_titlePill->setText(i18n.tr("game.move", "Move"));
                m_titlePill->setVisible(true);
                return;
            }
            if (icon->titleId() == 0) {
                m_titlePill->hideAnimated();
                return;
            }
#ifdef SWITCHU_MENU
            if (m_launcher.isAppSuspended(icon->titleId())) {
                m_titlePill->setText(icon->title());
            } else
#endif
            m_titlePill->setText(icon->title());
            m_titlePill->setVisible(true);
        } else if (cur) {
            if (m_editMode)
                exitEditMode();
            for (auto& btn : m_sidebar.leftButtons()) {
                if (btn.get() == cur) { m_titlePill->setText(btn->label()); m_titlePill->setVisible(true); return; }
            }
            for (auto& btn : m_sidebar.rightButtons()) {
                if (btn.get() == cur) { m_titlePill->setText(btn->label()); m_titlePill->setVisible(true); return; }
            }
            if (m_profileLock && m_profileLock.get() == cur) {
                m_titlePill->setText(m_profileLock->statusText());
                m_titlePill->setVisible(true);
                return;
            }
            if (m_musicChip && m_musicChip.get() == cur) {
                m_titlePill->setText(m_musicChip->statusText());
                m_titlePill->setVisible(true);
                return;
            }
            if (m_layoutFlip && m_layoutFlip.get() == cur) {
                m_titlePill->setText(nxui::I18n::instance().tr(
                    "hint.switch_layout", "Switch view"));
                m_titlePill->setVisible(true);
                return;
            }
            if (m_orientationBtn && m_orientationBtn.get() == cur) {
                m_titlePill->setText(nxui::I18n::instance().tr(
                    "hint.switch_orientation", "Switch orientation"));
                m_titlePill->setVisible(true);
                return;
            }
            if (m_battery && m_battery.get() == cur) {
                m_titlePill->setText(nxui::I18n::instance().tr(
                    "quick_settings.title", "Quick Settings"));
                m_titlePill->setVisible(true);
                return;
            }
            if (m_network && m_network.get() == cur) {
                m_titlePill->setText(nxui::I18n::instance().tr(
                    "settings.tabs.internet", "Internet"));
                m_titlePill->setVisible(true);
                return;
            }
            m_titlePill->hideAnimated();
        } else {
            m_titlePill->hideAnimated();
        }
    });
    updateCursor();
    if (auto* cur = focusManager().current()) {
        if (cur->tag() == "glossy_icon") {
            auto* icon = static_cast<GlossyIcon*>(cur);
            if (icon->titleId() != 0)
                m_titlePill->setText(icon->title());
        }
    }
}

bool WiiUMenuApp::isCurrentFocusableWidget(nxui::Widget* w) const {
    if (!w) return false;
    if (m_steamGridDbPicker && m_steamGridDbPicker.get() == w) return w->isFocusable();
    if (m_textEntry && m_textEntry.get() == w) return w->isFocusable();
    if (m_quickSettings && m_quickSettings.get() == w) return w->isFocusable();
    if (m_widgetEdit && m_widgetEdit.get() == w) return w->isFocusable();
    if (m_gameOptions && m_gameOptions.get() == w) return w->isFocusable();
    if (m_folderOptions && m_folderOptions.get() == w) return w->isFocusable();
    if (m_themeShop && m_themeShop.get() == w) return w->isFocusable();
    if (m_settings && m_settings.get() == w) return w->isFocusable();
    for (const auto& btn : m_sidebar.leftButtons())
        if (btn.get() == w) return w->isFocusable();
    for (const auto& btn : m_sidebar.rightButtons())
        if (btn.get() == w) return w->isFocusable();
    if (m_profileLock && m_profileLock.get() == w) return w->isFocusable();
    if (m_layoutFlip && m_layoutFlip.get() == w) return w->isFocusable();
    if (m_musicChip && m_musicChip.get() == w) return w->isVisible() && w->isFocusable();
    if (m_orientationBtn && m_orientationBtn.get() == w) return w->isFocusable();
    if (m_battery && m_battery.get() == w) return w->isFocusable();
    if (m_network && m_network.get() == w) return w->isVisible() && w->isFocusable();
    if (m_grid)
        for (const auto& icon : m_grid->allIcons())
            if (icon.get() == w) return w->isFocusable();
    return false;
}

int WiiUMenuApp::findTitleIndex(uint64_t titleId) const {
    if (titleId == 0)
        return -1;
    for (int i = 0; i < m_model.count(); ++i) {
        if (m_model.at(i).titleId == titleId)
            return i;
    }
    return -1;
}

bool WiiUMenuApp::focusTitle(uint64_t titleId, bool instantFocus) {
    if (!m_grid)
        return false;

    int idx = findTitleIndex(titleId);
    if (idx < 0 && titleId != 0) {
        const std::uint32_t folderId = m_folderStore.folderForTitle(titleId);
        if (folderId == 0 || folderId == m_openFolderId)
            return false;
        if (m_openFolderId == 0 && shownGroup() && findTitleIndex(folderTitleId(folderId)) < 0)
            return false; // neither is in this group
        requestOpenFolder(folderId, titleId);
        idx = findTitleIndex(folderTitleId(folderId));
        if (idx < 0)
            return true;
    }

    int oldPage = m_grid->currentPage();
    if (!m_grid->focusGlobalIndex(idx, instantFocus))
        return false;

    if (m_grid->currentPage() != oldPage || titleId != 0) {
        // iconsPerPage() stays cols×rows even in single-row — use pageSize=1
        // so we only warm the focused tile ± neighbours, not a whole grid page.
        int page = m_grid->currentPage();
        int pageSize = std::max(1, m_grid->iconsPerPage());
        if (m_appLayoutMode == AppLayoutMode::DynamicLine) {
            page = std::max(0, m_grid->focusedGlobalIndex());
            pageSize = 1;
        }
        m_iconStreamer.onPageChanged(page, pageSize, app().gpu(), app().renderer(),
                                     m_grid->allIcons());
    }

    if (auto* cur = m_grid->focusManager().current())
        focusManager().setFocus(cur);
    updateCursor();
    return true;
}

void WiiUMenuApp::markSuspendedIcon(uint64_t titleId) {
    setSuspendedIconVisuals(titleId);
    if (titleId != 0)
        focusTitle(titleId);

    if (auto* cur = m_grid ? m_grid->focusManager().current() : nullptr) {
        auto* icon = static_cast<GlossyIcon*>(cur);
        m_titlePill->setText(icon->title());
    }
}

void WiiUMenuApp::closeActiveOverlays(bool closeFolders) {
    // Transfer input ownership before starting any exit animation. An overlay
    // that is still visually fading out must never win focusRoot().
    m_navigator.resetToHome();
    if (m_editMode)
        exitEditMode();
    finishPageMove(true); // HOME: the page stays where it was carried
    finishSidebarMove(true); // and a panel button where it was carried
    m_packEditId.clear(); // so its close doesn't reopen the editor's list
    m_packEditSlot.clear();
    if (m_iconPicker && m_iconPicker->isActive())
        m_iconPicker->hide();
    if (m_social && m_social->isActive())
        m_social->hide();
    if (m_achievements && m_achievements->isActive())
        m_achievements->hide();
    if (m_userSelect && m_userSelect->isActive())
        m_userSelect->hide();
    m_lookBack.reset();
    if (m_contextMenu && m_contextMenu->isActive())
        m_contextMenu->hide();
    if (m_dialog && m_dialog->isActive())
        m_dialog->hide();
    if (m_quickSettings && m_quickSettings->isActive())
        m_quickSettings->hide();
    if (m_textEntry && m_textEntry->isActive())
        m_textEntry->hide(false);
    if (m_settings && m_settings->isActive())
        m_settings->hide();
    if (m_themeShop && m_themeShop->isActive())
        m_themeShop->hide();
    if (m_gameOptions && m_gameOptions->isActive())
        m_gameOptions->hide();
    if (m_folderOptions && m_folderOptions->isActive())
        m_folderOptions->hide();
    if (m_widgetEdit && m_widgetEdit->isActive())
        m_widgetEdit->hide();
    if (m_controllerTest && m_controllerTest->isActive())
        m_controllerTest->hide();
    if (m_profileCarousel && m_profileCarousel->isActive())
        m_profileCarousel->hide();
    if (m_steamGridDbPicker && m_steamGridDbPicker->isActive())
        m_steamGridDbPicker->hide();
    if (m_heroCustomize && m_heroCustomize->isActive())
        m_heroCustomize->hide();
    // Returning from a suspended title must keep the open folder — closing then
    // focusTitle(game) reopens it and re-captures a dimmed frosted backdrop.
    if (closeFolders && m_openFolderId != 0)
        closeFolder();
}

// On HOME it leans the focused game; moving a tile, a page or a button it
// steps like the left one, and so it does over any window.
bool WiiUMenuApp::rightStickNavigates() {
    return m_navigator.route() != switchu::navigation::Route::Home
        || focusRoot() != &rootBox() || m_editMode || m_pageMoveMode || m_sidebarMoving;
}

bool WiiUMenuApp::allowDpadFocusNavigation(nxui::Button button) {
    // Stick browsing and overlay focus roots keep framework steps. Widget
    // D-pad actions (edit-mode move, chrome) still fire before this gate.
    if (m_navigator.route() != switchu::navigation::Route::Home ||
        focusRoot() != &rootBox())
        return true;

    HomeChordShortcut which = HomeChordShortcut::Count;
    switch (button) {
        case nxui::Button::DLeft:  which = HomeChordShortcut::NavLeft; break;
        case nxui::Button::DRight: which = HomeChordShortcut::NavRight; break;
        case nxui::Button::DUp:    which = HomeChordShortcut::NavUp; break;
        case nxui::Button::DDown:  which = HomeChordShortcut::NavDown; break;
        default: return true;
    }

    const auto& input = app().input();
    const auto idx = static_cast<std::size_t>(which);

    // Ultrahand-style L+R (+ face) + D-pad: swallow spatial steps.
    if (homeChordHasOverlayModifiers(input)) {
        m_pendingHomeChordSec[idx] = -1.f;
        return false;
    }

    // Same grace as other HOME shortcuts: arm on press, fire after settle.
    if (input.isDown(button)) {
        armHomeChordShortcut(which);
        return false;
    }
    if (m_pendingHomeChordSec[idx] >= 0.f)
        return false;

    // Held after grace already stepped — allow Application repeat.
    return true;
}

nxui::Widget* WiiUMenuApp::focusRoot() {
    if (m_lockScreenActive || m_lockGameBackdrop) return nullptr;
    if (m_leaveCaptureDeferred) return nullptr;
    if (m_leaveCapturePending) return nullptr;
    if (m_nativeLeaveT >= 0.f) return nullptr;
    if (leaveSplashActive()) return nullptr;
    if (m_launchAnim && m_launchAnim->isPlaying()) return nullptr;
    if (m_folderCaptureRequested || m_folderClosing) return nullptr;
    if (m_progressDialog && m_progressDialog->isActive()) return m_progressDialog.get();
    if (m_textEntry && m_textEntry->isActive()) return m_textEntry.get();
    if (m_dialog && m_dialog->isActive()) return m_dialog.get();
    if (m_contextMenu && m_contextMenu->isActive()) return m_contextMenu.get();
    if (m_pageMoveMode && m_pageMoveKeys) return m_pageMoveKeys.get();
    if (m_sidebarMoving && m_sidebarMoveKeys) return m_sidebarMoveKeys.get();
    if (m_quickSettings && m_quickSettings->isActive()) return m_quickSettings.get();
    if (m_userSelect && m_userSelect->isActive()) return m_userSelect.get();
    if (m_heroCustomize && m_heroCustomize->isActive())
        return m_heroCustomize.get();
    if (m_steamGridDbPicker && m_steamGridDbPicker->isActive())
        return m_steamGridDbPicker.get();
    // Over the Theme Shop (its quick icon editor) as well as on HOME.
    if (m_iconPicker && m_iconPicker->isOpen())
        return m_iconPicker.get();
    switch (m_navigator.route()) {
        case switchu::navigation::Route::Settings:
            return m_settings ? m_settings.get() : &rootBox();
        case switchu::navigation::Route::ThemeShop:
            return m_themeShop ? m_themeShop.get() : &rootBox();
        case switchu::navigation::Route::GameOptions:
            return m_gameOptions ? m_gameOptions.get() : &rootBox();
        case switchu::navigation::Route::FolderOptions:
            return m_folderOptions ? m_folderOptions.get() : &rootBox();
        case switchu::navigation::Route::WidgetEdit:
            return m_widgetEdit ? m_widgetEdit.get() : &rootBox();
        case switchu::navigation::Route::ControllerTest:
            return m_controllerTest ? m_controllerTest.get() : &rootBox();
        case switchu::navigation::Route::ProfileSelect:
            return m_profileCarousel ? m_profileCarousel.get() : &rootBox();
        case switchu::navigation::Route::AutoTheme:
            return m_autoThemeScreen ? m_autoThemeScreen.get() : &rootBox();
        case switchu::navigation::Route::Achievements:
            return m_achievements ? m_achievements.get() : &rootBox();
        case switchu::navigation::Route::Social:
            return m_social ? m_social.get() : &rootBox();
        case switchu::navigation::Route::IconPicker:
            return m_iconPicker ? m_iconPicker.get() : &rootBox();
        case switchu::navigation::Route::Home:
            break;
    }
    return &rootBox();
}

void WiiUMenuApp::toggleAccessibilitySpeech() {
    auto& i18n = nxui::I18n::instance();
    const bool enabled = !m_config.accessibilityEnabled;
    m_config.accessibilityEnabled = enabled;
    if (m_settings)
        m_settings->setAccessibilityEnabledState(enabled);
    if (m_themeShop)
        m_themeShop->setAccessibilityVoiceEnabled(enabled);
    if (m_gameOptions)
        m_gameOptions->setAccessibilityVoiceEnabled(enabled);
    if (m_folderOptions)
        m_folderOptions->setAccessibilityVoiceEnabled(enabled);
    if (m_widgetEdit)
        m_widgetEdit->setAccessibilityVoiceEnabled(enabled);

    if (enabled) {
        m_audio.playSfx(Sfx::ThemeToggle);
        m_accessibility.setEnabled(true);
        m_accessibility.announce(i18n.tr("accessibility.speech.enabled",
                                         "Voice guidance enabled."), true, true);
    } else {
        m_accessibility.announceAndDisable(i18n.tr("accessibility.speech.disabled",
                                                   "Voice guidance disabled."));
    }
    queueConfigSave();
}

bool WiiUMenuApp::handleAccessibilityToggleCombo() {
    if (m_navigator.route() == switchu::navigation::Route::ControllerTest)
        return false;
    auto& input = app().input();
    // isDown() is true only on the frame a button is pressed, so requiring
    // both would demand a same-frame press. Accept both held with one fresh press.
    if (!input.isHeld(nxui::Button::Plus) || !input.isHeld(nxui::Button::Minus))
        return false;
    if (m_accessibilityToggleComboHeld)
        return true;
    if (!input.isDown(nxui::Button::Plus) && !input.isDown(nxui::Button::Minus))
        return false;
    m_accessibilityToggleComboHeld = true;
    m_plusExitPending = false;
    m_plusExitPendingTimer = 0.f;
    toggleAccessibilitySpeech();
    return true;
}

void WiiUMenuApp::tryActivateFocusedHomeIcon() {
    if (m_editPlacementConsumedA) {
        m_editPlacementConsumedA = false;
        return;
    }
    if (m_editMode || m_navigator.route() != switchu::navigation::Route::Home ||
        focusRoot() != &rootBox())
        return;
    auto* cur = focusManager().current();
    if (!cur || cur->tag() != "glossy_icon")
        return;
    const auto& input = app().input();
    if (input.isHeld(nxui::Button::R) || input.isDown(nxui::Button::R))
        DebugLog::log("[launch] title override (R held)");
    cur->activate();
}

void WiiUMenuApp::armHomeChordShortcut(HomeChordShortcut which) {
    const auto idx = static_cast<std::size_t>(which);
    if (idx >= static_cast<std::size_t>(HomeChordShortcut::Count))
        return;

    nxui::Button self = nxui::Button::L;
    switch (which) {
        case HomeChordShortcut::QuickSettings: self = nxui::Button::L; break;
        case HomeChordShortcut::QuickLook:     self = nxui::Button::R; break;
        case HomeChordShortcut::EditMove:      self = nxui::Button::Y; break;
        case HomeChordShortcut::Activate:      self = nxui::Button::A; break;
        case HomeChordShortcut::PagePrev:      self = nxui::Button::ZL; break;
        case HomeChordShortcut::PageNext:      self = nxui::Button::ZR; break;
        case HomeChordShortcut::Properties:    self = nxui::Button::X; break;
        case HomeChordShortcut::ChangeView:    self = nxui::Button::Minus; break;
        case HomeChordShortcut::Orientation:   self = nxui::Button::LStick; break;
        case HomeChordShortcut::NavLeft:       self = nxui::Button::DLeft; break;
        case HomeChordShortcut::NavRight:      self = nxui::Button::DRight; break;
        case HomeChordShortcut::NavUp:         self = nxui::Button::DUp; break;
        case HomeChordShortcut::NavDown:       self = nxui::Button::DDown; break;
        case HomeChordShortcut::Count:         return;
    }

    const auto& input = app().input();
    // D-pad nav only treats face/shoulder as chord companions so diagonals
    // (two D-pad buttons) still settle into a focus step.
    // Atmosphere title override is R held + A — do not treat R as an overlay
    // companion for Activate, and launch immediately while R is still down.
    const bool overlayNav =
        which == HomeChordShortcut::NavLeft || which == HomeChordShortcut::NavRight ||
        which == HomeChordShortcut::NavUp || which == HomeChordShortcut::NavDown;
    const bool chordBlocked = overlayNav
            ? homeChordHasOverlayModifiers(input)
            : (which == HomeChordShortcut::Activate
                   ? homeChordHasCompanions(input, self, nxui::Button::R)
                   : homeChordHasCompanions(input, self));
    if (chordBlocked) {
        if (overlayNav)
            m_pendingHomeChordSec[idx] = -1.f;
        else
            cancelHomeChordShortcuts();
        return;
    }
    if (which == HomeChordShortcut::Activate &&
        (input.isHeld(nxui::Button::R) || input.isDown(nxui::Button::R))) {
        tryActivateFocusedHomeIcon();
        return;
    }
    m_pendingHomeChordSec[idx] = 0.f;
}

void WiiUMenuApp::cancelHomeChordShortcuts() {
    for (float& pending : m_pendingHomeChordSec)
        pending = -1.f;
}

void WiiUMenuApp::openFocusedSelectionProperties() {
#ifdef SWITCHU_MENU
    if (m_navigator.route() != switchu::navigation::Route::Home ||
        m_editMode || m_pageMoveMode || m_sidebarMoving ||
        menuOverHome() ||
        (m_dialog && m_dialog->isActive()) ||
        (m_quickSettings && m_quickSettings->isActive()) ||
        (m_textEntry && m_textEntry->isActive()) ||
        (m_settings && m_settings->isActive()) ||
        (m_themeShop && m_themeShop->isActive()) ||
        (m_gameOptions && m_gameOptions->isActive()) ||
        (m_folderOptions && m_folderOptions->isActive()) ||
        (m_widgetEdit && m_widgetEdit->isActive()) ||
        (m_controllerTest && m_controllerTest->isActive()) ||
        (m_profileCarousel && m_profileCarousel->isActive()) ||
        (m_userSelect && m_userSelect->isActive()))
        return;

    auto* current = focusManager().current();
    if (m_sidebar.isPanelButton(current)) {
        showSidebarMenu(static_cast<AppletButton*>(current));
        return;
    }
    if (!current || current->tag() != "glossy_icon" || !m_grid)
        return;

    auto* icon = static_cast<GlossyIcon*>(current);
    const auto& icons = m_grid->allIcons();
    const auto found = std::find_if(
        icons.begin(), icons.end(),
        [icon](const auto& candidate) { return candidate.get() == icon; });
    const int index = found == icons.end()
        ? -1 : static_cast<int>(std::distance(icons.begin(), found));
    if (index < 0 || index >= m_model.count())
        return;

    DebugLog::log("[options] index=%d kind=%u title=0x%016lX",
                  index, static_cast<unsigned>(m_model.at(index).kind),
                  static_cast<unsigned long>(m_model.at(index).titleId));
    // titleId=0 is the canonical empty-slot marker. Keep this
    // defensive check even if a stale loader entry carries the
    // wrong kind so X can never route an empty slot as a game.
    if (m_model.at(index).titleId == 0 ||
        m_model.at(index).kind == GridEntryKind::Empty)
        return;
    if (m_model.at(index).isFolder())
        showFolderContextMenu(m_model.at(index).folderId);
    else if (m_model.at(index).isWidget())
        showWidgetOptionsMenu(m_model.at(index).widgetId, icon->focusRect());
    else if (m_model.at(index).isApplication()) {
        if (m_giftStore.isGifted(icon->titleId()))
            showGiftOptionsDialog(icon);
        else if (const auto titleId = icon->titleId(); m_launcher.isAppSuspended(titleId))
            // Open right now: closing it comes first, its settings one button away.
            confirmCloseSoftware(icon->title(), icon, [this, titleId]() {
                // The grid may have been rebuilt while the dialog was up.
                for (const auto& live : m_grid->allIcons())
                    if (live->titleId() == titleId) {
                        showGameContextMenu(live.get());
                        m_dialogReturnFocus = m_gameOptions.get();
                        break;
                    }
            });
        else
            showGameContextMenu(icon);
    }
#endif
}

bool WiiUMenuApp::ownShellsShown() const {
    return m_appLayoutMode == AppLayoutMode::DynamicLine ? m_config.rowShape == RowShape::Mixed : cartridgeGrid();
}

int WiiUMenuApp::quickLookIndex() {
    if (m_navigator.route() != switchu::navigation::Route::Home || focusRoot() != &rootBox() || m_editMode
        || m_pageMoveMode || m_sidebarMoving)
        return -1;
    auto* current = focusManager().current();
    if (!current || current->tag() != "glossy_icon") return -1;
    const auto& icon = *static_cast<GlossyIcon*>(current);
    const int index = icon.titleId() != 0 ? findTitleIndex(icon.titleId()) : -1;
    if (index < 0) return -1;
    const auto& entry = m_model.at(index);
    // (the theme gives the colours, if it does)
    if (entry.isApplication()) return ownShellsShown() && !icon.isGifted() ? index : -1;
    if (entry.isFolder()) return index;
    if (!entry.isWidget()) return -1;
    const auto* widget = m_widgetStore.find(entry.widgetId);
    return widget && (!WidgetEditScreen::stylesOf(*widget, true).empty()
                      || (!switchu::tones::s_on && !WidgetEditScreen::borderChoices(*widget).empty())) ? index : -1;
}

int WiiUMenuApp::coverColorOf(std::uint64_t titleId) const {
    for (const auto& icon : m_grid->allIcons())
        if (icon && icon->titleId() == titleId) return icon->coverColor();
    return -1;
}

// In the middle of an area, with the art that shell takes (sizePreviewArt).
void WiiUMenuApp::drawGameShell(nxui::Renderer& ren, const nxui::Rect& area, std::uint64_t titleId,
                                AppConfig::GameShell shell, float turn, float opacity) {
    using Screen = GameOptionsScreen;
    const RowShape art = artShapeOf(shell.shell);
    const auto wide = art == RowShape::Wide ? Screen::faceOf(titleId, art) : Screen::ArtworkKind::None;
    const nxui::Texture* cover = art == RowShape::Tall && SteamGridDbManager::hasPoster(titleId)
            ? sizePreviewArt(titleId, Screen::ArtworkKind::Poster)
        : wide != Screen::ArtworkKind::None ? sizePreviewArt(titleId, wide) : nullptr;
    if (!cover) cover = sizePreviewArt(titleId, Screen::faceOf(titleId, RowShape::Square));
    settings::shells::drawShell(ren, settings::shells::shellIn(area, shell.shell), turn, shell.shell,
                                gameShellColor(titleId, shell.shell, shell.color, coverColorOf(titleId)),
                                m_theme.textSecondary.withAlpha(0.4f * opacity), cover, opacity, turn != 0.f ? 1.f : 0.f);
}

ColorPalette::Request WiiUMenuApp::gameLook(std::uint64_t titleId) {
    namespace shells = settings::shells;
    auto& i18n = nxui::I18n::instance();
    const auto now = gameShell(titleId);
    ColorPalette::Request ask;
    ask.title = i18n.tr("palette.game_look", "Look of the game");
    ask.first = shells::shellColorChoices(true);
    ask.value = now.color;
    ColorPalette::Look look;
    look.name = i18n.tr("hint.shell_shape", "Shape");
    for (const RowShape shell : shells::listed(kFirstShell, kRowShapes, now.shell))
        look.shapes.emplace_back(static_cast<int>(shell), i18n.tr(rowShapeName(shell).key, rowShapeName(shell).name));
    for (const auto family : kShapeFamilies) {
        auto& versions = look.versions.emplace_back();
        for (const RowShape version : family) versions.emplace_back(static_cast<int>(version), shells::versionName(version));
    }
    look.shape = static_cast<int>(now.shell);
    look.colored = [](int) { return !switchu::tones::s_on; };
    look.draw = [this, titleId](nxui::Renderer& ren, const nxui::Rect& area, int shape, int color, float opacity) {
        drawGameShell(ren, area, titleId, {static_cast<RowShape>(shape), color}, 0.f, opacity);
    };
    look.changeArt = [this, titleId](int shape, int color) {
        using Kind = GameOptionsScreen::ArtworkKind;
        const RowShape art = artShapeOf(static_cast<RowShape>(shape));
        m_lookBack = LookBack{titleId, shape, color, static_cast<int>(gameShell(titleId).shell)};
        openSteamGridDbPicker(titleId, art == RowShape::Tall ? Kind::Poster : art == RowShape::Wide ? Kind::PosterWide
            : GameOptionsScreen::faceOf(titleId, art) == Kind::Icon ? Kind::Icon : Kind::SquareCover);
    };
    look.applyAll = [this, titleId](int shape, int color) {
        m_lookBack = LookBack{titleId, shape, color, static_cast<int>(gameShell(titleId).shell)};
        askWhichGetLook();
    };
    ask.look = std::move(look);
    ask.colorOf = [this, titleId](int color) {
        return gameShellColor(titleId, static_cast<RowShape>(m_contextMenu->palette().shape()), color, coverColorOf(titleId));
    };
    ask.preview = [this, titleId](nxui::Renderer& ren, const nxui::Rect& area, const nxui::Theme&, float opacity) {
        const auto& now = m_contextMenu->palette();
        const float turn = m_config.batterySaver ? -0.30f : switchu::widgets::pinSwing(m_faceLive.time);
        // (its sides take some room as it turns; never flat, it is another drawing)
        drawGameShell(ren, area.shrunk(14.f), titleId, {static_cast<RowShape>(now.shape()), now.value()},
                      std::abs(turn) < 0.001f ? 0.001f : turn, opacity);
    };
    return ask;
}

namespace {

// Of the two cases, one: `now`, if it is it.
ColorPalette::Choices folderStyles(int now) {
    using namespace switchu::folders;
    auto& i18n = nxui::I18n::instance();
    const int other = now == kFolderStyleCaseSquare ? kFolderStyleCase : kFolderStyleCaseSquare;
    ColorPalette::Choices all;
    for (const auto& each : kFolderStylesShown)
        if (each.style != other)
            all.emplace_back(each.style, folderStyleIsCase(each.style) ? i18n.tr("folder.style_case", "Card case")
                                                                       : i18n.tr(each.key, each.name));
    return all;
}

std::string folderStyleName(int style) {
    const auto& shown = switchu::folders::kFolderStylesShown[switchu::folders::folderStylePlace(style)];
    return nxui::I18n::instance().tr(shown.key, shown.name);
}

std::string withName(std::string text, const std::string& name) {
    if (const auto at = text.find("%s"); at != std::string::npos) text.replace(at, 2, name);
    return text;
}

// In a preview, a solid folder shuts for a moment and opens again.
float openInPreview(float time) {
    const auto step = [t = std::fmod(time, 5.f)](float from) {
        const float x = std::clamp((t - from) / 0.6f, 0.f, 1.f);
        return x * x * (3.f - 2.f * x);
    };
    return 1.f - step(2.6f) + step(4.4f);
}

} // namespace

// What applyFolderCoversToIcons would give its tile in this view, with that style.
void WiiUMenuApp::drawFolderFace(nxui::Renderer& ren, const nxui::Rect& area, std::uint32_t folderId, int style,
                                 int color, bool whole, float turn, float opacity, float open) {
    using Screen = GameOptionsScreen;
    using Kind = Screen::ArtworkKind;
    namespace folders = switchu::folders;
    const auto* folder = m_folderStore.find(folderId);
    if (!folder) return;
    const std::uint64_t pseudo = folderTitleId(folderId);
    const bool isCase = folders::folderStyleIsCase(style), grid = m_appLayoutMode == AppLayoutMode::Grid;
    const bool poster = whole && preferSingleRowPosters();
    const auto size = whole ? gameGridSize(pseudo, m_appLayoutMode) : switchu::widgets::WidgetSize{1, 1};
    const int columns = std::max(1, size.columns), rows = std::max(1, size.rows);
    float aspect = static_cast<float>(rows) / static_cast<float>(columns);
    if (whole && !grid) { // IconGrid::rowTileOf
        const RowShape row = rowShape();
        const RowTile tile = !isCase && !poster && row != RowShape::Wide ? rowTile(RowShape::Square)
            : row == RowShape::Mixed ? mixedTile(RowShape::Cartridge) : rowTile(row);
        aspect = style == folders::kFolderStyleCaseSquare ? 1.f : tile.height / tile.width;
    }
    const float width = std::min(area.width, area.height / aspect), height = width * aspect;

    folders::FolderStyleDrawArgs a;
    a.renderer = &ren;
    a.bounds = {area.center().x - width * 0.5f, area.center().y - height * 0.5f, width, height};
    a.scale = std::min(width / static_cast<float>(columns), height / static_cast<float>(rows)) / 170.f;
    a.radius = 22.f * a.scale;
    a.opacity = opacity;
    a.styleIndex = style;
    a.accent = folders::colorForIndex(switchu::tones::apply(color, pseudo));
    a.themeMode = m_theme.mode;
    a.font = &m_fontSmall;
    a.title = &folder->name;
    a.showCover = m_config.folderShowCover;
    a.tileColumns = columns;
    a.tileRows = rows;

    const bool tall = switchu::widgets::isTallPosterGameTile(columns, rows);
    const bool wide = switchu::widgets::isLandscapeWideGameTile(columns, rows);
    const Kind own = isCase ? Kind::None // (its lid has the logo)
        : poster || tall ? (SteamGridDbManager::hasPoster(pseudo) ? Kind::Poster : Kind::None)
        : wide ? (SteamGridDbManager::hasGridWide(pseudo) || SteamGridDbManager::hasHeroPresentation(pseudo)
                      ? Screen::faceOf(pseudo, RowShape::Wide) : Kind::None)
        : whole && !grid && hasWideRowFace(pseudo) ? Kind::PosterWide
        : Screen::faceOf(pseudo, RowShape::Square);
    if (own != Kind::None) {
        a.cover = sizePreviewArt(pseudo, own);
        a.coverIsFolderPoster = a.cover != nullptr;
    } else {
        const bool classic = folders::folderStyleHasPanel(style);
        const bool many = isCase || poster || columns * rows > 1 || classic;
        folders::folderPeekGridForSpan(columns, rows, a.peekColumns, a.peekRows);
        if (poster) a.peekColumns = 2, a.peekRows = 3;
        else if (columns * rows == 1) a.peekColumns = a.peekRows = 2;
        const int want = isCase ? folders::kFolderPeekMax : many ? a.peekColumns * a.peekRows
            : folders::folderShouldShowCover(style, m_config.folderShowCover) ? 1 : 0;
        int count = 0;
        for (const std::uint64_t game : folder->titleIds) {
            if (count >= std::min(want, folders::kFolderPeekMax)) break;
            // (only those here: prepareSizePreview asks for them)
            const auto found = game != 0 ? m_folderPeekCache.find(game) : m_folderPeekCache.end();
            if (found == m_folderPeekCache.end() || !found->second || !found->second->valid()) continue;
            if (isCase) a.shells[static_cast<std::size_t>(count)] = shellInCase(game);
            a.peekCovers[static_cast<std::size_t>(count++)] = found->second.get();
        }
        if (many) a.peekCoverCount = count;
        else if (count > 0) a.cover = a.peekCovers[0];
    }
    if (folder->logoFace) a.logo = sizePreviewArt(pseudo, Kind::Logo);
    a.posterAspect = poster || (tall && a.coverIsFolderPoster);
    a.drawName = whole && !(a.posterAspect && (isCase || a.cover || a.peekCoverCount > 0));
    a.schematicPlaceholder = !whole && !isCase; // (too small for its name)
    a.games = static_cast<int>(folder->titleCount());
    a.turn = {turn, 0.f};
    a.open = open;
    folders::drawFolderStyle(a);
}

ColorPalette::Request WiiUMenuApp::folderLook(std::uint32_t folderId) {
    auto& i18n = nxui::I18n::instance();
    const std::uint64_t pseudo = folderTitleId(folderId);
    ColorPalette::Request ask;
    ask.title = i18n.tr("palette.folder_look", "Look of the folder");
    ask.value = switchu::folders::sanitizeColorIndex(m_folderStore.find(folderId)->colorIndex);
    ColorPalette::Look look;
    look.name = i18n.tr("palette.style", "Style");
    look.shape = folderStyle(folderId);
    look.shapes = folderStyles(look.shape);
    if (m_appLayoutMode == AppLayoutMode::DynamicLine) // (in the others, its tile is of the size it has there)
        look.versions = {{{switchu::folders::kFolderStyleCase, i18n.tr("folder.case_tall", "Tall")},
                          {switchu::folders::kFolderStyleCaseSquare, i18n.tr("folder.case_square", "Square")}}};
    look.colored = [](int) { return !switchu::tones::s_on; };
    look.draw = [this, folderId](nxui::Renderer& ren, const nxui::Rect& area, int style, int color, float opacity) {
        drawFolderFace(ren, area, folderId, style, color, false, 0.f, opacity);
    };
    look.logoShapes = {switchu::folders::kFolderStyleCase, switchu::folders::kFolderStyleCaseSquare};
    look.changeArt = [this, folderId, pseudo](int style, int color) {
        using Kind = GameOptionsScreen::ArtworkKind;
        m_lookBack = LookBack{pseudo, style, color, folderStyle(folderId)};
        if (switchu::folders::folderStyleIsCase(style)) {
            openSteamGridDbPickerForTitle(pseudo, m_folderStore.find(folderId)->name, Kind::Logo, {});
            return;
        }
        const auto size = gameGridSize(pseudo, m_appLayoutMode);
        const std::string name = m_folderStore.find(folderId)->name;
        openSteamGridDbPickerForTitle(pseudo, name,
            preferSingleRowPosters() || switchu::widgets::isTallPosterGameTile(size) ? Kind::Poster
            : (m_appLayoutMode == AppLayoutMode::DynamicLine && rowShape() == RowShape::Wide)
                || switchu::widgets::isLandscapeWideGameTile(size) ? Kind::PosterWide
            : GameOptionsScreen::faceOf(pseudo, RowShape::Square) == Kind::Icon ? Kind::Icon : Kind::SquareCover, {});
    };
    look.applyAllKey = "palette.folders_all";
    look.applyAll = [this, folderId, pseudo](int style, int color) {
        m_lookBack = LookBack{pseudo, style, color, folderStyle(folderId)};
        askWhichGetLook();
    };
    ask.look = std::move(look);
    ask.preview = [this, folderId](nxui::Renderer& ren, const nxui::Rect& area, const nxui::Theme&, float opacity) {
        const auto& now = m_contextMenu->palette();
        const float turn = m_config.batterySaver ? -0.30f : switchu::widgets::pinSwing(m_faceLive.time);
        drawFolderFace(ren, area.shrunk(14.f), folderId, now.shape(), now.value(), true,
                       turn, opacity, m_config.batterySaver ? 1.f : openInPreview(m_faceLive.time));
    };
    return ask;
}

void WiiUMenuApp::openFolderLook(std::uint32_t folderId, int style, int color) {
    ColorPalette::Request ask = folderLook(folderId);
    ask.look->shape = style;
    ask.value = color;
    m_quickLookTitleId = folderTitleId(folderId);
    showLook(std::move(ask), [this, folderId](int newStyle, int newColor) { setFolderLook(folderId, newStyle, newColor); });
}

void WiiUMenuApp::openQuickLook() {
    const int index = quickLookIndex();
    if (index < 0 || !m_contextMenu) return;
    const auto entry = m_model.at(index);
    if (entry.isApplication()) {
        openGameLook(entry.titleId, gameShell(entry.titleId));
        return;
    }
    if (entry.isFolder()) {
        openFolderLook(entry.folderId, folderStyle(entry.folderId), entry.folderColorIndex);
        return;
    }
    m_quickLookTitleId = 0;
    ColorPalette::Request ask = widgetLook(entry.widgetId);
    const int shape = ask.look->shape, color = ask.value;
    showLook(std::move(ask), [this, entry, shape, color](int newShape, int newColor) {
        if (newShape == shape && newColor == color) return;
        if (const auto* now = m_widgetStore.find(entry.widgetId)) {
            auto changed = *now;
            changed.style = newShape;
            changed.border = newColor;
            changeWidget(changed, true);
        }
    });
}

void WiiUMenuApp::openGameLook(std::uint64_t titleId, AppConfig::GameShell shown) {
    ColorPalette::Request ask = gameLook(titleId);
    ask.look->shape = static_cast<int>(shown.shell);
    ask.value = shown.color;
    m_quickLookTitleId = titleId;
    showLook(std::move(ask), [this, titleId](int shape, int color) {
        const auto before = gameShell(titleId);
        const bool home = !m_gameOptions->isActive(); // (the options settle the shelves as they close)
        if (static_cast<int>(before.shell) != shape || before.color != color) {
            setGameShell(titleId, {static_cast<RowShape>(shape), color});
            if (home) {
                settleShellCells();
                updateCursor();
            }
        } else if (home && app().input().isHeld(nxui::Button::R)) {
            tryActivateFocusedHomeIcon(); // R still down since HOME: a slow title override (R + A)
        }
    });
}

void WiiUMenuApp::showLook(ColorPalette::Request ask, std::function<void(int, int)> keep) {
    m_sizePreviewTitleId = 0; // its art is read again
    m_contextMenuReturnFocus = focusManager().current();
    m_overlayLayer->removeChild(m_contextMenu.get()); // over a game's options, and Artwork as it leaves
    m_overlayLayer->addChild(m_contextMenu);
    m_contextMenu->showLook(std::move(ask), std::move(keep));
    m_audio.playSfx(Sfx::ModalShow);
    focusManager().setFocus(m_contextMenu.get());
}

bool WiiUMenuApp::focusUnderLook(std::uint64_t titleId) {
    for (TabbedOverlayScreen* options : {static_cast<TabbedOverlayScreen*>(m_gameOptions.get()),
                                         static_cast<TabbedOverlayScreen*>(m_folderOptions.get())})
        if (options && options->isActive()) {
            focusManager().setFocus(options);
            return true;
        }
    settleShellCells();
    if (findTitleIndex(titleId) < 0) {
        focusHomeGridFallback();
        return false;
    }
    focusTitle(titleId, true);
    focusManager().setFocus(m_grid->focusManager().current());
    return true;
}

std::string WiiUMenuApp::lookName(const LookBack& look) {
    const bool folder = isFolderTitleId(look.titleId);
    std::string name = folder ? folderStyleName(look.shape) : settings::shells::shapeName(static_cast<RowShape>(look.shape));
    if (switchu::tones::s_on) return name; // the theme gives the colours
    return name + " \xC2\xB7 " + ColorPalette::nameOf(folder ? ColorPalette::Choices{} : settings::shells::shellColorChoices(true),
                                                    look.color);
}

void WiiUMenuApp::askWhichGetLook() {
    const bool folder = isFolderTitleId(m_lookBack->titleId);
    auto group = groupTitles(folder);
    // (its options open from elsewhere too, for one that is not in the group)
    if (group.size() < 2 || !std::binary_search(group.begin(), group.end(), m_lookBack->titleId)) {
        askLookForAll();
        return;
    }
    auto& i18n = nxui::I18n::instance();
    m_dialog->show(i18n.tr("palette.scope_title", "Apply to which ones?"), lookName(*m_lookBack), {
        {withName(i18n.tr("palette.scope_group", "Only \"%s\""), groupName(m_group)),
         [this, group = std::move(group)]() { m_lookBack->only = group; askLookForAll(); }, true},
        {folder ? i18n.tr("palette.scope_folders", "Every folder") : i18n.tr("palette.scope_games", "Every game"),
         [this]() { askLookForAll(); }, true},
        {i18n.tr("button.cancel", "Cancel"), [this]() { returnToLook(); }, true},
    }, 0, [this]() { returnToLook(); });
    focusManager().setFocus(m_dialog.get());
}

void WiiUMenuApp::setBoxInside(const std::vector<std::uint64_t>& titleIds, BoxInside inside) {
    if (titleIds.empty()) {
        m_config.usualInside = inside;
        m_config.boxInside.clear();
    }
    for (const std::uint64_t id : titleIds) {
        if (inside == m_config.usualInside) m_config.boxInside.erase(id);
        else m_config.boxInside[id] = inside;
    }
    queueConfigSave();
}

// What the box of this game has inside, for every game; in a group, or only for its own.
void WiiUMenuApp::askBoxInsideForAll(std::uint64_t titleId) {
    auto& i18n = nxui::I18n::instance();
    const BoxInside inside = boxInside(titleId);
    const auto set = [this, inside](std::vector<std::uint64_t> titleIds) {
        return [this, inside, titleIds = std::move(titleIds)]() {
            setBoxInside(titleIds, inside);
            m_audio.playSfx(Sfx::ConfirmPositive);
        };
    };
    auto group = groupTitles(false);
    const bool ofGroup = group.size() > 1 && std::binary_search(group.begin(), group.end(), titleId);
    std::vector<OverlayDialog::ButtonDef> buttons;
    if (ofGroup)
        buttons.push_back({withName(i18n.tr("palette.scope_group", "Only \"%s\""), groupName(m_group)), set(std::move(group)), true});
    buttons.push_back({ofGroup ? i18n.tr("palette.scope_games", "Every game") : i18n.tr("palette.apply", "Apply"), set({}), true});
    buttons.push_back({i18n.tr("button.cancel", "Cancel"), []() {}, true});
    m_dialogReturnFocus = m_gameOptions.get();
    m_dialog->show(ofGroup ? i18n.tr("palette.scope_title", "Apply to which ones?") : i18n.tr("palette.all_title", "Apply to every game?"),
                   i18n.tr("launch.inside", "Inside the box") + ": "
                       + (inside == BoxInside::Disc ? i18n.tr("launch.inside_disc", "A disc")
                                                    : i18n.tr("launch.inside_cartridge", "A cartridge")),
                   std::move(buttons), 0, {});
    focusManager().setFocus(m_dialog.get());
}

// The shape, the colour or both: a game, or a folder, keeps what is not chosen for all.
void WiiUMenuApp::askLookForAll() {
    auto& i18n = nxui::I18n::instance();
    const auto shown = *m_lookBack;
    const bool folder = isFolderTitleId(shown.titleId), group = !shown.only.empty();
    const auto apply = [this](bool shape, bool color) { return [this, shape, color]() { applyLookToAll(shape, color); }; };
    std::vector<OverlayDialog::ButtonDef> buttons;
    if (switchu::tones::s_on) { // the theme gives the colours
        buttons.push_back({i18n.tr("palette.apply", "Apply"), apply(true, false)});
    } else {
        buttons.push_back({folder ? i18n.tr("palette.folders_both", "Style and color")
                                  : i18n.tr("palette.all_both", "Shape and color"), apply(true, true)});
        buttons.push_back({folder ? i18n.tr("palette.folders_style", "Only the style")
                                  : i18n.tr("palette.all_shape", "Only the shape"), apply(true, false)});
        buttons.push_back({i18n.tr("palette.all_color", "Only the color"), apply(false, true)});
    }
    buttons.push_back({i18n.tr("button.cancel", "Cancel"), [this]() { returnToLook(); }});
    m_dialog->show(group ? withName(i18n.tr("palette.group_title", "Apply to \"%s\"?"), groupName(m_group))
                   : folder ? i18n.tr("palette.folders_title", "Apply to every folder?")
                          : i18n.tr("palette.all_title", "Apply to every game?"),
                   lookName(shown) + ". " + (group ? (folder
                       ? i18n.tr("palette.group_folders_desc", "It changes the folders of this group. The rest stay as they are.")
                       : i18n.tr("palette.group_desc", "It changes the games of this group, those in its folders too. "
                                                       "The rest stay as they are."))
                                         : folder ? i18n.tr("palette.folders_desc", "It replaces what you chose for each folder. "
                                                                           "You can still change them one by one.")
                                         : i18n.tr("palette.all_desc", "It replaces what you chose for each game. "
                                                                       "You can still change them one by one.")),
                   std::move(buttons), 0, [this]() { returnToLook(); });
    focusManager().setFocus(m_dialog.get());
}

// A colour for all is that of "the same as the others", and a shape the usual one:
// a game installed later comes with them too.
void WiiUMenuApp::applyLookToAll(bool shape, bool color) {
    const auto back = std::exchange(m_lookBack, std::nullopt);
    if (!back) return;
    const auto& only = back->only; // (sorted)
    const auto gets = [&only](std::uint64_t id) { return only.empty() || std::binary_search(only.begin(), only.end(), id); };
    if (const std::uint32_t folderId = folderIdFromTitleId(back->titleId)) {
        if (shape && only.empty() && m_config.folderStyle != back->shape) {
            m_config.folderStyle = back->shape;
            queueConfigSave();
        }
        for (const auto& each : m_folderStore.all()) {
            auto& folder = *m_folderStore.find(each.id);
            const bool shown = folder.id == folderId; // this one has it all
            if (!gets(folderTitleId(folder.id))) continue;
            if (shape || shown) folder.style = back->shape == m_config.folderStyle ? -1 : back->shape;
            if (color || shown) folder.colorIndex = back->color;
        }
        saveFoldersOrReport("folder_look_all");
        dressFolders();
        m_audio.playSfx(Sfx::ConfirmPositive);
        focusUnderLook(back->titleId);
        updateCursor();
        return;
    }
    const AppConfig::GameShell shown{static_cast<RowShape>(back->shape), back->color};
    const ShellCells cells = shellCells(shown.shell);
    const bool otherCells = std::any_of(m_allApps.begin(), m_allApps.end(), [&](const auto& app) {
        const ShellCells now = shellCells(gameShell(app.titleId).shell);
        return (shape ? gets(app.titleId) : app.titleId == back->titleId) && (now.columns != cells.columns || now.rows != cells.rows);
    });
    for (const std::uint64_t titleId : only) { // each its own: the usual one is still that of the rest
        const auto now = gameShell(titleId);
        m_config.gameShells[titleId] = {shape ? shown.shell : now.shell, color ? shown.color : now.color};
    }
    m_config.gameShells[back->titleId] = shown; // this one has it all
    if (shape && only.empty()) m_config.usualShell = shown.shell;
    if (color && only.empty() && shown.color != kShellSameColor) {
        m_config.shellColors[static_cast<std::size_t>(RowShape::Mixed)] = shown.color;
        if (m_grid) m_grid->setShellColors(m_config.shellColors);
    }
    if (only.empty()) for (auto& [titleId, own] : m_config.gameShells) {
        if (shape) own.shell = m_config.usualShell;
        if (color) own.color = kShellSameColor;
    }
    std::erase_if(m_config.gameShells, [this](const auto& own) {
        return own.second.shell == m_config.usualShell && own.second.color == kShellSameColor;
    });
    DebugLog::log("[look] for all (%zu of a group): shape=%d color=%d, %zu of their own", only.size(), shape, color, m_config.gameShells.size());
    queueConfigSave();
    dressIcons();
    if (otherCells) {
        if (shape) repackShelves();
        m_shellCellsTitleId = back->titleId; // they are shown with the shelves
    }
    m_audio.playSfx(Sfx::ConfirmPositive);
    focusUnderLook(back->titleId);
    updateCursor();
}

void WiiUMenuApp::returnToLook() {
    const auto back = std::exchange(m_lookBack, std::nullopt);
    if (!back || !focusUnderLook(back->titleId)) return;
    if (const std::uint32_t folderId = folderIdFromTitleId(back->titleId)) {
        openFolderLook(folderId, back->shape, back->color);
        return;
    }
    AppConfig::GameShell shown{static_cast<RowShape>(back->shape), back->color};
    if (const RowShape own = gameShell(back->titleId).shell; static_cast<int>(own) != back->own)
        shown.shell = own; // chosen in Artwork
    openGameLook(back->titleId, shown);
}

void WiiUMenuApp::tickHomeChordShortcutGuards(float dt) {
    auto& input = app().input();

    // Leave HOME / overlays: drop any armed HOME chord action.
    // Edit-move / page / activate stay valid while rearranging; cancel only
    // when focus leaves the HOME root or a modal takes over.
    const bool homeRoot = m_navigator.route() == switchu::navigation::Route::Home
        && focusRoot() == &rootBox();
    if (!homeRoot
        || (m_quickSettings && m_quickSettings->isActive())
        || (m_settings && m_settings->isActive())
        || (m_themeShop && m_themeShop->isActive())
        || (m_dialog && m_dialog->isActive())
        || menuOverHome()
        || (m_textEntry && m_textEntry->isActive())
        || (m_gameOptions && m_gameOptions->isActive())
        || (m_folderOptions && m_folderOptions->isActive())
        || (m_widgetEdit && m_widgetEdit->isActive())
        || (m_controllerTest && m_controllerTest->isActive())
        || (m_profileCarousel && m_profileCarousel->isActive())
        || (m_userSelect && m_userSelect->isActive())) {
        cancelHomeChordShortcuts();
        return;
    }

    // Shoulder/face: fire only on a clean short release. Holding past
    // kHomeChordTapMaxSec (or with companions) treats the button as a modifier
    // for Sphaira / Ultrahand / HOS — never opens Quick Settings mid-hold.
    auto settleTapOnly = [&](HomeChordShortcut which, nxui::Button self, auto&& fire) {
        float& pendingSec = m_pendingHomeChordSec[static_cast<std::size_t>(which)];
        if (pendingSec < 0.f)
            return;
        if (homeChordHasCompanions(input, self)) {
            pendingSec = -1.f;
            return;
        }
        if (!input.isHeld(self)) {
            const float heldFor = pendingSec;
            pendingSec = -1.f;
            if (heldFor < kHomeChordTapMaxSec)
                fire();
            return;
        }
        pendingSec += dt;
        if (pendingSec >= kHomeChordTapMaxSec)
            pendingSec = -1.f; // became a hold-modifier; ignore later release
    };

    // D-pad: short grace then fire while held so Application repeat can continue.
    auto settleNav = [&](HomeChordShortcut which, nxui::Button self, auto&& fire) {
        float& pendingSec = m_pendingHomeChordSec[static_cast<std::size_t>(which)];
        if (pendingSec < 0.f)
            return;
        if (homeChordHasOverlayModifiers(input)) {
            pendingSec = -1.f;
            return;
        }
        if (!input.isHeld(self)) {
            pendingSec = -1.f;
            fire();
            return;
        }
        pendingSec += dt;
        if (pendingSec >= kHomeChordGraceSec) {
            pendingSec = -1.f;
            fire();
        }
    };

    settleTapOnly(HomeChordShortcut::QuickSettings, nxui::Button::L, [this]() {
        if (m_editMode || m_navigator.route() != switchu::navigation::Route::Home ||
            focusRoot() != &rootBox())
            return;
        openQuickSettings();
    });
    // R: held alone. With A right after, it is Atmosphere's title override.
    if (float& held = m_pendingHomeChordSec[static_cast<std::size_t>(HomeChordShortcut::QuickLook)]; held >= 0.f) {
        if (homeChordHasCompanions(input, nxui::Button::R)) {
            held = -1.f;
        } else if (!input.isHeld(nxui::Button::R)) { // let go at once: the next group
            if (std::exchange(held, -1.f) < kHomeChordTapMaxSec && groupSwitchAvailable()) {
                nextGroup();
                return;
            }
        } else if ((held += dt) >= kQuickLookHoldSec) {
            held = -1.f;
            openQuickLook();
            return;
        }
    }
    settleTapOnly(HomeChordShortcut::EditMove, nxui::Button::Y, [this]() {
        if (menuOverHome() ||
            (m_dialog && m_dialog->isActive()) ||
            (m_themeShop && m_themeShop->isActive()) ||
            (m_settings && m_settings->isActive()) ||
            (m_gameOptions && m_gameOptions->isActive()) ||
            (m_folderOptions && m_folderOptions->isActive()) ||
            (m_widgetEdit && m_widgetEdit->isActive()) ||
            (m_controllerTest && m_controllerTest->isActive()) ||
            (m_profileCarousel && m_profileCarousel->isActive()) ||
            (m_userSelect && m_userSelect->isActive()))
            return;
        if (m_editMode)
            return;
        auto* cur = focusManager().current();
        if (!isEditableIcon(cur))
            return;
        enterEditMode();
        m_audio.playSfx(Sfx::Activate);
    });
    {
        // R is Atmosphere title override — keep Activate armed while R is held.
        float& pendingSec =
            m_pendingHomeChordSec[static_cast<std::size_t>(HomeChordShortcut::Activate)];
        if (pendingSec >= 0.f) {
            if (homeChordHasCompanions(input, nxui::Button::A, nxui::Button::R)) {
                pendingSec = -1.f;
            } else if (!input.isHeld(nxui::Button::A)) {
                const float heldFor = pendingSec;
                pendingSec = -1.f;
                if (heldFor < kHomeChordTapMaxSec)
                    tryActivateFocusedHomeIcon();
            } else {
                pendingSec += dt;
                if (pendingSec >= kHomeChordTapMaxSec)
                    pendingSec = -1.f;
            }
        }
    }
    settleTapOnly(HomeChordShortcut::Properties, nxui::Button::X, [this]() {
        openFocusedSelectionProperties();
    });
    {
        // Minus: a tap cycles the order (My order / A-Z / Recent), a hold
        // switches the view. Companions (Ultrahand / Sphaira chords) cancel.
        auto minusAllowed = [this]() {
            if (handleAccessibilityToggleCombo())
                return false;
            // Empty-page Minus hold opens delete; that path owns the button.
            if (deletePageAvailable())
                return false;
            return m_navigator.route() == switchu::navigation::Route::Home &&
                !m_editMode && !m_sidebarMoving &&
                !menuOverHome() &&
                !(m_dialog && m_dialog->isActive()) &&
                !(m_quickSettings && m_quickSettings->isActive()) &&
                !(m_settings && m_settings->isActive()) &&
                !(m_themeShop && m_themeShop->isActive()) &&
                !(m_gameOptions && m_gameOptions->isActive()) &&
                !(m_folderOptions && m_folderOptions->isActive()) &&
                !(m_widgetEdit && m_widgetEdit->isActive()) &&
                !(m_controllerTest && m_controllerTest->isActive()) &&
                !(m_profileCarousel && m_profileCarousel->isActive()) &&
                !(m_userSelect && m_userSelect->isActive());
        };
        float& pendingSec =
            m_pendingHomeChordSec[static_cast<std::size_t>(HomeChordShortcut::ChangeView)];
        if (pendingSec >= 0.f) {
            if (homeChordHasCompanions(input, nxui::Button::Minus)) {
                pendingSec = -1.f;
            } else if (!input.isHeld(nxui::Button::Minus)) {
                const float heldFor = pendingSec;
                pendingSec = -1.f;
                if (heldFor < kHomeChordTapMaxSec && minusAllowed())
                    cycleSortMode();
            } else {
                pendingSec += dt;
                if (pendingSec >= kMinusViewHoldSec) {
                    pendingSec = -1.f; // the release after a hold does nothing
                    if (minusAllowed())
                        toggleAppLayoutMode();
                }
            }
        }
    }
    settleTapOnly(HomeChordShortcut::Orientation, nxui::Button::LStick, [this]() {
        if (m_navigator.route() == switchu::navigation::Route::ControllerTest)
            return;
        if (m_quickSettings && m_quickSettings->isActive())
            return;
        if (m_navigator.route() == switchu::navigation::Route::Home
            && focusRoot() == &rootBox()
            && !m_editMode
            && !(m_dialog && m_dialog->isActive())
            && m_config.homeOrientationButton) {
            const auto cycle = sanitizeHomeOrientationCycle(
                m_config.homeOrientationCycle,
                m_config.homeOrientation,
                true);
            int enabled = 0;
            for (std::uint8_t i = 0; i < kHomeOrientationCount; ++i) {
                if (homeOrientationCycleIncludes(cycle, static_cast<HomeOrientation>(i)))
                    ++enabled;
            }
            if (enabled >= 2) {
                m_audio.playSfx(Sfx::Navigate);
                cycleHomeOrientation();
                return;
            }
        }
        m_accessibility.repeatLastAnnouncement();
    });

    auto fireNav = [this](nxui::FocusDirection dir) {
        if (m_navigator.route() != switchu::navigation::Route::Home ||
            focusRoot() != &rootBox())
            return;
        if (homeChordHasOverlayModifiers(app().input()))
            return;
        focusManager().navigate(dir, focusRoot());
    };
    settleNav(HomeChordShortcut::NavLeft, nxui::Button::DLeft,
              [&]() { fireNav(nxui::FocusDirection::LEFT); });
    settleNav(HomeChordShortcut::NavRight, nxui::Button::DRight,
              [&]() { fireNav(nxui::FocusDirection::RIGHT); });
    settleNav(HomeChordShortcut::NavUp, nxui::Button::DUp,
              [&]() { fireNav(nxui::FocusDirection::UP); });
    settleNav(HomeChordShortcut::NavDown, nxui::Button::DDown,
              [&]() { fireNav(nxui::FocusDirection::DOWN); });
}

void WiiUMenuApp::wireGlobalActions() {
    auto& root = rootBox();

    root.addAction(static_cast<uint64_t>(nxui::Button::B), [this]() {
        if (menuOverHome() ||
            (m_dialog && m_dialog->isActive()) ||
            (m_settings && m_settings->isActive()) ||
            (m_themeShop && m_themeShop->isActive()) ||
            (m_gameOptions && m_gameOptions->isActive()) ||
            (m_folderOptions && m_folderOptions->isActive()) ||
            (m_widgetEdit && m_widgetEdit->isActive()) ||
            (m_controllerTest && m_controllerTest->isActive()) ||
            (m_profileCarousel && m_profileCarousel->isActive()) ||
            (m_userSelect && m_userSelect->isActive()))
            return;
        if (m_openFolderId != 0 && !(m_dialog && m_dialog->isActive()))
            closeFolder(false, true);
    });

    root.addAction(static_cast<uint64_t>(nxui::Button::L), [this]() {
        if (m_editMode || m_navigator.route() != switchu::navigation::Route::Home ||
            focusRoot() != &rootBox())
            return;
        // Arm only — Ultrahand-style chords cancel during the grace window.
        armHomeChordShortcut(HomeChordShortcut::QuickSettings);
    });

    root.addAction(static_cast<uint64_t>(nxui::Button::LStick), [this]() {
        if (m_navigator.route() == switchu::navigation::Route::ControllerTest)
            return;
        // Quick Settings owns L3 for repeat/modes while open.
        if (m_quickSettings && m_quickSettings->isActive())
            return;
        // HOME orientation uses chord grace so Ultrahand-style L3 combos do not
        // spin the shell. Elsewhere L3 still repeats the last a11y announcement.
        if (m_navigator.route() == switchu::navigation::Route::Home
            && focusRoot() == &rootBox()
            && !m_editMode
            && !(m_dialog && m_dialog->isActive())
            && m_config.homeOrientationButton) {
            armHomeChordShortcut(HomeChordShortcut::Orientation);
            return;
        }
        m_accessibility.repeatLastAnnouncement();
    });

    root.addAction(static_cast<uint64_t>(nxui::Button::R), [this]() {
        if (quickLookIndex() >= 0 || groupSwitchAvailable()) armHomeChordShortcut(HomeChordShortcut::QuickLook);
    });

    // The grid holds the open folder's model, so paging works inside a folder too.
    root.addAction(static_cast<uint64_t>(nxui::Button::ZL), [this]() {
        if (m_navigator.route() != switchu::navigation::Route::Home || focusRoot() != &rootBox())
            return;
        flipPage(-1); // on press: the release wait made paging feel slow
    });
    root.addAction(static_cast<uint64_t>(nxui::Button::ZR), [this]() {
        if (m_navigator.route() != switchu::navigation::Route::Home || focusRoot() != &rootBox())
            return;
        flipPage(+1); // on press: the release wait made paging feel slow
    });
    root.addAction(static_cast<uint64_t>(nxui::Button::Y), [this]() {
        if (menuOverHome() ||
            (m_dialog && m_dialog->isActive()) ||
            (m_themeShop && m_themeShop->isActive()) ||
            (m_settings && m_settings->isActive()) ||
            (m_gameOptions && m_gameOptions->isActive()) ||
            (m_folderOptions && m_folderOptions->isActive()) ||
            (m_widgetEdit && m_widgetEdit->isActive()) ||
            (m_controllerTest && m_controllerTest->isActive()) ||
            (m_profileCarousel && m_profileCarousel->isActive()) ||
            (m_userSelect && m_userSelect->isActive())) {
            return;
        }
        if (m_editMode)
            return;
        if (!isEditableIcon(focusManager().current()))
            return;
        armHomeChordShortcut(HomeChordShortcut::EditMove);
    });
    // Consume A on HOME so Ultrahand chords can cancel launch. R+A is
    // Atmosphere title override and still launches. Chrome widgets activate
    // immediately. Edit-mode icons keep their own A action.
    root.addAction(static_cast<uint64_t>(nxui::Button::A), [this]() {
        if (m_editPlacementConsumedA) {
            m_editPlacementConsumedA = false;
            return;
        }
        if (m_editMode || m_navigator.route() != switchu::navigation::Route::Home ||
            focusRoot() != &rootBox())
            return;
        auto* cur = focusManager().current();
        if (cur && cur->tag() == "glossy_icon") {
            armHomeChordShortcut(HomeChordShortcut::Activate);
            return;
        }
        if (cur)
            cur->activate();
    });
#ifdef SWITCHU_DEBUG_UI
    root.addAction(static_cast<uint64_t>(nxui::Button::Minus), [this]() {
        if (m_navigator.route() == switchu::navigation::Route::ControllerTest)
            return;
        if (handleAccessibilityToggleCombo())
            return;
        // Solo Minus still arms ChangeView from onUpdateAwake; debug overlay
        // stays an immediate chord-safe toggle for developers.
        if (homeChordHasCompanions(app().input(), nxui::Button::Minus))
            return;
        m_showDebugOverlay = !m_showDebugOverlay;
        DebugLog::log("[debug] ImGui overlay toggled: %d", m_showDebugOverlay ? 1 : 0);
    });
#else
    root.addAction(static_cast<uint64_t>(nxui::Button::Minus), [this]() {
        if (m_navigator.route() == switchu::navigation::Route::ControllerTest)
            return;
        handleAccessibilityToggleCombo();
    });
#endif
#ifdef SWITCHU_HOMEBREW
    root.addAction(static_cast<uint64_t>(nxui::Button::Plus), [this]() {
        if (m_navigator.route() == switchu::navigation::Route::ControllerTest)
            return;
        if (handleAccessibilityToggleCombo() ||
            homeChordHasCompanions(app().input(), nxui::Button::Plus))
            return;
        m_plusExitPending = true;
        m_plusExitPendingTimer = 0.80f;
    });
#endif

    // X: the options of the tile or panel button the ring is on.
    root.addAction(static_cast<uint64_t>(nxui::Button::X), [this]() {
        armHomeChordShortcut(HomeChordShortcut::Properties);
    });
}

// Before the running software closes: what is not saved is lost.
void WiiUMenuApp::confirmCloseSoftware(const std::string& title, nxui::Widget* returnFocus,
                                       std::function<void()> onSettings) {
    m_audio.playSfx(Sfx::ModalShow);
    m_dialogReturnFocus = returnFocus;
    auto& i18n = nxui::I18n::instance();
    std::vector<OverlayDialog::ButtonDef> buttons{
        {i18n.tr("button.cancel", "Cancel"), []() {}, true},
        {i18n.tr("button.close", "Close"), [this]() {
            // Keep the visible suspended state until the daemon emits
            // ApplicationExited. Clearing it optimistically made a
            // failed termination indistinguishable from success.
            m_launcher.terminateApplication();
            if (m_gameOptions) m_gameOptions->hide(); // asked from there
        }, true}
    };
    if (onSettings)
        buttons.push_back({i18n.tr("game.settings", "Settings"), std::move(onSettings), true});
    m_dialog->show(
        i18n.tr("game.close_title", "Close game"),
        i18n.tr("game.close_prefix", "Close") + std::string(" ") + title
            + i18n.tr("game.close_suffix", "?\nUnsaved progress will be lost."),
        std::move(buttons),
        1,
        {});
    focusManager().setFocus(m_dialog.get());
}

namespace {
// The software on the panel: the hex entries of its two lists.
std::vector<std::uint64_t> panelTitleIds(const AppConfig& config) {
    std::vector<std::uint64_t> ids;
    for (const auto* side : {&config.sidebarLeft, &config.sidebarRight})
        for (const auto& id : *side)
            if (id.size() == 16)
                ids.push_back(std::strtoull(id.c_str(), nullptr, 16));
    return ids;
}
} // namespace

void WiiUMenuApp::refreshSidebarApps(bool relayout) {
    std::vector<SidebarManager::AppSlot> slots;
    for (const std::uint64_t titleId : panelTitleIds(m_config)) {
        switchu::control_cache::Meta meta{};
        if (!switchu::control_cache::readMeta(titleId, meta))
            continue; // uninstalled
        const auto custom = m_customNames.find(titleId);
        char hex[17];
        std::snprintf(hex, sizeof(hex), "%016llX", static_cast<unsigned long long>(titleId));
        const auto icon = m_config.sidebarIcons.find(hex);
        slots.push_back({titleId, custom != m_customNames.end() ? custom->second : std::string(meta.name),
                         icon != m_config.sidebarIcons.end() ? icon->second : std::string()});
    }
    m_sidebar.setApps(app().gpu(), app().renderer(), slots,
                      [this](std::uint64_t titleId, AppletButton* button) {
                          launchFromSidebar(titleId, button);
                      });
    m_sidebar.arrange(m_config.sidebarLeft, m_config.sidebarRight);
    if (!relayout || !m_leftSidebar || !m_rightSidebar)
        return; // buildGrid() adds the buttons and lays them out
    syncSidebarColumns(true);
}

void WiiUMenuApp::syncSidebarColumns(bool animate) {
    // Both emptied before either is filled: a button that changed column is
    // never left listed in the old one.
    m_leftSidebar->clearChildren();
    m_rightSidebar->clearChildren();
    for (auto& btn : m_sidebar.leftButtons())
        m_leftSidebar->addChild(btn);
    for (auto& btn : m_sidebar.rightButtons())
        m_rightSidebar->addChild(btn);
    m_sidebar.applyTheme(m_homeChrome);
    configureDynamicLineNavigation(animate);
}

void WiiUMenuApp::launchFromSidebar(std::uint64_t titleId, AppletButton* button) {
    // The launch zooms out of the panel button: a stand-in tile there with
    // its icon, so hidden software opens too.
    if (!m_sidebarLaunchIcon)
        m_sidebarLaunchIcon = std::make_shared<GlossyIcon>();
    m_sidebarLaunchIcon->setTitleId(titleId);
    m_sidebarLaunchIcon->setTexture(button ? button->icon() : nullptr);
    if (button)
        m_sidebarLaunchIcon->setRect(button->rect());
    auto entry = std::find_if(m_allApps.begin(), m_allApps.end(),
                              [titleId](const AppEntry& e) { return e.titleId == titleId; });
    const std::string title = entry != m_allApps.end() ? entry->title : std::string();
    m_sidebarLaunchIcon->setTitle(title);
    activateApplication(m_sidebarLaunchIcon.get(), entry != m_allApps.end() ? &*entry : nullptr,
                        titleId, title);
    // A dialog it opened (close the suspended game?, can't launch) returns
    // to the panel button, not to the stand-in outside the widget tree.
    if (m_dialogReturnFocus == m_sidebarLaunchIcon.get())
        m_dialogReturnFocus = button;
}

// Y on a panel button: up/down (left/right in the single row) carry it along
// the panel, A or Y keep it there, B puts it back.
void WiiUMenuApp::startSidebarMove(AppletButton* button) {
    // Only from HOME itself, on a button the panel holds right now.
    if (!button || m_sidebarMoving || m_openFolderId != 0 || m_editMode || m_pageMoveMode
        || m_navigator.route() != switchu::navigation::Route::Home || !m_sidebar.isPanelButton(button))
        return;
    m_sidebarMoving = button;
    button->setJiggle(true);
    m_sidebarMoveOriginal = m_sidebar.orderIds();
    if (!m_sidebarMoveKeys) {
        m_sidebarMoveKeys = std::make_shared<nxui::Widget>();
        m_sidebarMoveKeys->setFocusable(true);
        const auto step = [this](int dir) {
            if (m_sidebarMoving && m_sidebar.moveButton(m_sidebarMoving, dir)) {
                m_audio.playSfx(Sfx::Navigate);
                syncSidebarColumns(false);
                updateCursor();
            }
        };
        m_sidebarMoveKeys->addDirectionAction(nxui::FocusDirection::UP, [step]() { step(-1); });
        m_sidebarMoveKeys->addDirectionAction(nxui::FocusDirection::LEFT, [step]() { step(-1); });
        m_sidebarMoveKeys->addDirectionAction(nxui::FocusDirection::DOWN, [step]() { step(+1); });
        m_sidebarMoveKeys->addDirectionAction(nxui::FocusDirection::RIGHT, [step]() { step(+1); });
        m_sidebarMoveKeys->addAction(static_cast<uint64_t>(nxui::Button::A), [this]() { finishSidebarMove(true); });
        m_sidebarMoveKeys->addAction(static_cast<uint64_t>(nxui::Button::Y), [this]() { finishSidebarMove(true); });
        m_sidebarMoveKeys->addAction(static_cast<uint64_t>(nxui::Button::B), [this]() { finishSidebarMove(false); });
    }
    focusManager().setFocus(m_sidebarMoveKeys.get());
    updateCursor();
    m_audio.playSfx(Sfx::Activate);
}

void WiiUMenuApp::finishSidebarMove(bool keep, bool refocus) {
    AppletButton* button = m_sidebarMoving;
    if (!button) return;
    m_sidebarMoving = nullptr;
    m_touchMoveSeen = false;
    if (!m_sidebar.isPanelButton(button)) { // the panel was rebuilt: nothing left to put back
        updateCursor();
        return;
    }
    button->setJiggle(false);
    if (keep) {
        std::tie(m_config.sidebarLeft, m_config.sidebarRight) = m_sidebar.orderIds();
        queueConfigSave();
        m_audio.playSfx(Sfx::ConfirmPositive);
    } else {
        m_sidebar.arrange(m_sidebarMoveOriginal.first, m_sidebarMoveOriginal.second);
        m_audio.playSfx(Sfx::ToggleOff);
    }
    // Snapped, as every step was: no button left crossing the screen.
    syncSidebarColumns(false);
    if (refocus) focusManager().setFocus(button);
    updateCursor();
}

#ifdef SWITCHU_MENU
void WiiUMenuApp::showGameContextMenu(GlossyIcon* icon) {
    if (!icon || !m_gameOptions || icon->titleId() == 0)
        return;

    const uint64_t titleId = icon->titleId();
    const std::string title = icon->title();
    auto& i18n = nxui::I18n::instance();
    switchu::control_cache::Meta meta{};
    const bool hasMeta = switchu::control_cache::readMeta(titleId, meta);
    const std::string version = hasMeta && meta.display_version[0] != '\0'
        ? std::string(meta.display_version)
        : i18n.tr("game.version_unknown", "Unknown");

    GameOptionsScreen::GameInfo game;
    game.titleId = titleId;
    game.name = title;
    game.version = version;
    game.publisher = hasMeta && meta.publisher[0] != '\0'
        ? std::string(meta.publisher)
        : i18n.tr("game.publisher_unknown", "Unknown publisher");
    game.icon = icon->texture();
    game.gameCard = icon->isGameCard();
    game.suspended = m_launcher.isAppSuspended(titleId);
    game.canMove = m_openFolderId == 0;
    if (const auto hidden = m_config.hiddenApps.find(titleId); hidden != m_config.hiddenApps.end())
        game.hiddenViews = hidden->second;
    game.groups = groupTicks(titleId);
    game.canResize = m_openFolderId == 0 && !cartridgeGrid(); // (there, its cartridge's)
    game.playSeconds = homeUserPlaySeconds(titleId);
    {
        const auto onPanel = panelTitleIds(m_config);
        game.onSidebar = std::find(onPanel.begin(), onPanel.end(), titleId) != onPanel.end();
        game.sidebarFull = onPanel.size() >= SidebarManager::kMaxApps;
    }
    const auto currentSize = gameFaceSize(titleId);
    const auto sizes = gameTileSizesForGrid();
    game.sizes = sizes;
    game.sizeIndex = 0;
    for (std::size_t i = 0; i < sizes.size(); ++i)
        if (sizes[i] == currentSize)
            game.sizeIndex = static_cast<int>(i);
    game.gridColumns = landscapeGridColumns();
    game.gridRows = landscapeGridRows();
    game.wideTile = switchu::widgets::isLandscapeWideGameTile(currentSize);
    game.drawLook = [this, titleId](nxui::Renderer& ren, const nxui::Rect& area, float opacity) {
        drawGameShell(ren, area, titleId, gameShell(titleId), 0.f, opacity);
    };
    game.lookName = [this, titleId]() {
        const auto now = gameShell(titleId);
        return settings::shells::shapeName(now.shell) + " \xC2\xB7 "
            + ColorPalette::nameOf(settings::shells::shellColorChoices(true), now.color);
    };
    game.hasOwnLook = [this, titleId]() { return m_config.gameShells.contains(titleId); };
    game.ownShellsShown = m_config.rowShape == RowShape::Mixed || cartridgeGrid();
    game.isBox = [this, titleId]() { return isGameBox(gameShell(titleId).shell) || isGameBox(m_config.rowShape); };
    game.boxInside = [this, titleId]() { return boxInside(titleId); };
    game.insideDiffers = [this]() { return !m_config.boxInside.empty(); };
    m_sizePreviewTitleId = 0; // its art is read again for this game
    {
        std::error_code ec;
        game.hasHeroArt = std::filesystem::exists(
            SteamGridDbManager::heroPath(titleId), ec);
        ec.clear();
        game.hasLogoArt = std::filesystem::exists(
            SteamGridDbManager::logoPath(titleId), ec);
        game.hasIconArt = SteamGridDbManager::hasIcon(titleId);
        game.hasPosterArt = SteamGridDbManager::hasPoster(titleId);
        game.hasPosterWideArt = SteamGridDbManager::hasGridWide(titleId);
        game.hasSquareCoverArt = SteamGridDbManager::hasGridSquare(titleId);
        game.hasHeroPresentation = SteamGridDbManager::hasHeroPresentation(titleId);
    }
    m_gameOptions->setGame(game);
    m_gameSizeBytes = std::make_shared<std::uint64_t>(0);
    m_gameSizeTitleId = titleId;
    m_gameSizeFuture = m_threadPool.submit([bytes = m_gameSizeBytes, titleId]() {
        *bytes = queryApplicationSize(titleId);
    });
    m_gameOptions->setPreviewArt([this, titleId](GameOptionsScreen::ArtworkKind kind) {
        return sizePreviewArt(titleId, kind);
    });
    m_gameOptions->onChooseCover([this, titleId](GameOptionsScreen::ArtworkKind kind) {
        using Kind = GameOptionsScreen::ArtworkKind;
        using Manager = SteamGridDbManager::ArtworkKind;
        if (kind == Kind::PosterWide || kind == Kind::Hero) {
            const auto wide = kind == Kind::Hero ? Manager::Hero : Manager::GridWide;
            SteamGridDbManager::setWideFace(titleId, wide);
            reloadTileArtwork(titleId, wide);
        } else {
            SteamGridDbManager::setSquareFace(titleId, kind == Kind::SquareCover ? Manager::GridSquare
                : kind == Kind::Icon ? Manager::Icon : Manager::None);
            reloadTileArtwork(titleId, Manager::GridSquare);
        }
    });
    m_gameOptions->onOpenLook([this, titleId]() { openGameLook(titleId, gameShell(titleId)); });
    m_gameOptions->onResetLook([this, titleId]() {
        setGameShell(titleId, usualShell());
        m_audio.playSfx(Sfx::ConfirmPositive);
    });
    m_gameOptions->onBoxInsideChange([this, titleId](BoxInside inside) {
        setBoxInside({titleId}, inside);
    });
    m_gameOptions->onBoxInsideForAll([this, titleId]() { askBoxInsideForAll(titleId); });
    m_gameOptions->onShowOwnShells([this]() {
        m_gameOptions->setGameIcon(nullptr);
        changeRowShape(RowShape::Mixed);
    });
    m_gameOptions->onBackgroundToggle([this, titleId](bool on) {
        SteamGridDbManager::setBackgroundAllowed(titleId, on);
        showFocusedSteamGridDbArtwork(true);
    });
    m_gameOptions->onMove([this]() {
        if (m_gameOptions) m_gameOptions->hide();
        settleShellCells();
        settleHiddenViews();
        if (!focusTitle(m_gameOptionsTitleId)) return; // hidden from here just now
        if (auto* focused = m_grid->focusManager().current())
            focusManager().setFocus(focused);
        enterEditMode();
        m_audio.playSfx(Sfx::Activate);
    });
    m_gameOptions->onResize([this, titleId, sizes](int sizeIndex) {
        if (sizeIndex < 0 || sizeIndex >= static_cast<int>(sizes.size()))
            return;
        const switchu::widgets::WidgetSize requested = sizes[static_cast<std::size_t>(sizeIndex)];
        m_gameSizes[titleId] = requested;
        if (switchu::widgets::isLandscapeWideGameTile(requested)
            || switchu::widgets::isTallPosterGameTile(requested)) {
            dropGameArtwork(titleId);
            markThumbnailsStale(titleId);
            ensureGameArtwork(titleId);
        } else {
            dropGameArtwork(titleId);
            markThumbnailsStale(titleId);
        }
        const auto moves = settleResizedTile(titleId);
        saveMenuLayout();
        if (m_gameOptions) m_gameOptions->hide();
        m_navigator.resetToHome();
        if (m_openFolderId == 0) {
            applyDisplayModel(buildRootFolderModel(), titleId, false);
            for (const auto& [previous, current] : moves)
                m_grid->animateDisplacedTile(previous, current);
        }
        // Always re-decode after resize: 2x3 ↔ icon sizes must not keep the
        // previous art kind (poster stuck on 1x1/2x2, or icon stuck on 2x3).
        if (m_grid) {
            markThumbnailsStale(titleId);
            m_iconStreamer.reloadTitle(titleId, m_grid->currentPage(),
                                       m_grid->iconsPerPage(),
                                       app().gpu(), app().renderer(),
                                       m_grid->allIcons());
        }
    });
    m_gameOptions->onRename([this, titleId, title]() {
        auto& localI18n = nxui::I18n::instance();
        const auto custom = m_customNames.find(titleId);
        requestTextEntry(localI18n.tr("game.rename_title", "Rename"),
            localI18n.tr("game.rename_guide", "Leave empty to use the game's own name"),
            custom != m_customNames.end() ? custom->second : title, 64, false,
            [this, titleId](const std::string& value) {
                if (value.empty())
                    m_customNames.erase(titleId);
                else
                    m_customNames[titleId] = value;
                saveCustomNames();
                if (m_gameOptions)
                    m_gameOptions->hide();
                // Reload the list so the new name shows everywhere.
                m_refreshQueued = true;
                m_deferredRefreshFrames = std::max(m_deferredRefreshFrames, 2);
            });
    });
    m_gameOptions->onToggleSidebar([this, titleId]() {
        // Start from the panel as it is (the usual six when never arranged).
        auto [left, right] = m_sidebar.orderIds();
        char hex[17];
        std::snprintf(hex, sizeof(hex), "%016llX", static_cast<unsigned long long>(titleId));
        const auto erased = std::erase(left, hex) + std::erase(right, hex);
        if (erased == 0 && panelTitleIds(m_config).size() < SidebarManager::kMaxApps) {
            auto& side = left.size() <= right.size() ? left : right; // under the others
            if (side.size() < SidebarManager::kMaxPerColumn) side.push_back(hex);
        }
        m_config.sidebarLeft = std::move(left);
        m_config.sidebarRight = std::move(right);
        queueConfigSave();
        if (m_gameOptions)
            m_gameOptions->hide();
        m_audio.playSfx(Sfx::ConfirmPositive);
        refreshSidebarApps();
    });
    // As the panel closes: until then it shows the tile's own picture.
    m_gameOptions->onGroupChange([this, titleId](int group, bool in) { setInGroup(titleId, group, in); });
    m_gameOptions->onHiddenViewsChange([this, titleId](int views) {
        m_pendingHiddenViews = {{titleId, static_cast<unsigned>(views)}};
    });
    m_gameOptions->onCloseSoftware([this, title]() {
        confirmCloseSoftware(title, m_gameOptions.get());
    });
    m_gameOptions->onDeleteSoftware([this, titleId, title]() {
        auto& localI18n = nxui::I18n::instance();
        m_dialogReturnFocus = m_gameOptions.get();
        m_dialog->show(
            localI18n.tr("game.uninstall_title", "Delete software"),
            localI18n.tr("game.delete_confirmation", "The software will be deleted. Save data will remain.")
                + std::string("\n") + title,
            {
                {localI18n.tr("button.cancel", "Cancel"), []() {}, true},
                {localI18n.tr("button.delete", "Delete"), [this, titleId, title]() {
                    startSoftwareDeletion(titleId, title, true);
                }, true},
            }, 0, {});
        focusManager().setFocus(m_dialog.get());
    });
    m_gameOptions->onSelectArtwork([this, titleId](GameOptionsScreen::ArtworkKind kind) {
        openSteamGridDbPicker(titleId, kind);
    });
    m_gameOptions->onClearArtwork([this, titleId](GameOptionsScreen::ArtworkKind kind) {
        clearSteamGridDbArtwork(titleId, kind);
    });
    m_gameOptions->onCustomizeHero([this]() { openHeroCustomize(); });
    m_gameOptions->onClearHeroPresentation([this, titleId]() {
        SteamGridDbManager::clearHeroPresentation(titleId);
        SteamGridDbManager::clearHeroDecodeCaches(titleId);
        if (m_steamGridDbBackdrop)
            m_steamGridDbBackdrop->invalidateArtworkCaches();
        showFocusedSteamGridDbArtwork(true);
        m_audio.playSfx(Sfx::ConfirmPositive);
        if (m_gameOptions && m_gameOptions->isActive()) {
            refreshGameOptionsArt(titleId);
            m_gameOptions->requestToast(nxui::I18n::instance().tr(
                "game.steamgriddb.hero_presentation_cleared",
                "Hero crop reset to default."), 2.6f);
        }
    });
    m_audio.playSfx(Sfx::ModalShow);
    m_gameOptionsTitleId = titleId;
    m_navigator.navigate(switchu::navigation::Route::GameOptions);
    m_gameOptions->show();
    focusManager().setFocus(m_gameOptions.get());
}

void WiiUMenuApp::setFolderLook(std::uint32_t folderId, int style, int color) {
    auto* folder = m_folderStore.find(folderId);
    if (!folder || (folderStyle(folderId) == style && folder->colorIndex == color)) return;
    folder->style = style == m_config.folderStyle ? -1 : style;
    folder->colorIndex = switchu::folders::sanitizeColorIndex(color);
    saveFoldersOrReport("folder_look");
    dressFolders();
    if (!m_folderOptions || !m_folderOptions->isActive()) updateCursor(); // its shape on the row
}

void WiiUMenuApp::dressFolders() {
    if (!m_grid) return;
    if (m_openFolderId != 0) { // none on screen but the open one
        refreshFolderPeekComposite(m_openFolderId);
        dressOpenFolder();
        return;
    }
    const auto& icons = m_grid->allIcons();
    bool restyled = false;
    for (int i = 0; i < m_model.count() && i < static_cast<int>(icons.size()); ++i) {
        auto& entry = m_model.at(i);
        const auto* folder = entry.isFolder() ? m_folderStore.find(entry.folderId) : nullptr;
        const auto& icon = icons[static_cast<std::size_t>(i)];
        if (!folder || !icon) continue;
        const int style = folderStyle(folder->id);
        restyled |= icon->folderStyleIndex() != style;
        icon->setFolderStyleIndex(style);
        if (entry.folderColorIndex == folder->colorIndex) continue;
        entry.folderColorIndex = folder->colorIndex;
        icon->setFolderColorIndex(folder->colorIndex);
        refreshFolderPeekComposite(folder->id);
    }
    if (!restyled) return;
    applyFolderCoversToIcons();
    m_grid->invalidateLineLayout(); // a card case takes the shape of the shells
}

// Its art is another: HOME's tile and its options, whichever screen is up.
void WiiUMenuApp::folderArtChanged(std::uint32_t folderId) {
    nxui::Widget* screen = focusManager().current();
    if (m_folderOptions && m_folderOptions->isActive()) refreshFolderOptions(folderId);
    const std::uint64_t pseudo = folderTitleId(folderId);
    if (m_openFolderId == 0)
        applyDisplayModel(buildRootFolderModel(), pseudo, false);
    else
        applyFolderCoversToIcons();
    const auto tile = gameGridSize(pseudo, AppLayoutMode::Grid);
    if (switchu::widgets::isLandscapeWideGameTile(tile)
        || switchu::widgets::isTallPosterGameTile(tile)) {
        dropGameArtwork(pseudo);
        ensureGameArtwork(pseudo);
    }
    showFocusedSteamGridDbArtwork(true);
    if (isCurrentFocusableWidget(screen)) focusManager().setFocus(screen);
}

void WiiUMenuApp::clearFolderArt(std::uint32_t folderId, GameOptionsScreen::ArtworkKind kind) {
    const std::uint64_t pseudo = folderTitleId(folderId);
    clearSteamGridDbArtwork(pseudo, kind);
    if (kind == GameOptionsScreen::ArtworkKind::Logo) {
        refreshFolderLogo(folderId);
    } else if (kind == GameOptionsScreen::ArtworkKind::Hero) {
        SteamGridDbManager::clearHeroPresentation(pseudo);
        if (m_folderStore.setOverrideTitleHeroes(folderId, false))
            saveFoldersOrReport("folder_hero_clear");
    }
    folderArtChanged(folderId);
}

// What the options of that folder show, as it is now.
void WiiUMenuApp::refreshFolderOptions(std::uint32_t folderId) {
    const auto* found = m_folderStore.find(folderId);
    if (!found || !m_folderOptions) return;
    const auto& folder = *found;
    const std::uint64_t pseudo = folderTitleId(folderId);
    FolderOptionsScreen::FolderInfo info;
    info.id = folder.id;
    info.name = folder.name;
    info.itemCount = static_cast<int>(folder.titleCount());
    info.onHome = m_openFolderId == 0;
    info.groups = groupTicks(pseudo);
    info.drawLook = [this, folderId](nxui::Renderer& ren, const nxui::Rect& area, float opacity) {
        if (const auto* shown = m_folderStore.find(folderId))
            drawFolderFace(ren, area, folderId, folderStyle(folderId), shown->colorIndex, false, 0.f, opacity);
    };
    info.lookName = [this, folderId]() {
        const auto* shown = m_folderStore.find(folderId);
        std::string name = folderStyleName(folderStyle(folderId));
        return shown && !switchu::tones::s_on ? name + " \xC2\xB7 " + ColorPalette::nameOf({}, shown->colorIndex) : name;
    };
    info.hasOwnLook = [this, folderId]() {
        const auto* shown = m_folderStore.find(folderId);
        return shown && folderStyle(folderId) != m_config.folderStyle;
    };
    const auto tile = gameGridSize(pseudo, AppLayoutMode::Grid);
    if (tile.columns == 2 && tile.rows == 1) info.tileSizeIndex = 1;
    else if (tile.columns == 4 && tile.rows == 2) info.tileSizeIndex = 2;
    else if (tile.columns == 2 && tile.rows == 2) info.tileSizeIndex = 3;
    else if (tile.columns == 2 && tile.rows == 3) info.tileSizeIndex = 4;
    else info.tileSizeIndex = 0;
    info.hasCustomIcon = SteamGridDbManager::hasIcon(pseudo);
    info.hasCustomSquareCover = SteamGridDbManager::hasGridSquare(pseudo);
    info.hasCustomPoster = SteamGridDbManager::hasPoster(pseudo);
    info.hasCustomPosterWide = SteamGridDbManager::hasGridWide(pseudo);
    {
        std::error_code ec;
        info.hasCustomLogo = std::filesystem::exists(
            SteamGridDbManager::logoPath(pseudo), ec);
        ec.clear();
        info.hasCustomHero = std::filesystem::exists(
            SteamGridDbManager::heroPath(pseudo), ec);
    }
    info.hasHeroPresentation = SteamGridDbManager::hasHeroPresentation(pseudo);
    info.overrideTitleHeroes = folder.overrideTitleHeroes && info.hasCustomHero;
    info.logoFace = folder.logoFace;
    m_folderOptions->setFolder(info);
}

// And which art the open options of a game have.
void WiiUMenuApp::refreshGameOptionsArt(std::uint64_t titleId) {
    std::error_code ec;
    const bool hero = std::filesystem::exists(SteamGridDbManager::heroPath(titleId), ec);
    const bool logo = std::filesystem::exists(SteamGridDbManager::logoPath(titleId), ec);
    m_gameOptions->refreshArtworkPresence(
        hero, logo, SteamGridDbManager::hasIcon(titleId), SteamGridDbManager::hasPoster(titleId),
        SteamGridDbManager::hasGridWide(titleId), SteamGridDbManager::hasHeroPresentation(titleId),
        SteamGridDbManager::hasGridSquare(titleId));
}

void WiiUMenuApp::showFolderContextMenu(std::uint32_t folderId) {
    const auto* folder = m_folderStore.find(folderId);
    if (!folder || !m_folderOptions || !m_dialog) return;

    const std::string name = folder->name;
    const std::uint64_t folderPseudo = folderTitleId(folderId);
    refreshFolderOptions(folderId);
    m_sizePreviewTitleId = 0; // its art is read again
    m_folderOptions->setPreviewArt([this, folderPseudo](GameOptionsScreen::ArtworkKind kind) {
        return sizePreviewArt(folderPseudo, kind);
    });
    m_folderOptions->onOpen([this, folderId]() {
        if (m_folderOptions) m_folderOptions->hide();
        m_navigator.resetToHome();
        requestOpenFolder(folderId);
    });
    m_folderOptions->onRename([this, folderId]() {
        if (m_folderOptions) m_folderOptions->hide();
        m_navigator.resetToHome();
        renameFolder(folderId);
    });
    m_folderOptions->onMove([this, folderId]() {
        if (m_folderOptions) m_folderOptions->hide();
        m_navigator.resetToHome();
        if (!focusTitle(folderTitleId(folderId))) return;
        if (auto* focused = m_grid->focusManager().current())
            focusManager().setFocus(focused);
        enterEditMode();
        m_audio.playSfx(Sfx::Activate);
    });
    m_folderOptions->onOpenLook([this, folderId]() {
        if (const auto* now = m_folderStore.find(folderId)) openFolderLook(folderId, folderStyle(folderId), now->colorIndex);
    });
    m_folderOptions->onResetLook([this, folderId]() {
        if (const auto* now = m_folderStore.find(folderId)) setFolderLook(folderId, m_config.folderStyle, now->colorIndex);
        m_audio.playSfx(Sfx::ConfirmPositive);
    });
    m_folderOptions->onGroupChange([this, folderId](int group, bool in) { setInGroup(folderTitleId(folderId), group, in); });
    m_folderOptions->onTileSizeChange([this, folderId](int sizeIndex) {
        const std::uint64_t pseudo = folderTitleId(folderId);
        switchu::widgets::WidgetSize requested{1, 1};
        switch (sizeIndex) {
            case 1: requested = {2, 1}; break;
            case 2: requested = {4, 2}; break;
            case 3: requested = {2, 2}; break;
            case 4: requested = {2, 3}; break;
            default: break;
        }
        m_gameSizes[pseudo] = requested;
        if (switchu::widgets::isLandscapeWideGameTile(requested)
            || switchu::widgets::isTallPosterGameTile(requested)) {
            dropGameArtwork(pseudo);
            ensureGameArtwork(pseudo);
        } else {
            dropGameArtwork(pseudo);
        }
        const auto moves = settleResizedTile(pseudo);
        saveMenuLayout();
        if (m_folderOptions) m_folderOptions->hide();
        m_navigator.resetToHome();
        if (m_openFolderId != 0) {
            m_folderOriginStale = true; // its tile is another one now
            return;
        }
        applyDisplayModel(buildRootFolderModel(), pseudo, false);
        for (const auto& [previous, current] : moves)
            m_grid->animateDisplacedTile(previous, current);
        m_iconStreamer.reloadTitle(pseudo, m_grid->currentPage(),
                                   m_grid->iconsPerPage(),
                                   app().gpu(), app().renderer(),
                                   m_grid->allIcons());
        applyFolderCoversToIcons();
        showFocusedSteamGridDbArtwork(true);
    });
    m_folderOptions->onSelectArtwork([this, folderId, name](GameOptionsScreen::ArtworkKind kind) {
        openSteamGridDbPickerForTitle(folderTitleId(folderId), name, kind, name);
    });
    m_folderOptions->onLogoFaceChange([this, folderId](bool enabled) {
        auto* folder = m_folderStore.find(folderId);
        if (!folder || folder->logoFace == enabled)
            return;
        folder->logoFace = enabled;
        if (!saveFoldersOrReport("folder_logo_face"))
            return;
        refreshFolderLogo(folderId);
    });
    m_folderOptions->onClearArtwork([this, folderId](GameOptionsScreen::ArtworkKind kind) { clearFolderArt(folderId, kind); });
    m_folderOptions->onCustomizeHero([this, folderId, name]() {
        openHeroCustomize(folderTitleId(folderId), name);
    });
    m_folderOptions->onClearHeroPresentation(
        [this, folderId]() {
            SteamGridDbManager::clearHeroPresentation(folderTitleId(folderId));
            SteamGridDbManager::clearHeroDecodeCaches(folderTitleId(folderId));
            folderArtChanged(folderId);
            if (m_folderOptions)
                m_folderOptions->requestToast(nxui::I18n::instance().tr(
                    "game.steamgriddb.hero_presentation_cleared",
                    "Hero crop reset to default."), 2.6f);
        });
    m_folderOptions->onOverrideTitleHeroesChange(
        [this, folderId](bool enabled) {
            if (!m_folderStore.setOverrideTitleHeroes(folderId, enabled)
                || !saveFoldersOrReport("folder_override_heroes"))
                return;
            folderArtChanged(folderId);
        });
    m_folderOptions->onDelete([this, folderId, name]() {
        auto& local = nxui::I18n::instance();
        m_dialogReturnFocus = m_folderOptions.get();
        m_dialog->show(local.tr("folder.delete", "Delete folder"),
                       local.tr("folder.delete_desc", "Games inside will return to HOME."),
                       {
                           {local.tr("button.cancel", "Cancel"), {}, true},
                           {local.tr("button.delete", "Delete"), [this, folderId]() {
                               if (m_openFolderId == folderId) {
                                   closeFolder(false, false);
                                   if (m_folderZoom) m_folderZoom->hide();
                               }
                               invalidateFolderPeekComposite(folderId);
                               m_folderStore.remove(folderId);
                               if (!saveFoldersOrReport("delete")) return;
                               const auto pseudo = folderTitleId(folderId);
                               m_gameSizes.erase(pseudo);
                               leaveGroups(pseudo);
                               dropGameArtwork(pseudo);
                               std::replace(m_layoutSlots.begin(), m_layoutSlots.end(),
                                            pseudo, std::uint64_t{0});
                               std::replace(m_portraitLayoutSlots.begin(),
                                            m_portraitLayoutSlots.end(),
                                            pseudo, std::uint64_t{0});
                               m_layoutDirty = true;
                               saveMenuLayout();
                               if (m_folderOptions) m_folderOptions->hide();
                               m_navigator.resetToHome();
                               applyDisplayModel(buildRootFolderModel(), 0, false);
                               m_audio.playSfx(Sfx::ConfirmPositive);
                           }, true}
                       }, 0, {});
        focusManager().setFocus(m_dialog.get());
    });

    m_audio.playSfx(Sfx::ModalShow);
    m_folderOptionsId = folderId;
    m_navigator.navigate(switchu::navigation::Route::FolderOptions);
    m_folderOptions->show();
    focusManager().setFocus(m_folderOptions.get());
}
#endif

AppletButton* WiiUMenuApp::panelButtonAt(float x, float y) const {
    if (m_openFolderId != 0) return nullptr; // the panel is away in folders
    for (const auto* side : {&m_sidebar.leftButtons(), &m_sidebar.rightButtons()})
        for (const auto& btn : *side)
            if (btn && btn->isVisible() && btn->hitTest(x, y)) return btn.get();
    return nullptr;
}

// Carrying a panel button by touch: a tap on another one takes it to that
// place, a tap on itself or anywhere else puts it down there (A).
void WiiUMenuApp::handleSidebarMoveTouch() {
    auto& input = app().input();
    if (input.touchDown()) m_touchMoveSeen = true;
    if (!input.touchUp() || !m_touchMoveSeen) return;
    m_touchMoveSeen = false;
    const float dx = input.touchDeltaX(), dy = input.touchDeltaY();
    if (dx * dx + dy * dy > 400.f) return;
    AppletButton* target = panelButtonAt(input.touchX(), input.touchY());
    if (!target || target == m_sidebarMoving) {
        finishSidebarMove(true);
        return;
    }
    // Places in panel order: left top..bottom, then right top..bottom.
    const auto place = [this](const AppletButton* b) {
        const auto& l = m_sidebar.leftButtons();
        const auto& r = m_sidebar.rightButtons();
        for (std::size_t i = 0; i < l.size(); ++i) if (l[i].get() == b) return static_cast<int>(i);
        for (std::size_t i = 0; i < r.size(); ++i) if (r[i].get() == b) return 100 + static_cast<int>(i);
        return -1;
    };
    const int goal = place(target);
    bool moved = false;
    for (int guard = 0; guard < 24; ++guard) {
        const int at = place(m_sidebarMoving);
        if (at == goal || at < 0) break;
        if (!m_sidebar.moveButton(m_sidebarMoving, at < goal ? 1 : -1)) break;
        moved = true;
    }
    if (!moved) return;
    m_audio.playSfx(Sfx::Navigate);
    syncSidebarColumns(false);
    updateCursor();
}

void WiiUMenuApp::handleTouch() {
    constexpr float kSwipeThreshold = 80.f;
    constexpr float kLongPressThreshold = 0.55f;
    constexpr float kLongPressMoveThreshold = 18.f;
    constexpr float kLineDragSlop = 18.f;

    auto& input = app().input();
    if (m_sidebarMoving) {
        handleSidebarMoveTouch(); // nothing under it reacts meanwhile
        return;
    }
    m_touchMoveSeen = false;

    auto hitProfileLock = [this](float x, float y) {
        return m_profileLock && m_profileLock->isVisible() && m_profileLock->hitTest(x, y);
    };

    auto syncLineDragFocus = [this]() {
        if (!m_grid || !m_grid->isDynamicLine())
            return;
        const int nearest = m_grid->nearestFocusableToLineOffset();
        if (nearest < 0)
            return;
        const auto& icons = m_grid->allIcons();
        if (nearest >= static_cast<int>(icons.size()) || !icons[static_cast<std::size_t>(nearest)])
            return;
        auto* icon = icons[static_cast<std::size_t>(nearest)].get();
        if (focusManager().current() == icon)
            return;
        // wireFocusCallback syncs grid focus + icon streamer; mute Navigate
        // so a long swipe does not chirp on every title.
        m_suppressNextNavigateSfx = true;
        focusManager().setFocus(icon);
    };

    auto focusTouchedIcon = [this](int localHit) -> GlossyIcon* {
        if (!m_grid || localHit < 0)
            return nullptr;

        // IconGrid::hitTest already returns a global index in single-row mode
        // (the whole row is one list), but a page-local one in grid mode.
        const int global = m_grid->isDynamicLine()
            ? localHit
            : m_grid->currentPage() * m_grid->iconsPerPage() + localHit;
        if (m_editMode) {
            m_editTargetIndex = global;
            // A big tile hangs centred on the finger: it lands where it is
            // drawn, not with its corner under the finger. Folders take what
            // the finger points at.
            if (m_editGhostTouchFollow && m_editGhostIcon && !m_grid->isDynamicLine()
                && resolveEditFolderDropAnchor(global) < 0) {
                const int anchor = m_grid->spanAnchorAt(
                    m_editGhostTouchPos, m_editGhostIcon->gridSpanColumns(),
                    m_editGhostIcon->gridSpanRows());
                if (anchor < m_model.count() && resolveEditFolderDropAnchor(anchor) < 0)
                    m_editTargetIndex = anchor;
            }
        }
        if (!m_grid->focusGlobalIndex(global))
            return nullptr;

        auto* cur = m_grid->focusManager().current();
        if (!cur)
            return nullptr;

        focusManager().setFocus(cur);
        if (m_cursor) {
            nxui::Rect cursorRect = cur->focusRect();
            if (m_editMode && m_editGhostIcon) {
                const int folderAnchor = resolveEditFolderDropAnchor(global);
                if (folderAnchor >= 0
                    && m_editHeldTitleId != 0
                    && !isFolderTitleId(m_editHeldTitleId)
                    && !switchu::widgets::isWidgetTitleId(m_editHeldTitleId)) {
                    const AppEntry& folder = m_model.at(folderAnchor);
                    cursorRect = m_grid->gridSpanRect(
                        folderAnchor,
                        std::max(1, folder.widgetColumns),
                        std::max(1, folder.widgetRows));
                } else {
                    cursorRect = m_grid->gridSpanRect(m_editTargetIndex, *m_editGhostIcon);
                }
            }
            m_cursor->moveTo(cursorRect.expanded(4.f), 0.f);
            m_cursor->setVisible(true);
        } else {
            updateCursor();
        }

        if (!isEditableIcon(cur))
            return nullptr;
        return static_cast<GlossyIcon*>(cur);
    };

    if (input.touchDown()) {
        float tx = input.touchX();
        float ty = input.touchY();

        m_touchArrowLeft = m_touchArrowRight = false;
        m_touchDeletePage = false;
        m_touchBattery = false;
        m_touchNetwork = false;
        m_touchGroup = false;
        m_touchMusicChip = false;
        m_touchLayoutFlip = false;
        m_touchOrientationBtn = false;
        m_touchPanel = nullptr; // one left over from a press the menu took
        m_touchPanelHeld = false;
        if (m_arrowAnimLeft.show > 0.5f && pageArrowRect(true).expanded(12.f).contains(tx, ty)) {
            m_touchArrowLeft = true;
            m_touchHitIndex = -1;
            return;
        }
        if (m_arrowAnimRight.show > 0.5f && pageArrowRect(false).expanded(12.f).contains(tx, ty)) {
            m_touchArrowRight = true;
            m_addPageTouchHold = m_addPageMode;
            m_touchHitIndex = -1;
            return;
        }
        if (m_deletePageShow > 0.5f && deletePageButtonRect().expanded(10.f).contains(tx, ty)) {
            m_touchDeletePage = true;
            m_touchHitIndex = -1;
            return;
        }

        // A panel button: taps are the framework's (focus, then open); a long
        // press opens its menu, as + does.
        m_touchPanel = m_editMode ? nullptr : panelButtonAt(tx, ty);
        m_touchPanelHeld = false;
        if (m_touchPanel) {
            m_touchHitIndex = -1;
            return;
        }

        if (m_musicChip && m_musicChip->isVisible() && m_musicChip->hitTest(tx, ty)) {
            m_touchMusicChip = true;
            m_touchHitIndex = -1;
            return;
        }

        if (groupSwitchAvailable() && m_pageIndicator->isVisible()
            && m_pageIndicator->rect().expanded(10.f).contains(tx, ty)) {
            m_touchGroup = true;
            m_touchHitIndex = -1;
            return;
        }

        if (m_network && m_network->isVisible() && m_network->hitTest(tx, ty)) {
            m_touchNetwork = true;
            m_touchHitIndex = -1;
            return;
        }

        // The battery opens Quick Settings.
        if (m_battery && m_battery->isVisible() && m_battery->hitTest(tx, ty)
            && m_topHud && m_topHud->isVisible()) {
            m_touchBattery = true;
            m_touchHitIndex = -1;
            return;
        }

        // Change View sits in the top HUD — claim the tap so an open-folder
        // outside dismiss does not steal it.
        if (m_layoutFlip && m_layoutFlip->isVisible()
            && m_layoutFlip->hitTest(tx, ty)) {
            m_touchLayoutFlip = true;
            m_touchHitIndex = -1;
            return;
        }
        if (m_orientationBtn && m_orientationBtn->isVisible()
            && m_orientationBtn->hitTest(tx, ty)) {
            m_touchOrientationBtn = true;
            m_touchHitIndex = -1;
            return;
        }

        m_touchProfileLock = hitProfileLock(tx, ty);
        m_touchProfileLockWasFocused = m_touchProfileLock &&
            focusManager().current() == m_profileLock.get();
        if (m_touchProfileLock) {
            m_touchHitIndex = -1;
            m_touchOnFocused = false;
            m_touchEditDragActive = false;
            m_editGhostTouchFollow = false;
            return;
        }

        int hit = m_grid->hitTest(tx, ty);
        m_touchHitIndex = hit;
        m_touchOnFocused = false;
        m_touchEditDragActive = false;
        m_editGhostTouchFollow = false;
        if (hit >= 0) {
            auto icons = m_grid->pageIcons();
            if (hit < (int)icons.size())
                m_touchOnFocused = (icons[hit] == focusManager().current());
        }
    }

    if (input.isTouching() && m_addPageTouchHold &&
        !pageArrowRect(false).expanded(20.f).contains(input.touchX(), input.touchY())) {
        m_addPageTouchHold = false;
    }

    // Single-row: horizontal drag scrolls the carousel title-by-title. Grid
    // swipes still page-flip on release (below). ZL/ZR keep half-page jumps.
    // Use grid layoutMode (not only m_appLayoutMode) so folder/prefetch
    // presentation stays in sync with what is on screen.
    if (input.isTouching()
        && !m_editMode
        && m_grid
        && m_grid->isDynamicLine()
        && !m_grid->isLayoutMorphing()
        && m_layoutTransition.kind == LayoutTransitionKind::Idle
        && !m_touchArrowLeft && !m_touchArrowRight
        && !m_touchBattery && !m_touchNetwork && !m_touchGroup && !m_touchLayoutFlip && !m_touchOrientationBtn
        && !m_touchProfileLock
        && !m_touchPanel
        && !m_touchDeletePage) {
        const float dx = input.touchDeltaX();
        const float dy = input.touchDeltaY();
        const bool inLineBand = m_grid->contentRect().contains(input.touchX(),
                                                               input.touchY())
            || m_touchHitIndex >= 0
            || m_grid->rect().contains(input.touchX(), input.touchY());
        if (!m_grid->isLineDragActive()
            && inLineBand
            && std::abs(dx) > kLineDragSlop
            && std::abs(dx) > std::abs(dy) * 1.2f) {
            m_grid->beginLineDrag();
            DebugLog::log("[touch] line-drag begin dx=%.1f hit=%d",
                          dx, m_touchHitIndex);
        }
        if (m_grid->isLineDragActive()) {
            m_grid->dragLineToTouchDelta(dx);
            syncLineDragFocus();
        }
    }

    if (input.isTouching() && m_touchPanel && !m_touchPanelHeld
        && std::abs(input.touchDeltaX()) <= kLongPressMoveThreshold
        && std::abs(input.touchDeltaY()) <= kLongPressMoveThreshold
        && input.touchDuration() >= kLongPressThreshold) {
        m_touchPanelHeld = true;
        if (m_sidebar.isPanelButton(m_touchPanel)) { // not rebuilt meanwhile
            focusManager().setFocus(m_touchPanel);
            showSidebarMenu(m_touchPanel);
        }
    }

    if (input.isTouching() && m_touchHitIndex >= 0) {
        float dx = input.touchDeltaX();
        float dy = input.touchDeltaY();

        if (!m_editMode
            && !(m_grid && m_grid->isLineDragActive())
            && std::abs(dx) <= kLongPressMoveThreshold
            && std::abs(dy) <= kLongPressMoveThreshold
            && input.touchDuration() >= kLongPressThreshold)
        {
            if (auto* icon = focusTouchedIcon(m_touchHitIndex)) {
                enterEditMode();
                if (m_editMode) {
                    m_touchEditDragActive = true;
                    m_editGhostTouchFollow = true;
                    m_editGhostTouchPos = {input.touchX(), input.touchY()};
                    m_audio.playSfx(Sfx::Activate);
                    m_editGhostTargetRect = m_grid->gridSpanRect(m_editTargetIndex, *m_editGhostIcon);
                }
            }
        }

        if (m_editMode && m_touchEditDragActive) {
            // The dragged tile follows the finger; the slot under it is still
            // tracked so the drop target and cursor update as before.
            m_editGhostTouchFollow = true;
            m_editGhostTouchPos = {input.touchX(), input.touchY()};
            // While the grid swaps to the folder opened by the hover timer the
            // hits still belong to the root model, so skip slot tracking until
            // the folder model is live.
            int dragHit = m_editDragFolderOpenWait > 0.f
                ? -1 : m_grid->hitTest(input.touchX(), input.touchY());
            if (dragHit >= 0)
                focusTouchedIcon(dragHit);
            else
                updateCursor();
        }
    }

    if (input.touchUp()) {
        if (m_touchPanel) {
            m_touchPanel = nullptr; // a tap was the framework's
            m_touchPanelHeld = false;
            return;
        }
        if (m_touchDeletePage) {
            m_touchDeletePage = false;
            if (deletePageAvailable() &&
                deletePageButtonRect().expanded(10.f).contains(input.touchX(), input.touchY()))
                showDeletePageDialog();
            return;
        }

        if (m_touchMusicChip) {
            m_touchMusicChip = false;
            if (std::abs(input.touchDeltaX()) < 20.f && std::abs(input.touchDeltaY()) < 20.f &&
                m_musicChip && m_musicChip->isVisible() &&
                m_musicChip->hitTest(input.touchX(), input.touchY())) {
                focusManager().setFocus(m_musicChip.get());
                m_musicChip->activate();
            }
            return;
        }

        if (m_touchBattery) {
            m_touchBattery = false;
            float dx = input.touchDeltaX();
            float dy = input.touchDeltaY();
            if (std::abs(dx) < 20.f && std::abs(dy) < 20.f
                && m_battery && m_battery->isVisible()
                && m_battery->hitTest(input.touchX(), input.touchY())) {
                m_battery->activate();
            }
            return;
        }

        // The name of the group: the next one, as R.
        if (m_touchGroup) {
            m_touchGroup = false;
            if (std::abs(input.touchDeltaX()) < 20.f && std::abs(input.touchDeltaY()) < 20.f
                && groupSwitchAvailable())
                nextGroup();
            return;
        }

        // Wi-Fi's pill: the console's own screen to connect (or test it).
        if (m_touchNetwork) {
            m_touchNetwork = false;
            if (std::abs(input.touchDeltaX()) < 20.f && std::abs(input.touchDeltaY()) < 20.f
                && m_network->hitTest(input.touchX(), input.touchY())) {
                focusManager().setFocus(m_network.get());
                m_network->activate();
            }
            return;
        }

        if (m_touchLayoutFlip) {
            // Claimed so open-folder outside-dismiss does not fire. FocusManager
            // already activates Change View (activateOnFirstTouch) — do not
            // activate again or the view toggles twice and looks stuck.
            m_touchLayoutFlip = false;
            return;
        }
        if (m_touchOrientationBtn) {
            m_touchOrientationBtn = false;
            return;
        }

        if (m_touchArrowLeft || m_touchArrowRight) {
            const bool left = m_touchArrowLeft;
            const bool wasAddHold = m_addPageTouchHold;
            m_touchArrowLeft = m_touchArrowRight = false;
            m_addPageTouchHold = false;
            if (!wasAddHold &&
                pageArrowRect(left).expanded(12.f).contains(input.touchX(), input.touchY()))
                flipPage(left ? -1 : +1);
            return;
        }

        if (m_touchProfileLock) {
            float dx = input.touchDeltaX();
            float dy = input.touchDeltaY();
            m_touchProfileLock = false;
            if (std::abs(dx) < 20.f && std::abs(dy) < 20.f &&
                hitProfileLock(input.touchX(), input.touchY()))
            {
                focusManager().setFocus(m_profileLock.get());
                if (!m_touchProfileLockWasFocused)
                    m_profileLock->activate();
            }
            m_touchProfileLockWasFocused = false;
            return;
        }

        if (m_editMode && m_touchEditDragActive) {
            const bool folderSwapPending = m_editDragFolderOpenWait > 0.f;
            bool changed = activateEditModeTarget();
            // A release with no resolvable target (the hover-opened folder is
            // still swapping in) must not leave move mode armed on a floating
            // ghost: a touch user has no way to grab it again. Put it back.
            if (!changed && folderSwapPending && m_editMode)
                exitEditMode();
            m_audio.playSfx(changed ? Sfx::ConfirmPositive : Sfx::ModalHide);
            m_touchHitIndex = -1;
            m_touchEditDragActive = false;
            m_editGhostTouchFollow = false;
            m_editDragEdgeDir = 0;
            m_editDragEdgeHold = 0.f;
            m_editDragFolderHold = 0.f;
            m_editDragFolderOpenWait = 0.f;
            return;
        }

        if (m_grid && m_grid->isLineDragActive()) {
            const int settled = m_grid->endLineDrag();
            DebugLog::log("[touch] line-drag end settled=%d", settled);
            if (settled >= 0) {
                if (auto* focused = m_grid->focusManager().current()) {
                    if (focusManager().current() != focused) {
                        m_suppressNextNavigateSfx = true;
                        focusManager().setFocus(focused);
                    }
                }
                syncSteamGridDbLogoArea();
                showFocusedSteamGridDbArtwork(false);
                updateCursor();
                m_audio.playSfx(Sfx::Navigate);
            }
            m_touchHitIndex = -1;
            m_touchEditDragActive = false;
            return;
        }

        float dx = input.touchDeltaX();
        float dy = input.touchDeltaY();
        // Grid: swipe flips pages. Single-row is handled by line-drag above —
        // do not half-page-jump on release (that was the jumpy feel).
        if (!(m_grid && m_grid->isDynamicLine())
            && std::abs(dx) > kSwipeThreshold
            && std::abs(dx) > std::abs(dy) * 1.5f) {
            DebugLog::log("[touch] grid swipe flip dx=%.1f", dx);
            flipPage(dx < 0 ? 1 : -1);
        } else if (m_openFolderId != 0
                   && m_touchHitIndex < 0
                   && !m_touchLayoutFlip
                   && !m_touchOrientationBtn
                   && std::abs(dx) < 20.f && std::abs(dy) < 20.f
                   && m_grid
                   && m_grid->hitTest(input.touchX(), input.touchY()) < 0
                   && !(m_layoutFlip && m_layoutFlip->isVisible()
                        && m_layoutFlip->hitTest(input.touchX(), input.touchY()))
                   && !(m_orientationBtn && m_orientationBtn->isVisible()
                        && m_orientationBtn->hitTest(input.touchX(), input.touchY()))) {
            // Tap anywhere that isn't an icon / Change View (dimmed margins,
            // empty gaps) to leave - mirrors B, including edit-mode keep-move.
            closeFolder(m_editMode, true);
        }
        m_touchHitIndex = -1;
        m_touchEditDragActive = false;
    }
}

#ifdef SWITCHU_MENU
void WiiUMenuApp::handleSystemAction(SysAction a) {
    switch (a) {
        case SysAction::HomeDismiss: {
            // Physical HOME while already browsing the menu.
            DebugLog::log("[pump] HomeDismiss -> close folder/overlays");
            m_launcher.setAppHasForeground(false);
            // On the lock screen HOME is one more button towards unlocking, and
            // must not close whatever is open behind it.
            if (m_lockScreenActive) {
                registerLockPress(kLockPressHome);
                break;
            }
            // Like the stock HOME menu: with nothing left to dismiss, HOME goes
            // back to the suspended game instead of doing nothing.
            // Keep folder-open as a dismiss step first — resume from inside a
            // folder would leave the folder open on return and bake folder UI
            // into the leave splash.
            const std::uint64_t suspendedId = m_launcher.suspendedTitleId();
            if (suspendedId != 0 && m_openFolderId == 0 && !m_editMode &&
                m_navigator.route() == switchu::navigation::Route::Home &&
                focusRoot() == &rootBox() &&
                !(m_launchAnim && m_launchAnim->isPlaying())) {
                const AppEntry* suspended = m_model.findByTitleId(suspendedId);
                DebugLog::log("[pump] HomeDismiss -> resume suspended title 0x%016lX",
                              static_cast<unsigned long>(suspendedId));
                resumeSuspendedApplication(suspendedId, suspended ? suspended->title : std::string());
                break;
            }
            const std::uint32_t folderBefore = m_openFolderId;
            closeActiveOverlays(true);
            if (folderBefore != 0) {
                // Land on the folder tile — never focusTitle(inner game) or the
                // folder reopens and the frosted dim stacks.
                focusTitle(folderTitleId(folderBefore));
            }
            showFocusedSteamGridDbArtwork(true);
            break;
        }
        case SysAction::OperationModeChanged: {
            // Prefer daemon-forwarded mode (payload path). Fallback query is
            // often stale — library applet rarely processes msg=30 itself.
            DebugLog::log("[display] OperationModeChanged -> apply layer fit mode=%d",
                          m_lastOperationMode);
            switchu::menu::applyScreenUnderscan(m_lastOperationMode);
            applyHomeOrientationState(false);
            break;
        }
        case SysAction::HomeButton: {
            DebugLog::log("[pump] HomeButton -> UI update");
            m_launcher.setAppHasForeground(false);

            std::uint64_t returnFocusId = m_launcher.suspendedTitleId();
            if (returnFocusId == 0 && m_grid) {
                if (auto* focused = m_grid->focusManager().current();
                    focused && focused->tag() == "glossy_icon")
                    returnFocusId = static_cast<GlossyIcon*>(focused)->titleId();
            }
            m_widgetStore.updateRecentDuration(static_cast<std::int64_t>(std::time(nullptr)));
            m_threadPool.submit(m_widgetStore.saveTask());
            askRecentPlaytime();
            // Keep an already-open folder — closing+refocus was reopening it and
            // stacking FolderBackdrop dims on every HOME-from-title return.
            closeActiveOverlays(false);
            resumeMenuMusicAfterReturn();
            // The game just left changes what the widgets say: at once.
            m_widgetSecond = 0;
            for (auto& entry : m_playStats) entry.second.stale = true;
            markSuspendedIcon(m_launcher.suspendedTitleId());
            focusTitle(returnFocusId);
            break;
        }
        default:
            break;
    }
}
#endif

void WiiUMenuApp::updateCursor() {
    if (!m_cursor)
        return;
    // A menu, or a whole page on the move: no ring on any one tile. Quick
    // Settings draws its own (a dialog over it handed focus back to it, and the
    // ring went round the whole panel).
    if (menuOverHome() || m_pageMoveMode
        || (m_quickSettings && m_quickSettings->isActive())) {
        m_cursor->setVisible(false);
        return;
    }
    if ((m_grid && m_grid->isTransitioning()) ||
        (m_folderZoom && m_folderZoom->isPlaying())) {
        m_cursor->setVisible(false); // it would sit at the landing spot
        return;
    }
    if (m_navigator.route() != switchu::navigation::Route::Home ||
        (m_dialog && m_dialog->isActive()) ||
        (m_progressDialog && m_progressDialog->isActive()) ||
        (m_userSelect && m_userSelect->isActive()))
        return;

    nxui::Widget* cur = m_sidebarMoving ? m_sidebarMoving : focusManager().current();
    if (cur) {
        const bool morphing = m_grid && m_grid->isLayoutMorphing();
        const bool morphJustEnded = m_wasLayoutMorphing && !morphing;
        m_wasLayoutMorphing = morphing;
        const bool movingLineFocus = m_grid
                                  && (m_grid->isDynamicLine() || morphing)
                                  && cur->tag() == "glossy_icon";
        // Single-row keeps the outline ring: centred scale alone is not a
        // focus cue (chrome above can own focus while a tile stays large).
        // Grid 2x3 / 4x2 (and 2x1) need the same outside-fit: focusScale grows
        // the drawn card past focusRect, so a pre-padded ring reads inset.
        nxui::Rect fr = movingLineFocus
            ? m_grid->focusedDisplayRect()
            : cur->focusRect();
        float corner = m_theme.cursorCornerRadius;
        const bool glossyFocus = cur->tag() == "glossy_icon";
        bool outsideFitCursor = movingLineFocus;
        if (!outsideFitCursor && glossyFocus && !m_editMode) {
            auto* icon = static_cast<GlossyIcon*>(cur);
            const int cols = icon->gridSpanColumns();
            const int rows = icon->gridSpanRows();
            // 2x2 too: its 7.5% focus growth is more than the 4 px pad, so
            // the ring landed on the cover art instead of the frame.
            outsideFitCursor =
                icon->hasTallFace() || icon->hasWideFace()
                || (cols >= 2 && rows >= 2)
                || (m_grid && m_grid->cartridgeAmount(*icon) > 0.5f);
        }
        if (m_editMode && m_editGhostIcon && m_grid) {
            const int folderAnchor = resolveEditFolderDropAnchor(m_editTargetIndex);
            if (folderAnchor >= 0
                && m_editHeldTitleId != 0
                && !isFolderTitleId(m_editHeldTitleId)
                && !switchu::widgets::isWidgetTitleId(m_editHeldTitleId)) {
                // Nestable game over a multi-cell folder: frame the whole folder.
                const AppEntry& folder = m_model.at(folderAnchor);
                fr = m_grid->gridSpanRect(folderAnchor,
                                          std::max(1, folder.widgetColumns),
                                          std::max(1, folder.widgetRows));
            } else {
                fr = m_grid->gridSpanRect(m_editTargetIndex, *m_editGhostIcon);
            }
            outsideFitCursor = false;
        } else if (outsideFitCursor && glossyFocus) {
            // GlossyIcon also applies focusScale at draw time; without it the
            // blue ring sits inside tall/wide tiles (same as single-row posters).
            // Grid only calls updateCursor on focus-change (not every frame), so
            // use the focus-scale *target* — value is still ~1.0 on the gain
            // frame and would lock an inset ring while the tile eases to 1.075.
            auto* icon = static_cast<GlossyIcon*>(cur);
            const float fs = std::max(icon->focusScaleValue(),
                                      icon->focusScaleTarget());
            if (fs > 1.001f) {
                const float w = fr.width * fs;
                const float h = fr.height * fs;
                fr.x += (fr.width - w) * 0.5f;
                fr.y += (fr.height - h) * 0.5f;
                fr.width = w;
                fr.height = h;
            }
            corner = icon->cornerRadius();
            if (m_grid && !icon->isCardCase() && m_grid->cartridgeAmount(*icon) > 0.5f)
                corner = GlossyIcon::shellRadius(m_grid->shellOf(*icon), corner, fr.width);
        }
        // The app carousel already owns the motion curve; attaching the ring
        // directly avoids a second easing curve that would visibly lag behind.
        // Snap after morph so a remapped grid cell never eases in from the
        // carousel's far-right ghost position.
        const bool carouselScrolling = movingLineFocus
                                    && (morphing || m_grid->isDynamicLineScrolling());
        const bool snap = m_snapHomeFocus || m_leaveCaptureLockCursor
                       || m_forceCursorTeleport
                       || carouselScrolling || morphJustEnded;
        // ponytail: 0.1 s (scaled up to ~2.8x for far jumps) is the console
        // HOME's snap; 0.2 s read as lag behind every press.
        const float dur = snap ? 0.f : 0.1f;
        if (outsideFitCursor) {
            // Card rect only — SelectionCursor expands outward like the green
            // suspended ring (no pre-pad that insets into poster/wide art).
            m_cursor->moveTo(fr, corner, dur);
        } else {
            m_cursor->moveTo(fr.expanded(4.f), dur);
        }
        m_cursor->setVisible(true);
        if (m_snapHomeFocus)
            m_snapHomeFocus = false;
        if (m_grid && m_grid->isDynamicLine())
            syncSteamGridDbLogoArea();
    } else {
        m_wasLayoutMorphing = false;
        m_cursor->setVisible(false);
        m_snapHomeFocus = false;
    }
}
