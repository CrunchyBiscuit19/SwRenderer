#pragma once

#include <Renderer/SwEvents.h>
#include <Renderer/SwImmSubmit.h>
#include <Renderer/SwLogger.h>
#include <Renderer/SwRendererContext.h>
#include <Renderer/SwStagingRing.h>
#include <Renderer/SwStats.h>
#include <Renderer/SwSwapchain.h>
#include <Scene/SwScene.h>
#define SDL_MAIN_HANDLED
#include <SDL3/SDL.h>
#include <SDL3/SDL_events.h>
#include <vk_mem_alloc.h>

#include <functional>
#include <vulkan/vulkan.hpp>

struct SwVmaAllocator {
    VmaAllocator mAllocator{nullptr};

    SwVmaAllocator() = default;

    SwVmaAllocator(VmaAllocator allocator) : mAllocator(allocator) {};

    ~SwVmaAllocator() {
        if (mAllocator == nullptr) return;
        vmaDestroyAllocator(mAllocator);
        mAllocator = nullptr;
    }
};

class SwRenderer {
    enum class ValidationMode { None, Basic, Strict };

    static constexpr std::uint32_t VK_MAJOR_VERSION{1};
    static constexpr std::uint32_t VK_MINOR_VERSION{4};
    static constexpr std::uint32_t VK_PATCH_VERSION{0};
    static constexpr bool FULLSCREEN_ON_STARTUP{false};

private:
    SwLogger mLogger;
    vk::raii::Context mContext;
    vk::raii::Instance mInstance;
    vk::raii::PhysicalDevice mChosenGPU;
    vk::raii::Device mDevice;
    vk::PhysicalDeviceProperties mChosenGPUProperties{};
    vk::raii::DebugUtilsMessengerEXT mDebugMessenger;
    vk::raii::Queue mTransferQueue;
    std::uint32_t mTransferQueueFamily{0};
    vk::raii::Queue mComputeQueue;
    std::uint32_t mComputeQueueFamily{0};
    vk::raii::Queue mGraphicsQueue;
    std::uint32_t mGraphicsQueueFamily{0};
    SwVmaAllocator mAllocator;
    SwDescriptorAllocator mDescriptorAllocator;
    bool mIsInitialized{false};
    bool mStopRendering{false};
    std::chrono::steady_clock::time_point mLastFrameStart;

    SwImmSubmit mImmSubmit;
    SwStagingRing mStagingRing;
    SwSwapchain mSwapchain;
    SwStats mStats;
    SwEvents mEvents;

    SwScene mScene;

public:
    static SwRendererContext sRendererContext;

#if SW_ENABLE_DEBUG
    static constexpr ValidationMode VALIDATION_MODE{ValidationMode::Basic};
#else
    static constexpr ValidationMode VALIDATION_MODE{ValidationMode::None};
#endif
    static constexpr std::uint32_t ONE_SECOND_IN_MS{1000};
    static constexpr std::uint32_t EXPECTED_FRAME_RATE{60};
    static constexpr std::uint64_t PRESENT_WAIT_TIMEOUT_NS{100'000'000};
    static constexpr float MAX_FRAME_TIME_MS{50.f};
    static constexpr std::uint32_t MAX_1D_WORKGROUP_THREADS{1024};
    static constexpr std::uint32_t MAX_2D_WORKGROUP_THREADS{32};
    static constexpr std::uint32_t MAX_3D_WORKGROUP_THREADS{8};
    static constexpr std::uint32_t MAX_DESCRIPTOR_SETS{1 << 12};

    SwRenderer();

    inline SwRendererContext& getRendererInfo() { return sRendererContext; };

    inline std::uint64_t getFrameNumber() const { return mSwapchain.getFrameNumber(); };

    void run();
    void draw();

    ~SwRenderer();
}; 