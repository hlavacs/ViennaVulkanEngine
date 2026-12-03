import Random;
import raytracing;
import Lightsource;
import Surface;
import Materials;
import BSDF;
import ReservoirGI;
import Defines;

bool IsFinitePositive(float x)
{
    return x > 0.0 && !isnan(x) && !isinf(x);
}

bool IsReservoirValidGI(ReservoirGI reservoir) {
    return reservoir.M > 0 && reservoir.W_sum > 0 && !isinf(reservoir.W_sum) && !isnan(reservoir.W_sum) && !any(isinf(reservoir.radiance)) && !any(isnan(reservoir.radiance));
}

EmitterRecord getEmmitterRecordFromReservoir(ReservoirGI reservoir, IntersectionRecord its) {
    EmitterRecord record;

    float3 toLight = reservoir.position.xyz - its.position.xyz;

    // not needed
    record.intersection = reservoir.position.xyz;
    // needed for efficient visibility check!
    record.distance = length(toLight);

    record.direction = normalize(toLight);
    // this is inaccurate which is maybe why one needs the jacobian. It would be possible to do this with a brdf evaluation at the secundary intersection, but one would have to store too much.
    record.sampleEmission = reservoir.radiance;

    return record;
}

// Checks whether the selected sample has a non-zero target
// contribution AND is visible at the source pixel.
bool IsSampleSupportedAtGI(in ReservoirGI selected, in IntersectionRecord sourceIts, in MaterialRecord sourceMaterial, bool useVisibility)
{
    float3 contribution = 0.0;

    if (useVisibility) {
        contribution = getOccludedRadianceFromReservoir(selected, sourceIts, sourceMaterial);
    } else {
        contribution = getUnoccludedRadianceFromReservoir(selected, sourceIts, sourceMaterial);
    }

    float pHat = length(contribution);
    return IsFinitePositive(pHat);
}

void getPartialJacobian(const float3 RecieverPos, const float3 SamplePos, const float3 SampleNormal, out float DistanceToSurfaceSqr, out float CosineEmissionAngle)
{
    const float3 Vec = RecieverPos - SamplePos;

    DistanceToSurfaceSqr = dot(Vec, Vec);
    CosineEmissionAngle = saturate(dot(SampleNormal, Vec * rsqrt(DistanceToSurfaceSqr)));
}

float getJacobian(float3 recieverPos, float3 neighborReceiverPos, float3 neighborPosition, float3 neighborNormal)
{
    float OriginalDistanceSqr = 0.0;
    float OriginalCosine = 0.0;
    float NewDistanceSqr = 0.0;
    float NewCosine = 0.0;
    getPartialJacobian(recieverPos, neighborPosition, neighborNormal, NewDistanceSqr, NewCosine);
    getPartialJacobian(neighborReceiverPos, neighborPosition, neighborNormal, OriginalDistanceSqr, OriginalCosine);

    float jacobian = (NewCosine * OriginalDistanceSqr) / (OriginalCosine * NewDistanceSqr);

    if (isinf(jacobian) || isnan(jacobian))
        jacobian = 0.0;

    return jacobian;
}

bool validateJacobian(inout float jacobian)
{
    if (!IsFinitePositive(jacobian)) {
        return false;
    }
    
    if (jacobian > 10.0 || jacobian < 1.0 / 10.0) {
        return false;
    } 

    jacobian = clamp(jacobian, 1.0 / 3.0, 3.0);

    return true;
}

float getUnoccludedRadianceFromReservoir(in ReservoirGI reservoir, in IntersectionRecord its, in MaterialRecord material) {
    EmitterRecord record = getEmmitterRecordFromReservoir(reservoir, its);

    // maybe I need to devide by reservoir.M here
    return length(getUnoccludedLightContribution(its, material, record));
}

float3 getOccludedRadianceFromReservoir(in ReservoirGI reservoir, in IntersectionRecord its, in MaterialRecord material) {
    EmitterRecord record = getEmmitterRecordFromReservoir(reservoir, its);

    bool occluded = isSurfacePointOccluded(its, record);

    if (occluded) {
        return float3(0.0, 0.0, 0.0);
    }

    return getUnoccludedLightContribution(its, material, record);
}

void updateLightWeight(inout ReservoirGI reservoir, in IntersectionRecord its, in MaterialRecord material, bool useVisibility) {
    float p_hat = 0.0;
    if (useVisibility) {
        p_hat = length(getOccludedRadianceFromReservoir(reservoir, its, material));
    } else {
        p_hat = getUnoccludedRadianceFromReservoir(reservoir, its, material);
    }

    if (IsFinitePositive(p_hat)) {
        reservoir.lightWeight = reservoir.W_sum / (float(reservoir.M) * p_hat);
    } else {
        reservoir.lightWeight = 0.0;
    }
}

ReservoirGI createInitialReservoirGI(in IntersectionRecord its, in MaterialRecord materialRecord, inout Sampler sampler) {

    ReservoirGI reservoir = createEmptyReservoirGI();

    BSDFQueryRecord shaderRecord = constructBSDFRecord(its, materialRecord, false);

    float3 bsdf = samplePrincipled(shaderRecord, materialRecord, sampler);
    RayDesc indirectRay = getRayOffset(its, shaderRecord.woWorld);

    HitPayload payload;
    const uint rayFlags = 0;
    TraceRay(topLevelAS, rayFlags, 0xff, 0, 0, 0, indirectRay, payload);

    if (!payload.hit) {
        return reservoir;
    }

    IntersectionRecord its_secondary = getIntersectionInfo(payload, indirectRay);

    Material material_secondary = materials[its_secondary.materialIdx];
    MaterialRecord materialRecord_secondary = getMaterialProperties(material_secondary, textures, its_secondary.uv, its_secondary.frame);

    float3 directLight_secondary = directRaycast(its_secondary, materialRecord_secondary, sampler);

    reservoir.position = its_secondary.position;
    reservoir.normal = its_secondary.normal;
    reservoir.M = 1;

    if (any(isnan(directLight_secondary)) || any(isinf(directLight_secondary))) {
        directLight_secondary = float3(0.0);
    }

    reservoir.radiance = directLight_secondary;
    // why reservoir.W_sum = 1.0 / shaderRecord.pdf; and not bsdf * directLight_secondary?
    // later we combine this reservoir with a empty main reservoir.
    // during combination we do bsdfEval(lacking pdf) * radiance * wsum (including pdf) * M
    // this is identical to doing bsdf * directLight_secondary

    float pHat = getUnoccludedRadianceFromReservoir(reservoir, its, materialRecord);

    if (IsFinitePositive(pHat) && IsFinitePositive(shaderRecord.pdf)) {
        reservoir.W_sum = pHat / shaderRecord.pdf;
        reservoir.lightWeight = (1.0 / pHat) * reservoir.W_sum / reservoir.M;
    } else {
        reservoir.W_sum = 0.0;
        reservoir.lightWeight = 0.0; 
    }


    return reservoir;
}

bool CombineReservoirsGI(inout ReservoirGI reservoir, in ReservoirGI reservoirNew, in IntersectionRecord its, in MaterialRecord material, inout Sampler sampler)
{

    float pHatNew = getUnoccludedRadianceFromReservoir(reservoirNew, its, material);
    float w = pHatNew * reservoirNew.lightWeight * float(reservoirNew.M);

    if (!IsFinitePositive(w)) w = 0.0;

    reservoir.W_sum += w;
    reservoir.M += reservoirNew.M;

    bool selected = sampler.UniformFloat() < (w / reservoir.W_sum);

    if (selected)
    {
        reservoir.position = reservoirNew.position;
        reservoir.normal = reservoirNew.normal;
        reservoir.radiance = reservoirNew.radiance;
        reservoir.age = reservoirNew.age;
    }

    float pHat = getUnoccludedRadianceFromReservoir(reservoir, its, material);

    if(IsFinitePositive(pHat)) {
        reservoir.lightWeight = reservoir.W_sum / (float(reservoir.M) * pHat);
    } else {
        reservoir.lightWeight = 0.0;
    }

    return selected;
}
