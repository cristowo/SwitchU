#include "LaunchAnimation.hpp"
#include "GlossyIcon.hpp"
#include "settings/ShellRows.hpp"
#include <nxui/core/Renderer.hpp>
#include <algorithm>
#include <cmath>
#include <utility>

namespace {

nxui::Rect centeredCoverSource(const nxui::Texture& texture,
                               const nxui::Rect& destination) {
    const float sourceWidth = static_cast<float>(texture.width());
    const float sourceHeight = static_cast<float>(texture.height());
    if (sourceWidth <= 0.f || sourceHeight <= 0.f ||
        destination.width <= 0.f || destination.height <= 0.f)
        return {0.f, 0.f, sourceWidth, sourceHeight};

    const float sourceAspect = sourceWidth / sourceHeight;
    const float targetAspect = destination.width / destination.height;
    if (sourceAspect > targetAspect) {
        const float croppedWidth = sourceHeight * targetAspect;
        return {(sourceWidth - croppedWidth) * 0.5f, 0.f,
                croppedWidth, sourceHeight};
    }
    const float croppedHeight = sourceWidth / targetAspect;
    return {0.f, (sourceHeight - croppedHeight) * 0.5f,
            sourceWidth, croppedHeight};
}

nxui::Rect posterFrameInTile(const nxui::Rect& tile) {
    // Match single-row poster cells: 2:3, centered inside the source tile.
    constexpr float kPosterAspect = 2.f / 3.f;
    if (tile.width <= 1.f || tile.height <= 1.f)
        return tile;
    float w = tile.width;
    float h = w / kPosterAspect;
    if (h > tile.height) {
        h = tile.height;
        w = h * kPosterAspect;
    }
    return {tile.x + (tile.width - w) * 0.5f,
            tile.y + (tile.height - h) * 0.5f, w, h};
}

} // namespace


void LaunchAnimation::start(const nxui::Rect& from, const nxui::Texture* tex, float cornerRadius,
                            const nxui::Color& panelColor, const nxui::Color& borderColor,
                            uint64_t titleId, AccountUid uid,
                            LaunchCallback onLaunch, nxui::VoidCallback onDone,
                            bool preservePosterAspect, std::optional<ShellLook> shell)
{
    m_shell        = std::move(shell);
    m_from         = preservePosterAspect ? posterFrameInTile(from) : from;
    m_tex          = tex;
    m_cornerRadius = cornerRadius;
    m_panelColor   = panelColor;
    m_borderColor  = borderColor;
    m_titleId      = titleId;
    m_uid          = uid;
    m_onLaunch     = std::move(onLaunch);
    m_onDone       = std::move(onDone);
    m_timer        = 0.f;
    m_playing      = true;
    m_resume       = false;
    m_launched     = false;
    m_doneCalled   = false;
    m_postLaunchHold = false;

    if (m_shell) return; // (placeFor)
    // Keep the source aspect (square icons stay square; posters stay 2:3).
    // Posters get a larger zoom so they can cover the clock and title caption.
    const bool poster = preservePosterAspect
        || m_from.height > m_from.width * 1.15f;
    const float zoomScale = poster ? 2.55f : 1.8f;
    const bool portrait = m_canvasH > m_canvasW + 0.5f;
    const float maxW = m_canvasW * (portrait ? (poster ? 0.72f : 0.62f)
                                             : (poster ? 0.42f : 0.55f));
    const float maxH = m_canvasH * (portrait ? (poster ? 0.48f : 0.42f)
                                             : (poster ? 0.92f : 0.72f));
    float tw = std::max(1.f, m_from.width) * zoomScale;
    float th = std::max(1.f, m_from.height) * zoomScale;
    const float fit = std::min(1.f, std::min(maxW / tw, maxH / th));
    tw *= fit;
    th *= fit;
    m_target = {(m_canvasW - tw) * 0.5f, (m_canvasH - th) * 0.5f, tw, th};
}

void LaunchAnimation::startResume(nxui::VoidCallback onDone) {
    m_from = {};
    m_target = {};
    m_tex = nullptr;
    m_shell.reset();
    m_titleId = 0;
    m_uid = {};
    m_onLaunch = {};
    m_onDone = std::move(onDone);
    m_timer = 0.f;
    m_playing = true;
    m_resume = true;
    m_launched = false;
    m_doneCalled = false;
    m_postLaunchHold = false;
}

void LaunchAnimation::onUpdate(float dt) {
    if (!m_playing) return;
    m_timer += dt;

    if (m_resume) {
        if (m_timer >= kResumeTotalDur) {
            if (!m_doneCalled) {
                m_doneCalled = true;
                if (m_onDone)
                    m_onDone();
                m_postLaunchHold = true;
            }
            // Keep black briefly after the resume command so the menu does not
            // flash back while the applet is handing off.
            if (!m_postLaunchHold || m_timer >= kResumeTotalDur + 0.08f)
                m_playing = false;
        }
        return;
    }

    if (const float click = m_shell ? launchTimes(m_shell->motion, m_shell->out).click : -1.f;
        click >= 0.f && m_shell->onClick && m_timer >= click)
        std::exchange(m_shell->onClick, {})();
    if (m_timer >= total()) {
        if (!m_launched) {
            m_launched = true;
            if (m_titleId != 0 && m_onLaunch) {
                m_onLaunch(m_titleId, m_uid);
                m_postLaunchHold = true;
            }
        }
        if (!m_doneCalled) {
            m_doneCalled = true;
            if (m_onDone) {
                m_onDone();
                m_postLaunchHold = true;
            }
        }
        if (!m_postLaunchHold || m_timer >= total() + kPostLaunchBlackHold) {
            m_playing = false;
        }
    }
}

void LaunchAnimation::onRender(nxui::Renderer& ren) {
    if (!m_playing) return;

    if (m_resume) {
        float alpha = 1.f;
        if (m_timer < kResumeFadeDur)
            alpha = nxui::Easing::outCubic(std::min(m_timer / kResumeFadeDur, 1.f));
        ren.drawRect({0, 0, m_canvasW, m_canvasH}, nxui::Color(0, 0, 0, alpha));
        return;
    }

    if (m_shell) {
        renderShell(ren);
        return;
    }

    float t = m_timer;
    constexpr float kIconEnd = kZoomDur + kHoldDur + kFadeDur;

    if (t >= kIconEnd) {
        float bt = (t - kIconEnd) / kBlackDur;
        float blackAlpha = std::min(bt, 1.f);
        ren.drawRect({0, 0, m_canvasW, m_canvasH}, nxui::Color(0, 0, 0, blackAlpha));
        return;
    }


    float zoomT = std::min(t / kZoomDur, 1.f);
    float ez = nxui::Easing::outCubic(zoomT);

    float x = m_from.x + (m_target.x - m_from.x) * ez;
    float y = m_from.y + (m_target.y - m_from.y) * ez;
    float w = m_from.width  + (m_target.width  - m_from.width)  * ez;
    float h = m_from.height + (m_target.height - m_from.height) * ez;
    float cr = m_cornerRadius * (1.f + 0.3f * ez);

    float pulseScale = 1.f;
    if (t > kZoomDur && t < kZoomDur + kHoldDur) {
        float pt = (t - kZoomDur) / kHoldDur;
        pulseScale = 1.f + 0.04f * std::sin(pt * 3.14159f * 2.f);
    }

    float fadeAlpha = 1.f;
    if (t > kZoomDur + kHoldDur) {
        float ft = (t - kZoomDur - kHoldDur) / kFadeDur;
        fadeAlpha = 1.f - nxui::Easing::outCubic(std::min(ft, 1.f));
    }

    float pw = w * pulseScale;
    float ph = h * pulseScale;
    float px = x + (w - pw) * 0.5f;
    float py = y + (h - ph) * 0.5f;
    nxui::Rect animRect = {px, py, pw, ph};

    float dimAlpha = 0.5f * ez * fadeAlpha;
    ren.drawRect({0, 0, m_canvasW, m_canvasH}, nxui::Color(0, 0, 0, dimAlpha));

    nxui::Color body = m_panelColor.withAlpha(m_panelColor.a * fadeAlpha);
    ren.drawRoundedRect(animRect, body, cr);

    nxui::Rect shine = {animRect.x, animRect.y, animRect.width, animRect.height * 0.4f};
    ren.drawRoundedRect(shine, nxui::Color(1, 1, 1, 0.06f * fadeAlpha), cr);

    nxui::Color border = m_borderColor.withAlpha(m_borderColor.a * fadeAlpha);
    ren.drawRoundedRectOutline(animRect, border, cr, 1.f);

    if (m_tex && m_tex->valid()) {
        nxui::Rect texRect = animRect.shrunk(8.f);
        // Cover-fit like GlossyIcon posters — never stretch into the frame.
        ren.drawTextureSubRounded(
            m_tex, centeredCoverSource(*m_tex, texRect), texRect, cr - 4.f,
            nxui::Color::white().withAlpha(fadeAlpha));
    }
}

// In a shell ----------------------------------------------------------------
namespace {

using nxui::Easing::outCubic;
constexpr float kPi = 3.14159265f;

float seg(float t, float from, float to) { return std::clamp((t - from) / (to - from), 0.f, 1.f); }
float inCubic(float x) { return x * x * x; }
float smooth(float x) { return x * x * (3.f - 2.f * x); }
float spun(float seconds) { const float s = std::max(0.f, seconds); return (9.f * s + 1.5f) * s; } // faster and faster

constexpr float kDiscInBox = 0.80f, kCardInBox = 0.50f; // how wide, for a box 1 wide

nxui::Rect around(const nxui::Vec2& c, float width, float height) {
    return {c.x - width * 0.5f, c.y - height * 0.5f, width, height};
}

// A plate turned around the upright line at pivotX: its edge and the side of it
// that is seen, darker the more it looks away.
template <class Front, class Back>
void drawTurned(nxui::Renderer& ren, RowShape shape, const nxui::Rect& body, float pivotX, float turn, float depth,
                const nxui::Color& color, Front front, Back back) {
    const float radius = GlossyIcon::shellRadius(shape, 20.f, body.width);
    const float aside = std::abs(std::sin(turn));
    const bool faces = std::cos(turn) > 0.f;
    if (aside < 0.002f && faces) {
        front();
        return;
    }
    ren.beginTilt({{pivotX, body.center().y}, {turn, 0.f}});
    GlossyIcon::drawShellSides(ren, shape, body, radius, depth, color);
    if (!faces) ren.setTiltHeight(-depth);
    if (faces) front();
    else back();
    const nxui::Silhouette outline = GlossyIcon::shellOutline(shape, body, radius);
    const nxui::Color shade(0.f, 0.f, 0.f, 0.34f * aside);
    if (outline.plain()) ren.drawRoundedRect(body, shade, radius);
    else ren.drawSilhouette(outline, shade, shade);
    ren.endTilt();
}

void drawShellTurned(nxui::Renderer& ren, RowShape shape, nxui::Rect body, float turn, const nxui::Color& color,
                     const nxui::Texture* cover) {
    const float depth = body.width * shellDepth(shape);
    body.x += depth * 0.5f * std::sin(turn); // it turns around the middle of its thickness
    drawTurned(ren, shape, body, body.center().x, turn, depth, color, [&] {
        settings::shells::drawShell(ren, body, 0.f, shape, color, nxui::Color(1.f, 1.f, 1.f, 0.35f), cover, 1.f);
        GlossyIcon::drawShine(ren, shape, body, {std::remainder(turn, 2.f * kPi), 0.f}, 1.f);
    }, [&] {
        GlossyIcon::drawShellBack(ren, shape, body, color, GlossyIcon::shellRadius(shape, 20.f, body.width));
    });
}

void drawDisc(nxui::Renderer& ren, const nxui::Vec2& centre, float width, float angle, const nxui::Color& color,
              const nxui::Texture* cover, float turn = 0.f) {
    const nxui::Rect body = around(centre, width, width);
    const bool turned = std::abs(turn) > 0.002f; // only as it starts
    if (turned) {
        ren.beginTilt({centre, {turn, 0.f}});
        GlossyIcon::drawShellSides(ren, RowShape::Disc, body, width * 0.5f, width * shellDepth(RowShape::Disc), color);
    }
    GlossyIcon::drawShell(ren, RowShape::Disc, body, color, width * 0.5f, 1.f, 1.f);
    const float print = GlossyIcon::cartridgeLabel(RowShape::Disc, body).width * 0.5f;
    if (cover && cover->valid()) ren.drawTextureCircle(cover, centre, print, angle);
    else ren.drawCircle(centre, print, nxui::Color(1.f, 1.f, 1.f, 0.35f));
    GlossyIcon::drawOverArt(ren, RowShape::Disc, body, color, 1.f, 1.f);
    if (turned) ren.endTilt();
}

} // namespace

// Still in the box, that is this wide.
void LaunchAnimation::drawInside(nxui::Renderer& ren, const nxui::Vec2& centre, float boxWidth) const {
    if (m_shell->inside == BoxInside::Disc) {
        drawDisc(ren, centre, boxWidth * kDiscInBox, 0.f, m_shell->insideColor, m_shell->icon);
        return;
    }
    const float width = boxWidth * kCardInBox;
    drawShellTurned(ren, RowShape::Cartridge, around(centre, width, width * folderShellAspect(RowShape::Cartridge)), 0.f,
                    m_shell->insideColor, m_shell->icon);
}

// The box with its lid that far open (radians), around its spine, at the left.
// `full`: what it had is still in.
void LaunchAnimation::drawBox(nxui::Renderer& ren, const nxui::Rect& body, float turn, float open, bool full) const {
    const RowShape shape = m_shell->shape;
    const nxui::Color color = m_shell->color;
    if (open < 0.002f) {
        drawShellTurned(ren, shape, body, turn, color, m_tex);
        return;
    }
    const float u = body.width / 108.f;
    const auto tone = [&color](float k) { return nxui::Color(color.r * k, color.g * k, color.b * k, 1.f); };
    // The tray, and in it the place of what it holds.
    ren.drawRoundedRect(body, tone(0.80f), GlossyIcon::shellRadius(shape, 20.f, body.width));
    const nxui::Rect tray = body.shrunk(4.5f * u);
    ren.drawRoundedGradient(tray, tone(0.30f), tone(0.42f), 2.5f * u);
    const nxui::Vec2 c = body.center();
    if (m_shell->inside == BoxInside::Disc) {
        ren.drawCircle(c, 43.f * u, tone(0.52f));
        ren.drawCircle(c, 42.f * u, tone(0.36f));
        ren.drawCircle(c, 7.f * u, tone(0.70f)); // what holds it by its hole
    } else {
        const nxui::Rect bed = around(c, 57.f * u, 54.f * u * folderShellAspect(RowShape::Cartridge) + 3.f * u);
        ren.drawRoundedRect(bed.expanded(0.8f * u), tone(0.62f), 5.8f * u);
        ren.drawRoundedRect(bed, tone(0.22f), 5.f * u);
    }
    if (full) drawInside(ren, c, body.width);
    // The lid; inside, the sheet is seen through the plastic.
    drawTurned(ren, shape, body, body.x, -open, body.width * shellDepth(shape) * 0.25f, color, [&] {
        settings::shells::drawShell(ren, body, 0.f, shape, color, nxui::Color(1.f, 1.f, 1.f, 0.35f), m_tex, 1.f);
    }, [&] {
        ren.drawRoundedRect(body, tone(0.88f), GlossyIcon::shellRadius(shape, 20.f, body.width));
        const nxui::Color paper = nxui::Color::lerp(tone(1.f), nxui::Color(0.92f, 0.92f, 0.90f), 0.72f);
        ren.drawRoundedGradient(body.shrunk(4.5f * u), paper, nxui::Color(paper.r * 0.90f, paper.g * 0.90f, paper.b * 0.90f),
                                2.f * u);
    });
}

// In the middle, a little up, as large as it fits: of the shape it has on HOME.
nxui::Rect LaunchAnimation::placeFor(const nxui::Rect& from) const {
    const float k = std::min(m_canvasW, m_canvasH) / 720.f;
    const float aspect = from.height / std::max(1.f, from.width);
    const float width = std::min(480.f, 385.f / std::max(0.1f, aspect)) * k;
    return around({m_canvasW * 0.5f, m_canvasH * 0.486f}, width, width * aspect);
}

void LaunchAnimation::drawLeaving(nxui::Renderer& ren, const Piece& piece, LaunchMotion motion, float t, Eye& eye) const {
    const float k = std::min(m_canvasW, m_canvasH) / 720.f, midY = m_canvasH * 0.5f;
    const float come = outCubic(seg(t, 0.f, 0.36f));
    const nxui::Rect place = placeFor(piece.from), body = nxui::Rect::lerp(piece.from, place, come);
    nxui::Vec2 at = body.center();
    eye.at = place.center();
    const auto draw = [&](float scale, float turn, float angle) {
        turn += piece.turn * (1.f - come);
        if (piece.shape == RowShape::Disc) drawDisc(ren, at, body.width * scale, angle, piece.color, piece.art, turn);
        else drawShellTurned(ren, piece.shape, around(at, body.width * scale, body.height * scale), turn, piece.color, piece.art);
    };
    switch (motion) {
    case LaunchMotion::Fall:
        at.y += (-34.f * outCubic(seg(t, 0.86f, 1.04f)) + 780.f * inCubic(seg(t, 1.06f, 1.36f))) * k;
        at.y += (m_canvasH - 720.f * k) * 0.5f * seg(t, 1.06f, 1.36f); // held upright there is more to fall
        if (piece.shape == RowShape::Disc) draw(1.f, 0.f, spun(t - 0.15f));
        else draw(1.f, 4.f * kPi * smooth(seg(t, 0.20f, 0.98f)), 0.f);
        break;
    case LaunchMotion::Roll: {
        const float radius = body.width * 0.5f, floor = m_canvasH - radius;
        at.y = nxui::lerpf(at.y, floor, inCubic(seg(t, 0.36f, 0.58f))) - 60.f * k * std::sin(kPi * seg(t, 0.58f, 0.80f));
        const float away = (m_canvasW * 0.5f + radius * 2.1f) * std::pow(seg(t, 0.66f, 1.34f), 1.8f);
        at.x += away;
        draw(1.f, 0.f, away / radius);
        eye = {{std::min(at.x, m_canvasW - 200.f * k), m_canvasH - 160.f * k}, 240.f};
        break;
    }
    case LaunchMotion::Hole: {
        const float in = std::pow(seg(t, 0.40f, 1.26f), 2.2f);
        at.y = nxui::lerpf(at.y, midY, in);
        // Its hole ends as large as the screen.
        const float whole = std::hypot(m_canvasW, m_canvasH) * 0.55f / (place.width * 6.5f / 108.f);
        draw(std::pow(whole, in), 0.f, spun(t - 0.10f));
        break;
    }
    default: { // Click, Middle
        const bool turns = motion == LaunchMotion::Click;
        const float in = launchTimes(motion).click; // up, and down into its place
        if (launchKindOf(piece.shape) == LaunchKind::Card)
            at.y += (-46.f * outCubic(seg(t, in - 0.34f, in - 0.14f)) + 54.f * inCubic(seg(t, in - 0.12f, in))
                     - 8.f * outCubic(seg(t, in, in + 0.14f))) * k;
        draw(isGameBox(piece.shape) ? 1.f + 0.10f * outCubic(seg(t, 0.36f, 1.10f)) : 1.f,
             turns ? 2.f * kPi * smooth(seg(t, 0.20f, 0.74f)) : 0.f, spun(t - 0.25f));
        break;
    }
    }
}

void LaunchAnimation::renderShell(nxui::Renderer& ren) const {
    const LaunchTimes when = launchTimes(m_shell->motion, m_shell->out);
    const float t = m_timer, k = std::min(m_canvasW, m_canvasH) / 720.f;
    const nxui::Rect screen{0.f, 0.f, m_canvasW, m_canvasH};
    if (t >= when.close[3]) {
        ren.drawRect(screen, nxui::Color(0.f, 0.f, 0.f, 1.f));
        return;
    }
    const float come = outCubic(seg(t, 0.f, 0.36f));
    ren.drawRect(screen, nxui::Color(0.f, 0.f, 0.f, 0.55f * come));
    Eye eye;
    if (opensBox(m_shell->motion)) {
        const nxui::Rect place = placeFor(m_from), body = nxui::Rect::lerp(m_from, place, come);
        const float turn = m_shell->turn * (1.f - come), aside = body.width * 0.42f; // room for its lid
        nxui::Vec2 at = body.center();
        if (m_shell->motion == LaunchMotion::Enter) { // (all open before it is large: the lid would reach the eye)
            const float open = smooth(seg(t, 0.34f, 0.86f)), in = std::pow(seg(t, 0.66f, 1.30f), 2.2f);
            const float scale = std::exp(in * 2.5f);
            at.x = nxui::lerpf(at.x + aside * open, m_canvasW * 0.5f, in);
            at.y = nxui::lerpf(at.y, m_canvasH * 0.5f, in);
            drawBox(ren, around(at, body.width * scale, body.height * scale), turn, open * kPi, true);
        } else { // it opens, what it has comes out, and the empty box goes down
            const float open = smooth(seg(t, 0.28f, kBoxOpened)), down = inCubic(seg(t, kBoxOpened + 0.06f, kBoxOpened + 0.44f));
            at.x += aside * open;
            const bool full = t < kBoxOpened, disc = m_shell->inside == BoxInside::Disc;
            if (down < 1.f)
                drawBox(ren, around({at.x, at.y + down * m_canvasH}, body.width, body.height), turn, open * 2.75f, full);
            if (!full) {
                const RowShape shape = disc ? RowShape::Disc : RowShape::Cartridge;
                const float width = place.width * (disc ? kDiscInBox : kCardInBox);
                drawLeaving(ren, {shape, m_shell->insideColor, m_shell->icon,
                                  around({place.center().x + place.width * 0.42f, place.center().y}, width,
                                         width * folderShellAspect(shape)), 0.f},
                            m_shell->out, t - kBoxOpened, eye);
            }
        }
    } else {
        drawLeaving(ren, {m_shell->shape, m_shell->color, m_tex, m_from, m_shell->turn}, m_shell->motion, t, eye);
    }

    if (when.ownEnd || m_shell->close == LaunchClose::Fade) {
        ren.drawRect(screen, nxui::Color(0.f, 0.f, 0.f, seg(t, when.close[2] - (when.ownEnd ? 0.f : 0.08f), when.close[3] - 0.02f)));
        return;
    }
    if (t < when.close[0]) return;
    // All black but for a circle: the line around it is as thick as the screen.
    const float open = t < when.close[2]
        ? nxui::lerpf(std::hypot(m_canvasW, m_canvasH), eye.open * k, outCubic(seg(t, when.close[0], when.close[1])))
        : eye.open * k * (1.f - inCubic(seg(t, when.close[2], when.close[3])));
    const float far = std::hypot(m_canvasW, m_canvasH) * 2.f;
    ren.drawRoundedRectOutline(around(eye.at, far * 2.f, far * 2.f), nxui::Color(0.f, 0.f, 0.f, 1.f), far, far - open);
}
