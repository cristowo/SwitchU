#pragma once

#include "core/AppLayoutMode.hpp"
#include "steamgriddb/SteamGridDbManager.hpp"

#include <nxui/Theme.hpp>
#include <nxui/core/Font.hpp>
#include <nxui/core/Input.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <nxui/core/Texture.hpp>
#include <nxui/widgets/GlassWidget.hpp>

#include <array>
#include <atomic>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// "Artwork": the images SteamGridDB has for a game, a folder or a photo widget,
// a page at a time, beside how the one on it will look.
class SteamGridDbPickerScreen final : public nxui::GlassWidget {
public:
    using BrowseResult = SteamGridDbManager::BrowseResult;
    using Candidate = SteamGridDbManager::Candidate;
    using GameMatch = SteamGridDbManager::GameMatch;
    using Kind = SteamGridDbManager::ArtworkKind;

    // What it is for.
    struct Look {
        bool removable = true;             // Y takes the chosen image away
        bool shells = false;               // a game: it can be seen in any of them,
        RowShape shell = RowShape::Square; // and this is its own
        // `color`: the main one of the image (switchu::coverColor).
        std::function<void(nxui::Renderer&, const nxui::Rect&, RowShape, const nxui::Texture*, int color, float time)> draw;
    };
    // What it needs from SteamGridDB. Without a game, the search again.
    struct Ask {
        Kind kind = Kind::None;
        long long gameId = 0;
        std::string gameName;
        std::string style;
        int page = 0;
        std::shared_ptr<SteamGridDbManager::BrowseJob> job;
    };

    SteamGridDbPickerScreen(nxui::GpuDevice& gpu, nxui::Renderer& renderer,
                            nxui::ThreadPool& threadPool);

    void setFont(nxui::Font* font) { m_font = font; }
    void setSmallFont(nxui::Font* font) { m_smallFont = font; }
    void setButtons(nxui::Font* font, std::string (*glyph)(nxui::Button)) { m_buttonFont = font; m_glyph = glyph; }
    void setTheme(const nxui::Theme* theme) { m_theme = theme; }
    // Logical canvas (1280×720 landscape, 720×1280 portrait).
    void setCanvasSize(float width, float height);

    void open(std::uint64_t titleId, const std::string& title, const std::string& query, Kind kind, Look look);
    void setResult(BrowseResult result);
    void setNote(const std::string& note) { m_note = note; }
    /// The title has another image now, or none, or another shell.
    void artChanged(std::optional<RowShape> shell = {});
    void hide();
    void wait();

    bool isActive() const { return m_active; }
    const std::string& query() const { return m_searchQuery; }
    std::uint64_t titleId() const { return m_result.titleId; }
    Kind artworkKind() const { return m_result.kind; }
    const std::string& title() const { return m_result.title; }

    void onClosed(std::function<void()> cb) { m_closedCb = std::move(cb); }
    void onSearch(std::function<void()> cb) { m_searchCb = std::move(cb); }
    void onBrowse(std::function<void(const Ask&)> cb) { m_browseCb = std::move(cb); }
    void onClear(std::function<void(Kind)> cb) { m_clearCb = std::move(cb); }
    // With the shell, when it is not the one the game has.
    void onApply(std::function<void(const BrowseResult&, const Candidate&, std::optional<RowShape>)> cb) {
        m_applyCb = std::move(cb);
    }
    void handleTouch(nxui::Input& input);

protected:
    void onUpdate(float dt) override;
    void onRender(nxui::Renderer& renderer) override;

private:
    struct DecodedImage {
        std::vector<std::uint8_t> rgba;
        int width = 0;
        int height = 0;
        int color = -1;
    };
    struct DecodeState {
        DecodedImage image;
        std::atomic<bool> cancelled{false};
        std::atomic<bool> done{false};
    };
    struct Slot {
        int index = -1; // of its image
        nxui::Texture texture;
        std::shared_ptr<DecodeState> state;
        int color = -1;
        bool ready = false;
        bool failed = false;
    };
    enum class Act { Image, Game, Kind, Style, Shell, Page, Use, Retry, Remove, Search, Back };
    struct Hit { nxui::Rect area; Act act; int value; };
    struct Frame {
        nxui::Rect panel, kinds, preview, styles, images, foot;
    };
    struct Cells { int columns, rows; float aspect; };

    static DecodedImage decode(const std::vector<std::uint8_t>& bytes, int maxW, int maxH);
    bool portrait() const { return m_canvasH > m_canvasW + 0.5f; }
    Frame frame() const;
    Cells cells() const;
    int perPage() const { const Cells c = cells(); return c.columns * c.rows; }
    int imageCount() const { return static_cast<int>(m_result.candidates.size()); }
    int visibleGames() const;
    bool hasMore() const;
    bool showsImages() const { return !m_loading && !m_pickingGame && imageCount() > 0; }
    std::vector<RowShape> shellChoices() const;
    std::optional<RowShape> newShell() const;
    std::string kindName(Kind kind) const;
    std::string styleName(const std::string& style) const;
    std::vector<std::string> styles() const; // "" first: all of them

    void dropSlots();
    void dropUnfinished(int from, int to);
    void fetchPictures();
    void askAhead();
    void load(float after);
    void ask(int page);
    void stopAsking();
    bool canRetry() const { return !m_loading && !m_pickingGame && imageCount() == 0 && !m_note.empty(); }
    void setKind(int index);
    void setStyle(const std::string& style);
    void stepKind(int delta);
    void stepShell(int delta);
    void turnPage(int delta);
    void loadMore();
    void select(int index);
    void moveSelection(int dx, int dy);
    void activateSelection();
    void use();
    void remove();
    void goBack();
    void act(const Hit& hit);

    float glyphText(nxui::Renderer& ren, const nxui::Rect& pill, nxui::Button button, const std::string& text,
                    const nxui::Color& color, float scale, bool draw);
    void drawPill(nxui::Renderer& ren, const nxui::Rect& pill, const std::string& text, bool on, bool focused, float scale);
    void drawKinds(nxui::Renderer& ren, const nxui::Rect& row);
    void drawStyles(nxui::Renderer& ren, const nxui::Rect& row);
    void drawPreview(nxui::Renderer& ren, const nxui::Rect& box);
    void drawImages(nxui::Renderer& ren, const nxui::Rect& area);
    void drawLoading(nxui::Renderer& ren, const nxui::Rect& area);
    std::string imagesLeft() const;
    void drawGames(nxui::Renderer& ren, const nxui::Rect& area);
    void drawFoot(nxui::Renderer& ren, const nxui::Rect& row);

    nxui::GpuDevice& m_gpu;
    nxui::Renderer& m_renderer;
    nxui::ThreadPool& m_threadPool;
    nxui::Font* m_font = nullptr;
    nxui::Font* m_smallFont = nullptr;
    nxui::Font* m_buttonFont = nullptr;
    std::string (*m_glyph)(nxui::Button) = nullptr;
    const nxui::Theme* m_theme = nullptr;

    BrowseResult m_result; // what is on show; its gameId is 0 in the list of games
    Look m_look;
    std::string m_searchQuery;
    std::vector<GameMatch> m_gameMatches;
    std::array<long long, 6> m_chosen{}; // SteamGridDbManager::chosenId, as kKinds
    // Image i goes in slot i % kSlots: this page and the ones beside it stay.
    // The page on show loads, all of it at once, and then the next one.
    static constexpr int kSlots = 30;
    std::array<Slot, kSlots> m_slots;
    std::future<void> m_fetch; // one page at a time
    std::vector<Hit> m_hits; // what a tap does, as last drawn
    int m_selected = 0;
    int m_styleHover = 0;
    RowShape m_shell = RowShape::Square; // of the preview; Square: none
    bool m_inStyles = false;
    bool m_active = false;
    bool m_loading = false;
    bool m_loadingMore = false; // the player waits for more images,
    bool m_askedMore = false;   // which are on their way (or ahead of time)
    bool m_aheadFailed = false;
    bool m_pickingGame = false;
    bool m_changed = false; // something was chosen: B leaves
    float m_askIn = -1.f;   // seconds until it asks (L and R pressed in a row)
    float m_time = 0.f;
    float m_loadingSince = 0.f; // of m_time
    std::shared_ptr<SteamGridDbManager::BrowseJob> m_job; // the last one asked for
    std::string m_note;     // what went wrong last
    std::function<void()> m_closedCb;
    std::function<void()> m_searchCb;
    std::function<void(const Ask&)> m_browseCb;
    std::function<void(Kind)> m_clearCb;
    std::function<void(const BrowseResult&, const Candidate&, std::optional<RowShape>)> m_applyCb;
    float m_canvasW = 1280.f;
    float m_canvasH = 720.f;
};
