#pragma once
#include <nxui/core/Types.hpp>
#include "Texture.hpp"
#include <SDL2/SDL_ttf.h>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <list>
#include <vector>

namespace nxui {

class Renderer;
class GpuDevice;

class Font {
public:
    Font() = default;
    ~Font();

    Font(const Font&) = delete;
    Font& operator=(const Font&) = delete;

    bool load(GpuDevice& gpu, Renderer& ren,
              const std::string& path, int ptSize);
    // Take a font opened elsewhere (on a worker, its glyphs already drawn once:
    // the first drawing of each is the slow part). Owned from here on.
    bool adopt(GpuDevice& gpu, Renderer& ren, TTF_Font* opened, int ptSize);

    // Open a TTF/OTF already mapped in memory (e.g. pl shared font). The buffer
    // must outlive this Font (Nintendo sharedmem does).
    bool loadFromMemory(GpuDevice& gpu, Renderer& ren,
                        const void* data, std::size_t size, int ptSize);

    // Extra faces consulted when the primary font lacks a glyph (CJK).
    bool addFallbackFromMemory(const void* data, std::size_t size);
    void clearFallbacks();

    // Render a string to a texture (cached) and draw it
    void draw(Renderer& ren, const std::string& text,
              const Vec2& pos, const Color& color, float scale = 1.f);

    // Measure text dimensions
    Vec2 measure(const std::string& text) const;

    // Clear all cached glyph textures (call before GPU descriptor reset)
    void clearCache();

    bool maintenanceRequested() const { return m_maintenanceRequested; }
    std::size_t cacheBytes() const { return m_cacheBytes; }
    std::size_t cacheEntryCount() const { return m_lruList.size(); }
    void trimCache(std::size_t maxEntries = 72,
                   std::size_t maxBytes = 2u * 1024u * 1024u);
    // Once a frame: a full cache lets go of a couple of strings not drawn for a
    // while, instead of dozens on the one frame that finds it full.
    void ageCache();

    int ptSize() const { return m_ptSize; }
    std::uint64_t revision() const { return m_revision; }
    bool valid() const { return m_font != nullptr; }

private:
    Texture* getOrRender(GpuDevice& gpu, Renderer& ren, const std::string& text);
public:
    // New strings rendered so far, and the time they took (startup profiling).
    static inline unsigned s_renderCount = 0;
    static inline std::uint64_t s_renderMicros = 0;
    static inline std::uint64_t s_ttfMicros = 0; // the SDL_ttf part of it
    // New strings any font may still raster this frame; -1 = no limit. A
    // string over budget is skipped (drawn on a later frame), not queued.
    static inline int s_newTextBudget = -1;
    // New strings rendered while this is on are kept (to learn which letters
    // a start needs).
    void setRecordRendered(bool on) { m_record = on; }
    std::string takeRecorded() { m_record = false; return std::move(m_recorded); }
    // Draw one character once: it is cached before a label needs it.
    void warmGlyph(std::uint32_t codepoint);
private:
    bool m_record = false;
    std::string m_recorded;
    SDL_Surface* renderTextSurface(const std::string& text) const;
    TTF_Font* fontForCodepoint(std::uint32_t cp) const;
    bool primaryCovers(const std::string& text) const;
    void closePrimary();

    TTF_Font* m_font = nullptr;
    std::vector<TTF_Font*> m_fallbacks;
    int       m_ptSize = 0;
    GpuDevice* m_gpu = nullptr;
    Renderer*  m_ren = nullptr;
    std::uint64_t m_revision = 0;

    static constexpr std::size_t kMaxCacheEntries = 144;
    static constexpr std::size_t kMaxCacheBytes = 4u * 1024u * 1024u;
    static constexpr std::size_t kSoftCacheEntries = 100;
    static constexpr std::size_t kSoftCacheBytes = 3u * 1024u * 1024u;
    static constexpr std::size_t kGpuHeadroom = 768u * 1024u;

    struct CacheEntry {
        std::string key;
        Texture     tex;
        int         w = 0, h = 0;
        std::uint32_t lastTick = 0;
    };
    void evictOldest();
    std::uint32_t m_tick = 0;
    // Sizes asked for and not drawn yet: FreeType lays the string out each time,
    // and lists ask for every row on every frame.
    mutable std::unordered_map<std::string, Vec2> m_sizes;
    Vec2 measureUncached(const std::string& text) const;
    using LruList = std::list<CacheEntry>;
    using LruMap  = std::unordered_map<std::string, LruList::iterator>;

    LruList m_lruList;
    LruMap  m_lruMap;
    std::size_t m_cacheBytes = 0;
    bool m_maintenanceRequested = false;
};

} // namespace nxui
