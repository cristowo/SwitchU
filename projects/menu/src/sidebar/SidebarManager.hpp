#pragma once
#include "SidebarAnimation.hpp"
#include "StripLayout.hpp"
#include "widgets/AdaptiveIconLoad.hpp"
#include "widgets/AppletButton.hpp"
#include <nxui/core/Texture.hpp>
#include <nxui/core/GpuDevice.hpp>
#include <nxui/core/Renderer.hpp>
#include <nxui/Theme.hpp>
#include <nxui/widgets/Widget.hpp>
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

class SidebarManager {
public:
    struct Actions {
        std::function<void()> onAlbum;
        std::function<void()> onMiiEditor;
        std::function<void()> onControllers;
        std::function<void()> onSleep;
        std::function<void()> onSettings;
        std::function<void()> onMiiverse;
        // Y on any panel button: the caller starts moving it (moveButton).
        std::function<void(AppletButton*)> onStartMove;
    };

    void build(nxui::GpuDevice& gpu, nxui::Renderer& ren,
               const std::string& assetsBase, const Actions& actions);

    void reloadAssets(nxui::GpuDevice& gpu, nxui::Renderer& ren,
                      const std::string& assetsBase,
                      const std::string& customIconsBase = std::string(),
                      const std::string& iconPackId = std::string());
    void invalidateAssetsCache();

    void update(float dt, nxui::Widget* focusedWidget);

    // Logical canvas size (1280x720 landscape, 720x1280 portrait). Column
    // placement uses these instead of hardcoded FB dimensions.
    void setCanvasSize(float width, float height);

    // The dynamic-line HOME layout turns the two side columns into one
    // horizontal control strip between the profile bar and the applications.
    // Pass animate=false to snap (e.g. splash handoff / return from title).
    void setDynamicLineLayout(bool enabled, const switchu::sidebar::StripPlace& strip,
                              bool animate = true);
    // The panel's buttons in order: the built-in six by name ("album", "mii",
    // "controllers", "sleep", "themes", "settings") and software by title ID
    // (16 hex digits). At most kMaxPerColumn a side. Software icons come from
    // the control cache. Call setDynamicLineLayout after arrange/moveButton.
    static constexpr std::size_t kMaxPerColumn = 5;
    static constexpr std::size_t kMaxApps = 4; // 2 x 5 rows minus the six
    struct AppSlot { std::uint64_t titleId = 0; std::string name; std::string iconPath; }; // iconPath: a chosen picture
    // The apps' chosen pictures again, with the current tint (in place: the
    // buttons and focus stay).
    void reloadAppIcons(nxui::GpuDevice& gpu, nxui::Renderer& ren);
    void setApps(nxui::GpuDevice& gpu, nxui::Renderer& ren, const std::vector<AppSlot>& apps,
                 const std::function<void(std::uint64_t, AppletButton*)>& onApp);
    // Lays the buttons out in this order; anything missing goes back to its
    // usual side (software: the shorter one).
    void arrange(const std::vector<std::string>& left, const std::vector<std::string>& right);
    std::pair<std::vector<std::string>, std::vector<std::string>> orderIds() const;
    // One step along left top..bottom, then right top..bottom. False at an
    // end, into a full side, or when it would empty one.
    bool moveButton(AppletButton* button, int step);
    bool isPanelButton(const nxui::Widget* widget) const;
    // This button is on its way to a new place (arrange / layout flip).
    bool isGliding(const nxui::Widget* widget) const {
        for (const auto& g : m_buttonGlides)
            if (g.active && g.button == widget) return true;
        return false;
    }
    // The software behind a panel button (0: a built-in one).
    std::uint64_t appTitleId(const nxui::Widget* widget) const;
    // Marks the panel button of the suspended software, if any.
    void markSuspended(std::uint64_t titleId);
    void setDynamicLineDownAction(std::function<void()> action);

    void applyTheme(const nxui::Theme& theme);
    // Colour icon contrast adapt: follow HOME chrome while a single-row hero
    // is on screen (same light/dark flip as the rest of the UI).
    void setColourIconContrast(bool enabled);
    bool colourIconContrast() const { return m_colourContrastAdapt; }
    // Photoshop-style HSL adjust baked into colour glyphs on the next reload.
    void setIconHslAdjust(const switchu::icons::HslAdjust& adj);
    const switchu::icons::HslAdjust& iconHslAdjust() const { return m_hslAdjust; }
    // Decode the pack's icons ahead, on a worker (no GPU): loadAssets() then
    // only uploads them. The caller waits for it before reloadAssets().
    void predecodeAssets(const std::string& assetsBase, const std::string& customIconsBase,
                         const std::string& iconPackId, const switchu::icons::HslAdjust& hsl);

    std::vector<std::shared_ptr<AppletButton>>& leftButtons()  { return m_leftButtons; }
    std::vector<std::shared_ptr<AppletButton>>& rightButtons() { return m_rightButtons; }
    const std::vector<std::shared_ptr<AppletButton>>& leftButtons() const  { return m_leftButtons; }
    const std::vector<std::shared_ptr<AppletButton>>& rightButtons() const { return m_rightButtons; }

    AppletButton*  albumButton()    const { return m_albumButton; }
    nxui::Widget*  settingsButton() const { return m_settingsButton; }
    nxui::Widget*  themeShopButton() const { return m_themeShopButton; }

private:
    void loadAssets(nxui::GpuDevice& gpu, nxui::Renderer& ren,
                    const std::string& assetsBase,
                    const std::string& customIconsBase,
                    const std::string& iconPackId);
    void tryLoadAnimation(nxui::GpuDevice& gpu, nxui::Renderer& ren,
                          const std::string& webpPath, AppletButton* button,
                          nxui::Texture* staticIcon);

    // Chrome glide for a layout flip: each side button travels from its grid
    // column to the single-row strip (and back) on the same easing/duration as
    // the tile morph, so the buttons never snap ahead of the icons.
    struct ButtonGlide {
        AppletButton* button  = nullptr;
        nxui::Rect    from{};
        nxui::Rect    to{};
        float         elapsed = 0.f;
        float         delay   = 0.f;
        bool          active  = false;
    };
    void glideButtonTo(AppletButton* button, const nxui::Rect& target,
                       float delay);
    void updateButtonGlides(float dt);

    std::vector<nxui::Texture> m_icons;
    // White×alpha twins for colour glyphs (empty/invalid when icon is mono).
    std::vector<nxui::Texture> m_iconContrastMasks;
    std::vector<float> m_iconMeanLumas;
    bool m_colourContrastAdapt = true;
    switchu::icons::HslAdjust m_hslAdjust;
    switchu::icons::HslAdjust m_appIconHsl; // baked into the apps' pictures
    struct Predecoded {
        const char* file = nullptr; // kSidebarIconFiles entry
        std::string path;
        switchu::icons::HslAdjust hsl;
        switchu::icons::DecodedAdaptiveIcon icon;
    };
    std::vector<Predecoded> m_predecoded;
    // The WebP animations' paths, looked up on the worker too: each missing
    // one cost ~13 ms of SD lookups on the first frame. Key: custom + pack.
    std::string m_preAnimKey;
    std::vector<std::string> m_preAnimPaths;
    std::vector<std::shared_ptr<AppletButton>> m_leftButtons;
    std::vector<std::shared_ptr<AppletButton>> m_rightButtons;
    std::array<std::shared_ptr<AppletButton>, 6> m_builtins; // by icon index
    std::array<nxui::Texture, kMaxApps> m_appIcons;
    std::array<std::string, kMaxApps> m_appIconPaths; // chosen pictures; empty = the software's
    std::vector<std::pair<std::uint64_t, std::shared_ptr<AppletButton>>> m_apps;
    std::function<void(AppletButton*)> m_onStartMove;
    std::string idOf(const AppletButton* button) const;
    AppletButton*  m_albumButton    = nullptr;
    nxui::Widget*  m_settingsButton = nullptr;
    nxui::Widget*  m_themeShopButton = nullptr;

    struct AnimEntry {
        SidebarAnimation anim;
        AppletButton*    button    = nullptr;
        nxui::Texture*   staticTex = nullptr;
    };
    std::vector<AnimEntry> m_anims;
    std::vector<ButtonGlide> m_buttonGlides;
    // The first arrangement (boot / first build) snaps into place; only later
    // layout flips glide.
    bool m_layoutArranged = false;
    std::string m_loadedAssetsBase;
    std::string m_loadedCustomIconsBase;
    std::string m_loadedIconPackId;
    bool m_assetsLoaded = false;
    float m_canvasW = 1280.f;
    float m_canvasH = 720.f;
};
