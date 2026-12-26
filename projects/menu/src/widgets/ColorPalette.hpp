#pragma once

#include <nxui/Theme.hpp>
#include <nxui/core/Animation.hpp>
#include <nxui/core/Font.hpp>
#include <nxui/core/Input.hpp>
#include <nxui/core/Types.hpp>

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace nxui { class Renderer; }

// The one window where a colour is chosen, whatever it is for: the thing itself
// at its side, the choices that are no colour, the colours with a name in two
// lines, the player's own and, for any other, three bars. Not a widget: the
// screen it is over gives it the buttons and draws it.
//
// With a Look it is R's window on HOME: its shapes go first, what the D-pad is on
// is what it has, A keeps it all and closes, and the bars come up with +.
class ColorPalette {
public:
    // A colour is a folder's (FolderPalette.hpp) or, below 0, one of the caller's.
    using Choices = std::vector<std::pair<int, std::string>>;

    struct Look {
        std::string name; // of the shapes: "Shape", "Style"
        Choices shapes;   // none, only the colour
        std::vector<Choices> versions; // of some shapes, any of them in its place there: seen over them while it has one
        int shape = 0;    // now
        std::function<void(nxui::Renderer&, const nxui::Rect&, int shape, int color, float opacity)> draw;
        std::function<bool(int shape)> colored; // whether that one has a colour to choose; none, they all do
        // Its buttons, beside the title: another picture for it (Y), and that look for
        // every other one (-). None, there is no such button.
        std::function<void(int shape, int color)> changeArt, applyAll;
        const char* applyAllKey = "palette.apply_all"; // its text
        std::vector<int> logoShapes; // those whose picture is their logo
    };
    struct Request {
        std::string title;
        Choices first;     // what it can be besides a colour
        int value = 0;     // now
        std::function<void(int)> set; // at each change: it is seen as it is chosen
        std::function<void(nxui::Renderer&, const nxui::Rect&, const nxui::Theme&, float opacity)> preview;
        std::function<nxui::Color(int)> colorOf; // what one of `first` looks like now; none, only its name
        std::optional<Look> look;
    };
    struct Style {
        nxui::Font* font = nullptr;
        nxui::Font* small = nullptr;
        nxui::Font* icons = nullptr;
        const nxui::Theme* theme = nullptr;
    };
    enum class Did { Nothing, Moved, Slid, Changed, Closed, Art, All };

    // `room`: the area it can take, and stays in the middle of.
    void open(Request request, const nxui::Rect& room);
    void close(bool animated = true);
    bool isOpen() const { return m_open; }
    float reveal() const { return m_reveal.value(); }
    bool visible() const { return m_open || reveal() > 0.01f; }

    Did step(int columns, int rows);
    Did press();   // A: chooses it; on the chosen one, closes
    Did remove();  // X: takes a colour of the player's out
    Did touch(nxui::Input& input);
    // Those two, of a Look: + shows the bars; B, false when it is to close.
    bool openBars();
    bool back();
    int shape() const { return m_request.look ? m_request.look->shape : 0; }
    int value() const { return m_request.value; }
    bool onSlider() const;
    bool onMine() const;
    std::string artName() const; // of that button
    bool canChangeArt() const { return m_open && m_request.look && m_request.look->changeArt && !m_bars; }
    bool canApplyAll() const { return m_open && m_request.look && m_request.look->applyAll && !m_bars; }
    const Request& request() const { return m_request; }
    bool canOpenBars() const { return m_open && m_request.look && !m_bars && colored(); }
    std::string describe() const; // where the D-pad is

    void update(float dt) {
        m_reveal.update(dt);
        m_rest += dt;
    }
    void render(nxui::Renderer& ren, const nxui::Rect& room, const Style& style, float opacity);
    nxui::Rect focusRect() const;

    // Those with a name, after `first`: ten and, under the first seven, a vivid
    // one of each.
    static constexpr int kBaseColors = 10, kVividColors = 7;
    static Choices withNamed(Choices first);
    static std::string nameOf(const Choices& first, int value);
    static void drawSwatch(nxui::Renderer& ren, const nxui::Rect& rect, const nxui::Color& color, bool chosen,
                           const nxui::Theme* theme, float opacity);

    // The player's own, the same ones everywhere.
    static constexpr std::size_t kMaxMine = 10;
    static inline std::vector<int> s_mine;
    static inline std::function<void()> s_mineChanged; // to save them

private:
    enum class Kind { Art, All, Version, Shape, First, Named, Mine, Add, Bar };
    struct Cell {
        Kind kind;
        int line;
        int value;       // the colour; of a bar, a shape or a version, which one
        nxui::Rect rect; // of what is drawn
    };
    void layout(const nxui::Rect& room);
    void choose(int value);
    void slideTo(int bar, float value);
    void focusOn(int value);
    void focusShape();
    void land(); // of a Look: it has what the D-pad came to
    void closeBars();
    bool colored() const;
    int familyOf(int shape) const; // which of the versions it is among; -1, none
    std::string lookName() const;
    void readBars();
    bool canAdd() const;
    const Cell* focused() const;

    Request m_request;
    bool m_open = false;
    nxui::AnimatedFloat m_reveal{0.f};
    std::array<float, 3> m_hsv{0.58f, 0.65f, 0.75f}; // a colour alone forgets the hue when it is a grey
    nxui::Rect m_room{}, m_card{}, m_preview{}, m_right{}, m_mineLabel{}, m_remove{};
    std::vector<Cell> m_cells;
    std::size_t m_at = 0;
    float m_column = 0.f; // the x the D-pad goes up and down by
    int m_dragging = -1;  // the bar under the finger
    bool m_touchSeen = false;
    // Of a Look.
    bool m_bars = false;
    std::vector<int> m_versions; // the last one it had of each; -1, none yet
    int m_before = 0;            // the colour, as the bars came up
    int m_loose = -1;            // the one it came with, when it is on no list
    std::optional<int> m_upFrom; // the colour the D-pad began to go up from
    float m_rest = 0.f;          // since its last step: one it stops at is chosen
    nxui::Rect m_title{}, m_topLabel{}, m_colorLabel{};
};
