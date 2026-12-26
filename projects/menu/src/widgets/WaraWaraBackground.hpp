#pragma once
#include <nxui/widgets/Background.hpp>
#include <nxui/core/GpuDevice.hpp>
#include <nxui/core/Renderer.hpp>
#include <nxui/core/Texture.hpp>
#include <nxui/core/Types.hpp>
#include <vector>


class WaraWaraBackground : public nxui::Background {
public:
    enum class Layout {
        Floating,
        Grid,
        // Falling streaks, slanted by the wind ("wobble", px/s to the right),
        // "size" their length and "speed" how fast; the bigger ones are
        // nearer: faster, wider, brighter. Where one lands on screen, a ring.
        Rain,
        // Snow seen from above, the camera looking down: a flake starts by
        // the lens, big and from any side, and falls away from it, smaller
        // and closer to the middle of the picture, until it settles there.
        // "size" its radius one unit away, "speed" how fast it falls away
        // (hundredths of a unit a second), "wobble" its sway.
        Snowfall,
    };

    enum class ShapeSet {
        Mixed,
        Circle,
        Triangle,
        Square,
        Diamond,
        Hexagon,
    };

    enum class Symmetry {
        None,
        MirrorHorizontal,
        MirrorVertical,
        Quad,
    };

    struct Config {
        Layout layout = Layout::Floating;
        ShapeSet shapeSet = ShapeSet::Mixed;
        Symmetry symmetry = Symmetry::None;
        int shapeCount = 30;
        int gridColumns = 14;
        int gridRows = 8;
        float spacingX = 88.f;
        float spacingY = 88.f;
        float sizeMin = 14.f;
        float sizeMax = 54.f;
        float speedMin = 6.f;
        float speedMax = 28.f;
        float wobble = 16.f;
        float opacity = 1.f;
        float rotationSpeed = 0.5f;
        bool fixedOrientation = false;
        float orientationDegrees = 0.f;
        float cornerRoundness = 0.f;
        float twinkle = 0.f;        // 0 = steady, 1 = fades out fully between flashes
        float twinkleSpeed = 0.25f; // flashes per second, varied per shape
        float glow = 0.f;           // halo strength, 0 = none
        float imageOpacity = 0.f;
        bool imageCover = true;
        float imageFocusX = 0.5f;
        float imageFocusY = 0.5f;
    };

    WaraWaraBackground();

    void setConfig(const Config& config);
    const Config& config() const { return m_config; }

    bool loadImage(nxui::GpuDevice& gpu, nxui::Renderer& ren, const std::string& path);
    // Already decoded (RGBA, at most 1280 a side).
    bool loadImagePixels(nxui::GpuDevice& gpu, nxui::Renderer& ren,
                         const std::uint8_t* rgba, int width, int height);
    void clearImage();

    void setMotionPaused(bool paused) { m_motionPaused = paused; }
    bool motionPaused() const { return m_motionPaused; }
    bool moves() const { return !m_motionPaused && !m_shapes.empty(); }

    // Lite / Frame Tap: drop animated shapes only; theme wallpaper stays.
    void setLiteSuppressed(bool suppressed);
    bool liteSuppressed() const { return m_liteSuppressed; }

    /// Shapes (+ optional theme image) without the opaque gradient fill —
    /// for compositing over blurred letterbox regions.
    void renderLetterboxOverlay(nxui::Renderer& ren, float opacityMul = 1.f);

    /// Only the shapes, for drawing them over something else (the lock screen).
    void renderShapes(nxui::Renderer& ren, float opacityMul);
    /// Full wallpaper stack (gradient + image + shapes) shifted by dy —
    /// used as the Lock curtain plane so Theme Shop art slides with unlock.
    /// Optional uniform scale around screen center (Lock Zoom transition).
    void renderShifted(nxui::Renderer& ren, float dy, float opacityMul = 1.f,
                       float scale = 1.f);

    void regenerate(int count = 50) override;

protected:
    void onUpdate(float dt) override;
    void onRender(nxui::Renderer& ren) override;

private:
    enum ShapeType { Circle, Triangle, Square, Diamond, Hexagon, ShapeCount };

    struct Shape {
        ShapeType type;
        nxui::Vec2  pos;
        float size;
        float speed;
        float phase;
        float wobble;
        float rotation;
        float rotSpeed;
        float twinkleRate;
        nxui::Color color;
        float glassAlpha;
        float ground = 0.f; // rain: where this drop lands; snow: its depth
        float depth = 0.f;  // rain: 0 far, 1 near
        nxui::Vec2 target{}; // snow: where on the screen it settles
    };
    // A drop that landed: a flat ring that widens and fades.
    struct Ripple {
        nxui::Vec2 pos;
        float size = 0.f;
        float age = 0.f;
        float alpha = 0.f;
    };
    void respawnDrop(Shape& s, bool anywhere);
    void respawnFlake(Shape& s, bool anywhere);
    void drawSnowFlakes(nxui::Renderer& ren) const;
    void drawRainDrop(nxui::Renderer& ren, const Shape& s) const;
    void drawRipples(nxui::Renderer& ren) const;
    void drawEffects(nxui::Renderer& ren);

    ShapeType pickShapeType() const;
    nxui::Rect backgroundImageRect() const;
    void drawShapeWithSymmetry(nxui::Renderer& ren, const Shape& s) const;
    void drawGlassShape(nxui::Renderer& ren, const Shape& s) const;
    void drawRoundedShape(nxui::Renderer& ren, const Shape& s, const nxui::Color& c) const;

    Config m_config;
    std::vector<Shape> m_shapes;
    std::vector<Ripple> m_ripples;
    nxui::Texture m_backgroundImage;
    float m_time = 0.f;
    bool m_motionPaused = false;
    bool m_liteSuppressed = false;
};

