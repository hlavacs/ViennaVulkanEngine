/**
 * @file vrt_renderer.h
 * @brief Main ray traced renderer system.
 */

namespace vve {
	/** Top-level renderer that owns Vulkan objects and render systems. */
	class RendererRayTraced : public System {
		friend class Engine;
	public:
		/**
		 * @param systemName System identifier.
		 * @param engine Engine reference for messaging.
		 * @param windowName Window title/name.
		 */
		RendererRayTraced(std::string systemName, Engine& engine, std::string windowName);
		/** Release owned Vulkan resources. */
		~RendererRayTraced();
	private:

		/**
		 * Initialize Vulkan and rendering systems.
		 * @param message Message payload.
		 */
		bool OnInit(Message message);
		/**
		 * Prepare per-frame data.
		 * @param message Message payload.
		 */
		bool OnPrepareNextFrame(Message message);
		/**
		 * Record command buffers for the frame.
		 * @param message Message payload.
		 */
		bool OnRecordNextFrame(Message message);
		/**
		 * Submit and present the frame.
		 * @param message Message payload.
		 */
		bool OnRenderNextFrame(Message message);
		/**
		 * Cleanup and shutdown.
		 * @param message Message payload.
		 */
		bool OnQuit(Message message);

		void refresh();

		/** Create Vulkan instance and debug layers. */
		void createInstance();
		/** Select a physical device. */
		void pickPhysicalDevice();
		/** Create the logical device and queues. */
		void createLogicalDevice();

		PerFrameDescriptorPlacment* getUniformBufferDescriptorInput(int binding, VkShaderStageFlags stageFlags);
		PerFrameDescriptorPlacment* getBidirectionalUniformBufferDescriptorInput(int binding, VkShaderStageFlags stageFlags);

		void createCommonDescriptors();
		void createRtDescriptors();
		void createRtTargetsDescriptors();

		void createCombinePassDescriptors();
		void createReprojectPassDescriptors();

		void createRestirTemporalDescriptors();
		void createRestirSpatialDescriptors();

		void createRestirGITemporalDescriptors();
		void createRestirGISpatialDescriptors();

		void createRestirIRTemporalDescriptors();
		void createRestirIRSpatialDescriptors();

		void createRenderTargetSampler();



		/**
		 * Update per-frame uniform buffer data.
		 * @param currentImage Frame image index.
		 */
		void updateUniformBuffer(uint32_t currentImage);
		/** Handle window resize and swapchain recreation. */
		void resizeWindow();

		bool savePixelsToPNG(const std::string& filename, const std::vector<uint8_t>& pixels,uint32_t width,uint32_t height,VkFormat format,bool flipVertically = false);

		std::string getRenderFilename();


		VkRenderPass imguiRenderPass = VK_NULL_HANDLE;

		std::string m_windowName;
		vecs::Ref<WindowState> 		m_windowState{};
		vecs::Ref<WindowSDLState> 	m_windowSDLState{};

		const std::vector<const char*> deviceExtensions = {
		VK_KHR_SWAPCHAIN_EXTENSION_NAME,
		VK_EXT_DESCRIPTOR_INDEXING_EXTENSION_NAME,
		VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME,
		VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME,
		VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME,
		VK_EXT_SHADER_ATOMIC_FLOAT_EXTENSION_NAME
		};

		vkb::Instance vkbInstance;
		vkb::PhysicalDevice vkbphysicalDevice;
		vkb::Device vkbDevice;

		VkInstance instance;
		VkDebugUtilsMessengerEXT debugMessenger;
		VkSurfaceKHR surface;
		VkPhysicalDevice physicalDevice;
		VkDevice device;
		VkQueue graphicsQueue;
		VkQueue presentQueue;

		uint32_t graphicsQueueIndex;
		uint32_t presentQueueIndex;

		uint32_t currentFrame = 0;
		uint32_t nextFrame = 1;
		bool framebufferResized = false;

		uint32_t framesRemainingPreRender = 50;
		uint32_t framesRemainingRender = 100;
		bool isRendering = false;
		bool isPreRendering = false;
		bool screenshotRequested = false;

		DescriptorManager* commonDescriptors;
		DescriptorManager* rtDescriptors;
		DescriptorManager* rtTargetsDescriptors;
		DescriptorManager* combinePassDescriptors;
		DescriptorManager* reprojectionPassDescriptors;

		TextureManager* textureManager;
		ObjectManager* objectManager;
		MaterialManager* materialManager;
		LightManager* lightManager;

		CommandManager* commandManager;
		SwapChain* swapchain;
		PiplineRasterized* rasterizer;
		RenderTarget* mainTarget;
		RenderTarget* depthTarget;
		RenderTarget* RtTarget;
		PiplineRaytraced* raytracer_indirect;
		PiplineRaytraced* raytracer_direct;

		RenderTarget* lightingPreviousTarget;
		RenderTarget* lightingReprojectedTarget;
		RenderTarget* positionPreviousTarget;
		RenderTarget* reprojectionErrorTarget;
		RenderTarget* positionReprojectedTarget;

		PipelineFilter* reprojectionPass;

		RenderTarget* combinedTarget;
		RenderTarget* accumulatedLightingTarget;
		PipelineFilter* combinePass;

		RenderTarget* albedoTarget;
		RenderTarget* normalTarget;
		RenderTarget* trueNormalTarget;
		RenderTarget* specTarget;
		RenderTarget* positionTarget;
		RenderTarget* shadingNormalTarget;

		RenderTarget* accumulatedFrameCount;

		RenderTargetBuffer<ReservoirDI>* reservoirDI_A;
		RenderTargetBuffer<ReservoirDI>* reservoirDI_B;

		RenderTargetBuffer<ReservoirGI>* reservoirGI_A;
		RenderTargetBuffer<ReservoirGI>* reservoirGI_B;

		RenderTargetBuffer<ReservoirIR>* reservoirIR_A;
		RenderTargetBuffer<ReservoirIR>* reservoirIR_B;

		HostBuffer<uint8_t>* screenshotBuffer;

		PiplineRaytraced* restir_temporal;
		PiplineRaytraced* restir_spatial;

		PiplineRaytraced* restirGI_temporal;
		PiplineRaytraced* restirGI_spatial;

		DescriptorManager* restir_temporal_descriptors;
		DescriptorManager* restir_spatial_descriptors;

		DescriptorManager* restirGI_temporal_descriptors;
		DescriptorManager* restirGI_spatial_descriptors;

		DescriptorManager* restirIR_temporal_descriptors;
		DescriptorManager* restirIR_spatial_descriptors;

		VkExtent2D vplCacheSizeMain;
		VkExtent2D vplCacheSizeNew;
		VkExtent2D vplCacheSizeTotal;
		RenderTargetBuffer<VPL>* vplCache;
		RenderTargetBuffer<VPLShading>* vplCacheShading;
		RenderTargetBuffer<VPL>* vplCacheNew;
		RenderTargetBuffer<VPLShading>* vplCacheShadingNew;
		uint32_t workGroupSize = 256;

		uint32_t seperationBlockCount;

		DescriptorManager* vplGenerationDescriptors;
		DescriptorManager* instantRadiosityDescriptors;
		std::vector<HostBuffer<InstantRadiosityUniforms>*> instantRadiosityUniformsBuffer;
		void createVPLGenerationDescriptors();
		void createInstantRadiosityDescriptors();
		PerFrameDescriptorPlacment* getInstantRadiosityUniformBufferDescriptorInput(int binding, VkShaderStageFlags stageFlags);

		PiplineRaytraced* vplGenerationRandomReplacment;
		PiplineRaytraced* restir_IR_temporal;
		PiplineRaytraced* restir_IR_spatial;

		PiplineRaytraced* InstantRadiosityTesting;

		PiplineRaytraced* InstantRadiosityNaiveSampling;


		//pdf Estimation
		RenderTargetBuffer<uint32_t>* sort_elements_A_Main;
		RenderTargetBuffer<uint32_t>* sort_elements_B_Main;

		RenderTargetBuffer<uint32_t>* sort_indices_A_Main;
		RenderTargetBuffer<uint32_t>* sort_indices_B_Main;

		RenderTargetBuffer<uint32_t>* sort_histogram_Main;

		RenderTargetBuffer<uint32_t>* sort_elements_A_New;
		RenderTargetBuffer<uint32_t>* sort_elements_B_New;

		RenderTargetBuffer<uint32_t>* sort_indices_A_New;
		RenderTargetBuffer<uint32_t>* sort_indices_B_New;

		RenderTargetBuffer<uint32_t>* sort_histogram_New;

		RenderTargetBuffer<uint32_t>* sort_elements_A_Total;
		RenderTargetBuffer<uint32_t>* sort_elements_B_Total;

		RenderTargetBuffer<uint32_t>* sort_indices_A_Total;
		RenderTargetBuffer<uint32_t>* sort_indices_B_Total;

		RenderTargetBuffer<uint32_t>* sort_histogram_Total;


		/*
		RenderTargetBuffer<uint32_t>* OutputLow;
		RenderTargetBuffer<uint32_t>* OutputHigh;
		RenderTargetBuffer<uint32_t>* ScanInput;
		RenderTargetBuffer<uint32_t>* ParentOffsets;
		RenderTargetBuffer<uint32_t>* BlockOffsets;
		RenderTargetBuffer<uint32_t>* BlockCounts;
		RenderTargetBuffer<uint32_t>* ScanOutput;
		RenderTargetBuffer<uint32_t>* ScanGroupSums;
		std::vector<HostBuffer<InstantRadiosityUniforms>*> seperationUniformsBuffer;
		PerFrameDescriptorPlacment* getSeperationUniformBufferDescriptorInput(int binding, VkShaderStageFlags stageFlags);
		*/



		DescriptorManager* mortonCodeDescriptors;

		DescriptorManager* sortDescriptorsABMain;
		DescriptorManager* sortDescriptorsBAMain;

		DescriptorManager* histogramDescriptorsABMain;
		DescriptorManager* histogramDescriptorsBAMain;

		DescriptorManager* sortDescriptorsABNew;
		DescriptorManager* sortDescriptorsBANew;

		DescriptorManager* histogramDescriptorsABNew;
		DescriptorManager* histogramDescriptorsBANew;

		DescriptorManager* sortDescriptorsABTotal;
		DescriptorManager* sortDescriptorsBATotal;

		DescriptorManager* histogramDescriptorsABTotal;
		DescriptorManager* histogramDescriptorsBATotal;

		DescriptorManager* pdfEstimationDescriptorsMain;
		DescriptorManager* pdfEstimationDescriptorsNew;

		void createMortonCodeDescriptors();

		void createSortDescriptorsABMain();
		void createSortDescriptorsBAMain();

		void createHistogramDescriptorsABMain();
		void createHistogramDescriptorsBAMain();

		void createSortDescriptorsABNew();
		void createSortDescriptorsBANew();

		void createHistogramDescriptorsABNew();
		void createHistogramDescriptorsBANew();

		void createSortDescriptorsABTotal();
		void createSortDescriptorsBATotal();

		void createHistogramDescriptorsABTotal();
		void createHistogramDescriptorsBATotal();


		void createPdfEstimationDescriptorsMain();
		void createPdfEstimationDescriptorsNew();

		PipelineFilter* mortonCode;

		PipelineFilter* sortPiplineABMain;
		PipelineFilter* sortPiplineBAMain;
		PipelineFilter* histogramPiplineABMain;
		PipelineFilter* histogramPiplineBAMain;

		PipelineFilter* sortPiplineABNew;
		PipelineFilter* sortPiplineBANew;
		PipelineFilter* histogramPiplineABNew;
		PipelineFilter* histogramPiplineBANew;

		PipelineFilter* sortPiplineABTotal;
		PipelineFilter* sortPiplineBATotal;
		PipelineFilter* histogramPiplineABTotal;
		PipelineFilter* histogramPiplineBATotal;

		PipelineFilter* pdfEstimationMain;
		PipelineFilter* pdfEstimationNew;

		const uint32_t NUM_BLOCKS_PER_WORKGROUP = 32;

		PushConstantsSort pushConstants1Main;
		PushConstantsSort pushConstants2Main;
		PushConstantsSort pushConstants3Main;
		PushConstantsSort pushConstants4Main;

		PushConstantsSort pushConstants1New;
		PushConstantsSort pushConstants2New;
		PushConstantsSort pushConstants3New;
		PushConstantsSort pushConstants4New;

		PushConstantsSort pushConstants1Total;
		PushConstantsSort pushConstants2Total;
		PushConstantsSort pushConstants3Total;
		PushConstantsSort pushConstants4Total;

		RenderTargetBuffer<ScoringMetrics>* scoringMetrics;
		RenderTargetBuffer<VplLimits>* vplLimits;

		DescriptorManager* scoringDescriptorsMain;
		void createScoringDescriptorsMain();
		PipelineFilter* scoringMain;

		DescriptorManager* scoringDescriptorsNew;
		void createScoringDescriptorsNew();
		PipelineFilter* scoringNew;

		DescriptorManager* scoringVisualizationDescriptors;
		void createScoringVisualizationDescriptors();
		PipelineFilter* scoringVisualization;

		DescriptorManager* limitDescriptors;
		void createLimitDescriptors();
		PipelineFilter* limitCalculation;


		DescriptorManager* replacmentVisualizationDescriptors;
		void createreplacmentVisualizationDescriptors();
		PipelineFilter* replacmentVisualization;
		PipelineFilter* setReplacmentStatus;
		RenderTargetBuffer<uint32_t>* replacmentStatus;

		PiplineRaytraced* vplGenerationEvolutionaryReplacment;

		PiplineRaytraced* vplGenerationSeperate;
		PipelineFilter* vplSeperateReplacment;
		DescriptorManager* vplGenerationSeperateDescriptors;
		DescriptorManager* vplSeperateReplacmentDescriptors;

		void createVPLGenerationSeperateDescriptors();
		void createVPLSeperateReplacmentDescriptors();

		RenderTargetBuffer<float>* pdfNearestMain;
		RenderTargetBuffer<float>* pdfNearestNew;

		RenderTargetBuffer<PixelIndex>* mutationPixelInedx;



		std::vector<RenderTarget*> allTargets;
		std::vector<RenderTarget*> rayTracingTargets;


		VkSampler targetSampler{};

		UniformBufferObject uniforms;

		//using int here instead of bool for alighnment reasons
		int isFirstFrame = 1;

		std::vector<HostBuffer<UniformBufferObject>*> uniformBuffer_c;

		std::vector<HostBuffer<BidirectionalUniforms>*> bidirectionalUniformsBuffer;

		VkPhysicalDeviceRayTracingPipelinePropertiesKHR m_rtProperties{
		VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_PROPERTIES_KHR };
		VkPhysicalDeviceAccelerationStructurePropertiesKHR m_asProperties{
			VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR };


		vecs::Ref<VulkanState> m_vkState{};
		vecs::Handle m_vulkanStateHandle{};

		vecs::Ref<vvh::VRTSettings> m_renderSettings{};
		vecs::Handle m_renderSettingsHandle{};

		std::mt19937 gen;
		std::uniform_int_distribution<uint32_t> dist;
	};
};
