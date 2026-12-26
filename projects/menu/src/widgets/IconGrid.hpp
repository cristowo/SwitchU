#pragma once
#include <nxui/widgets/Widget.hpp>
#include <nxui/focus/FocusManager.hpp>
#include <nxui/core/Types.hpp>
#include <nxui/core/Animation.hpp>
#include <nxui/core/Silhouette.hpp>
#include "core/AppLayoutMode.hpp"
#include <vector>
#include <memory>
#include <functional>


class GlossyIcon;

struct IconAppearOptions {
    float baseDelay = 0.f;
    float stagger   = 0.40f;
    bool  fromTile  = false;
    nxui::Rect origin{};
};

class IconGrid : public nxui::Widget {
public:
    IconGrid();

    void setup(std::vector<std::shared_ptr<GlossyIcon>> icons,
               int cols, int rows,
               float cellW, float cellH,
               float padX, float padY);
    void reconfigureLayout(int cols, int rows,
                           float cellW, float cellH,
                           float padX, float padY);

    // animate=false snaps immediately (boot / rebuild). animate=true plays the
    // grid ↔ single-row morph used when the user toggles layout.
    void setLayoutMode(AppLayoutMode mode, bool animate = true);
    AppLayoutMode layoutMode() const { return m_layoutMode; }
    bool isDynamicLine() const { return m_layoutMode == AppLayoutMode::DynamicLine; }
    bool isDynamicLineScrolling() const;
    bool isLineDragActive() const { return m_lineDragActive; }
    // Touch-drag the carousel: finger-follow while held, then snap to a title.
    void beginLineDrag();
    void dragLineToTouchDelta(float touchDeltaX);
    // Returns the focused global index after settle, or -1.
    int endLineDrag();
    int nearestFocusableToLineOffset() const;
    bool isLayoutMorphing() const { return m_layoutMorphing; }
    // After a model rebuild remaps global indices (compact line ↔ padded grid),
    // re-anchor morph page + line scroll to the focused title so the cursor and
    // tiles blend into the correct grid cells.
    void rebindLayoutMorphAnchor();
    void setDynamicLineUpTarget(nxui::Widget* target);
    void setDynamicLineDownTarget(nxui::Widget* target);
    // Tall: only the tiles with a Poster frame (apps with poster.img); the
    // others stay square. Wide: every tile, art or not.
    void setRowShape(RowShape shape) {
        if (m_rowShape == shape) return;
        m_rowShape = shape;
        m_lineLayoutCacheCount = -1;
    }
    RowShape rowShape() const { return m_rowShape; }
    // The player's colour for each shell (kShellOwnColor...); Mixed: for the
    // games that have none of their own there.
    void setShellColors(const std::array<int, kRowShapes>& colors) { m_shellColors = colors; }
    // A game of the row of cartridges (folders, widgets and gifts stay tiles).
    bool isCartridge(const GlossyIcon& icon) const;
    // Turned to the middle at the sides of the row, and never see-through there:
    // those, and the widgets among them.
    bool isSolid(const GlossyIcon& icon) const;
    // The shell it is drawn in now, and how much of it: 0 a tile, 1 all of it.
    // The row has its own; the grid, only inside a card case.
    RowShape shellOf(const GlossyIcon& icon) const { return shellNow(icon).shape; }
    float cartridgeAmount(const GlossyIcon& icon) const { return shellNow(icon).amount; }
    void dress(GlossyIcon& icon, float turn = 0.f) const; // in its shell, to be drawn
    struct Worn { RowShape shape; nxui::Color color; float turn; };
    Worn wornBy(GlossyIcon& icon) const; // as the focused one is seen (it only has its colour while it is drawn)
    // The games of the grid in that shell (Square: none; Mixed: each in its own,
    // standing on shelves). In a card case the cells have the shape of the shell
    // already; neither there nor on a shelf is an empty cell drawn.
    void setCardCase(bool inCase, RowShape shell);
    void setShelfColor(const nxui::Color& color) { m_shelfColor = color; }
    // Leans the focused game that way (nxui::Tilt angles), and it swings a little
    // from there; the others stand up.
    void leanFocused(const nxui::Vec2& angles, bool swings);
    // How that tile is turned on the screen now, for the ring around it.
    nxui::Silhouette contourOf(GlossyIcon& tile, const nxui::Rect& body, float radius) const;
    // When true (logos off), single-row tiles sit at mid-band; when false they
    // stay in the lower half so the logo band above remains clear. `allRise`:
    // no logo there, so whatever is focused goes up to the middle.
    void setLineVerticallyCentered(bool centered, bool allRise) {
        if (m_lineVerticallyCentered == centered && m_lineAllRise == allRise) return;
        m_lineVerticallyCentered = centered;
        m_lineAllRise = allRise;
        m_lineLayoutCacheCount = -1;
    }
    bool lineAllRise() const { return m_lineAllRise; }
    void invalidateLineLayout() { m_lineLayoutCacheCount = -1; }
    // After a game changed its shell: the page's tiles take the shape of theirs.
    void refitTiles() {
        invalidateLineLayout();
        if (m_layoutMode == AppLayoutMode::Grid && !m_sliding && !m_bumping) positionPage(m_page, 0.f);
    }
    // Y center of the idle single-row shelf (matches dynamicIconRect).
    float lineShelfCenterY() const;
    // Focused tile height at rest (base × focus scale) for folder glass hugging.
    float lineFocusedTileHeight() const;

    void setPage(int page);
    int  currentPage()  const { return m_page; }
    int  totalPages()   const { return m_totalPages; }
    int  columns()      const { return m_cols; }
    int  rowsPerPage()  const { return m_rows; }
    int  iconsPerPage() const { return m_cols * m_rows; }

    nxui::FocusManager& focusManager() { return m_focus; }
    const std::vector<std::shared_ptr<GlossyIcon>>& allIcons() const { return m_allIcons; }

    std::vector<GlossyIcon*> pageIcons() const;

    int hitTest(float screenX, float screenY) const;
    nxui::Rect focusedDisplayRect() const;
    // `icon`: the tile it is for, that may not fill its cells (cellsRect).
    nxui::Rect gridSpanRect(int globalIndex, int columns, int rows, const GlossyIcon* icon = nullptr) const;
    nxui::Rect gridSpanRect(int globalIndex, const GlossyIcon& icon) const;
    // Top-left cell, on this page, of a tile of this size centred on a point.
    int spanAnchorAt(nxui::Vec2 center, int columns, int rows) const;
    // Bounds of the laid-out cell block (not the whole widget rect).
    nxui::Rect contentRect() const;
    void setGridSideTargets(std::vector<nxui::Widget*> left,
                            std::vector<nxui::Widget*> right);

    int focusedGlobalIndex() const;
    // durationSec < 0 uses the default line scroll; ignored when instant.
    // dir: the way the row goes when it is endless (0: the shortest).
    bool focusGlobalIndex(int idx, bool instant = false, float durationSec = -1.f, int dir = 0);
    bool swapSlots(int a, int b);
    // Every cell of page a with the same cell of page b (big tiles never
    // cross a page, so each page moves as one block), one layout for all.
    bool swapPages(int a, int b);
    // A short push of the page's tiles toward dir and back: the page moved.
    void nudgePage(int dir);

    void startAppearAnimation(const IconAppearOptions& opt = IconAppearOptions{});
    // Mirror of a fromTile appear: icons fly back into opt.origin, last in, first out.
    void startDisappearAnimation(const IconAppearOptions& opt, float dur);
    // The page's tiles drop in from above the screen, lowest first.
    void startCascadeAnimation();
    // The page's icons fade in where they stand.
    void startFadeAnimation();

    // Move-mode swap effect. Glides the tile that a placement displaced from
    // (displacedPrevious) into the slot it ended up in (displacedCurrent).
    // Tiles that stay on the visible page glide across the gap; one arriving
    // from another page slides in from the side that page lies on. Call after
    // the model rebuild, since the rebuild force-visibles every icon. The tile
    // the player was holding is deliberately left alone: it is already drawn
    // where it was dropped, under the edit ghost.
    void animateDisplacedTile(int displacedPrevious, int displacedCurrent);

    // dir: the side it comes from (0: by the page numbers).
    void startPageTransition(int targetPage, int dir = 0);
    bool isTransitioning() const { return m_sliding; }

    void bumpEdge(int dir);

    // Config::pageTransitionMode: 0 slide, 1 pop in, 2 fade in, 3 none, 4 fall in.
    void setPageTransition(int mode) { m_pageTransition = mode; }
    // Endless: in the row the first game follows the last.
    void setLoops(bool loops);
    // The game `index` of the row, that goes on past its ends when endless; or -1.
    int rowIndex(int index) const;
    // How many games apart they are, as the row shows them.
    int rowDistance(int a, int b) const;
    void setEdgePaging(bool enabled) { m_edgePaging = enabled; }
    void onEdgePage(std::function<void(int dir)> cb) { m_onEdgePage = std::move(cb); }

    void onPageSwitched(std::function<void()> cb) { m_onPageSwitched = std::move(cb); }

    void render(nxui::Renderer& ren) override;

protected:
    void onUpdate(float dt) override;
    void onRender(nxui::Renderer& ren) override;

private:
    void layoutPage();
    void layoutLine();
    void positionPage(int page, float dx);
    nxui::Rect cellsRect(int globalIndex, int columns, int rows, const GlossyIcon* icon) const;
    void renderPageAt(nxui::Renderer& ren, int page, float dx);
    void renderDynamicLine(nxui::Renderer& ren);
    void renderLayoutMorph(nxui::Renderer& ren);
    float rowAmount() const; // 0 the grid, 1 the row, between them on the way
    struct ShellNow { RowShape shape; float amount; int color = kShellOwnColor; };
    RowTile rowTileOf(const GlossyIcon& icon) const;
    ShellNow shellNow(const GlossyIcon& icon) const;
    void renderGridIcon(nxui::Renderer& ren, GlossyIcon& icon);
    bool onShelves() const { return m_gridShell == RowShape::Mixed; }
    bool emptyUnseen(const GlossyIcon& icon) const;
    void renderShelves(nxui::Renderer& ren, int page, float dx, float opacity) const;
    float cartridgeTurn(int index) const;
    nxui::Rect gridSlotRect(int globalIndex) const;
    nxui::Rect morphBlend(int globalIndex, const nxui::Rect& gridRect) const;
    void bindEdgeActions(int start, int end);
    void bindGridNavigation(int start, int end);
    nxui::Rect dynamicIconRect(int index, float* outScale = nullptr,
                               float* outOpacity = nullptr,
                               float* outDistance = nullptr) const;
    float pageStride() const;
    float lineItemSpacing() const;
    // Signed screen X offset from carousel center for scroll distance d
    // (poster mode uses a tapered pitch: open at focus, tighter outward).
    float lineCarouselOffsetX(float d) const;

    // Carousel render scratch. Reused across frames so drawing the line does
    // not allocate every frame, and each survivor keeps the rect that was
    // already computed for it instead of recomputing an identical one.
    struct RenderCandidate {
        int index;
        float absD;
        float d;
        float s;
        float a;
        nxui::Rect rect;
    };
    mutable std::vector<RenderCandidate> m_lineRenderScratch;

    // Inputs the carousel layout was last computed against. Used to skip the
    // full-library rect rebuild while the line is at rest.
    int m_lineLayoutCacheCount = -1;
    float m_lineLayoutCacheOffset = 0.f;
    nxui::Rect m_lineLayoutCacheRect{};

    std::vector<std::shared_ptr<GlossyIcon>> m_allIcons;
    nxui::FocusManager m_focus;

    AppLayoutMode m_layoutMode = AppLayoutMode::Grid;
    nxui::AnimatedFloat m_lineScrollOffset{0.f};
    bool m_loops = false;
    bool rowCloses() const;             // endless, with games enough to show it
    float rowOffsetTo(int index) const; // from the middle, in games
    bool m_lineDragActive = false;
    float m_lineDragStartOffset = 0.f;
    // 0 = grid geometry (usual), 1 = carousel geometry (single row)
    nxui::AnimatedFloat m_layoutMorph{0.f};
    bool m_layoutMorphing = false;
    int  m_layoutMorphPage = 0;
    static constexpr float kLayoutMorphDuration = 0.40f;
    nxui::Widget* m_lineUpTarget = nullptr;
    nxui::Widget* m_lineDownTarget = nullptr;
    RowShape m_rowShape = RowShape::Square;
    std::array<int, kRowShapes> m_shellColors = [] {
        std::array<int, kRowShapes> own;
        own.fill(kShellOwnColor);
        return own;
    }();
    RowShape m_gridShell = RowShape::Square;
    bool m_inCase = false;
    nxui::Color m_shelfColor{0.17f, 0.42f, 0.40f, 1.f};
    nxui::AnimatedFloat m_shelvesIn{1.f};
    bool m_lineVerticallyCentered = false;
    bool m_lineAllRise = false;
    std::vector<nxui::Widget*> m_gridLeftTargets;
    std::vector<nxui::Widget*> m_gridRightTargets;

    int m_cols = 5, m_rows = 3;
    int m_page = 0, m_totalPages = 1;
    float m_cellW = 200, m_cellH = 200;
    float m_padX  = 20,  m_padY  = 20;
    float m_originX = 0, m_originY = 0;
    static constexpr float kLineScrollDuration = 0.34f;

    // Slide is what the grid starts with: a build path that forgets to apply
    // the user's Page Transition setting should fall back to the usual slide,
    // never to the teleport cascade.
    int   m_pageTransition = 0;
    bool  m_edgePaging      = false;
    bool  m_sliding         = false;
    int   m_slidePrevPage   = 0;
    int   m_slideDir        = 1;
    float m_slideT          = 0.f;
    float m_slideInDx       = 0.f;
    float m_slideOutDx      = 0.f;
    static constexpr float kSlideDuration = 0.34f;
    static constexpr float kSwapGlideDuration = 0.36f;

    nxui::AnimatedFloat m_edgeBump;
    bool  m_bumping = false;
    static constexpr float kEdgeBumpDistance = 26.f;

    std::function<void()> m_onPageSwitched;
    std::function<void(int)> m_onEdgePage;
};
