/**
 * @file vrt_renderer.cpp
 * @brief RendererRayTraced implementation.
 */

#include "VHInclude.h"
#include "VEInclude.h"


namespace vve {
    RendererRayTraced::RendererRayTraced(std::string systemName, Engine& engine, std::string windowName)
        : System{ systemName, engine }, m_windowName(windowName), gen(std::random_device{}()), dist(std::numeric_limits<uint32_t>::min(), std::numeric_limits<uint32_t>::max()) {


        engine.RegisterCallbacks({
            { this,  3500, "INIT", [this](Message& message) { return OnInit(message); } },
            { this,  2000, "PREPARE_NEXT_FRAME", [this](Message& message) { return OnPrepareNextFrame(message); } },
            { this,  2000, "RECORD_NEXT_FRAME", [this](Message& message) { return OnRecordNextFrame(message); } },
            { this,      0, "RENDER_NEXT_FRAME", [this](Message& message) { return OnRenderNextFrame(message); } },
            { this,     0, "QUIT", [this](Message& message) { return OnQuit(message); } },
            });

    };

    bool RendererRayTraced::OnQuit(Message message) {
        vkDeviceWaitIdle(device);
        //Free descriptor sets

        delete commonDescriptors;
        delete reprojectionPassDescriptors;
        delete rtDescriptors;
        delete instantRadiosityDescriptors;
        delete mortonCodeDescriptors;
        delete pdfEstimationDescriptors;
        delete scoringDescriptors;
        delete scoringVisualizationDescriptors;
        delete limitDescriptors;
        delete sortDescriptorsAB;
        delete sortDescriptorsBA;
        delete histogramDescriptorsAB;
        delete histogramDescriptorsBA;
        delete rtTargetsDescriptors;
        delete combinePassDescriptors;


        //piplines
        rasterizer->freeResources();
        raytracer_direct->freeResources();
        raytracer_indirect->freeResources();
        InstantRadiosityTesting->freeResources();
        InstantRadiosityNaiveSampling->freeResources();
        vplGenerationRandomReplacment->freeResources();
        combinePass->freeResources();
        scoringVisualization->freeResources();
        reprojectionPass->freeResources();
        restir_temporal->freeResources();
        restir_spatial->freeResources();
        restirGI_temporal->freeResources();
        restirGI_spatial->freeResources();
        restir_IR_temporal->freeResources();
        restir_IR_spatial->freeResources();

        vkDestroySampler(device, targetSampler, nullptr);

        //buffers
        lightManager->freeResources();
        textureManager->freeResources();
        materialManager->freeResources();
        objectManager->freeResources();
        commandManager->freeResources();

        for (HostBuffer<UniformBufferObject>* buffer : uniformBuffer_c) {
            delete buffer;
        }

        for (HostBuffer<BidirectionalUniforms>* buffer : bidirectionalUniformsBuffer) {
            delete buffer;
        }

        for (HostBuffer<InstantRadiosityUniforms>* buffer : instantRadiosityUniformsBuffer) {
            delete buffer;
        }

        //render targets
        for (RenderTarget* target : allTargets) {
            delete target;
        }

        delete reservoirDI_A;
        delete reservoirDI_B;

        delete reservoirGI_A;
        delete reservoirGI_B;

        delete reservoirIR_A;
        delete reservoirIR_B;

        delete vplCache;
        delete vplCacheShading;
        delete scoringMetrics;

        delete swapchain;
        vkDestroyDevice(device, nullptr);
        vkDestroySurfaceKHR(instance, surface, nullptr);
        vkDestroyDebugUtilsMessengerEXT(instance, vkbInstance.debug_messenger, nullptr);
        vkDestroyInstance(instance, nullptr);

        return false;
    }

    RendererRayTraced::~RendererRayTraced() {
        std::cout << "main destructor called \n";
    }

    PerFrameDescriptorPlacment* RendererRayTraced::getUniformBufferDescriptorInput(int binding, VkShaderStageFlags stageFlags) {
        std::vector<DescriptorInput*> uniformBufferDescriptorInputs{};
        for (GenericBuffer* buffer : uniformBuffer_c) {
            DescriptorBufferInput* descriptorInput = new DescriptorBufferInput(buffer, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, stageFlags);
            uniformBufferDescriptorInputs.push_back(descriptorInput);
        }
        return new PerFrameDescriptorPlacment(uniformBufferDescriptorInputs, binding);
    }

    PerFrameDescriptorPlacment* RendererRayTraced::getBidirectionalUniformBufferDescriptorInput(int binding, VkShaderStageFlags stageFlags) {
        std::vector<DescriptorInput*> uniformBufferDescriptorInputs{};
        for (GenericBuffer* buffer : bidirectionalUniformsBuffer) {
            DescriptorBufferInput* descriptorInput = new DescriptorBufferInput(buffer, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, stageFlags);
            uniformBufferDescriptorInputs.push_back(descriptorInput);
        }
        return new PerFrameDescriptorPlacment(uniformBufferDescriptorInputs, binding);
    }

    PerFrameDescriptorPlacment* RendererRayTraced::getInstantRadiosityUniformBufferDescriptorInput(int binding, VkShaderStageFlags stageFlags) {
        std::vector<DescriptorInput*> uniformBufferDescriptorInputs{};
        for (GenericBuffer* buffer : instantRadiosityUniformsBuffer) {
            DescriptorBufferInput* descriptorInput = new DescriptorBufferInput(buffer, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, stageFlags);
            uniformBufferDescriptorInputs.push_back(descriptorInput);
        }
        return new PerFrameDescriptorPlacment(uniformBufferDescriptorInputs, binding);
    }

    void RendererRayTraced::createCommonDescriptors() {
        commonDescriptors = new DescriptorManager(device);

        PerFrameDescriptorPlacment* uniformBufferDescriptors = getUniformBufferDescriptorInput(0, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_RAYGEN_BIT_KHR);
        commonDescriptors->addDescriptorInput(uniformBufferDescriptors);
        commonDescriptors->addDescriptorInput(materialManager->getMaterialDescriptorInput(1, VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        commonDescriptors->addDescriptorInput(textureManager->getTextureDescriptorInput(2, VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        commonDescriptors->finalize();
    }

    void RendererRayTraced::createRtDescriptors() {
        rtDescriptors = new DescriptorManager(device);

        rtDescriptors->addDescriptorInput(objectManager->getTlasDescriptorInput(0, VK_SHADER_STAGE_RAYGEN_BIT_KHR | VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR | VK_SHADER_STAGE_MISS_BIT_KHR));
        rtDescriptors->addDescriptorInput(objectManager->getVertexDescriptorInput(1, VK_SHADER_STAGE_RAYGEN_BIT_KHR | VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR | VK_SHADER_STAGE_MISS_BIT_KHR));
        rtDescriptors->addDescriptorInput(objectManager->getIndexDescriptorInput(2, VK_SHADER_STAGE_RAYGEN_BIT_KHR | VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR | VK_SHADER_STAGE_MISS_BIT_KHR));
        rtDescriptors->addDescriptorInput(objectManager->getInstanceDescriptorInput(3, VK_SHADER_STAGE_RAYGEN_BIT_KHR | VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR | VK_SHADER_STAGE_MISS_BIT_KHR));
        rtDescriptors->addDescriptorInput(lightManager->getLightDescriptorInput(4, VK_SHADER_STAGE_RAYGEN_BIT_KHR | VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR | VK_SHADER_STAGE_MISS_BIT_KHR));

        rtDescriptors->finalize();
    }

    void RendererRayTraced::createInstantRadiosityDescriptors() {
        instantRadiosityDescriptors = new DescriptorManager(device);

        instantRadiosityDescriptors->addDescriptorInput(objectManager->getTlasDescriptorInput(0, VK_SHADER_STAGE_RAYGEN_BIT_KHR | VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR | VK_SHADER_STAGE_MISS_BIT_KHR));
        instantRadiosityDescriptors->addDescriptorInput(objectManager->getVertexDescriptorInput(1, VK_SHADER_STAGE_RAYGEN_BIT_KHR | VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR | VK_SHADER_STAGE_MISS_BIT_KHR));
        instantRadiosityDescriptors->addDescriptorInput(objectManager->getIndexDescriptorInput(2, VK_SHADER_STAGE_RAYGEN_BIT_KHR | VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR | VK_SHADER_STAGE_MISS_BIT_KHR));
        instantRadiosityDescriptors->addDescriptorInput(objectManager->getInstanceDescriptorInput(3, VK_SHADER_STAGE_RAYGEN_BIT_KHR | VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR | VK_SHADER_STAGE_MISS_BIT_KHR));
        instantRadiosityDescriptors->addDescriptorInput(lightManager->getLightDescriptorInput(4, VK_SHADER_STAGE_RAYGEN_BIT_KHR | VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR | VK_SHADER_STAGE_MISS_BIT_KHR));

        std::cout << "vplCache \n";
        instantRadiosityDescriptors->addDescriptorInput(vplCache->getDescriptorInput(5, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        std::cout << "ubo \n";
        PerFrameDescriptorPlacment* uniformBidirectionalBufferDescriptors = getInstantRadiosityUniformBufferDescriptorInput(6, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_RAYGEN_BIT_KHR);
        instantRadiosityDescriptors->addDescriptorInput(uniformBidirectionalBufferDescriptors);

        instantRadiosityDescriptors->finalize();
    }

    void RendererRayTraced::createRtTargetsDescriptors() {
        rtTargetsDescriptors = new DescriptorManager(device);

        rtTargetsDescriptors->addDescriptorInput(albedoTarget->getDescriptorInput(0, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        rtTargetsDescriptors->addDescriptorInput(normalTarget->getDescriptorInput(1, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        rtTargetsDescriptors->addDescriptorInput(trueNormalTarget->getDescriptorInput(2, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        rtTargetsDescriptors->addDescriptorInput(specTarget->getDescriptorInput(3, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        rtTargetsDescriptors->addDescriptorInput(positionTarget->getDescriptorInput(4, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        rtTargetsDescriptors->addDescriptorInput(shadingNormalTarget->getDescriptorInput(5, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        rtTargetsDescriptors->addDescriptorInput(RtTarget->getDescriptorInput(6, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        rtTargetsDescriptors->finalize();
        rtTargetsDescriptors->update();
    }

    void RendererRayTraced::createVPLGenerationDescriptors() {
        vplGenerationDescriptors = new DescriptorManager(device);

        vplGenerationDescriptors->addDescriptorInput(normalTarget->getDescriptorInput(0, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        vplGenerationDescriptors->addDescriptorInput(positionTarget->getDescriptorInput(1, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        vplGenerationDescriptors->addDescriptorInput(vplCacheShading->getDescriptorInput(2, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        vplGenerationDescriptors->addDescriptorInput(vplLimits->getDescriptorInput(3, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        vplGenerationDescriptors->addDescriptorInput(sort_indices_A->getDescriptorInput(4, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        vplGenerationDescriptors->addDescriptorInput(mutationPixelInedx->getDescriptorInput(5, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        vplGenerationDescriptors->addDescriptorInput(RtTarget->getDescriptorInput(6, VK_SHADER_STAGE_RAYGEN_BIT_KHR));


        vplGenerationDescriptors->finalize();
        vplGenerationDescriptors->update();
    }

    void RendererRayTraced::createCombinePassDescriptors() {
        combinePassDescriptors = new DescriptorManager(device);

        PerFrameDescriptorPlacment* uniformBufferDescriptors = getUniformBufferDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT);
        combinePassDescriptors->addDescriptorInput(uniformBufferDescriptors);
        combinePassDescriptors->addDescriptorInput(RtTarget->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));
        combinePassDescriptors->addDescriptorInput(albedoTarget->getDescriptorInput(2, VK_SHADER_STAGE_COMPUTE_BIT));
        combinePassDescriptors->addDescriptorInput(lightingReprojectedTarget->getDescriptorInput(3, VK_SHADER_STAGE_COMPUTE_BIT));
        combinePassDescriptors->addDescriptorInput(lightingPreviousTarget->getDescriptorInput(4, VK_SHADER_STAGE_COMPUTE_BIT));
        combinePassDescriptors->addDescriptorInput(reprojectionErrorTarget->getDescriptorInput(5, VK_SHADER_STAGE_COMPUTE_BIT));
        combinePassDescriptors->addDescriptorInput(combinedTarget->getDescriptorInput(6, VK_SHADER_STAGE_COMPUTE_BIT));
        combinePassDescriptors->addDescriptorInput(accumulatedLightingTarget->getDescriptorInput(7, VK_SHADER_STAGE_COMPUTE_BIT));
        combinePassDescriptors->addDescriptorInput(accumulatedFrameCount->getDescriptorInput(8, VK_SHADER_STAGE_COMPUTE_BIT));


        combinePassDescriptors->finalize();
        combinePassDescriptors->update();
    }

    void RendererRayTraced::createReprojectPassDescriptors() {
        reprojectionPassDescriptors = new DescriptorManager(device);

        PerFrameDescriptorPlacment* uniformBufferDescriptors = getUniformBufferDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT);
        reprojectionPassDescriptors->addDescriptorInput(uniformBufferDescriptors);
        reprojectionPassDescriptors->addDescriptorInput(positionTarget->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));
        reprojectionPassDescriptors->addDescriptorInput(positionPreviousTarget->getDescriptorInput(2, VK_SHADER_STAGE_COMPUTE_BIT, targetSampler));
        reprojectionPassDescriptors->addDescriptorInput(lightingPreviousTarget->getDescriptorInput(3, VK_SHADER_STAGE_COMPUTE_BIT, targetSampler));
        reprojectionPassDescriptors->addDescriptorInput(lightingReprojectedTarget->getDescriptorInput(4, VK_SHADER_STAGE_COMPUTE_BIT));
        reprojectionPassDescriptors->addDescriptorInput(reprojectionErrorTarget->getDescriptorInput(5, VK_SHADER_STAGE_COMPUTE_BIT));

        reprojectionPassDescriptors->addDescriptorInput(positionReprojectedTarget->getDescriptorInput(6, VK_SHADER_STAGE_COMPUTE_BIT));

        reprojectionPassDescriptors->addDescriptorInput(reservoirDI_A->getDescriptorInput(7, VK_SHADER_STAGE_COMPUTE_BIT));
        reprojectionPassDescriptors->addDescriptorInput(reservoirDI_B->getDescriptorInput(8, VK_SHADER_STAGE_COMPUTE_BIT));

        reprojectionPassDescriptors->addDescriptorInput(reservoirGI_A->getDescriptorInput(9, VK_SHADER_STAGE_COMPUTE_BIT));
        reprojectionPassDescriptors->addDescriptorInput(reservoirGI_B->getDescriptorInput(10, VK_SHADER_STAGE_COMPUTE_BIT));

        reprojectionPassDescriptors->addDescriptorInput(reservoirIR_A->getDescriptorInput(11, VK_SHADER_STAGE_COMPUTE_BIT));
        reprojectionPassDescriptors->addDescriptorInput(reservoirIR_B->getDescriptorInput(12, VK_SHADER_STAGE_COMPUTE_BIT));


        reprojectionPassDescriptors->finalize();
        reprojectionPassDescriptors->update();
    }

    void RendererRayTraced::createRestirTemporalDescriptors() {
        restir_temporal_descriptors = new DescriptorManager(device);

        restir_temporal_descriptors->addDescriptorInput(albedoTarget->getDescriptorInput(0, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restir_temporal_descriptors->addDescriptorInput(normalTarget->getDescriptorInput(1, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restir_temporal_descriptors->addDescriptorInput(trueNormalTarget->getDescriptorInput(2, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restir_temporal_descriptors->addDescriptorInput(specTarget->getDescriptorInput(3, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restir_temporal_descriptors->addDescriptorInput(positionTarget->getDescriptorInput(4, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restir_temporal_descriptors->addDescriptorInput(shadingNormalTarget->getDescriptorInput(5, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restir_temporal_descriptors->addDescriptorInput(reprojectionErrorTarget->getDescriptorInput(6, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        restir_temporal_descriptors->addDescriptorInput(reservoirDI_B->getDescriptorInput(7, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        restir_temporal_descriptors->addDescriptorInput(reservoirDI_A->getDescriptorInput(8, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        restir_temporal_descriptors->finalize();
        restir_temporal_descriptors->update();
    }

    void RendererRayTraced::createRestirSpatialDescriptors() {
        restir_spatial_descriptors = new DescriptorManager(device);

        restir_spatial_descriptors->addDescriptorInput(albedoTarget->getDescriptorInput(0, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restir_spatial_descriptors->addDescriptorInput(normalTarget->getDescriptorInput(1, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restir_spatial_descriptors->addDescriptorInput(trueNormalTarget->getDescriptorInput(2, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restir_spatial_descriptors->addDescriptorInput(specTarget->getDescriptorInput(3, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restir_spatial_descriptors->addDescriptorInput(positionTarget->getDescriptorInput(4, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restir_spatial_descriptors->addDescriptorInput(shadingNormalTarget->getDescriptorInput(5, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restir_spatial_descriptors->addDescriptorInput(RtTarget->getDescriptorInput(6, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        restir_spatial_descriptors->addDescriptorInput(reservoirDI_A->getDescriptorInput(7, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        restir_spatial_descriptors->addDescriptorInput(reservoirDI_B->getDescriptorInput(8, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        restir_spatial_descriptors->finalize();
        restir_spatial_descriptors->update();
    }

    void RendererRayTraced::createRestirGITemporalDescriptors() {
        std::cout << "got function \n";
        restirGI_temporal_descriptors = new DescriptorManager(device);

        restirGI_temporal_descriptors->addDescriptorInput(albedoTarget->getDescriptorInput(0, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restirGI_temporal_descriptors->addDescriptorInput(normalTarget->getDescriptorInput(1, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restirGI_temporal_descriptors->addDescriptorInput(trueNormalTarget->getDescriptorInput(2, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restirGI_temporal_descriptors->addDescriptorInput(specTarget->getDescriptorInput(3, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restirGI_temporal_descriptors->addDescriptorInput(positionTarget->getDescriptorInput(4, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restirGI_temporal_descriptors->addDescriptorInput(shadingNormalTarget->getDescriptorInput(5, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restirGI_temporal_descriptors->addDescriptorInput(reprojectionErrorTarget->getDescriptorInput(6, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        restirGI_temporal_descriptors->addDescriptorInput(positionReprojectedTarget->getDescriptorInput(7, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        restirGI_temporal_descriptors->addDescriptorInput(reservoirGI_B->getDescriptorInput(8, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        restirGI_temporal_descriptors->addDescriptorInput(reservoirGI_A->getDescriptorInput(9, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        restirGI_temporal_descriptors->finalize();
        restirGI_temporal_descriptors->update();
    }

    void RendererRayTraced::createRestirGISpatialDescriptors() {
        restirGI_spatial_descriptors = new DescriptorManager(device);

        restirGI_spatial_descriptors->addDescriptorInput(albedoTarget->getDescriptorInput(0, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restirGI_spatial_descriptors->addDescriptorInput(normalTarget->getDescriptorInput(1, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restirGI_spatial_descriptors->addDescriptorInput(trueNormalTarget->getDescriptorInput(2, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restirGI_spatial_descriptors->addDescriptorInput(specTarget->getDescriptorInput(3, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restirGI_spatial_descriptors->addDescriptorInput(positionTarget->getDescriptorInput(4, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restirGI_spatial_descriptors->addDescriptorInput(shadingNormalTarget->getDescriptorInput(5, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restirGI_spatial_descriptors->addDescriptorInput(RtTarget->getDescriptorInput(6, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        restirGI_spatial_descriptors->addDescriptorInput(reservoirGI_A->getDescriptorInput(7, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        restirGI_spatial_descriptors->addDescriptorInput(reservoirGI_B->getDescriptorInput(8, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        restirGI_spatial_descriptors->finalize();
        restirGI_spatial_descriptors->update();
    }

    void RendererRayTraced::createRestirIRTemporalDescriptors() {
        std::cout << "got function \n";
        restirIR_temporal_descriptors = new DescriptorManager(device);

        restirIR_temporal_descriptors->addDescriptorInput(albedoTarget->getDescriptorInput(0, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restirIR_temporal_descriptors->addDescriptorInput(normalTarget->getDescriptorInput(1, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restirIR_temporal_descriptors->addDescriptorInput(trueNormalTarget->getDescriptorInput(2, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restirIR_temporal_descriptors->addDescriptorInput(specTarget->getDescriptorInput(3, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restirIR_temporal_descriptors->addDescriptorInput(positionTarget->getDescriptorInput(4, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restirIR_temporal_descriptors->addDescriptorInput(shadingNormalTarget->getDescriptorInput(5, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restirIR_temporal_descriptors->addDescriptorInput(reprojectionErrorTarget->getDescriptorInput(6, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        restirIR_temporal_descriptors->addDescriptorInput(reservoirIR_B->getDescriptorInput(7, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        restirIR_temporal_descriptors->addDescriptorInput(reservoirIR_A->getDescriptorInput(8, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        restirIR_temporal_descriptors->finalize();
        restirIR_temporal_descriptors->update();
    }

    void RendererRayTraced::createRestirIRSpatialDescriptors() {
        restirIR_spatial_descriptors = new DescriptorManager(device);

        restirIR_spatial_descriptors->addDescriptorInput(albedoTarget->getDescriptorInput(0, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restirIR_spatial_descriptors->addDescriptorInput(normalTarget->getDescriptorInput(1, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restirIR_spatial_descriptors->addDescriptorInput(trueNormalTarget->getDescriptorInput(2, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restirIR_spatial_descriptors->addDescriptorInput(specTarget->getDescriptorInput(3, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restirIR_spatial_descriptors->addDescriptorInput(positionTarget->getDescriptorInput(4, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restirIR_spatial_descriptors->addDescriptorInput(shadingNormalTarget->getDescriptorInput(5, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        restirIR_spatial_descriptors->addDescriptorInput(RtTarget->getDescriptorInput(6, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        restirIR_spatial_descriptors->addDescriptorInput(reservoirIR_A->getDescriptorInput(7, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        restirIR_spatial_descriptors->addDescriptorInput(reservoirIR_B->getDescriptorInput(8, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        restirIR_spatial_descriptors->addDescriptorInput(scoringMetrics->getDescriptorInput(9, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        restirIR_spatial_descriptors->addDescriptorInput(mutationPixelInedx->getDescriptorInput(10, VK_SHADER_STAGE_RAYGEN_BIT_KHR));


        restirIR_spatial_descriptors->finalize();
        restirIR_spatial_descriptors->update();
    }

    void RendererRayTraced::createRenderTargetSampler() {
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(physicalDevice, &properties);

        VkSamplerCreateInfo samplerInfo{};
        samplerInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;

        samplerInfo.magFilter = VK_FILTER_LINEAR;
        samplerInfo.minFilter = VK_FILTER_LINEAR;

        samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;

        samplerInfo.anisotropyEnable = VK_FALSE;
        samplerInfo.maxAnisotropy = 1.0f;

        samplerInfo.borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK;
        samplerInfo.unnormalizedCoordinates = VK_FALSE;
        samplerInfo.compareEnable = VK_FALSE;
        samplerInfo.compareOp = VK_COMPARE_OP_ALWAYS;

        samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        samplerInfo.mipLodBias = 0.0f;
        samplerInfo.minLod = 0.0f;
        samplerInfo.maxLod = 0.0f;

        if (vkCreateSampler(device, &samplerInfo, nullptr, &targetSampler) != VK_SUCCESS) {
            throw std::runtime_error("failed to create texture sampler!");
        }
    }

    void RendererRayTraced::createMortonCodeDescriptors() {
        mortonCodeDescriptors = new DescriptorManager(device);

        mortonCodeDescriptors->addDescriptorInput(vplCache->getDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT));
        mortonCodeDescriptors->addDescriptorInput(sort_elements_A->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));
        mortonCodeDescriptors->addDescriptorInput(sort_indices_A->getDescriptorInput(2, VK_SHADER_STAGE_COMPUTE_BIT));

        PerFrameDescriptorPlacment* uniformIRBufferDescriptors = getInstantRadiosityUniformBufferDescriptorInput(3, VK_SHADER_STAGE_COMPUTE_BIT);
        mortonCodeDescriptors->addDescriptorInput(uniformIRBufferDescriptors);

        mortonCodeDescriptors->finalize();
    }

    void RendererRayTraced::createPdfEstimationDescriptors() {
        pdfEstimationDescriptors = new DescriptorManager(device);

        pdfEstimationDescriptors->addDescriptorInput(vplCache->getDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT));
        pdfEstimationDescriptors->addDescriptorInput(vplCacheShading->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));
        pdfEstimationDescriptors->addDescriptorInput(sort_indices_A->getDescriptorInput(2, VK_SHADER_STAGE_COMPUTE_BIT));

        PerFrameDescriptorPlacment* uniformIRBufferDescriptors = getInstantRadiosityUniformBufferDescriptorInput(3, VK_SHADER_STAGE_COMPUTE_BIT);
        pdfEstimationDescriptors->addDescriptorInput(uniformIRBufferDescriptors);

        pdfEstimationDescriptors->addDescriptorInput(sort_elements_A->getDescriptorInput(4, VK_SHADER_STAGE_COMPUTE_BIT));

        pdfEstimationDescriptors->addDescriptorInput(pdfNearest->getDescriptorInput(5, VK_SHADER_STAGE_COMPUTE_BIT));


        pdfEstimationDescriptors->finalize();
    }


    void RendererRayTraced::createScoringDescriptors() {
        scoringDescriptors = new DescriptorManager(device);

        scoringDescriptors->addDescriptorInput(sort_elements_A->getDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT));
        scoringDescriptors->addDescriptorInput(sort_indices_A->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));

        PerFrameDescriptorPlacment* uniformIRBufferDescriptors = getInstantRadiosityUniformBufferDescriptorInput(2, VK_SHADER_STAGE_COMPUTE_BIT);
        scoringDescriptors->addDescriptorInput(uniformIRBufferDescriptors);

        PerFrameDescriptorPlacment* uniformBufferDescriptors = getUniformBufferDescriptorInput(3, VK_SHADER_STAGE_COMPUTE_BIT);
        scoringDescriptors->addDescriptorInput(uniformBufferDescriptors);

        scoringDescriptors->addDescriptorInput(vplLimits->getDescriptorInput(4, VK_SHADER_STAGE_COMPUTE_BIT));

        scoringDescriptors->addDescriptorInput(scoringMetrics->getDescriptorInput(5, VK_SHADER_STAGE_COMPUTE_BIT));

        scoringDescriptors->addDescriptorInput(vplCacheShading->getDescriptorInput(6, VK_SHADER_STAGE_COMPUTE_BIT));

        scoringDescriptors->addDescriptorInput(pdfNearest->getDescriptorInput(7, VK_SHADER_STAGE_COMPUTE_BIT));

        scoringDescriptors->finalize();
    }

    void RendererRayTraced::createScoringVisualizationDescriptors() {
        scoringVisualizationDescriptors = new DescriptorManager(device);

        PerFrameDescriptorPlacment* uniformBufferDescriptors = getUniformBufferDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT);
        scoringVisualizationDescriptors->addDescriptorInput(uniformBufferDescriptors);

        scoringVisualizationDescriptors->addDescriptorInput(scoringMetrics->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));

        scoringVisualizationDescriptors->addDescriptorInput(reservoirIR_B->getDescriptorInput(2, VK_SHADER_STAGE_COMPUTE_BIT));
        scoringVisualizationDescriptors->addDescriptorInput(RtTarget->getDescriptorInput(3, VK_SHADER_STAGE_COMPUTE_BIT));

        scoringVisualizationDescriptors->addDescriptorInput(vplCacheShading->getDescriptorInput(4, VK_SHADER_STAGE_COMPUTE_BIT));

        scoringVisualizationDescriptors->addDescriptorInput(pdfNearest->getDescriptorInput(5, VK_SHADER_STAGE_COMPUTE_BIT));

        scoringVisualizationDescriptors->finalize();
    }

    void RendererRayTraced::createLimitDescriptors() {
        limitDescriptors = new DescriptorManager(device);

        limitDescriptors->addDescriptorInput(sort_elements_A->getDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT));
        limitDescriptors->addDescriptorInput(vplLimits->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));

        PerFrameDescriptorPlacment* uniformIRBufferDescriptors = getInstantRadiosityUniformBufferDescriptorInput(2, VK_SHADER_STAGE_COMPUTE_BIT);
        limitDescriptors->addDescriptorInput(uniformIRBufferDescriptors);

        limitDescriptors->finalize();
    }

    void RendererRayTraced::createSortDescriptorsAB() {
        sortDescriptorsAB = new DescriptorManager(device);

        sortDescriptorsAB->addDescriptorInput(sort_elements_A->getDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT));
        sortDescriptorsAB->addDescriptorInput(sort_elements_B->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));

        sortDescriptorsAB->addDescriptorInput(sort_histogram->getDescriptorInput(2, VK_SHADER_STAGE_COMPUTE_BIT));

        sortDescriptorsAB->addDescriptorInput(sort_indices_A->getDescriptorInput(3, VK_SHADER_STAGE_COMPUTE_BIT));
        sortDescriptorsAB->addDescriptorInput(sort_indices_B->getDescriptorInput(4, VK_SHADER_STAGE_COMPUTE_BIT));

        sortDescriptorsAB->finalize();
        sortDescriptorsAB->update();
    }
    void RendererRayTraced::createSortDescriptorsBA() {
        sortDescriptorsBA = new DescriptorManager(device);

        sortDescriptorsBA->addDescriptorInput(sort_elements_B->getDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT));
        sortDescriptorsBA->addDescriptorInput(sort_elements_A->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));

        sortDescriptorsBA->addDescriptorInput(sort_histogram->getDescriptorInput(2, VK_SHADER_STAGE_COMPUTE_BIT));

        sortDescriptorsBA->addDescriptorInput(sort_indices_B->getDescriptorInput(3, VK_SHADER_STAGE_COMPUTE_BIT));
        sortDescriptorsBA->addDescriptorInput(sort_indices_A->getDescriptorInput(4, VK_SHADER_STAGE_COMPUTE_BIT));

        sortDescriptorsBA->finalize();
        sortDescriptorsBA->update();
    }

    void RendererRayTraced::createHistogramDescriptorsAB() {
        histogramDescriptorsAB = new DescriptorManager(device);

        histogramDescriptorsAB->addDescriptorInput(sort_elements_A->getDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT));
        histogramDescriptorsAB->addDescriptorInput(sort_histogram->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));

        histogramDescriptorsAB->finalize();
        histogramDescriptorsAB->update();
    }
    void RendererRayTraced::createHistogramDescriptorsBA() {
        histogramDescriptorsBA = new DescriptorManager(device);

        histogramDescriptorsBA->addDescriptorInput(sort_elements_B->getDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT));
        histogramDescriptorsBA->addDescriptorInput(sort_histogram->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));

        histogramDescriptorsBA->finalize();
        histogramDescriptorsBA->update();
    }

    bool RendererRayTraced::OnInit(Message message) {
        auto [handle, stateW, stateSDL] = WindowSDL::GetState(m_registry);
        m_windowState = stateW;
        m_windowSDLState = stateSDL;

        createInstance();

        if (SDL_Vulkan_CreateSurface(m_windowSDLState().m_sdlWindow, instance, nullptr, &surface) == 0) {
            printf("Failed to create Vulkan surface.\n");
        }

        pickPhysicalDevice();
        createLogicalDevice();


        auto comandManagerManagerUnique = std::make_unique<CommandManager>("Command Manager", m_engine, device, physicalDevice, surface, graphicsQueue);
        commandManager = comandManagerManagerUnique.get();
        m_engine.RegisterSystem(std::move(comandManagerManagerUnique));

        //commandManager = new CommandManager(device, physicalDevice, surface, graphicsQueue);
        swapchain = new SwapChain(physicalDevice, device, surface, presentQueue, commandManager, m_windowSDLState().m_sdlWindow);

        vplCacheSize = VkExtent2D(50000, 1);

        //textureManager = new TextureManager(device, physicalDevice, commandManager);

        auto textureManagerUnique = std::make_unique<TextureManager>("Texture Manager", m_engine, device, physicalDevice, commandManager);
        textureManager = textureManagerUnique.get();
        m_engine.RegisterSystem(std::move(textureManagerUnique));

        auto materialManagerUnique = std::make_unique<MaterialManager>("Material Manager", m_engine, device, physicalDevice, commandManager);
        materialManager = materialManagerUnique.get();
        m_engine.RegisterSystem(std::move(materialManagerUnique));

        //materialManager->createMaterialBuffer();
        //objectManager = new ObjectManager("Object Manager",m_engine, device, physicalDevice, commandManager, m_asProperties);

        auto objectManagerUnique = std::make_unique<ObjectManager>("Object Manager", m_engine, device, physicalDevice, commandManager, m_asProperties);
        objectManager = objectManagerUnique.get();
        m_engine.RegisterSystem(std::move(objectManagerUnique));


        auto lightManagerUnique = std::make_unique<LightManager>("Light Manager", m_engine, commandManager, device, physicalDevice);
        lightManager = lightManagerUnique.get();
        m_engine.RegisterSystem(std::move(lightManagerUnique));

        uniformBuffer_c.resize(MAX_FRAMES_IN_FLIGHT);
        for (int i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
            uniformBuffer_c[i] = new HostBuffer<UniformBufferObject>(1, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, 0, device, physicalDevice);
        }

        bidirectionalUniformsBuffer.resize(MAX_FRAMES_IN_FLIGHT);
        for (int i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
            bidirectionalUniformsBuffer[i] = new HostBuffer<BidirectionalUniforms>(1, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, 0, device, physicalDevice);
        }

        instantRadiosityUniformsBuffer.resize(MAX_FRAMES_IN_FLIGHT);
        for (int i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
            instantRadiosityUniformsBuffer[i] = new HostBuffer<InstantRadiosityUniforms>(1, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, 0, device, physicalDevice);
        }


        //rasterizer = new PiplineRasterized(device, swapchain->getExtent(), commandManager, objectManager->getVertexBuffer(), objectManager->getIndexBuffer(), objectManager->getInstanceBuffers(), descriptorSetLayout, descriptorSets);

        //mainTarget = new RenderTarget(swapchain->getExtent().width, swapchain->getExtent().height, swapchain->getFormat(), VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT, commandManager, device, physicalDevice);
        depthTarget = new RenderTarget(swapchain->getExtent().width, swapchain->getExtent().height, VK_FORMAT_D32_SFLOAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT, commandManager, device, physicalDevice);


        albedoTarget = new RenderTarget(swapchain->getExtent().width, swapchain->getExtent().height, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT, VK_IMAGE_ASPECT_COLOR_BIT, commandManager, device, physicalDevice);
        normalTarget = new RenderTarget(swapchain->getExtent().width, swapchain->getExtent().height, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT, VK_IMAGE_ASPECT_COLOR_BIT, commandManager, device, physicalDevice);
        trueNormalTarget = new RenderTarget(swapchain->getExtent().width, swapchain->getExtent().height, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT, VK_IMAGE_ASPECT_COLOR_BIT, commandManager, device, physicalDevice);
        specTarget = new RenderTarget(swapchain->getExtent().width, swapchain->getExtent().height, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT, VK_IMAGE_ASPECT_COLOR_BIT, commandManager, device, physicalDevice);
        positionTarget = new RenderTarget(swapchain->getExtent().width, swapchain->getExtent().height, VK_FORMAT_R32G32B32A32_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, VK_IMAGE_ASPECT_COLOR_BIT, commandManager, device, physicalDevice, VkClearColorValue{ { -std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity(),1.0 } });
        shadingNormalTarget = new RenderTarget(swapchain->getExtent().width, swapchain->getExtent().height, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT, VK_IMAGE_ASPECT_COLOR_BIT, commandManager, device, physicalDevice);

        //reprojection
        lightingPreviousTarget = new RenderTarget(swapchain->getExtent().width, swapchain->getExtent().height, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT, commandManager, device, physicalDevice);
        lightingReprojectedTarget = new RenderTarget(swapchain->getExtent().width, swapchain->getExtent().height, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT, VK_IMAGE_ASPECT_COLOR_BIT, commandManager, device, physicalDevice);
        positionPreviousTarget = new RenderTarget(swapchain->getExtent().width, swapchain->getExtent().height, VK_FORMAT_R32G32B32A32_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT, commandManager, device, physicalDevice, VkClearColorValue{ { -std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity(),1.0 } });
        reprojectionErrorTarget = new RenderTarget(swapchain->getExtent().width, swapchain->getExtent().height, VK_FORMAT_R8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT, VK_IMAGE_ASPECT_COLOR_BIT, commandManager, device, physicalDevice);
        positionReprojectedTarget = new RenderTarget(swapchain->getExtent().width, swapchain->getExtent().height, VK_FORMAT_R32G32B32A32_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT, VK_IMAGE_ASPECT_COLOR_BIT, commandManager, device, physicalDevice, VkClearColorValue{ { -std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity(),1.0 } });
        
        
        accumulatedFrameCount = new RenderTarget(swapchain->getExtent().width, swapchain->getExtent().height, VK_FORMAT_R32_UINT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, VK_IMAGE_ASPECT_COLOR_BIT, commandManager, device, physicalDevice);

        //restir


        // VK_BUFFER_USAGE_TRANSFER_DST_BIT not needed becasue all device buffers are VK_BUFFER_USAGE_TRANSFER_DST_BIT
        reservoirDI_A = new RenderTargetBuffer(swapchain->getExtent().width, swapchain->getExtent().height, ReservoirDI(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, commandManager, device, physicalDevice);
        reservoirDI_B = new RenderTargetBuffer(swapchain->getExtent().width, swapchain->getExtent().height, ReservoirDI(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);

        reservoirGI_A = new RenderTargetBuffer(swapchain->getExtent().width, swapchain->getExtent().height, ReservoirGI(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, commandManager, device, physicalDevice);
        reservoirGI_B = new RenderTargetBuffer(swapchain->getExtent().width, swapchain->getExtent().height, ReservoirGI(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);

        reservoirIR_A = new RenderTargetBuffer(swapchain->getExtent().width, swapchain->getExtent().height, ReservoirIR(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, commandManager, device, physicalDevice);
        reservoirIR_B = new RenderTargetBuffer(swapchain->getExtent().width, swapchain->getExtent().height, ReservoirIR(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);

        vplCache = new RenderTargetBuffer(vplCacheSize.width, 1, VPL(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);
        vplCacheShading = new RenderTargetBuffer(vplCacheSize.width, 1, VPLShading(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);
        scoringMetrics = new RenderTargetBuffer(vplCacheSize.width, 1, ScoringMetrics(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);

        vplLimits = new RenderTargetBuffer(1, 1, VplLimits(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);

        mutationPixelInedx = new RenderTargetBuffer(vplCacheSize.width, 1, PixelIndex(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);

        pdfNearest = new RenderTargetBuffer(vplCacheSize.width, 1, float(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);

        sort_elements_A = new RenderTargetBuffer(vplCacheSize.width, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);
        sort_elements_B = new RenderTargetBuffer(vplCacheSize.width, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);

        sort_indices_A = new RenderTargetBuffer(vplCacheSize.width, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);
        sort_indices_B = new RenderTargetBuffer(vplCacheSize.width, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);

        sort_histogram = new RenderTargetBuffer(vplCacheSize.width, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);

        //raytracing
        RtTarget = new RenderTarget(swapchain->getExtent().width, swapchain->getExtent().height, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_STORAGE_BIT, VK_IMAGE_ASPECT_COLOR_BIT, commandManager, device, physicalDevice);

        //accumulation

        combinedTarget = new RenderTarget(swapchain->getExtent().width, swapchain->getExtent().height, VK_FORMAT_B8G8R8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_STORAGE_BIT, VK_IMAGE_ASPECT_COLOR_BIT, commandManager, device, physicalDevice);
        accumulatedLightingTarget = new RenderTarget(swapchain->getExtent().width, swapchain->getExtent().height, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, VK_IMAGE_ASPECT_COLOR_BIT, commandManager, device, physicalDevice);

        allTargets.push_back(albedoTarget);
        allTargets.push_back(normalTarget);
        allTargets.push_back(trueNormalTarget);
        allTargets.push_back(specTarget);
        allTargets.push_back(positionTarget);
        allTargets.push_back(depthTarget);
        allTargets.push_back(shadingNormalTarget);

        allTargets.push_back(RtTarget);


        allTargets.push_back(lightingPreviousTarget);
        allTargets.push_back(lightingReprojectedTarget);
        allTargets.push_back(positionPreviousTarget);
        allTargets.push_back(reprojectionErrorTarget);

        allTargets.push_back(combinedTarget);
        allTargets.push_back(accumulatedLightingTarget);
        allTargets.push_back(positionReprojectedTarget);
        allTargets.push_back(accumulatedFrameCount);


        //rasterizer pipline
        createRenderTargetSampler();

        createCommonDescriptors();

        auto piplineRasterizedUnique = std::make_unique<PiplineRasterized>("Pipline Rasterized", m_engine, device, swapchain->getExtent(), commandManager, objectManager->getVertexBuffer(), objectManager->getIndexBuffer(), objectManager->getInstanceBuffers(), commonDescriptors);
        rasterizer = piplineRasterizedUnique.get();
        m_engine.RegisterSystem(std::move(piplineRasterizedUnique));

        rasterizer->bindRenderTarget(albedoTarget);
        rasterizer->bindRenderTarget(normalTarget);
        rasterizer->bindRenderTarget(trueNormalTarget);
        rasterizer->bindRenderTarget(specTarget);
        rasterizer->bindRenderTarget(positionTarget);
        rasterizer->bindRenderTarget(shadingNormalTarget);

        rasterizer->bindDepthRenderTarget(depthTarget);
        rasterizer->initGraphicsPipeline();

        rayTracingTargets.push_back(albedoTarget);
        rayTracingTargets.push_back(normalTarget);
        rayTracingTargets.push_back(trueNormalTarget);
        rayTracingTargets.push_back(specTarget);
        rayTracingTargets.push_back(positionTarget);
        rayTracingTargets.push_back(shadingNormalTarget);

        rayTracingTargets.push_back(RtTarget);

        createRtDescriptors();
        createRtTargetsDescriptors();


        raytracer_direct = new PiplineRaytraced(device, physicalDevice, commandManager, m_rtProperties, commonDescriptors, rtDescriptors, rtTargetsDescriptors, swapchain->getExtent(), "shaders/PathTracing/raygen_direct.rgen.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        raytracer_indirect = new PiplineRaytraced(device, physicalDevice, commandManager, m_rtProperties, commonDescriptors, rtDescriptors, rtTargetsDescriptors, swapchain->getExtent(), "shaders/PathTracing/raygen_indirect.rgen.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);


        raytracer_direct->bindRenderTarget(albedoTarget);
        raytracer_direct->bindRenderTarget(normalTarget);
        raytracer_direct->bindRenderTarget(trueNormalTarget);
        raytracer_direct->bindRenderTarget(specTarget);
        raytracer_direct->bindRenderTarget(positionTarget);
        raytracer_direct->bindRenderTarget(shadingNormalTarget);

        raytracer_direct->bindRenderTarget(RtTarget);

        raytracer_direct->initRayTracingPipeline();



        raytracer_indirect->bindRenderTarget(albedoTarget);
        raytracer_indirect->bindRenderTarget(normalTarget);
        raytracer_indirect->bindRenderTarget(trueNormalTarget);
        raytracer_indirect->bindRenderTarget(specTarget);
        raytracer_indirect->bindRenderTarget(positionTarget);
        raytracer_indirect->bindRenderTarget(shadingNormalTarget);

        raytracer_indirect->bindRenderTarget(RtTarget);

        raytracer_indirect->initRayTracingPipeline();

        createRestirTemporalDescriptors();

        //needs diffrent pipline barrier!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!
        restir_temporal = new PiplineRaytraced(device, physicalDevice, commandManager, m_rtProperties, commonDescriptors, rtDescriptors, restir_temporal_descriptors, swapchain->getExtent(), "shaders/PathTracing/raygen_restir_temporal.rgen.spv", VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR);

        restir_temporal->bindRenderTarget(albedoTarget);
        restir_temporal->bindRenderTarget(normalTarget);
        restir_temporal->bindRenderTarget(trueNormalTarget);
        restir_temporal->bindRenderTarget(specTarget);
        restir_temporal->bindRenderTarget(positionTarget);
        restir_temporal->bindRenderTarget(shadingNormalTarget);

        restir_temporal->bindRenderTarget(reprojectionErrorTarget);


        restir_temporal->initRayTracingPipeline();



        createRestirSpatialDescriptors();

        restir_spatial = new PiplineRaytraced(device, physicalDevice, commandManager, m_rtProperties, commonDescriptors, rtDescriptors, restir_spatial_descriptors, swapchain->getExtent(), "shaders/PathTracing/raygen_restir_spatial.rgen.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);

        std::cout << "created  restir spatial \n";

        restir_spatial->bindRenderTarget(albedoTarget);
        restir_spatial->bindRenderTarget(normalTarget);
        restir_spatial->bindRenderTarget(trueNormalTarget);
        restir_spatial->bindRenderTarget(specTarget);
        restir_spatial->bindRenderTarget(positionTarget);
        restir_spatial->bindRenderTarget(shadingNormalTarget);

        restir_spatial->bindRenderTarget(RtTarget);

        restir_spatial->initRayTracingPipeline();


        //RestirGI

        createRestirGITemporalDescriptors();
        std::cout << "created  restirGI temp Descriptor \n";

        //needs diffrent pipline barrier!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!
        restirGI_temporal = new PiplineRaytraced(device, physicalDevice, commandManager, m_rtProperties, commonDescriptors, rtDescriptors, restirGI_temporal_descriptors, swapchain->getExtent(), "shaders/PathTracing/raygen_restirGI_temporal.rgen.spv", VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR);

        restirGI_temporal->bindRenderTarget(albedoTarget);
        restirGI_temporal->bindRenderTarget(normalTarget);
        restirGI_temporal->bindRenderTarget(trueNormalTarget);
        restirGI_temporal->bindRenderTarget(specTarget);
        restirGI_temporal->bindRenderTarget(positionTarget);
        restirGI_temporal->bindRenderTarget(shadingNormalTarget);

        restirGI_temporal->bindRenderTarget(reprojectionErrorTarget);

        restirGI_temporal->bindRenderTarget(positionReprojectedTarget);


        restirGI_temporal->initRayTracingPipeline();

        std::cout << "created  restirGI temp pipline \n";


        createRestirGISpatialDescriptors();

        std::cout << "created  restirGI spatial Descriptor \n";

        restirGI_spatial = new PiplineRaytraced(device, physicalDevice, commandManager, m_rtProperties, commonDescriptors, rtDescriptors, restirGI_spatial_descriptors, swapchain->getExtent(), "shaders/PathTracing/raygen_restirGI_spatial.rgen.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);

        restirGI_spatial->bindRenderTarget(albedoTarget);
        restirGI_spatial->bindRenderTarget(normalTarget);
        restirGI_spatial->bindRenderTarget(trueNormalTarget);
        restirGI_spatial->bindRenderTarget(specTarget);
        restirGI_spatial->bindRenderTarget(positionTarget);
        restirGI_spatial->bindRenderTarget(shadingNormalTarget);

        restirGI_spatial->bindRenderTarget(RtTarget);

        restirGI_spatial->initRayTracingPipeline();

        std::cout << "created  restirGI spatial pipline \n";

        //RestirIR

        createRestirIRTemporalDescriptors();
        createRestirIRSpatialDescriptors();


        createReprojectPassDescriptors();
        reprojectionPass = new PipelineFilter(device, physicalDevice, commandManager, reprojectionPassDescriptors, swapchain->getExtent(), VkExtent2D(16, 16), "shaders/PathTracing/reprojectionPass.spv", VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR);
        reprojectionPass->bindRenderTarget(positionTarget);
        reprojectionPass->bindRenderTarget(positionPreviousTarget);
        reprojectionPass->bindRenderTarget(lightingPreviousTarget);
        reprojectionPass->bindRenderTarget(lightingReprojectedTarget);
        reprojectionPass->bindRenderTarget(reprojectionErrorTarget);
        reprojectionPass->bindRenderTarget(positionReprojectedTarget);


        reprojectionPass->initComputePipeline();


        createCombinePassDescriptors();
        combinePass = new PipelineFilter(device, physicalDevice, commandManager, combinePassDescriptors, swapchain->getExtent(), VkExtent2D(16, 16), "shaders/PathTracing/combinePass.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);

        combinePass->bindRenderTarget(RtTarget);
        combinePass->bindRenderTarget(albedoTarget);
        combinePass->bindRenderTarget(lightingReprojectedTarget);
        combinePass->bindRenderTarget(lightingPreviousTarget);
        combinePass->bindRenderTarget(reprojectionErrorTarget);
        combinePass->bindRenderTarget(combinedTarget);
        combinePass->bindRenderTarget(accumulatedLightingTarget);
        combinePass->bindRenderTarget(accumulatedFrameCount);

        combinePass->initComputePipeline();

        std::cout << "size of VPL Shading: " << sizeof(VPLShading) << "\n";
        std::cout << "size of VPL: " << sizeof(VPL) << "\n";

        createVPLGenerationDescriptors();
        createInstantRadiosityDescriptors();

        vplGenerationRandomReplacment = new PiplineRaytraced(device, physicalDevice, commandManager, m_rtProperties, commonDescriptors, instantRadiosityDescriptors, vplGenerationDescriptors, vplCacheSize, "shaders/PathTracing/raygen_vpl_generation_random_replacment.rgen.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        restirGI_spatial->bindRenderTarget(normalTarget);
        restirGI_spatial->bindRenderTarget(positionTarget);

        vplGenerationRandomReplacment->initRayTracingPipeline();

        restir_IR_temporal = new PiplineRaytraced(device, physicalDevice, commandManager, m_rtProperties, commonDescriptors, instantRadiosityDescriptors, restirIR_temporal_descriptors, swapchain->getExtent(), "shaders/PathTracing/raygen_restir_IR_temporal.rgen.spv", VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR);

        restir_IR_temporal->bindRenderTarget(albedoTarget);
        restir_IR_temporal->bindRenderTarget(normalTarget);
        restir_IR_temporal->bindRenderTarget(trueNormalTarget);
        restir_IR_temporal->bindRenderTarget(specTarget);
        restir_IR_temporal->bindRenderTarget(positionTarget);
        restir_IR_temporal->bindRenderTarget(shadingNormalTarget);

        restir_IR_temporal->bindRenderTarget(reprojectionErrorTarget);

        restir_IR_temporal->bindRenderTarget(positionReprojectedTarget);


        restir_IR_temporal->initRayTracingPipeline();

        std::cout << "vpl restir temporal created \n";

        restir_IR_spatial = new PiplineRaytraced(device, physicalDevice, commandManager, m_rtProperties, commonDescriptors, instantRadiosityDescriptors, restirIR_spatial_descriptors, swapchain->getExtent(), "shaders/PathTracing/raygen_restir_IR_spatial.rgen.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);

        restir_IR_spatial->bindRenderTarget(albedoTarget);
        restir_IR_spatial->bindRenderTarget(normalTarget);
        restir_IR_spatial->bindRenderTarget(trueNormalTarget);
        restir_IR_spatial->bindRenderTarget(specTarget);
        restir_IR_spatial->bindRenderTarget(positionTarget);
        restir_IR_spatial->bindRenderTarget(shadingNormalTarget);

        restir_IR_spatial->bindRenderTarget(RtTarget);

        restir_IR_spatial->initRayTracingPipeline();


        InstantRadiosityTesting = new PiplineRaytraced(device, physicalDevice, commandManager, m_rtProperties, commonDescriptors, rtDescriptors, rtTargetsDescriptors, swapchain->getExtent(), "shaders/PathTracing/raygen_IR_VPL_Test.rgen.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);



        InstantRadiosityTesting->bindRenderTarget(albedoTarget);
        InstantRadiosityTesting->bindRenderTarget(normalTarget);
        InstantRadiosityTesting->bindRenderTarget(specTarget);
        InstantRadiosityTesting->bindRenderTarget(positionTarget);
        InstantRadiosityTesting->bindRenderTarget(shadingNormalTarget);

        InstantRadiosityTesting->bindRenderTarget(RtTarget);

        InstantRadiosityTesting->initRayTracingPipeline();

        InstantRadiosityNaiveSampling = new PiplineRaytraced(device, physicalDevice, commandManager, m_rtProperties, commonDescriptors, instantRadiosityDescriptors, rtTargetsDescriptors, swapchain->getExtent(), "shaders/PathTracing/raygen_IR_naive_sampling.rgen.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);



        InstantRadiosityNaiveSampling->bindRenderTarget(albedoTarget);
        InstantRadiosityNaiveSampling->bindRenderTarget(normalTarget);
        InstantRadiosityNaiveSampling->bindRenderTarget(specTarget);
        InstantRadiosityNaiveSampling->bindRenderTarget(positionTarget);
        InstantRadiosityNaiveSampling->bindRenderTarget(shadingNormalTarget);

        InstantRadiosityNaiveSampling->bindRenderTarget(RtTarget);

        InstantRadiosityNaiveSampling->initRayTracingPipeline();

        //pdf estimation    
        createMortonCodeDescriptors();

        createSortDescriptorsAB();
        createSortDescriptorsBA();
        createHistogramDescriptorsAB();
        createHistogramDescriptorsBA();

        mortonCode = new PipelineFilter(device, physicalDevice, commandManager, mortonCodeDescriptors, vplCacheSize, VkExtent2D(16, 16), "shaders/PathTracing/IR_Morton_Code.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        mortonCode->initComputePipeline();

        uint32_t globalInvocationSize = vplCacheSize.width / NUM_BLOCKS_PER_WORKGROUP;
        uint32_t remainder = vplCacheSize.width % NUM_BLOCKS_PER_WORKGROUP;
        globalInvocationSize += remainder > 0 ? 1 : 0;

        VkExtent2D sortExtent = VkExtent2D(globalInvocationSize, 1);

        uint32_t workGroupSize = 256;

        pushConstants1.g_num_elements = vplCacheSize.width;
        pushConstants1.g_shift = 0;
        pushConstants1.g_num_workgroups = (globalInvocationSize + workGroupSize - 1) / workGroupSize;
        pushConstants1.g_num_blocks_per_workgroup = NUM_BLOCKS_PER_WORKGROUP;

        pushConstants2.g_num_elements = vplCacheSize.width;
        pushConstants2.g_shift = 8;
        pushConstants2.g_num_workgroups = (globalInvocationSize + workGroupSize - 1) / workGroupSize;
        pushConstants2.g_num_blocks_per_workgroup = NUM_BLOCKS_PER_WORKGROUP;

        pushConstants3.g_num_elements = vplCacheSize.width;
        pushConstants3.g_shift = 16;
        pushConstants3.g_num_workgroups = (globalInvocationSize + workGroupSize - 1) / workGroupSize;
        pushConstants3.g_num_blocks_per_workgroup = NUM_BLOCKS_PER_WORKGROUP;

        pushConstants4.g_num_elements = vplCacheSize.width;
        pushConstants4.g_shift = 24;
        pushConstants4.g_num_workgroups = (globalInvocationSize + workGroupSize - 1) / workGroupSize;
        pushConstants4.g_num_blocks_per_workgroup = NUM_BLOCKS_PER_WORKGROUP;

        sortPiplineAB = new PipelineFilter(device, physicalDevice, commandManager, sortDescriptorsAB, sortExtent, VkExtent2D(workGroupSize, workGroupSize), "shaders/PathTracing/IR_Radix.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, sizeof(PushConstantsSort));
        sortPiplineBA = new PipelineFilter(device, physicalDevice, commandManager, sortDescriptorsBA, sortExtent, VkExtent2D(workGroupSize, workGroupSize), "shaders/PathTracing/IR_Radix.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, sizeof(PushConstantsSort));
        sortPiplineAB->initComputePipeline();
        sortPiplineBA->initComputePipeline();


        histogramPiplineAB = new PipelineFilter(device, physicalDevice, commandManager, histogramDescriptorsAB, sortExtent, VkExtent2D(workGroupSize, workGroupSize), "shaders/PathTracing/IR_Radix_Histogram.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, sizeof(PushConstantsSort));
        histogramPiplineBA = new PipelineFilter(device, physicalDevice, commandManager, histogramDescriptorsBA, sortExtent, VkExtent2D(workGroupSize, workGroupSize), "shaders/PathTracing/IR_Radix_Histogram.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, sizeof(PushConstantsSort));
        histogramPiplineAB->initComputePipeline();
        histogramPiplineBA->initComputePipeline();

        createPdfEstimationDescriptors();

        pdfEstimation = new PipelineFilter(device, physicalDevice, commandManager, pdfEstimationDescriptors, vplCacheSize, VkExtent2D(16, 16), "shaders/PathTracing/IR_PDF_Estimation.spv", VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR);
        pdfEstimation->initComputePipeline();


        createScoringDescriptors();

        scoring = new PipelineFilter(device, physicalDevice, commandManager, scoringDescriptors, vplCacheSize, VkExtent2D(16, 16), "shaders/PathTracing/IR_Scoring.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        scoring->initComputePipeline();

        createScoringVisualizationDescriptors();

        scoringVisualization = new PipelineFilter(device, physicalDevice, commandManager, scoringVisualizationDescriptors, swapchain->getExtent(), VkExtent2D(16, 16), "shaders/PathTracing/IR_Scoring_Visualization.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        scoringVisualization->bindRenderTarget(RtTarget);
        scoringVisualization->initComputePipeline();

        createLimitDescriptors();

        limitCalculation = new PipelineFilter(device, physicalDevice, commandManager, limitDescriptors, vplCacheSize, VkExtent2D(16, 16), "shaders/PathTracing/IR_Set_Replacment_Limits.spv", VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR);
        limitCalculation->initComputePipeline();

        vplGenerationEvolutionaryReplacment = new PiplineRaytraced(device, physicalDevice, commandManager, m_rtProperties, commonDescriptors, instantRadiosityDescriptors, vplGenerationDescriptors, vplCacheSize, "shaders/PathTracing/IR_VPL_Generation_Evolutionary.rgen.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        vplGenerationEvolutionaryReplacment->bindRenderTarget(normalTarget);
        vplGenerationEvolutionaryReplacment->bindRenderTarget(positionTarget);

        vplGenerationEvolutionaryReplacment->initRayTracingPipeline();

        //setup screenshot buffer
        VkDeviceSize imageSize =static_cast<VkDeviceSize>(swapchain->getExtent().width) * swapchain->getExtent().width * combinedTarget->getImage(0)->BytesPerPixel();
        screenshotBuffer = new HostBuffer<uint8_t>(static_cast<size_t>(imageSize),VK_BUFFER_USAGE_TRANSFER_DST_BIT,0,device, physicalDevice, VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);


        //get render Settings


        auto viewS = m_registry.GetView<vecs::Handle, vvh::VRTSettings&>();
        auto iterBeginS = viewS.begin();
        auto iterEndS = viewS.end();
        if (!(iterBeginS != iterEndS)) {
            m_renderSettingsHandle = m_registry.Insert(vvh::VRTSettings{});
            m_renderSettings = m_registry.Get<vvh::VRTSettings&>(m_renderSettingsHandle);
        }
        else {
            auto [handleS, stateS] = *iterBeginS;
            m_renderSettingsHandle = handleS;
            m_renderSettings = stateS;
        }


        //upload data to VkState

        auto view = m_registry.GetView<vecs::Handle, VulkanState&>();
        auto iterBegin = view.begin();
        auto iterEnd = view.end();
        if (!(iterBegin != iterEnd)) {
            m_vulkanStateHandle = m_registry.Insert(VulkanState{});
            m_vkState = m_registry.Get<VulkanState&>(m_vulkanStateHandle);
        }
        else {
            auto [handleV, stateV] = *iterBegin;
            m_vulkanStateHandle = handleV;
            m_vkState = stateV;
        }




        m_vkState().m_instance = instance;
        m_vkState().m_device = device;

        m_vkState().m_depthMapFormat = VK_FORMAT_D32_SFLOAT;

        vvh::SwapChain engineSwapchain;
        engineSwapchain.m_swapChain = swapchain->getSwapchain();
        engineSwapchain.m_swapChainExtent = swapchain->getExtent();
        engineSwapchain.m_swapChainImageFormat = swapchain->getFormat();

        vvh::RenCreateRenderPass({
            .m_depthFormat = m_vkState().m_depthMapFormat,
            .m_device = m_vkState().m_device,
            .m_swapChain = engineSwapchain,
            .m_clear = false,
            .m_renderPass = imguiRenderPass
            });

        swapchain->createImGuiFramebuffers(depthTarget, imguiRenderPass);

        engineSwapchain.m_swapChainFramebuffers = swapchain->getImguiFrameBuffer();
        m_vkState().m_swapChain = engineSwapchain;


        m_vkState().m_physicalDevice = physicalDevice;
        m_vkState().m_graphicsQueue = graphicsQueue;

        vvh::QueueFamilyIndices indices;
        indices.graphicsFamily = graphicsQueueIndex;
        indices.presentFamily = presentQueueIndex;
        m_vkState().m_queueFamilies = indices;

        m_vkState().m_surface = surface;

        m_vkState().m_currentFrame = 0;
        m_vkState().m_imageIndex = 0;

        // initialize volk for imgui
        volkInitialize();
        volkLoadInstance(m_vkState().m_instance);
        volkLoadDevice(m_vkState().m_device);

        vvh::setVolkInstance(instance);



        return false;
    }

    void RendererRayTraced::refresh() {
        lightingPreviousTarget->recreateRenderTarget(swapchain->getExtent().width, swapchain->getExtent().height);
        positionPreviousTarget->recreateRenderTarget(swapchain->getExtent().width, swapchain->getExtent().height);
    }

    void RendererRayTraced::resizeWindow() {
        vkDeviceWaitIdle(device);
        swapchain->recreateSwapChain();


        for (RenderTarget* target : allTargets) {
            target->recreateRenderTarget(swapchain->getExtent().width, swapchain->getExtent().height);
        }

        reservoirDI_A->recreateRenderTarget(swapchain->getExtent().width, swapchain->getExtent().height);
        reservoirDI_B->recreateRenderTarget(swapchain->getExtent().width, swapchain->getExtent().height);
        reservoirGI_A->recreateRenderTarget(swapchain->getExtent().width, swapchain->getExtent().height);
        reservoirGI_B->recreateRenderTarget(swapchain->getExtent().width, swapchain->getExtent().height);

        reservoirIR_A->recreateRenderTarget(swapchain->getExtent().width, swapchain->getExtent().height);
        reservoirIR_B->recreateRenderTarget(swapchain->getExtent().width, swapchain->getExtent().height);

        rasterizer->recreateFrameBuffers(swapchain->getExtent());

        rtTargetsDescriptors->update();
        combinePassDescriptors->update();
        scoringVisualizationDescriptors->update();
        reprojectionPassDescriptors->update();
        restir_temporal_descriptors->update();
        restir_spatial_descriptors->update();
        restirGI_temporal_descriptors->update();
        restirGI_spatial_descriptors->update();
        restirIR_temporal_descriptors->update();
        restirIR_spatial_descriptors->update();

        vplGenerationDescriptors->update();

        raytracer_direct->setExtent(swapchain->getExtent());
        raytracer_indirect->setExtent(swapchain->getExtent());
        InstantRadiosityTesting->setExtent(swapchain->getExtent());
        InstantRadiosityNaiveSampling->setExtent(swapchain->getExtent());
        restir_temporal->setExtent(swapchain->getExtent());
        restir_spatial->setExtent(swapchain->getExtent());
        restirGI_temporal->setExtent(swapchain->getExtent());
        restirGI_spatial->setExtent(swapchain->getExtent());

        restir_IR_temporal->setExtent(swapchain->getExtent());
        restir_IR_spatial->setExtent(swapchain->getExtent());

        combinePass->setExtent(swapchain->getExtent());
        scoringVisualization->setExtent(swapchain->getExtent());
        reprojectionPass->setExtent(swapchain->getExtent());


        vvh::SwapChain engineSwapchain;
        engineSwapchain.m_swapChain = swapchain->getSwapchain();
        engineSwapchain.m_swapChainExtent = swapchain->getExtent();
        engineSwapchain.m_swapChainImageFormat = swapchain->getFormat();

        
        VkDeviceSize imageSize = static_cast<VkDeviceSize>(swapchain->getExtent().width) * swapchain->getExtent().width * combinedTarget->getImage(0)->BytesPerPixel();
        screenshotBuffer->resizeBuffer(imageSize);

        //crashes for some reason
        /*
        VkCommandBuffer singleTimeCommand = commandManager->beginSingleTimeCommand();

        depthTarget->getImage(0)->transitionImageLayout(VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, singleTimeCommand);
        depthTarget->getImage(1)->transitionImageLayout(VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, singleTimeCommand);

        commandManager->endSingleTimeCommand(singleTimeCommand);
        */
        

        vvh::RenCreateRenderPass({
            .m_depthFormat = m_vkState().m_depthMapFormat,
            .m_device = m_vkState().m_device,
            .m_swapChain = engineSwapchain,
            .m_clear = false,
            .m_renderPass = imguiRenderPass
            });

        swapchain->createImGuiFramebuffers(depthTarget, imguiRenderPass);

        engineSwapchain.m_swapChainFramebuffers = swapchain->getImguiFrameBuffer();
        m_vkState().m_swapChain = engineSwapchain;



        m_engine.SendMsg(MsgWindowSize{});
        //send Message window resized maybe (aspect ratio incorrect)
    }

    bool RendererRayTraced::OnRecordNextFrame(Message message) {
        VkResult result = swapchain->acquireNextImage(currentFrame);
        m_vkState().m_imageIndex = swapchain->getImageIndex(currentFrame);

        
        if (result == VK_ERROR_OUT_OF_DATE_KHR) {
            resizeWindow();
        }  
        else if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) {
            std::cout << std::to_string(result);
            throw std::runtime_error("failed to acquire swap chain image! VkResult: " + std::to_string(result));
        }

        if (m_renderSettings().refresh) {
            resizeWindow();
            m_renderSettings().refresh = false;
        }

        commandManager->beginCommand(currentFrame);
        rasterizer->recordCommandBuffer(currentFrame);
        reprojectionPass->recordCommandBuffer(currentFrame);


        switch (m_renderSettings().methode)
        {
        case vvh::RenderMethode::PATHTRACING:
        {
            if (m_renderSettings().domain == vvh::IlluminationDomain::COMBINED || m_renderSettings().domain == vvh::IlluminationDomain::DIRECT) {
                raytracer_direct->recordCommandBuffer(currentFrame);
            }
            if (m_renderSettings().domain == vvh::IlluminationDomain::COMBINED || m_renderSettings().domain == vvh::IlluminationDomain::INDIRECT) {
                raytracer_indirect->recordCommandBuffer(currentFrame);
            }
            break;
        }
        case  vvh::RenderMethode::RESTIR:
        {
            if (m_renderSettings().domain == vvh::IlluminationDomain::COMBINED || m_renderSettings().domain == vvh::IlluminationDomain::DIRECT) {
                restir_temporal->recordCommandBuffer(currentFrame);
                restir_spatial->recordCommandBuffer(currentFrame);
            }
            if (m_renderSettings().domain == vvh::IlluminationDomain::COMBINED || m_renderSettings().domain == vvh::IlluminationDomain::INDIRECT) {
                restirGI_temporal->recordCommandBuffer(currentFrame);
                restirGI_spatial->recordCommandBuffer(currentFrame);
            }
            break;
        }
        case  vvh::RenderMethode::RESTIRIR:
        {
            if (m_renderSettings().domain == vvh::IlluminationDomain::COMBINED || m_renderSettings().domain == vvh::IlluminationDomain::DIRECT) {
                restir_temporal->recordCommandBuffer(currentFrame);
                restir_spatial->recordCommandBuffer(currentFrame);
            }
            if (m_renderSettings().domain == vvh::IlluminationDomain::COMBINED || m_renderSettings().domain == vvh::IlluminationDomain::INDIRECT) {
                mortonCode->recordCommandBuffer(currentFrame);

                histogramPiplineAB->recordCommandBuffer(currentFrame, &pushConstants1);
                sortPiplineAB->recordCommandBuffer(currentFrame, &pushConstants1);

                histogramPiplineBA->recordCommandBuffer(currentFrame, &pushConstants2);
                sortPiplineBA->recordCommandBuffer(currentFrame, &pushConstants2);

                histogramPiplineAB->recordCommandBuffer(currentFrame, &pushConstants3);
                sortPiplineAB->recordCommandBuffer(currentFrame, &pushConstants3);

                histogramPiplineBA->recordCommandBuffer(currentFrame, &pushConstants4);
                sortPiplineBA->recordCommandBuffer(currentFrame, &pushConstants4);

                pdfEstimation->recordCommandBuffer(currentFrame);

                restir_IR_temporal->recordCommandBuffer(currentFrame);
                restir_IR_spatial->recordCommandBuffer(currentFrame);

                if (m_renderSettings().useScoreVisualization) {
                    scoringVisualization->recordCommandBuffer(currentFrame);
                }

                scoring->recordCommandBuffer(currentFrame); 

                histogramPiplineAB->recordCommandBuffer(currentFrame, &pushConstants1);
                sortPiplineAB->recordCommandBuffer(currentFrame, &pushConstants1);

                histogramPiplineBA->recordCommandBuffer(currentFrame, &pushConstants2);
                sortPiplineBA->recordCommandBuffer(currentFrame, &pushConstants2);

                histogramPiplineAB->recordCommandBuffer(currentFrame, &pushConstants3);
                sortPiplineAB->recordCommandBuffer(currentFrame, &pushConstants3);

                histogramPiplineBA->recordCommandBuffer(currentFrame, &pushConstants4);
                sortPiplineBA->recordCommandBuffer(currentFrame, &pushConstants4);

                limitCalculation->recordCommandBuffer(currentFrame);

                vplGenerationEvolutionaryReplacment->recordCommandBuffer(currentFrame);
            }

            break;
        }
        case vvh::RenderMethode::IRTESTING:
        {
            InstantRadiosityTesting->recordCommandBuffer(currentFrame);
            break;
        }
        case vvh::RenderMethode::IR:
        {
            vplGenerationRandomReplacment->recordCommandBuffer(currentFrame);

            mortonCode->recordCommandBuffer(currentFrame);

            histogramPiplineAB->recordCommandBuffer(currentFrame, &pushConstants1);
            sortPiplineAB->recordCommandBuffer(currentFrame, &pushConstants1);

            histogramPiplineBA->recordCommandBuffer(currentFrame, &pushConstants2);
            sortPiplineBA->recordCommandBuffer(currentFrame, &pushConstants2);

            histogramPiplineAB->recordCommandBuffer(currentFrame, &pushConstants3);
            sortPiplineAB->recordCommandBuffer(currentFrame, &pushConstants3);

            histogramPiplineBA->recordCommandBuffer(currentFrame, &pushConstants4);
            sortPiplineBA->recordCommandBuffer(currentFrame, &pushConstants4);

            pdfEstimation->recordCommandBuffer(currentFrame);


            /*
            std::vector<uint32_t> sotedMortonCodes = sort_elements_A->getData(currentFrame);

            std::cout << "smallest element: " << sotedMortonCodes[0] << "\n";
            std::cout << "largest element: " << sotedMortonCodes[vplCacheSize.width -1] << "\n";

            bool isSorted = true;

            for (int i = 1; i < vplCacheSize.width; i++) {
                if (sotedMortonCodes[i] < sotedMortonCodes[i - 1]) {
                    isSorted = false;
                }
            }

            std::cout << "is sorted: " << isSorted << "\n";
            */

            InstantRadiosityNaiveSampling->recordCommandBuffer(currentFrame);
            break;
        }
        case  vvh::RenderMethode::RESTIRIRNOREPLACMENT:
        {
            //vplGenerationRandomReplacment->recordCommandBuffer(currentFrame);

            mortonCode->recordCommandBuffer(currentFrame);

            histogramPiplineAB->recordCommandBuffer(currentFrame, &pushConstants1);
            sortPiplineAB->recordCommandBuffer(currentFrame, &pushConstants1);

            histogramPiplineBA->recordCommandBuffer(currentFrame, &pushConstants2);
            sortPiplineBA->recordCommandBuffer(currentFrame, &pushConstants2);

            histogramPiplineAB->recordCommandBuffer(currentFrame, &pushConstants3);
            sortPiplineAB->recordCommandBuffer(currentFrame, &pushConstants3);

            histogramPiplineBA->recordCommandBuffer(currentFrame, &pushConstants4);
            sortPiplineBA->recordCommandBuffer(currentFrame, &pushConstants4);

            pdfEstimation->recordCommandBuffer(currentFrame);

            restir_IR_temporal->recordCommandBuffer(currentFrame);
            restir_IR_spatial->recordCommandBuffer(currentFrame);
            break;
        }
        }

        combinePass->recordCommandBuffer(currentFrame);
        //copy images to previous image buffers
        //WARNING!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!
        //Writing to the next image might introduce syncronisation errors.
        //should such errors ever occur, intorduce a ubo vector and ensure that the previous view and projection matrix are read from the ubo of the same frame in flight
        //(and copy to the same frame in flight here)
        lightingPreviousTarget->getImage(nextFrame)->recordCopyFromImage(accumulatedLightingTarget->getImage(currentFrame), VK_IMAGE_LAYOUT_GENERAL, currentFrame);
        positionPreviousTarget->getImage(nextFrame)->recordCopyFromImage(positionTarget->getImage(currentFrame), VK_IMAGE_LAYOUT_GENERAL, currentFrame);

       

        reservoirDI_A->getBuffer(nextFrame)->recordCopyFromBuffer(reservoirDI_B->getBuffer(currentFrame), currentFrame);
        reservoirGI_A->getBuffer(nextFrame)->recordCopyFromBuffer(reservoirGI_B->getBuffer(currentFrame), currentFrame);
        reservoirIR_A->getBuffer(nextFrame)->recordCopyFromBuffer(reservoirIR_B->getBuffer(currentFrame), currentFrame);

        vplCache->getBuffer(nextFrame)->recordCopyFromBuffer(vplCache->getBuffer(currentFrame), currentFrame);
        vplCacheShading->getBuffer(nextFrame)->recordCopyFromBuffer(vplCacheShading->getBuffer(currentFrame), currentFrame);

        swapchain->recordImageTransfer(currentFrame, combinedTarget);
        //swapchain->recordImageTransfer(currentFrame, albedoTarget);

        RtTarget->recordClearRenderTarget(currentFrame);

        if (isRendering) {
            framesRemainingRender--;

            if (framesRemainingRender == 0) {
                isRendering = false;
                accumulatedFrameCount->recordClearRenderTarget(currentFrame);
                screenshotRequested = true;
            }
        }


        if (isPreRendering) {
            framesRemainingPreRender--;

            if (framesRemainingPreRender == 0) {
                isPreRendering = false;
                isRendering = true;
                accumulatedFrameCount->recordClearRenderTarget(currentFrame);
            }
        }

        accumulatedFrameCount->getImage(nextFrame)->recordCopyFromImage(accumulatedFrameCount->getImage(currentFrame), VK_IMAGE_LAYOUT_GENERAL, currentFrame);



        //imgui will queue its command buffer after this
        commandManager->QueueCommandBufferForExecution(currentFrame);

        return false;
    }

    void RendererRayTraced::updateUniformBuffer(uint32_t currentImage) {

        auto [lToW, view, proj] = *m_registry.GetView<LocalToWorldMatrix&, ViewMatrix&, ProjectionMatrix&>().begin();

        UniformBufferObject ubo{};

        ubo.view = view();
        ubo.proj = proj();

        ubo.prevView = uniforms.view;
        ubo.prevProj = uniforms.proj;

        ubo.viewInv = glm::transpose(glm::inverse(ubo.view)); // Transpose inverse view matrix
        ubo.projInv = glm::transpose(glm::inverse(ubo.proj));

        ubo.seed = dist(gen);
        ubo.lightCount = lightManager->getLightCount();
        ubo.x_dimensions = swapchain->getExtent().width;
        ubo.y_dimensions = swapchain->getExtent().height;
        ubo.isFirstFrame = isFirstFrame;

        switch (m_renderSettings().domain) {
        case vvh::IlluminationDomain::COMBINED:
            ubo.illuminationDomain = 0;
            break;
        case vvh::IlluminationDomain::DIRECT:
            ubo.illuminationDomain = 1;
            break;
        case vvh::IlluminationDomain::INDIRECT:
            ubo.illuminationDomain = 2;
            break;
        }

        if (isRendering) {
            ubo.maxAccumulatedFrames = m_renderSettings().accumulatedFramesRender;
        }
        else {
            ubo.maxAccumulatedFrames = m_renderSettings().maxAccumulatedFrames;
        }
       
        ubo.directSampleCount = m_renderSettings().directSampleCount;
        ubo.indirectSampleCountForward = m_renderSettings().indirectSampleCountForward;
        ubo.indirectSampleCountBidirectional = m_renderSettings().indirectSampleCountBidirectional;

        ubo.candidateSamplesRestirDi = m_renderSettings().candidateSamplesRestirDi;
        ubo.candidateSamplesRestirGI = m_renderSettings().candidateSamplesRestirGI;
        ubo.candidateSamplesRestirLVC = m_renderSettings().candidateSamplesRestirIR;

        ubo.spatialRadiusRestirDI = m_renderSettings().spatialRadiusRestirDI;
        ubo.spatialRadiusRestirGI = m_renderSettings().spatialRadiusRestirGI;
        ubo.spatialRadiusRestirLVC = m_renderSettings().spatialRadiusRestirIR;

        ubo.spatialSamplesRestirDI = m_renderSettings().spatialSamplesRestirDI;
        ubo.spatialSamplesRestirGI = m_renderSettings().spatialSamplesRestirGI;
        ubo.spatialSamplesRestirLVC = m_renderSettings().spatialSamplesRestirIR;

        ubo.useVisibilityCandidate = m_renderSettings().useVisibilityCandidate;
        ubo.useVisibilityTemporal = m_renderSettings().useVisibilityTemporal;
        ubo.useUnbiased = m_renderSettings().useUnbiased;
        ubo.useVisibilityUnbiased = m_renderSettings().useVisibilityUnbiased;

        ubo.useTemporalReuse = m_renderSettings().useTemporalReuse;
        ubo.useSpatialReuse = m_renderSettings().useSpatialReuse;
        ubo.replacmentMethode = m_renderSettings().replacmentMethode;

        isFirstFrame = 0;

        uniforms = ubo;

        uniformBuffer_c[currentImage]->updateBuffer(&ubo, 1);

        InstantRadiosityUniforms uboIR{};

        uboIR.LVCSize = vplCacheSize.width;
        //hardcoded for now!
        uboIR.min = glm::vec3(-16.0, -10.0, -2.0);
        uboIR.max = glm::vec3(16.0, 10.0, 12.0);

        instantRadiosityUniformsBuffer[currentImage]->updateBuffer(&uboIR, 1);

    }

    bool RendererRayTraced::OnPrepareNextFrame(Message message) {
        commandManager->waitForFence(currentFrame);
        updateUniformBuffer(currentFrame);

        if (materialManager->materialChanged() || textureManager->texturesChanged()) {
            commonDescriptors->destroyDescriptorSets();
        }
        if (objectManager->meshesChanged() || objectManager->instancesChanged() || lightManager->lightsChanged()) {
            rtDescriptors->destroyDescriptorSets();
            instantRadiosityDescriptors->destroyDescriptorSets();
            mortonCodeDescriptors->destroyDescriptorSets();
            pdfEstimationDescriptors->destroyDescriptorSets();
            scoringDescriptors->destroyDescriptorSets();
            scoringVisualizationDescriptors->destroyDescriptorSets();
            limitDescriptors->destroyDescriptorSets();
        }

        lightManager->prepareNextFrame();
        materialManager->prepareNextFrame();
        objectManager->prepareNextFrame();

        if (materialManager->materialChanged() || textureManager->texturesChanged()) {
            commonDescriptors->update();
        }
        if (objectManager->meshesChanged() || objectManager->instancesChanged() || lightManager->lightsChanged()) {
            rtDescriptors->update();
            instantRadiosityDescriptors->update();
            mortonCodeDescriptors->update();
            pdfEstimationDescriptors->update();
            scoringDescriptors->update();
            scoringVisualizationDescriptors->update();
            limitDescriptors->update();
        }

        if (m_renderSettings().startRender) {
            m_renderSettings().startRender = false;

            isPreRendering = true;
            framesRemainingPreRender = m_renderSettings().preRenderFrames;
            framesRemainingRender = m_renderSettings().accumulatedFramesRender;
        }

        return false;
    }


    bool RendererRayTraced::OnRenderNextFrame(Message message) {

        //copy render result to a host visible buffer
        if (screenshotRequested) {
            combinedTarget->getImage(currentFrame)->recordCopyImageToBuffer(screenshotBuffer->getBuffer(),currentFrame);
        }

        //transition swapchain image to present optimal
        swapchain->recordImagePresentLayoutTransition(currentFrame);
        commandManager->QueueCommandBufferPresentForExecution(currentFrame);

        commandManager->executeCommand(currentFrame, swapchain->getImageAvailableSemaphore(currentFrame), swapchain->getRenderFinishedSemaphore(currentFrame));

        VkResult result = swapchain->presentImage(currentFrame);

        //save the render result to file
        if (screenshotRequested) {
            //notice getData does wait for the device to idle and is therefore save
            std::vector<uint8_t> pixels = screenshotBuffer->getData();

            std::string filename = getRenderFilename();

            std::filesystem::path absolutePath = std::filesystem::absolute(filename);

            std::cout << "Saving Render to: " << absolutePath << std::endl;

            savePixelsToPNG(filename, pixels, swapchain->getExtent().width, swapchain->getExtent().height, combinedTarget->getFormat(), false);

            screenshotRequested = false;
        }


        if (m_renderSettings().refresh) {
            resizeWindow();
            m_renderSettings().refresh = false;
        }

        if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) {
            resizeWindow();
        } 
        else if (result != VK_SUCCESS) {
            throw std::runtime_error("failed to present swap chain image!");
        }

        currentFrame = (currentFrame + 1) % MAX_FRAMES_IN_FLIGHT;
        nextFrame = (currentFrame + 1) % MAX_FRAMES_IN_FLIGHT;

        objectManager->updateCurrentFrame(currentFrame);

        m_vkState().m_currentFrame = currentFrame;

        return false;
    }

    void RendererRayTraced::createInstance() {


        Uint32 count_instance_extensions;
        const char* const* instance_extensions = SDL_Vulkan_GetInstanceExtensions(&count_instance_extensions);

        if (instance_extensions == NULL) {
            std::cerr << "SDL_Vulkan_GetInstanceExtensions (count) failed: " << SDL_GetError() << std::endl;
        }

        std::vector<const char*> extensions(instance_extensions, instance_extensions + count_instance_extensions);

        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);

        vkb::InstanceBuilder instance_builder;

        auto system_info_ret = vkb::SystemInfo::get_system_info();
        if (!system_info_ret) { /* report error */ }
        auto system_info = system_info_ret.value();

        instance_builder
            .set_app_name("Vulkan Application")
            .set_engine_name("No Engine")
            .require_api_version(1, 2, 0);

        if (system_info.validation_layers_available) {
            instance_builder.enable_validation_layers().use_default_debug_messenger();
        }

        for (auto extension : extensions) {
            instance_builder.enable_extension(extension);
        }

        auto instance_ret = instance_builder.build();

        // simple error checking and helpful error messages
        if (!instance_ret) {
            std::cerr << "Failed to create Vulkan instance. Error: " << instance_ret.error().message() << "\n";
            return;
        }

        // Get handle and use however you want!
        instance = instance_ret.value();
        vkbInstance = instance_ret.value();


        volkInitialize();
        volkLoadInstance(instance);
    }

    void RendererRayTraced::pickPhysicalDevice() {
        vkb::PhysicalDeviceSelector selector{ vkbInstance };

        VkPhysicalDeviceFeatures requiredFeatures{};
        requiredFeatures.samplerAnisotropy = VK_TRUE;
        requiredFeatures.shaderStorageImageReadWithoutFormat = VK_TRUE;
        requiredFeatures.shaderStorageImageWriteWithoutFormat = VK_TRUE;

        VkPhysicalDeviceAccelerationStructureFeaturesKHR accelFeatures{
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR
        };
        accelFeatures.accelerationStructure = VK_TRUE;

        VkPhysicalDeviceRayTracingPipelineFeaturesKHR rtPipelineFeatures{
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_FEATURES_KHR
        };
        rtPipelineFeatures.rayTracingPipeline = VK_TRUE;

        VkPhysicalDeviceShaderAtomicFloatFeaturesEXT atomicFloatFeatures{};
        atomicFloatFeatures.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_ATOMIC_FLOAT_FEATURES_EXT;
        atomicFloatFeatures.shaderBufferFloat32AtomicAdd = VK_TRUE;
        atomicFloatFeatures.shaderBufferFloat32Atomics = VK_TRUE;

        // Everything promoted in 1.2 goes into this single struct
        VkPhysicalDeviceVulkan12Features features12 = {};
        features12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;

        // Scalar Layout
        features12.scalarBlockLayout = VK_TRUE;

        // Buffer Device Address (moved from bdaFeatures)
        features12.bufferDeviceAddress = VK_TRUE;

        // Descriptor Indexing (moved from indexingFeatures)
        features12.descriptorIndexing = VK_TRUE; // Master toggle required by spec
        features12.descriptorBindingPartiallyBound = VK_TRUE;
        features12.descriptorBindingVariableDescriptorCount = VK_TRUE;
        features12.descriptorBindingSampledImageUpdateAfterBind = VK_TRUE;
        features12.runtimeDescriptorArray = VK_TRUE;
        features12.shaderSampledImageArrayNonUniformIndexing = VK_TRUE;
        features12.shaderStorageBufferArrayNonUniformIndexing = VK_TRUE;

        // Build the selector with your requirements
        auto phys_device_ret = selector
            .set_surface(surface)
            .require_present()                          // we want presentation support
            .set_minimum_version(1, 2)                  // require Vulkan 1.2 or higher
            .require_dedicated_transfer_queue()         // optional: ensure transfer queue
            .add_required_extensions(deviceExtensions)  // enable the extensions you want
            .prefer_gpu_device_type(vkb::PreferredDeviceType::discrete)
            .set_required_features(requiredFeatures)
            .add_required_extension_features(accelFeatures)
            .add_required_extension_features(rtPipelineFeatures)
            .add_required_extension_features(atomicFloatFeatures)
            .add_required_extension_features(features12) // Added 1.2 struct only
            .select();

        // Handle errors
        if (!phys_device_ret) {
            throw std::runtime_error(
                std::string("Failed to select suitable GPU: ") + phys_device_ret.error().message()
            );
        }

        // Store both the vk-bootstrap object and the raw handle
        vkbphysicalDevice = phys_device_ret.value();
        physicalDevice = vkbphysicalDevice.physical_device;

        VkPhysicalDeviceProperties2 prop2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
        m_rtProperties.pNext = &m_asProperties;
        prop2.pNext = &m_rtProperties;
        vkGetPhysicalDeviceProperties2(physicalDevice, &prop2);
    }

    void RendererRayTraced::createLogicalDevice() {
        // Build the logical device
        vkb::DeviceBuilder deviceBuilder{ vkbphysicalDevice };

        vkbDevice = deviceBuilder.build().value();

        // Extract Vulkan handles
        device = vkbDevice.device;

        // Retrieve queues
        graphicsQueue = vkbDevice.get_queue(vkb::QueueType::graphics).value();
        presentQueue = vkbDevice.get_queue(vkb::QueueType::present).value();

        graphicsQueueIndex = vkbDevice.get_queue_index(vkb::QueueType::graphics).value();
        presentQueueIndex = vkbDevice.get_queue_index(vkb::QueueType::present).value();

        volkLoadDevice(device);
    }

    bool RendererRayTraced::savePixelsToPNG(
        const std::string& filename,
        const std::vector<uint8_t>& pixels,
        uint32_t width,
        uint32_t height,
        VkFormat format,
        bool flipVertically)
    {
        if (width == 0 || height == 0 || pixels.empty()) {
            return false;
        }

        // Determine the number of channels and whether channel order
        // needs to be converted from BGR(A) to RGB(A).
        int channels = 0;
        bool bgra = false;
        bool bgr = false;

        switch (format) {

        case VK_FORMAT_R8_UNORM:
            channels = 1;
            break;

        case VK_FORMAT_R8G8_UNORM:
            channels = 2;
            break;

        case VK_FORMAT_R8G8B8_UNORM:
        case VK_FORMAT_R8G8B8_SRGB:
            channels = 3;
            break;

        case VK_FORMAT_B8G8R8_UNORM:
        case VK_FORMAT_B8G8R8_SRGB:
            channels = 3;
            bgr = true;
            break;

        case VK_FORMAT_R8G8B8A8_UNORM:
        case VK_FORMAT_R8G8B8A8_SRGB:
            channels = 4;
            break;

        case VK_FORMAT_B8G8R8A8_UNORM:
        case VK_FORMAT_B8G8R8A8_SRGB:
            channels = 4;
            bgra = true;
            break;

        default:
            throw std::runtime_error(
                "Unsupported Vulkan format for 8-bit PNG output!"
            );
        }

        // Validate dimensions and prevent integer overflow.
        if (width > static_cast<uint32_t>(std::numeric_limits<int>::max()) ||
            height > static_cast<uint32_t>(std::numeric_limits<int>::max())) {
            return false;
        }

        const size_t rowSize = static_cast<size_t>(width) * channels;

        if (rowSize > static_cast<size_t>(std::numeric_limits<int>::max()) ||
            height > std::numeric_limits<size_t>::max() / rowSize) {
            return false;
        }

        const size_t expectedSize = rowSize * height;

        if (pixels.size() < expectedSize) {
            return false;
        }

        // Create a copy only when conversion or flipping is necessary.
        std::vector<uint8_t> convertedPixels;

        const uint8_t* imageData = pixels.data();

        if (bgra || bgr || flipVertically) {

            convertedPixels.assign(
                pixels.begin(),
                pixels.begin() + expectedSize
            );

            // Convert BGR(A) to RGB(A).
            if (bgra || bgr) {
                for (size_t i = 0; i < expectedSize; i += channels) {
                    std::swap(
                        convertedPixels[i],
                        convertedPixels[i + 2]
                    );
                }
            }

            // Flip rows vertically if requested.
            if (flipVertically) {
                std::vector<uint8_t> row(rowSize);

                for (uint32_t y = 0; y < height / 2; ++y) {

                    uint8_t* top = convertedPixels.data() + y * rowSize;

                    uint8_t* bottom =
                        convertedPixels.data() +
                        (height - 1 - y) * rowSize;

                    std::copy(top, top + rowSize, row.begin());

                    std::copy(
                        bottom,
                        bottom + rowSize,
                        top
                    );

                    std::copy(
                        row.begin(),
                        row.end(),
                        bottom
                    );
                }
            }

            imageData = convertedPixels.data();
        }

        // Write PNG.
        return stbi_write_png(
            filename.c_str(),
            static_cast<int>(width),
            static_cast<int>(height),
            channels,
            imageData,
            static_cast<int>(rowSize)
        ) != 0;
    }

    std::string RendererRayTraced::getRenderFilename() {
        std::string filename = "renders/";


        switch (m_renderSettings().methode) {
        case vvh::RenderMethode::PATHTRACING:
            filename += "Pathtracing_";
            break;
        case vvh::RenderMethode::RESTIR:
            filename += "ReSTIR_";
            break;
        case vvh::RenderMethode::RESTIRIR:
            filename += "ReSTIR_IR_";
            break;
        }

        switch (m_renderSettings().domain) {
        case vvh::IlluminationDomain::COMBINED:
            filename += "Combined_";
            break;
        case vvh::IlluminationDomain::DIRECT:
            filename += "Direct_";
            break;
        case vvh::IlluminationDomain::INDIRECT:
            filename += "Indirect_";
            break;
        }


        filename += std::to_string(m_renderSettings().accumulatedFramesRender);

        filename += "_frames.png";

        return filename;
    }



}