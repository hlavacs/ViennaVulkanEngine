import IR_Defines;
import IR_Scoring;

[[vk::binding(0, 0)]]
RWStructuredBuffer<uint> score;

[[vk::binding(1, 0)]]
RWStructuredBuffer<uint> indices;

[[vk::binding(2, 0)]]
cbuffer UniformBufferBidirectional
{
    uint vplCacheSize;
    float3 AABBMin;
    float3 AABBMax;
};

[[vk::binding(3, 0)]]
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

[[vk::binding(4, 0)]]
RWStructuredBuffer<VPLLimits> limits;

[[vk::binding(5, 0)]]
RWStructuredBuffer<ScoreingMetrics> inMetrics;

[[vk::binding(6, 0)]]
StructuredBuffer<VPLShading> vplRadianceCache;

[[vk::binding(7, 0)]] RWStructuredBuffer<float> nearestPDFs;

[shader("compute")]
[numthreads(256, 1, 1)]
void main(uint3 threadId: SV_DispatchThreadID) {
    int2 launchID = threadId.xy;

    // reset indices and set the score equal to how many pixels use this vpl

    float intensitsy = max(length(vplRadianceCache[launchID.x].radiance) / nearestPDFs[launchID.x], 0.0);
    uint instensityInt = asuint(intensitsy);

    /*
    if (inMetrics[launchID.x].inUse <= 0) {
        instensityInt = 0;
    }
        */

    if (replacmentMethode == 0) {
        score[launchID.x] = instensityInt;
    }
    if (replacmentMethode == 1) {
        score[launchID.x] = inMetrics[launchID.x].pixelUsage;
    }
    if (replacmentMethode == 2) {
        score[launchID.x] = asuint(inMetrics[launchID.x].maxRadiance);
    }
    if (replacmentMethode == 3) {
        score[launchID.x] = 0;
    }

    indices[launchID.x] = launchID.x;
    inMetrics[launchID.x].inUse -= 1;
    inMetrics[launchID.x].pixelUsage = 0;
    inMetrics[launchID.x].maxRadiance = 0.0;
    inMetrics[launchID.x].intensity = intensitsy;

    if (launchID.x == 0) {
        const float BASE_REPLACMENT_RATIO = 0.05;
        const float BASE_REPRODUCTION_RATIO = 0.02;

        limits[0].replacmentLimit = (uint)(((float)vplCacheSize) * BASE_REPLACMENT_RATIO);
        limits[0].reproductionLimit = vplCacheSize - (uint)(((float)vplCacheSize) * BASE_REPRODUCTION_RATIO);
    }

}