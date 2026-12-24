#include "GlossyIcon.hpp"
#include "FolderPalette.hpp"
#include "FolderStyleDraw.hpp"
#include "core/FolderStore.hpp"
#include "core/WidgetStore.hpp"
#include "core/DebugLog.hpp"
#include "core/UiMetrics.hpp"
#include <nxui/core/Renderer.hpp>
#include <nxui/core/Font.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/GifDecode.hpp>
#include <nxui/core/ImageDecode.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <webp/demux.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <ctime>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
struct WidgetGifDecodeState {
    std::vector<std::vector<std::uint8_t>> frames;
    std::vector<int> durationsMs;
    int width = 0;
    int height = 0;
    long decodeMilliseconds = 0;
    std::vector<std::uint8_t> logo; // over a still picture
    int logoWidth = 0, logoHeight = 0;
    bool staticImage = false; // PNG/JPG: one frame, uploaded as m_widgetTexture
    std::atomic<bool> cancelled{false};
};

namespace {

constexpr int kWidgetAnimationMaximumSide = 192;
constexpr std::size_t kWidgetAnimationGpuBytes = 1u * 1024u * 1024u;
constexpr int kWidgetImageMaximumSide = 512; // up to two cells; more, for more

bool hasGifExtension(std::string path) {
    std::transform(path.begin(), path.end(), path.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return path.ends_with(".gif");
}

bool hasWebpExtension(std::string path) {
    std::transform(path.begin(), path.end(), path.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return path.ends_with(".webp");
}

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

void decodeWidgetStaticImage(const std::string& path,
                             const std::string& logoPath, int side,
                             const std::shared_ptr<WidgetGifDecodeState>& state) {
    if (!state || state->cancelled.load()) return;
    const auto started = std::chrono::steady_clock::now();
    if (!logoPath.empty()) {
        if (auto* logo = nxui::image::decodeFile(logoPath.c_str(), 512, state->logoWidth, state->logoHeight)) {
            state->logo.assign(logo, logo + static_cast<std::size_t>(state->logoWidth) * state->logoHeight * 4u);
            std::free(logo);
        }
    }
    // Size-checked (a huge picture is refused, big ones decode one at a time)
    // and fitted to the widget's largest side.
    int outputWidth = 0, outputHeight = 0;
    std::uint8_t* decoded = nxui::image::decodeFile(path.c_str(), side,
                                                    outputWidth, outputHeight);
    if (!decoded) return;
    if (state->cancelled.load()) {
        std::free(decoded);
        return;
    }
    std::vector<std::uint8_t> pixels(decoded, decoded + static_cast<std::size_t>(outputWidth) *
                                                            outputHeight * 4u);
    std::free(decoded);
    state->width = outputWidth;
    state->height = outputHeight;
    state->frames.push_back(std::move(pixels));
    state->durationsMs.push_back(0);
    state->decodeMilliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - started).count();
}

void decodeWidgetGif(const std::string& path,
                     const std::shared_ptr<WidgetGifDecodeState>& state) {
    if (!state || state->cancelled.load()) return;
    const auto started = std::chrono::steady_clock::now();
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input.is_open()) return;
    const std::streamoff size = input.tellg();
    if (size <= 0 || size > static_cast<std::streamoff>(64u * 1024u * 1024u)) return;
    input.seekg(0, std::ios::beg);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    if (!input.read(reinterpret_cast<char*>(bytes.data()),
                    static_cast<std::streamsize>(bytes.size())) ||
        state->cancelled.load())
        return;

    nxui::gif::Info info;
    if (!nxui::gif::probe(bytes.data(), bytes.size(), info)) {
        DebugLog::log("[widget-gif] probe failed path=%s", path.c_str());
        return;
    }
    constexpr std::int64_t kMaxPixels = 3840ll * 2160ll;
    if (static_cast<std::int64_t>(info.width) * info.height > kMaxPixels) {
        DebugLog::log("[widget-gif] refused %dx%d (>%dx%d) path=%s",
                      info.width, info.height, 3840, 2160, path.c_str());
        return;
    }

    const bool stillOnly = info.frameCount > 1000;
    if (stillOnly) {
        DebugLog::log("[widget-gif] %d frames > 1000; keeping still first frame path=%s",
                      info.frameCount, path.c_str());
    }

    int outputWidth = info.width;
    int outputHeight = info.height;
    if (outputWidth > kWidgetAnimationMaximumSide ||
        outputHeight > kWidgetAnimationMaximumSide) {
        const float scale = std::min(
            static_cast<float>(kWidgetAnimationMaximumSide) / outputWidth,
            static_cast<float>(kWidgetAnimationMaximumSide) / outputHeight);
        outputWidth = std::max(1, static_cast<int>(std::round(outputWidth * scale)));
        outputHeight = std::max(1, static_cast<int>(std::round(outputHeight * scale)));
    }
    const std::size_t bytesPerFrame = static_cast<std::size_t>(outputWidth) *
        outputHeight * 4u;
    const int selectedFrameCount = stillOnly ? 1 : std::min(info.frameCount, static_cast<int>(
        std::max<std::size_t>(1u, kWidgetAnimationGpuBytes /
            std::max<std::size_t>(1u, bytesPerFrame))));

    state->width = outputWidth;
    state->height = outputHeight;
    state->frames.reserve(static_cast<std::size_t>(selectedFrameCount));
    state->durationsMs.reserve(static_cast<std::size_t>(selectedFrameCount));

    int keepCursor = 0;
    int durationAccum = 0;
    bool holding = false;
    std::vector<std::uint8_t> held(bytesPerFrame);

    const bool streamed = nxui::gif::decode(
        bytes.data(), bytes.size(),
        [&](const std::uint8_t* rgba, int width, int height, int delayMs, int index) {
            if (state->cancelled.load())
                return false;
            if (stillOnly) {
                if (index > 0)
                    return false;
            } else if (keepCursor >= selectedFrameCount) {
                return false;
            }

            const int sourceFrame = keepCursor * info.frameCount / selectedFrameCount;
            const int nextSourceFrame = (keepCursor + 1) * info.frameCount / selectedFrameCount;

            if (index == sourceFrame) {
                if (outputWidth == width && outputHeight == height) {
                    std::copy_n(rgba, bytesPerFrame, held.data());
                } else {
                    for (int y = 0; y < outputHeight; ++y) {
                        const int sourceY = y * height / outputHeight;
                        for (int x = 0; x < outputWidth; ++x) {
                            const int sourceX = x * width / outputWidth;
                            const auto* pixel = rgba +
                                (static_cast<std::size_t>(sourceY) * width + sourceX) * 4u;
                            auto* target = held.data() +
                                (static_cast<std::size_t>(y) * outputWidth + x) * 4u;
                            std::copy_n(pixel, 4, target);
                        }
                    }
                }
                durationAccum = delayMs;
                holding = true;
            } else if (holding && index > sourceFrame && index < nextSourceFrame) {
                durationAccum += delayMs;
            }

            if (holding && (index + 1 >= nextSourceFrame || stillOnly)) {
                state->frames.push_back(held);
                state->durationsMs.push_back(std::max(20, durationAccum));
                ++keepCursor;
                holding = false;
                durationAccum = 0;
                if (stillOnly || keepCursor >= selectedFrameCount)
                    return false;
            }
            return true;
        });

    if (!streamed || state->frames.empty() || state->cancelled.load()) {
        state->frames.clear();
        state->durationsMs.clear();
        if (!streamed && !state->cancelled.load())
            DebugLog::log("[widget-gif] decode failed path=%s", path.c_str());
    }
    state->decodeMilliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - started).count();
}

// Same as decodeWidgetGif for WebP (still or animated): frames picked evenly to
// fit kWidgetAnimationGpuBytes, scaled to kWidgetAnimationMaximumSide.
void decodeWidgetWebp(const std::string& path,
                      const std::shared_ptr<WidgetGifDecodeState>& state) {
    if (!state || state->cancelled.load()) return;
    const auto started = std::chrono::steady_clock::now();
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input.is_open()) return;
    const std::streamoff size = input.tellg();
    if (size <= 0 || size > static_cast<std::streamoff>(64u * 1024u * 1024u)) return;
    input.seekg(0, std::ios::beg);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    if (!input.read(reinterpret_cast<char*>(bytes.data()),
                    static_cast<std::streamsize>(bytes.size())) ||
        state->cancelled.load())
        return;

    WebPAnimDecoderOptions options;
    if (!WebPAnimDecoderOptionsInit(&options)) return;
    options.color_mode = MODE_RGBA;
    const WebPData data{bytes.data(), bytes.size()};
    WebPAnimDecoder* decoder = WebPAnimDecoderNew(&data, &options);
    if (!decoder) {
        DebugLog::log("[widget-webp] decode failed path=%s", path.c_str());
        return;
    }
    WebPAnimInfo info;
    constexpr int kHardMaxSide = 2048;
    if (!WebPAnimDecoderGetInfo(decoder, &info) || info.canvas_width == 0 ||
        info.canvas_height == 0 || info.canvas_width > kHardMaxSide ||
        info.canvas_height > kHardMaxSide) {
        DebugLog::log("[widget-webp] refused path=%s", path.c_str());
        WebPAnimDecoderDelete(decoder);
        return;
    }

    const int width = static_cast<int>(info.canvas_width);
    const int height = static_cast<int>(info.canvas_height);
    int outputWidth = width, outputHeight = height;
    if (outputWidth > kWidgetAnimationMaximumSide || outputHeight > kWidgetAnimationMaximumSide) {
        const float scale = std::min(
            static_cast<float>(kWidgetAnimationMaximumSide) / outputWidth,
            static_cast<float>(kWidgetAnimationMaximumSide) / outputHeight);
        outputWidth = std::max(1, static_cast<int>(std::round(outputWidth * scale)));
        outputHeight = std::max(1, static_cast<int>(std::round(outputHeight * scale)));
    }
    const std::size_t bytesPerFrame = static_cast<std::size_t>(outputWidth) * outputHeight * 4u;
    const std::size_t frameCount = std::max<std::size_t>(1u, info.frame_count);
    const std::size_t keep = std::min(frameCount, std::max<std::size_t>(
        1u, kWidgetAnimationGpuBytes / bytesPerFrame));
    state->width = outputWidth;
    state->height = outputHeight;
    state->frames.reserve(keep);
    state->durationsMs.reserve(keep);

    int previousTimestamp = 0;
    for (std::size_t index = 0; WebPAnimDecoderHasMoreFrames(decoder); ++index) {
        if (state->cancelled.load()) break;
        std::uint8_t* rgba = nullptr;
        int timestamp = 0;
        if (!WebPAnimDecoderGetNext(decoder, &rgba, &timestamp) || !rgba) break;
        const int durationMs = std::max(1, timestamp - previousTimestamp);
        previousTimestamp = timestamp;
        const std::size_t picked = state->frames.size();
        if (picked >= keep || index != picked * frameCount / keep) {
            if (!state->durationsMs.empty()) state->durationsMs.back() += durationMs;
            continue;
        }
        std::vector<std::uint8_t> pixels(bytesPerFrame);
        for (int y = 0; y < outputHeight; ++y) {
            const int sourceY = y * height / outputHeight;
            for (int x = 0; x < outputWidth; ++x) {
                const int sourceX = x * width / outputWidth;
                std::copy_n(rgba + (static_cast<std::size_t>(sourceY) * width + sourceX) * 4u, 4,
                            pixels.data() + (static_cast<std::size_t>(y) * outputWidth + x) * 4u);
            }
        }
        state->frames.push_back(std::move(pixels));
        state->durationsMs.push_back(durationMs);
    }
    WebPAnimDecoderDelete(decoder);

    if (state->cancelled.load()) {
        state->frames.clear();
        state->durationsMs.clear();
    }
    state->decodeMilliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - started).count();
}

} // namespace


GlossyIcon::GlossyIcon() {
    m_animScale.setImmediate(0.f);
    m_appearOpacity.setImmediate(0.f);
    m_focusScale.setImmediate(1.f);
    m_focusGlow.setImmediate(0.f);
    m_jiggleAmount.setImmediate(0.f);
    setCornerRadius(16.f);
    setPadding(8.f);
    setLiquidGlassEnabled(true);
    setBlurEnabled(false);
}

GlossyIcon::~GlossyIcon() {
    if (m_widgetGifDecode)
        m_widgetGifDecode->cancelled.store(true);
    // A mid-unwrap grid refresh used to destroy the icon before onDone ran,
    // leaving the title wrapped and looking like the A press was cancelled.
    completeGiftUnwrapNow();
}

void GlossyIcon::setWidget(const switchu::widgets::WidgetFace& face,
                           const switchu::widgets::FaceLive* live,
                           const std::string& picturePath, const std::string& logoPath) {
    m_face = face;
    m_faceLive = live;
    m_widgetColumns = std::max(1, face.columns);
    m_widgetRows = std::max(1, face.rows);
    // Sharp at the size it shows: ~256 px a cell from three cells on.
    const int side = std::clamp(256 * std::max(m_widgetColumns, m_widgetRows),
                                kWidgetImageMaximumSide, kWidgetImageMaximumSide * 2);
    if (picturePath == m_widgetAssetPath && logoPath == m_widgetLogoPath && side <= m_widgetAssetSide)
        return;
    unloadWidgetImageAsset();
    m_widgetAssetPath = picturePath;
    m_widgetLogoPath = logoPath;
    m_widgetAssetSide = side;
}

const switchu::widgets::WidgetFace& GlossyIcon::widgetFaceNow() {
    m_face.columns = m_widgetColumns;
    m_face.rows = m_widgetRows;
    m_face.picture = m_widgetExternalTexture ? m_widgetExternalTexture
        : m_widgetAnimation.hasFrames() ? m_widgetAnimation.currentFrame() : m_widgetTexture.get();
    m_face.logo = m_widgetExternalLogo ? m_widgetExternalLogo : m_widgetLogoTexture.get();
    m_face.loading = !m_widgetAssetPath.empty()
        && (isWidgetImageAssetLoading() || !m_widgetAssetLoadAttempted);
    m_face.accent = m_loadingColor;
    m_face.light = m_themeMode == nxui::ThemeMode::Light;
    m_face.poster = m_posterFrame;
    return m_face;
}

bool GlossyIcon::isWidgetImageAssetLoaded() const {
    return m_widgetAnimation.hasFrames() ||
           (m_widgetTexture && m_widgetTexture->valid());
}

bool GlossyIcon::startWidgetImageAssetLoad(nxui::ThreadPool& threadPool,
                                           nxui::GpuDevice& gpu,
                                           nxui::Renderer& renderer) {
    if (m_widgetAssetPath.empty() || isWidgetImageAssetLoaded() ||
        isWidgetImageAssetLoading())
        return false;
    m_widgetAssetLoadAttempted = true;
    m_widgetGifUploadIndex = 0;
    auto state = std::make_shared<WidgetGifDecodeState>();
    const bool webp = hasWebpExtension(m_widgetAssetPath);
    state->staticImage = !webp && !hasGifExtension(m_widgetAssetPath);
    m_widgetGifDecode = state;
    const std::string path = m_widgetAssetPath;
    m_widgetGifDecodeFuture = threadPool.submit([state, path, webp, side = m_widgetAssetSide, logo = m_widgetLogoPath]() {
        if (state->staticImage)
            decodeWidgetStaticImage(path, logo, side, state);
        else if (webp)
            decodeWidgetWebp(path, state);
        else
            decodeWidgetGif(path, state);
    });
    return true;
}

bool GlossyIcon::pollWidgetImageAssetLoad(nxui::GpuDevice& gpu,
                                          nxui::Renderer& renderer) {
    if (!m_widgetGifDecode) return false;
    if (m_widgetGifDecodeFuture.valid()) {
        if (m_widgetGifDecodeFuture.wait_for(std::chrono::seconds(0)) !=
            std::future_status::ready)
            return false;
        try {
            m_widgetGifDecodeFuture.get();
            DebugLog::log("[widget-gif] decoded frames=%d size=%dx%d in %ldms path=%s",
                          static_cast<int>(m_widgetGifDecode->frames.size()),
                          m_widgetGifDecode->width, m_widgetGifDecode->height,
                          m_widgetGifDecode->decodeMilliseconds,
                          m_widgetAssetPath.c_str());
        } catch (...) {
            m_widgetGifDecode->cancelled.store(true);
        }
    }

    auto state = m_widgetGifDecode;
    if (state->cancelled.load() || state->frames.empty() ||
        state->width <= 0 || state->height <= 0) {
        m_widgetGifDecode.reset();
        m_widgetGifUploadIndex = 0;
        return false;
    }
    if (m_widgetGifUploadIndex >= state->frames.size()) {
        m_widgetGifDecode.reset();
        m_widgetGifUploadIndex = 0;
        return false;
    }

    if (state->staticImage) {
        auto texture = std::make_unique<nxui::Texture>();
        if (texture->loadFromPixels(gpu, renderer, state->frames.front().data(),
                                    state->width, state->height))
            m_widgetTexture = std::move(texture);
        if (!state->logo.empty()) {
            auto logo = std::make_unique<nxui::Texture>();
            if (logo->loadFromPixels(gpu, renderer, state->logo.data(), state->logoWidth, state->logoHeight))
                m_widgetLogoTexture = std::move(logo);
        }
        m_widgetGifDecode.reset();
        m_widgetGifUploadIndex = 0;
        return true;
    }

    const std::size_t index = m_widgetGifUploadIndex;
    const bool uploaded = m_widgetAnimation.appendFrame(
        gpu, renderer, state->frames[index].data(),
        state->width, state->height, state->durationsMs[index]);
    if (!uploaded) {
        state->cancelled.store(true);
        m_widgetGifDecode.reset();
        m_widgetGifUploadIndex = 0;
        return false;
    }
    ++m_widgetGifUploadIndex;
    if (m_widgetGifUploadIndex >= state->frames.size()) {
        DebugLog::log("[widget-gif] upload complete frames=%d path=%s",
                      static_cast<int>(state->frames.size()),
                      m_widgetAssetPath.c_str());
        m_widgetGifDecode.reset();
        m_widgetGifUploadIndex = 0;
    }
    return true;
}

bool GlossyIcon::isWidgetImageAssetLoading() const {
    return static_cast<bool>(m_widgetGifDecode);
}

void GlossyIcon::allowWidgetImageAssetRetry() {
    if (!isWidgetImageAssetLoading())
        m_widgetAssetLoadAttempted = false;
}

bool GlossyIcon::unloadWidgetImageAsset() {
    const bool hadGpuAsset = isWidgetImageAssetLoaded();
    if (m_widgetGifDecode)
        m_widgetGifDecode->cancelled.store(true);
    m_widgetGifDecode.reset();
    m_widgetGifDecodeFuture = {};
    m_widgetGifUploadIndex = 0;
    m_widgetAnimation.clear();
    m_widgetTexture.reset();
    m_widgetExternalTexture = nullptr;
    m_widgetLogoTexture.reset();
    m_widgetExternalLogo = nullptr;
    m_widgetAssetLoadAttempted = false;
    return hadGpuAsset;
}

void GlossyIcon::copyWidgetPresentationFrom(GlossyIcon& source) {
    m_entryKind = source.m_entryKind;
    m_folderPreviewCount = source.m_folderPreviewCount;
    m_folderVisualSeed = source.m_folderVisualSeed;
    m_folderColorIndex = source.m_folderColorIndex;
    m_folderStyleIndex = source.m_folderStyleIndex;
    m_folderShowCover = source.m_folderShowCover;
    m_folderCover = source.m_folderCover;
    m_folderCoverIsPoster = source.m_folderCoverIsPoster;
    m_folderPeekComposite = source.m_folderPeekComposite;
    m_folderPeeks = source.m_folderPeeks;
    m_folderPeekCount = source.m_folderPeekCount;
    m_folderPeekColumns = source.m_folderPeekColumns;
    m_folderPeekRows = source.m_folderPeekRows;
    m_folderCoverTitleId = source.m_folderCoverTitleId;
    m_themeMode = source.m_themeMode;
    m_face = source.m_face;
    m_faceLive = source.m_faceLive;
    m_widgetColumns = source.m_widgetColumns;
    m_widgetRows = source.m_widgetRows;
    m_wideGameHero = source.m_wideGameHero;
    m_wideGameLogo = source.m_wideGameLogo;
    m_tallGamePoster = source.m_tallGamePoster;
    m_widgetExternalTexture = source.m_widgetAnimation.hasFrames()
        ? source.m_widgetAnimation.currentFrame()
        : source.m_widgetTexture.get();
    m_widgetExternalLogo = source.m_widgetLogoTexture.get();
    m_font = source.m_font;
    m_loadingColor = source.m_loadingColor;
    m_tex = source.m_tex;
    setBaseColor(source.baseColor());
}

void GlossyIcon::onFocusGained() {
    m_focused = true;
    m_focusScale.set(kFocusScale, 0.18f, nxui::Easing::outBack);
    m_focusGlow.set(1.f, 0.16f, nxui::Easing::outCubic);
}

void GlossyIcon::onFocusLost() {
    m_focused = false;
    m_focusScale.set(1.f, 0.20f, nxui::Easing::outCubic);
    m_focusGlow.set(0.f, 0.16f, nxui::Easing::outCubic);
}

void GlossyIcon::startAppear(float delay, float fadeSeconds) {
    m_appearDelay = delay;
    m_appearFadeSeconds = fadeSeconds;
    m_appearTimer = 0.f;
    m_appearing   = true;
    m_disappearing = false;
    m_animScale.setImmediate(0.f);
    m_appearOpacity.setImmediate(0.f);
}

void GlossyIcon::startDisappear(const nxui::Rect& target, float delay, float dur) {
    m_appearing = false;
    m_disappearing = true;
    m_appearOrigin = target;
    m_hasAppearOrigin = true;
    m_animScale.set(0.f, dur, nxui::Easing::inCubic, delay);
    m_appearOpacity.set(0.f, dur, nxui::Easing::inCubic, delay);
}

void GlossyIcon::startGlideFrom(const nxui::Rect& from, float dur) {
    // Reuse the appear-origin plumbing: while an origin is armed the tile keeps
    // its full scale and simply lerps from that rect to its slot, so forcing the
    // opacity to 1 makes it a pure translation.
    m_appearing = false;
    m_disappearing = false;
    m_appearDelay = 0.f;
    m_appearTimer = 0.f;
    m_appearOrigin = from;
    m_hasAppearOrigin = true;
    m_appearOpacity.setImmediate(1.f);
    m_animScale.setImmediate(0.f);
    m_animScale.set(1.f, dur, nxui::Easing::outCubic);
}

void GlossyIcon::forceVisible() {
    m_appearing = false;
    m_disappearing = false;
    m_hasAppearOrigin = false;
    m_appearDelay = 0.f;
    m_appearTimer = 0.f;
    m_animScale.setImmediate(1.f);
    m_appearOpacity.setImmediate(1.f);
}

void GlossyIcon::setJiggle(bool on, float phaseSeed) {
    if (on && !m_jiggle)
        m_jigglePhase = 0.f;
    m_jiggle = on;
    m_jiggleSeed = phaseSeed;
    if (!on)
        m_jigglePulseRemain = 0.f;
    m_jiggleAmount.set(on ? 1.f : 0.f, 0.18f, nxui::Easing::outCubic);
}

void GlossyIcon::pulseJiggle(float seconds, float phaseSeed) {
    setJiggle(true, phaseSeed);
    m_jigglePulseRemain = std::max(0.05f, seconds);
}

void GlossyIcon::startGiftUnwrap(nxui::VoidCallback onDone,
                                 nxui::VoidCallback onBurst) {
    if (m_giftUnwrapActive)
        return;
    m_giftUnwrapActive = true;
    m_giftUnwrapRevealed = false;
    m_giftUnwrapBurstSpawned = false;
    m_giftUnwrapT = 0.f;
    m_giftFlash = 0.f;
    m_giftParticles.clear();
    m_onGiftUnwrapDone = std::move(onDone);
    m_onGiftUnwrapBurst = std::move(onBurst);
    // Same jiggle as non-focused tiles in move mode — gift only.
    setJiggle(true, 0.37f);
}

void GlossyIcon::completeGiftUnwrapNow() {
    if (!m_giftUnwrapActive)
        return;
    if (!m_giftUnwrapBurstSpawned && m_onGiftUnwrapBurst) {
        auto burst = std::move(m_onGiftUnwrapBurst);
        m_onGiftUnwrapBurst = {};
        burst();
    } else {
        m_onGiftUnwrapBurst = {};
    }
    if (!m_giftUnwrapRevealed && m_onGiftUnwrapDone) {
        auto cb = std::move(m_onGiftUnwrapDone);
        m_onGiftUnwrapDone = {};
        m_giftUnwrapRevealed = true;
        cb();
    } else {
        m_onGiftUnwrapDone = {};
    }
    m_giftUnwrapActive = false;
    m_giftUnwrapBurstSpawned = false;
    m_giftFlash = 0.f;
    m_giftParticles.clear();
    setJiggle(false);
}

nxui::Rect GlossyIcon::cartridgeLabel(const nxui::Rect& body) {
    const float margin = body.width * 0.0926f;
    const float side = body.width - margin * 2.f;
    return {body.x + margin, body.y + body.width * 0.1667f, side, side};
}

// Our own shell: a grip on top, a bed for the icon and three ribs at the foot,
// all on its middle line.
void GlossyIcon::drawCartridgeBody(nxui::Renderer& ren, const nxui::Rect& b, float light) const {
    const float u = b.width / 108.f;
    const float a = m_opacity * std::min(1.f, m_cartridge);
    const auto grey = [&](float v, float alpha = 1.f) {
        return nxui::Color(v * light, v * light, v * 1.04f * light, alpha * a);
    };
    ren.drawRoundedGradient(b, grey(0.31f), grey(0.23f), cornerRadius());
    ren.drawRoundedRectOutline(b, grey(0.52f), cornerRadius(), std::max(1.f, 1.1f * u));
    const float mid = b.center().x;
    const auto groove = [&](float width, float y, float height) {
        ren.drawRoundedRect({mid - width * 0.5f * u, y, width * u, height * u}, grey(0.14f),
                            height * 0.5f * u);
    };
    groove(30.f, b.y + 7.f * u, 4.f);
    for (int i = 0; i < 3; ++i)
        groove(43.f, b.bottom() - (24.f - i * 6.f) * u, 2.4f);
    ren.drawRoundedRect(cartridgeLabel(b).expanded(2.5f * u), grey(0.14f), 9.f * u);
}

void GlossyIcon::onContentUpdate(float dt) {
    const nxui::Vec2 left = m_leanTarget - m_lean;
    if (left.x != 0.f || left.y != 0.f) {
        m_lean += left * (1.f - std::exp(-dt * 13.f));
        if (std::abs(left.x) + std::abs(left.y) < 0.002f)
            m_lean = m_leanTarget;
    }
    if (m_appearing) {
        m_appearTimer += dt;
        if (m_appearTimer >= m_appearDelay) {
            m_appearing = false;
            m_animScale.set(1.f, 0.4f, nxui::Easing::outExpo);
            m_appearOpacity.set(1.f, m_appearFadeSeconds,
                                m_appearFadeSeconds > 0.3f ? nxui::Easing::outCubic
                                                           : nxui::Easing::outExpo);
        }
    }
    if (!m_motionPaused)
        m_suspendPulse += dt * 2.8f;
    if (!m_motionPaused && m_entryKind == GridEntryKind::Widget && m_widgetAnimation.hasFrames())
        m_widgetAnimation.update(dt, true);
    if (!m_motionPaused && (m_jiggle || m_jiggleAmount.value() > 0.001f))
        m_jigglePhase += dt;

    if (m_jigglePulseRemain > 0.f) {
        m_jigglePulseRemain -= dt;
        if (m_jigglePulseRemain <= 0.f) {
            m_jigglePulseRemain = 0.f;
            // Don't kill an in-progress gift wiggle that still owns jiggle.
            if (!(m_giftUnwrapActive && !m_giftUnwrapRevealed))
                setJiggle(false);
        }
    }

    if (m_giftFlash > 0.f)
        m_giftFlash = std::max(0.f, m_giftFlash - dt * 2.4f);

    if (m_giftUnwrapActive && !m_motionPaused) {
        constexpr float kBurstAt = 0.48f;
        constexpr float kRevealAt = 0.62f;
        constexpr float kDoneAt = 1.55f;
        m_giftUnwrapT += dt;

        if (!m_giftUnwrapBurstSpawned && m_giftUnwrapT >= kBurstAt) {
            m_giftUnwrapBurstSpawned = true;
            m_giftFlash = 1.f;
            setJiggle(false);
            if (m_onGiftUnwrapBurst) {
                auto burst = std::move(m_onGiftUnwrapBurst);
                m_onGiftUnwrapBurst = {};
                burst();
            }

            // Screen-filling burst — offsets from tile centre in layout px.
            const nxui::Color kConfetti[] = {
                {0.95f, 0.28f, 0.32f, 1.f},
                {0.98f, 0.78f, 0.22f, 1.f},
                {0.28f, 0.72f, 0.95f, 1.f},
                {0.42f, 0.88f, 0.45f, 1.f},
                {0.95f, 0.48f, 0.82f, 1.f},
                {1.00f, 1.00f, 1.00f, 1.f},
                {0.98f, 0.55f, 0.18f, 1.f},
                {0.55f, 0.40f, 0.98f, 1.f},
            };
            constexpr int kCount = 72;
            m_giftParticles.reserve(kCount);
            for (int i = 0; i < kCount; ++i) {
                GiftParticle p;
                const float t = static_cast<float>(i) / static_cast<float>(kCount);
                const float ang = t * 6.28318f
                    + 0.55f * std::sin(static_cast<float>(i) * 1.7f);
                // Fast ring + slower outer spray so pieces cross most of HOME.
                const float ring = (i % 3 == 0) ? 1.35f : 1.f;
                const float speed = (420.f + 480.f * std::fabs(std::sin(i * 2.1f + 0.4f))) * ring;
                p.x = 0.f;
                p.y = 0.f;
                p.vx = std::cos(ang) * speed;
                p.vy = std::sin(ang) * speed - 160.f
                    - 120.f * std::fabs(std::cos(i * 0.8f));
                p.maxLife = 0.85f + 0.55f * std::fabs(std::sin(i * 0.9f));
                p.life = p.maxLife;
                p.size = 7.f + 12.f * std::fabs(std::sin(i * 1.3f));
                p.spin = (std::sin(i * 2.7f) >= 0.f ? 1.f : -1.f)
                    * (10.f + 14.f * std::fabs(std::cos(i * 1.1f)));
                p.angle = ang;
                p.color = kConfetti[i % 8];
                m_giftParticles.push_back(p);
            }
        }

        for (auto& p : m_giftParticles) {
            if (p.life <= 0.f)
                continue;
            p.life -= dt;
            p.x += p.vx * dt;
            p.y += p.vy * dt;
            p.vy += 520.f * dt;
            p.vx *= (1.f - 0.35f * dt); // slight air drag
            p.angle += p.spin * dt;
        }

        if (!m_giftUnwrapRevealed && m_giftUnwrapT >= kRevealAt) {
            m_giftUnwrapRevealed = true;
            if (m_onGiftUnwrapDone) {
                auto cb = std::move(m_onGiftUnwrapDone);
                m_onGiftUnwrapDone = {};
                cb();
            }
        }
        if (m_giftUnwrapT >= kDoneAt) {
            m_giftUnwrapActive = false;
            m_giftUnwrapBurstSpawned = false;
            m_giftFlash = 0.f;
            m_giftParticles.clear();
        }
    }
}

void GlossyIcon::onRender(nxui::Renderer& ren) {
    float externalScale = scale();
    float focusS = m_focusScale.value();
    float appear = m_animScale.value();
    float a = m_appearOpacity.value();

    nxui::Rect savedRect = m_rect;
    nxui::Rect base = savedRect;
    float s;
    if (m_hasAppearOrigin) {
        if (appear >= 0.999f && !m_disappearing)
            m_hasAppearOrigin = false;
        base = nxui::Rect::lerp(m_appearOrigin, savedRect, appear);
        s = externalScale * focusS;
    } else {
        s = appear * externalScale * focusS;
    }
    if (s < 0.01f || a < 0.01f) return;

    nxui::Rect drawRect = base;
    if (std::abs(s - 1.f) > 0.001f) {
        float w = base.width * s;
        float h = base.height * s;
        drawRect.x = base.x + (base.width - w) * 0.5f;
        drawRect.y = base.y + (base.height - h) * 0.5f;
        drawRect.width = w;
        drawRect.height = h;
    }

    const float jig = m_jiggleAmount.value();
    if (jig > 0.001f) {
        // Identical to move-mode adjacent-tile jiggle (gift only — no neighbors).
        const float p = m_jigglePhase;
        const float sq = std::sin(p * 10.2f + m_jiggleSeed * 2.3f);
        const float jw = drawRect.width  * (1.f + 0.012f * jig * sq);
        const float jh = drawRect.height * (1.f - 0.012f * jig * sq);
        drawRect.x += (drawRect.width  - jw) * 0.5f
                    + 2.2f * jig * std::sin(p * 9.0f  + m_jiggleSeed);
        drawRect.y += (drawRect.height - jh) * 0.5f
                    + 1.8f * jig * std::sin(p * 11.3f + m_jiggleSeed * 1.7f);
        drawRect.width  = jw;
        drawRect.height = jh;
    }

    // Big pop right as the wrap bursts.
    if (m_giftUnwrapActive && !m_giftUnwrapRevealed && m_giftUnwrapT >= 0.42f) {
        const float u = std::clamp((m_giftUnwrapT - 0.42f) / 0.20f, 0.f, 1.f);
        const float pop = 1.f + 0.48f * std::sin(u * 3.14159f);
        const float pw = drawRect.width * pop;
        const float ph = drawRect.height * pop;
        drawRect.x += (drawRect.width - pw) * 0.5f;
        drawRect.y += (drawRect.height - ph) * 0.5f;
        drawRect.width = pw;
        drawRect.height = ph;
    }

    if (drawRect.x != savedRect.x || drawRect.y != savedRect.y ||
        drawRect.width != savedRect.width || drawRect.height != savedRect.height) {
        m_rect = drawRect;
    }
    setScale(1.f);
    float savedShade = liquidGlassShade();
    // Gift art should stay bright — skip the dimmed "not launchable" glass shade.
    setLiquidGlassShade((m_notLaunchable && !m_gifted) ? 0.58f : 0.0f);

    float savedOp = m_opacity;
    m_opacity = a * savedOp;

    // Turned: everything from here to endTilt(), its edge first.
    const nxui::Vec2 angles{m_turn + m_lean.x, m_lean.y};
    const bool turned = std::abs(angles.x) + std::abs(angles.y) > 0.001f;
    const float cart = std::clamp(m_cartridge, 0.f, 1.f);
    m_light = turned && cart > 0.f ? 1.f - 0.3f * std::abs(std::sin(angles.x)) : 1.f;
    if (turned) {
        ren.beginTilt({drawRect.center(), angles});
        const nxui::Color shell(0.27f, 0.27f, 0.28f, 1.f);
        const nxui::Color glass = nxui::Color::lerp(baseColor().withAlpha(1.f), shell, 0.45f);
        ren.drawTiltSides(drawRect, cornerRadius(),
                          nxui::lerpf(10.f, drawRect.width * kCartridgeDepth, cart),
                          nxui::Color::lerp(glass, shell, cart).withAlpha(m_opacity));
    }

    ren.drawRoundedRect({drawRect.x + 1.f, drawRect.y + 6.f,
                         drawRect.width, drawRect.height},
                        nxui::Color(0.02f, 0.04f, 0.06f,
                                    (m_entryKind == GridEntryKind::Empty ? 0.12f : 0.20f) * m_opacity),
                        cornerRadius() + 1.f);

    // Portrait: empty cells must stay see-through so wara-wara passes behind
    // the plate. Liquid-glass capture UVs smear under orthoPortrait; skip the
    // acrylic path and draw a light translucent plate onto the live FB.
    const bool portraitLayout =
        ren.layoutOrientation() == nxui::DisplayOrientation::Rot90
        || ren.layoutOrientation() == nxui::DisplayOrientation::Rot270;
    const bool emptyPortraitPassThrough =
        m_entryKind == GridEntryKind::Empty && portraitLayout;
    const bool savedLg = liquidGlassEnabled();
    const bool savedLgShader = liquidGlassShaderEnabled();
    if (emptyPortraitPassThrough) {
        setLiquidGlassEnabled(false);
        setLiquidGlassShaderEnabled(false);
        const nxui::Color plate = baseColor().withAlpha(
            std::min(0.22f, std::max(0.10f, baseColor().a)) * m_opacity);
        ren.drawRoundedRect(drawRect, plate, cornerRadius());
        if (borderColor().a > 0.01f)
            ren.drawRoundedRectOutline(drawRect,
                borderColor().withAlpha(borderColor().a * 0.80f * m_opacity),
                cornerRadius(), std::max(1.f, borderWidth()));
        if (highlightColor().a > 0.01f)
            ren.drawRoundedRectOutline(drawRect.shrunk(1.f),
                highlightColor().withAlpha(highlightColor().a * 0.55f * m_opacity),
                std::max(0.f, cornerRadius() - 1.f), 1.f);
    } else if (cart > 0.f) {
        // The tile's art shrinks into the label as the shell closes around it.
        if (cart < 1.f)
            nxui::GlassPanel::onRender(ren);
        drawCartridgeBody(ren, drawRect, m_light);
        const float radius = cornerRadius();
        // (the art of a tile keeps 8 px from its edge)
        const nxui::Rect label = cartridgeLabel(drawRect);
        m_rect = nxui::Rect::lerp(drawRect, label.expanded(8.f), cart);
        setCornerRadius(nxui::lerpf(radius, label.width * 0.07f + 3.f, cart));
        onContentRender(ren);
        if (m_notLaunchable)
            ren.drawRoundedRect(label, nxui::Color(0.f, 0.f, 0.f, 0.38f * cart * m_opacity),
                                label.width * 0.07f);
        m_rect = drawRect;
        setCornerRadius(radius);
    } else {
        nxui::GlassWidget::onRender(ren);
    }

    const float cx = drawRect.x + drawRect.width * 0.5f;
    const float cy = drawRect.y + drawRect.height * 0.5f;

    // Expanding flash ring at the burst — sells the "pop".
    if (m_giftFlash > 0.01f) {
        const float flashT = 1.f - m_giftFlash;
        const float ringR = std::max(drawRect.width, drawRect.height)
            * (0.35f + 1.8f * flashT);
        const float ringA = 0.55f * m_giftFlash * a;
        ren.drawCircle({cx, cy}, ringR,
                       nxui::Color::white().withAlpha(ringA * 0.22f));
        ren.drawRoundedRectOutline(
            {cx - ringR, cy - ringR, ringR * 2.f, ringR * 2.f},
            nxui::Color(1.f, 0.92f, 0.55f, ringA),
            ringR, std::max(2.f, 5.f * m_giftFlash));
    }

    // Confetti rides above the tile and sprays across HOME.
    if (!m_giftParticles.empty()) {
        for (std::size_t i = 0; i < m_giftParticles.size(); ++i) {
            const auto& p = m_giftParticles[i];
            if (p.life <= 0.f)
                continue;
            const float fade = std::clamp(p.life / std::max(0.001f, p.maxLife), 0.f, 1.f);
            // Hold solid longer, then drop off — reads better at distance.
            const float alpha = std::min(1.f, fade * 1.35f) * a;
            const float px = cx + p.x;
            const float py = cy + p.y;
            const nxui::Color col = p.color.withAlpha(p.color.a * alpha);
            if ((i % 4) == 0) {
                ren.drawCircle({px, py}, p.size * 0.55f, col);
            } else {
                const float half = p.size * 0.5f;
                const float c = std::cos(p.angle);
                const float sAng = std::sin(p.angle);
                const float dx = c * half;
                const float dy = sAng * half;
                ren.drawRect({px - dx - 1.f, py - dy - 1.f,
                              p.size + 2.f, p.size * 0.45f + 1.f}, col);
                ren.drawRect({px - dy - 1.f, py + dx - 1.f,
                              p.size * 0.45f + 1.f, p.size + 2.f},
                             col.withAlpha(col.a * 0.9f));
            }
        }
    }

    m_opacity = savedOp;
    m_rect = savedRect;
    setLiquidGlassShade(savedShade);
    if (emptyPortraitPassThrough) {
        setLiquidGlassEnabled(savedLg);
        setLiquidGlassShaderEnabled(savedLgShader);
    }
    setScale(externalScale);

    nxui::Rect r = drawRect;
    float rad = cornerRadius();

    float focusGlow = m_focusGlow.value();
    if (focusGlow > 0.01f && s > 0.5f) {
        float breathe = 0.5f + 0.5f * std::sin(m_suspendPulse * 1.8f + 0.4f);
        nxui::Color focusColor = nxui::Color(0.65f, 0.90f, 1.f, (0.08f + 0.04f * breathe) * focusGlow * a);
        ren.drawRoundedRectOutline(r.expanded(5.f * focusGlow), focusColor,
                                   rad + 5.f, 2.f);
    }

    // The marks go on the art.
    const nxui::Rect face = cart > 0.f ? nxui::Rect::lerp(r, cartridgeLabel(r), cart) : r;
    if (m_isGameCard && !m_notLaunchable && s > 0.5f) {
        float badgeW = 66.f * s;
        float badgeH = 48.f * s;
        float badgeX = face.x + 1.f * s;
        float badgeY = face.y + 6.f * s;

        if (m_gameCardTex && m_gameCardTex->valid()) {
            float cardInset = 1.f * s;
            float maxW = badgeW - cardInset * 2;
            float maxH = badgeH - cardInset * 2;
            float aspect = (float)m_gameCardTex->width() / (float)m_gameCardTex->height();
            float texW = maxW;
            float texH = maxH;
            if (aspect > maxW / maxH) {
                texH = maxW / aspect;
            } else {
                texW = maxH * aspect;
            }
            float texX = badgeX + (badgeW - texW) * 0.5f;
            float texY = badgeY + (badgeH - texH) * 0.5f;
            ren.drawTextureRounded(m_gameCardTex, {texX, texY, texW, texH}, 2.f * s,
                                   nxui::Color::white().withAlpha(0.98f * a));
        } else {
            float cardInset = 4.f * s;
            ren.drawRoundedRect({badgeX + cardInset, badgeY + cardInset,
                                 badgeW - cardInset*2, badgeH - cardInset*2},
                                nxui::Color(0.95f, 0.75f, 0.2f, 0.9f * a), 2.f * s);
        }
    }

    if (m_suspended && s > 0.5f) {
        // Soft breathe so an open title reads clearly without looking like focus.
        const float pulse = 0.5f + 0.5f * std::sin(m_suspendPulse);
        const float outerAlpha = (0.28f + 0.42f * pulse) * a;
        const float innerAlpha = (0.55f + 0.35f * pulse) * a;
        const nxui::Color glow(0.20f, 0.92f, 0.50f, 1.f);

        ren.drawRoundedRectOutline(r.expanded(5.f * s),
                                   glow.withAlpha(outerAlpha * 0.55f),
                                   rad + 5.f * s, 4.5f * s);
        ren.drawRoundedRectOutline(r.expanded(2.f * s),
                                   glow.withAlpha(innerAlpha),
                                   rad + 2.f * s, 3.2f * s);

        float badgeSize = 28.f * s;
        float badgeX = face.right()  - badgeSize - 4.f * s;
        float badgeY = face.bottom() - badgeSize - 4.f * s;

        nxui::Vec2 badgeCenter = { badgeX + badgeSize * 0.5f, badgeY + badgeSize * 0.5f };
        ren.drawCircle(badgeCenter, badgeSize * 0.58f,
                       glow.withAlpha((0.20f + 0.25f * pulse) * a), 20);
        ren.drawCircle(badgeCenter, badgeSize * 0.5f,
                       nxui::Color(0.06f, 0.10f, 0.08f, 0.90f * a), 16);

        float triH = badgeSize * 0.45f;
        float triW = triH * 0.85f;
        nxui::Vec2 p1 = { badgeCenter.x - triW * 0.35f, badgeCenter.y - triH * 0.5f };
        nxui::Vec2 p2 = { badgeCenter.x - triW * 0.35f, badgeCenter.y + triH * 0.5f };
        nxui::Vec2 p3 = { badgeCenter.x + triW * 0.65f, badgeCenter.y };
        ren.drawTriangle(p1, p2, p3, glow.withAlpha(0.98f * a));
    }
    if (turned)
        ren.endTilt();
}

void GlossyIcon::onContentRender(nxui::Renderer& ren) {
    float s = scale();
    float rad = cornerRadius();

    nxui::Rect r = m_rect;
    if (s < 1.f) {
        float w = r.width  * s;
        float h = r.height * s;
        r.x += (r.width  - w) * 0.5f;
        r.y += (r.height - h) * 0.5f;
        r.width  = w;
        r.height = h;
    }

    if (m_gifted && m_entryKind == GridEntryKind::Application && !m_giftUnwrapRevealed) {
        const float a = m_opacity;
        const float rr = std::max(8.f, rad - 2.f * s);
        if (m_giftTex && m_giftTex->valid()) {
            // Contain the gift art inside the tile with a little inset.
            const float pad = std::max(4.f, 6.f * s);
            nxui::Rect dest{r.x + pad, r.y + pad, r.width - pad * 2.f, r.height - pad * 2.f};
            const float texAspect = static_cast<float>(m_giftTex->width()) /
                std::max(1.f, static_cast<float>(m_giftTex->height()));
            const float boxAspect = dest.width / std::max(1.f, dest.height);
            if (texAspect > boxAspect) {
                const float h = dest.width / texAspect;
                dest.y += (dest.height - h) * 0.5f;
                dest.height = h;
            } else {
                const float w = dest.height * texAspect;
                dest.x += (dest.width - w) * 0.5f;
                dest.width = w;
            }
            float giftA = a;
            if (m_giftUnwrapActive && m_giftUnwrapT >= 0.42f) {
                const float u = std::clamp((m_giftUnwrapT - 0.42f) / 0.20f, 0.f, 1.f);
                giftA *= 1.f - u;
            }
            ren.drawTexture(m_giftTex, dest, nxui::Color::white().withAlpha(giftA));
        } else {
            // Procedural fallback if the PNG failed to load.
            const nxui::Color box(0.95f, 0.78f, 0.22f, a);
            const nxui::Color ribbon(0.90f, 0.24f, 0.30f, a);
            ren.drawRoundedRect(r, box, rr);
            const float band = std::clamp(std::min(r.width, r.height) * 0.14f, 8.f, 18.f) * s;
            ren.drawRect({r.x + (r.width - band) * 0.5f, r.y, band, r.height}, ribbon);
            ren.drawRect({r.x, r.y + r.height * 0.28f - band * 0.5f, r.width, band}, ribbon);
        }
        return;
    }

    if (m_entryKind == GridEntryKind::Empty) {
        ren.drawRoundedRectOutline(r.shrunk(2.f * s),
                                   nxui::Color::white().withAlpha(0.42f * m_opacity),
                                   std::max(8.f, rad - 2.f * s), 1.5f * s);
        return;
    }

    if (m_entryKind == GridEntryKind::WidgetContinuation)
        return;

    if (m_entryKind == GridEntryKind::Widget) {
        if (!m_faceLive) return;
        switchu::widgets::drawWidgetFace(ren, widgetFaceNow(), *m_faceLive,
                                         r.shrunk(std::max(8.f, 10.f * s)),
                                         std::max(8.f, rad - 6.f), m_opacity);
        return;
    }

    // Landscape wide face: 2x1, 4x2 and the others of its group.
    const bool landscapeWideTile =
        switchu::widgets::isLandscapeWideGameTile(m_widgetColumns, m_widgetRows);
    // Tall poster face: 2x3 (and legacy 1x2). 2x2 / 1x1 always use the icon path.
    const bool tallPosterTile =
        switchu::widgets::isTallPosterGameTile(m_widgetColumns, m_widgetRows);

    // Folders always keep style chrome. Peeks, custom poster, and poster-wide
    // are drawn inside drawFolderStyle — never as a bare game-tile face.
    if (m_entryKind == GridEntryKind::Folder) {
        (void)landscapeWideTile;
        const int style = m_folderStyleIndex;
        const bool mosaic = style == switchu::folders::kFolderStyleClassic;
        const bool tallFolderPoster = tallPosterTile && m_folderCoverIsPoster
            && m_folderCover && m_folderCover->valid();
        const bool posterChrome = m_posterFrame || tallFolderPoster;
        // The classic folder draws its own silhouette and shadow: near full size.
        const float inset = (posterChrome ? 6.f : (mosaic ? 4.f : 8.f)) * s;
        switchu::folders::FolderStyleDrawArgs args;
        args.renderer = &ren;
        args.bounds = r.shrunk(inset);
        args.radius = std::max(12.f, rad - 2.f);
        args.scale = s;
        args.opacity = m_opacity;
        args.styleIndex = style;
        args.accent = switchu::folders::colorForIndex(m_folderColorIndex);
        args.themeMode = m_themeMode;
        args.font = m_font;
        args.title = &m_title;
        args.cover = m_folderCover;
        args.logo = m_folderLogo;
        args.peekCovers = m_folderPeeks;
        args.peekCoverCount = m_folderPeekCount;
        args.peekColumns = m_folderPeekColumns;
        args.peekRows = m_folderPeekRows;
        args.showCover = m_folderShowCover;
        args.focused = m_focused;
        // Grid: always keep the in-tile name (art reserved above). Single-row
        // poster tiles stay title-pill-only when art is present; empty ones
        // still get a centered name.
        const bool hasFolderArt =
            (m_folderCover && m_folderCover->valid())
            || m_folderPeekCount > 0
            || m_folderPeekComposite;
        args.drawName = !m_posterFrame || !hasFolderArt;
        args.posterAspect = posterChrome;
        args.coverIsFolderPoster = m_folderCoverIsPoster;
        args.coverIsPeekComposite = m_folderPeekComposite;
        // The row of wide covers: a landscape one fills its tile, as on a 2x1.
        const bool wideCover = r.width > r.height * 1.6f && m_folderCover && m_folderCover->valid()
            && m_folderCover->width() > m_folderCover->height() * 1.5f;
        args.tileColumns = wideCover ? 2 : m_widgetColumns;
        args.tileRows = m_widgetRows;
        switchu::folders::drawFolderStyle(args);
        return;
    }

    if (m_entryKind == GridEntryKind::Application && tallPosterTile) {
        const nxui::Rect card = r.shrunk(std::max(8.f, 10.f * s));
        const float contentRadius = std::max(8.f, rad - 5.f);
        // Prefer dedicated high-res game-artwork poster (same treatment as
        // 4x2 hero); fall back to streamer icon/poster while it loads.
        nxui::Texture* face = (m_tallGamePoster && m_tallGamePoster->valid())
            ? m_tallGamePoster
            : m_tex;
        if (face && face->valid()) {
            // Cover-fit so poster/icon aspect is never stretched into the cell.
            ren.drawTextureSubRounded(
                face, centeredCoverSource(*face, card), card,
                contentRadius, nxui::Color::white().withAlpha(m_opacity));
        } else {
            ren.drawRoundedRect(card,
                m_loadingColor.withAlpha(0.18f * m_opacity), contentRadius);
        }
        return;
    }

    // Single-row posters use m_tex; never draw landscape wide faces there.
    if (m_entryKind == GridEntryKind::Application && landscapeWideTile
        && !m_posterFrame) {
        const nxui::Rect card = r.shrunk(std::max(8.f, 10.f * s));
        const float contentRadius = std::max(8.f, rad - 5.f);
        const float cardAspect = card.width / std::max(1.f, card.height);
        const float thumbAspect = m_wideThumbSource.width
            / std::max(1.f, m_wideThumbSource.height);
        const bool wideThumbUsable = m_wideThumb && m_wideThumb->valid()
            && std::abs(cardAspect - thumbAspect) < thumbAspect * 0.2f;
        if (m_wideGameHero && m_wideGameHero->valid()) {
            ren.drawTextureSubRounded(
                m_wideGameHero, centeredCoverSource(*m_wideGameHero, card), card,
                contentRadius, nxui::Color::white().withAlpha(m_opacity));
        } else if (wideThumbUsable) {
            // Already a complete small card, logo included.
            ren.drawTextureSubRounded(m_wideThumb, m_wideThumbSource, card,
                contentRadius, nxui::Color::white().withAlpha(m_opacity));
        } else if (m_tex && m_tex->valid()) {
            ren.drawTextureSubRounded(
                m_tex, centeredCoverSource(*m_tex, card), card,
                contentRadius, nxui::Color::white().withAlpha(m_opacity));
        } else if (m_iconThumb && m_iconThumb->valid()) {
            const float cropped = m_iconThumbSource.height * card.height
                / std::max(1.f, card.width);
            ren.drawTextureSubRounded(m_iconThumb,
                {m_iconThumbSource.x, m_iconThumbSource.y
                     + (m_iconThumbSource.height - cropped) * 0.5f,
                 m_iconThumbSource.width, cropped},
                card, contentRadius, nxui::Color::white().withAlpha(m_opacity));
        } else {
            ren.drawRoundedRect(card,
                m_loadingColor.withAlpha(0.18f * m_opacity), contentRadius);
        }
        const nxui::Rect logoArea{card.x + 12.f * s,
                                  card.y + card.height * 0.58f,
                                  card.width * 0.58f,
                                  card.height * 0.32f};
        if (m_wideGameLogo && m_wideGameLogo->valid()) {
            const float aspect = static_cast<float>(m_wideGameLogo->width()) /
                std::max(1.f, static_cast<float>(m_wideGameLogo->height()));
            nxui::Rect logoRect = logoArea;
            if (aspect > logoArea.width / logoArea.height) {
                logoRect.height = logoArea.width / aspect;
                logoRect.y += (logoArea.height - logoRect.height) * 0.5f;
            } else {
                logoRect.width = logoArea.height * aspect;
            }
            ren.drawTexture(m_wideGameLogo, logoRect,
                            nxui::Color::white().withAlpha(0.98f * m_opacity));
        } else if (m_font && !m_title.empty()
                   && !(m_wideGameHero && m_wideGameHero->valid())
                   && !wideThumbUsable
                   && !(m_iconThumb && m_iconThumb->valid())
                   && !(m_tex && m_tex->valid())) {
            // Title fallback only on empty wide cards — never overlay hero/icon.
            const auto measured = m_font->measure(m_title);
            float textScale = 0.68f * s;
            if (measured.x > 0.f)
                textScale = std::min(textScale, logoArea.width / measured.x);
            ren.drawText(m_title,
                {logoArea.x, logoArea.y + (logoArea.height - measured.y * textScale) * 0.5f},
                m_font, nxui::Color::white().withAlpha(0.96f * m_opacity),
                textScale);
        }
        return;
    }

    // Wide tile of the one-row view (a 1x1 span in a long box).
    const bool wideRowTile = r.width > r.height * 1.6f;
    // Contain-fit: square icons stay square inside tall and wide tiles instead
    // of stretching to fill the cell.
    const auto fitted = [&](float width, float height) {
        nxui::Rect box = r.shrunk(8.f * s);
        if (width <= 0.f || height <= 0.f || box.width <= 0.f || box.height <= 0.f)
            return box;
        const float k = std::min(box.width / width, box.height / height);
        return nxui::Rect{box.x + (box.width - width * k) * 0.5f,
                          box.y + (box.height - height * k) * 0.5f, width * k, height * k};
    };

    if (!m_tex || !m_tex->valid()) {
        if (m_titleId == 0)
            return;

        if (wideRowTile && m_wideThumb && m_wideThumb->valid()) {
            ren.drawTextureSubRounded(m_wideThumb, m_wideThumbSource, r.shrunk(8.f * s),
                                      rad - 3.f, nxui::Color::white().withAlpha(m_opacity));
            return;
        }

        // Square small copy from the atlas. Poster frames keep the spinner: a
        // square cell does not belong in a tall face.
        if (m_iconThumb && m_iconThumb->valid() && !m_posterFrame) {
            nxui::Color tint = nxui::Color::white().withAlpha(m_opacity);
            if (m_notLaunchable) {
                tint.r = 0.80f;
                tint.g = 0.80f;
                tint.b = 0.80f;
            }
            tint = {tint.r * m_light, tint.g * m_light, tint.b * m_light, tint.a};
            ren.drawTextureSubRounded(m_iconThumb, m_iconThumbSource,
                                      wideRowTile ? fitted(1.f, 1.f) : r.shrunk(8.f * s),
                                      rad - 3.f, tint);
            return;
        }

        const nxui::Vec2 center{r.x + r.width * 0.5f, r.y + r.height * 0.5f};
        const float outerRadius = std::clamp(std::min(r.width, r.height) * 0.105f,
                                             8.f, 16.f) * s;
        const float innerRadius = outerRadius * 0.48f;
        constexpr int kSpokes = 10;
        constexpr float kStep = 6.28318530718f / (float)kSpokes;
        const float angleBase = m_suspendPulse * 2.8f;
        for (int i = 0; i < kSpokes; ++i) {
            const float angle = angleBase + kStep * (float)i;
            const float weight = 1.f - (float)i / (float)kSpokes;
            const nxui::Color color = m_loadingColor.withAlpha(
                (0.14f + 0.72f * weight) * m_opacity);
            ren.drawLine(
                {center.x + std::cos(angle) * innerRadius,
                 center.y + std::sin(angle) * innerRadius},
                {center.x + std::cos(angle) * outerRadius,
                 center.y + std::sin(angle) * outerRadius},
                color,
                std::max(1.f, (2.4f - 0.9f * ((float)i / (float)kSpokes)) * s));
        }
        return;
    }

    const nxui::Rect texRect = fitted(static_cast<float>(m_tex->width()),
                                      static_cast<float>(m_tex->height()));
    nxui::Color iconTint = nxui::Color::white().withAlpha(m_opacity);
    if (m_notLaunchable) {
        iconTint.r = 0.80f;
        iconTint.g = 0.80f;
        iconTint.b = 0.80f;
    }
    iconTint = {iconTint.r * m_light, iconTint.g * m_light, iconTint.b * m_light, iconTint.a};
    ren.drawTextureRounded(m_tex, texRect, rad - 3.f, iconTint);
}
