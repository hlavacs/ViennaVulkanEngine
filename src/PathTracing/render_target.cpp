/**
 * @file render_target.cpp
 * @brief RenderTarget implementation.
 */

#include "VHInclude.h"
#include "VEInclude.h"

namespace vve {
	RenderTarget::RenderTarget(uint32_t width, uint32_t height, VkFormat format, VkImageUsageFlags usage, VkImageAspectFlags aspectFlags, CommandManager* commandManager, VkDevice& device, VkPhysicalDevice& physicalDevice) :
		commandManager(commandManager), device(device), physicalDevice(physicalDevice), format(format) {
		for (int i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
			Image* image = new Image(width, height, format, VK_IMAGE_TILING_OPTIMAL, usage, aspectFlags, commandManager, device, physicalDevice);
			images.push_back(image);
		}
		clearColor.color = { {0.0f, 0.0f, 0.0f, 1.0f} };
	}

	RenderTarget::RenderTarget(uint32_t width, uint32_t height, VkFormat format, VkImageUsageFlags usage, VkImageAspectFlags aspectFlags, CommandManager* commandManager, VkDevice& device, VkPhysicalDevice& physicalDevice, VkClearColorValue clearColorValue) :
		commandManager(commandManager), device(device), physicalDevice(physicalDevice), format(format) {
		for (int i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
			Image* image = new Image(width, height, format, VK_IMAGE_TILING_OPTIMAL, usage, aspectFlags, commandManager, device, physicalDevice);
			images.push_back(image);
		}
		clearColor.color = clearColorValue;
	}

	RenderTarget::~RenderTarget() {
		for (Image* image : images) {
			delete image;
		}
	}


	Image* RenderTarget::getImage(int currentFrame) {
		return images[currentFrame];
	}

	VkFormat RenderTarget::getFormat() {
		return format;
	}

	void RenderTarget::recreateRenderTarget(uint32_t width, uint32_t height) {
		for (Image* image : images) {
			image->recreateImage(width, height);
		}
	}

	VkClearValue RenderTarget::getClearColor() {
		return clearColor;
	}

	void RenderTarget::recordClearRenderTarget(int currentFrame) {
		images[currentFrame]->recordClearImage(currentFrame);
	}

	void RenderTarget::recordClearRenderTargetAllFrames(int currentFrame) {
		for (Image* image : images) {
			image->recordClearImage(currentFrame);
		}
	}


	PerFrameDescriptorPlacment* RenderTarget::getDescriptorInput(size_t binding, VkShaderStageFlags stageFlags) {

		std::vector<DescriptorInput*> descriptors;

		for (Image* image : images) {
			DescriptorImageInput* descriptorInput = new DescriptorImageInput(image, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, stageFlags);
			descriptors.push_back(descriptorInput);
		}

		return new PerFrameDescriptorPlacment(descriptors, binding);
	}

	PerFrameDescriptorPlacment* RenderTarget::getDescriptorInput(size_t binding, VkShaderStageFlags stageFlags, VkSampler sampler) {

		std::vector<DescriptorInput*> descriptors;

		for (Image* image : images) {
			DescriptorImageInput* descriptorInput = new DescriptorImageInput(image, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, stageFlags, sampler);
			descriptors.push_back(descriptorInput);
		}

		return new PerFrameDescriptorPlacment(descriptors, binding);
	}

}
