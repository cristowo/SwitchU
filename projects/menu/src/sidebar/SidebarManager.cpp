#include "SidebarManager.hpp"
#include "PanelOrder.hpp"
#include "core/UiMetrics.hpp"
#include "core/DebugLog.hpp"
#include "icons/IconPackManager.hpp"
#include "widgets/AdaptiveIconLoad.hpp"
#include <switchu/control_cache.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/Input.hpp>
#include <nxui/core/Animation.hpp>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <system_error>
#include <algorithm>
#include <array>

namespace {

constexpr int kSidebarIconCount = 6;
constexpr float kSidebarButtonSize = 70.f;
constexpr float kSidebarColumnGap = 16.f;
constexpr float kSidebarMarginX = ui::kMargin;
constexpr float kDynamicStripButtonSize = 56.f; // portrait: 5 + 5 must fit 720
constexpr float kDynamicStripGap = 10.f;
constexpr float kDynamicStripY = 98.f; // own row under the 90px HUD
// Mirrors IconGrid::kLayoutMorphDuration so chrome and tiles land together.
constexpr float kSidebarGlideDuration = 0.40f;
// Tiny cascade across the six buttons: reads as one gesture, not six snaps.
constexpr float kSidebarGlideStagger = 0.022f;

bool pathExists(const std::string& path) {
    std::error_code ec;
    return std::filesystem::exists(path, ec);
}

std::string joinPath(const std::string& base, const std::string& name) {
    if (base.empty())
        return name;
    if (base.back() == '/')
        return base + name;
    return base + "/" + name;
}

} // namespace


void SidebarManager::setCanvasSize(float width, float height) {
    const float nextW = width > 0.f ? width : 1280.f;
    const float nextH = height > 0.f ? height : 720.f;
    const bool sizeChanged = std::abs(nextW - m_canvasW) > 0.5f
        || std::abs(nextH - m_canvasH) > 0.5f;
    m_canvasW = nextW;
    m_canvasH = nextH;
    // Re-place for a real canvas change. Snap — orientation flips already
    // teleport the rest of HOME; gliding sidebars here reads as a fly-in.
    if (sizeChanged && (!m_leftButtons.empty() || !m_rightButtons.empty()))
        setDynamicLineLayout(m_dynamicLine, false);
}

void SidebarManager::build(nxui::GpuDevice& gpu, nxui::Renderer& ren,
                           const std::string& assetsBase,
                           const Actions& actions) {
    const float btnSize = kSidebarButtonSize;
    const float gap = kSidebarColumnGap;
    const float leftX = kSidebarMarginX;
    const float rightX = m_canvasW - kSidebarMarginX - btnSize;
    const float totalH = 3 * btnSize + 2.f * gap;
    float startY = m_canvasH * 0.5f - totalH * 0.5f;

    m_leftButtons.clear();
    m_rightButtons.clear();
    m_settingsButton = nullptr;
    m_themeShopButton = nullptr;
    m_albumButton    = nullptr;
    m_buttonGlides.clear();
    m_layoutArranged = false;
    m_anims.clear();
    m_icons.clear();
    m_icons.resize(kSidebarIconCount);
    invalidateAssetsCache();

    auto makeBtn = [](nxui::Texture* tex, const std::string& labelKey,
                      const std::string& fallback, std::function<void()> action) {
        auto btn = std::make_shared<AppletButton>();
        btn->setIcon(tex);
        btn->setLabelKey(labelKey, fallback);
        btn->setAccessibilityLabel(fallback);
        btn->setAccessibilityRole(nxui::I18n::instance().tr("accessibility.roles.button", "button"));
        btn->setAccessibilityHint(nxui::I18n::instance().tr("accessibility.hints.open", "A to open."));
        btn->setOnActivate(std::move(action));
        btn->setFocusable(true);
        return btn;
    };

    // By icon index (kSidebarIconFiles): album, mii, controllers, sleep, themes, settings.
    m_onStartMove = actions.onStartMove;
    m_builtins[0] = makeBtn(&m_icons[0], "sidebar.album", "Album", actions.onAlbum);
    m_builtins[1] = makeBtn(&m_icons[1], "sidebar.mii_editor", "Mii Editor", actions.onMiiEditor);
    m_builtins[2] = makeBtn(&m_icons[2], "sidebar.controllers", "Controllers", actions.onControllers);
    m_builtins[3] = makeBtn(&m_icons[3], "sidebar.sleep", "Sleep", actions.onSleep);
    m_builtins[4] = makeBtn(&m_icons[4], "sidebar.theme_shop", "Theme Shop", actions.onMiiverse);
    m_builtins[5] = makeBtn(&m_icons[5], "sidebar.settings", "Settings", actions.onSettings);
    m_albumButton = m_builtins[0].get();
    m_themeShopButton = m_builtins[4].get();
    m_settingsButton = m_builtins[5].get();
    for (auto& btn : m_builtins) {
        AppletButton* raw = btn.get();
        btn->addAction(static_cast<uint64_t>(nxui::Button::Y),
                       [this, raw]() { if (m_onStartMove) m_onStartMove(raw); });
    }
    m_apps.clear();
    // Left: utility, destination, settings. Right: controllers, Theme Shop,
    // power (Sleep), the same rhythm.
    m_leftButtons = {m_builtins[0], m_builtins[1], m_builtins[5]};
    m_rightButtons = {m_builtins[2], m_builtins[4], m_builtins[3]};
    for (std::size_t i = 0; i < 3; ++i) {
        m_leftButtons[i]->setRect({leftX, startY + static_cast<float>(i) * (btnSize + gap), btnSize, btnSize});
        m_rightButtons[i]->setRect({rightX, startY + static_cast<float>(i) * (btnSize + gap), btnSize, btnSize});
    }

    if (!m_leftButtons.empty()) {
        m_leftButtons.front()->setCustomNavigation(nxui::FocusDirection::UP, m_leftButtons.front().get());
        m_leftButtons.back()->setCustomNavigation(nxui::FocusDirection::DOWN, m_leftButtons.back().get());
    }
    if (!m_rightButtons.empty()) {
        m_rightButtons.front()->setCustomNavigation(nxui::FocusDirection::UP, m_rightButtons.front().get());
        m_rightButtons.back()->setCustomNavigation(nxui::FocusDirection::DOWN, m_rightButtons.back().get());
    }

    (void)gpu;
    (void)ren;
    (void)assetsBase;
}

namespace {
constexpr const char* kBuiltinIds[] = {"album", "mii", "controllers", "sleep", "themes", "settings"};
constexpr bool kBuiltinLeft[] = {true, true, false, false, false, true};
} // namespace

void SidebarManager::setApps(nxui::GpuDevice& gpu, nxui::Renderer& ren,
                             const std::vector<AppSlot>& apps,
                             const std::function<void(std::uint64_t, AppletButton*)>& onApp) {
    const auto isApp = [this](const std::shared_ptr<AppletButton>& b) {
        for (const auto& [id, app] : m_apps)
            if (app == b) return true;
        return false;
    };
    std::erase_if(m_leftButtons, isApp);
    std::erase_if(m_rightButtons, isApp);
    std::erase_if(m_buttonGlides, [&](const ButtonGlide& g) {
        for (const auto& [id, app] : m_apps)
            if (app.get() == g.button) return true;
        return false;
    });
    m_apps.clear();
    m_appIconHsl = m_hslAdjust;
    gpu.waitIdle(); // the old icons may still be drawing

    for (std::size_t i = 0; i < apps.size() && i < m_appIcons.size(); ++i) {
        const std::uint64_t titleId = apps[i].titleId;
        // A chosen pack picture: one-colour glyphs follow the chrome as the
        // built-in buttons' do, colour ones take the panel's tint. Otherwise
        // (or if it is gone) the software's own, never tinted.
        bool adaptive = false;
        const bool custom = !apps[i].iconPath.empty()
            && switchu::icons::loadMaybeAdaptiveIcon(m_appIcons[i], gpu, ren, apps[i].iconPath, &adaptive,
                                                     128, nullptr, nullptr,
                                                     m_hslAdjust.enabled ? &m_hslAdjust : nullptr);
        m_appIconPaths[i] = custom ? apps[i].iconPath : std::string();
        if (!custom)
            m_appIcons[i].loadFromFile(gpu, ren, switchu::control_cache::iconPath(titleId), 128);
        auto btn = std::make_shared<AppletButton>();
        AppletButton* raw = btn.get();
        btn->setIcon(&m_appIcons[i]);
        btn->setIconAdaptive(custom && adaptive);
        btn->setIconUsesColorArtwork(!(custom && adaptive));
        btn->setLabelKey("", apps[i].name);
        btn->setAccessibilityLabel(apps[i].name);
        btn->setAccessibilityRole(nxui::I18n::instance().tr("accessibility.roles.button", "button"));
        btn->setAccessibilityHint(nxui::I18n::instance().tr("accessibility.hints.open", "A to open."));
        btn->setOnActivate([onApp, titleId, raw]() { if (onApp) onApp(titleId, raw); });
        btn->addAction(static_cast<uint64_t>(nxui::Button::Y),
                       [this, raw]() { if (m_onStartMove) m_onStartMove(raw); });
        btn->setFocusable(true);
        m_apps.emplace_back(titleId, std::move(btn));
    }
}

std::string SidebarManager::idOf(const AppletButton* button) const {
    for (std::size_t i = 0; i < m_builtins.size(); ++i)
        if (m_builtins[i].get() == button) return kBuiltinIds[i];
    for (const auto& [id, app] : m_apps) {
        if (app.get() != button) continue;
        char hex[17];
        std::snprintf(hex, sizeof(hex), "%016llX", static_cast<unsigned long long>(id));
        return hex;
    }
    return {};
}

void SidebarManager::arrange(const std::vector<std::string>& left,
                             const std::vector<std::string>& right) {
    const auto find = [this](const std::string& id) -> std::shared_ptr<AppletButton> {
        for (std::size_t i = 0; i < m_builtins.size(); ++i)
            if (id == kBuiltinIds[i]) return m_builtins[i];
        const std::uint64_t titleId = std::strtoull(id.c_str(), nullptr, 16);
        for (const auto& [appId, app] : m_apps)
            if (appId == titleId) return app;
        return nullptr;
    };
    std::vector<std::shared_ptr<AppletButton>> l, r;
    const auto placed = [&](const std::shared_ptr<AppletButton>& b) {
        return std::find(l.begin(), l.end(), b) != l.end()
            || std::find(r.begin(), r.end(), b) != r.end();
    };
    const auto put = [&](const std::shared_ptr<AppletButton>& b, bool preferLeft) {
        if (!b || placed(b)) return;
        auto& first = preferLeft ? l : r;
        auto& second = preferLeft ? r : l;
        if (first.size() < kMaxPerColumn) first.push_back(b);
        else if (second.size() < kMaxPerColumn) second.push_back(b);
    };
    for (const auto& id : left) put(find(id), true);
    for (const auto& id : right) put(find(id), false);
    for (std::size_t i = 0; i < m_builtins.size(); ++i) put(m_builtins[i], kBuiltinLeft[i]);
    for (const auto& [id, app] : m_apps) put(app, l.size() <= r.size());
    // A side left empty has nothing to navigate or hang icons on: keep one.
    if (l.empty() && r.size() > 1) { l.push_back(r.back()); r.pop_back(); }
    if (r.empty() && l.size() > 1) { r.push_back(l.back()); l.pop_back(); }
    m_leftButtons = std::move(l);
    m_rightButtons = std::move(r);
    std::erase_if(m_buttonGlides, [this](const ButtonGlide& g) { return !g.button || !isPanelButton(g.button); });
}

std::pair<std::vector<std::string>, std::vector<std::string>> SidebarManager::orderIds() const {
    std::pair<std::vector<std::string>, std::vector<std::string>> out;
    for (const auto& b : m_leftButtons) out.first.push_back(idOf(b.get()));
    for (const auto& b : m_rightButtons) out.second.push_back(idOf(b.get()));
    return out;
}

bool SidebarManager::isPanelButton(const nxui::Widget* widget) const {
    for (const auto& b : m_leftButtons) if (b.get() == widget) return true;
    for (const auto& b : m_rightButtons) if (b.get() == widget) return true;
    return false;
}

std::uint64_t SidebarManager::appTitleId(const nxui::Widget* widget) const {
    for (const auto& [id, app] : m_apps)
        if (app.get() == widget) return id;
    return 0;
}

void SidebarManager::markSuspended(std::uint64_t titleId) {
    for (const auto& [id, app] : m_apps)
        app->setSuspended(titleId != 0 && id == titleId);
}

bool SidebarManager::moveButton(AppletButton* button, int step) {
    // One line: left top..bottom, then right top..bottom.
    std::vector<std::shared_ptr<AppletButton>> line(m_leftButtons);
    line.insert(line.end(), m_rightButtons.begin(), m_rightButtons.end());
    std::size_t leftCount = m_leftButtons.size();
    std::size_t at = line.size();
    for (std::size_t i = 0; i < line.size(); ++i)
        if (line[i].get() == button) at = i;
    if (!switchu::sidebar::stepInLine(line, leftCount, at, step, kMaxPerColumn)) return false;
    m_leftButtons.assign(line.begin(), line.begin() + static_cast<std::ptrdiff_t>(leftCount));
    m_rightButtons.assign(line.begin() + static_cast<std::ptrdiff_t>(leftCount), line.end());
    return true;
}

void SidebarManager::glideButtonTo(AppletButton* button, const nxui::Rect& target,
                                   float delay) {
    if (!button)
        return;
    const nxui::Rect current = button->rect();
    const auto near = [](float a, float b) { return std::abs(a - b) < 0.01f; };
    // A button just made (new software, a new picture) has no place yet: it
    // appears where it goes instead of flying in from the corner.
    if (current.width <= 0.f || current.height <= 0.f
        || (near(current.x, target.x) && near(current.y, target.y)
            && near(current.width, target.width) && near(current.height, target.height))) {
        button->setRect(target);
        for (auto& glide : m_buttonGlides)
            if (glide.button == button)
                glide.active = false;
        return;
    }

    ButtonGlide* slot = nullptr;
    for (auto& glide : m_buttonGlides)
        if (glide.button == button)
            slot = &glide;
    if (!slot) {
        m_buttonGlides.push_back(ButtonGlide{});
        slot = &m_buttonGlides.back();
    }
    // Retarget from the in-flight rect so a flip interrupted mid-glide keeps
    // travelling instead of jumping back to the previous layout.
    slot->button  = button;
    slot->from    = current;
    slot->to      = target;
    slot->elapsed = 0.f;
    slot->delay   = delay;
    slot->active  = true;
}

void SidebarManager::updateButtonGlides(float dt) {
    for (auto& glide : m_buttonGlides) {
        if (!glide.active || !glide.button)
            continue;
        glide.elapsed += dt;
        const float t = (glide.elapsed - glide.delay) / kSidebarGlideDuration;
        if (t <= 0.f)
            continue;
        if (t >= 1.f) {
            glide.button->setRect(glide.to);
            glide.active = false;
            continue;
        }
        glide.button->setRect(nxui::Rect::lerp(glide.from, glide.to,
                                               nxui::Easing::inOutCubic(t)));
    }
}

void SidebarManager::setDynamicLineLayout(bool enabled, bool animate) {
    m_dynamicLine = enabled;
    std::vector<AppletButton*> ordered;
    ordered.reserve(m_leftButtons.size() + m_rightButtons.size());
    for (auto& button : m_leftButtons) ordered.push_back(button.get());
    for (auto& button : m_rightButtons) ordered.push_back(button.get());
    if (ordered.empty()) return;

    for (auto* button : ordered) {
        button->setCustomNavigation(nxui::FocusDirection::LEFT, nullptr);
        button->setCustomNavigation(nxui::FocusDirection::RIGHT, nullptr);
        button->setCustomNavigation(nxui::FocusDirection::UP, nullptr);
        button->setCustomNavigation(nxui::FocusDirection::DOWN, nullptr);
    }

    // Boot snaps; layout flips glide. Callers can force a snap (return/splash).
    const bool doAnimate = animate && m_layoutArranged;
    m_layoutArranged = true;
    const auto place = [&](AppletButton* button, const nxui::Rect& target, int order) {
        if (!doAnimate || button->rect().width < 1.f) { // new buttons snap in
            button->setRect(target);
            for (auto& glide : m_buttonGlides)
                if (glide.button == button)
                    glide.active = false;
            return;
        }
        glideButtonTo(button, target,
                      static_cast<float>(order) * kSidebarGlideStagger);
    };

    // Single-row: its own row under the HUD, each side pinned to its margin
    // (the HUD row has no room for 5 a side beside clock, Wi-Fi and battery).
    // Landscape keeps the side columns' size; portrait's narrow canvas can't.
    const bool portrait = m_canvasH > m_canvasW + 0.5f;
    if (enabled) {
        const float btn = portrait ? kDynamicStripButtonSize : kSidebarButtonSize;
        const float gap = kDynamicStripGap;
        const float stripY = kDynamicStripY;
        const float leftGroupX = kSidebarMarginX;
        const float n = static_cast<float>(m_rightButtons.size());
        const float rightGroupX = m_canvasW - kSidebarMarginX - (n * btn + (n - 1.f) * gap);
        for (std::size_t i = 0; i < ordered.size(); ++i) {
            auto* button = ordered[i];
            const bool rightGroup = i >= m_leftButtons.size();
            const std::size_t groupIndex = rightGroup ? i - m_leftButtons.size() : i;
            const float groupX = rightGroup ? rightGroupX : leftGroupX;
            place(button,
                  {groupX + static_cast<float>(groupIndex) * (btn + gap),
                   stripY, btn, btn},
                  static_cast<int>(groupIndex));
            button->setCustomNavigation(nxui::FocusDirection::LEFT,
                                        i > 0 ? ordered[i - 1] : button);
            button->setCustomNavigation(nxui::FocusDirection::RIGHT,
                                        i + 1 < ordered.size() ? ordered[i + 1] : button);
        }
        return;
    }

    // Grid (portrait + landscape): classic vertical side columns, centred on
    // the taller one so both start level.
    const float rows = static_cast<float>(std::max(m_leftButtons.size(), m_rightButtons.size()));
    const float totalH = rows * kSidebarButtonSize + (rows - 1.f) * kSidebarColumnGap;
    const float startY = m_canvasH * 0.5f - totalH * 0.5f;
    const float rightX = m_canvasW - kSidebarMarginX - kSidebarButtonSize;
    for (std::size_t i = 0; i < m_leftButtons.size(); ++i) {
        place(m_leftButtons[i].get(),
              {kSidebarMarginX,
               startY + static_cast<float>(i) * (kSidebarButtonSize + kSidebarColumnGap),
               kSidebarButtonSize, kSidebarButtonSize},
              static_cast<int>(i));
    }
    for (std::size_t i = 0; i < m_rightButtons.size(); ++i) {
        place(m_rightButtons[i].get(),
              {rightX,
               startY + static_cast<float>(i) * (kSidebarButtonSize + kSidebarColumnGap),
               kSidebarButtonSize, kSidebarButtonSize},
              static_cast<int>(i));
    }
    // Up and down a column go to the button above or below by order, not by
    // where it is drawn: one still gliding into place (a move cancelled, a
    // button added or removed) would let the search land on the games.
    // The top stays put; the bottom one's DOWN is left to the search.
    for (const auto* column : {&m_leftButtons, &m_rightButtons})
        for (std::size_t i = 0; i < column->size(); ++i) {
            AppletButton* button = (*column)[i].get();
            button->setCustomNavigation(nxui::FocusDirection::UP, i > 0 ? (*column)[i - 1].get() : button);
            button->setCustomNavigation(nxui::FocusDirection::DOWN,
                                        i + 1 < column->size() ? (*column)[i + 1].get() : nullptr);
        }
}

void SidebarManager::setDynamicLineDownAction(std::function<void()> action) {
    // Only its own DOWN action: the columns' DOWN links are setDynamicLineLayout's.
    auto configure = [&action](std::shared_ptr<AppletButton>& button) {
        button->removeAction(static_cast<uint64_t>(nxui::Button::DDown));
        button->removeAction(static_cast<uint64_t>(nxui::Button::LStickD));
        button->removeAction(static_cast<uint64_t>(nxui::Button::RStickD));
        if (action)
            button->addDirectionAction(nxui::FocusDirection::DOWN, action);
    };
    for (auto& button : m_leftButtons) configure(button);
    for (auto& button : m_rightButtons) configure(button);
}

void SidebarManager::reloadAssets(nxui::GpuDevice& gpu, nxui::Renderer& ren,
                                  const std::string& assetsBase,
                                  const std::string& customIconsBase,
                                  const std::string& iconPackId) {
    if (m_leftButtons.empty() || m_rightButtons.empty())
        return;

    const std::string packId = iconPackId.empty()
        ? switchu::icons::kDefaultPackId : iconPackId;

    if (m_assetsLoaded
        && m_loadedAssetsBase == assetsBase
        && m_loadedCustomIconsBase == customIconsBase
        && m_loadedIconPackId == packId) {
        DebugLog::log("[sidebar-anim] reload skipped: assets unchanged (custom=%s pack=%s)",
                      customIconsBase.empty() ? "<empty>" : customIconsBase.c_str(),
                      packId.c_str());
        return;
    }

    loadAssets(gpu, ren, assetsBase, customIconsBase, packId);
}

namespace {
constexpr const char* kSidebarIconFiles[] = {
    "album.png", "mii_editor.png", "controller.png", "power.png", "themes.png", "settings.png",
};

bool sameHsl(const switchu::icons::HslAdjust& a, const switchu::icons::HslAdjust& b) {
    if (!a.enabled && !b.enabled)
        return true;
    return a.enabled == b.enabled && a.hue == b.hue && a.sat == b.sat && a.light == b.light
        && a.flatten == b.flatten && a.grayscale == b.grayscale;
}
} // namespace

void SidebarManager::predecodeAssets(const std::string& assetsBase,
                                     const std::string& customIconsBase,
                                     const std::string& iconPackId,
                                     const switchu::icons::HslAdjust& hsl) {
    const std::string packId = iconPackId.empty() ? switchu::icons::kDefaultPackId : iconPackId;
    std::vector<Predecoded> out;
    for (const char* fileName : kSidebarIconFiles) {
        // The same choice loadAssets() makes first.
        std::string path;
        if (!customIconsBase.empty()) {
            const std::string customPath = joinPath(customIconsBase, fileName);
            if (pathExists(customPath))
                path = customPath;
        }
        if (path.empty())
            path = switchu::icons::resolveGlyphPath(assetsBase, packId, fileName);
        Predecoded pre;
        if (path.empty() || !switchu::icons::decodeMaybeAdaptiveIcon(
                path, pre.icon, 128, hsl.enabled ? &hsl : nullptr, true))
            continue;
        pre.file = fileName;
        pre.path = std::move(path);
        pre.hsl = hsl;
        out.push_back(std::move(pre));
    }
    m_predecoded = std::move(out);
    // Same order as loadAssets()'s animDefs: the icon files, as .webp.
    std::vector<std::string> anims;
    for (const char* fileName : kSidebarIconFiles) {
        std::string webp(fileName);
        webp.replace(webp.size() - 4, 4, ".webp");
        std::string path;
        if (!customIconsBase.empty()) {
            const std::string customPath = joinPath(customIconsBase, webp.c_str());
            if (pathExists(customPath))
                path = customPath;
        }
        if (path.empty())
            path = switchu::icons::resolveGlyphPath(assetsBase, packId, webp);
        anims.push_back(std::move(path));
    }
    m_preAnimPaths = std::move(anims);
    m_preAnimKey = customIconsBase + "\n" + packId;
}

void SidebarManager::invalidateAssetsCache() {
    m_loadedAssetsBase.clear();
    m_loadedCustomIconsBase.clear();
    m_loadedIconPackId.clear();
    m_assetsLoaded = false;
}

void SidebarManager::loadAssets(nxui::GpuDevice& gpu, nxui::Renderer& ren,
                                const std::string& assetsBase,
                                const std::string& customIconsBase,
                                const std::string& iconPackId) {
    const auto loadStart = std::chrono::steady_clock::now();
    gpu.waitIdle();
    const auto afterIdle = std::chrono::steady_clock::now();

    // Pack glyphs live under icons/<pack>/ with per-file fallback to icons/default.
    // Theme customIconsBase still wins when present.
    const std::string packId = iconPackId.empty()
        ? switchu::icons::kDefaultPackId : iconPackId;
    const bool useCustomStaticIcons = !customIconsBase.empty();
    auto packAssetPath = [&](const char* fileName) {
        return switchu::icons::resolveGlyphPath(assetsBase, packId, fileName);
    };
    auto resolveAsset = [&](const char* fileName) {
        if (!customIconsBase.empty()) {
            std::string customPath = joinPath(customIconsBase, fileName);
            if (pathExists(customPath))
                return customPath;
        }
        return packAssetPath(fileName);
    };
    // Parallel to iconFiles / button order: true when the loaded glyph is mono.
    std::array<bool, kSidebarIconCount> iconAdaptive{};
    auto loadIconTexture = [&](int iconIdx, const char* fileName) {
        auto tryPath = [&](const std::string& path) -> bool {
            // Decoded ahead (predecodeAssets) when it is the same file and
            // adjust; otherwise here, as loadMaybeAdaptiveIcon() does.
            switchu::icons::DecodedAdaptiveIcon decoded;
            bool have = false;
            for (auto& pre : m_predecoded) {
                if (pre.path == path && sameHsl(pre.hsl, m_hslAdjust)) {
                    decoded = std::move(pre.icon);
                    pre.path.clear();
                    have = true;
                    break;
                }
            }
            if (!have && !switchu::icons::decodeMaybeAdaptiveIcon(
                    path, decoded, 128, m_hslAdjust.enabled ? &m_hslAdjust : nullptr, true))
                return false;
            if (!m_icons[iconIdx].loadFromPixels(gpu, ren, decoded.rgba.data(), decoded.w, decoded.h))
                return false;
            if (!decoded.contrastMask.empty())
                m_iconContrastMasks[iconIdx].loadFromPixels(
                    gpu, ren, decoded.contrastMask.data(), decoded.w, decoded.h);
            iconAdaptive[static_cast<std::size_t>(iconIdx)] = decoded.adaptive;
            m_iconMeanLumas[static_cast<std::size_t>(iconIdx)] = decoded.meanLuma;
            return true;
        };

        // Same custom dir and pack as the worker: its resolved path, no SD lookups.
        if (m_preAnimKey == customIconsBase + "\n" + packId) {
            for (const auto& pre : m_predecoded) {
                if (pre.file == fileName && !pre.path.empty()) {
                    if (tryPath(pre.path))
                        return;
                    break;
                }
            }
        }
        if (useCustomStaticIcons) {
            std::string customPath = joinPath(customIconsBase, fileName);
            if (pathExists(customPath)) {
                if (tryPath(customPath))
                    return;
                DebugLog::log("[sidebar-assets] custom icon load failed, falling back: %s",
                              customPath.c_str());
            }
        }

        const std::string fallbackPath = packAssetPath(fileName);
        if (!fallbackPath.empty() && tryPath(fallbackPath))
            return;
        iconAdaptive[static_cast<std::size_t>(iconIdx)] = false;
        m_iconMeanLumas[static_cast<std::size_t>(iconIdx)] = 0.5f;
        DebugLog::log("[sidebar-assets] pack icon load failed: pack=%s file=%s path=%s",
                      packId.c_str(),
                      fileName,
                      fallbackPath.empty() ? "<empty>" : fallbackPath.c_str());
    };

    const auto& iconFiles = kSidebarIconFiles;
    if ((int)m_icons.size() != kSidebarIconCount)
        m_icons.resize(kSidebarIconCount);
    m_iconContrastMasks.clear();
    m_iconContrastMasks.resize(kSidebarIconCount);
    m_iconMeanLumas.assign(kSidebarIconCount, 0.5f);
    for (int i = 0; i < kSidebarIconCount; ++i)
        loadIconTexture(i, iconFiles[i]);
    m_predecoded.clear();

    const auto afterIcons = std::chrono::steady_clock::now();
    static const struct { int iconIdx; const char* webpFile; bool useFirstFrame; } animDefs[] = {
        { 0, "album.webp",      false },
        { 1, "mii_editor.webp", false },
        { 2, "controller.webp", true  },
        { 3, "power.webp",      false },
        { 4, "themes.webp",     false },
        { 5, "settings.webp",   false },
    };

    m_anims.clear();
    if (useCustomStaticIcons) {
        DebugLog::log("[sidebar-anim] custom theme icons use PNG only; skipping WebP animations (%s)",
                      customIconsBase.c_str());
    }

    for (const auto& def : animDefs) {
        AppletButton* btn = nullptr;
        // Map by glyph meaning (not old slot order): Theme Shop is middle,
        // Sleep/Power is bottom on the right stack.
        btn = m_builtins[static_cast<std::size_t>(def.iconIdx)].get();
        if (!btn)
            continue;

        nxui::Texture* staticTex = &m_icons[def.iconIdx];
        const std::size_t idx = static_cast<std::size_t>(def.iconIdx);
        btn->setIconAdaptive(iconAdaptive[idx]);
        btn->setIconMeanLuma(m_iconMeanLumas[idx]);
        btn->setIconContrastMask(
            (!iconAdaptive[idx] && m_iconContrastMasks[idx].valid())
                ? &m_iconContrastMasks[idx] : nullptr);
        btn->setColourContrastAdapt(m_colourContrastAdapt);
        btn->setIconCustomTintEnabled(m_hslAdjust.enabled);
        btn->setIconUsesColorArtwork(false);
        if (useCustomStaticIcons) {
            btn->setIcon(staticTex);
            continue;
        }

        nxui::Texture* idleTex = def.useFirstFrame ? nullptr : staticTex;
        const bool preResolved = m_preAnimKey == customIconsBase + "\n" + packId
            && idx < m_preAnimPaths.size();
        const std::string webpPath = preResolved ? m_preAnimPaths[idx]
                                                 : resolveAsset(def.webpFile);
        if (!webpPath.empty())
            tryLoadAnimation(gpu, ren, webpPath, btn, idleTex);
        btn->setIcon(idleTex ? idleTex : staticTex);
    }

    m_preAnimKey.clear(); // one use: a later reload looks again
    m_loadedAssetsBase = assetsBase;
    m_loadedCustomIconsBase = customIconsBase;
    m_loadedIconPackId = packId;
    m_assetsLoaded = true;
    const auto ms = [](auto from, auto to) {
        return static_cast<long>(std::chrono::duration_cast<std::chrono::milliseconds>(to - from).count());
    };
    DebugLog::log("[sidebar-assets] load: gpu idle %ldms, icons %ldms, animations+buttons %ldms",
                  ms(loadStart, afterIdle), ms(afterIdle, afterIcons),
                  ms(afterIcons, std::chrono::steady_clock::now()));
}

void SidebarManager::tryLoadAnimation(nxui::GpuDevice& gpu, nxui::Renderer& ren,
                                      const std::string& webpPath,
                                      AppletButton* button,
                                      nxui::Texture* staticIcon) {
    AnimEntry entry;
    entry.button    = button;
    entry.staticTex = staticIcon;
    if (entry.anim.load(gpu, ren, webpPath)) {
        m_anims.push_back(std::move(entry));
    }
}

void SidebarManager::update(float dt, nxui::Widget* focusedWidget) {
    updateButtonGlides(dt);
    for (auto& e : m_anims) {
        if (!e.button) continue;
        bool focused = (focusedWidget == e.button);
        e.anim.update(dt, focused);
        if (focused && e.anim.hasFrames()) {
            e.button->setIcon(e.anim.currentFrame());
            // Animated WebP frames keep their own colour — no chrome tint.
            e.button->setIconUsesColorArtwork(true);
        } else {
            // staticTex == nullptr: use frame 0 of the animation as idle
            nxui::Texture* idle = e.staticTex ? e.staticTex
                                              : (e.anim.hasFrames() ? e.anim.currentFrame() : nullptr);
            e.button->setIcon(idle);
            e.button->setIconUsesColorArtwork(e.staticTex == nullptr && e.anim.hasFrames());
        }
    }
}


void SidebarManager::applyTheme(const nxui::Theme& theme) {
    // Mono glyphs follow textPrimary (white on dark chrome / black on light,
    // including hero-aware flips). Colour replacements keep identity tint
    // unless colour-contrast adapt forces a black/white silhouette.
    const nxui::Color iconTint = theme.textPrimary.withAlpha(0.92f);
    auto apply = [&](std::shared_ptr<AppletButton>& btn) {
        btn->setBaseColor(theme.iconDefault);
        btn->setBorderColor(theme.panelBorder.withAlpha(0.14f));
        btn->setHighlightColor(theme.panelHighlight.withAlpha(
            theme.mode == nxui::ThemeMode::Dark ? 0.08f : 0.20f));
        btn->setIconChromeTint(iconTint);
        btn->setColourContrastAdapt(m_colourContrastAdapt);
        btn->setIconCustomTintEnabled(m_hslAdjust.enabled);
        btn->setLiquidGlassEnabled(true);
        btn->setForceLiquidGlass(true);
        btn->setBlurEnabled(false);
        btn->setBorderWidth(1.5f);
    };
    for (auto& btn : m_leftButtons)  apply(btn);
    for (auto& btn : m_rightButtons) apply(btn);
}

void SidebarManager::setColourIconContrast(bool enabled) {
    m_colourContrastAdapt = enabled;
    auto apply = [&](std::shared_ptr<AppletButton>& btn) {
        if (!btn) return;
        btn->setColourContrastAdapt(enabled);
        btn->setIconCustomTintEnabled(m_hslAdjust.enabled);
    };
    for (auto& btn : m_leftButtons)  apply(btn);
    for (auto& btn : m_rightButtons) apply(btn);
}

void SidebarManager::reloadAppIcons(nxui::GpuDevice& gpu, nxui::Renderer& ren) {
    if (sameHsl(m_appIconHsl, m_hslAdjust)) return; // setApps() already used this tint
    m_appIconHsl = m_hslAdjust;
    bool waited = false;
    for (std::size_t i = 0; i < m_appIcons.size(); ++i) {
        if (m_appIconPaths[i].empty()) continue;
        if (!waited) { gpu.waitIdle(); waited = true; } // the old ones may still be drawing
        bool adaptive = false;
        switchu::icons::loadMaybeAdaptiveIcon(m_appIcons[i], gpu, ren, m_appIconPaths[i], &adaptive,
                                              128, nullptr, nullptr,
                                              m_hslAdjust.enabled ? &m_hslAdjust : nullptr);
    }
}

void SidebarManager::setIconHslAdjust(const switchu::icons::HslAdjust& adj) {
    m_hslAdjust = adj;
}
