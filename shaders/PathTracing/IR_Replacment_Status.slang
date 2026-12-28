import IR_Defines;

[[vk::binding(0, 0)]]
RWStructuredBuffer<uint> indices;

[[vk::binding(1, 0)]]
RWStructuredBuffer<VPLLimits> limits;

[[vk::binding(2, 0)]]
RWStructuredBuffer<uint> inReplacmentStatus;

[shader("compute")]
[numthreads(256, 1, 1)]
void main(uint3 threadId: SV_DispatchThreadID) {
    int2 launchID = threadId.xy;

    uint replacmentStatus = 0;

    if (launchID.x <= limits[0].replacmentLimit) {
        replacmentStatus = 1;
    }
    if (launchID.x >= limits[0].reproductionLimit) {
        replacmentStatus = 2;
    }
    inReplacmentStatus[indices[launchID.x]] = replacmentStatus;
}