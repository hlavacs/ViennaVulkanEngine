#pragma once

/**
 * @file swapchain.h
 * @brief Swapchain creation, acquisition, and presentation helpers.
 */

namespace vve {
    /** Manages the Vulkan swapchain and per-frame semaphores. */
    class SwapChain {
    private:
        VkPhysicalDevice physicalDevice;
        VkDevice device;
        VkSurfaceKHR surface;
        CommandManager* commandManager;
        SDL_Window* window;

        VkSwapchainKHR swapChain;
        std::vector<VkImage> swapChainImages;
        std::vector<Image*> images;
        VkFormat swapChainImageFormat;
        VkExtent2D swapChainExtent;
        VkQueue presentQueue;

        //only required for imgui!
        std::vector<VkFramebuffer> framebuffers{};
        VkRenderPass imguiRenderPass = VK_NULL_HANDLE;

        std::vector<VkSemaphore> imageAvailableSemaphores;
        std::vector<VkSemaphore> renderFinishedSemaphores;

        std::vector<uint32_t> imageIndices;

        void createSwapchain();

        void cleanupSwapChain();

        void createSyncObject();


    public:
        /**
         * @param physicalDevice Physical device for surface support queries.
         * @param device Logical device.
         * @param surface Window surface.
         * @param presentQueue Present queue handle.
         * @param commandManager Command manager for copy/transition.
         * @param window SDL window pointer.
         */
        SwapChain(VkPhysicalDevice physicalDevice, VkDevice device, VkSurfaceKHR surface, VkQueue presentQueue, CommandManager* commandManager, SDL_Window* window);

        /** Release swapchain resources. */
        ~SwapChain();

        /** @return Swapchain image extent. */
        VkExtent2D getExtent();

        /** @return Swapchain image format. */
        VkFormat getFormat();

        /** @return Swapchain handle. */
        VkSwapchainKHR getSwapchain();

        /**
         * @param currentFrame Frame index.
         * @return Swapchain image index for the frame.
         */
        uint32_t getImageIndex(int currentFrame);

        /** Recreate swapchain and dependent resources. */
        void recreateSwapChain();

        /**
         * Acquire the next swapchain image.
         * @param currentFrame Frame index.
         */
        VkResult acquireNextImage(int currentFrame);

        /**
         * Record image transfer from a render target to the swapchain image.
         * @param currentFrame Frame index.
         * @param target Source render target.
         */
        void recordImageTransfer(int currentFrame, RenderTarget* target);

        void recordImagePresentLayoutTransition(int currentFrame);

        /**
         * Present the current swapchain image.
         * @param currentFrame Frame index.
         * @param renderCompletSemaphore Semaphore to wait on before present.
         */
        VkResult presentImage(int currentFrame);

        /**
         * @param currentFrame Frame index.
         * @return Image-available semaphore for the frame.
         */
        VkSemaphore getImageAvailableSemaphore(int currentFrame);

        VkSemaphore getRenderFinishedSemaphore(int currentFrame);

        void createImGuiFramebuffers(RenderTarget* depthTarget, VkRenderPass imguiRenderPass);

        void recreateImGuiFrameBuffers(RenderTarget* depthTarget, VkRenderPass imguiRenderPass);

        std::vector<VkFramebuffer> getImguiFrameBuffer();
    };

}
