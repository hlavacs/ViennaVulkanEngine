import IR_Defines;
import Defines;

[[vk::binding(0, 0)]]
RWStructuredBuffer<VPLReconnectionInfo> vplCacheMain;

[[vk::binding(1, 0)]]
StructuredBuffer<VPLShading> vplRadianceCacheMain;

[[vk::binding(2, 0)]]
RWStructuredBuffer<VPLReconnectionInfo> vplCacheNew;

[[vk::binding(3, 0)]]
StructuredBuffer<VPLShading> vplRadianceCacheNew;


[[vk::binding(4, 0)]] StructuredBuffer<uint> sortedIndices;

[[vk::binding(5, 0)]]
cbuffer UniformBufferBidirectional
{
    uint vplCacheSize;
    uint vplCacheSizeNew;
    uint vplCacheSizeTotal;
    float3 AABBMin;
    float3 AABBMax;
};

[[vk::binding(6, 0)]] RWStructuredBuffer<float> nearestPDFsNew;

// --- kNN Constants ---
// Maximum K allowed so we can allocate a fixed-size array in registers.
// Dynamic array sizes in HLSL spill to slow local memory.
static const uint MAX_K = 16;
// How many elements to check left and right in the Morton array.
// Higher = more accurate but slower. 64-128 is a common sweet spot.
static const uint SEARCH_WINDOW = 64;

// Helper function to insert a new distance into our sorted top-K array
void InsertDistance(inout float minDistSq[MAX_K], uint k, float distSq) {
    // Early out if it's further than our current k-th nearest
    if (distSq >= minDistSq[k - 1]) return;

    int insertPos = k - 1;

    // Shift elements down to make room (written to safely unroll on GPU)
    for (int j = MAX_K - 1; j > 0; --j) {
        if (j <= insertPos && distSq < minDistSq[j - 1]) {
            minDistSq[j] = minDistSq[j - 1];
            insertPos = j - 1;
        }
    }
    minDistSq[insertPos] = distSq;
}

VPLReconnectionInfo loadVPL(uint vplIndex) {
    VPLReconnectionInfo vpl;
    if (vplIndex < vplCacheSize) {
        vpl = vplCacheMain[vplIndex];
    } else {
        vpl = vplCacheNew[vplIndex - vplCacheSize];
    }
    return vpl;
}

VPLShading loadVPLShading(uint vplIndex) {
    VPLShading vplShading;
    if (vplIndex < vplCacheSize) {
        vplShading = vplRadianceCacheMain[vplIndex];
    } else {
        vplShading = vplRadianceCacheNew[vplIndex - vplCacheSize];
    }
    return vplShading;
}


[shader("compute")]
[numthreads(256, 1, 1)]
void main(uint3 threadId: SV_DispatchThreadID) {
    uint launchID = threadId.x;

    uint vplIndex = sortedIndices[launchID];

    if (vplIndex >= vplCacheSize) {
        VPLReconnectionInfo vpl = loadVPL(vplIndex);
        VPLShading vplRadiance = loadVPLShading(vplIndex);

        // Calculate k based on total VPL count
        uint k = (uint)max(1.0f, sqrt((float)vplCacheSizeTotal) / 32.0f);

        // Clamp k to prevent out-of-bounds indexing in our local array
        k = clamp(k, 1, MAX_K);

        // Initialize local distances to "infinity"
        float minDistSq[MAX_K];
        for (uint j = 0; j < MAX_K; ++j) {
            minDistSq[j] = INFINITE;
        }

        // --- Windowed kNN Search ---
        for (uint i = 1; i <= SEARCH_WINDOW; ++i) {
            // Search Left
            if (launchID >= i) {
                uint leftVplIndex = sortedIndices[launchID - i];
                VPLReconnectionInfo vplLeft = loadVPL(leftVplIndex);
                float3 diff = vplLeft.position - vpl.position;
                float distSq = dot(diff, diff);
                InsertDistance(minDistSq, k, distSq);
            }

            // Search Right
            if (launchID + i < vplCacheSizeTotal) {
                uint rightVplIndex = sortedIndices[launchID + i];
                VPLReconnectionInfo vplRight = loadVPL(rightVplIndex);
                float3 diff = vplRight.position - vpl.position;
                float distSq = dot(diff, diff);
                InsertDistance(minDistSq, k, distSq);
            }
        }

        // --- PDF Calculation ---
        // Extract the distance squared to the k-th nearest neighbor
        /*
        float rk_sq = minDistSq[k - 1];

        // Prevent division by zero if VPLs are exactly overlapping
        rk_sq = max(rk_sq, 1e-8f);

        // Formula: p(y) = k / (I * Area) = k / (I * pi * r_k^2)
        float pdf = (float)k / ((float)vplCacheSize * M_PI * rk_sq);

        */

        float avgDistSq = 0.0f;

        for (uint i = 0; i < k; ++i)
            avgDistSq += minDistSq[i];

        avgDistSq /= k;

        float pdf = (float)k / ((float)vplCacheSizeTotal * M_PI * avgDistSq);

        // pdf only using nearest
        float r0_sq = minDistSq[k - 1];
        r0_sq = max(r0_sq, 1e-8f);
        float pdfNearest = 1.0 / ((float)vplCacheSizeTotal * M_PI * r0_sq);

        vplCacheNew[vplIndex - vplCacheSize].weightedRadiance = vplRadiance.radiance / pdf;

        nearestPDFsNew[vplIndex - vplCacheSize] = pdfNearest;
    }
}