import IR_Defines;
import IR_Reservoir;

[[vk::binding(0, 0)]]
RWStructuredBuffer<uint> indices;

[[vk::binding(1, 0)]]
RWStructuredBuffer<VPLLimits> limits;

[[vk::binding(2, 0)]]
RWStructuredBuffer<uint> inReplacmentStatus;

[[vk::binding(3, 0)]]
RWStructuredBuffer<ReservoirVPL> inReservoir;

[[vk::binding(4, 0)]]
RWTexture2D<float4> outImage;

[[vk::binding(5, 0)]]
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

[shader("compute")]
[numthreads(16, 16, 1)]
void main(uint3 threadId: SV_DispatchThreadID) {
    int2 launchID = threadId.xy;

    uint2 launchSize = uint2(x_dimensions, y_dimensions);

    ReservoirVPL reservoir = readReservoirVPL(launchID, launchSize, inReservoir);

    uint replacmentStatus = inReplacmentStatus[reservoir.vplIndex];

    if (replacmentStatus == 1) {
        outImage[launchID] = float4(0.0, 0.0, 50.0, 1.0);
    }
    if (replacmentStatus == 2) {
        outImage[launchID] = float4(50.0, 0.0, 0.0, 1.0);
    }

}