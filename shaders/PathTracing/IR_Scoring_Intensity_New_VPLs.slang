import IR_Defines;
import IR_Scoring;

[[vk::binding(0, 0)]]
RWStructuredBuffer<uint> score;

[[vk::binding(1, 0)]]
RWStructuredBuffer<uint> indices;

[[vk::binding(2, 0)]]
StructuredBuffer<VPLShading> vplRadianceCache;

[[vk::binding(3, 0)]] RWStructuredBuffer<float> nearestPDFs;

[shader("compute")]
[numthreads(256, 1, 1)]
void main(uint3 threadId: SV_DispatchThreadID) {
    int2 launchID = threadId.xy;

    // reset indices and set the score equal to how many pixels use this vpl
    float intensitsy = max(length(vplRadianceCache[launchID.x].radiance) / nearestPDFs[launchID.x], 0.0);
    uint instensityInt = asuint(intensitsy);

    score[launchID.x] = instensityInt;
    indices[launchID.x] = launchID.x;
}