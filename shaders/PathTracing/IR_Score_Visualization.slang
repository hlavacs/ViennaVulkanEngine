import IR_Defines;
import IR_Scoring;
import IR_Reservoir;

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
RWStructuredBuffer<ScoreingMetrics> inMetrics;

[[vk::binding(2, 0)]]
RWStructuredBuffer<ReservoirVPL> inReservoir;

[[vk::binding(3, 0)]]
RWTexture2D<float4> outImage;

[[vk::binding(4, 0)]]
StructuredBuffer<VPLShading> vplRadianceCache;

[[vk::binding(5, 0)]] RWStructuredBuffer<float> nearestPDFs;

[shader("compute")]
[numthreads(16, 16, 1)]
void main(uint3 threadId: SV_DispatchThreadID) {
    int2 launchID = threadId.xy;

    uint2 launchSize = uint2(x_dimensions, y_dimensions);

    ReservoirVPL reservoir = readReservoirVPL(launchID, launchSize, inReservoir);
    float intensitsy = max(length(vplRadianceCache[reservoir.vplIndex].radiance) / nearestPDFs[reservoir.vplIndex], 0.0);

    float score = 0.0;

    if (replacmentMethode == 0) {
        score = 0.000001 * intensitsy;
    }
    if (replacmentMethode == 1) {
        score = 0.001 *float(inMetrics[reservoir.vplIndex].pixelUsage);
    }
    if (replacmentMethode == 2) {
        score = 0.0001 * inMetrics[reservoir.vplIndex].maxRadiance;
    }

    outImage[launchID] = float4(score, score, score, 1.0);

}