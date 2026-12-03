import Defines;
import Materials;
import Lightsource;
import Random;
import Frame;
import BSDF;
import ColorSpace;
import Surface;
import raytracing;
import ReservoirGI;
import RestirGI;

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
RWStructuredBuffer<ReservoirGI> inReservoir;

[[vk::binding(8, 2)]]
RWStructuredBuffer<ReservoirGI> outReservoir;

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
    const uint SPATIAL_SAMPLES = spatialSamplesRestirGI;
    const uint SAMPLE_RADIUS = spatialRadiusRestirGI;

    if (isSkyPixel(position)) {
        ReservoirGI reservoir = createEmptyReservoirGI();
        storeReservoirGI(reservoir, launchID, launchSize, outReservoir);
        outImage[launchID] = float4(0.0);
    } else {
        uint linear = (uint)launchID.x + (uint)launchID.y * (uint)launchSize.x;
        uint pixelSeed = Hash(linear ^ (seed * 0x9E3779B9u));

        Sampler sampler = Sampler(pixelSeed);

        MaterialRecord material;
        IntersectionRecord its;

        getInitialSurfaceData(launchID, launchSize, its, material);

        ReservoirGI reservoir = readReservoirGI(launchID, launchSize, inReservoir);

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
                    ReservoirGI reservoirSpatial = readReservoirGI(readID, launchSize, inReservoir);

                    float jacobian = getJacobian(inPosition[launchID].xyz, inPosition[readID].xyz, reservoirSpatial.position, reservoirSpatial.normal);
                    if (!validateJacobian(jacobian))
                    {
                        continue;
                    }

                    reservoirSpatial.W_sum *= jacobian;
                    reservoirSpatial.lightWeight *= jacobian;

                    reservoirSpatial.M = min(MAX_SPATIAL_INFLUENCE * max(initialM,1), reservoirSpatial.M);

                    if (reservoirSpatial.M > 0) {
                        CombineReservoirsGI(reservoir, reservoirSpatial, its, material, sampler);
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
                        ReservoirGI reservoirSpatial = readReservoirGI(readID, launchSize, inReservoir);

                        float jacobian = getJacobian(inPosition[launchID].xyz, inPosition[readID].xyz, reservoirSpatial.position, reservoirSpatial.normal);
                        if (!validateJacobian(jacobian))
                        {
                            continue;
                        }

                        reservoirSpatial.M = min(MAX_SPATIAL_INFLUENCE * max(initialM, 1), reservoirSpatial.M);

                        MaterialRecord materialSpatial;
                        IntersectionRecord itsSpatial;

                        getInitialSurfaceData(readID, launchSize, itsSpatial, materialSpatial);

                        if (reservoirSpatial.M > 0) {
                            if (IsSampleSupportedAtGI(reservoir, itsSpatial, materialSpatial, (bool)useVisibilityUnbiased)) {
                                Z += float(reservoirSpatial.M);
                            }
                        }

                        // the combine function contains 2 calls to the sampler, the same calls need to be done here to guarantee same order
                        // sampler.UniformFloat();
                        // sampler.UniformFloat();
                    }
                }

                // test reservoir at the current pixel
                if (IsSampleSupportedAtGI(reservoir, its, material, (bool)useVisibilityUnbiased)) {
                    Z += float(initialM);
                }

                // Calculate the unbiased reservoir weight.
                float pHat = getUnoccludedRadianceFromReservoir(reservoir, its, material);
                if (!IsFinitePositive(pHat) || Z <= 0.0) {
                    reservoir.lightWeight = 0.0;
                }
                else {
                    reservoir.lightWeight = (reservoir.W_sum / Z) / pHat;
                }
            }
        }
        float3 output = float3(0.0);

        if (IsReservoirValidGI(reservoir))
        {
            float3 radiance = getOccludedRadianceFromReservoir(reservoir, its, material);
            output = radiance * reservoir.lightWeight;
        } else {
            reservoir.lightWeight = 0.0;
        }

        storeReservoirGI(reservoir, launchID, launchSize, outReservoir);
        outImage[launchID] += float4(output, 1.0);
    }
}