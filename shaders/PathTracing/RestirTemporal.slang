import Defines;
import Materials;
import Lightsource;
import Random;
import Frame;
import BSDF;
import ColorSpace;
import Surface;
import raytracing;
import Reservoir;
import RestirDI;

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
RWStructuredBuffer<Reservoir> inReservoir;

[[vk::binding(8, 2)]]
RWStructuredBuffer<Reservoir> outReservoir;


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

    const uint CANDIDATE_COUNT = candidateSamplesRestirDi;
    const uint MAX_TEMPORAL_INFLUENCE = 20;

    if (isSkyPixel(position)) {
        Reservoir reservoir = createEmptyReservoir();
        storeReservoir(reservoir, launchID, launchSize, outReservoir);
    } else {
        uint linear = (uint)launchID.x + (uint)launchID.y * (uint)launchSize.x;
        uint pixelSeed = Hash(linear ^ (seed * 0x9E3779B9u));

        Sampler sampler = Sampler(pixelSeed);

        float lightPdf = 1.0 / float(lightCount);
        float p_hat = 0;

        MaterialRecord material;
        IntersectionRecord its;

        getInitialSurfaceData(launchID, launchSize, its, material);

        Reservoir reservoir = createEmptyReservoir();

        // initial selection of 1 light of M
        for (uint i = 0; i < CANDIDATE_COUNT; i++)
        {
            uint lightIndex = sampler.UniformUIntFast(0, lightCount - 1);

            float4 samplePosition = float4(0.0);

            p_hat = sampleUnoccludedLightRadiance(lightIndex, its, material, sampler, samplePosition);

            float w = p_hat / lightPdf;

            UpdateReservoir(reservoir, lightIndex, samplePosition, w, 1, sampler);
        }

        // ser lightweight of DI reservoir using visibility
        if (IsReservoirValid(reservoir))
        {
            if ((!(bool)useUnbiased && (bool)useVisibilityCandidate) || ((bool)useUnbiased && (bool)useVisibilityUnbiased)) {
                // Update weight with new radiance with visibility term!
                float p_hat = length(revaluateOccludedLightRadiance(reservoir, its, material));
                reservoir.lightWeight = p_hat > 0.0 ? (1.0 / max(p_hat, 0.001)) * reservoir.W_sum / reservoir.M : 0.0;
            } else {
                float p_hat = length(revaluateUnoccludedLightRadiance(reservoir, its, material));
                reservoir.lightWeight = p_hat > 0.0 ? (1.0 / max(p_hat, 0.001)) * reservoir.W_sum / reservoir.M : 0.0;
            }
        } else {
            reservoir.lightWeight = 0.0;
        }

        // reject history if reprojection error is too big
        // better system needed in the future
        if (inReprojectionError[launchID].x < 0.5 && (bool)useTemporalReuse) {
            Reservoir temporalReservoir = readReservoir(launchID, launchSize, inReservoir);

            if (temporalReservoir.M > 0) {
                // for  testing

                if (!IsReservoirValid(temporalReservoir)) {
                    temporalReservoir.lightWeight = 0;
                }

                //float p_hat = length(revaluateUnoccludedLightRadiance(temporalReservoir, its, material));
                //temporalReservoir.lightWeight = p_hat > 0.0 ? (1.0 / max(p_hat, 0.001)) * temporalReservoir.W_sum / temporalReservoir.M : 0.0;

                temporalReservoir.M = min(MAX_TEMPORAL_INFLUENCE * reservoir.M, temporalReservoir.M);

                reservoir = CombineReservoirs(reservoir, temporalReservoir, its, material, sampler);
              
                //likely I need to spatial neighbourr that generated the temporal reservoir for bias correction

                if ((!(bool)useUnbiased &&(bool)useVisibilityTemporal) || ((bool)useUnbiased && (bool)useVisibilityUnbiased)) {
                    float p_hat = length(revaluateOccludedLightRadiance(reservoir, its, material));
                    reservoir.lightWeight = p_hat > 0.0 ? (1.0 / max(p_hat, 0.001)) * reservoir.W_sum / reservoir.M : 0.0;
                }
                
                //float p_hat = length(revaluateUnoccludedLightRadiance(reservoir, its, material));
                //reservoir.lightWeight = (1.0 / max(p_hat, 0.001)) * (reservoir.W_sum / float(reservoir.M));
            }    
        }
 
        storeReservoir(reservoir, launchID, launchSize, outReservoir);
    }
}