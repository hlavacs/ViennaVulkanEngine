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
        delete pdfEstimationDescriptorsMain;
        delete pdfEstimationDescriptorsNew;
        delete scoringDescriptorsMain;
        delete scoringDescriptorsNew;
        delete scoringVisualizationDescriptors;
        delete limitDescriptors;
        delete replacmentVisualizationDescriptors;
        delete sortDescriptorsABMain;
        delete sortDescriptorsBAMain;
        delete histogramDescriptorsABMain;
        delete histogramDescriptorsBAMain;
        delete sortDescriptorsABNew;
        delete sortDescriptorsBANew;
        delete histogramDescriptorsABNew;
        delete histogramDescriptorsBANew;
        delete sortDescriptorsABTotal;
        delete sortDescriptorsBATotal;
        delete histogramDescriptorsABTotal;
        delete histogramDescriptorsBATotal;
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
        replacmentVisualization->freeResources();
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
        /*
        for (HostBuffer<InstantRadiosityUniforms>* buffer : seperationUniformsBuffer) {
            delete buffer;
        }
        */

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
        delete replacmentStatus;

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

    /*
    PerFrameDescriptorPlacment* RendererRayTraced::getSeperationUniformBufferDescriptorInput(int binding, VkShaderStageFlags stageFlags) {
        std::vector<DescriptorInput*> uniformBufferDescriptorInputs{};
        for (GenericBuffer* buffer : seperationUniformsBuffer) {
            DescriptorBufferInput* descriptorInput = new DescriptorBufferInput(buffer, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, stageFlags);
            uniformBufferDescriptorInputs.push_back(descriptorInput);
        }
        return new PerFrameDescriptorPlacment(uniformBufferDescriptorInputs, binding);
    }
    */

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

        instantRadiosityDescriptors->addDescriptorInput(vplCache->getDescriptorInput(5, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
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
        vplGenerationDescriptors->addDescriptorInput(sort_indices_A_Main->getDescriptorInput(4, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        vplGenerationDescriptors->addDescriptorInput(mutationPixelInedx->getDescriptorInput(5, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        vplGenerationDescriptors->addDescriptorInput(RtTarget->getDescriptorInput(6, VK_SHADER_STAGE_RAYGEN_BIT_KHR));


        vplGenerationDescriptors->finalize();
        vplGenerationDescriptors->update();
    }

    void RendererRayTraced::createVPLGenerationSeperateDescriptors() {
        vplGenerationSeperateDescriptors = new DescriptorManager(device);

        vplGenerationSeperateDescriptors->addDescriptorInput(normalTarget->getDescriptorInput(0, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        vplGenerationSeperateDescriptors->addDescriptorInput(positionTarget->getDescriptorInput(1, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        vplGenerationSeperateDescriptors->addDescriptorInput(vplCacheShading->getDescriptorInput(2, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        vplGenerationSeperateDescriptors->addDescriptorInput(vplCacheShadingNew->getDescriptorInput(3, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        vplGenerationSeperateDescriptors->addDescriptorInput(vplCacheNew->getDescriptorInput(4, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        vplGenerationSeperateDescriptors->addDescriptorInput(vplLimits->getDescriptorInput(5, VK_SHADER_STAGE_RAYGEN_BIT_KHR));
        vplGenerationSeperateDescriptors->addDescriptorInput(sort_indices_A_Main->getDescriptorInput(6, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        vplGenerationSeperateDescriptors->addDescriptorInput(mutationPixelInedx->getDescriptorInput(7, VK_SHADER_STAGE_RAYGEN_BIT_KHR));

        vplGenerationSeperateDescriptors->addDescriptorInput(RtTarget->getDescriptorInput(8, VK_SHADER_STAGE_RAYGEN_BIT_KHR));


        vplGenerationSeperateDescriptors->finalize();
        vplGenerationSeperateDescriptors->update();
    }

    void RendererRayTraced::createVPLSeperateReplacmentDescriptors() {
        vplSeperateReplacmentDescriptors = new DescriptorManager(device);

        vplSeperateReplacmentDescriptors->addDescriptorInput(sort_indices_A_Main->getDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT));
        vplSeperateReplacmentDescriptors->addDescriptorInput(sort_indices_A_New->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));
        vplSeperateReplacmentDescriptors->addDescriptorInput(vplCacheShading->getDescriptorInput(2, VK_SHADER_STAGE_COMPUTE_BIT));
        vplSeperateReplacmentDescriptors->addDescriptorInput(vplCache->getDescriptorInput(3, VK_SHADER_STAGE_COMPUTE_BIT));
        vplSeperateReplacmentDescriptors->addDescriptorInput(vplCacheShadingNew->getDescriptorInput(4, VK_SHADER_STAGE_COMPUTE_BIT));
        vplSeperateReplacmentDescriptors->addDescriptorInput(vplCacheNew->getDescriptorInput(5, VK_SHADER_STAGE_COMPUTE_BIT));
        vplSeperateReplacmentDescriptors->addDescriptorInput(vplLimits->getDescriptorInput(6, VK_SHADER_STAGE_COMPUTE_BIT));
        PerFrameDescriptorPlacment* uniformIRBufferDescriptors = getInstantRadiosityUniformBufferDescriptorInput(7, VK_SHADER_STAGE_COMPUTE_BIT);
        vplSeperateReplacmentDescriptors->addDescriptorInput(uniformIRBufferDescriptors);

        vplSeperateReplacmentDescriptors->finalize();
        vplSeperateReplacmentDescriptors->update();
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
        mortonCodeDescriptors->addDescriptorInput(vplCacheNew->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));
        mortonCodeDescriptors->addDescriptorInput(sort_elements_A_Main->getDescriptorInput(2, VK_SHADER_STAGE_COMPUTE_BIT));
        mortonCodeDescriptors->addDescriptorInput(sort_indices_A_Main->getDescriptorInput(3, VK_SHADER_STAGE_COMPUTE_BIT));
        mortonCodeDescriptors->addDescriptorInput(sort_elements_A_Total->getDescriptorInput(4, VK_SHADER_STAGE_COMPUTE_BIT));
        mortonCodeDescriptors->addDescriptorInput(sort_indices_A_Total->getDescriptorInput(5, VK_SHADER_STAGE_COMPUTE_BIT));

        PerFrameDescriptorPlacment* uniformIRBufferDescriptors = getInstantRadiosityUniformBufferDescriptorInput(6, VK_SHADER_STAGE_COMPUTE_BIT);
        mortonCodeDescriptors->addDescriptorInput(uniformIRBufferDescriptors);

        mortonCodeDescriptors->finalize();
    }

    void RendererRayTraced::createPdfEstimationDescriptorsMain() {
        pdfEstimationDescriptorsMain = new DescriptorManager(device);

        pdfEstimationDescriptorsMain->addDescriptorInput(vplCache->getDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT));
        pdfEstimationDescriptorsMain->addDescriptorInput(vplCacheShading->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));
        pdfEstimationDescriptorsMain->addDescriptorInput(sort_indices_A_Main->getDescriptorInput(2, VK_SHADER_STAGE_COMPUTE_BIT));

        PerFrameDescriptorPlacment* uniformIRBufferDescriptors = getInstantRadiosityUniformBufferDescriptorInput(3, VK_SHADER_STAGE_COMPUTE_BIT);
        pdfEstimationDescriptorsMain->addDescriptorInput(uniformIRBufferDescriptors);

        pdfEstimationDescriptorsMain->addDescriptorInput(pdfNearestMain->getDescriptorInput(4, VK_SHADER_STAGE_COMPUTE_BIT));


        pdfEstimationDescriptorsMain->finalize();
    }

    void RendererRayTraced::createPdfEstimationDescriptorsNew() {
        pdfEstimationDescriptorsNew = new DescriptorManager(device);

        pdfEstimationDescriptorsNew->addDescriptorInput(vplCache->getDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT));
        pdfEstimationDescriptorsNew->addDescriptorInput(vplCacheShading->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));
        pdfEstimationDescriptorsNew->addDescriptorInput(vplCacheNew->getDescriptorInput(2, VK_SHADER_STAGE_COMPUTE_BIT));
        pdfEstimationDescriptorsNew->addDescriptorInput(vplCacheShadingNew->getDescriptorInput(3, VK_SHADER_STAGE_COMPUTE_BIT));
        pdfEstimationDescriptorsNew->addDescriptorInput(sort_indices_A_Total->getDescriptorInput(4, VK_SHADER_STAGE_COMPUTE_BIT));

        PerFrameDescriptorPlacment* uniformIRBufferDescriptors = getInstantRadiosityUniformBufferDescriptorInput(5, VK_SHADER_STAGE_COMPUTE_BIT);
        pdfEstimationDescriptorsNew->addDescriptorInput(uniformIRBufferDescriptors);

        pdfEstimationDescriptorsNew->addDescriptorInput(pdfNearestNew->getDescriptorInput(6, VK_SHADER_STAGE_COMPUTE_BIT));

        pdfEstimationDescriptorsNew->finalize();
    }


    void RendererRayTraced::createScoringDescriptorsMain() {
        scoringDescriptorsMain = new DescriptorManager(device);

        scoringDescriptorsMain->addDescriptorInput(sort_elements_A_Main->getDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT));
        scoringDescriptorsMain->addDescriptorInput(sort_indices_A_Main->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));

        PerFrameDescriptorPlacment* uniformIRBufferDescriptors = getInstantRadiosityUniformBufferDescriptorInput(2, VK_SHADER_STAGE_COMPUTE_BIT);
        scoringDescriptorsMain->addDescriptorInput(uniformIRBufferDescriptors);

        scoringDescriptorsMain->addDescriptorInput(vplLimits->getDescriptorInput(3, VK_SHADER_STAGE_COMPUTE_BIT));

        scoringDescriptorsMain->addDescriptorInput(scoringMetrics->getDescriptorInput(4, VK_SHADER_STAGE_COMPUTE_BIT));

        scoringDescriptorsMain->addDescriptorInput(vplCacheShading->getDescriptorInput(5, VK_SHADER_STAGE_COMPUTE_BIT));
        scoringDescriptorsMain->addDescriptorInput(pdfNearestMain->getDescriptorInput(6, VK_SHADER_STAGE_COMPUTE_BIT));

        scoringDescriptorsMain->finalize();
    }

    void RendererRayTraced::createScoringDescriptorsNew() {
        scoringDescriptorsNew = new DescriptorManager(device);

        scoringDescriptorsNew->addDescriptorInput(sort_elements_A_New->getDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT));
        scoringDescriptorsNew->addDescriptorInput(sort_indices_A_New->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));

        scoringDescriptorsNew->addDescriptorInput(vplCacheShadingNew->getDescriptorInput(2, VK_SHADER_STAGE_COMPUTE_BIT));
        scoringDescriptorsNew->addDescriptorInput(pdfNearestNew->getDescriptorInput(3, VK_SHADER_STAGE_COMPUTE_BIT));

        scoringDescriptorsNew->finalize();
    }

    void RendererRayTraced::createScoringVisualizationDescriptors() {
        scoringVisualizationDescriptors = new DescriptorManager(device);

        PerFrameDescriptorPlacment* uniformBufferDescriptors = getUniformBufferDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT);
        scoringVisualizationDescriptors->addDescriptorInput(uniformBufferDescriptors);

        scoringVisualizationDescriptors->addDescriptorInput(scoringMetrics->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));

        scoringVisualizationDescriptors->addDescriptorInput(reservoirIR_B->getDescriptorInput(2, VK_SHADER_STAGE_COMPUTE_BIT));
        scoringVisualizationDescriptors->addDescriptorInput(RtTarget->getDescriptorInput(3, VK_SHADER_STAGE_COMPUTE_BIT));

        scoringVisualizationDescriptors->addDescriptorInput(vplCacheShading->getDescriptorInput(4, VK_SHADER_STAGE_COMPUTE_BIT));

        scoringVisualizationDescriptors->addDescriptorInput(pdfNearestMain->getDescriptorInput(5, VK_SHADER_STAGE_COMPUTE_BIT));

        scoringVisualizationDescriptors->finalize();
    }

    void RendererRayTraced::createLimitDescriptors() {
        limitDescriptors = new DescriptorManager(device);

        limitDescriptors->addDescriptorInput(sort_elements_A_Main->getDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT));
        limitDescriptors->addDescriptorInput(vplLimits->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));

        PerFrameDescriptorPlacment* uniformIRBufferDescriptors = getInstantRadiosityUniformBufferDescriptorInput(2, VK_SHADER_STAGE_COMPUTE_BIT);
        limitDescriptors->addDescriptorInput(uniformIRBufferDescriptors);

        limitDescriptors->finalize();
    }

    void RendererRayTraced::createreplacmentVisualizationDescriptors() {
        replacmentVisualizationDescriptors = new DescriptorManager(device);

        replacmentVisualizationDescriptors->addDescriptorInput(sort_indices_A_Main->getDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT));
        replacmentVisualizationDescriptors->addDescriptorInput(vplLimits->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));
        replacmentVisualizationDescriptors->addDescriptorInput(replacmentStatus->getDescriptorInput(2, VK_SHADER_STAGE_COMPUTE_BIT));
        replacmentVisualizationDescriptors->addDescriptorInput(reservoirIR_B->getDescriptorInput(3, VK_SHADER_STAGE_COMPUTE_BIT));
        replacmentVisualizationDescriptors->addDescriptorInput(RtTarget->getDescriptorInput(4, VK_SHADER_STAGE_COMPUTE_BIT));
        PerFrameDescriptorPlacment* uniformBufferDescriptors = getUniformBufferDescriptorInput(5, VK_SHADER_STAGE_COMPUTE_BIT);
        replacmentVisualizationDescriptors->addDescriptorInput(uniformBufferDescriptors);

        replacmentVisualizationDescriptors->finalize();
    }

    //Discripter for sorting main range
    void RendererRayTraced::createSortDescriptorsABMain() {
        sortDescriptorsABMain = new DescriptorManager(device);

        sortDescriptorsABMain->addDescriptorInput(sort_elements_A_Main->getDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT));
        sortDescriptorsABMain->addDescriptorInput(sort_elements_B_Main->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));

        sortDescriptorsABMain->addDescriptorInput(sort_histogram_Main->getDescriptorInput(2, VK_SHADER_STAGE_COMPUTE_BIT));

        sortDescriptorsABMain->addDescriptorInput(sort_indices_A_Main->getDescriptorInput(3, VK_SHADER_STAGE_COMPUTE_BIT));
        sortDescriptorsABMain->addDescriptorInput(sort_indices_B_Main->getDescriptorInput(4, VK_SHADER_STAGE_COMPUTE_BIT));

        sortDescriptorsABMain->finalize();
        sortDescriptorsABMain->update();
    }
    void RendererRayTraced::createSortDescriptorsBAMain() {
        sortDescriptorsBAMain = new DescriptorManager(device);

        sortDescriptorsBAMain->addDescriptorInput(sort_elements_B_Main->getDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT));
        sortDescriptorsBAMain->addDescriptorInput(sort_elements_A_Main->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));

        sortDescriptorsBAMain->addDescriptorInput(sort_histogram_Main->getDescriptorInput(2, VK_SHADER_STAGE_COMPUTE_BIT));

        sortDescriptorsBAMain->addDescriptorInput(sort_indices_B_Main->getDescriptorInput(3, VK_SHADER_STAGE_COMPUTE_BIT));
        sortDescriptorsBAMain->addDescriptorInput(sort_indices_A_Main->getDescriptorInput(4, VK_SHADER_STAGE_COMPUTE_BIT));

        sortDescriptorsBAMain->finalize();
        sortDescriptorsBAMain->update();
    }

    void RendererRayTraced::createHistogramDescriptorsABMain() {
        histogramDescriptorsABMain = new DescriptorManager(device);

        histogramDescriptorsABMain->addDescriptorInput(sort_elements_A_Main->getDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT));
        histogramDescriptorsABMain->addDescriptorInput(sort_histogram_Main->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));

        histogramDescriptorsABMain->finalize();
        histogramDescriptorsABMain->update();
    }
    void RendererRayTraced::createHistogramDescriptorsBAMain() {
        histogramDescriptorsBAMain = new DescriptorManager(device);

        histogramDescriptorsBAMain->addDescriptorInput(sort_elements_B_Main->getDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT));
        histogramDescriptorsBAMain->addDescriptorInput(sort_histogram_Main->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));

        histogramDescriptorsBAMain->finalize();
        histogramDescriptorsBAMain->update();
    }


    //Descripter for sorting new range
    void RendererRayTraced::createSortDescriptorsABNew() {
        sortDescriptorsABNew = new DescriptorManager(device);

        sortDescriptorsABNew->addDescriptorInput(sort_elements_A_New->getDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT));
        sortDescriptorsABNew->addDescriptorInput(sort_elements_B_New->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));

        sortDescriptorsABNew->addDescriptorInput(sort_histogram_New->getDescriptorInput(2, VK_SHADER_STAGE_COMPUTE_BIT));

        sortDescriptorsABNew->addDescriptorInput(sort_indices_A_New->getDescriptorInput(3, VK_SHADER_STAGE_COMPUTE_BIT));
        sortDescriptorsABNew->addDescriptorInput(sort_indices_B_New->getDescriptorInput(4, VK_SHADER_STAGE_COMPUTE_BIT));

        sortDescriptorsABNew->finalize();
        sortDescriptorsABNew->update();
    }
    void RendererRayTraced::createSortDescriptorsBANew() {
        sortDescriptorsBANew = new DescriptorManager(device);

        sortDescriptorsBANew->addDescriptorInput(sort_elements_B_New->getDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT));
        sortDescriptorsBANew->addDescriptorInput(sort_elements_A_New->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));

        sortDescriptorsBANew->addDescriptorInput(sort_histogram_New->getDescriptorInput(2, VK_SHADER_STAGE_COMPUTE_BIT));

        sortDescriptorsBANew->addDescriptorInput(sort_indices_B_New->getDescriptorInput(3, VK_SHADER_STAGE_COMPUTE_BIT));
        sortDescriptorsBANew->addDescriptorInput(sort_indices_A_New->getDescriptorInput(4, VK_SHADER_STAGE_COMPUTE_BIT));

        sortDescriptorsBANew->finalize();
        sortDescriptorsBANew->update();
    }

    void RendererRayTraced::createHistogramDescriptorsABNew() {
        histogramDescriptorsABNew = new DescriptorManager(device);

        histogramDescriptorsABNew->addDescriptorInput(sort_elements_A_New->getDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT));
        histogramDescriptorsABNew->addDescriptorInput(sort_histogram_New->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));

        histogramDescriptorsABNew->finalize();
        histogramDescriptorsABNew->update();
    }
    void RendererRayTraced::createHistogramDescriptorsBANew() {
        histogramDescriptorsBANew = new DescriptorManager(device);

        histogramDescriptorsBANew->addDescriptorInput(sort_elements_B_New->getDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT));
        histogramDescriptorsBANew->addDescriptorInput(sort_histogram_New->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));

        histogramDescriptorsBANew->finalize();
        histogramDescriptorsBANew->update();
    }

    //Descripter for sorting total range
    void RendererRayTraced::createSortDescriptorsABTotal() {
        sortDescriptorsABTotal = new DescriptorManager(device);

        sortDescriptorsABTotal->addDescriptorInput(sort_elements_A_Total->getDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT));
        sortDescriptorsABTotal->addDescriptorInput(sort_elements_B_Total->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));

        sortDescriptorsABTotal->addDescriptorInput(sort_histogram_Total->getDescriptorInput(2, VK_SHADER_STAGE_COMPUTE_BIT));

        sortDescriptorsABTotal->addDescriptorInput(sort_indices_A_Total->getDescriptorInput(3, VK_SHADER_STAGE_COMPUTE_BIT));
        sortDescriptorsABTotal->addDescriptorInput(sort_indices_B_Total->getDescriptorInput(4, VK_SHADER_STAGE_COMPUTE_BIT));

        sortDescriptorsABTotal->finalize();
        sortDescriptorsABTotal->update();
    }
    void RendererRayTraced::createSortDescriptorsBATotal() {
        sortDescriptorsBATotal = new DescriptorManager(device);

        sortDescriptorsBATotal->addDescriptorInput(sort_elements_B_Total->getDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT));
        sortDescriptorsBATotal->addDescriptorInput(sort_elements_A_Total->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));

        sortDescriptorsBATotal->addDescriptorInput(sort_histogram_Total->getDescriptorInput(2, VK_SHADER_STAGE_COMPUTE_BIT));

        sortDescriptorsBATotal->addDescriptorInput(sort_indices_B_Total->getDescriptorInput(3, VK_SHADER_STAGE_COMPUTE_BIT));
        sortDescriptorsBATotal->addDescriptorInput(sort_indices_A_Total->getDescriptorInput(4, VK_SHADER_STAGE_COMPUTE_BIT));

        sortDescriptorsBATotal->finalize();
        sortDescriptorsBATotal->update();
    }

    void RendererRayTraced::createHistogramDescriptorsABTotal() {
        histogramDescriptorsABTotal = new DescriptorManager(device);

        histogramDescriptorsABTotal->addDescriptorInput(sort_elements_A_Total->getDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT));
        histogramDescriptorsABTotal->addDescriptorInput(sort_histogram_Total->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));

        histogramDescriptorsABTotal->finalize();
        histogramDescriptorsABTotal->update();
    }
    void RendererRayTraced::createHistogramDescriptorsBATotal() {
        histogramDescriptorsBATotal = new DescriptorManager(device);

        histogramDescriptorsBATotal->addDescriptorInput(sort_elements_B_Total->getDescriptorInput(0, VK_SHADER_STAGE_COMPUTE_BIT));
        histogramDescriptorsBATotal->addDescriptorInput(sort_histogram_Total->getDescriptorInput(1, VK_SHADER_STAGE_COMPUTE_BIT));

        histogramDescriptorsBATotal->finalize();
        histogramDescriptorsBATotal->update();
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


        vplCacheSizeMain = VkExtent2D(50000, 1);
        vplCacheSizeNew = VkExtent2D(50000, 1);
        vplCacheSizeTotal = VkExtent2D(vplCacheSizeMain.width + vplCacheSizeNew.width, 1);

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

        vplCache = new RenderTargetBuffer(vplCacheSizeMain.width, 1, VPL(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);
        vplCacheShading = new RenderTargetBuffer(vplCacheSizeMain.width, 1, VPLShading(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);

        vplCacheNew = new RenderTargetBuffer(vplCacheSizeNew.width, 1, VPL(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);
        vplCacheShadingNew = new RenderTargetBuffer(vplCacheSizeNew.width, 1, VPLShading(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);


        scoringMetrics = new RenderTargetBuffer(vplCacheSizeMain.width, 1, ScoringMetrics(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);
        replacmentStatus = new RenderTargetBuffer(vplCacheSizeMain.width, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);

        vplLimits = new RenderTargetBuffer(1, 1, VplLimits(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);

        mutationPixelInedx = new RenderTargetBuffer(vplCacheSizeMain.width, 1, PixelIndex(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);

        pdfNearestMain = new RenderTargetBuffer(vplCacheSizeMain.width, 1, float(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);
        pdfNearestNew = new RenderTargetBuffer(vplCacheSizeNew.width, 1, float(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);

        //Range of main VPLs
        sort_elements_A_Main = new RenderTargetBuffer(vplCacheSizeMain.width, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);
        sort_elements_B_Main = new RenderTargetBuffer(vplCacheSizeMain.width, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);

        sort_indices_A_Main = new RenderTargetBuffer(vplCacheSizeMain.width, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);
        sort_indices_B_Main = new RenderTargetBuffer(vplCacheSizeMain.width, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);

        sort_histogram_Main = new RenderTargetBuffer(vplCacheSizeMain.width, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);

        //Range of new VPLs
        sort_elements_A_New = new RenderTargetBuffer(vplCacheSizeNew.width, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);
        sort_elements_B_New = new RenderTargetBuffer(vplCacheSizeNew.width, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);

        sort_indices_A_New = new RenderTargetBuffer(vplCacheSizeNew.width, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);
        sort_indices_B_New = new RenderTargetBuffer(vplCacheSizeNew.width, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);

        sort_histogram_New = new RenderTargetBuffer(vplCacheSizeNew.width, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);

        //Range of all VPLs
        sort_elements_A_Total = new RenderTargetBuffer(vplCacheSizeTotal.width, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);
        sort_elements_B_Total = new RenderTargetBuffer(vplCacheSizeTotal.width, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);

        sort_indices_A_Total = new RenderTargetBuffer(vplCacheSizeTotal.width, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);
        sort_indices_B_Total = new RenderTargetBuffer(vplCacheSizeTotal.width, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);

        sort_histogram_Total = new RenderTargetBuffer(vplCacheSizeTotal.width, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);


        //SEPERATION
        /*
        seperationBlockCount = vplCacheSizeTotal.width / workGroupSize;

        OutputLow = new RenderTargetBuffer(vplCacheSizeMain.width, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);
        OutputHigh = new RenderTargetBuffer(vplCacheSizeNew.width, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);


        ScanInput = new RenderTargetBuffer(seperationBlockCount, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);
        ParentOffsets = new RenderTargetBuffer(seperationBlockCount, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);
        BlockOffsets = new RenderTargetBuffer(seperationBlockCount, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);
        BlockCounts = new RenderTargetBuffer(seperationBlockCount, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);
        ScanOutput = new RenderTargetBuffer(seperationBlockCount, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);
        ScanGroupSums = new RenderTargetBuffer(seperationBlockCount, 1, uint32_t(0), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, commandManager, device, physicalDevice);

        seperationUniformsBuffer.resize(MAX_FRAMES_IN_FLIGHT);
        for (int i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
            seperationUniformsBuffer[i] = new HostBuffer<InstantRadiosityUniforms>(1, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, 0, device, physicalDevice);
        }

        InstantRadiosityUniforms uboIR{};

        uboIR.VPLCacheSizeMain = vplCacheSizeMain.width;
        uboIR.VPLCacheSizeNew = vplCacheSizeNew.width;
        uboIR.VPLCacheSizeTotal = vplCacheSizeTotal.width;
        //hardcoded for now!
        uboIR.min = glm::vec3(-16.0, -10.0, -2.0);
        uboIR.max = glm::vec3(16.0, 10.0, 12.0);

        instantRadiosityUniformsBuffer[currentImage]->updateBuffer(&uboIR, 1);
        */
        //SEPERATION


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

        vplGenerationRandomReplacment = new PiplineRaytraced(device, physicalDevice, commandManager, m_rtProperties, commonDescriptors, instantRadiosityDescriptors, vplGenerationDescriptors, vplCacheSizeMain, "shaders/PathTracing/raygen_vpl_generation_random_replacment.rgen.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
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

        createSortDescriptorsABMain();
        createSortDescriptorsBAMain();
        createHistogramDescriptorsABMain();
        createHistogramDescriptorsBAMain();

        createSortDescriptorsABNew();
        createSortDescriptorsBANew();
        createHistogramDescriptorsABNew();
        createHistogramDescriptorsBANew();

        createSortDescriptorsABTotal();
        createSortDescriptorsBATotal();
        createHistogramDescriptorsABTotal();
        createHistogramDescriptorsBATotal();

        mortonCode = new PipelineFilter(device, physicalDevice, commandManager, mortonCodeDescriptors, vplCacheSizeTotal, VkExtent2D(16, 16), "shaders/PathTracing/IR_Morton_Code.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        mortonCode->initComputePipeline();


        //Setup for main cache sort
        uint32_t globalInvocationSizeMain = vplCacheSizeMain.width / NUM_BLOCKS_PER_WORKGROUP;
        uint32_t remainderMain = vplCacheSizeMain.width % NUM_BLOCKS_PER_WORKGROUP;
        globalInvocationSizeMain += remainderMain > 0 ? 1 : 0;

        VkExtent2D sortExtentMain = VkExtent2D(globalInvocationSizeMain, 1);

        pushConstants1Main.g_num_elements = vplCacheSizeMain.width;
        pushConstants1Main.g_shift = 0;
        pushConstants1Main.g_num_workgroups = (globalInvocationSizeMain + workGroupSize - 1) / workGroupSize;
        pushConstants1Main.g_num_blocks_per_workgroup = NUM_BLOCKS_PER_WORKGROUP;

        pushConstants2Main.g_num_elements = vplCacheSizeMain.width;
        pushConstants2Main.g_shift = 8;
        pushConstants2Main.g_num_workgroups = (globalInvocationSizeMain + workGroupSize - 1) / workGroupSize;
        pushConstants2Main.g_num_blocks_per_workgroup = NUM_BLOCKS_PER_WORKGROUP;

        pushConstants3Main.g_num_elements = vplCacheSizeMain.width;
        pushConstants3Main.g_shift = 16;
        pushConstants3Main.g_num_workgroups = (globalInvocationSizeMain + workGroupSize - 1) / workGroupSize;
        pushConstants3Main.g_num_blocks_per_workgroup = NUM_BLOCKS_PER_WORKGROUP;

        pushConstants4Main.g_num_elements = vplCacheSizeMain.width;
        pushConstants4Main.g_shift = 24;
        pushConstants4Main.g_num_workgroups = (globalInvocationSizeMain + workGroupSize - 1) / workGroupSize;
        pushConstants4Main.g_num_blocks_per_workgroup = NUM_BLOCKS_PER_WORKGROUP;

        sortPiplineABMain = new PipelineFilter(device, physicalDevice, commandManager, sortDescriptorsABMain, sortExtentMain, VkExtent2D(workGroupSize, workGroupSize), "shaders/PathTracing/IR_Radix.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, sizeof(PushConstantsSort));
        sortPiplineBAMain = new PipelineFilter(device, physicalDevice, commandManager, sortDescriptorsBAMain, sortExtentMain, VkExtent2D(workGroupSize, workGroupSize), "shaders/PathTracing/IR_Radix.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, sizeof(PushConstantsSort));
        sortPiplineABMain->initComputePipeline();
        sortPiplineBAMain->initComputePipeline();


        histogramPiplineABMain = new PipelineFilter(device, physicalDevice, commandManager, histogramDescriptorsABMain, sortExtentMain, VkExtent2D(workGroupSize, workGroupSize), "shaders/PathTracing/IR_Radix_Histogram.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, sizeof(PushConstantsSort));
        histogramPiplineBAMain = new PipelineFilter(device, physicalDevice, commandManager, histogramDescriptorsBAMain, sortExtentMain, VkExtent2D(workGroupSize, workGroupSize), "shaders/PathTracing/IR_Radix_Histogram.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, sizeof(PushConstantsSort));
        histogramPiplineABMain->initComputePipeline();
        histogramPiplineBAMain->initComputePipeline();


        //Setup for new cache sort
        uint32_t globalInvocationSizeNew = vplCacheSizeNew.width / NUM_BLOCKS_PER_WORKGROUP;
        uint32_t remainderNew = vplCacheSizeNew.width % NUM_BLOCKS_PER_WORKGROUP;
        globalInvocationSizeNew += remainderNew > 0 ? 1 : 0;

        VkExtent2D sortExtentNew = VkExtent2D(globalInvocationSizeNew, 1);

        pushConstants1New.g_num_elements = vplCacheSizeNew.width;
        pushConstants1New.g_shift = 0;
        pushConstants1New.g_num_workgroups = (globalInvocationSizeNew + workGroupSize - 1) / workGroupSize;
        pushConstants1New.g_num_blocks_per_workgroup = NUM_BLOCKS_PER_WORKGROUP;

        pushConstants2New.g_num_elements = vplCacheSizeNew.width;
        pushConstants2New.g_shift = 8;
        pushConstants2New.g_num_workgroups = (globalInvocationSizeNew + workGroupSize - 1) / workGroupSize;
        pushConstants2New.g_num_blocks_per_workgroup = NUM_BLOCKS_PER_WORKGROUP;

        pushConstants3New.g_num_elements = vplCacheSizeNew.width;
        pushConstants3New.g_shift = 16;
        pushConstants3New.g_num_workgroups = (globalInvocationSizeNew + workGroupSize - 1) / workGroupSize;
        pushConstants3New.g_num_blocks_per_workgroup = NUM_BLOCKS_PER_WORKGROUP;

        pushConstants4New.g_num_elements = vplCacheSizeNew.width;
        pushConstants4New.g_shift = 24;
        pushConstants4New.g_num_workgroups = (globalInvocationSizeNew + workGroupSize - 1) / workGroupSize;
        pushConstants4New.g_num_blocks_per_workgroup = NUM_BLOCKS_PER_WORKGROUP;

        sortPiplineABNew = new PipelineFilter(device, physicalDevice, commandManager, sortDescriptorsABNew, sortExtentNew, VkExtent2D(workGroupSize, workGroupSize), "shaders/PathTracing/IR_Radix.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, sizeof(PushConstantsSort));
        sortPiplineBANew = new PipelineFilter(device, physicalDevice, commandManager, sortDescriptorsBANew, sortExtentNew, VkExtent2D(workGroupSize, workGroupSize), "shaders/PathTracing/IR_Radix.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, sizeof(PushConstantsSort));
        sortPiplineABNew->initComputePipeline();
        sortPiplineBANew->initComputePipeline();


        histogramPiplineABNew = new PipelineFilter(device, physicalDevice, commandManager, histogramDescriptorsABNew, sortExtentNew, VkExtent2D(workGroupSize, workGroupSize), "shaders/PathTracing/IR_Radix_Histogram.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, sizeof(PushConstantsSort));
        histogramPiplineBANew = new PipelineFilter(device, physicalDevice, commandManager, histogramDescriptorsBANew, sortExtentNew, VkExtent2D(workGroupSize, workGroupSize), "shaders/PathTracing/IR_Radix_Histogram.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, sizeof(PushConstantsSort));
        histogramPiplineABNew->initComputePipeline();
        histogramPiplineBANew->initComputePipeline();


        //Setup for total cache sort
        uint32_t globalInvocationSizeTotal = vplCacheSizeTotal.width / NUM_BLOCKS_PER_WORKGROUP;
        uint32_t remainderTotal = vplCacheSizeTotal.width % NUM_BLOCKS_PER_WORKGROUP;
        globalInvocationSizeTotal += remainderTotal > 0 ? 1 : 0;

        VkExtent2D sortExtentTotal = VkExtent2D(globalInvocationSizeTotal, 1);

        pushConstants1Total.g_num_elements = vplCacheSizeTotal.width;
        pushConstants1Total.g_shift = 0;
        pushConstants1Total.g_num_workgroups = (globalInvocationSizeTotal + workGroupSize - 1) / workGroupSize;
        pushConstants1Total.g_num_blocks_per_workgroup = NUM_BLOCKS_PER_WORKGROUP;

        pushConstants2Total.g_num_elements = vplCacheSizeTotal.width;
        pushConstants2Total.g_shift = 8;
        pushConstants2Total.g_num_workgroups = (globalInvocationSizeTotal + workGroupSize - 1) / workGroupSize;
        pushConstants2Total.g_num_blocks_per_workgroup = NUM_BLOCKS_PER_WORKGROUP;

        pushConstants3Total.g_num_elements = vplCacheSizeTotal.width;
        pushConstants3Total.g_shift = 16;
        pushConstants3Total.g_num_workgroups = (globalInvocationSizeTotal + workGroupSize - 1) / workGroupSize;
        pushConstants3Total.g_num_blocks_per_workgroup = NUM_BLOCKS_PER_WORKGROUP;

        pushConstants4Total.g_num_elements = vplCacheSizeTotal.width;
        pushConstants4Total.g_shift = 24;
        pushConstants4Total.g_num_workgroups = (globalInvocationSizeTotal + workGroupSize - 1) / workGroupSize;
        pushConstants4Total.g_num_blocks_per_workgroup = NUM_BLOCKS_PER_WORKGROUP;

        sortPiplineABTotal = new PipelineFilter(device, physicalDevice, commandManager, sortDescriptorsABTotal, sortExtentTotal, VkExtent2D(workGroupSize, workGroupSize), "shaders/PathTracing/IR_Radix.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, sizeof(PushConstantsSort));
        sortPiplineBATotal = new PipelineFilter(device, physicalDevice, commandManager, sortDescriptorsBATotal, sortExtentTotal, VkExtent2D(workGroupSize, workGroupSize), "shaders/PathTracing/IR_Radix.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, sizeof(PushConstantsSort));
        sortPiplineABTotal->initComputePipeline();
        sortPiplineBATotal->initComputePipeline();


        histogramPiplineABTotal = new PipelineFilter(device, physicalDevice, commandManager, histogramDescriptorsABTotal, sortExtentTotal, VkExtent2D(workGroupSize, workGroupSize), "shaders/PathTracing/IR_Radix_Histogram.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, sizeof(PushConstantsSort));
        histogramPiplineBATotal = new PipelineFilter(device, physicalDevice, commandManager, histogramDescriptorsBATotal, sortExtentTotal, VkExtent2D(workGroupSize, workGroupSize), "shaders/PathTracing/IR_Radix_Histogram.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, sizeof(PushConstantsSort));
        histogramPiplineABTotal->initComputePipeline();
        histogramPiplineBATotal->initComputePipeline();



        createPdfEstimationDescriptorsMain();
        createPdfEstimationDescriptorsNew();

        pdfEstimationMain = new PipelineFilter(device, physicalDevice, commandManager, pdfEstimationDescriptorsMain, vplCacheSizeMain, VkExtent2D(16, 16), "shaders/PathTracing/IR_PDF_Estimation.spv", VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR);
        pdfEstimationMain->initComputePipeline();

        pdfEstimationNew = new PipelineFilter(device, physicalDevice, commandManager, pdfEstimationDescriptorsNew, vplCacheSizeTotal, VkExtent2D(16, 16), "shaders/PathTracing/IR_PDF_Estimation_New_VPLs.spv", VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR);
        pdfEstimationNew->initComputePipeline();


        createScoringDescriptorsMain();

        scoringMain = new PipelineFilter(device, physicalDevice, commandManager, scoringDescriptorsMain, vplCacheSizeMain, VkExtent2D(16, 16), "shaders/PathTracing/IR_Scoring.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        scoringMain->initComputePipeline();

        createScoringDescriptorsNew();

        scoringNew = new PipelineFilter(device, physicalDevice, commandManager, scoringDescriptorsNew, vplCacheSizeNew, VkExtent2D(16, 16), "shaders/PathTracing/IR_Scoring_New_VPLs.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        scoringNew->initComputePipeline();

        createScoringVisualizationDescriptors();

        scoringVisualization = new PipelineFilter(device, physicalDevice, commandManager, scoringVisualizationDescriptors, swapchain->getExtent(), VkExtent2D(16, 16), "shaders/PathTracing/IR_Scoring_Visualization.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        scoringVisualization->bindRenderTarget(RtTarget);
        scoringVisualization->initComputePipeline();

        createLimitDescriptors();

        limitCalculation = new PipelineFilter(device, physicalDevice, commandManager, limitDescriptors, vplCacheSizeMain, VkExtent2D(16, 16), "shaders/PathTracing/IR_Set_Replacment_Limits.spv", VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR);
        limitCalculation->initComputePipeline();

        createreplacmentVisualizationDescriptors();

        replacmentVisualization = new PipelineFilter(device, physicalDevice, commandManager, replacmentVisualizationDescriptors, swapchain->getExtent(), VkExtent2D(16, 16), "shaders/PathTracing/IR_Replacment_Visualization.spv", VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR);
        replacmentVisualization->bindRenderTarget(RtTarget);
        replacmentVisualization->initComputePipeline();

        setReplacmentStatus = new PipelineFilter(device, physicalDevice, commandManager, replacmentVisualizationDescriptors, vplCacheSizeMain, VkExtent2D(16, 16), "shaders/PathTracing/IR_Replacment_Status.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        setReplacmentStatus->initComputePipeline();

        vplGenerationEvolutionaryReplacment = new PiplineRaytraced(device, physicalDevice, commandManager, m_rtProperties, commonDescriptors, instantRadiosityDescriptors, vplGenerationDescriptors, vplCacheSizeMain, "shaders/PathTracing/IR_VPL_Generation_Evolutionary.rgen.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        vplGenerationEvolutionaryReplacment->bindRenderTarget(normalTarget);
        vplGenerationEvolutionaryReplacment->bindRenderTarget(positionTarget);

        vplGenerationEvolutionaryReplacment->initRayTracingPipeline();


        createVPLGenerationSeperateDescriptors();

        vplGenerationSeperate = new PiplineRaytraced(device, physicalDevice, commandManager, m_rtProperties, commonDescriptors, instantRadiosityDescriptors, vplGenerationSeperateDescriptors, vplCacheSizeNew, "shaders/PathTracing/IR_VPL_Generation_Seperate.rgen.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        vplGenerationSeperate->bindRenderTarget(normalTarget);
        vplGenerationSeperate->bindRenderTarget(positionTarget);
        vplGenerationSeperate->initRayTracingPipeline();

        createVPLSeperateReplacmentDescriptors();

        vplSeperateReplacment = new PipelineFilter(device, physicalDevice, commandManager, vplSeperateReplacmentDescriptors, vplCacheSizeMain, VkExtent2D(16, 16), "shaders/PathTracing/IR_VPL_Seperate_Replacment.spv", VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        vplSeperateReplacment->initComputePipeline();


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
        replacmentVisualizationDescriptors->update();
        reprojectionPassDescriptors->update();
        restir_temporal_descriptors->update();
        restir_spatial_descriptors->update();
        restirGI_temporal_descriptors->update();
        restirGI_spatial_descriptors->update();
        restirIR_temporal_descriptors->update();
        restirIR_spatial_descriptors->update();

        vplGenerationDescriptors->update();
        vplGenerationSeperateDescriptors->update();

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
        replacmentVisualization->setExtent(swapchain->getExtent());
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

                //Estimate Pdf of the main cache only taking vpls into account that are in the main cache
                histogramPiplineABMain->recordCommandBuffer(currentFrame, &pushConstants1Main);
                sortPiplineABMain->recordCommandBuffer(currentFrame, &pushConstants1Main);

                histogramPiplineBAMain->recordCommandBuffer(currentFrame, &pushConstants2Main);
                sortPiplineBAMain->recordCommandBuffer(currentFrame, &pushConstants2Main);

                histogramPiplineABMain->recordCommandBuffer(currentFrame, &pushConstants3Main);
                sortPiplineABMain->recordCommandBuffer(currentFrame, &pushConstants3Main);

                histogramPiplineBAMain->recordCommandBuffer(currentFrame, &pushConstants4Main);
                sortPiplineBAMain->recordCommandBuffer(currentFrame, &pushConstants4Main);

                pdfEstimationMain->recordCommandBuffer(currentFrame);

                if (m_renderSettings().replacmentMethode == vvh::ReplacmentMethod::DECOUPLED) {
                    //Estimate Pdf of the new cache only taking all vpls into account
                    
                    histogramPiplineABTotal->recordCommandBuffer(currentFrame, &pushConstants1Total);
                    sortPiplineABTotal->recordCommandBuffer(currentFrame, &pushConstants1Total);

                    histogramPiplineBATotal->recordCommandBuffer(currentFrame, &pushConstants2Total);
                    sortPiplineBATotal->recordCommandBuffer(currentFrame, &pushConstants2Total);

                    histogramPiplineABTotal->recordCommandBuffer(currentFrame, &pushConstants3Total);
                    sortPiplineABTotal->recordCommandBuffer(currentFrame, &pushConstants3Total);

                    histogramPiplineBATotal->recordCommandBuffer(currentFrame, &pushConstants4Total);
                    sortPiplineBATotal->recordCommandBuffer(currentFrame, &pushConstants4Total);
                    
                    pdfEstimationNew->recordCommandBuffer(currentFrame);
                    
                }
                
                

                restir_IR_temporal->recordCommandBuffer(currentFrame);
                restir_IR_spatial->recordCommandBuffer(currentFrame);

                if (m_renderSettings().useScoreVisualization) {
                    scoringVisualization->recordCommandBuffer(currentFrame);
                }

                scoringMain->recordCommandBuffer(currentFrame); 

                //sort main vpl cache by score
                histogramPiplineABMain->recordCommandBuffer(currentFrame, &pushConstants1Main);
                sortPiplineABMain->recordCommandBuffer(currentFrame, &pushConstants1Main);

                histogramPiplineBAMain->recordCommandBuffer(currentFrame, &pushConstants2Main);
                sortPiplineBAMain->recordCommandBuffer(currentFrame, &pushConstants2Main);

                histogramPiplineABMain->recordCommandBuffer(currentFrame, &pushConstants3Main);
                sortPiplineABMain->recordCommandBuffer(currentFrame, &pushConstants3Main);

                histogramPiplineBAMain->recordCommandBuffer(currentFrame, &pushConstants4Main);
                sortPiplineBAMain->recordCommandBuffer(currentFrame, &pushConstants4Main);

                if (m_renderSettings().replacmentMethode == vvh::ReplacmentMethod::DECOUPLED) {
                    //sort new vpl cache by score
                    scoringNew->recordCommandBuffer(currentFrame);

                    histogramPiplineABNew->recordCommandBuffer(currentFrame, &pushConstants1New);
                    sortPiplineABNew->recordCommandBuffer(currentFrame, &pushConstants1New);

                    histogramPiplineBANew->recordCommandBuffer(currentFrame, &pushConstants2New);
                    sortPiplineBANew->recordCommandBuffer(currentFrame, &pushConstants2New);

                    histogramPiplineABNew->recordCommandBuffer(currentFrame, &pushConstants3New);
                    sortPiplineABNew->recordCommandBuffer(currentFrame, &pushConstants3New);

                    histogramPiplineBANew->recordCommandBuffer(currentFrame, &pushConstants4New);
                    sortPiplineBANew->recordCommandBuffer(currentFrame, &pushConstants4New);
                }
                


                limitCalculation->recordCommandBuffer(currentFrame);

                if (m_renderSettings().useReplacmentVisualization) {
                    setReplacmentStatus->recordCommandBuffer(currentFrame);
                    replacmentVisualization->recordCommandBuffer(currentFrame);
                }
                if (m_renderSettings().replacmentMethode == vvh::ReplacmentMethod::COUPLED) {
                    vplGenerationEvolutionaryReplacment->recordCommandBuffer(currentFrame);
                }

                if (m_renderSettings().replacmentMethode == vvh::ReplacmentMethod::DECOUPLED) {
                    vplSeperateReplacment->recordCommandBuffer(currentFrame);
                    vplGenerationSeperate->recordCommandBuffer(currentFrame);
                }
                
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
            if (m_renderSettings().replacmentMethode != vvh::ReplacmentMethod::NOREPLACMENT) {
                vplGenerationRandomReplacment->recordCommandBuffer(currentFrame);
            }

            mortonCode->recordCommandBuffer(currentFrame);

            histogramPiplineABMain->recordCommandBuffer(currentFrame, &pushConstants1Main);
            sortPiplineABMain->recordCommandBuffer(currentFrame, &pushConstants1Main);

            histogramPiplineBAMain->recordCommandBuffer(currentFrame, &pushConstants2Main);
            sortPiplineBAMain->recordCommandBuffer(currentFrame, &pushConstants2Main);

            histogramPiplineABMain->recordCommandBuffer(currentFrame, &pushConstants3Main);
            sortPiplineABMain->recordCommandBuffer(currentFrame, &pushConstants3Main);

            histogramPiplineBAMain->recordCommandBuffer(currentFrame, &pushConstants4Main);
            sortPiplineBAMain->recordCommandBuffer(currentFrame, &pushConstants4Main);

            pdfEstimationMain->recordCommandBuffer(currentFrame);

            InstantRadiosityNaiveSampling->recordCommandBuffer(currentFrame);
            break;
        }
        case  vvh::RenderMethode::RESTIRIRNOREPLACMENT:
        {
            //vplGenerationRandomReplacment->recordCommandBuffer(currentFrame);

            mortonCode->recordCommandBuffer(currentFrame);

            histogramPiplineABMain->recordCommandBuffer(currentFrame, &pushConstants1Main);
            sortPiplineABMain->recordCommandBuffer(currentFrame, &pushConstants1Main);

            histogramPiplineBAMain->recordCommandBuffer(currentFrame, &pushConstants2Main);
            sortPiplineBAMain->recordCommandBuffer(currentFrame, &pushConstants2Main);

            histogramPiplineABMain->recordCommandBuffer(currentFrame, &pushConstants3Main);
            sortPiplineABMain->recordCommandBuffer(currentFrame, &pushConstants3Main);

            histogramPiplineBAMain->recordCommandBuffer(currentFrame, &pushConstants4Main);
            sortPiplineBAMain->recordCommandBuffer(currentFrame, &pushConstants4Main);

            pdfEstimationMain->recordCommandBuffer(currentFrame);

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

        vplCacheNew->getBuffer(nextFrame)->recordCopyFromBuffer(vplCacheNew->getBuffer(currentFrame), currentFrame);
        vplCacheShadingNew->getBuffer(nextFrame)->recordCopyFromBuffer(vplCacheShadingNew->getBuffer(currentFrame), currentFrame);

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

        uboIR.VPLCacheSizeMain = vplCacheSizeMain.width;
        uboIR.VPLCacheSizeNew = vplCacheSizeNew.width;
        uboIR.VPLCacheSizeTotal = vplCacheSizeTotal.width;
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
            pdfEstimationDescriptorsMain->destroyDescriptorSets();
            pdfEstimationDescriptorsNew->destroyDescriptorSets();
            scoringDescriptorsMain->destroyDescriptorSets();
            scoringDescriptorsNew->destroyDescriptorSets();
            scoringVisualizationDescriptors->destroyDescriptorSets();
            limitDescriptors->destroyDescriptorSets();
            replacmentVisualizationDescriptors->destroyDescriptorSets();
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
            pdfEstimationDescriptorsMain->update();
            pdfEstimationDescriptorsNew->update();
            scoringDescriptorsMain->update();
            scoringDescriptorsNew->update();
            scoringVisualizationDescriptors->update();
            limitDescriptors->update();
            replacmentVisualizationDescriptors->update();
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
        case vvh::RenderMethode::IR:
            filename += "IR_";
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