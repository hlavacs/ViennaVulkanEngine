/**
 * @file swapchain.cpp
 * @brief SwapChain implementation.
 */

#include "VHInclude.h"
#include "VEInclude.h"

namespace vve {
    void SwapChain::createSwapchain() {
        // Build the swapchain
        vkb::SwapchainBuilder swapchainBuilder{ physicalDevice, device, surface };

        auto swapchainResult = swapchainBuilder
            .set_old_swapchain(VK_NULL_HANDLE)
            .use_default_format_selection()
            .use_default_present_mode_selection()
            .set_desired_present_mode(VK_PRESENT_MODE_MAILBOX_KHR) // optional override
            .set_image_usage_flags(VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT)
            .build();

        if (!swapchainResult) {
            throw std::runtime_error("Failed to create swapchain!");
        }

        vkb::Swapchain vkbSwapchain = swapchainResult.value();

        // Retrieve swapchain details
        swapChain = vkbSwapchain.swapchain;
        swapChainImages = vkbSwapchain.get_images().value();
        swapChainImageFormat = vkbSwapchain.image_format;
        swapChainExtent = vkbSwapchain.extent;



        for (VkImage vkimage : swapChainImages) {
            Image* image = new Image(vkimage, swapChainExtent.width, swapChainExtent.height, swapChainImageFormat, VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VK_IMAGE_ASPECT_COLOR_BIT, commandManager, device, physicalDevice);
            images.push_back(image);
        }

    }

    void SwapChain::cleanupSwapChain() {
        for (Image* image : images) {
            image->removeImageRefernece();
            delete image;
        }

        images = std::vector<Image*>{};
        vkDestroySwapchainKHR(device, swapChain, nullptr);
    }

    void SwapChain::createSyncObject() {

        imageAvailableSemaphores.resize(MAX_FRAMES_IN_FLIGHT);
        renderFinishedSemaphores.resize(swapChainImages.size());


        VkSemaphoreCreateInfo semaphoreInfo{};
        semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

        VkFenceCreateInfo fenceInfo{};
        fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;

        for (size_t i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
            if (vkCreateSemaphore(device, &semaphoreInfo, nullptr, &imageAvailableSemaphores[i]) != VK_SUCCESS) {

                throw std::runtime_error("failed to create synchronization objects for a frame!");
            }
        }

        for (size_t i = 0; i < renderFinishedSemaphores.size(); i++) {
            if (vkCreateSemaphore(device,&semaphoreInfo,nullptr,&renderFinishedSemaphores[i]) != VK_SUCCESS) {
                throw std::runtime_error(
                    "Failed to create render finished semaphore!");
            }
        }
    }

    SwapChain::SwapChain(VkPhysicalDevice physicalDevice, VkDevice device, VkSurfaceKHR surface, VkQueue presentQueue, CommandManager* commandManager, SDL_Window* window) :
        physicalDevice(physicalDevice), device(device), surface(surface), presentQueue(presentQueue), commandManager(commandManager), window(window) {
        createSwapchain();
        imageIndices.resize(MAX_FRAMES_IN_FLIGHT);
        createSyncObject();
    }

    SwapChain::~SwapChain() {
        for (auto semaphore : renderFinishedSemaphores) {
            vkDestroySemaphore(device, semaphore, nullptr);
        }

        for (auto semaphore : imageAvailableSemaphores) {
            vkDestroySemaphore(device, semaphore, nullptr);
        }

        cleanupSwapChain();
    }

    VkExtent2D SwapChain::getExtent() {
        return swapChainExtent;
    }

    VkFormat SwapChain::getFormat() {
        return swapChainImageFormat;
    }

    VkSwapchainKHR SwapChain::getSwapchain() {
        return swapChain;
    }

    uint32_t SwapChain::getImageIndex(int currentFrame) {
        return imageIndices[currentFrame];
    }

    void SwapChain::recreateSwapChain() {
        vkDeviceWaitIdle(device);
        cleanupSwapChain();
        createSwapchain();
    }

    VkResult SwapChain::acquireNextImage(int currentFrame) {
        uint32_t imageIndex;
        VkResult result = vkAcquireNextImageKHR(device, swapChain, UINT64_MAX, imageAvailableSemaphores[currentFrame], VK_NULL_HANDLE, &imageIndex);

        imageIndices[currentFrame] = imageIndex;

        return result;
    }

    void SwapChain::recordImageTransfer(int currentFrame, RenderTarget* target) {
        // transition it to color attachment optimal for imgui
        images[imageIndices[currentFrame]]->recordCopyFromImage(target->getImage(currentFrame), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, currentFrame);
    }

    void SwapChain::recordImagePresentLayoutTransition(int currentFrame) {
        //tansition image to present optimal after imgui
        images[imageIndices[currentFrame]]->transitionImageLayout(VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, commandManager->getCommandBufferPresent(currentFrame));
    }

    VkResult SwapChain::presentImage(int currentFrame) {
        VkPresentInfoKHR presentInfo{};
        presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;

        VkSemaphore renderCompletSemaphore = getRenderFinishedSemaphore(currentFrame);

        VkSemaphore signalSemaphores[] = { renderCompletSemaphore, imageAvailableSemaphores[currentFrame]};

        presentInfo.waitSemaphoreCount = 1;
        presentInfo.pWaitSemaphores = signalSemaphores;

        //VkSwapchainKHR swapChains[] = { swapChain };
        VkSwapchainKHR swapChains[] = { swapChain };
        presentInfo.swapchainCount = 1;
        presentInfo.pSwapchains = swapChains;
        presentInfo.pImageIndices = &imageIndices[currentFrame];
        presentInfo.pResults = nullptr; // Optional

        return vkQueuePresentKHR(presentQueue, &presentInfo);
    }

    VkSemaphore SwapChain::getImageAvailableSemaphore(int currentFrame) {
        return imageAvailableSemaphores[currentFrame];
    }

    VkSemaphore SwapChain::getRenderFinishedSemaphore(int currentFrame) {
        return renderFinishedSemaphores[imageIndices[currentFrame]];
    }

    void SwapChain::createImGuiFramebuffers(RenderTarget* depthTarget, VkRenderPass imguiRenderPass)
    {
        for (auto fb : framebuffers)
        {
            vkDestroyFramebuffer(device, fb, nullptr);
        }

        framebuffers.clear();
        framebuffers.resize(images.size());

        for (size_t i = 0; i < images.size(); i++)
        {
            std::array<VkImageView, 2> attachments =
            {
                images[i]->getImageView(),
                depthTarget->getImage(0)->getImageView()
            };

            VkFramebufferCreateInfo framebufferInfo{};
            framebufferInfo.sType =
                VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
            framebufferInfo.renderPass = imguiRenderPass;
            framebufferInfo.attachmentCount =
                static_cast<uint32_t>(attachments.size());
            framebufferInfo.pAttachments = attachments.data();
            framebufferInfo.width = swapChainExtent.width;
            framebufferInfo.height = swapChainExtent.height;
            framebufferInfo.layers = 1;

            if (vkCreateFramebuffer(
                device,
                &framebufferInfo,
                nullptr,
                &framebuffers[i]) != VK_SUCCESS)
            {
                throw std::runtime_error(
                    "Failed to create ImGui framebuffer!");
            }
        }
    }

    void SwapChain::recreateImGuiFrameBuffers(RenderTarget* depthTarget, VkRenderPass imguiRenderPass) {
        for (VkFramebuffer frameBuffer : framebuffers) {
            vkDestroyFramebuffer(device, frameBuffer, nullptr);
        }
        createImGuiFramebuffers(depthTarget, imguiRenderPass);
    }

    std::vector<VkFramebuffer> SwapChain::getImguiFrameBuffer() {
        return framebuffers;
    }
}
