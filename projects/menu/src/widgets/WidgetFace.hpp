#pragma once
// How each HOME widget looks. One function draws them all from plain data, so
// the tile on HOME and the preview in the widget screen can never differ.

#include "core/WidgetStore.hpp"

#include <nxui/core/Silhouette.hpp>
#include <nxui/core/Texture.hpp>
#include <nxui/core/Types.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <string>
#include <vector>

namespace nxui { class Font; class Renderer; }

namespace switchu::widgets {

enum class BatteryDevice : std::uint8_t { JoyLeft, JoyRight, Pro };
struct ControllerBattery {
    int percent = 0;
    bool charging = false;
    std::string label;
    BatteryDevice kind = BatteryDevice::Pro;
    nxui::Color tint{1.f, 1.f, 1.f, 1.f};
    bool hasColor = false;
};

/// What every widget shows of the console right now. The menu owns the one
/// there is and keeps it up to date; nothing here is read from the SD, the
/// network or a service while drawing. Textures are not owned.
struct FaceLive {
    nxui::Font* font = nullptr;   // 24 px
    nxui::Font* big = nullptr;    // 96 px, for the large figures; may be null
    nxui::Font* icons = nullptr;  // Material Icons, 24 px
    std::tm now{};
    float minuteAge = 60.f;       // seconds since the minute changed (flip clock)
    float time = 0.f;             // runs while HOME moves; stopped, all is still
    std::vector<int> dates;       // the countdowns' days, for the calendar

    // The last game, and the three before it.
    std::string gameTitle, gameTime;
    nxui::Texture* gameHero = nullptr;
    nxui::Texture* gameLogo = nullptr;
    nxui::Texture* gameIcon = nullptr;
    struct Past { std::string title; nxui::Texture* icon = nullptr; };
    std::vector<Past> past;

    // Music
    std::string songHeader, songTitle, songArtist, songTime, nextSong;
    float songProgress = -1.f;    // below 0: unknown
    bool songPlaying = false, hasSong = false;
    nxui::Texture* songCover = nullptr;
    const float* bars = nullptr;
    int barCount = 0;
    float discAngle = 0.f;        // radians
    float arm = 0.f;              // 0 lifted and away, 1 on the record
    nxui::Color discOne{0.75f, 0.35f, 0.30f, 1.f}, discTwo{0.25f, 0.40f, 0.65f, 1.f};

    // Your playlists, one at a time
    std::string listHeader, listName, listDetail;
    nxui::Texture* listCover = nullptr;
    nxui::Color listOne = discOne, listTwo = discTwo; // its record's

    // Console
    int batteryPercent = 0;
    bool batteryCharging = false;
    std::vector<ControllerBattery> controllers;
    nxui::Color railLeft{0.043f, 0.725f, 0.902f, 1.f}, railRight{0.902f, 0.f, 0.071f, 1.f};
    nxui::Texture* consoleTex = nullptr;
    nxui::Texture* joyLeftTex = nullptr;
    nxui::Texture* joyRightTex = nullptr;
    nxui::Texture* proTex = nullptr;
    std::uint64_t sdFree = 0, sdTotal = 0, systemFree = 0, systemTotal = 0; // total 0: not known yet

    // Profile
    std::string userName;
    nxui::Texture* userPicture = nullptr;
    int level = 0, points = 0;    // level 0: still counting
    std::array<int, 3> medals{};  // bronze, silver, gold
    std::string nextMedal;
    float nextMedalProgress = 0.f;

    float rollAge = 10.f;         // seconds since the die was thrown
    bool music3d = false;         // its machines, in space
};

/// One widget: what it was set to, and its own picture.
struct WidgetFace {
    WidgetType type = WidgetType::Clock;
    int style = 0;
    int columns = 1, rows = 1;
    std::string text;
    int date = 0;
    bool pinned = false;          // an ImagePin that is a playlist
    std::string caption;          // that playlist's name
    std::string header;           // where it comes from
    std::string detail;           // and its second line
    bool dimmed = false;          // gone from the account
    bool playing = false;         // a playlist: it is what plays
    float recordOut = 0.f;        // 0-1: so its record is out of the sleeve,
    float recordAngle = 0.7f;     // and turned (radians)
    nxui::Color discOne = FaceLive{}.discOne, discTwo = FaceLive{}.discTwo; // in its picture's colours
    nxui::Texture* picture = nullptr;
    bool loading = false;         // it has a picture, on its way
    bool fill = false;
    float zoom = 1.f, focusX = 0.5f, focusY = 0.5f;
    nxui::Texture* logo = nullptr; // a pin's outline (PinArt)
    nxui::Color border{0.f, 0.f, 0.f, 0.f}; // a pin's, and a photo's frame
    nxui::Vec2 lean{};            // how what it shows in space is turned (nxui::Tilt)
    float halo = 0.f;             // 0-1: the light around a pin that is chosen
    nxui::Color accent = nxui::Color::white();
    bool light = false;           // the theme's mode
    bool poster = false;          // one row: the frame is a tall cover

    /// A photo in its frame, in space: no card behind it.
    bool framed() const { return type == WidgetType::ImagePin && !pinned && style == 1; }
};

/// How thick that frame is, of its shorter side.
inline constexpr float kFrameDepth = 0.075f;

/// How far a pin on show swings to its sides, at that time.
inline float pinSwing(float time) { return 0.32f * std::sin(time * 1.4f); }

/// The machine a music widget or a playlist is, in space (FaceLive::music3d).
enum class Solid : std::uint8_t { None, Turntable, Sleeve, Cassette };
Solid solidOf(const WidgetFace& face, const FaceLive& live);

/// One cell of it is the machine alone, as large as the tile: no card.
inline bool isBare(const WidgetFace& face, const FaceLive& live) {
    return face.framed() || (face.columns == 1 && face.rows == 1 && solidOf(face, live) != Solid::None);
}

/// The lean with which one is turned as the games at its side of the row are
/// (`turn`: theirs, up to kCartridgeTurn); it rests half turned, they do not.
float leanAside(const WidgetFace& face, const FaceLive& live, float turn);

/// What such a machine covers on the screen, leaned like that on its tile.
nxui::Silhouette solidOutline(const WidgetFace& face, const FaceLive& live, nxui::Vec2 lean,
                              const nxui::Rect& card);

/// `card` is the widget's own rectangle; every measure follows its size.
void drawWidgetFace(nxui::Renderer& ren, const WidgetFace& face, const FaceLive& live,
                    const nxui::Rect& card, float radius, float opacity);

/// A turntable on a table, seen in space: the music menu's. Of `live` it reads
/// the song's cover and progress, the record's angle and the arm. `lean` is how
/// the right stick turns it; `load` shows its next song coming (0-1), at `loadAngle`.
void drawTurntable3d(nxui::Renderer& ren, const WidgetFace& face, const FaceLive& live, nxui::Vec2 centre,
                     float side, nxui::Vec2 lean, float load, float loadAngle, float opacity);
/// What a sleeve holds: its picture and its record, in two colours.
struct SleeveArt {
    const nxui::Texture* cover = nullptr;
    nxui::Color one, two;
    float angle = 0.f;
    float out = 0.44f;            // how far out the record is, of the side
    bool dimmed = false;
};
/// A sleeve in space, its record coming out: the lock screen's. Its middle is
/// that of the two.
void drawSleeve3d(nxui::Renderer& ren, const WidgetFace& face, const FaceLive& live, const SleeveArt& sleeve,
                  nxui::Vec2 centre, float side, nxui::Vec2 lean, float load, float loadAngle, float opacity);
/// The machine of `face.style` (never a cover) in the middle of the lock
/// screen, `width` wide: in space or, without FaceLive::music3d, flat.
void drawMusicMachine(nxui::Renderer& ren, const WidgetFace& face, const FaceLive& live, nxui::Vec2 centre,
                      float width, nxui::Vec2 lean, float load, float loadAngle, float opacity);
/// That lean one frame later, after the stick.
nxui::Vec2 turntableLean(nxui::Vec2 lean, float stickX, float stickY, float dt);

/// The controls of the 4x2 music widget: -1 previous, 1 next, 0 none there.
int musicControlAt(const nxui::Rect& card, nxui::Vec2 point);

/// The day's name and "25 December", from the translations.
std::string weekdayName(int weekday);
std::string dayAndMonth(int month, int day, int year = 0); // 0: without the year

} // namespace switchu::widgets
