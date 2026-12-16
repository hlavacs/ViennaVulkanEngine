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
RWTexture2D<float4> inReprojectionError;

[[vk::binding(7, 2)]]
RWTexture2D<float4> inPositionPrevious;

[[vk::binding(8, 2)]]
RWStructuredBuffer<ReservoirGI> inReservoir;

[[vk::binding(9, 2)]]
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

// Ray generation shader - entry point for each pixel
[shader("raygeneration")]
void rgenMain()
{
    // Output: writes the final color to outImage.

    // Get the current pixel coordinates and image dimensions
    int2 launchID = (int2)DispatchRaysIndex().xy;        // Current pixel (x,y)
    int2 launchSize = (int2)DispatchRaysDimensions().xy; // Image size (width,height)
    
    float3 position = inPosition[int2(launchID)].xyz;

    const uint MAX_TEMPORAL_INFLUENCE = 20;
    const uint MAX_AGE = 25;

    if (isSkyPixel(position)) {
        ReservoirGI reservoir = createEmptyReservoirGI();
        storeReservoirGI(reservoir, launchID, launchSize, outReservoir);
    } else {
        uint linear = (uint)launchID.x + (uint)launchID.y * (uint)launchSize.x;
        uint pixelSeed = Hash(linear ^ (seed * 0x9E3779B9u));

        Sampler sampler = Sampler(pixelSeed);

        float lightPdf = 1.0 / float(lightCount);
        float p_hat = 0;

        MaterialRecord material;
        IntersectionRecord its;

        getInitialSurfaceData(launchID, launchSize, its, material);

        ReservoirGI reservoir = createInitialReservoirGI(its, material, sampler);

        // reject history if reprojection error is too big
        // better system needed in the future
        if (inReprojectionError[launchID].x < 0.5 && (bool)useTemporalReuse) {
            ReservoirGI temporalReservoir = readReservoirGI(launchID, launchSize, inReservoir);

            if (temporalReservoir.M > 0 && temporalReservoir.age < MAX_AGE) {
                // for  testing

                if (!IsReservoirValidGI(temporalReservoir)) {
                    temporalReservoir.lightWeight = 0;
                }
                float jacobian = getJacobian(inPosition[launchID].xyz, inPositionPrevious[launchID].xyz, temporalReservoir.position, temporalReservoir.normal);
                if (validateJacobian(jacobian)) {

                    temporalReservoir.W_sum *= jacobian;
                    temporalReservoir.lightWeight *= jacobian;

                    temporalReservoir.M = min(MAX_TEMPORAL_INFLUENCE, temporalReservoir.M);
                    temporalReservoir.age++;

                    // float targetPDF = length(getGroundTruthRadianceFromReservoir(temporalReservoirGI, its, material));
                    CombineReservoirsGI(reservoir, temporalReservoir, its, material, sampler);

                    if ((!(bool)useUnbiased && (bool)useVisibilityTemporal) || ((bool)useUnbiased && (bool)useVisibilityUnbiased)) {
                        updateLightWeight(reservoir, its, material, true);
                    }
                }
            }    
        }

        storeReservoirGI(reservoir, launchID, launchSize, outReservoir);
    }
}