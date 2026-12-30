import IR_Defines;
import Defines;

[[vk::binding(0, 0)]]
StructuredBuffer<uint> indicesMain;

[[vk::binding(1, 0)]]
StructuredBuffer<uint> indicesNew;

[[vk::binding(2, 0)]]
RWStructuredBuffer<VPLShading> vplCacheShadingMain;

[[vk::binding(3, 0)]]
RWStructuredBuffer<VPLReconnectionInfo> vplCacheMain;

[[vk::binding(4, 0)]]
RWStructuredBuffer<VPLShading> vplCacheShadingNew;

[[vk::binding(5, 0)]]
RWStructuredBuffer<VPLReconnectionInfo> vplCacheNew;

[[vk::binding(6, 0)]]
StructuredBuffer<VPLLimits> limits;

[[vk::binding(7, 0)]]
cbuffer UniformBufferBidirectional
{
    uint vplCacheSize;
    uint vplCacheSizeNew;
    uint vplCacheSizeTotal;
    float3 AABBMin;
    float3 AABBMax;
};

[shader("compute")]
[numthreads(256, 1, 1)]
void main(uint3 threadId: SV_DispatchThreadID) {
    int2 launchID = threadId.xy;

    uint vplIndexMapped = indicesMain[launchID.x];
    bool replacedVPL = false;

    if (launchID.x <= limits[0].replacmentLimit) {
        //starting in the back of the new VPL score cache counting backwards (first vpl to be replaced is at index 0)
        int vplReplacmentIndex = int(vplCacheSizeNew - 1) - int(launchID.x);

        if (vplReplacmentIndex >= 0) {
            uint vplReplacmentIndexMapped = indicesNew[vplReplacmentIndex];

            // vplCacheMain[vplIndexMapped] = vplCacheNew[vplReplacmentIndexMapped];
            // vplCacheShadingMain[vplIndexMapped] = vplCacheShadingNew[vplReplacmentIndexMapped];
            // replacedVPL = true;
            
            if (length(vplCacheShadingNew[vplReplacmentIndexMapped].radiance) > 0.0) {
                vplCacheMain[vplIndexMapped] = vplCacheNew[vplReplacmentIndexMapped];
                vplCacheShadingMain[vplIndexMapped] = vplCacheShadingNew[vplReplacmentIndexMapped];
                replacedVPL = true;
            }
            
        }
    }

    if (!replacedVPL) {
        vplCacheMain[vplIndexMapped].age++;
    }
}
