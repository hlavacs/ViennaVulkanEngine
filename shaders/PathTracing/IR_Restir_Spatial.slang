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
import IR_Scoring;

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
RWTexture2D<float4> outImage;

[[vk::binding(7, 2)]]
RWStructuredBuffer<ReservoirVPL> inReservoir;

[[vk::binding(8, 2)]]
RWStructuredBuffer<ReservoirVPL> outReservoir;

[[vk::binding(9, 2)]]
RWStructuredBuffer<ScoreingMetrics> outScoringMetrics;

[[vk::binding(10, 2)]]
RWStructuredBuffer<uint2> mutationPixelIndices;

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

void clampReadID(inout int2 readID, in int2 launchSize) {
    if (readID.x < 0) {
        readID.x = 0;
    }
    if (readID.y < 0) {
        readID.y = 0;
    }
    if (readID.x > launchSize.x - 1) {
        readID.x = launchSize.x - 1;
    }
    if (readID.y > launchSize.y - 1) {
        readID.y = launchSize.y - 1;
    }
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

    const uint MAX_SPATIAL_INFLUENCE = 10;
    const uint SPATIAL_SAMPLES = spatialSamplesRestirIR;
    const uint SAMPLE_RADIUS = spatialRadiusRestirIR;

    if (isSkyPixel(position)) {
        ReservoirVPL reservoir = createEmptyReservoirVPL();
        storeReservoirVPL(reservoir, launchID, launchSize, outReservoir);
        outImage[launchID] = float4(0.0);
    } else {
        uint linear = (uint)launchID.x + (uint)launchID.y * (uint)launchSize.x;
        uint pixelSeed = Hash(linear ^ (seed * 0x9E3779B9u));

        Sampler sampler = Sampler(pixelSeed);

        MaterialRecord material;
        IntersectionRecord its;

        getInitialSurfaceData(launchID, launchSize, its, material);

        ReservoirVPL reservoir = readReservoirVPL(launchID, launchSize, inReservoir);
        VPLReconnectionInfo vpl = vplCache[reservoir.vplIndex];

        if ((bool)useSpatialReuse) {
            float3 normal = inTrueNormal[launchID].xyz;
            float3 position = inPosition[launchID].xyz;

            uint initialM = reservoir.M;

            uint neighbourSeed = sampler.UniformUIntFast(0, 10000000);
            Sampler samplerNeighbour1 = Sampler(neighbourSeed);
            Sampler samplerNeighbour2 = Sampler(neighbourSeed);

            for (uint i = 0; i < SPATIAL_SAMPLES; i++) {
                int radius = int(SAMPLE_RADIUS);
                int x = int(samplerNeighbour1.UniformUIntFast(0, 2 * SAMPLE_RADIUS)) - radius;
                int y = int(samplerNeighbour1.UniformUIntFast(0, 2 * SAMPLE_RADIUS)) - radius;

                int2 offset = int2(x, y);

                int2 readID = launchID + offset;
                clampReadID(readID, launchSize);

                float3 normalSpatial = inTrueNormal[readID].xyz;
                float3 positionSpatial = inPosition[readID].xyz;

                if (dot(normal, normalSpatial) >= 0.9 && length(positionSpatial - position) < 0.5) {
                    ReservoirVPL reservoirSpatial = readReservoirVPL(readID, launchSize, inReservoir);
                    // restrict influence from past samples.
                    // this may not be optimal, the real time raytracing engine handles this diffrently

                    // float p_hat = length(revaluateOccludedLightRadiance(reservoirSpatial, its, material));
                    // reservoirSpatial.lightWeight = p_hat > 0.0 ? (1.0 / max(p_hat, 0.001)) * reservoirSpatial.W_sum / reservoirSpatial.M : 0.0;

                    reservoirSpatial.M = min(MAX_SPATIAL_INFLUENCE * initialM, reservoirSpatial.M);

                    if (reservoirSpatial.M > 0) {
                        VPLReconnectionInfo vplSpatial = vplCache[reservoirSpatial.vplIndex];
                        reservoir = CombineReservoirsVPL(reservoir, reservoirSpatial, vpl, vplSpatial, its, material, sampler, vpl);
                    }
                }
            }

            // bias correction
            if ((bool)useUnbiased) {
                float Z = 0.0;
                // sampler.setSeed(seed);
                for (uint i = 0; i < SPATIAL_SAMPLES; i++) {
                    int radius = int(SAMPLE_RADIUS);
                    int x = int(samplerNeighbour2.UniformUIntFast(0, 2 * SAMPLE_RADIUS)) - radius;
                    int y = int(samplerNeighbour2.UniformUIntFast(0, 2 * SAMPLE_RADIUS)) - radius;

                    int2 offset = int2(x, y);

                    int2 readID = launchID + offset;
                    clampReadID(readID, launchSize);

                    float3 normalSpatial = inTrueNormal[readID].xyz;
                    float3 positionSpatial = inPosition[readID].xyz;

                    if (dot(normal, normalSpatial) >= 0.9 && length(positionSpatial - position) < 0.5) {
                        ReservoirVPL reservoirSpatial = readReservoirVPL(readID, launchSize, inReservoir);
                        reservoirSpatial.M = min(MAX_SPATIAL_INFLUENCE * initialM, reservoirSpatial.M);

                        MaterialRecord materialSpatial;
                        IntersectionRecord itsSpatial;

                        getInitialSurfaceData(readID, launchSize, itsSpatial, materialSpatial);

                        if (reservoirSpatial.M > 0) {
                            if (IsSampleSupportedAt(vpl, itsSpatial, materialSpatial, (bool)useVisibilityUnbiased)) {
                                Z += float(reservoirSpatial.M);
                            }
                        }

                        // the combine function contains 2 calls to the sampler, the same calls need to be done here to guarantee same order
                        // sampler.UniformFloat();
                        // sampler.UniformFloat();
                    }
                }

                // test reservoir at the current pixel
                if (IsSampleSupportedAt(vpl, its, material, (bool)useVisibilityUnbiased)) {
                    Z += float(initialM);
                }

                // Calculate the unbiased reservoir weight.
                float pHat = length(getUnoccludedContributionFromVPL(its, material, vpl));
                if (!IsFinitePositive(pHat) || Z <= 0.0) {
                    reservoir.lightWeight = 0.0;
                }
                else {
                    reservoir.lightWeight = (reservoir.W_sum / Z) / pHat;
                }
            }
        }
        float3 output = float3(0.0);

        if (IsReservoirValidVPL(reservoir))
        {
            float3 radiance = getOccludedContributionFromVPL(its, material, vpl);
            output = radiance * reservoir.lightWeight;

            /*
            if (vpl.age == 0) {
                output = float3(20.0, 0.0, 0.0);
            }
                */
             

            outScoringMetrics[reservoir.vplIndex].pixelUsage += 1;
            
            if (outScoringMetrics[reservoir.vplIndex].maxRadiance < length(output)) {
                //outScoringMetrics[reservoir.vplIndex].maxRadiance = length(output);

                outScoringMetrics[reservoir.vplIndex].maxRadiance = 1.0 / reservoir.lightWeight;
            }

            if (length(radiance) > 0.001) {
                mutationPixelIndices[reservoir.vplIndex] = uint2(launchID);
                if (outScoringMetrics[reservoir.vplIndex].inUse != 5) {
                    outScoringMetrics[reservoir.vplIndex].inUse = 5;
                }
            }
                
            //outScoringMetrics[reservoir.vplIndex].maxRadiance += 0.000001 * (1.0 / reservoir.lightWeight);
            

        } else {
            reservoir.lightWeight = 0.0;
        }

        storeReservoirVPL(reservoir, launchID, launchSize, outReservoir);
        outImage[launchID] += float4(output, 1.0);
    }
}

/*
// Ray generation shader - entry point for each pixel
[shader("raygeneration")]
void rgenMain()
{
    // Output: writes the final color to outImage.

    // Get the current pixel coordinates and image dimensions
    int2 launchID = (int2)DispatchRaysIndex().xy;        // Current pixel (x,y)
    int2 launchSize = (int2)DispatchRaysDimensions().xy; // Image size (width,height)

    float3 position = inPosition[int2(launchID)].xyz;

    const uint MAX_SPATIAL_INFLUENCE_GI = 10;
    const uint SPATIAL_SAMPLES_GI = 12;
    const uint SAMPLE_RADIUS_GI = 12;

    if (isSkyPixel(position)) {
        ReservoirVPL reservoirLVC = createEmptyReservoirVPL();
        storeReservoirVPL(reservoirLVC, launchID, launchSize, outReservoir);
    } else {
        uint linear = (uint)launchID.x + (uint)launchID.y * (uint)launchSize.x;
        uint pixelSeed = Hash(linear ^ (seed * 0x9E3779B9u));

        Sampler sampler = Sampler(pixelSeed);

        float lightPdf = 1.0 / float(lightCount);
        float p_hat = 0;

        MaterialRecord material;
        IntersectionRecord its;

        getInitialSurfaceData(launchID, launchSize, its, material);

        float3 normal = inNormal[launchID].xyz;
        float3 position = inPosition[launchID].xyz;

        float3 output = float3(0.0);

        //GI

        ReservoirVPL reservoirVPL = readReservoirVPL(launchID, launchSize, inReservoir);
        VPLReconnectionInfo vpl = vplCache[reservoirVPL.vplIndex];

        for (uint i = 0; i < SPATIAL_SAMPLES_GI; i++) {
            int x = sampler.UniformUIntFast(0, 2 * SAMPLE_RADIUS_GI) - SAMPLE_RADIUS_GI;
            int y = sampler.UniformUIntFast(0, 2 * SAMPLE_RADIUS_GI) - SAMPLE_RADIUS_GI;

            int2 offset = int2(x, y);

            int2 readID = launchID + offset;
            clampReadID(readID, launchSize);

            float3 normalSpatial = inNormal[readID].xyz;
            float3 positionSpatial = inPosition[readID].xyz;

            if (dot(normal, normalSpatial) >= 0.9 && length(positionSpatial - position) < 0.5) {
                ReservoirVPL reservoirSpatialVPL = readReservoirVPL(readID, launchSize, inReservoir);

                // restrict influence from past samples.
                reservoirSpatialVPL.M = min(MAX_SPATIAL_INFLUENCE_GI * reservoirVPL.M, reservoirSpatialVPL.M);

                if (IsReservoirValidVPL(reservoirSpatialVPL)) {
                    VPLReconnectionInfo vplSpatial = vplCache[reservoirSpatialVPL.vplIndex];
                    reservoirVPL = CombineReservoirsVPL(reservoirVPL, reservoirSpatialVPL, vpl, vplSpatial, its, material, sampler, vpl);
                }
            }
        }

        if (IsReservoirValidVPL(reservoirVPL))
        {
            float3 radiance = getOccludedContributionFromVPL(its, material, vpl);

            //
            if (length(radiance) > 0.001) {
                if (outPixelUsage[reservoirVPL.vplIndex] != 5) {
                    outPixelUsage[reservoirVPL.vplIndex] = 5;
                }
                // this needs to be solved better in the future
                mutationPixelIndices[reservoirVPL.vplIndex] = uint2(launchID);
            }

            output = (radiance * reservoirVPL.lightWeight);
        } else {
            reservoirVPL = createEmptyReservoirVPL();
        }

        storeReservoirVPL(reservoirVPL, launchID, launchSize, outReservoir);
        outImage[launchID] += float4(output, 1.0);
    }
}
*/
