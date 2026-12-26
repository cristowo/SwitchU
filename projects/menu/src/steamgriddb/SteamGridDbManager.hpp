#pragma once

#include "BulkPlan.hpp"
#include "core/GridModel.hpp"

#include <atomic>
#include <cstdint>
#include <future>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

class SteamGridDbManager {
public:
    using ProgressCallback = std::function<void(const std::string&, float)>;
    using ArtworkKind = steamgriddb::ArtworkKind;
    using ScrapeKinds = steamgriddb::ScrapeKinds;

    struct Candidate {
        long long id = 0;
        std::string url;
        std::string thumbnailUrl;
        int width = 0;
        int height = 0;
    };

    struct GameMatch {
        long long id = 0;
        std::string name;
        float score = 0.f;
    };

    struct BrowseResult {
        bool success = false;
        std::uint64_t titleId = 0;
        std::string title;
        std::string query;
        ArtworkKind kind = ArtworkKind::None;
        long long gameId = 0;
        std::string gameName;
        float matchScore = 0.f;
        std::string error;
        // When non-empty and candidates empty, the picker should let the user
        // choose a SteamGridDB game before loading artwork.
        std::vector<GameMatch> gameMatches;
        // Best first. SteamGridDB gives 50 at a time: this is its page `page`,
        // of `total` images in this style ("": all of them).
        std::vector<Candidate> candidates;
        std::string style;
        int page = 0;
        int total = 0;
    };

    /// A browse under way, shared with the screen that waits for it.
    struct BrowseJob {
        std::atomic<bool> gameFound{false}; // now it asks for its images
        std::atomic<bool> cancelled{false};
    };

    struct ApplyResult {
        bool success = false;
        bool cancelled = false;
        std::uint64_t titleId = 0;
        ArtworkKind kind = ArtworkKind::None;
        std::string message;
    };

    // completed = matched (something new) + failed (nothing found) + the ones
    // that had it already.
    struct Status {
        bool running = false;
        bool finished = false;
        bool cancelled = false;
        int completed = 0;
        int total = 0;
        int matched = 0;
        int failed = 0;
        std::string currentTitle;
        std::string error; // why it stopped before the end
        std::uint64_t lastCompletedTitleId = 0;
        float progress01 = 0.f;
        std::uint64_t revision = 0;
    };

    /// Per-title hero crop for one orientation (HOME landscape vs Flip-Grip).
    struct HeroPresentation {
        bool fill = true; // true = cover, false = contain / letterbox
        float focusX = 0.5f;
        float focusY = 0.5f;
        /// Zoom remembered per crop mode (1 = normal, up to ~2.5).
        float zoomFill = 1.f;
        float zoomFit = 1.f;

        float activeZoom() const { return fill ? zoomFill : zoomFit; }
        void setActiveZoom(float z) {
            if (z < 1.f) z = 1.f;
            if (z > 2.5f) z = 2.5f;
            if (fill) zoomFill = z;
            else zoomFit = z;
        }
    };

    SteamGridDbManager() = default;
    ~SteamGridDbManager();

    /// Covers for many games: each matched by name, the first image of each
    /// kind. Files already there are never deleted or replaced.
    bool start(const std::string& apiKey, std::vector<AppEntry> apps, ScrapeKinds kinds);
    /// The games whose art the last run changed (once).
    std::vector<std::uint64_t> takeChanged();
    void wait();
    void cancelAndWait();
    /// Non-blocking: scrape loop stops between titles. Prefer this from UI.
    void requestCancel();
    Status status() const;
    bool running() const { return m_running.load(); }

    static BrowseResult browse(const std::string& apiKey, std::uint64_t titleId,
                               const std::string& title, const std::string& query,
                               ArtworkKind kind, BrowseJob& job);
    /// Load artwork candidates for an already-chosen SteamGridDB game id.
    static BrowseResult browseGame(const std::string& apiKey, std::uint64_t titleId,
                                   const std::string& title, const std::string& query,
                                   ArtworkKind kind, long long gameId,
                                   const std::string& gameName, BrowseJob& job,
                                   const std::string& style = {}, int page = 0);
    /// What SteamGridDB can filter that kind by, as its API names them.
    static std::vector<std::string> stylesOf(ArtworkKind kind);
    static constexpr int kPageOfImages = 50;
    /// The image chosen for a title: its id there, 0 without one, -1 when it
    /// has one of an unknown id.
    static long long chosenId(std::uint64_t titleId, ArtworkKind kind);
    /// Optional abort poll (e.g. progress-dialog Cancel) stops the download
    /// between curl progress ticks; prepare/decode also checks between steps.
    using AbortCheck = std::function<bool()>;
    static ApplyResult applyCandidate(const BrowseResult& browse,
                                      const Candidate& candidate,
                                      const ProgressCallback& onProgress = {},
                                      const AbortCheck& shouldAbort = {});
    /// Clear cached art. Pass ArtworkKind::None to clear all kinds.
    static bool clearArtwork(std::uint64_t titleId, ArtworkKind kind);
    /// Delete *.rgba-cache / *.fit*.rgba-cache under kCacheRoot (art files kept).
    static int clearDecodeCaches();
    /// Delete title folders whose id is not in keepTitleIds.
    static int clearUnusedArtwork(const std::vector<std::uint64_t>& keepTitleIds);
    /// Delete every title folder under kCacheRoot; whose they were.
    static std::vector<std::uint64_t> clearAllArtwork();
    static bool hasIcon(std::uint64_t titleId);
    static bool hasPoster(std::uint64_t titleId);
    static bool hasFittedPoster(std::uint64_t titleId); // at the row's size, quick to read
    // Fill the hasPoster() answer cache for these titles (call off the UI thread).
    static void warmPosterPresence(const std::vector<std::uint64_t>& titleIds);
    static bool hasGridWide(std::uint64_t titleId);
    static bool hasGridSquare(std::uint64_t titleId);

    /// Per-title SteamGridDB search string shared across artwork kinds.
    static std::string savedSearchQuery(std::uint64_t titleId);
    static void saveSearchQuery(std::uint64_t titleId, const std::string& query);

    /// Hero crop/pan for landscape (false) or portrait Flip-Grip (true).
    static HeroPresentation heroPresentation(std::uint64_t titleId, bool portrait);
    static void saveHeroPresentation(std::uint64_t titleId, bool portrait,
                                     const HeroPresentation& presentation);
    static bool hasHeroPresentation(std::uint64_t titleId);
    static void clearHeroPresentation(std::uint64_t titleId);
    /// Drop hero *.rgba-cache sidecars for this title (source hero.img kept).
    static int clearHeroDecodeCaches(std::uint64_t titleId);

    static constexpr const char* kCacheRoot = "sdmc:/config/SwitchU/steamgriddb";
    static std::string heroPath(std::uint64_t titleId);
    static std::string logoPath(std::uint64_t titleId);
    static std::string iconPath(std::uint64_t titleId);
    static std::string posterPath(std::uint64_t titleId);
    static std::string gridWidePath(std::uint64_t titleId);
    static std::string gridSquarePath(std::uint64_t titleId);
    static bool hasArtwork(std::uint64_t titleId);
    /// The cover a game's tile shows when it has several for one shape:
    /// GridWide or Hero (with the logo) on wide tiles; GridSquare, Icon or None
    /// (its own icon) on square ones. Without a choice, the first it has.
    static ArtworkKind wideFace(std::uint64_t titleId);
    static ArtworkKind squareFace(std::uint64_t titleId);
    static void setWideFace(std::uint64_t titleId, ArtworkKind kind);
    static void setSquareFace(std::uint64_t titleId, ArtworkKind kind);
    /// The file of squareFace(); empty for the game's own icon.
    static std::string squareFacePath(std::uint64_t titleId);
    /// Whether HOME's background becomes this title's hero when it is focused.
    static bool changesBackground(std::uint64_t titleId);
    static bool backgroundAllowed(std::uint64_t titleId);
    static void setBackgroundAllowed(std::uint64_t titleId, bool allowed);
    // Cached (see hasPoster): whether hero.img / logo.img exist on SD.
    static bool hasHeroFile(std::uint64_t titleId);
    static bool hasLogoFile(std::uint64_t titleId);

private:
    void scrape(std::string apiKey, std::vector<AppEntry> apps, ScrapeKinds kinds);
    /// One game of scrape(). Throws when the network or the SD fails.
    enum class Outcome { Had, Changed, NotFound };
    Outcome scrapeTitle(const std::string& apiKey, const AppEntry& app, const ScrapeKinds& kinds);
    void updateStatus(const std::function<void(Status&)>& change);

    mutable std::mutex m_mutex;
    Status m_status;
    std::vector<std::uint64_t> m_changed;
    std::atomic<bool> m_running{false};
    std::atomic<bool> m_cancelRequested{false};
    std::future<void> m_task;
};
