#pragma once

#include "ThemeCatalogClient.hpp"
#include "settings/TabbedOverlayScreen.hpp"
#include "core/AppLayoutMode.hpp"
#include "core/Config.hpp"
#include "sidebar/StripLayout.hpp"
#include "steamgriddb/BulkPlan.hpp"
#include "widgets/AdaptiveIconLoad.hpp"
#include "widgets/LockClockFonts.hpp"

#include <nxui/core/Input.hpp>
#include <nxui/core/Texture.hpp>

#include <cstdint>
#include <algorithm>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

class SettingsScreen;

namespace themeshop::tabs {
class InstalledTab;
class CommunityTab;
class IconsTab;
class ThemeChangeTab;
class InterfaceTab;
class CoversTab;
class FoldersTab;
class ArtworkTab;
class EffectsTab;
class LockScreenTab;
}

namespace nxui {
class GpuDevice;
class Renderer;
}

class ThemeShopScreen : public TabbedOverlayScreen {
public:
    struct ThemeShopEntry {
        std::string id;
        std::string name;
        std::string author;
        std::string version;
        std::string source;
        std::string soundPreset;
        std::string coverPath;
        bool active = false;
        bool removable = false;
        // Colour glyph pack (spectrum badge + custom tint controls in detail).
        bool colourPack = false;
        // Theme ships sidebar/chrome icons (Community/Installed badge).
        bool hasIcons = false;
        // Theme ships bundled BGM / SFX folders (Music / Sounds badges).
        bool hasMusic = false;
        bool hasSounds = false;
        // Icon packs: present on the console / shipped with SwitchU / online.
        bool installed = true;
        bool builtin = false;
        bool catalog = false;
        // Remote preview for catalog packs that are not installed yet.
        std::string coverUrl;
        std::string description;
        // Unix seconds for Newest sort (catalog stamps or local mtime).
        std::int64_t sortStamp = 0;
    };

    enum class CatalogSortMode : int {
        Newest = 0,
        NameAsc = 1,
    };

    ThemeShopScreen();
    ~ThemeShopScreen() override = default;

    void onGridPickerOpen(VoidCb cb)     { m_gridPickerOpenCb = std::move(cb); }
    void onActionHintStyleChange(IntCb cb) { m_actionHintStyleCb = std::move(cb); }
    void onSortLargeTilesChange(BoolCb cb) { m_sortLargeTilesCb = std::move(cb); }
    void onThemeColorsChange(BoolCb cb) { m_themeColorsCb = std::move(cb); }
    void onBatterySaverChange(BoolCb cb) { m_batterySaverCb = std::move(cb); }
    void onLockScreenChange(BoolCb cb) { m_lockScreenCb = std::move(cb); }
    void onPowerButtonActionChange(IntCb cb) { m_powerButtonActionCb = std::move(cb); }
    void onLockScreenClockFontChange(StringCb cb) { m_lockScreenClockFontCb = std::move(cb); }
    void onIconContrastAdaptChange(BoolCb cb) { m_iconContrastAdaptCb = std::move(cb); }
    void onLockScreenTransitionChange(IntCb cb) {
        m_lockScreenTransitionCb = std::move(cb);
    }
    void onLockScreenZoomDirChange(IntCb cb) { m_lockScreenZoomDirCb = std::move(cb); }
    void onLockScreenWipeDirChange(IntCb cb) { m_lockScreenWipeDirCb = std::move(cb); }
    void onLockAuthModeChange(IntCb cb) { m_lockAuthModeCb = std::move(cb); }
    void onLockAuthGuardChange(BoolCb cb) { m_lockAuthGuardCb = std::move(cb); }
    void onLockAuthSetup(IntCb cb) { m_lockAuthSetupCb = std::move(cb); } // mode to enroll
    void onLockAuthDisable(VoidCb cb) { m_lockAuthDisableCb = std::move(cb); }
    void onThemeLockClockFontOverrideChange(BoolCb cb) {
        m_themeLockClockFontOverrideCb = std::move(cb);
    }
    void onThemeIconPackOverrideChange(BoolCb cb) {
        m_themeIconPackOverrideCb = std::move(cb);
    }
    void onThemeMusicOverrideChange(BoolCb cb) { m_themeMusicOverrideCb = std::move(cb); }
    void onThemeMusicAddToPlaylistChange(BoolCb cb) { m_themeMusicAddToPlaylistCb = std::move(cb); }
    void onThemeMusicPlayOnApplyChange(BoolCb cb) { m_themeMusicPlayOnApplyCb = std::move(cb); }
    using IconPackTintState = AppConfig::IconPackTint;
    using IconPackTintCb = std::function<void(const std::string& packId, const IconPackTintState& tint)>;
    void onIconPackTintChange(IconPackTintCb cb) { m_iconPackTintCb = std::move(cb); }
    bool detailOpen() const { return m_detailOpen; }
    // Leave the product sheet and return focus to the shelf grid.
    void closeDetailView() { closeDetail(); }
    void setInputSource(const nxui::Input* input) { m_input = input; }
    void onAutoThemeOpen(VoidCb cb) { m_autoThemeOpenCb = std::move(cb); }
    void onCursorMotionModeChange(IntCb cb) { m_cursorMotionModeCb = std::move(cb); }
    void onShowPageArrowsChange(BoolCb cb) { m_showPageArrowsCb = std::move(cb); }
    // Where the one-row view's side buttons go; the rest of the setup is only
    // what the preview draws.
    void setHomeStripState(const switchu::sidebar::StripSetup& setup) { m_homeStrip = setup; }
    using ShellColors = std::array<int, kRowShapes>;
    void setRowShapeState(RowShape shape, const ShellColors& colors) { m_rowShape = shape; m_shellColors = colors; }
    void onShellColorsChange(std::function<void(const ShellColors&)> cb) { m_shellColorsCb = std::move(cb); }
    void onRowShapeChange(std::function<void(RowShape)> cb) { m_rowShapeCb = std::move(cb); }
    // The Artwork tab (SteamGridDB), and the logo switch of the row view.
    void onSteamGridDbEnabledChange(BoolCb cb) { m_steamGridDbEnabledCb = std::move(cb); }
    void onSteamGridDbViewFlagsChange(std::function<void(bool, bool, bool)> cb) {
        m_steamGridDbViewFlagsCb = std::move(cb);
    }
    void onSteamGridDbLogoInLineChange(BoolCb cb) {
        m_steamGridDbLogoInLineCb = std::move(cb);
    }
    void onSteamGridDbHeroQualityChange(IntCb cb) {
        m_steamGridDbHeroQualityCb = std::move(cb);
    }
    void onSteamGridDbHeroBlurChange(IntCb cb) {
        m_steamGridDbHeroBlurCb = std::move(cb);
    }
    void onSteamGridDbApiKeyRequest(VoidCb cb) { m_steamGridDbApiKeyCb = std::move(cb); }
    void onSteamGridDbScrapeRequest(VoidCb cb) { m_steamGridDbScrapeCb = std::move(cb); }
    void onSteamGridDbScanKindsChange(std::function<void(const steamgriddb::ScrapeKinds&)> cb) {
        m_steamGridDbScanKindsCb = std::move(cb);
    }
    void onSteamGridDbClearDecodeCaches(VoidCb cb) {
        m_steamGridDbClearDecodeCachesCb = std::move(cb);
    }
    void onSteamGridDbClearUnused(VoidCb cb) { m_steamGridDbClearUnusedCb = std::move(cb); }
    void onSteamGridDbClearAll(VoidCb cb) { m_steamGridDbClearAllCb = std::move(cb); }
    void setSteamGridDbState(bool enabled, bool hasApiKey,
                             bool showInGrid = true,
                             bool showInDynamicLine = true,
                             bool showInFolders = true,
                             bool showLogoInDynamicLine = true,
                             int heroQuality = 2,
                             int heroBlur = 0,
                             const steamgriddb::ScrapeKinds& scan = {}) {
        m_steamGridDbEnabled = enabled;
        m_steamGridDbHasApiKey = hasApiKey;
        m_steamGridDbShowInGrid = showInGrid;
        m_steamGridDbShowInDynamicLine = showInDynamicLine;
        m_steamGridDbShowInFolders = showInFolders;
        m_steamGridDbShowLogoInDynamicLine = showLogoInDynamicLine;
        m_steamGridDbHeroQuality = std::clamp(heroQuality, 0, 3);
        m_steamGridDbHeroBlur = std::clamp(heroBlur, 0, 10);
        m_steamGridDbScan = scan;
    }
    void setSteamGridDbRunning(bool running) { m_steamGridDbRunning = running; }
    // HOME's background as it is now, for the preview of the blur.
    void setHeroPreview(std::function<const nxui::Texture*()> hero) { m_heroPreview = std::move(hero); }
    void onHomeStripChange(std::function<void(const switchu::sidebar::StripSetup&)> cb) {
        m_homeStripCb = std::move(cb);
    }
    void onGiftWrapNewInstallsChange(BoolCb cb) { m_giftWrapNewInstallsCb = std::move(cb); }
    void onPageTransitionModeChange(IntCb cb) { m_pageTransitionModeCb = std::move(cb); }
    void onEndlessScrollChange(BoolCb cb) { m_endlessScrollCb = std::move(cb); }
    void onRowSidesLowChange(BoolCb cb) { m_rowSidesLowCb = std::move(cb); }
    void onNextTrack(VoidCb cb)          { m_nextTrackCb = std::move(cb); }
    void onThemeShopApply(StringCb cb)   { m_themeShopApplyCb = std::move(cb); }
    void onIconPackApply(StringCb cb)    { m_iconPackApplyCb = std::move(cb); }
    void onIconPackDownload(StringCb cb) { m_iconPackDownloadCb = std::move(cb); }
    void onIconPackDownloadApply(StringCb cb) { m_iconPackDownloadApplyCb = std::move(cb); }
    void onIconPackDelete(StringCb cb)   { m_iconPackDeleteCb = std::move(cb); }
    // An SD pack's quick editor: which picture each glyph uses (its pack.json).
    void onIconPackEdit(StringCb cb)     { m_iconPackEditCb = std::move(cb); }
    // Catalog icons finished (re)loading; the app rebuilds the pack list.
    void onIconCatalogUpdated(VoidCb cb) { m_iconCatalogUpdatedCb = std::move(cb); }
    void onThemeShopDelete(StringCb cb)  { m_themeShopDeleteCb = std::move(cb); }
    void onThemeShopDownload(StringCb cb) { m_themeShopDownloadCb = std::move(cb); }
    void onThemeShopDownloadInstall(StringCb cb) { m_themeShopDownloadInstallCb = std::move(cb); }
    void onNetConnectRequest(VoidCb cb)  { m_netConnectCb = std::move(cb); }
    void onSearchRequest(StringCb cb) { m_searchRequestCb = std::move(cb); }
    void setSearchQuery(std::string query);
    void clearSearchQuery();
    CatalogSortMode catalogSortMode() const { return m_catalogSortMode; }
    void cycleCatalogSortMode();

    void setGridLayoutState(int columns, int rows, bool cartridges) {
        m_gridOfCartridges = cartridges;
        m_gridColumns = std::clamp(columns, 1, 8);
        m_gridRows = std::clamp(rows, 1, 5);
    }
    void setSortLargeTilesState(bool enabled) { m_sortLargeTiles = enabled; }
    void setThemeColorsState(bool enabled) { m_themeColors = enabled; }
    void setBatterySaverState(bool enabled) { m_batterySaver = enabled; }
    void setLockScreenState(bool enabled) { m_lockScreenEnabled = enabled; }
    void setPowerButtonAction(int action) { m_powerButtonAction = action; }
    void setLockScreenClockFontState(std::string id) { m_lockScreenClockFont = std::move(id); }
    void setLockClockFontContext(std::string assetsRoot, std::string themeFontPath) {
        if (themeFontPath != m_lockClockThemeFontPath)
            m_lockClockPreviewFonts.erase("theme");
        m_lockClockAssetsRoot = std::move(assetsRoot);
        m_lockClockThemeFontPath = std::move(themeFontPath);
    }
    void setLockClockFontEntries(std::vector<switchu::lockfonts::Entry> entries) {
        m_lockClockFontEntries = std::move(entries);
    }
    nxui::Font* ensureLockClockPreviewFont(const std::string& id);
    void setFrameTapLiteEngaged(bool engaged) { m_frameTapLiteEngaged = engaged; }
    void setIconContrastAdaptState(bool enabled) { m_iconContrastAdapt = enabled; }
    void setLockScreenTransitionState(int mode) {
        m_lockScreenTransition = std::clamp(mode, 0, 3);
    }
    void setLockScreenZoomDirState(int dir) {
        m_lockScreenZoomDir = std::clamp(dir, 0, 1);
    }
    void setLockScreenWipeDirState(int dir) {
        m_lockScreenWipeDir = std::clamp(dir, 0, 3);
    }
    void setLockAuthModeState(int mode) {
        m_lockAuthMode = std::clamp(mode, 0, 4);
    }
    void setLockAuthGuardState(bool enabled) { m_lockAuthGuardSettings = enabled; }
    void setLockAuthEnabledState(bool enabled) { m_lockAuthEnabled = enabled; }
    void setThemeLockClockFontOverrideState(bool enabled) {
        m_themeLockClockFontOverride = enabled;
    }
    void setThemeIconPackOverrideState(bool enabled) {
        m_themeIconPackOverride = enabled;
    }
    void setThemeMusicOverrideState(bool enabled) { m_themeMusicOverride = enabled; }
    void setThemeMusicAddToPlaylistState(bool enabled) { m_themeMusicAddToPlaylist = enabled; }
    void setThemeMusicPlayOnApplyState(bool enabled) { m_themeMusicPlayOnApply = enabled; }
    void setIconPackTintState(const std::unordered_map<std::string, IconPackTintState>& tints) {
        m_iconPackTints = tints;
    }
    // Theme accent used by Match theme (app refreshes on theme apply / shop open).
    void setThemeMatchAccent(float h, float s, float l) {
        m_themeMatchAccentH = h;
        m_themeMatchAccentS = s;
        m_themeMatchAccentL = l;
        m_themeMatchAccentValid = true;
    }
    // Soft-invalidate adaptive icon previews (optional cover-path filter).
    void invalidateIconPackPreviews(const std::string& coverPathFilter = {});
    // Cancel in-flight installed/icon decodes so Community can use the pool.
    void pauseInstalledPreviewDecodes();
    // Stop in-flight preview workers without destroying GPU textures (sleep-safe).
    void pausePreviewWorkForSleep();
    // Persist draft tint (Theme Shop → config/HOME). Call before Apply.
    void commitDraftIconPackTint();
    void setActionHintStyleState(const std::string& style) {
        m_actionHintStyle = style == "panel" ? 0 : 1;
    }
    void setAutoThemeSummary(std::string summary) {
        m_autoThemeSummary = std::move(summary);
    }
    void setCursorMotionModeState(int mode) {
        m_cursorMotionMode = std::clamp(mode, 0, 1);
    }
    void setShowPageArrowsState(bool enabled) {
        m_showPageArrows = enabled;
    }
    void setGiftWrapNewInstallsState(bool enabled) {
        m_giftWrapNewInstalls = enabled;
    }
    void setPageTransitionModeState(int mode) {
        m_pageTransitionMode = std::clamp(mode, 0, 4);
    }
    void setEndlessScrollState(bool enabled) { m_endlessScroll = enabled; }
    void setRowSidesLowState(bool enabled) { m_rowSidesLow = enabled; }

    // Holds the lock screen, glass and orientation values. Set once, before the first tab.
    void setConsoleSettings(SettingsScreen* settings) { m_console = settings; }
    // `color` is a folder's own, for the previews.
    void setFolderState(int style, int view, bool showCover, bool caseOpen, int caseShell, int color) {
        m_folderStyle = style; m_folderView = view; m_folderShowCover = showCover;
        m_folderCaseOpen = caseOpen; m_folderCaseShell = caseShell; m_folderColor = color;
    }
    void onFolderCaseChange(std::function<void(bool open, int shell)> cb) { m_folderCaseCb = std::move(cb); }
    void onFolderStyleChange(IntCb cb) { m_folderStyleCb = std::move(cb); }
    void onFolderViewChange(IntCb cb) { m_folderViewCb = std::move(cb); }
    void onFolderCoverChange(BoolCb cb) { m_folderCoverCb = std::move(cb); }

    void setThreadPool(nxui::ThreadPool* pool);
    void setRenderContext(nxui::GpuDevice* gpu, nxui::Renderer* renderer);
    void show() override;
    // The tab it opens on next (a CustomizeTab).
    void selectTab(int tab) { m_tabIndex = tab; }
    void refreshCommunityCatalog(bool forceNetwork = false);
    void requestRenderDiagnostics(int frames = 6) {
        if (frames > m_renderDebugFrames)
            m_renderDebugFrames = frames;
    }
    enum class ShelfMode {
        Installed = 0,
        Shop = 1,
    };

    bool showsCatalogRefresh() const;
    bool showsShelfBranch() const;
    ShelfMode activeShelfMode() const;
    void setActiveShelfMode(ShelfMode mode);
    // Themes / Theme Shop / Icons / Icon Shop as always-visible rail slots.
    void focusRailSlot(int tabIndex, bool shopBranch);
    // Linear focus order including inset shop rows, then Sounds/Interface/Lock.
    int currentRailFocusIndex() const;
    bool stepRailFocus(int delta);
    // For the legend: a shelf of themes or icons is on show, and its pages
    // (ZL/ZR turn them when > 1).
    bool onShelf() const { return usesCustomContentLayout(); }
    int shelfPageCount() const { return onShelf() && !m_detailOpen ? pageCount() : 1; }

    void setThemeShopState(const std::vector<ThemeShopEntry>& entries,
                           const std::string& activeId);
    void setIconPackState(const std::vector<ThemeShopEntry>& entries,
                          const std::string& activeId);
    void setPackageTransferState(const ThemeTransferState& state,
                                 std::string themeId,
                                 bool installMode);
    const ThemeShopEntry* selectedThemeShopEntry() const;
    const ThemeCatalogClient::Entry* selectedCommunityThemeEntry() const;
    const ThemeCatalogClient::Entry* findCommunityThemeEntry(const std::string& themeId) const;
    const std::vector<ThemeCatalogClient::IconEntry>& catalogIconEntries() const {
        return m_catalogIconEntries;
    }
    const std::string& communityCatalogUrl() const {
        return m_catalogClient.catalogUrl();
    }

protected:
    void buildTabs() override;
    bool usesCustomContentLayout() const override { return m_tabIndex < 2; }
    void drawCustomContent(nxui::Renderer& ren, const nxui::Rect& panel, const nxui::Rect& content, float opacity) override;
    void updateCustomContent(float dt) override;
    bool handleCustomPressA() override;
    bool handleCustomPressB() override;
    bool handleCustomPressX() override;
    bool handleCustomNavUp() override;
    bool handleCustomNavDown() override;
    bool handleCustomNavLeft() override;
    bool handleCustomNavRight() override;
    bool handleCustomTouch(nxui::Input& input, const nxui::Rect& panel, const nxui::Rect& tabs, const nxui::Rect& content) override;
    bool railUsesPeerSlots() const override { return true; }
    float tabBranchExtraHeight(int tabIndex) const override;
    float topTabRailBranchStripHeight() const override;
    void drawTabBranch(nxui::Renderer& ren, int tabIndex, const nxui::Rect& branchRect, float opacity) override;
    bool tabBranchConsumesFocus() const override;
    bool tabBranchHitTest(float x, float y, int& outTabIndex) const override;
    bool tabFocusCursorRect(nxui::Rect& outRect) const override;
    void onTabRailParentActivated(int tabIndex) override;
    bool onTabRailBranchActivated(int parentTabIndex) override;
    int topRailSlotCount() const override;
    TabGlyph topRailSlotGlyph(int slot) const override;
    std::string topRailSlotTitle(int slot) const override;
    int topRailFocusIndex() const override;
    void activateTopRailSlot(int slot) override;
    int shelfGridCols() const;
    int shelfVisibleRows() const;
    int shelfEntriesPerPage() const;
    void currentAccessibilityParts(std::string& context,
                                   std::string& position,
                                   std::string& summary,
                                   bool& forceRepeat) const override;
    std::string currentAccessibilitySummary() const override;

private:
    friend class themeshop::tabs::InstalledTab;
    friend class themeshop::tabs::CommunityTab;
    friend class themeshop::tabs::IconsTab;
    friend class themeshop::tabs::ThemeChangeTab;
    friend class themeshop::tabs::FoldersTab;
    friend class themeshop::tabs::EffectsTab;
    friend class themeshop::tabs::InterfaceTab;
    friend class themeshop::tabs::CoversTab;
    friend class themeshop::tabs::ArtworkTab;
    friend class themeshop::tabs::LockScreenTab;

    enum class PreviewPhase {
        Idle,
        Loading,
        Downloaded,
        Ready,
        Failed,
    };

    struct PreviewImageState {
        std::mutex mutex;
        PreviewPhase phase = PreviewPhase::Idle;
        int failureCount = 0;
        bool cancelled = false;
        bool adaptiveRequested = false; // load via AdaptiveIconLoad
        bool adaptive = false;          // mono result -> tint with chrome
        bool hasContrastMask = false;   // colour pack coverage twin for chrome follow
        std::uint32_t hslKey = 0;       // custom-tint fingerprint for cache reuse
        int maxSide = 0;                // decode budget used for this slot
        int pixelW = 0;
        int pixelH = 0;
        std::string url;
        std::vector<std::uint8_t> bytes;       // compressed community download
        std::vector<std::uint8_t> pixels;      // decoded RGBA (installed/icons)
        std::vector<std::uint8_t> maskPixels;  // optional contrast twin
        std::future<void> future;
        nxui::Texture texture;
        nxui::Texture contrastMask;
    };

    enum class ThemeTouchTarget {
        None,
        Search,
        Sort,
        ClearSearch,
        Refresh,
        PageDots,
        GridCard,
        DetailPreviewControl,
        DetailButton,
        DetailTintToggle,
        DetailMatchThemeToggle,
        DetailFlattenToggle,
        DetailGrayscaleToggle,
        FullscreenPreview,
        DetailBackdrop,
    };

    enum class DetailFocusArea {
        Preview,
        TintToggle,
        MatchThemeToggle,
        FlattenToggle,
        GrayscaleToggle,
        Buttons,
    };

    enum class ContentFocusArea {
        Grid,
        Header,
        Pager,
    };

    bool pollCommunityCatalog();
    void syncCommunityCatalog(const ThemeCatalogClient::Snapshot& snapshot);
    // Warm catalog + shelf covers while still on Installed so Community
    // first-focus / page flips do not pay disk/HTTP bootstrap on the focus frame.
    void ensureCommunityCatalogWarm();
    // First shelf + last Community scroll neighborhood (±1 page).
    void prefetchCommunityShelfNeighborhood();
    bool isThemesTab() const;
    bool isCommunityTab() const; // Themes tab + Shop shelf
    bool isIconsTab() const;
    bool isInstalledTab() const; // Themes tab + Installed shelf
    bool isIconsShopMode() const;
    bool isIconsInstalledMode() const;
    int currentEntryCount() const;
    int currentSelectedIndex() const;
    void setCurrentSelectedIndex(int idx);
    int currentPage() const;
    int pageCount() const;
    void setCurrentPage(int page);
    void stepPage(int delta);
    void applySearchFilter();
    bool promptSearchQuery();
    int detailScreenshotCount() const;
    std::string currentDetailCommunityPreviewPath() const;
    void clampDetailScreenshotIndex();
    void stepDetailScreenshot(int delta);
    int& currentScrollRowRef();
    void ensureSelectionVisible();
    void openDetail();
    void closeDetail();
    int detailButtonCount() const;
    void activateDetailButton(int buttonIndex);
    int hitTestGridCard(const nxui::Rect& content, float x, float y) const;
    std::string resolveCommunityPreviewUrl(const std::string& previewPath) const;
    std::string resolveCommunityPreviewUrl(const ThemeCatalogClient::Entry& entry) const;
    std::shared_ptr<PreviewImageState> communityPreviewState(const std::string& previewPath) const;
    std::shared_ptr<PreviewImageState> communityPreviewState(const ThemeCatalogClient::Entry& entry) const;
    PreviewPhase communityPreviewPhase(const std::string& previewPath) const;
    PreviewPhase communityPreviewPhase(const ThemeCatalogClient::Entry& entry) const;
    const nxui::Texture* communityPreviewTexture(const std::string& previewPath) const;
    const nxui::Texture* communityPreviewTexture(const ThemeCatalogClient::Entry& entry) const;
    std::string installedPreviewCacheKey(const std::string& previewPath,
                                         bool adaptiveLoad,
                                         const std::string& iconPackId,
                                         const switchu::icons::HslAdjust* hslOverride = nullptr) const;
    PreviewPhase installedPreviewPhase(const std::string& previewPath,
                                       bool adaptiveLoad = false,
                                       const std::string& iconPackId = {},
                                       const switchu::icons::HslAdjust* hslOverride = nullptr) const;
    const nxui::Texture* installedPreviewTexture(const std::string& previewPath,
                                                 bool adaptiveLoad = false,
                                                 const std::string& iconPackId = {},
                                                 const switchu::icons::HslAdjust* hslOverride = nullptr) const;
    bool installedPreviewAdaptive(const std::string& previewPath,
                                  bool adaptiveLoad = false,
                                  const std::string& iconPackId = {},
                                  const switchu::icons::HslAdjust* hslOverride = nullptr) const;
    const nxui::Texture* installedPreviewContrastMask(const std::string& previewPath,
                                                      bool adaptiveLoad = false,
                                                      const std::string& iconPackId = {},
                                                      const switchu::icons::HslAdjust* hslOverride = nullptr) const;
    void primeInstalledPreview(const std::string& previewPath,
                               bool adaptiveLoad = false,
                               const std::string& iconPackId = {},
                               const switchu::icons::HslAdjust* hslOverride = nullptr,
                               int maxSide = 0);
    void syncFinishedInstalledPreviewLoads();
    void trimInstalledPreviewCache();
    // Drop all installed/Icons GPU frames + CPU pixels (Frame Tap Applet headroom).
    void clearInstalledPreviewCache();
    bool selectedIconPackIsColour() const;
    // Installed Icons-tab pack: Custom tint / Flatten / Grayscale controls.
    bool showSelectedIconTintControls() const;
    IconPackTintState iconPackTintFor(const std::string& packId) const;
    IconPackTintState& selectedIconPackTint();
    const IconPackTintState& selectedIconPackTint() const;
    bool selectedIconCustomTint() const { return selectedIconPackTint().enabled; }
    void beginIconPackTintDraft();
    void discardIconPackTintDraft();
    static constexpr int kNoIconTint = -1;
    int iconTintColor() const; // as a folder's free one, or none
    void setIconTintColor(int color);
    void openIconTintPalette();
    void setIconMatchThemeEnabled(bool enabled);
    void setIconFlattenEnabled(bool enabled);
    void setIconGrayscaleEnabled(bool enabled);
    bool applyMatchThemePivotsToTint(IconPackTintState& tint,
                                     const std::string& meanSamplePath) const;
    static void tintTowards(IconPackTintState& tint, const std::string& samplePath, float h, float s, float l, bool exact);
    void retint(IconPackTintState& tint);
    void emitIconPackTint(const std::string& packId, const IconPackTintState& tint);
    switchu::icons::HslAdjust hslAdjustForPack(const std::string& packId) const;
    switchu::icons::HslAdjust hslAdjustFromTint(const IconPackTintState& tint) const;
    void primeCommunityPreview(const std::string& previewPath);
    void primeCommunityPreview(const ThemeCatalogClient::Entry& entry);
    void primeVisibleCommunityPreviews();
    void primeVisibleInstalledPreviews();
    void syncFinishedCommunityPreviewLoads();
    void clearCommunityPreviewCache();
    // Hard-drop community + installed preview GPU on hide so Frame Tap can
    // remount (~30–40 MB Applet free). Catalog/disk cache stay warm.
    void releasePreviewCachesOnHide();
    /* pressure=true: reclaim screenshots / excess covers while browsing under
     * GPU pressure. Hide path uses releasePreviewCachesOnHide() instead. */
    void trimCommunityPreviewCache(bool pressure = false);
    int previewUploadsBudgetThisFrame() const;

    VoidCb m_gridPickerOpenCb;
    IntCb m_actionHintStyleCb;
    BoolCb m_sortLargeTilesCb;
    BoolCb m_themeColorsCb;
    BoolCb m_batterySaverCb;
    BoolCb m_lockScreenCb;
    IntCb m_powerButtonActionCb;
    StringCb m_lockScreenClockFontCb;
    BoolCb m_iconContrastAdaptCb;
    IntCb m_lockScreenTransitionCb;
    IntCb m_lockScreenZoomDirCb;
    IntCb m_lockScreenWipeDirCb;
    IntCb m_lockAuthModeCb;
    BoolCb m_lockAuthGuardCb;
    IntCb m_lockAuthSetupCb;
    VoidCb m_lockAuthDisableCb;
    BoolCb m_themeLockClockFontOverrideCb;
    BoolCb m_themeIconPackOverrideCb;
    BoolCb m_themeMusicOverrideCb;
    BoolCb m_themeMusicAddToPlaylistCb;
    BoolCb m_themeMusicPlayOnApplyCb;
    IconPackTintCb m_iconPackTintCb;
    VoidCb m_autoThemeOpenCb;
    SettingsScreen* m_console = nullptr;
    int m_folderStyle = 0;
    int m_folderView = 0;
    bool m_folderShowCover = false;
    bool m_folderCaseOpen = true;
    int m_folderCaseShell = 1;
    int m_folderColor = 0;
    std::function<void(bool, int)> m_folderCaseCb;
    IntCb m_folderStyleCb;
    IntCb m_folderViewCb;
    BoolCb m_folderCoverCb;
    IntCb m_cursorMotionModeCb;
    BoolCb m_showPageArrowsCb;
    std::function<void(const switchu::sidebar::StripSetup&)> m_homeStripCb;
    std::function<void(RowShape)> m_rowShapeCb;
    BoolCb m_steamGridDbEnabledCb;
    std::function<void(bool, bool, bool)> m_steamGridDbViewFlagsCb;
    BoolCb m_steamGridDbLogoInLineCb;
    IntCb m_steamGridDbHeroQualityCb;
    IntCb m_steamGridDbHeroBlurCb;
    VoidCb m_steamGridDbApiKeyCb;
    VoidCb m_steamGridDbScrapeCb;
    std::function<void(const steamgriddb::ScrapeKinds&)> m_steamGridDbScanKindsCb;
    VoidCb m_steamGridDbClearDecodeCachesCb;
    VoidCb m_steamGridDbClearUnusedCb;
    VoidCb m_steamGridDbClearAllCb;
    std::function<const nxui::Texture*()> m_heroPreview;
    BoolCb m_giftWrapNewInstallsCb;
    IntCb m_pageTransitionModeCb;
    BoolCb m_endlessScrollCb;
    BoolCb m_rowSidesLowCb;
    VoidCb m_nextTrackCb;
    StringCb m_themeShopApplyCb;
    StringCb m_iconPackApplyCb;
    StringCb m_iconPackDownloadCb;
    StringCb m_iconPackDownloadApplyCb;
    StringCb m_iconPackDeleteCb;
    StringCb m_iconPackEditCb;
    VoidCb m_iconCatalogUpdatedCb;
    StringCb m_themeShopDeleteCb;
    StringCb m_themeShopDownloadCb;
    StringCb m_themeShopDownloadInstallCb;
    VoidCb m_netConnectCb;
    StringCb m_searchRequestCb;

    int m_gridColumns = 5;
    int m_gridRows = 3;
    bool m_gridOfCartridges = false; // that size is of the cartridges' own grid
    int m_actionHintStyle = 1;
    bool m_sortLargeTiles = true;
    bool m_batterySaver = false;
    bool m_themeColors = false;
    bool m_lockScreenEnabled = false;
    int m_powerButtonAction = 0;
    std::string m_lockScreenClockFont;
    std::string m_lockClockAssetsRoot;
    std::string m_lockClockThemeFontPath;
    std::vector<switchu::lockfonts::Entry> m_lockClockFontEntries;
    std::unordered_map<std::string, std::unique_ptr<nxui::Font>> m_lockClockPreviewFonts;
    bool m_frameTapLiteEngaged = false;
    bool m_iconContrastAdapt = true;
    int m_lockScreenTransition = 0;
    int m_lockScreenZoomDir = 0;
    int m_lockScreenWipeDir = 1;
    int m_lockAuthMode = 0;
    bool m_lockAuthGuardSettings = true;
    bool m_lockAuthEnabled = false;
    bool m_themeLockClockFontOverride = true;
    bool m_themeIconPackOverride = true;
    bool m_themeMusicOverride = true;
    bool m_themeMusicAddToPlaylist = true;
    bool m_themeMusicPlayOnApply = true;
    bool m_themeMatchAccentValid = false;
    float m_themeMatchAccentH = 0.f;
    float m_themeMatchAccentS = 0.55f;
    float m_themeMatchAccentL = 0.55f;
    // Committed tints (match config / HOME / Icons grid cards).
    std::unordered_map<std::string, IconPackTintState> m_iconPackTints;
    // Live HSL edit while the detail sheet is open - preview only until Apply.
    bool m_draftTintActive = false;
    std::string m_draftTintPackId;
    IconPackTintState m_draftTint;
    const nxui::Input* m_input = nullptr;
    std::string m_autoThemeSummary;
    int m_cursorMotionMode = 0;
    bool m_showPageArrows = true;
    switchu::sidebar::StripSetup m_homeStrip;
    RowShape m_rowShape = RowShape::Tall;
    ShellColors m_shellColors{};
    std::function<void(const ShellColors&)> m_shellColorsCb;
    bool m_steamGridDbEnabled = true;
    bool m_steamGridDbShowInGrid = true;
    bool m_steamGridDbShowInDynamicLine = true;
    bool m_steamGridDbShowInFolders = true;
    bool m_steamGridDbShowLogoInDynamicLine = true;
    int m_steamGridDbHeroQuality = 2;
    int m_steamGridDbHeroBlur = 0;
    steamgriddb::ScrapeKinds m_steamGridDbScan;
    bool m_steamGridDbHasApiKey = false;
    bool m_steamGridDbRunning = false;
    bool m_giftWrapNewInstalls = true;
    int m_pageTransitionMode = 0;
    bool m_endlessScroll = false;
    bool m_rowSidesLow = false;
    std::string m_searchQuery;
    CatalogSortMode m_catalogSortMode = CatalogSortMode::Newest;
    std::vector<ThemeShopEntry> m_allThemeShopEntries;
    std::vector<ThemeShopEntry> m_themeShopEntries;
    std::string m_themeShopSelectedId;
    std::vector<ThemeShopEntry> m_allIconPackEntries;
    std::vector<ThemeShopEntry> m_iconPackEntries;
    std::string m_iconPackSelectedId;

    nxui::ThreadPool* m_threadPool = nullptr;
    nxui::GpuDevice* m_gpu = nullptr;
    nxui::Renderer* m_renderer = nullptr;
    ThemeCatalogClient m_catalogClient;
    ThemeTransferState m_communityTransferState;
    ThemeTransferState m_packageTransferState;
    std::unordered_map<std::string, std::shared_ptr<PreviewImageState>> m_communityPreviewCache;
    std::unordered_map<std::string, std::shared_ptr<PreviewImageState>> m_installedPreviewCache;
    std::vector<ThemeCatalogClient::Entry> m_allCommunityEntries;
    std::vector<ThemeCatalogClient::Entry> m_communityEntries;
    std::vector<ThemeCatalogClient::IconEntry> m_catalogIconEntries;
    std::string m_communitySelectedId;
    std::string m_packageTransferThemeId;
    bool m_packageTransferInstallMode = false;
    bool m_hasPendingCommunityPreviewWork = false;
    bool m_hasPendingInstalledPreviewWork = false;
    std::uint64_t m_communityRevision = 0;
    // Set on each Theme Shop open so Community/Icons re-pull index.json even
    // when a disk cache already exists (renames, new themes, badge flags).
    bool m_catalogNeedsNetworkRefresh = true;
    bool m_detailOpen = false;
    bool m_detailFullscreen = false;
    // Snap blue ring to grid selection after detail close (no Apply->card lerp).
    bool m_snapGridFocus = false;
    ContentFocusArea m_contentFocusArea = ContentFocusArea::Grid;
    DetailFocusArea m_detailFocusArea = DetailFocusArea::Buttons;
    int m_headerButtonIndex = 0;
    int m_detailButtonIndex = 0;
    int m_detailPreviewButtonIndex = 0;
    int m_detailScreenshotIndex = 0;
    nxui::AnimatedFloat m_detailSheetAnim{0.f};
    nxui::AnimatedFloat m_detailFullscreenAnim{0.f};
    // Soft eShop page flip: 1 → 0 after stepPage (sign in m_pageSlideFrom).
    nxui::AnimatedFloat m_pageSlideAnim{0.f};
    float m_pageSlideFrom = 0.f;
    bool m_previewPausedWhileHidden = false;
    int m_installedScrollRow = 0;
    int m_communityScrollRow = 0;
    int m_iconPackScrollRow = 0;
    ShelfMode m_themesShelfMode = ShelfMode::Installed;
    ShelfMode m_iconsShelfMode = ShelfMode::Installed;
    bool m_shopBranchFocused = false;
    nxui::Rect m_shopBranchRect{};
    nxui::Rect m_themeShopBranchRect{};
    nxui::Rect m_iconShopBranchRect{};
    int m_lastCustomTabIndex = -1;
    std::string m_lastPreviewPrimeKey;
    ThemeTouchTarget m_themeTouchTarget = ThemeTouchTarget::None;
    int m_themeTouchIndex = -1;
    float m_themeTouchStartX = 0.f;
    float m_themeTouchStartY = 0.f;
    int m_renderDebugFrames = 0;
};
