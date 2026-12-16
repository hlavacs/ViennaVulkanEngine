import Defines;
import Materials;
import Lightsource;
import Random;
import Frame;
import BSDF;
import ColorSpace;
import Surface;
import raytracing;
import IR_Reservoir;
import IR_Restir;
import IR_Defines;
import IR_Bindings;
import IR_VPL_Evaluation;

[[vk::binding(0, 2)]]
RWTexture2D<float4> inAlbedoAlpha;

[[vk::binding(1, 2)]]
RWTexture2D<float4> inNormal;

[[vk::binding(2, 2)]]
RWTexture2D<float4> inTrueNormal;

[[vk::binding(3, 2)]]
RWTexture2D<float4> inSpec;

[[vk::binding(4, 2)]]
RWTexture2D<float4> inPosition;

[[vk::binding(5, 2)]]
RWTexture2D<float4> inShadingNormal;

[[vk::binding(6, 2)]]
RWTexture2D<float4> inReprojectionError;

[[vk::binding(7, 2)]]
RWStructuredBuffer<ReservoirVPL> inReservoir;

[[vk::binding(8, 2)]]
RWStructuredBuffer<ReservoirVPL> outReservoir;

void getInitialSurfaceData(in int2 launchID, in int2 launchSize, inout IntersectionRecord its, inout MaterialRecord material) {
    RayDesc cameraRay = getInitialRay(launchID, launchSize);

    its.position = inPosition[int2(launchID)].xyz;
    its.normal = inNormal[int2(launchID)].xyz;
    its.frame = Frame(its.normal);
    its.direction = cameraRay.Direction;
    its.trueNormal = inTrueNormal[int2(launchID)].xyz;

    material.albedo = inAlbedoAlpha[launchID].xyz;
    material.alpha = inAlbedoAlpha[launchID].w;
    // Incorrect but not needed
    material.normal = float3(0.0, 0.0, 1.0);
    material.roughness = inSpec[launchID].x;
    material.metalness = inSpec[launchID].y;
    material.ior = inSpec[launchID].z;

    float3 shadingNormal = inShadingNormal[int2(launchID)].xyz;

    if (dot(its.trueNormal, its.direction) > 0.0) {
        its.trueNormal *= -1.0;
    }

    material.shadingFrame = Frame(shadingNormal);
}

// Ray generation shader - entry point for each pixel
[shader("raygeneration")]
void rgenMain()
{
    // Output: writes the final color to outImage.

    // Get the current pixel coordinates and image dimensions
    int2 launchID = (int2)DispatchRaysIndex().xy;        // Current pixel (x,y)
    int2 launchSize = (int2)DispatchRaysDimensions().xy; // Image size (width,height)

    float3 position = inPosition[int2(launchID)].xyz;

    const uint CANDIDATE_COUNT = candidateSamplesRestirIR;
    const uint MAX_TEMPORAL_INFLUENCE = 20;

    if (isSkyPixel(position)) {
        ReservoirVPL reservoir = createEmptyReservoirVPL();
        storeReservoirVPL(reservoir, launchID, launchSize, outReservoir);
    } else {
        uint linear = (uint)launchID.x + (uint)launchID.y * (uint)launchSize.x;
        uint pixelSeed = Hash(linear ^ (seed * 0x9E3779B9u));

        Sampler sampler = Sampler(pixelSeed);

        float lightPdf = 1.0 / float(lightCount);
        float p_hat = 0;

        MaterialRecord material;
        IntersectionRecord its;

        getInitialSurfaceData(launchID, launchSize, its, material);

        ReservoirVPL reservoir = createEmptyReservoirVPL();
        VPLReconnectionInfo vpl;

        for (uint i = 0; i < CANDIDATE_COUNT; i++)
        {
            uint vplIndex = sampler.UniformUIntFast(0, vplCacheSize - 1);
            VPLReconnectionInfo vplCandidate = vplCache[vplIndex];

            p_hat = length(getUnoccludedContributionFromVPL(its, material, vplCandidate));

            float w = p_hat;

            if (UpdateReservoirVPL(reservoir, vplIndex, w, 1, sampler)) {
                vpl = vplCandidate;
            }
        }

        // ser lightweight of DI reservoir using visibility
        if (IsReservoirValidVPL(reservoir))
        {
            if ((!(bool)useUnbiased && (bool)useVisibilityCandidate) || ((bool)useUnbiased && (bool)useVisibilityUnbiased)) {
                // Update weight with new radiance with visibility term!
                float p_hat = length(getOccludedContributionFromVPL(its, material, vpl));
                reservoir.lightWeight = p_hat > 0.0 ? (1.0 / max(p_hat, 0.001)) * reservoir.W_sum / reservoir.M : 0.0;
            } else {
                float p_hat = length(getUnoccludedContributionFromVPL(its, material, vpl));
                reservoir.lightWeight = p_hat > 0.0 ? (1.0 / max(p_hat, 0.001)) * reservoir.W_sum / reservoir.M : 0.0;
            }
        } else {
            reservoir.lightWeight = 0.0;
        }

        if (inReprojectionError[launchID].x < 0.5 && (bool)useTemporalReuse) {
            ReservoirVPL temporalReservoir = readReservoirVPL(launchID, launchSize, inReservoir);

            if (!IsReservoirValidVPL(temporalReservoir)) {
                temporalReservoir.lightWeight = 0;
            }

            // if temporal light vertex has age 0 it was newly generated invalidating the temporal history
            VPLReconnectionInfo vplTemporal = vplCache[temporalReservoir.vplIndex];

            if (vplTemporal.age != 0 && temporalReservoir.M > 0) {
                // restrict influence from past samples.
                temporalReservoir.M = min(MAX_TEMPORAL_INFLUENCE * reservoir.M, temporalReservoir.M);
                reservoir = CombineReservoirsVPL(reservoir, temporalReservoir, vpl, vplTemporal, its, material, sampler, vpl);
            } else {
                // find  best matching valid history from  the neighbours
                float bestDistance = 1000.0;
                ReservoirVPL bestMatchReservoir;
                VPLReconnectionInfo bestVPL;
                bool foundValidReservoir = false;

                for (int x = -1; x <= 1; x++) {
                    for (int y = -1; y <= 1; y++) {
                        int2 offset = int2(x, y);
                        uint2 readID = launchID + offset;

                        float3 positionNeighbour = inPosition[int2(readID)].xyz;
                        float distance = length(positionNeighbour - position);

                        if (distance < bestDistance) {
                            ReservoirVPL neighbourReservoirVPL = readReservoirVPL(readID, launchSize, inReservoir);
                            // if temporal light vertex has age 0 it was newly generated invalidating the temporal history
                            VPLReconnectionInfo vplNeighbour = vplCache[neighbourReservoirVPL.vplIndex];

                            if (vplNeighbour.age != 0) {
                                bestMatchReservoir = neighbourReservoirVPL;
                                bestVPL = vplNeighbour;
                                bestMatchReservoir.M = min(MAX_TEMPORAL_INFLUENCE * reservoir.M, bestMatchReservoir.M);
                                bestDistance = distance;
                                foundValidReservoir = true;
                            }
                        }
                    }
                }

                if (foundValidReservoir) {
                    reservoir = CombineReservoirsVPL(reservoir, bestMatchReservoir, vpl, bestVPL, its, material, sampler, vpl);
                }
            }

            if ((!(bool)useUnbiased && (bool)useVisibilityTemporal) || ((bool)useUnbiased && (bool)useVisibilityUnbiased)) {
                float p_hat = length(getOccludedContributionFromVPL(its, material, vpl));
                reservoir.lightWeight = p_hat > 0.0 ? (1.0 / max(p_hat, 0.001)) * reservoir.W_sum / reservoir.M : 0.0;
            }
        }

        storeReservoirVPL(reservoir, launchID, launchSize, outReservoir);
    }
}
