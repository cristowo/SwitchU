#pragma once
// Choose a picture for a side panel button from the icon packs on the SD
// (icons/ and each pack folder in it). Listed and decoded on a worker; only
// the uploads happen on the UI thread, a few a frame.

#include <nxui/Theme.hpp>
#include <nxui/core/Animation.hpp>
#include <nxui/core/Font.hpp>
#include <nxui/core/Input.hpp>
#include <nxui/core/Texture.hpp>
#include <nxui/widgets/GlassWidget.hpp>

#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <string>
#include <vector>

namespace nxui { class GpuDevice; class Renderer; }

class IconPickerScreen final : public nxui::GlassWidget {
public:
    using VoidCb = std::function<void()>;

    IconPickerScreen();
    void setFont(nxui::Font* font) { m_font = font; }
    void setSmallFont(nxui::Font* font) { m_smallFont = font; }
    void setTheme(const nxui::Theme* theme) { m_theme = theme; }
    void setGpu(nxui::GpuDevice* gpu, nxui::Renderer* ren) { m_gpu = gpu; m_ren = ren; }
    void setCanvasSize(float width, float height);
    void onPicked(std::function<void(const std::string&)> cb) { m_pickedCb = std::move(cb); }
    void onClosed(VoidCb cb) { m_closedCb = std::move(cb); }
    void onNavigateSfx(VoidCb cb) { m_navSfxCb = std::move(cb); }
    void onCloseSfx(VoidCb cb) { m_closeSfxCb = std::move(cb); }

    // iconsDir: the SD's icons folder (or one pack's). current: the picture in use, if any.
    void show(std::string title, const std::string& iconsDir, const std::string& current);
    // A given list instead: picking one reports its key. A choice whose
    // picture is missing still shows, as an empty tile.
    // section: choices of one start their own row, under its title.
    struct Choice { std::string path, label, key, section; };
    void showChoices(std::string title, std::vector<Choice> choices, const std::string& currentKey);
    void hide();
    bool isActive() const { return m_active || m_animatingOut; }
    bool isOpen() const { return m_active && !m_animatingOut; }
    void handleTouch(nxui::Input& input);

    void update(float dt) override;
    void render(nxui::Renderer& ren) override;

private:
    struct Entry {
        std::string path, label, key; // key: showChoices' (what pick reports)
        std::string section;
        int w = 0, h = 0;
        bool adaptive = false; // a one-colour glyph: drawn in the text colour
        std::vector<std::uint8_t> rgba;
        std::unique_ptr<nxui::Texture> tex;
    };
    void open(std::string title, std::string current,
              std::function<std::vector<Entry>()> list);
    static const std::string& value(const Entry& e) { return e.key.empty() ? e.path : e.key; }
    void select(int index);
    void pick();
    nxui::Rect panelRect() const;
    nxui::Rect gridRect() const;
    int columns() const;
    nxui::Rect tileRect(int index) const;
    // Where a tile sits: its row (counting every section's), column, and top
    // in the scrolled list. ponytail: walks the list, fine for a few dozen.
    struct Cell { int row = 0, col = 0; float y = 0.f; bool sectionRow = false; };
    Cell cell(int index) const;
    void moveVertical(int dir);

    nxui::Font* m_font = nullptr;
    nxui::Font* m_smallFont = nullptr;
    const nxui::Theme* m_theme = nullptr;
    nxui::GpuDevice* m_gpu = nullptr;
    nxui::Renderer* m_ren = nullptr;
    std::function<void(const std::string&)> m_pickedCb;
    VoidCb m_closedCb, m_navSfxCb, m_closeSfxCb;
    std::future<std::vector<Entry>> m_job;
    std::vector<Entry> m_entries;
    std::string m_title, m_current;
    float maxScroll() const;
    int m_sel = 0;
    float m_scroll = 0.f;
    bool m_followSel = true;   // the pad moved the selection: keep it in view
    bool m_touchSeen = false;  // the press began with the picker up
    bool m_dragging = false;   // the finger is scrolling, not choosing
    float m_dragFrom = 0.f;    // scroll when the finger went down
    bool m_loaded = false;
    bool m_active = false;
    bool m_animatingOut = false;
    nxui::AnimatedFloat m_alpha;
    float m_canvasW = 1280.f;
    float m_canvasH = 720.f;
};
