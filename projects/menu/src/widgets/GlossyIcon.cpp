#include "core/CoverColor.hpp"
#include "core/PinArt.hpp"
#include "GlossyIcon.hpp"
#include <nxui/core/SolidContour.hpp>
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
    nxui::Color one, two; // its main colours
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
                             const std::string& logoPath, int side, bool pin,
                             const std::shared_ptr<WidgetGifDecodeState>& state) {
    if (!state || state->cancelled.load()) return;
    const auto started = std::chrono::steady_clock::now();
    const auto finish = [&](std::vector<std::uint8_t> pixels, int width, int height) {
        state->width = width;
        state->height = height;
        state->frames.push_back(std::move(pixels));
        state->durationsMs.push_back(0);
        state->decodeMilliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - started).count();
    };
    if (pin) { // read large: its edge has to stay smooth
        int width = 0, height = 0;
        std::uint8_t* whole = nxui::image::decodeFile(path.c_str(), 2048, width, height);
        if (!whole) return;
        auto art = switchu::widgets::makePin(whole, width, height, side);
        std::free(whole);
        if (art.w == 0) return;
        state->logo = std::move(art.outline);
        state->logoWidth = art.w;
        state->logoHeight = art.h;
        finish(std::move(art.picture), art.w, art.h);
        return;
    }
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
    switchu::coverColours(pixels.data(), pixels.size() / 4u, state->one, state->two);
    finish(std::move(pixels), outputWidth, outputHeight);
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
    m_folderOpen.setImmediate(0.f);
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
    const auto before = std::exchange(m_face, face);
    if (m_faceLive) { // its record goes on from where it was, with its picture's colours
        m_face.recordOut = before.recordOut;
        m_face.recordAngle = before.recordAngle;
        m_face.discOne = before.discOne;
        m_face.discTwo = before.discTwo;
    }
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
    m_face.picture = m_widgetExternalTexture ? m_widgetExternalTexture
        : m_widgetAnimation.hasFrames() ? m_widgetAnimation.currentFrame() : m_widgetTexture.get();
    m_face.logo = m_widgetExternalLogo ? m_widgetExternalLogo : m_widgetLogoTexture.get();
    m_face.loading = !m_widgetAssetPath.empty()
        && (isWidgetImageAssetLoading() || !m_widgetAssetLoadAttempted);
    m_face.accent = m_loadingColor;
    m_face.light = m_themeMode == nxui::ThemeMode::Light;
    m_face.poster = m_posterFrame;
    m_face.lean = standsAlone() ? turnedBy() : lean();
    if (isPin()) m_face.halo = m_focusGlow.value();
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
    m_widgetGifDecodeFuture = threadPool.submit([state, path, webp, side = m_widgetAssetSide, logo = m_widgetLogoPath,
                                                  pin = isPin()]() {
        if (state->staticImage)
            decodeWidgetStaticImage(path, logo, side, pin, state);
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
        m_face.discOne = state->one;
        m_face.discTwo = state->two;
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
    m_folderShells = source.m_folderShells;
    m_folderPeekColumns = source.m_folderPeekColumns;
    m_folderPeekRows = source.m_folderPeekRows;
    m_folderCoverTitleId = source.m_folderCoverTitleId;
    m_themeMode = source.m_themeMode;
    m_face = source.m_face;
    m_faceLive = source.m_faceLive;
    m_widgetColumns = source.m_widgetColumns;
    m_widgetRows = source.m_widgetRows;
    m_spanForShell = source.m_spanForShell;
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
    m_ownShell = source.m_ownShell;
    m_ownShellColor = source.m_ownShellColor;
    m_coverColor = source.m_coverColor;
    setBaseColor(source.baseColor());
}

void GlossyIcon::onFocusGained() {
    m_focused = true;
    m_focusScale.set(kFocusScale, 0.18f, nxui::Easing::outBack);
    m_focusGlow.set(1.f, 0.16f, nxui::Easing::outCubic);
    if (s_reflections) m_folderOpen.set(1.f, 0.45f, nxui::Easing::outCubic);
    else m_folderOpen.setImmediate(1.f);
}

void GlossyIcon::onFocusLost() {
    m_focused = false;
    m_focusScale.set(1.f, 0.20f, nxui::Easing::outCubic);
    m_focusGlow.set(0.f, 0.16f, nxui::Easing::outCubic);
    if (s_reflections) m_folderOpen.set(0.f, 0.30f, nxui::Easing::outCubic);
    else m_folderOpen.setImmediate(0.f);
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

namespace {
constexpr float kBoxBand = 17.f; // over the cover, of the 108 a box is wide
constexpr float kCardBand = 14.f; // the same, of a CardSwitch

// Our leaf, on the band of a box or a card.
void drawLeaf(nxui::Renderer& ren, const nxui::Vec2& c, float u, const nxui::Color& leaf, const nxui::Color& band) {
    ren.drawCircle(c, 5.1f * u, leaf);
    ren.drawTriangle(c, {c.x + 0.6f * u, c.y - 5.8f * u}, {c.x + 4.8f * u, c.y - 5.8f * u}, band);
}
}

nxui::Rect GlossyIcon::cartridgeLabel(RowShape shell, const nxui::Rect& body) {
    const float u = body.width / 108.f;
    const auto at = [&](float x, float y, float width, float height) {
        return nxui::Rect{body.x + x * u, body.y + y * u, width * u, height * u};
    };
    switch (shell) {
    case RowShape::Gb:  return at(12.f, 21.f, 84.f, 84.f);
    case RowShape::Gba: return at(11.f, 14.8f, 86.f, 40.2f); // 460x215
    case RowShape::Nes: return at(40.f, 7.f, 61.f, 91.5f);
    case RowShape::N64: return at(29.f, 9.5f, 50.f, 50.f);
    case RowShape::Case:
    case RowShape::CaseBand:
    case RowShape::CaseSquare: { // the sheet, from the spine to the edge that opens
        const float top = shell == RowShape::CaseBand ? 3.5f + kBoxBand : 3.5f;
        // (on its way to a square tile there is no room for the whole cover)
        return at(1.1f, top, 104.f,
                  std::min(shell == RowShape::CaseSquare ? 104.f : 156.f, body.height / u - top - 3.5f));
    }
    case RowShape::Disc: return at(2.6f, 2.6f, 102.8f, 102.8f);
    case RowShape::CardSwitchTall: return at(7.f, 11.f, 94.f, body.height / u - 24.f);
    case RowShape::CardSwitch: // under its band (that has no room on its way to a square tile)
    case RowShape::CardSwitchTint:
        return at(7.f, std::min(11.f + kCardBand, body.height / u - 101.f), 94.f, 94.f);
    default: break;
    }
    const bool cartridge = shell == RowShape::Cartridge;
    const float margin = body.width * (cartridge ? 0.0926f : 0.085f);
    const float side = body.width - margin * 2.f;
    return {body.x + margin, body.y + (cartridge ? body.width * 0.1667f : margin), side, side};
}

nxui::Color GlossyIcon::shellColor(RowShape shell, int choice, int coverColor) {
    if (choice == kShellCoverColor) choice = coverColor;
    if (choice >= 0) return switchu::folders::colorForIndex(choice);
    switch (shell) {
    case RowShape::Card3ds: return {0.76f, 0.76f, 0.78f, 1.f};
    case RowShape::Case:       return {0.09f, 0.09f, 0.10f, 1.f};
    case RowShape::CaseBand:   return {0.86f, 0.05f, 0.09f, 1.f};
    case RowShape::Disc:       return {0.80f, 0.81f, 0.84f, 1.f};
    case RowShape::CaseSquare: return {0.93f, 0.93f, 0.94f, 1.f};
    case RowShape::CardDs:  return {0.20f, 0.20f, 0.21f, 1.f};
    case RowShape::CardSwitch:
    case RowShape::CardSwitchTall: return {0.17f, 0.17f, 0.18f, 1.f};
    case RowShape::CardSwitchTint: return {0.13f, 0.55f, 0.33f, 1.f}; // of its band
    case RowShape::Gb:      return {0.63f, 0.63f, 0.62f, 1.f};
    case RowShape::Gba:     return {0.31f, 0.31f, 0.32f, 1.f};
    case RowShape::Nes:     return {0.61f, 0.60f, 0.58f, 1.f};
    case RowShape::N64:     return {0.52f, 0.52f, 0.53f, 1.f};
    default:                return {0.27f, 0.27f, 0.28f, 1.f};
    }
}

nxui::Silhouette GlossyIcon::shellOutline(RowShape shell, const nxui::Rect& b, float radius) {
    const float u = b.width / 108.f, l = b.x, t = b.y, r = b.right(), f = b.bottom();
    using Corner = nxui::Silhouette::Corner;
    switch (shell) {
    case RowShape::Card3ds: { // its tab
        const float in = b.width * 0.07f, down = b.width * 0.18f, small = b.width * 0.035f;
        return {{{l, t}, radius}, {{r + in, t}, small}, {{r + in, t + down}, small}, {{r, t + down}},
                {{r, f}, radius}, {{l, f}, radius}};
    }
    case RowShape::Gb: // a corner cut in a step
        return {{{l, t}, 5.f * u}, {{r - 10.f * u, t}, 2.f * u}, {{r - 10.f * u, t + 7.f * u}},
                {{r, t + 7.f * u}, 2.f * u}, {{r, f}, 5.f * u}, {{l, f}, 5.f * u}};
    case RowShape::Gba: { // a wider top, straight down from there
        const float wide = t + b.height * 0.20f, in = 3.1f * u;
        return {{{l, t}, 5.f * u}, {{r, t}, 5.f * u}, {{r, wide}, 0.8f * u}, {{r - in, wide}},
                {{r - in, f}, 1.8f * u}, {{l + in, f}, 1.8f * u}, {{l + in, wide}}, {{l, wide}, 0.8f * u}};
    }
    case RowShape::Nes: {
        const float foot = t + b.height * 0.86f, in = 7.f * u;
        return {{{l, t}, 3.5f * u}, {{r, t}, 3.5f * u}, {{r, foot}, 2.f * u}, {{r - in, foot}},
                {{r - in, f}, 3.f * u}, {{l + in, f}, 3.f * u}, {{l + in, foot}}, {{l, foot}, 2.f * u}};
    }
    case RowShape::N64: { // an arched top
        const float foot = t + b.height * 0.82f, in = 8.f * u;
        constexpr int kArch = 8;
        std::array<Corner, kArch + 7> c;
        for (int i = 0; i <= kArch; ++i) {
            const float x = static_cast<float>(i) / kArch, off = x * 2.f - 1.f;
            c[static_cast<std::size_t>(i)] = {{l + x * b.width, t + 8.f * u * off * off},
                                              i == 0 || i == kArch ? 5.f * u : 0.f};
        }
        c[kArch + 1] = {{r, foot}, 3.f * u};
        c[kArch + 2] = {{r - in, foot}};
        c[kArch + 3] = {{r - in, f}, 3.f * u};
        c[kArch + 4] = {{l + in, f}, 3.f * u};
        c[kArch + 5] = {{l + in, foot}};
        c[kArch + 6] = {{l, foot}, 3.f * u};
        return {c.data(), c.size()};
    }
    case RowShape::Disc: return nxui::Silhouette::circle(b.center(), b.width * 0.5f, false);
    default: return {b, radius};
    }
}

nxui::Silhouette GlossyIcon::contour(const nxui::Rect& body, float radius) const {
    const bool shell = m_cartridge > 0.5f;
    const nxui::Vec2 angles = turnedBy();
    if (isSolidFolder())
        return switchu::folders::solidFolderOutline(m_folderStyleIndex, folderBody(body), radius, angles, m_folderOpen.value());
    if (isBare() && !isFramed()) return switchu::widgets::solidOutline(m_face, *m_faceLive, angles, body);
    if (isFramed()) radius = 0.f; // its corners are square, turned or not
    else if (std::abs(angles.x) + std::abs(angles.y) <= 0.001f)
        return shell ? shellOutline(m_shell, body, radius) : nxui::Silhouette{};
    return nxui::solidContour({body.center(), angles},
                              shell ? shellOutline(m_shell, body, radius) : nxui::Silhouette(body, radius),
                              thickness(body));
}

namespace {
// What its body is painted with: the colour of a CardSwitchTint is on its band.
nxui::Color bodyColor(RowShape shell, const nxui::Color& chosen) {
    return shell == RowShape::CardSwitchTint ? GlossyIcon::shellColor(RowShape::CardSwitch).withAlpha(chosen.a) : chosen;
}

// The hollows of a shell, whatever its colour: darker than it.
nxui::Color hollowOf(RowShape shell, const nxui::Color& base) {
    const float luminance = 0.30f * base.r + 0.59f * base.g + 0.11f * base.b;
    const float k = isGameBox(shell) ? 0.38f : 0.40f + 0.45f * luminance;
    return {base.r * k, base.g * k, base.b * k, 1.f};
}

// What keeps a game box shut, at the middle of the side that opens.
nxui::Rect boxClasp(const nxui::Rect& body) {
    const float u = body.width / 108.f;
    return {body.right() - 2.6f * u, body.center().y - 9.f * u, 3.3f * u, 18.f * u};
}
} // namespace

void GlossyIcon::drawShellSides(nxui::Renderer& ren, RowShape shell, const nxui::Rect& body,
                                float radius, float depth, const nxui::Color& chosen) {
    const nxui::Color color = bodyColor(shell, chosen);
    ren.drawTiltSides(shellOutline(shell, body, radius), depth, color);
    if (!isGameBox(shell)) return;
    // Where it opens: a line along the middle of its edge but for the spine, at
    // the left, and the clasp over it. (What looks away, the front will cover.)
    const float u = body.width / 108.f, width = std::max(1.2f, 1.5f * u), in = width * 0.5f;
    const auto line = [&](float z, const nxui::Color& c) {
        const nxui::Rect r = body.shrunk(in);
        const float bend = std::min(radius, r.height * 0.5f) * 0.8f;
        const nxui::Vec2 path[] = {{r.x + 6.f * u, r.y}, {r.right() - bend, r.y}, {r.right(), r.y + bend},
                                   {r.right(), r.bottom() - bend}, {r.right() - bend, r.bottom()},
                                   {r.x + 6.f * u, r.bottom()}};
        ren.setTiltHeight(-depth * z);
        for (int i = 0; i < 5; ++i) ren.drawLine(path[i], path[i + 1], c, width);
    };
    const nxui::Color dark = hollowOf(shell, color);
    line(0.56f, nxui::Color::lerp(color, nxui::Color::white(), 0.30f).withAlpha(color.a)); // its lower lip, lit
    line(0.48f, nxui::Color(dark.r * 0.6f, dark.g * 0.6f, dark.b * 0.6f, color.a));
    ren.setTiltHeight(0.f);
    ren.drawTiltSides({boxClasp(body), 1.2f * u}, depth * 0.78f,
                      nxui::Color::lerp(color, nxui::Color::white(), 0.16f).withAlpha(color.a));
}

// Shells of our own, with no maker's marks: a bed for the art and some relief.
void GlossyIcon::drawShell(nxui::Renderer& ren, RowShape shell, const nxui::Rect& b,
                           const nxui::Color& chosen, float radius, float light, float alpha) {
    const nxui::Color base = bodyColor(shell, chosen);
    const float u = b.width / 108.f;
    const auto tone = [&](const nxui::Color& c, float add) {
        return nxui::Color(std::clamp(c.r + add, 0.f, 1.f) * light, std::clamp(c.g + add, 0.f, 1.f) * light,
                           std::clamp(c.b + add, 0.f, 1.f) * light, alpha);
    };
    const nxui::Color dark = tone(hollowOf(shell, base), 0.f);
    const float line = std::max(1.f, 1.1f * u);
    const nxui::Silhouette outline = shellOutline(shell, b, radius);
    if (outline.plain())
        ren.drawRoundedGradient(b, tone(base, 0.04f), tone(base, -0.04f), radius);
    else
        ren.drawSilhouette(outline, tone(base, shell == RowShape::Gba ? 0.24f : 0.04f), tone(base, -0.04f));
    ren.drawRing(b, radius, outline, 0.f, line, tone(base, 0.25f));
    const float mid = b.center().x;
    const nxui::Rect label = cartridgeLabel(shell, b);
    const auto groove = [&](float x, float width, float y, float height) {
        ren.drawRoundedRect({mid + (x - width * 0.5f) * u, y, width * u, height * u}, dark, height * 0.5f * u);
    };
    const auto arrow = [&](float y, float size) { // this end goes in
        ren.drawTriangle({mid - size * u, y - size * 0.6f * u}, {mid + size * u, y - size * 0.6f * u},
                         {mid, y + size * 0.7f * u}, dark);
    };
    const auto plaque = [&](float y, float width, float height) { // sunk, with its lower edge lit
        const nxui::Rect r{mid - width * 0.5f * u, b.y + y * u, width * u, height * u};
        ren.drawRoundedRect({r.x, r.y + line, r.width, r.height}, tone(base, 0.16f), r.height * 0.5f);
        ren.drawRoundedGradient(r, nxui::Color::lerp(dark, tone(base, 0.f), 0.25f),
                                nxui::Color::lerp(dark, tone(base, 0.f), 0.70f), r.height * 0.5f);
    };
    switch (shell) {
    case RowShape::Cartridge: // a grip on top
        groove(0.f, 30.f, b.y + 7.f * u, 4.f);
        if (const float foot = b.bottom() - label.bottom(); foot > 12.f * u) arrow(label.bottom() + foot * 0.5f, 4.6f);
        break;
    case RowShape::CardDs:
    case RowShape::Card3ds: { // the way in, between two grooves
        const float y = (label.bottom() + b.bottom()) * 0.5f;
        if (y > label.bottom() + 4.f * u) { // (not on its way to a square tile)
            for (const float x : {-28.f, 28.f})
                groove(x, 30.f, y - 1.3f * u, 2.6f);
            arrow(y, 5.f);
        }
        break;
    }
    case RowShape::Gb: { // ribs at both sides of a plaque
        plaque(5.f, 58.f, 11.5f);
        for (int i = 0; i < 3; ++i)
            for (const float x : {-41.f, 41.f})
                groove(x, 14.f, b.y + (9.f + i * 3.8f) * u, 1.7f);
        const float y = (label.bottom() + b.bottom()) * 0.5f;
        if (y > label.bottom() + 6.f * u) arrow(y, 5.5f);
        break;
    }
    case RowShape::Gba: {
        // Its front, inside an edge that catches the light, most of all on top.
        const float wide = b.y + b.height * 0.20f, out = 2.f * u, in = 5.f * u;
        const float l = b.x, r = b.right(), t = b.y + 3.f * u, f = b.bottom() - 1.1f * u;
        ren.drawSilhouette({{{l + out, t}, 3.6f * u}, {{r - out, t}, 3.6f * u}, {{r - out, wide}}, {{r - in, wide}},
                            {{r - in, f}, 1.2f * u}, {{l + in, f}, 1.2f * u}, {{l + in, wide}}, {{l + out, wide}}},
                           tone(base, 0.f), tone(base, -0.03f));
        // The hollow for the finger: a crescent, deeper under its upper edge.
        for (const auto [top, thick, ink] : {std::array{3.9f, 2.6f, 0.30f}, {4.1f, 1.7f, 0.45f}, {4.3f, 0.9f, 0.60f}}) {
            constexpr int kSteps = 16;
            const auto point = [&](int i, float down) {
                const float x = static_cast<float>(i) * 2.f / kSteps - 1.f, rise = 1.f - x * x;
                return nxui::Vec2{mid + x * 37.f * u, b.y + (9.4f - (9.4f - top) * rise + down * rise) * u};
            };
            const nxui::Color c = dark.withAlpha(alpha * ink);
            for (int i = 0; i < kSteps; ++i) {
                ren.drawTriangle(point(i, 0.f), point(i + 1, 0.f), point(i + 1, thick), c);
                ren.drawTriangle(point(i, 0.f), point(i + 1, thick), point(i, thick), c);
            }
        }
        // This end goes in: only the lit edges of the arrow.
        if (const float y = label.bottom() + 2.6f * u; y + 4.f * u < b.bottom()) {
            ren.drawTriangle({mid - 9.f * u, y}, {mid + 9.f * u, y}, {mid, y + 3.8f * u}, tone(base, 0.22f));
            ren.drawTriangle({mid - 9.f * u, y - 0.7f * u}, {mid + 9.f * u, y - 0.7f * u}, {mid, y + 3.1f * u},
                             tone(base, -0.05f));
        }
        break;
    }
    case RowShape::Nes: // where the fingers go
        for (int i = 0; i < 12; ++i)
            groove(-33.5f, 25.f, label.y + (1.f + i * 7.75f) * u, 4.2f);
        if (b.bottom() > label.bottom() + 16.f * u) arrow(b.bottom() - 9.f * u, 4.5f);
        break;
    case RowShape::N64: // ribs at both sides of the label
        for (int i = 0; i < 5; ++i)
            for (const float x : {-40.f, 40.f})
                groove(x, 13.f, b.y + (18.f + i * 6.f) * u, 2.2f);
        break;
    case RowShape::Case:
    case RowShape::CaseBand:
    case RowShape::CaseSquare: { // see-through plastic: light along its edges, ribs across them
        const nxui::Color glint = tone(base, 0.30f).withAlpha(alpha * 0.75f);
        for (const float y : {b.y + 1.35f * u, b.bottom() - 2.15f * u}) {
            ren.drawRoundedRect({b.x + 3.f * u, y, b.width - 6.f * u, 0.8f * u}, glint, 0.4f * u);
            for (const float x : {-41.f, -13.7f, 13.7f, 41.f})
                ren.drawRect({mid + (x - 0.45f) * u, y - 0.7f * u, 0.9f * u, 2.2f * u}, dark);
        }
        ren.drawRoundedRect({b.right() - 1.85f * u, b.y + 4.f * u, 0.8f * u, b.height - 8.f * u}, glint, 0.4f * u);
        const nxui::Rect clasp = boxClasp(b);
        ren.drawRoundedRect(clasp.expanded(0.7f * u), dark, 1.6f * u);
        ren.drawRoundedGradient(clasp, tone(base, 0.30f), tone(base, 0.10f), 1.2f * u);
        if (shell != RowShape::CaseBand) break;
        // The band, white, with our leaf in the colour of the box.
        const auto paper = [&](float v) { return nxui::Color(v * light, v * light, v * light, alpha); };
        const nxui::Rect band{label.x, label.y - kBoxBand * u, label.width, (kBoxBand - 0.9f) * u};
        ren.drawRect(band.expanded(0.45f * u), dark);
        ren.drawGradientRect(band, paper(0.985f), paper(0.90f));
        drawLeaf(ren, {band.x + 11.5f * u, band.center().y}, u, tone(base, 0.f), paper(0.96f));
        break;
    }
    case RowShape::Disc: return; // the print goes nearly to its edge
    case RowShape::CardSwitch:
    case RowShape::CardSwitchTall:
    case RowShape::CardSwitchTint: {
        groove(0.f, 46.f, b.y + 4.6f * u, 2.6f); // how it is pulled out
        if (const float foot = b.bottom() - label.bottom(); foot > 12.f * u) arrow(label.bottom() + foot * 0.5f, 4.6f);
        // One label: the art, and over it a band that goes on behind its corners.
        const float top = b.y + 11.f * u, round = labelRadius(shell, label), edge = 1.1f * u;
        const float start = std::min(top, label.y);
        ren.drawRoundedRect(nxui::Rect{label.x, start, label.width, label.bottom() - start}.expanded(edge), dark, round + edge);
        if (label.y - top < 4.f * u) return;
        const nxui::Rect band{label.x, top, label.width, label.y - top + round * 2.f};
        const nxui::Color ink = shell == RowShape::CardSwitchTint ? chosen : nxui::Color(0.90f, 0.06f, 0.10f);
        const auto paint = [&](float k) { return nxui::Color(ink.r * k * light, ink.g * k * light, ink.b * k * light, alpha); };
        const float leaf = (0.30f * ink.r + 0.59f * ink.g + 0.11f * ink.b > 0.62f ? 0.10f : 1.f) * light; // to be seen on it
        ren.drawRoundedGradient(band, paint(1.f), paint(0.90f), round);
        if (label.y - top > 12.f * u) drawLeaf(ren, {band.x + 9.5f * u, (top + label.y) * 0.5f}, u * 0.86f,
                                               nxui::Color(leaf, leaf, leaf, alpha), paint(0.97f));
        return;
    }
    default: break;
    }
    const float edge = (isGameBox(shell) ? 0.45f : shell == RowShape::Nes ? 1.6f
                        : shell == RowShape::Gba ? 0.9f : 2.5f) * u;
    ren.drawRoundedRect(label.expanded(edge), dark, labelRadius(shell, label) + edge * 1.1f);
}

// Its other side, drawn as if it were seen through: it is turned already. Ours
// too: a box has a printed sheet, a cartridge its contacts.
void GlossyIcon::drawShellBack(nxui::Renderer& ren, RowShape shell, const nxui::Rect& b, const nxui::Color& chosen,
                               float radius) {
    const nxui::Color base = bodyColor(shell, chosen), dark = hollowOf(shell, base);
    const float u = b.width / 108.f, mid = b.center().x;
    const auto tone = [&](float add) {
        return nxui::Color(std::clamp(base.r + add, 0.f, 1.f), std::clamp(base.g + add, 0.f, 1.f),
                           std::clamp(base.b + add, 0.f, 1.f), 1.f);
    };
    const auto bar = [&](float x, float y, float width, float height, const nxui::Color& c) { // from the middle, from the top
        ren.drawRoundedRect({mid + (x - width * 0.5f) * u, b.y + y * u, width * u, height * u}, c, std::min(width, height) * 0.3f * u);
    };
    const nxui::Silhouette outline = shellOutline(shell, b, radius);
    if (outline.plain()) ren.drawRoundedGradient(b, tone(0.02f), tone(-0.06f), radius);
    else ren.drawSilhouette(outline, tone(0.02f), tone(-0.06f));
    ren.drawRing(b, radius, outline, 0.f, std::max(1.f, 1.1f * u), tone(0.20f));
    const float height = b.height / u;
    if (isGameBox(shell)) {
        const nxui::Color ink = nxui::Color::lerp(tone(0.f), nxui::Color(0.95f, 0.95f, 0.93f), 0.55f);
        ren.drawRoundedRect(b.shrunk(3.5f * u), nxui::Color::lerp(tone(0.f), nxui::Color(0.08f, 0.08f, 0.10f), 0.55f), 1.5f * u);
        for (const float x : {-23.f, 23.f}) bar(x, 14.f, 38.f, 27.f, ink.withAlpha(0.45f)); // two pictures, and its text
        for (int i = 0; i < 4; ++i) bar(i == 3 ? 14.f : 0.f, 50.f + i * 9.f, i == 3 ? 56.f : 84.f, 3.f, ink);
        bar(-28.f, height - 22.f, 26.f, 12.f, nxui::Color(0.95f, 0.95f, 0.93f, 1.f));
        return;
    }
    const nxui::Rect inner{b.x + 11.f * u, b.y + 13.f * u, b.width - 22.f * u, b.height - 38.f * u};
    ren.drawRoundedRect(inner.expanded(1.2f * u), dark, 6.f * u);
    ren.drawRoundedGradient(inner, tone(-0.03f), tone(0.03f), 5.f * u);
    bar(0.f, height * 0.5f - 12.f, 46.f, 10.f, dark);
    const float pins = height - 19.f;
    ren.drawRoundedRect({mid - 36.f * u, b.y + (pins - 1.5f) * u, 72.f * u, 14.f * u}, dark, 2.f * u);
    for (int i = 0; i < 8; ++i) bar(-29.75f + i * 8.5f, pins, 5.6f, 11.f, nxui::Color(0.80f, 0.62f, 0.26f, 1.f));
}

namespace {
// The two rays of light on a disc, one in front of the other, in the colours
// it splits the light into.
void drawDiscRays(nxui::Renderer& ren, const nxui::Vec2& c, float radius, float angle, float alpha) {
    constexpr int kSteps = 14, kBands = 5;
    constexpr float kSpread = 0.42f;
    const nxui::Color bands[kBands] = {{0.62f, 0.52f, 1.f}, {0.45f, 0.86f, 1.f}, {0.62f, 1.f, 0.66f},
                                       {1.f, 0.93f, 0.52f}, {1.f, 0.62f, 0.60f}};
    for (const float side : {0.f, 3.14159265f}) {
        for (int i = 0; i < kSteps; ++i) {
            const float t0 = static_cast<float>(i) / kSteps, t1 = static_cast<float>(i + 1) / kSteps;
            const float off = (t0 + t1 - 1.f) * 2.1f, ray = alpha * std::exp(-off * off);
            const float a0 = angle + side + (t0 * 2.f - 1.f) * kSpread, a1 = angle + side + (t1 * 2.f - 1.f) * kSpread;
            const nxui::Vec2 u0{std::cos(a0), std::sin(a0)}, u1{std::cos(a1), std::sin(a1)};
            for (int band = 0; band < kBands; ++band) {
                const float in = radius * (0.27f + 0.71f * static_cast<float>(band) / kBands);
                const float out = in + radius * 0.71f / kBands;
                const nxui::Color light = bands[band].withAlpha(ray);
                ren.drawTriangle(c + u0 * in, c + u0 * out, c + u1 * out, light);
                ren.drawTriangle(c + u0 * in, c + u1 * out, c + u1 * in, light);
            }
        }
    }
}
constexpr float kDiscRay = -0.95f; // where they are at rest
} // namespace

void GlossyIcon::drawOverArt(nxui::Renderer& ren, RowShape shell, const nxui::Rect& body,
                             const nxui::Color& base, float light, float alpha) {
    nxui::Rect label = cartridgeLabel(shell, body);
    const float u = body.width / 108.f, edge = 2.5f * u;
    if (shell == RowShape::Disc) { // its hub: clear, with a ring that stacks it, and the hole
        const nxui::Vec2 c = body.center();
        const auto lit = [&](float add, float a) {
            return nxui::Color(std::min(1.f, base.r + add) * light, std::min(1.f, base.g + add) * light,
                               std::min(1.f, base.b + add) * light, a * alpha);
        };
        const auto ring = [&](float r, float width, const nxui::Color& color) {
            ren.drawRoundedRectOutline({c.x - r * u, c.y - r * u, r * u * 2.f, r * u * 2.f}, color, r * u,
                                       std::max(1.f, width * u));
        };
        if (s_reflections) drawDiscRays(ren, c, label.width * 0.5f, kDiscRay, 0.15f * alpha * light);
        ring(51.4f, 0.7f, lit(0.15f, 0.55f));
        ren.drawCircle(c, 14.6f * u, lit(-0.22f, 1.f), 48);
        ren.drawCircle(c, 13.8f * u, lit(0.02f, 1.f), 48);
        ring(11.4f, 0.8f, lit(-0.25f, 1.f));
        ring(10.6f, 0.8f, lit(0.18f, 1.f));
        ren.drawCircle(c, 7.4f * u, lit(-0.30f, 1.f), 40);
        ren.drawCircle({c.x, c.y + 0.4f * u}, 6.5f * u, nxui::Color(0.03f, 0.04f, 0.06f, alpha), 40);
        return;
    }
    if (isGameBox(shell)) { // the sheet folds at the spine, under a plastic that shines
        const auto white = [&](float a) { return nxui::Color(1.f, 1.f, 1.f, a * light * alpha); };
        if (shell == RowShape::CaseBand) { label.y -= kBoxBand * u; label.height += kBoxBand * u; }
        for (int i = 0; i < 6; ++i) {
            const float left = 1.f - static_cast<float>(i) / 6.f;
            ren.drawRect({label.x + i * 0.7f * u, label.y, 0.7f * u, label.height}, white(0.30f * left * left));
        }
        ren.drawRect({label.x + 4.6f * u, label.y, 0.45f * u, label.height}, nxui::Color(0.f, 0.f, 0.f, 0.16f * alpha));
        if (!s_reflections) return;
        const auto on = [&](float x, float y) { return nxui::Vec2{label.x + label.width * x, y}; };
        const nxui::Vec2 a = on(0.52f, label.y), b = on(0.86f, label.y), c = on(0.10f, label.bottom()),
                         d = on(0.44f, label.bottom());
        ren.drawTriangle(a, b, c, white(0.055f));
        ren.drawTriangle(b, d, c, white(0.055f));
        return;
    }
    if (!isDsCard(shell)) return;
    // The labels of the cards have their bottom left corner cut: the card shows
    // there, and the dark edge of the label goes along the cut.
    const auto corner = [&](float out, float size, const nxui::Color& c) {
        const float x = label.x - out, y = label.bottom() + out;
        ren.drawTriangle({x, y - size}, {x + size, y}, {x, y}, c);
    };
    const auto lit = [&](const nxui::Color& c, float k) {
        return nxui::Color(c.r * k * light, c.g * k * light, c.b * k * light, alpha);
    };
    const nxui::Color dark = lit(hollowOf(shell, base), 1.f), plastic = lit(base, 0.96f);
    const float cut = label.width * 0.11f; // of the art
    corner(0.f, cut + 1.f, dark.withAlpha(alpha * 0.5f)); // triangles have no smoothing
    corner(0.f, cut, dark);
    // The edge keeps its width along the cut, and grows out by as much.
    const float grown = cut + edge * 0.6f;
    corner(edge + 0.5f, grown + 1.f, plastic.withAlpha(alpha * 0.5f));
    corner(edge + 0.5f, grown, plastic);
}

void GlossyIcon::drawShine(nxui::Renderer& ren, RowShape shell, const nxui::Rect& body, const nxui::Vec2& angles,
                           float alpha) {
    if (alpha <= 0.01f || !s_reflections) return;
    nxui::Rect art = cartridgeLabel(shell, body);
    if (shell == RowShape::Disc) { // around it, as it turns
        drawDiscRays(ren, art.center(), art.width * 0.5f, kDiscRay + angles.x * 2.6f - angles.y * 1.2f, 0.42f * alpha);
        return;
    }
    if (shell == RowShape::CaseBand || shell == RowShape::CardSwitch || shell == RowShape::CardSwitchTint) { // over the band too
        const float band = std::min((shell == RowShape::CaseBand ? kBoxBand : kCardBand) * body.width / 108.f,
                                    art.y - body.y);
        art.y -= band;
        art.height += band;
    }
    const float round = labelRadius(shell, art);
    const float middle = 0.30f - angles.x * 1.5f + angles.y * 0.4f; // of its width, as on a pin
    const auto light = [&](float x, float y) {
        const float off = (x + (y - 0.5f) * 0.28f - middle) / 0.15f;
        return nxui::Color(1.f, 1.f, 1.f, 0.26f * alpha * std::exp(-off * off));
    };
    constexpr int kStrips = 32, kRows = 4;
    const float width = art.width / kStrips;
    for (int i = 0; i < kStrips; ++i) {
        const float x = (static_cast<float>(i) + 0.5f) / kStrips;
        if (std::fabs(x - middle) > 0.50f) continue;
        // Shorter at the round corners.
        const float in = std::max(0.f, round - std::min(x, 1.f - x) * art.width);
        const float cut = round - std::sqrt(std::max(0.f, round * round - in * in));
        const float top = art.y + cut, height = art.height - cut * 2.f;
        for (int row = 0; row < kRows; ++row) {
            const float from = static_cast<float>(row) / kRows, to = static_cast<float>(row + 1) / kRows;
            ren.drawGradientRect({art.x + width * static_cast<float>(i), top + height * from, width, height / kRows},
                                 light(x, from), light(x, to));
        }
    }
}

// Art of another shape than its place on the shell (a game without a tall or a
// wide cover shows its icon there): large and dark, it fills it from behind.
void GlossyIcon::drawCaseBackdrop(nxui::Renderer& ren, const nxui::Rect& cover, float radius,
                                  float alpha) const {
    const float v = 0.34f * m_light;
    const nxui::Color tint(v, v, v, alpha);
    if (m_tex && m_tex->valid()) {
        const float shape = static_cast<float>(m_tex->width()) * cover.height
            / std::max(1.f, static_cast<float>(m_tex->height()) * cover.width);
        if (shape > 1.2f || shape < 0.8f)
            ren.drawTextureSubRounded(m_tex, centeredCoverSource(*m_tex, cover), cover, radius, tint);
    } else if (m_iconThumb && m_iconThumb->valid() && !m_posterFrame) {
        const nxui::Rect& s = m_iconThumbSource;
        const float w = s.width * std::min(1.f, cover.width / std::max(1.f, cover.height));
        const float h = s.height * std::min(1.f, cover.height / std::max(1.f, cover.width));
        ren.drawTextureSubRounded(m_iconThumb,
                                  {s.x + (s.width - w) * 0.5f, s.y + (s.height - h) * 0.5f, w, h},
                                  cover, radius, tint);
    }
}

void GlossyIcon::onContentUpdate(float dt) {
    const nxui::Vec2 left = m_leanTarget - m_lean;
    if (left.x != 0.f || left.y != 0.f) {
        m_lean += left * (1.f - std::exp(-dt * 13.f));
        if (std::abs(left.x) + std::abs(left.y) < 0.002f)
            m_lean = m_leanTarget;
    }
    if (m_swings || m_swing > 0.f) {
        if (!m_motionPaused) m_swingTime += dt;
        m_swing += ((m_swings ? 1.f : 0.f) - m_swing) * (1.f - std::exp(-dt * 6.f));
        if (!m_swings && m_swing < 0.003f) m_swing = m_swingTime = 0.f;
    }
    if (isWidget() && m_faceLive) { // a playlist's record: out while it plays, and it turns
        m_face.recordOut += ((m_face.playing ? 1.f : 0.f) - m_face.recordOut) * std::min(1.f, dt * 3.f);
        const float turned = m_faceLive->discAngle - m_discAngle;
        m_discAngle = m_faceLive->discAngle;
        if (m_face.playing) m_face.recordAngle = std::fmod(m_face.recordAngle + std::max(0.f, turned), 6.2831853f);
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
    const nxui::Vec2 angles = turnedBy();
    const bool turned = !standsAlone() && !isSolidFolder()
        && std::abs(angles.x) + std::abs(angles.y) > 0.001f;
    const float inShell = std::clamp(m_cartridge, 0.f, 1.f);
    const float cart = isCardCase() ? 0.f : inShell; // the folder's case is its own
    m_light = turned && inShell > 0.f ? 1.f - 0.3f * std::abs(std::sin(angles.x)) : 1.f;
    const float plateRadius = nxui::lerpf(cornerRadius(), shellRadius(m_shell, cornerRadius(), drawRect.width), cart);
    if (turned) {
        ren.beginTilt({drawRect.center(), angles});
        const nxui::Color glass = nxui::Color::lerp(baseColor().withAlpha(1.f),
                                                    shellColor(RowShape::Cartridge), 0.45f);
        const nxui::Color side = nxui::Color::lerp(glass, m_shellColor, cart);
        drawShellSides(ren, cart > 0.f ? m_shell : RowShape::Square, drawRect, plateRadius,
                       thickness(drawRect),
                       side.withAlpha(m_opacity));
    }

    // Its contour: a shell has its own, all the way around.
    const nxui::Silhouette outline = cart > 0.5f ? shellOutline(m_shell, drawRect, plateRadius)
                                                 : nxui::Silhouette{};
    const nxui::Rect under{drawRect.x + 1.f, drawRect.y + 6.f, drawRect.width, drawRect.height};
    const nxui::Color shadow(0.02f, 0.04f, 0.06f,
                             (m_entryKind == GridEntryKind::Empty ? 0.12f : 0.20f) * m_opacity);
    if (standsAlone() || isSolidFolder()) {
        // its own, along its shape
    } else if (outline.plain() || outline.size() == 0)
        ren.drawRoundedRect(under, shadow, plateRadius + 1.f);
    else
        ren.drawSilhouette(shellOutline(m_shell, under, plateRadius), shadow, shadow);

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
        const float radius = cornerRadius();
        drawShell(ren, m_shell, drawRect, m_shellColor, plateRadius, m_light, m_opacity * cart);
        // (the art of a tile keeps 8 px from its edge)
        const nxui::Rect label = cartridgeLabel(m_shell, drawRect);
        if (artShapeOf(m_shell) != RowShape::Square)
            drawCaseBackdrop(ren, label, labelRadius(m_shell, label), m_opacity * cart);
        m_rect = nxui::Rect::lerp(drawRect, label.expanded(8.f), cart);
        setCornerRadius(nxui::lerpf(radius, labelRadius(m_shell, label) + 3.f, cart));
        onContentRender(ren);
        if (m_notLaunchable)
            ren.drawRoundedRect(label, nxui::Color(0.f, 0.f, 0.f, 0.38f * cart * m_opacity),
                                labelRadius(m_shell, label));
        drawShine(ren, m_shell, drawRect, angles, m_focusGlow.value() * cart * m_opacity);
        drawOverArt(ren, m_shell, drawRect, m_shellColor, m_light, m_opacity * cart);
        m_rect = drawRect;
        setCornerRadius(radius);
    } else if (isSolidFolder() || standsAlone()) {
        onContentRender(ren); // no glass tile behind it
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
    float rad = plateRadius;

    // The marks go on the art.
    nxui::Rect face = cart > 0.f ? nxui::Rect::lerp(r, cartridgeLabel(m_shell, r), cart) : r;
    if (m_shell == RowShape::Disc) face = face.shrunk(r.width * 0.10f * cart); // (it has no corners)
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
        const nxui::Color glow(0.20f, 0.92f, 0.50f, 1.f);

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

    // Its rings, around all of it as it is seen: the front and its edge.
    const float focusGlow = m_focusGlow.value();
    const bool glows = focusGlow > 0.01f && s > 0.5f && !isPin(), running = m_suspended && s > 0.5f;
    if (!glows && !running) return;
    const nxui::Silhouette around = contour(r, rad);
    if (glows) {
        const float breathe = 0.5f + 0.5f * std::sin(m_suspendPulse * 1.8f + 0.4f);
        const nxui::Color focusColor(0.65f, 0.90f, 1.f, (0.08f + 0.04f * breathe) * focusGlow * a);
        ren.drawRing(r, rad, around, 5.f * focusGlow, 2.f, focusColor);
    }
    if (running) {
        const float pulse = 0.5f + 0.5f * std::sin(m_suspendPulse);
        const nxui::Color glow(0.20f, 0.92f, 0.50f, 1.f);
        ren.drawRing(r, rad, around, 5.f * s, 4.5f * s, glow.withAlpha((0.28f + 0.42f * pulse) * a * 0.55f));
        ren.drawRing(r, rad, around, 2.f * s, 3.2f * s, glow.withAlpha((0.55f + 0.35f * pulse) * a));
    }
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
                                         isBare() ? r : r.shrunk(isPin() ? 4.f * s : std::max(8.f, 10.f * s)),
                                         std::max(8.f, rad - 6.f), m_opacity);
        return;
    }

    // Landscape wide face: 2x1, 4x2 and the others of its group.
    const bool landscapeWideTile =
        hasWideFace();
    // Tall poster face: 2x3 (and legacy 1x2). 2x2 / 1x1 always use the icon path.
    const bool tallPosterTile =
        hasTallFace();

    // Folders always keep style chrome. Peeks, custom poster, and poster-wide
    // are drawn inside drawFolderStyle — never as a bare game-tile face.
    if (m_entryKind == GridEntryKind::Folder) {
        (void)landscapeWideTile;
        const int style = m_folderStyleIndex;
        const bool mosaic = switchu::folders::folderStyleHasPanel(style);
        const bool tallFolderPoster = tallPosterTile && m_folderCoverIsPoster
            && m_folderCover && m_folderCover->valid();
        const bool posterChrome = m_posterFrame || tallFolderPoster;
        // The classic folder draws its own silhouette and shadow: near full size.
        const float inset = isSolidFolder() ? 0.f : (posterChrome ? 6.f : (mosaic ? 4.f : 8.f)) * s;
        switchu::folders::FolderStyleDrawArgs args;
        args.renderer = &ren;
        args.bounds = folderBody(r.shrunk(inset));
        args.radius = isSolidFolder() ? rad : std::max(12.f, rad - 2.f);
        args.turn = turnedBy();
        args.open = m_folderOpen.value();
        args.games = m_folderPreviewCount;
        args.shells = m_folderShells;
        args.scale = s;
        args.opacity = m_opacity;
        args.styleIndex = style;
        args.accent = switchu::folders::colorForIndex(switchu::tones::apply(m_folderColorIndex, m_titleId));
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
        args.drawName = !m_posterFrame || !(hasFolderArt || isCardCase());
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
                                      wideRowTile || artShapeOf(m_shell) != RowShape::Square
                                          ? fitted(1.f, 1.f) : r.shrunk(8.f * s),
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
    if (m_shell == RowShape::CardSwitchTall && m_posterFrame) { // it fills the label, that is not as tall
        const nxui::Rect label = r.shrunk(8.f * s);
        ren.drawTextureSubRounded(m_tex, centeredCoverSource(*m_tex, label), label, rad - 3.f, iconTint);
        return;
    }
    ren.drawTextureRounded(m_tex, texRect, rad - 3.f, iconTint);
}
