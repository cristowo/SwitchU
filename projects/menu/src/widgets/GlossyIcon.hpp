#pragma once
#include <nxui/widgets/GlassWidget.hpp>
#include <nxui/core/Texture.hpp>
#include <nxui/core/Animation.hpp>
#include <nxui/Theme.hpp>
#include "core/AppLayoutMode.hpp"
#include "core/FolderStore.hpp"
#include "core/GridModel.hpp"
#include "widgets/FolderStyleDraw.hpp"
#include "widgets/ThemeTone.hpp"
#include "widgets/WidgetFace.hpp"
#include "sidebar/SidebarAnimation.hpp"
#include <array>
#include <string>
#include <memory>
#include <vector>
#include <algorithm>
#include <future>
#include <functional>
#include <nxui/core/Types.hpp>
#include <nxui/core/Silhouette.hpp>

namespace nxui { class Font; class ThreadPool; }
struct WidgetGifDecodeState;



class GlossyIcon : public nxui::GlassWidget {
public:
    GlossyIcon();
    ~GlossyIcon() override;

    void setTitle(const std::string& t) { m_title = t; }
    const std::string& title() const    { return m_title; }

    void setTexture(nxui::Texture* tex) { m_tex = tex; }
    nxui::Texture* texture() const      { return m_tex; }

    // Single-row only: tall 2:3 frame (apps with poster art, or folders when
    // posters are enabled). Grid view ignores this.
    void setPosterFrame(bool enabled) { m_posterFrame = enabled; }
    bool usesPosterFrame() const { return m_posterFrame; }

    // How much of a cartridge (or card, or box: `shell`) it is, 0 a tile, 1 the
    // whole of it, and how far it is turned (nxui::Tilt). The row sets them as
    // it draws it.
    void setCartridge(float amount, float turn = 0.f, RowShape shell = RowShape::Square,
                      int colorChoice = kShellOwnColor) {
        m_cartridge = amount; m_turn = turn; m_shell = shell;
        m_shellColor = shellColor(shell, switchu::tones::apply(colorChoice, m_titleId), m_coverColor);
    }
    // The shell of its own, on the row where each game has one, and its colour.
    void setOwnShell(RowShape shell, int color) { m_ownShell = shell; m_ownShellColor = color; }
    RowShape ownShell() const { return m_ownShell; }
    int ownShellColor() const { return m_ownShellColor; }
    const nxui::Color& shellColorNow() const { return m_shellColor; } // of the one it is in
    // The main colour of its art (switchu::coverColor), once it is loaded.
    void setCoverColor(int color) { m_coverColor = color; }
    int coverColor() const { return m_coverColor; }
    // Where its art goes on a shell of that size.
    static nxui::Rect cartridgeLabel(RowShape shell, const nxui::Rect& body);
    // The shell without its art, and before it the edge it shows when turned.
    static void drawShell(nxui::Renderer& ren, RowShape shell, const nxui::Rect& body,
                          const nxui::Color& base, float radius, float light, float alpha);
    static void drawShellSides(nxui::Renderer& ren, RowShape shell, const nxui::Rect& body,
                               float radius, float depth, const nxui::Color& color);
    static void drawShellBack(nxui::Renderer& ren, RowShape shell, const nxui::Rect& body, const nxui::Color& color,
                              float radius);
    static nxui::Silhouette shellOutline(RowShape shell, const nxui::Rect& body, float radius);
    // What it covers on the screen, drawn in `body` as it is turned now; empty,
    // a rounded rect.
    nxui::Silhouette contour(const nxui::Rect& body, float radius) const;
    // The corners of a small shell are not as round as a tile's.
    static float labelRadius(RowShape shell, const nxui::Rect& label) {
        return label.width * (shell == RowShape::Disc ? 0.5f : isGameBox(shell) ? 0.012f
            : shell == RowShape::Gba ? 0.03f : isSwitchCard(shell) && shell != RowShape::Cartridge ? 0.05f : 0.07f);
    }
    static float shellRadius(RowShape shell, float tileRadius, float width) {
        if (shell == RowShape::Disc) return width * 0.5f;
        return std::min(tileRadius, width * (isGameBox(shell) ? 0.04f : 0.105f));
    }
    // Over the art, once drawn: the cut of a card, the plastic of a box.
    static void drawOverArt(nxui::Renderer& ren, RowShape shell, const nxui::Rect& body,
                             const nxui::Color& base, float light, float alpha);
    // The light that goes across the art as it turns.
    static void drawShine(nxui::Renderer& ren, RowShape shell, const nxui::Rect& body, const nxui::Vec2& angles,
                          float alpha);
    // Off, no light on the shells nor on what is in them, and the solid folders
    // open at once (battery saver).
    static void setReflections(bool on) { s_reflections = on; }
    // What the player chose (kShellOwnColor...), for a cover of that main colour.
    static nxui::Color shellColor(RowShape shell, int choice = kShellOwnColor, int coverColor = -1);
    // Where the player leans it and, for the focused one, that it swings on its
    // own; then where it is now.
    void leanTo(const nxui::Vec2& angles, bool swings) { m_leanTarget = angles; m_swings = swings; }
    nxui::Vec2 lean() const {
        const float shown = isWidget() || isFolder3d() ? 1.f : isCardCase() ? 0.f : std::clamp(m_cartridge, 0.f, 1.f);
        return {m_lean.x + switchu::widgets::pinSwing(m_swingTime) * m_swing * shown, m_lean.y};
    }

    void setGameCardTexture(nxui::Texture* tex) { m_gameCardTex = tex; }
    nxui::Texture* gameCardTexture() const      { return m_gameCardTex; }

    void setTitleId(uint64_t id)  { m_titleId = id; }
    uint64_t titleId() const      { return m_titleId; }

    void setSuspended(bool s)     { m_suspended = s; }
    bool isSuspended() const      { return m_suspended; }
    void setMotionPaused(bool paused) { m_motionPaused = paused; }
    bool motionPaused() const { return m_motionPaused; }
    // Focus grow/glow straight to rest: a handoff under a cover that already
    // shows the focused tile grown must not replay the outBack overshoot.
    void settleFocus() {
        m_focusScale.setImmediate(m_focused ? kFocusScale : 1.f);
        m_focusGlow.setImmediate(m_focused ? 1.f : 0.f);
        m_folderOpen.setImmediate(m_focused ? 1.f : 0.f);
    }
    static constexpr float kFocusScale = 1.075f;

    void setIsGameCard(bool gc)     { m_isGameCard = gc; }
    bool isGameCard() const         { return m_isGameCard; }

    void setNotLaunchable(bool nl)  { m_notLaunchable = nl; }
    bool isNotLaunchable() const    { return m_notLaunchable; }
    // 3DS-style wrap: draw a gift face instead of title art (always 1×1).
    void setGifted(bool gifted) { m_gifted = gifted; }
    bool isGifted() const { return m_gifted; }
    void setGiftTexture(nxui::Texture* tex) { m_giftTex = tex; }
    nxui::Texture* giftTexture() const { return m_giftTex; }
    // Wiggle → pop + confetti, then invoke onDone (persist unwrap / reveal art).
    // onBurst fires once at the confetti pop (good for SFX).
    void startGiftUnwrap(nxui::VoidCallback onDone = {},
                         nxui::VoidCallback onBurst = {});
    bool isGiftUnwrapping() const { return m_giftUnwrapActive; }
    // Finish early (grid rebuild / destructor) so the store unwrap is not lost.
    void completeGiftUnwrapNow();
    void setLoadingColor(const nxui::Color& color) { m_loadingColor = color; }
    void setEntryKind(GridEntryKind kind) { m_entryKind = kind; }
    GridEntryKind entryKind() const { return m_entryKind; }
    void setFolderPreviewCount(int count) { m_folderPreviewCount = count; }
    void setFolderVisualSeed(std::uint32_t seed) { m_folderVisualSeed = seed; }
    void setFolderColorIndex(int index) { m_folderColorIndex = index; }
    // Not owned (WiiUMenuApp::folderLogoTexture keeps it alive).
    void setFolderLogo(nxui::Texture* logo) { m_folderLogo = logo; }
    void setFolderStyleIndex(int index) { m_folderStyleIndex = index; }
    int folderStyleIndex() const { return m_folderStyleIndex; }
    // Its tile does not turn: what it shows does (WidgetFace::lean).
    bool isWidget() const { return m_entryKind == GridEntryKind::Widget; }
    // A pin with its picture: only that, no tile behind it.
    bool isPin() const {
        return m_entryKind == GridEntryKind::Widget && m_face.type == switchu::widgets::WidgetType::Pin
            && (m_widgetExternalTexture || !m_widgetAssetPath.empty());
    }
    // Chosen, the light goes around its shape: no frame.
    bool hasOwnRing() const { return isPin() && m_widgetLogoTexture && m_widgetLogoTexture->valid(); }
    // A photo in its frame, or a machine of the music's: that alone too.
    bool isFramed() const { return isWidget() && m_face.framed(); }
    // A widget with no card, that turns by itself as it is drawn.
    bool standsAlone() const { return isPin() || isBare(); }
    bool isBare() const { return isWidget() && m_faceLive && switchu::widgets::isBare(m_face, *m_faceLive); }
    // A folder drawn as a case for cards: it turns with the shells of the row.
    bool isCardCase() const {
        return m_entryKind == GridEntryKind::Folder
            && switchu::folders::folderStyleIsCase(m_folderStyleIndex);
    }
    bool isSquareCase() const { return isCardCase() && m_folderStyleIndex == switchu::folders::kFolderStyleCaseSquare; }
    bool isFolder3d() const {
        return m_entryKind == GridEntryKind::Folder && m_folderStyleIndex == switchu::folders::kFolderStyle3d;
    }
    bool isSolidFolder() const { return isCardCase() || isFolder3d(); }
    void setFolderShells(const decltype(switchu::folders::FolderStyleDrawArgs::shells)& shells) { m_folderShells = shells; }
    bool showsFolderPeek(const nxui::Texture* tex) const {
        return std::find(m_folderPeeks.begin(), m_folderPeeks.begin() + m_folderPeekCount, tex)
            != m_folderPeeks.begin() + m_folderPeekCount;
    }
    void setFolderShowCover(bool show) { m_folderShowCover = show; }
    void setFolderCoverTexture(nxui::Texture* tex) { m_folderCover = tex; }
    nxui::Texture* folderCoverTexture() const { return m_folderCover; }
    void setFolderCoverTitleId(std::uint64_t id) { m_folderCoverTitleId = id; }
    void setFolderCoverIsPoster(bool isPoster) { m_folderCoverIsPoster = isPoster; }
    bool folderCoverIsPoster() const { return m_folderCoverIsPoster; }
    void setFolderPeekComposite(bool composite) { m_folderPeekComposite = composite; }
    bool folderPeekComposite() const { return m_folderPeekComposite; }
    void setFolderPeekTextures(const std::array<nxui::Texture*, switchu::folders::kFolderPeekMax>& peeks,
                               int count) {
        m_folderPeeks = peeks;
        m_folderPeekCount = std::clamp(count, 0, switchu::folders::kFolderPeekMax);
    }
    void setFolderPeekGrid(int columns, int rows) {
        m_folderPeekColumns = std::clamp(columns, 1, switchu::folders::kFolderPeekMaxColumns);
        m_folderPeekRows = std::clamp(rows, 1, switchu::folders::kFolderPeekMaxRows);
    }
    int folderPeekColumns() const { return m_folderPeekColumns; }
    int folderPeekRows() const { return m_folderPeekRows; }
    int folderPeekCount() const { return m_folderPeekCount; }
    void clearFolderPeeks() {
        m_folderPeeks.fill(nullptr);
        m_folderPeekCount = 0;
        m_folderPeekColumns = 2;
        m_folderPeekRows = 3;
    }
    void setThemeMode(nxui::ThemeMode mode) { m_themeMode = mode; }
    void setFont(nxui::Font* font) { m_font = font; }  // folder tiles carry their name
    // The menu's widget: what it shows, and its pictures' files (either may be
    // empty). They load with the page (below); the same files are kept.
    void setWidget(const switchu::widgets::WidgetFace& face, const switchu::widgets::FaceLive* live,
                   const std::string& picturePath, const std::string& logoPath = {});
    switchu::widgets::WidgetFace& widgetFace() { return m_face; }
    // The same with the pictures as they are now, to draw it elsewhere.
    const switchu::widgets::WidgetFace& widgetFaceNow();
    bool hasWidgetImageAsset() const { return !m_widgetAssetPath.empty(); }
    const std::string& widgetImageAssetPath() const { return m_widgetAssetPath; }
    bool isWidgetImageAssetLoaded() const;
    bool widgetImageAssetLoadAttempted() const { return m_widgetAssetLoadAttempted; }
    bool startWidgetImageAssetLoad(nxui::ThreadPool& threadPool,
                                   nxui::GpuDevice& gpu,
                                   nxui::Renderer& renderer);
    bool pollWidgetImageAssetLoad(nxui::GpuDevice& gpu,
                                  nxui::Renderer& renderer);
    bool isWidgetImageAssetLoading() const;
    bool unloadWidgetImageAsset();
    void allowWidgetImageAssetRetry();
    switchu::widgets::WidgetType widgetType() const { return m_face.type; }
    void copyWidgetPresentationFrom(GlossyIcon& source);
    // `forShell`: the cells are its cartridge's (the grid of them), not a wide
    // or tall face's.
    void setGridSpan(int columns, int rows, bool forShell = false) {
        m_face.columns = m_widgetColumns = std::max(1, columns);
        m_face.rows = m_widgetRows = std::max(1, rows);
        m_spanForShell = forShell;
    }
    bool hasWideFace() const {
        return !m_spanForShell && switchu::widgets::isLandscapeWideGameTile(m_widgetColumns, m_widgetRows);
    }
    bool hasTallFace() const {
        return !m_spanForShell && switchu::widgets::isTallPosterGameTile(m_widgetColumns, m_widgetRows);
    }
    // Non-owning. Shown until the full-size art arrives; null when unavailable.
    void setThumbnails(const nxui::Texture* iconAtlas, const nxui::Rect& iconSource,
                       const nxui::Texture* wideAtlas, const nxui::Rect& wideSource) {
        m_iconThumb = iconAtlas;
        m_iconThumbSource = iconSource;
        m_wideThumb = wideAtlas;
        m_wideThumbSource = wideSource;
    }
    void setWideGameTextures(nxui::Texture* hero, nxui::Texture* logo) {
        m_wideGameHero = hero;
        m_wideGameLogo = logo;
    }
    nxui::Texture* wideGameHero() const { return m_wideGameHero; }
    nxui::Texture* wideGameLogo() const { return m_wideGameLogo; }
    void setTallGamePoster(nxui::Texture* poster) { m_tallGamePoster = poster; }
    nxui::Texture* tallGamePoster() const { return m_tallGamePoster; }
    int gridSpanColumns() const { return m_widgetColumns; }
    int gridSpanRows() const { return m_widgetRows; }

    // fadeSeconds: how long the opacity takes once the delay is over.
    void startAppear(float delay, float fadeSeconds = 0.3f);
    // Reverse of a tile appear: fly back into `target` while shrinking out.
    void startDisappear(const nxui::Rect& target, float delay, float dur);
    // Travel into the laid-out slot from `from` without scaling or fading.
    // Used when two tiles trade places and each one slides across the gap the
    // other left behind.
    void startGlideFrom(const nxui::Rect& from, float dur);
    void forceVisible();

    void setAppearOrigin(const nxui::Rect& origin) {
        m_appearOrigin = origin; m_hasAppearOrigin = true;
    }

    void setJiggle(bool on, float phaseSeed = 0.f);
    // One-shot celebrate jiggle (same motion as edit-mode, auto-stops).
    void pulseJiggle(float seconds, float phaseSeed = 0.f);
    bool isJiggling() const { return m_jiggle; }

    void setFocusable(bool f) { m_focusable = f; }
    bool isFocusable() const override { return m_focusable; }
    void onFocusGained() override;
    void onFocusLost() override;
    bool isFocusShown() const { return m_focused; }
    /// Live focus pop applied at draw time (SelectionCursor must match this).
    float focusScaleValue() const { return m_focusScale.value(); }
    float focusScaleTarget() const { return m_focusScale.target(); }

protected:
    void onRender(nxui::Renderer& ren) override;
    void onContentUpdate(float dt) override;
    void onContentRender(nxui::Renderer& ren) override;

private:
    nxui::Vec2 turnedBy() const {
        if (isWidget() && !standsAlone()) return {m_turn, 0.f}; // its card, only on the row
        return nxui::Vec2{isBare() ? switchu::widgets::leanAside(m_face, *m_faceLive, m_turn) : m_turn, 0.f} + lean();
    }
    nxui::Rect folderBody(const nxui::Rect& r) const { // a 3D one is a little smaller than its tile
        const float in = isFolder3d() ? std::min(r.width / m_widgetColumns, r.height / m_widgetRows) * 0.035f : 0.f;
        return r.shrunk(in);
    }
    float thickness(const nxui::Rect& body) const { // of its edge
        if (isPin()) return 0.f;
        if (isFramed()) return std::min(body.width, body.height) * switchu::widgets::kFrameDepth;
        return nxui::lerpf(10.f, body.width * shellDepth(m_shell), std::clamp(m_cartridge, 0.f, 1.f));
    }
    void drawCaseBackdrop(nxui::Renderer& ren, const nxui::Rect& cover, float radius, float alpha) const;

    std::string m_title;
    float m_cartridge = 0.f;
    float m_turn = 0.f;
    RowShape m_shell = RowShape::Square;
    nxui::Color m_shellColor{};
    RowShape m_ownShell = RowShape::Cartridge;
    int m_ownShellColor = kShellSameColor;
    int m_coverColor = -1;
    float m_light = 1.f; // of the art, as it turns away
    nxui::Vec2 m_lean{};
    nxui::Vec2 m_leanTarget{};
    static inline bool s_reflections = true;
    bool m_swings = false;
    float m_swing = 0.f, m_swingTime = 0.f; // how much, from 0 at rest
    nxui::Texture*    m_tex = nullptr;
    nxui::Texture*    m_gameCardTex = nullptr;
    nxui::Texture*    m_wideGameHero = nullptr;
    nxui::Texture*    m_wideGameLogo = nullptr;
    const nxui::Texture* m_iconThumb = nullptr;
    const nxui::Texture* m_wideThumb = nullptr;
    nxui::Rect        m_iconThumbSource{};
    nxui::Rect        m_wideThumbSource{};
    nxui::Texture*    m_tallGamePoster = nullptr;
    uint64_t    m_titleId = 0;
    bool        m_focused = false;
    bool        m_focusable = true;
    bool        m_suspended = false;
    bool        m_motionPaused = false;
    bool        m_isGameCard = false;
    bool        m_notLaunchable = false;
    bool        m_gifted = false;
    nxui::Texture* m_giftTex = nullptr;
    bool        m_giftUnwrapActive = false;
    bool        m_giftUnwrapRevealed = false;
    bool        m_giftUnwrapBurstSpawned = false;
    float       m_giftUnwrapT = 0.f;
    nxui::VoidCallback m_onGiftUnwrapDone;
    nxui::VoidCallback m_onGiftUnwrapBurst;
    struct GiftParticle {
        float x = 0.f, y = 0.f;
        float vx = 0.f, vy = 0.f;
        float life = 0.f, maxLife = 0.f;
        float size = 4.f;
        float spin = 0.f, angle = 0.f;
        nxui::Color color{1.f, 1.f, 1.f, 1.f};
    };
    std::vector<GiftParticle> m_giftParticles;
    bool        m_posterFrame = false;
    nxui::Color m_loadingColor = nxui::Color::white();
    float       m_suspendPulse = 0.f;

    nxui::AnimatedFloat m_animScale;
    nxui::AnimatedFloat m_appearOpacity;
    nxui::AnimatedFloat m_focusScale;
    nxui::AnimatedFloat m_focusGlow;
    nxui::AnimatedFloat m_folderOpen; // a solid one's, while it is the focused one
    nxui::AnimatedFloat m_jiggleAmount;
    bool          m_jiggle      = false;
    float         m_jigglePhase = 0.f;
    float         m_jiggleSeed  = 0.f;
    float         m_jigglePulseRemain = 0.f;
    float         m_giftFlash = 0.f;
    float         m_appearDelay = 0.f;
    float         m_appearTimer = 0.f;
    float         m_appearFadeSeconds = 0.3f;
    bool          m_appearing   = false;
    nxui::Rect    m_appearOrigin{};
    bool          m_hasAppearOrigin = false;
    bool          m_disappearing = false;
    GridEntryKind m_entryKind = GridEntryKind::Application;
    int           m_folderPreviewCount = 0;
    std::uint32_t m_folderVisualSeed = 0;
    int           m_folderColorIndex = 0;
    nxui::Texture* m_folderLogo = nullptr;
    int           m_folderStyleIndex = 0;
    bool          m_folderShowCover = false;
    nxui::Texture* m_folderCover = nullptr;
    bool          m_folderCoverIsPoster = false;
    bool          m_folderPeekComposite = false;
    std::array<nxui::Texture*, switchu::folders::kFolderPeekMax> m_folderPeeks{};
    int           m_folderPeekCount = 0;
    decltype(switchu::folders::FolderStyleDrawArgs::shells) m_folderShells{};
    int           m_folderPeekColumns = 2;
    int           m_folderPeekRows = 3;
    std::uint64_t m_folderCoverTitleId = 0;
    nxui::ThemeMode m_themeMode = nxui::ThemeMode::Dark;
    nxui::Font*   m_font = nullptr;
    switchu::widgets::WidgetFace m_face;
    const switchu::widgets::FaceLive* m_faceLive = nullptr; // the menu's
    float m_discAngle = 0.f; // of its song's record, a frame ago
    int m_widgetColumns = 1;
    bool m_spanForShell = false;
    int m_widgetRows = 1;
    std::string m_widgetAssetPath;
    std::string m_widgetLogoPath;
    int m_widgetAssetSide = 0; // decoded to this many pixels at most
    bool m_widgetAssetLoadAttempted = false;
    std::shared_ptr<WidgetGifDecodeState> m_widgetGifDecode;
    std::future<void> m_widgetGifDecodeFuture;
    std::size_t m_widgetGifUploadIndex = 0;
    std::unique_ptr<nxui::Texture> m_widgetTexture;
    nxui::Texture* m_widgetExternalTexture = nullptr;
    std::unique_ptr<nxui::Texture> m_widgetLogoTexture;
    nxui::Texture* m_widgetExternalLogo = nullptr;
    SidebarAnimation m_widgetAnimation;
};
