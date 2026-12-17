import ColorSpace;

[[vk::binding(0, 0)]]
cbuffer UniformBufferObject
{
    float4x4 view;
    float4x4 viewInv;
    float4x4 proj;
    float4x4 projInv;

    float4x4 prevView;
    float4x4 prevProj;

    uint seed;
    uint lightCount;
    uint x_dimensions;
    uint y_dimensions;

    uint isFirstFrame;
    uint illuminationDomain;
    uint maxAccumulatedFrames;
    uint directSampleCount;

    uint indirectSampleCountForward;
    uint indirectSampleCountBidirectional;
    uint candidateSamplesRestirDi;
    uint spatialSamplesRestirDI;

    uint spatialRadiusRestirDI;
    uint candidateSamplesRestirGI;
    uint spatialSamplesRestirGI;
    uint spatialRadiusRestirGI;

    uint candidateSamplesRestirLVC;
    uint spatialSamplesRestirLVC;
    uint spatialRadiusRestirLVC;
    uint useVisibilityCandidate;

    uint useVisibilityTemporal;
    uint useUnbiased;
    uint useVisibilityUnbiased;
    uint useTemporalReuse;

    uint useSpatialReuse;
    uint replacmentMethode;
    uint replacmentMethodeView;
};

[[vk::binding(1, 0)]]
RWTexture2D<float4> inLighting;

[[vk::binding(2, 0)]]
RWTexture2D<float4> inAlbedoAlpha;

[[vk::binding(3, 0)]]
RWTexture2D<float4> inReprojectedLighting;

[[vk::binding(4, 0)]]
RWTexture2D<float4> outPrevLighting;

[[vk::binding(5, 0)]]
RWTexture2D<float4> inReprojectionError;

[[vk::binding(6, 0)]]
RWTexture2D<float4> outCombined;

[[vk::binding(7, 0)]]
RWTexture2D<float4> outAccumulatedLight;

[[vk::binding(8, 0)]]
RWTexture2D<uint> inoutAccumulatedFrameCount;

[shader("compute")]
[numthreads(16, 16, 1)]
void main(uint3 threadId: SV_DispatchThreadID) {
    int2 launchID = threadId.xy;

    float3 albedo = inAlbedoAlpha[launchID].xyz;
    float3 lighting = inLighting[launchID].xyz;
    float3 lightingPrev = inReprojectedLighting[launchID].xyz;

    float reprojectionError = inReprojectionError[launchID].x;
    float maxReprojectionError = 0.5;

    uint accumulatedFrameCount = inoutAccumulatedFrameCount[launchID];

    if (reprojectionError / maxReprojectionError >= 1.0) {
        accumulatedFrameCount = 0;
    }

    accumulatedFrameCount += 1;

    accumulatedFrameCount = min(accumulatedFrameCount, maxAccumulatedFrames);

    float accumulationFactor = 1.0 / float(accumulatedFrameCount);

    lighting = clamp(lighting, 0.0, 1000.0);

    float3 lightingAccumulated = lightingPrev * (1.0 - accumulationFactor) + lighting * accumulationFactor;

    lightingAccumulated = max(min(lightingAccumulated, 100.0), 0.0);

    outAccumulatedLight[launchID] = float4(lightingAccumulated, 1.0);
    outCombined[launchID] = float4(LinearToSRGB(lightingAccumulated), 1.0);

    inoutAccumulatedFrameCount[launchID] = accumulatedFrameCount;

    //outCombined[launchID] = float4(albedo.z, albedo.z, albedo.z, 1.0);

    //outCombined[launchID] = float4(LinearToSRGB(lighting), 1.0);
}