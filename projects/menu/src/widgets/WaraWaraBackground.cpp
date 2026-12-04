#include "WaraWaraBackground.hpp"
#include "core/DebugLog.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace {

constexpr int kBackgroundRenderReserveVertices = 13312;
constexpr int kWorstCaseShapeVertices = 36;
constexpr int kGlassShapeLayers = 3;
constexpr int kGlowLayers = 3;
// Theme manifests are untrusted configuration. A 14x8 grid combined with
// quad symmetry previously expanded to 448 shapes per frame. Preserve the
// composition while bounding fill/geometry cost on the handheld GPU.
constexpr int kGridRenderedShapeBudget = 160;
constexpr int kFloatingRenderedShapeBudget = 80;
// A drop is two thin quads; a ring, 14. Many of them stay cheap.
constexpr int kRainRenderedShapeBudget = 160;
constexpr int kMaxRipples = 28;
constexpr float kRippleLife = 0.55f;
// Snow from above: the depth a flake starts at (by the lens) and lands at.
// On screen a flake is its size, and its distance from the middle, over its
// depth.
constexpr float kFlakeNear = 0.5f;
constexpr float kFlakeFar = 2.2f;
constexpr int kDenseRenderCopyThreshold = 64;
constexpr float kPi = 3.14159265358979323846f;
constexpr float kHalfPi = kPi * 0.5f;
constexpr float kShapeBodyAlphaMin = 0.84f;
constexpr float kShapeBodyAlphaMax = 0.92f;
constexpr float kShapeHighlightAlpha = 0.18f;
constexpr float kFloatingShapeEdgeAlpha = 0.11f;
constexpr float kGridShapeEdgeAlpha = 0.08f;

float degreesToRadians(float degrees) {
    return degrees * kPi / 180.f;
}

void appendArcPoints(std::vector<nxui::Vec2>& points,
                     float centerX,
                     float centerY,
                     float radius,
                     float startAngle,
                     float endAngle,
                     int segments,
                     bool includeStart)
{
    int startIndex = includeStart ? 0 : 1;
    for (int i = startIndex; i <= segments; ++i) {
        float t = segments > 0 ? (float)i / (float)segments : 0.f;
        float angle = startAngle + (endAngle - startAngle) * t;
        points.push_back({centerX + std::cos(angle) * radius,
                          centerY + std::sin(angle) * radius});
    }
}

float random01() {
    return (std::rand() % 1000) / 1000.f;
}

float randomRange(float minValue, float maxValue) {
    return minValue + (maxValue - minValue) * random01();
}

float wrapValue(float value, float minValue, float maxValue) {
    float span = maxValue - minValue;
    if (span <= 0.f)
        return minValue;
    while (value < minValue)
        value += span;
    while (value > maxValue)
        value -= span;
    return value;
}

int symmetryMultiplier(WaraWaraBackground::Symmetry symmetry) {
    switch (symmetry) {
        case WaraWaraBackground::Symmetry::MirrorHorizontal:
        case WaraWaraBackground::Symmetry::MirrorVertical:
            return 2;
        case WaraWaraBackground::Symmetry::Quad:
            return 4;
        case WaraWaraBackground::Symmetry::None:
        default:
            return 1;
    }
}

int shapeLayers(const WaraWaraBackground::Config& config) {
    return kGlassShapeLayers + (config.glow > 0.f ? kGlowLayers : 0);
}

int maxSafeBaseShapeCount(const WaraWaraBackground::Config& config) {
    const int multiplier = std::max(1, symmetryMultiplier(config.symmetry));
    const int maxBudget = std::max(1, nxui::GpuDevice::MAX_VERTICES - kBackgroundRenderReserveVertices);
    const int perShapeBudget = std::max(1, kWorstCaseShapeVertices * shapeLayers(config) * multiplier);
    return std::max(1, maxBudget / perShapeBudget);
}

int maxVisualBaseShapeCount(const WaraWaraBackground::Config& config) {
    const int multiplier = std::max(1, symmetryMultiplier(config.symmetry));
    const int renderedBudget = (config.layout == WaraWaraBackground::Layout::Grid)
        ? kGridRenderedShapeBudget
        : (config.layout == WaraWaraBackground::Layout::Rain ||
           config.layout == WaraWaraBackground::Layout::Snowfall)
            ? kRainRenderedShapeBudget
            : kFloatingRenderedShapeBudget;
    return std::max(1, renderedBudget / multiplier);
}

int renderedShapeCopies(const WaraWaraBackground::Config& config, int baseShapeCount) {
    return std::max(0, baseShapeCount) * std::max(1, symmetryMultiplier(config.symmetry));
}

bool useDenseRenderMode(const WaraWaraBackground::Config& config, int baseShapeCount) {
    return config.layout == WaraWaraBackground::Layout::Grid
        && renderedShapeCopies(config, baseShapeCount) >= kDenseRenderCopyThreshold;
}

std::uint64_t estimateVertexCount(const WaraWaraBackground::Config& config, int baseShapeCount) {
    return (std::uint64_t)std::max(0, baseShapeCount)
        * (std::uint64_t)std::max(1, symmetryMultiplier(config.symmetry))
        * (std::uint64_t)kWorstCaseShapeVertices
        * (std::uint64_t)shapeLayers(config);
}

} // namespace

WaraWaraBackground::WaraWaraBackground() { regenerate(30); }

void WaraWaraBackground::setLiteSuppressed(bool suppressed) {
    const bool changed = m_liteSuppressed != suppressed;
    m_liteSuppressed = suppressed;
    if (suppressed) {
        // Always clear — theme setConfig can race and leave shapes briefly.
        m_shapes.clear();
    } else if (changed) {
        regenerate(0);
    }
}

void WaraWaraBackground::setConfig(const Config& config) {
    m_config = config;
    m_config.shapeCount = std::max(1, m_config.shapeCount);
    m_config.gridColumns = std::max(1, m_config.gridColumns);
    m_config.gridRows = std::max(1, m_config.gridRows);
    m_config.spacingX = std::max(1.f, m_config.spacingX);
    m_config.spacingY = std::max(1.f, m_config.spacingY);
    m_config.sizeMin = std::max(1.f, m_config.sizeMin);
    m_config.sizeMax = std::max(m_config.sizeMin, m_config.sizeMax);
    m_config.speedMin = std::max(0.f, m_config.speedMin);
    m_config.speedMax = std::max(m_config.speedMin, m_config.speedMax);
    m_config.wobble = std::max(0.f, m_config.wobble);
    m_config.opacity = std::clamp(m_config.opacity, 0.f, 1.f);
    m_config.cornerRoundness = std::clamp(m_config.cornerRoundness, 0.f, 1.f);
    m_config.twinkle = std::clamp(m_config.twinkle, 0.f, 1.f);
    m_config.twinkleSpeed = std::max(0.f, m_config.twinkleSpeed);
    m_config.glow = std::clamp(m_config.glow, 0.f, 1.f);
    m_config.imageOpacity = std::clamp(m_config.imageOpacity, 0.f, 1.f);
    regenerate(0);
}

bool WaraWaraBackground::loadImage(nxui::GpuDevice& gpu, nxui::Renderer& ren, const std::string& path) {
    if (path.empty()) {
        clearImage();
        return false;
    }

    nxui::Texture texture;
    // Theme packages are untrusted input and may contain multi-megapixel
    // backgrounds. The display is 1280x720, so larger images only increase
    // decode time, heap pressure and GPU memory use.
    if (!texture.loadFromFile(gpu, ren, path, 1280))
        return false;

    m_backgroundImage = std::move(texture);
    return true;
}

bool WaraWaraBackground::loadImagePixels(nxui::GpuDevice& gpu, nxui::Renderer& ren,
                                         const std::uint8_t* rgba, int width, int height) {
    nxui::Texture texture;
    if (!texture.loadFromPixels(gpu, ren, rgba, width, height))
        return false;
    m_backgroundImage = std::move(texture);
    return true;
}

void WaraWaraBackground::clearImage() {
    m_backgroundImage = nxui::Texture{};
}

WaraWaraBackground::ShapeType WaraWaraBackground::pickShapeType() const {
    switch (m_config.shapeSet) {
        case ShapeSet::Circle:
            return Circle;
        case ShapeSet::Triangle:
            return Triangle;
        case ShapeSet::Square:
            return Square;
        case ShapeSet::Diamond:
            return Diamond;
        case ShapeSet::Hexagon:
            return Hexagon;
        case ShapeSet::Mixed:
        default:
            return static_cast<ShapeType>(std::rand() % ShapeCount);
    }
}

void WaraWaraBackground::regenerate(int count) {
    if (m_liteSuppressed) {
        m_shapes.clear();
        return;
    }
    float areaX = m_rect.x;
    float areaY = m_rect.y;
    float areaW = (m_rect.width > 1.f) ? m_rect.width : 1280.f;
    float areaH = (m_rect.height > 1.f) ? m_rect.height : 720.f;

    int requestedShapeCount = count > 0 ? count : m_config.shapeCount;
    const int requestedGridCells = std::max(1, m_config.gridColumns * m_config.gridRows);
    if (m_config.layout == Layout::Grid)
        requestedShapeCount = requestedGridCells;

    const int safeShapeCount = maxSafeBaseShapeCount(m_config);
    const int visualShapeCount = maxVisualBaseShapeCount(m_config);
    const int shapeCount = std::min(requestedShapeCount, std::min(safeShapeCount, visualShapeCount));
    if (shapeCount != requestedShapeCount) {
        DebugLog::log("[background] shape request clamped: layout=%s requested=%d effective=%d symmetry=%d estVerts=%llu safeVerts=%d visualCap=%d renderedCopies=%d",
                      m_config.layout == Layout::Grid ? "grid"
                          : m_config.layout == Layout::Rain ? "rain"
                          : m_config.layout == Layout::Snowfall ? "snowfall" : "floating",
                      requestedShapeCount,
                      shapeCount,
                      symmetryMultiplier(m_config.symmetry),
                      (unsigned long long)estimateVertexCount(m_config, requestedShapeCount),
                      nxui::GpuDevice::MAX_VERTICES - kBackgroundRenderReserveVertices,
                      visualShapeCount,
                      renderedShapeCopies(m_config, shapeCount));
    }

    m_shapes.resize(shapeCount);
    m_ripples.clear();
    if (m_config.layout == Layout::Rain) {
        // Already raining when it shows: drops all over, not a first wave.
        for (auto& s : m_shapes) {
            s.type = Circle;
            s.rotation = 0.f;
            s.rotSpeed = 0.f;
            s.phase = random01() * 6.28f;
            s.twinkleRate = 0.f;
            s.wobble = 0.f;
            respawnDrop(s, true);
        }
        return;
    }
    if (m_config.layout == Layout::Snowfall) {
        for (auto& s : m_shapes) {
            s.type = Circle;
            s.rotation = 0.f;
            s.rotSpeed = 0.f;
            s.twinkleRate = 0.f;
            s.wobble = 0.f;
            respawnFlake(s, true);
        }
        std::sort(m_shapes.begin(), m_shapes.end(), // furthest first, even paused
                  [](const Shape& a, const Shape& b) { return a.ground > b.ground; });
        return;
    }
    for (int index = 0; index < shapeCount; ++index) {
        Shape& s = m_shapes[index];
        s.type = pickShapeType();
        if (m_config.layout == Layout::Grid) {
            const int cellIndex = std::min(requestedGridCells - 1,
                                           (shapeCount >= requestedGridCells)
                                               ? index
                                               : (int)(((long long)index * requestedGridCells) / shapeCount));
            int col = cellIndex % m_config.gridColumns;
            int row = cellIndex / m_config.gridColumns;
            // Landscape themes use ~14×8 × 88px spacing (~1144×616). On a
            // 720×1280 portrait canvas that overshoots width and only a
            // vertical slice of the lattice shows — a bright center band.
            // Fit spacing to the active canvas so the field fills evenly.
            float spacingX = m_config.spacingX;
            float spacingY = m_config.spacingY;
            const float rawW = std::max(1.f, (m_config.gridColumns - 1) * spacingX);
            const float rawH = std::max(1.f, (m_config.gridRows - 1) * spacingY);
            const float fit = std::min(1.f, std::min((areaW * 0.92f) / rawW,
                                                     (areaH * 0.92f) / rawH));
            spacingX *= fit;
            spacingY *= fit;
            const float gridW = (m_config.gridColumns - 1) * spacingX;
            const float gridH = (m_config.gridRows - 1) * spacingY;
            const float startX = areaX + (areaW - gridW) * 0.5f;
            const float startY = areaY + (areaH - gridH) * 0.5f;
            s.pos = {startX + col * spacingX, startY + row * spacingY};
        } else {
            s.pos = {areaX + random01() * areaW, areaY + random01() * areaH};
        }
        s.size = randomRange(m_config.sizeMin, m_config.sizeMax);
        s.speed = randomRange(m_config.speedMin, m_config.speedMax);
        s.phase = random01() * 6.28f;
        s.twinkleRate = randomRange(m_config.twinkleSpeed * 0.6f, m_config.twinkleSpeed * 1.4f);
        s.wobble = m_config.layout == Layout::Grid ? 0.f : randomRange(m_config.wobble * 0.4f, m_config.wobble);
        if (m_config.fixedOrientation) {
            s.rotation = degreesToRadians(m_config.orientationDegrees);
            s.rotSpeed = m_config.rotationSpeed;
        } else {
            s.rotation = random01() * 6.28f;
            s.rotSpeed = randomRange(m_config.rotationSpeed * 0.35f, m_config.rotationSpeed);
            if (std::rand() % 2) s.rotSpeed = -s.rotSpeed;
        }
        s.glassAlpha = randomRange(kShapeBodyAlphaMin, kShapeBodyAlphaMax) * m_config.opacity;
        s.color = nxui::Color::white().withAlpha(s.glassAlpha);
    }
}

void WaraWaraBackground::respawnDrop(Shape& s, bool anywhere) {
    const float top = m_rect.y;
    const float height = (m_rect.height > 1.f) ? m_rect.height : 720.f;
    const float left = m_rect.x;
    const float width = (m_rect.width > 1.f) ? m_rect.width : 1280.f;
    s.depth = random01();
    // Near drops: longer, faster, wider and brighter than far ones.
    s.size = m_config.sizeMin + (m_config.sizeMax - m_config.sizeMin) * s.depth;
    s.speed = m_config.speedMin + (m_config.speedMax - m_config.speedMin) *
              std::clamp(s.depth + randomRange(-0.15f, 0.15f), 0.f, 1.f);
    s.glassAlpha = m_config.opacity * (0.35f + 0.65f * s.depth);
    s.color = nxui::Color::white().withAlpha(s.glassAlpha);
    // Where it lands: far drops higher up the picture, near ones lower; some
    // fall past the bottom edge.
    s.ground = top + height * (0.45f + 0.62f * s.depth) + randomRange(-30.f, 30.f);
    // The wind carries a drop sideways as it falls: start it upwind.
    const float fall = height * 1.1f;
    const float drift = s.speed > 0.f ? m_config.wobble * fall / s.speed : 0.f;
    s.pos.x = left - drift + random01() * (width + drift);
    s.pos.y = anywhere ? top + random01() * (s.ground - top)
                       : top - s.size - random01() * height * 0.25f;
}

void WaraWaraBackground::respawnFlake(Shape& s, bool anywhere) {
    const float halfW = ((m_rect.width > 1.f) ? m_rect.width : 1280.f) * 0.5f;
    const float halfH = ((m_rect.height > 1.f) ? m_rect.height : 720.f) * 0.5f;
    // Big by the lens anywhere, past the edges too; it settles anywhere on
    // the picture, each flake its own way (offsets from the middle).
    s.pos = {randomRange(-halfW, halfW) * 1.25f, randomRange(-halfH, halfH) * 1.25f};
    s.target = {randomRange(-halfW, halfW) * 0.92f, randomRange(-halfH, halfH) * 0.92f};
    s.ground = anywhere ? randomRange(kFlakeNear, kFlakeFar) // its depth now
                        : kFlakeNear + random01() * 0.2f;
    s.speed = randomRange(m_config.speedMin, m_config.speedMax) * 0.01f;
    s.size = randomRange(m_config.sizeMin, m_config.sizeMax);
    s.phase = random01() * 6.28f;
    s.glassAlpha = m_config.opacity * randomRange(0.7f, 1.f);
    s.color = nxui::Color::white().withAlpha(s.glassAlpha);
}

void WaraWaraBackground::drawSnowFlakes(nxui::Renderer& ren) const {
    const float cx = m_rect.x + ((m_rect.width > 1.f) ? m_rect.width : 1280.f) * 0.5f;
    const float cy = m_rect.y + ((m_rect.height > 1.f) ? m_rect.height : 720.f) * 0.5f;
    // Kept furthest first by onUpdate: a near flake passes over the far ones.
    for (const Shape& flake : m_shapes) {
        const Shape* s = &flake;
        const float z = std::max(kFlakeNear, s->ground);
        const float scale = 1.f / z;
        const float radius = s->size * scale;
        // From where it started to where it settles, as depth goes: quick
        // while it is near the lens, slow as it falls away.
        const float along = (scale - 1.f / kFlakeFar) / (1.f / kFlakeNear - 1.f / kFlakeFar);
        const float sway = m_config.wobble * 0.5f * scale;
        const nxui::Vec2 p{
            cx + s->target.x + (s->pos.x - s->target.x) * along +
                std::sin(m_time * 0.8f + s->phase) * sway,
            cy + s->target.y + (s->pos.y - s->target.y) * along +
                std::cos(m_time * 0.6f + s->phase * 1.3f) * sway * 0.6f};
        if (p.x < m_rect.x - radius * 2.f || p.y < m_rect.y - radius * 2.f ||
            p.x > cx * 2.f + radius * 2.f || p.y > cy * 2.f + radius * 2.f)
            continue;
        // In from nothing by the lens, out as it settles.
        const float travel = (z - kFlakeNear) / (kFlakeFar - kFlakeNear);
        float a = s->glassAlpha * m_opacity *
                  std::clamp(travel / 0.12f, 0.f, 1.f) *
                  std::clamp((1.f - travel) / 0.14f, 0.f, 1.f);
        // Out of focus near the lens: bigger, softer, fainter.
        const float blur = std::clamp((scale - 1.f) / 2.f, 0.f, 1.f);
        a *= 1.f - 0.45f * blur;
        if (a < 0.01f)
            continue;
        ren.drawCircle(p, radius * (1.9f + 0.8f * blur), m_shapeColor.withAlpha(a * 0.16f), 14);
        ren.drawCircle(p, radius * (1.35f + 0.4f * blur), m_shapeColor.withAlpha(a * 0.28f), 14);
        ren.drawCircle(p, radius, m_shapeColor.withAlpha(a * (0.85f - 0.35f * blur)), 12);
    }
}

void WaraWaraBackground::onUpdate(float dt) {
    if (m_motionPaused || m_liteSuppressed)
        return;
    m_time += dt;
    if (m_config.layout == Layout::Snowfall) {
        for (auto& s : m_shapes) {
            s.ground += s.speed * dt;
            if (s.ground >= kFlakeFar)
                respawnFlake(s, false);
        }
        // Drawn in this order, furthest first. Nearly sorted already, and in
        // place: no list to build each frame.
        std::sort(m_shapes.begin(), m_shapes.end(),
                  [](const Shape& a, const Shape& b) { return a.ground > b.ground; });
        return;
    }
    if (m_config.layout == Layout::Rain) {
        const float bottom = m_rect.y + ((m_rect.height > 1.f) ? m_rect.height : 720.f);
        for (auto& s : m_shapes) {
            s.pos.y += s.speed * dt;
            s.pos.x += m_config.wobble * dt;
            if (s.pos.y < s.ground)
                continue;
            if (s.ground < bottom - 4.f && static_cast<int>(m_ripples.size()) < kMaxRipples)
                m_ripples.push_back({{s.pos.x, s.ground}, 6.f + s.size * 0.55f, 0.f,
                                     s.glassAlpha});
            respawnDrop(s, false);
        }
        for (auto& r : m_ripples)
            r.age += dt;
        m_ripples.erase(std::remove_if(m_ripples.begin(), m_ripples.end(),
                                       [](const Ripple& r) { return r.age >= kRippleLife; }),
                        m_ripples.end());
        return;
    }
    for (auto& s : m_shapes) {
        if (m_config.layout == Layout::Floating) {
            float top = m_rect.y - s.size - 20.f;
            float bottom = m_rect.y + ((m_rect.height > 1.f) ? m_rect.height : 720.f) + s.size + 20.f;
            float left = m_rect.x;
            float width = (m_rect.width > 1.f) ? m_rect.width : 1280.f;
            s.pos.y -= s.speed * dt;
            s.pos.x += std::sin(m_time * 0.7f + s.phase) * s.wobble * dt;
            s.pos.x = wrapValue(s.pos.x, left - s.size, left + width + s.size);
            if (s.pos.y + s.size < top) {
                s.pos.y = bottom;
                s.pos.x = left + random01() * width;
            }
        }
        s.rotation += s.rotSpeed * dt;
    }
}

nxui::Rect WaraWaraBackground::backgroundImageRect() const {
    if (!m_backgroundImage.valid() || m_backgroundImage.width() <= 0 || m_backgroundImage.height() <= 0)
        return m_rect;

    float areaX = m_rect.x;
    float areaY = m_rect.y;
    float areaW = (m_rect.width > 1.f) ? m_rect.width : 1280.f;
    float areaH = (m_rect.height > 1.f) ? m_rect.height : 720.f;
    float texW = static_cast<float>(m_backgroundImage.width());
    float texH = static_cast<float>(m_backgroundImage.height());
    float sx = areaW / texW;
    float sy = areaH / texH;
    float scale = m_config.imageCover ? std::max(sx, sy) : std::min(sx, sy);
    float drawW = texW * scale;
    float drawH = texH * scale;
    const float focusX = m_config.imageCover
        ? std::clamp(m_config.imageFocusX, 0.f, 1.f) : 0.5f;
    const float focusY = m_config.imageCover
        ? std::clamp(m_config.imageFocusY, 0.f, 1.f) : 0.5f;
    return {areaX + (areaW - drawW) * focusX, areaY + (areaH - drawH) * focusY, drawW, drawH};
}

void WaraWaraBackground::onRender(nxui::Renderer& ren) {
    // Keep the first fullscreen draw on the basic renderer path. The animated
    // gradient shader was attractive but fragile as the very first draw after a
    // menu applet launch: if shader constants or descriptor state are rejected
    // on-device, the whole tree can fail before the activity debug pass runs.
    // A batched gradient is cheaper, deterministic and visually close enough.
    ren.drawGradientRect(m_rect, m_secondary, m_accent);

    if (m_backgroundImage.valid() && m_config.imageOpacity > 0.f) {
        ren.drawTexture(&m_backgroundImage,
                        backgroundImageRect(),
                        nxui::Color::white().withAlpha(m_config.imageOpacity * m_opacity));
    }

    // Lite keeps wallpaper; only the floating/grid glass shapes are skipped.
    if (!m_liteSuppressed)
        drawEffects(ren);

    ren.flush();
}

void WaraWaraBackground::drawEffects(nxui::Renderer& ren) {
    if (m_config.layout == Layout::Snowfall) {
        drawSnowFlakes(ren);
        return;
    }
    if (m_config.layout == Layout::Rain) {
        drawRipples(ren);
        for (const auto& s : m_shapes)
            drawRainDrop(ren, s);
        return;
    }
    for (const auto& s : m_shapes)
        drawShapeWithSymmetry(ren, s);
}

void WaraWaraBackground::drawRainDrop(nxui::Renderer& ren, const Shape& s) const {
    const float a = s.glassAlpha * m_opacity;
    if (a < 0.01f)
        return;
    // Along the fall: down, and sideways with the wind.
    float dx = m_config.wobble;
    float dy = std::max(1.f, s.speed);
    const float length = std::sqrt(dx * dx + dy * dy);
    dx /= length;
    dy /= length;
    const float half = 0.5f + 0.75f * s.depth; // half the streak's width
    const nxui::Vec2 n{-dy * half, dx * half};
    const nxui::Vec2 head = s.pos;
    const nxui::Vec2 mid{head.x - dx * s.size * 0.45f, head.y - dy * s.size * 0.45f};
    const nxui::Vec2 tail{head.x - dx * s.size, head.y - dy * s.size};
    auto quad = [&ren](nxui::Vec2 p, nxui::Vec2 q, nxui::Vec2 off, const nxui::Color& c) {
        const nxui::Vec2 p0{p.x - off.x, p.y - off.y}, p1{p.x + off.x, p.y + off.y};
        const nxui::Vec2 q0{q.x - off.x, q.y - off.y}, q1{q.x + off.x, q.y + off.y};
        ren.drawTriangle(p0, p1, q1, c);
        ren.drawTriangle(p0, q1, q0, c);
    };
    // The tail fades; the head is the brightest.
    quad(tail, mid, {n.x * 0.6f, n.y * 0.6f}, m_shapeColor.withAlpha(a * 0.28f));
    quad(mid, head, n, m_shapeColor.withAlpha(a * 0.8f));
}

void WaraWaraBackground::drawRipples(nxui::Renderer& ren) const {
    constexpr int kSegments = 14;
    for (const auto& r : m_ripples) {
        const float t = std::clamp(r.age / kRippleLife, 0.f, 1.f);
        const float ease = 1.f - (1.f - t) * (1.f - t);
        const float rx = 2.f + r.size * ease;
        const float ry = rx * 0.28f; // seen from above, on the water
        const float thick = 1.4f * (1.f - t) + 0.4f;
        const nxui::Color c = m_shapeColor.withAlpha(r.alpha * m_opacity * 0.55f * (1.f - t));
        if (c.a < 0.01f)
            continue;
        for (int i = 0; i < kSegments; ++i) {
            const float a0 = 6.28318f * i / kSegments;
            const float a1 = 6.28318f * (i + 1) / kSegments;
            const nxui::Vec2 o0{r.pos.x + std::cos(a0) * rx, r.pos.y + std::sin(a0) * ry};
            const nxui::Vec2 o1{r.pos.x + std::cos(a1) * rx, r.pos.y + std::sin(a1) * ry};
            const nxui::Vec2 i0{r.pos.x + std::cos(a0) * (rx - thick),
                                r.pos.y + std::sin(a0) * std::max(0.f, ry - thick * 0.6f)};
            const nxui::Vec2 i1{r.pos.x + std::cos(a1) * (rx - thick),
                                r.pos.y + std::sin(a1) * std::max(0.f, ry - thick * 0.6f)};
            ren.drawTriangle(o0, o1, i1, c);
            ren.drawTriangle(o0, i1, i0, c);
        }
    }
}

void WaraWaraBackground::renderLetterboxOverlay(nxui::Renderer& ren, float opacityMul) {
    const float prev = m_opacity;
    m_opacity = prev * std::clamp(opacityMul, 0.f, 1.f);
    // Skip the opaque gradient so the blurred cover stays visible in the bars.
    if (m_backgroundImage.valid() && m_config.imageOpacity > 0.f) {
        ren.drawTexture(&m_backgroundImage,
                        backgroundImageRect(),
                        nxui::Color::white().withAlpha(m_config.imageOpacity * m_opacity * 0.55f));
    }
    if (!m_liteSuppressed)
        drawEffects(ren);
    ren.flush();
    m_opacity = prev;
}

void WaraWaraBackground::renderShapes(nxui::Renderer& ren, float opacityMul) {
    const float prev = m_opacity;
    m_opacity = prev * std::clamp(opacityMul, 0.f, 1.f);
    drawEffects(ren);
    m_opacity = prev;
}

void WaraWaraBackground::renderShifted(nxui::Renderer& ren, float dy, float opacityMul,
                                       float scale) {
    const nxui::Rect savedRect = m_rect;
    const float prev = m_opacity;
    const float s = std::max(0.01f, scale);
    const float cx = savedRect.x + savedRect.width * 0.5f;
    const float cy = savedRect.y + savedRect.height * 0.5f;

    m_opacity = prev * std::clamp(opacityMul, 0.f, 1.f);
    // Scale around screen center, then apply curtain dy.
    m_rect.x = cx + (savedRect.x - cx) * s;
    m_rect.y = cy + (savedRect.y - cy) * s + dy;
    m_rect.width = savedRect.width * s;
    m_rect.height = savedRect.height * s;

    std::vector<nxui::Vec2> savedPos;
    std::vector<float> savedSize;
    savedPos.reserve(m_shapes.size());
    savedSize.reserve(m_shapes.size());
    for (auto& sh : m_shapes) {
        savedPos.push_back(sh.pos);
        savedSize.push_back(sh.size);
        sh.pos.x = cx + (sh.pos.x - cx) * s;
        sh.pos.y = cy + (sh.pos.y - cy) * s + dy;
        sh.size *= s;
    }

    // Gradient must honor opacity — an opaque wash over HOME looked muddy green-grey.
    ren.drawGradientRect(m_rect,
                         m_secondary.withAlpha(m_secondary.a * m_opacity),
                         m_accent.withAlpha(m_accent.a * m_opacity));
    if (m_backgroundImage.valid() && m_config.imageOpacity > 0.f) {
        ren.drawTexture(&m_backgroundImage,
                        backgroundImageRect(),
                        nxui::Color::white().withAlpha(m_config.imageOpacity * m_opacity));
    }
    if (!m_liteSuppressed) {
        for (const auto& sh : m_shapes)
            drawShapeWithSymmetry(ren, sh);
    }
    ren.flush();

    for (size_t i = 0; i < m_shapes.size(); ++i) {
        m_shapes[i].pos = savedPos[i];
        m_shapes[i].size = savedSize[i];
    }
    m_opacity = prev;
    m_rect = savedRect;
}

void WaraWaraBackground::drawShapeWithSymmetry(nxui::Renderer& ren, const Shape& s) const {
    drawGlassShape(ren, s);

    float left = m_rect.x;
    float top = m_rect.y;
    float width = (m_rect.width > 1.f) ? m_rect.width : 1280.f;
    float height = (m_rect.height > 1.f) ? m_rect.height : 720.f;

    auto mirrorHorizontal = [&](const Shape& source) {
        Shape mirrored = source;
        mirrored.pos.x = left + width - (source.pos.x - left);
        return mirrored;
    };

    auto mirrorVertical = [&](const Shape& source) {
        Shape mirrored = source;
        mirrored.pos.y = top + height - (source.pos.y - top);
        return mirrored;
    };

    if (m_config.symmetry == Symmetry::MirrorHorizontal || m_config.symmetry == Symmetry::Quad)
        drawGlassShape(ren, mirrorHorizontal(s));

    if (m_config.symmetry == Symmetry::MirrorVertical || m_config.symmetry == Symmetry::Quad)
        drawGlassShape(ren, mirrorVertical(s));

    if (m_config.symmetry == Symmetry::Quad)
        drawGlassShape(ren, mirrorVertical(mirrorHorizontal(s)));
}

void WaraWaraBackground::drawGlassShape(nxui::Renderer& ren, const Shape& s) const {
    // Cubing the wave keeps a shape dim for most of its cycle, with a short flash.
    float pulse = 1.f;
    if (m_config.twinkle > 0.f) {
        const float wave = 0.5f + 0.5f * std::sin(m_time * 6.28318f * s.twinkleRate + s.phase);
        pulse = 1.f - m_config.twinkle * (1.f - wave * wave * wave);
    }

    float a = s.color.a * m_opacity * pulse;
    if (a < 0.003f) return;

    const bool dense = useDenseRenderMode(m_config, (int)m_shapes.size());
    if (m_config.glow > 0.f && !dense) {
        // Stacked discs add up towards the center, which reads as a soft falloff.
        const nxui::Color halo = m_shapeColor.withAlpha(m_config.glow * a * 0.12f);
        ren.drawCircle(s.pos, s.size * 5.f, halo, 12);
        ren.drawCircle(s.pos, s.size * 3.2f, halo, 12);
        ren.drawCircle(s.pos, s.size * 2.f, halo, 12);
    }

    nxui::Color body = m_shapeColor.withAlpha(a);
    drawRoundedShape(ren, s, body);

    if (dense)
        return;

    Shape highlight = s;
    highlight.pos.y -= s.size * 0.08f;
    highlight.size   = s.size * 0.85f;
    const float effectAlpha = m_config.opacity * m_opacity * pulse;
    nxui::Color hi = nxui::Color(1.f, 1.f, 1.f, kShapeHighlightAlpha * effectAlpha);
    drawRoundedShape(ren, highlight, hi);

    Shape edge = s;
    edge.size = s.size * 1.06f;
    const float edgeAlpha = (m_config.layout == Layout::Grid) ? kGridShapeEdgeAlpha : kFloatingShapeEdgeAlpha;
    nxui::Color edgeC = nxui::Color(1.f, 1.f, 1.f, edgeAlpha * effectAlpha);
    drawRoundedShape(ren, edge, edgeC);
}

void WaraWaraBackground::drawRoundedShape(nxui::Renderer& ren, const Shape& s, const nxui::Color& c) const {
    float r  = s.rotation;
    float sz = s.size;

    auto rot = [&](float lx, float ly) -> nxui::Vec2 {
        float cs = std::cos(r), sn = std::sin(r);
        return {s.pos.x + lx * cs - ly * sn,
                s.pos.y + lx * sn + ly * cs};
    };

    switch (s.type) {
    case Circle:
        ren.drawCircle(s.pos, sz, c, 12);
        break;
    case Triangle: {
        nxui::Vec2 p0 = rot(0,             -sz);
        nxui::Vec2 p1 = rot(-sz * 0.866f,   sz * 0.5f);
        nxui::Vec2 p2 = rot( sz * 0.866f,   sz * 0.5f);
        ren.drawTriangle(p0, p1, p2, c);
        break;
    }
    case Square: {
        float h = sz * 0.707f;
        float roundness = std::clamp(m_config.cornerRoundness, 0.f, 1.f);
        if (roundness > 0.001f) {
            float radius = h * roundness;
            std::vector<nxui::Vec2> points;
            points.reserve(16);
            appendArcPoints(points,  h - radius, -h + radius, radius, -kHalfPi, 0.f,      3, true);
            appendArcPoints(points,  h - radius,  h - radius, radius,  0.f,      kHalfPi,  3, false);
            appendArcPoints(points, -h + radius,  h - radius, radius,  kHalfPi,  kPi,      3, false);
            appendArcPoints(points, -h + radius, -h + radius, radius,  kPi,      kPi * 1.5f, 3, false);

            for (size_t i = 0; i < points.size(); ++i)
                points[i] = rot(points[i].x, points[i].y);

            for (size_t i = 0; i < points.size(); ++i)
                ren.drawTriangle(s.pos, points[i], points[(i + 1) % points.size()], c);
            break;
        }

        nxui::Vec2 p0 = rot(-h, -h);
        nxui::Vec2 p1 = rot( h, -h);
        nxui::Vec2 p2 = rot( h,  h);
        nxui::Vec2 p3 = rot(-h,  h);
        ren.drawTriangle(p0, p1, p2, c);
        ren.drawTriangle(p0, p2, p3, c);
        break;
    }
    case Diamond: {
        nxui::Vec2 p0 = rot(0,            -sz);
        nxui::Vec2 p1 = rot( sz * 0.6f,    0);
        nxui::Vec2 p2 = rot(0,             sz);
        nxui::Vec2 p3 = rot(-sz * 0.6f,    0);
        ren.drawTriangle(p0, p1, p2, c);
        ren.drawTriangle(p0, p2, p3, c);
        break;
    }
    case Hexagon: {
        constexpr int N = 6;
        const float step = 6.28318f / N;
        nxui::Vec2 pts[N];
        for (int i = 0; i < N; ++i) {
            float a2 = step * i;
            pts[i] = rot(std::cos(a2) * sz, std::sin(a2) * sz);
        }
        for (int i = 1; i < N - 1; ++i)
            ren.drawTriangle(pts[0], pts[i], pts[i + 1], c);
        break;
    }
    default: break;
    }
}
