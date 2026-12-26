#pragma once

#include <cstdint>
#include <cstring>
#include <vector>
#include <memory>

#ifdef NXUI_BACKEND_DEKO3D
#include <deko3d.hpp>
#include <switch.h>
#else
// SDL2 backend — forward declare what we need
struct SDL_Window;
struct SDL_Renderer;
struct SDL_Texture;
#include <switch.h>
#endif

namespace nxui {

#ifdef NXUI_BACKEND_DEKO3D
inline constexpr uint32_t kGpuAlign = DK_MEMBLOCK_ALIGNMENT;   // 0x1000

struct GpuPool {
    dk::UniqueMemBlock block;
    uint32_t size  = 0;
    uint32_t used  = 0;
    void*    cpuBase = nullptr;
    DkGpuAddr gpuBase = 0;

    bool create(dk::Device dev, uint32_t sz, uint32_t flags) {
        size = (sz + kGpuAlign - 1) & ~(kGpuAlign - 1);
        block = dk::MemBlockMaker{dev, size}.setFlags(flags).create();
        if (flags & DkMemBlockFlags_CpuUncached)
            cpuBase = block.getCpuAddr();
        gpuBase = block.getGpuAddr();
        used = 0;
        return true;
    }

    uint32_t alloc(uint32_t bytes, uint32_t align = 256) {
        uint32_t off = (used + align - 1) & ~(align - 1);
        if (off + bytes > size) return UINT32_MAX;
        used = off + bytes;
        return off;
    }

    DkGpuAddr gpuAddr(uint32_t off = 0) const { return gpuBase + off; }
    void*     cpuAddr(uint32_t off = 0) const { return (uint8_t*)cpuBase + off; }
};
#endif // NXUI_BACKEND_DEKO3D

class GpuDevice {
public:
    static constexpr int FB_WIDTH  = 1280;
    static constexpr int FB_HEIGHT = 720;
    // Three: with two, a frame a little over 16.7 ms (CPU and GPU together) had
    // to wait for the next vblank and showed as a stuck one.
    static constexpr int NUM_FB    = 3;

    static constexpr int MAX_TEXTURES   = 2048;
    static constexpr int MAX_SAMPLERS   = 16;
    static constexpr int MAX_VERTICES   = 81920; // a frame's; what does not fit is not drawn (two pages of 8x5 cartridges: 67k)
    static constexpr int VTX_BUF_SIZE   = MAX_VERTICES * 60;
    static constexpr int IDX_BUF_SIZE   = 256;
    static constexpr int VS_UBO_SIZE    = 256;
    static constexpr int FS_UBO_SIZE    = 256;
    static constexpr int FS_UBO_RING    = 512;
    static constexpr int CMD_BUF_SIZE   = 256 * 1024;
    static constexpr int CODE_POOL_SIZE = 256 * 1024;

    bool initialize();
    void shutdown();

    int  beginFrame();
    void endFrame();
    void waitIdle();

    /// Present every `interval` vblanks (1 = 60 Hz, 2 = a steady 30 Hz for an
    /// idle UI). Free when unchanged; kept across swapchain rebuilds.
    void setSwapInterval(uint32_t interval);
    uint32_t swapInterval() const { return m_swapInterval; }

    /// What the GPU took to draw the latest frame known to be finished (a few
    /// frames back). 0 = unknown.
    float gpuMs() const { return m_gpuMs; }

    /// The same for a part of it: from mark 2n to mark 2n + 1. 0 = not drawn.
    static constexpr int kTimedParts = 2;
    float partMs(int part) const { return m_partMs[part]; }

    /// Rebuild the deko3d swapchain after a console sleep. The vi layer's
    /// buffer queue goes stale across sleep and PresentQueue::acquireImage()
    /// blocks forever; dropping and re-creating the swapchain re-establishes it
    /// so the first frame after wake can be presented again.
    void recreateSwapchain();

    /// Close and re-open the default NWindow (same managed layer id), then
    /// rebuild the swapchain. Used once when a Frame Tap viewer connects so
    /// setPreallocatedBuffer / queueBuffer go through FT's vi mitm (registered
    /// ~30s after boot, after SwitchU's first window was already open).
    void remountDisplayForCaptureMitm();

    /// Copy the most recently presented framebuffer into tightly-packed RGBA8.
    /// When halfRes is true, downsamples to FB_WIDTH/2 x FB_HEIGHT/2 via the
    /// existing offscreen target. Must be called outside beginFrame/endFrame
    /// (e.g. from Activity::onAfterPresent).
    bool downloadFramebufferRgba(std::vector<uint8_t>& outRgba,
                                 int& outW, int& outH,
                                 bool halfRes = true);

    int  width()  const { return FB_WIDTH; }
    int  height() const { return FB_HEIGHT; }

#ifdef NXUI_BACKEND_DEKO3D
    // deko3d-specific accessors
    dk::Device   device()  const { return m_dev; }
    dk::Queue    queue()   const { return m_queue; }
    dk::CmdBuf  cmdBuf()  const { return m_cmdbuf[m_slot]; }
    int          slot()    const { return m_slot; }

    GpuPool& codePool()  { return m_codePool; }
    GpuPool& dataPool()  { return m_dataPool; }
    GpuPool& imagePool() { return m_imagePool; }

    DkGpuAddr imgDescGpuAddr()  const { return m_dataPool.gpuAddr(m_imgDescOff); }
    DkGpuAddr samDescGpuAddr()  const { return m_dataPool.gpuAddr(m_samDescOff); }
    void*     imgDescCpuAddr()  const { return m_dataPool.cpuAddr(m_imgDescOff); }
    void*     samDescCpuAddr()  const { return m_dataPool.cpuAddr(m_samDescOff); }

    DkGpuAddr vtxGpuAddr(int frame)   const { return m_dataPool.gpuAddr(m_vtxOff[frame]); }
    void*     vtxCpuAddr(int frame)   const { return m_dataPool.cpuAddr(m_vtxOff[frame]); }
    DkGpuAddr idxGpuAddr(int frame)   const { return m_dataPool.gpuAddr(m_idxOff[frame]); }
    void*     idxCpuAddr(int frame)   const { return m_dataPool.cpuAddr(m_idxOff[frame]); }
    DkGpuAddr vsUboGpuAddr(int frame) const { return m_dataPool.gpuAddr(m_vsUboOff[frame]); }
    void*     vsUboCpuAddr(int frame) const { return m_dataPool.cpuAddr(m_vsUboOff[frame]); }
    DkGpuAddr fsUboGpuAddr(int frame) const { return m_dataPool.gpuAddr(m_fsUboOff[frame]); }
    void*     fsUboCpuAddr(int frame) const { return m_dataPool.cpuAddr(m_fsUboOff[frame]); }
    DkGpuAddr nextFsUboGpuAddr(int frame) {
        const uint32_t index = m_fsUboRingPos[frame];
        m_fsUboRingPos[frame] = (index + 1u) % FS_UBO_RING;
        return m_dataPool.gpuAddr(m_fsUboOff[frame] + index * FS_UBO_SIZE);
    }
    void resetFsUboRing(int frame) { m_fsUboRingPos[frame] = 0; }

    struct ImageAlloc {
        dk::MemBlock block;
        uint32_t     offset = 0;
        bool valid() const { return (bool)block; }
    };

    ImageAlloc allocImageFromPool(uint32_t size, uint32_t alignment = 0);
    void resetImagePool();
    dk::UniqueMemBlock allocImageMemory(uint32_t size);
    void freeImageMemory(uint32_t size);
    // The budget's side only: the caller frees the block itself once the GPU
    // is done with it (Renderer::retireImageMemory, frames later, no waiting).
    void forgetImageMemory(uint32_t size);

    // The menu applet reserves a 224 MiB heap. Keep the dynamic image cache
    // well below that process ceiling so CPU-side decodes, audio and Deko's
    // fixed framebuffer/offscreen pools retain comfortable headroom.
    static constexpr uint64_t kDefaultImageBudget = 64u * 1024u * 1024u;
    // Process free-memory cushion before accepting a new image alloc.
    // Default 2 MiB keeps SwitchU lush; raise temporarily (e.g. Frame Tap
    // viewer light path) so concurrent sysmodules keep remount headroom.
    // Light target must stay below typical free-after-reclaim or every
    // icon/menu/font alloc is refused and the shell goes empty (soak 2026-10-27).
    static constexpr uint64_t kDefaultAllocationHeadroom = 2ull * 1024ull * 1024ull;
    // After reclaim+GPU release; clamped to free − UI reserve at enter time.
    static constexpr uint64_t kFrameTapLightAllocationHeadroom = 16ull * 1024ull * 1024ull;
    // Always leave this much process free for UI reloads while light.
    static constexpr uint64_t kFrameTapLightUiReserve = 6ull * 1024ull * 1024ull;
    uint64_t imageMemoryUsed() const { return m_imageMemUsed; }
    uint64_t imageMemoryBudget() const { return m_imageBudget; }
    // A process that got a larger heap than the one above may hold more images.
    void setImageMemoryBudget(uint64_t bytes) { m_imageBudget = bytes; }
    uint64_t imageMemoryAvailable() const {
        return m_imageMemUsed < m_imageBudget ? m_imageBudget - m_imageMemUsed : 0;
    }
    uint64_t allocationHeadroom() const { return m_allocationHeadroom; }
    void setAllocationHeadroom(uint64_t bytes) { m_allocationHeadroom = bytes; }


    using LogSink = void (*)(const char* message);
    static void setLogSink(LogSink sink) { s_logSink = sink; }
    static void logGpu(const char* fmt, ...);

    bool uploadTexture(dk::Image& dst, const void* pixels, uint32_t size, uint32_t width, uint32_t height);
    // Replaces one rectangle of an existing image. Runs on the same queue as the
    // frames, so it is ordered after whatever already sampled the old pixels.
    bool uploadTextureRegion(dk::Image& dst, const void* pixels, uint32_t x, uint32_t y,
                             uint32_t width, uint32_t height);
    void beginTextureUploadBatch();
    void endTextureUploadBatch();
    void waitForTextureUploads();

    static constexpr int NUM_OFFSCREEN = 3;
    dk::Image&       offscreenImage(int i)       { return m_offImages[i]; }
    const dk::Image& offscreenImage(int i) const { return m_offImages[i]; }
    bool offscreenReady() const { return m_offscreenReady; }
    void mark(int mark);

    dk::Image&       fbImage(int i)       { return m_fbImages[i]; }
    const dk::Image& fbImage(int i) const { return m_fbImages[i]; }
    dk::Image&       dsImage()            { return m_dsImage; }
    const dk::Image& dsImage() const      { return m_dsImage; }
#else
    // SDL2-specific accessors
    SDL_Renderer* sdlRenderer() const { return m_sdlRenderer; }
    SDL_Window*   sdlWindow()   const { return m_sdlWindow; }
    int           slot()        const { return m_slot; }

    // Stubs for pool-based allocation (SDL2 uses SDL_CreateTexture directly)
    void resetImagePool() {}
    static constexpr int NUM_OFFSCREEN = 3;
    bool offscreenReady() const { return false; }
    uint64_t imageMemoryUsed() const { return 0; }
    uint64_t imageMemoryBudget() const { return UINT64_MAX; }
    void setImageMemoryBudget(uint64_t) {}
    uint64_t imageMemoryAvailable() const { return UINT64_MAX; }
    static constexpr uint64_t kDefaultAllocationHeadroom = 2ull * 1024ull * 1024ull;
    static constexpr uint64_t kFrameTapLightAllocationHeadroom = 16ull * 1024ull * 1024ull;
    static constexpr uint64_t kFrameTapLightUiReserve = 6ull * 1024ull * 1024ull;
    uint64_t allocationHeadroom() const { return kDefaultAllocationHeadroom; }
    void setAllocationHeadroom(uint64_t) {}
#endif

private:
    uint32_t m_swapInterval = 1;
    float m_gpuMs = 0.f;
    float m_partMs[kTimedParts] {};
#ifdef NXUI_BACKEND_DEKO3D
    void createFramebuffers();
    void createDepthStencil();
    void createOffscreenTargets();

    dk::UniqueDevice    m_dev;
    dk::UniqueQueue     m_queue;
    dk::UniqueCmdBuf    m_cmdbuf[NUM_FB];
    dk::UniqueCmdBuf    m_uploadCmdbuf;
    dk::UniqueSwapchain m_swapchain;

    GpuPool m_fbPool;
    GpuPool m_dsPool;
    GpuPool m_cmdPool[NUM_FB];
    GpuPool m_uploadCmdPool;
    GpuPool m_codePool;
    GpuPool m_dataPool;
    GpuPool m_imagePool;
    GpuPool m_stagingPool;

    dk::Image  m_fbImages[NUM_FB];
    dk::Image  m_dsImage;
    dk::Image  m_offImages[NUM_OFFSCREEN];
    GpuPool    m_offPool;
    bool       m_offscreenReady = false;

    // Per-slot fences: signalled in endFrame, waited in beginFrame, so that
    // the CPU never overwrites command/vertex memory the GPU is still reading.
    dk::Fence  m_frameFences[NUM_FB];
    dk::Fence  m_uploadFence;        // a batch's: it uses all the upload memory
    // Single uploads take turns through these: each has its own fence, a part
    // of the command memory and of the staging pool (a big picture gets its own
    // block). One waits only when its slot's copy, 16 uploads back, is still
    // running, not for the frame being drawn. (From HomeNX.)
    static constexpr int kUploadSlots = 16;
    struct UploadSlot {
        dk::Fence fence;
        dk::UniqueMemBlock staging;
        bool busy = false;
    };
    UploadSlot m_uploadSlots[kUploadSlots];
    int        m_uploadNext = 0;
    bool submitUpload(dk::Image& dst, const void* pixels, uint32_t size,
                      const DkImageRect& rect);
    bool       m_uploadBatchActive = false;
    bool       m_uploadInFlight = false;
    unsigned   m_uploadBatchCount = 0;

    uint32_t m_vtxOff[NUM_FB] {};
    uint32_t m_idxOff[NUM_FB] {};
    uint32_t m_vsUboOff[NUM_FB] {};
    uint32_t m_fsUboOff[NUM_FB] {};
    uint32_t m_fsUboRingPos[NUM_FB] {};
    uint32_t m_timeOff[NUM_FB] {};      // GPU reports: frame start and end, then the marks
    uint32_t m_marked[NUM_FB] {};       // which marks, a bit each
    bool     m_timeWritten[NUM_FB] {};
    uint32_t m_imgDescOff = 0;
    uint32_t m_samDescOff = 0;

    uint64_t m_imageMemUsed = 0;
    uint64_t m_imageBudget = kDefaultImageBudget;
    uint64_t m_poolMemUsed  = 0;
    uint64_t m_allocationHeadroom = kDefaultAllocationHeadroom;
    static inline LogSink s_logSink = nullptr;

    static constexpr uint32_t kImageChunkSize = 2u * 1024u * 1024u;
    struct ImagePoolChunk {
        dk::UniqueMemBlock block;
        uint32_t size = 0;
        uint32_t used = 0;
    };
    std::vector<ImagePoolChunk> m_imageChunks;
#else
    SDL_Window*   m_sdlWindow   = nullptr;
    SDL_Renderer* m_sdlRenderer = nullptr;
#endif
    int m_slot = -1;
};

} // namespace nxui
