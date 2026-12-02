import Random;
import raytracing;
import Lightsource;
import Surface;
import Materials;
import BSDF;
import Reservoir;

bool IsFinitePositive(float x)
{
    return x > 0.0 && !isnan(x) && !isinf(x);
}

// Checks whether the selected sample has a non-zero target
// contribution AND is visible at the source pixel.
bool IsSampleSupportedAt(in Reservoir selected,in IntersectionRecord sourceIts,in MaterialRecord sourceMaterial, bool useVisibility)
{
    float3 contribution = 0.0;

    if (useVisibility) {
        contribution = revaluateOccludedLightRadiance(selected, sourceIts, sourceMaterial);
    } else {
        contribution = revaluateUnoccludedLightRadiance(selected, sourceIts, sourceMaterial);
    }

    float pHat = length(contribution);
    return IsFinitePositive(pHat);
}

bool UpdateReservoir(inout Reservoir reservoir, uint light, float4 samplePosition, float w, uint count, inout Sampler sampler)
{
    if (!IsFinitePositive(w))
        w = 0.0;

    float newSum = reservoir.W_sum + w;

    // Always count the represented samples, even if their
    // contribution to this particular reservoir is zero.
    reservoir.M += count;

    bool selected = false;

    if (w > 0.0 && IsFinitePositive(newSum))
    {
        if (sampler.UniformFloat() < w / newSum)
        {
            reservoir.lightSelected = light;
            reservoir.samplepoint = samplePosition;
            selected = true;
        }
    }

    reservoir.W_sum = newSum;

    return selected;
}

bool IsReservoirValid(Reservoir reservoir) {
    return reservoir.M > 0 && reservoir.W_sum > 0;
}
/*
float unoccludedLightRadianceCenter(in uint lightIndex, in IntersectionRecord its, in MaterialRecord material, inout Sampler sampler) {
    LightSource light = lightBuffer[lightIndex];
    EmitterRecord record = sampleLightSourceCenter(light, its.position, sampler);
    return length(getUnoccludedLightContribution(its, material, record));
}

float unoccludedLightRadiance(in uint lightIndex, in IntersectionRecord its, in MaterialRecord material, inout Sampler sampler) {
    LightSource light = lightBuffer[lightIndex];
    EmitterRecord record = sampleLightSource(light, its.position, sampler);
    return length(getUnoccludedLightContribution(its, material, record));
}

float3 groundTruthLightRadiance(in uint lightIndex, in IntersectionRecord its, in MaterialRecord material, inout Sampler sampler) {
    LightSource light = lightBuffer[lightIndex];
    EmitterRecord record = sampleLightSource(light, its.position, sampler);

    bool occluded = isLightOccluded(its, record);

    if (occluded) {
        return 0.0;
    }

    return getUnoccludedLightContribution(its, material, record);
}

float occludedLightRadianceCenter(in uint lightIndex, in IntersectionRecord its, in MaterialRecord material, inout Sampler sampler) {
    LightSource light = lightBuffer[lightIndex];
    EmitterRecord record = sampleLightSourceCenter(light, its.position, sampler);

    bool occluded = isLightOccluded(its, record);

    if (occluded) {
        return 0.0;
    }

    return length(getUnoccludedLightContribution(its, material, record));
}

bool isLightOccludedCenter(in uint lightIndex, in IntersectionRecord its, inout Sampler sampler) {
    LightSource light = lightBuffer[lightIndex];
    EmitterRecord emitterRecord = sampleLightSourceCenter(light, its.position, sampler);
    bool occluded = isLightOccluded(its, emitterRecord);

    return  occluded;
}
    */

float sampleUnoccludedLightRadiance(in uint lightIndex, in IntersectionRecord its, in MaterialRecord material, inout Sampler sampler, out float4 samplePosition) {
    LightSource light = lightBuffer[lightIndex];
    EmitterRecord record = sampleLightSource(light, its.position, sampler);
    samplePosition = float4(record.intersection, 0.0);
    return length(getUnoccludedLightContribution(its, material, record));
    //return length(float3(5.0));
}

float revaluateUnoccludedLightRadiance(in Reservoir reservoir, in IntersectionRecord its, in MaterialRecord material) {
    LightSource light = lightBuffer[reservoir.lightSelected];
    EmitterRecord record = resampleLightSource(light, its.position, reservoir.samplepoint.xyz);

    float phat = length(getUnoccludedLightContribution(its, material, record));
    //return length(float3(5.0));
    
    if (!IsFinitePositive(phat)) {
        return 0.0;
    }

    return phat;   
}

float3 revaluateOccludedLightRadiance(in Reservoir reservoir, in IntersectionRecord its, in MaterialRecord material) {
    LightSource light = lightBuffer[reservoir.lightSelected];
    EmitterRecord record = resampleLightSource(light, its.position, reservoir.samplepoint.xyz);

    //occluded test seems to produce incorrect values (sometimes at random)
    
    bool occluded = isLightOccluded(its, record);

    if (occluded) {
        return 0.0;
    }
    float3 contribution = getUnoccludedLightContribution(its, material, record);
    //return float3(5.0);
    if (!IsFinitePositive(length(contribution))) {
        return float3(0.0);
    }

    return contribution;
    
}
/*
float3 resampleOccludedLightRadiance(in Reservoir reservoir, in IntersectionRecord its, in MaterialRecord material, inout Sampler sampler) {
    LightSource light = lightBuffer[reservoir.lightSelected];
    EmitterRecord record = sampleLightSource(light, its.position, sampler);

    bool occluded = isLightOccluded(its, record);

    if (occluded) {
        return 0.0;
    }

    return getUnoccludedLightContribution(its, material, record);
}
    */

Reservoir CombineReservoirs(in Reservoir reservoir1, in Reservoir reservoir2, in IntersectionRecord its, in MaterialRecord material, inout Sampler sampler)
{
    Reservoir reservoir = createEmptyReservoir();

    float w1 = 0.0;
    if (reservoir1.M > 0 && reservoir1.W_sum > 0.0 && reservoir1.lightWeight > 0.0)
    {
        float pHat1 = revaluateUnoccludedLightRadiance(reservoir1, its, material);   
        w1 = pHat1 * reservoir1.lightWeight * float(reservoir1.M);
    }
    UpdateReservoir(reservoir, reservoir1.lightSelected, reservoir1.samplepoint,w1, reservoir1.M, sampler);

    float w2 = 0.0;
    if (reservoir2.M > 0 && reservoir2.W_sum > 0.0 && reservoir2.lightWeight > 0.0)
    {
        float pHat2 = revaluateUnoccludedLightRadiance(reservoir2, its, material);

        w2 = pHat2 * reservoir2.lightWeight * float(reservoir2.M);
    }
    UpdateReservoir(reservoir, reservoir2.lightSelected, reservoir2.samplepoint, w2, reservoir2.M, sampler);

    if (reservoir.M == 0 || reservoir.W_sum <= 0.0){
        reservoir.lightWeight = 0.0;
        return reservoir;
    }

    float pHat = revaluateUnoccludedLightRadiance(reservoir, its, material);
    reservoir.lightWeight =pHat > 0.0? reservoir.W_sum / (float(reservoir.M) * pHat): 0.0;

    return reservoir;
}

Reservoir CombineReservoirsUnbiased(
    in Reservoir reservoir1,in IntersectionRecord sourceIts1,in MaterialRecord sourceMaterial1,in Reservoir reservoir2,in IntersectionRecord sourceIts2,
    in MaterialRecord sourceMaterial2, in IntersectionRecord its, in MaterialRecord material, inout Sampler sampler)
{
    Reservoir reservoir = createEmptyReservoir();

    //Combine the reservoirs using the target PDF at q.
    float w1 = 0.0;

    if (reservoir1.M > 0 &&
        IsFinitePositive(reservoir1.lightWeight))
    {
        float pHat1 = revaluateUnoccludedLightRadiance(
            reservoir1, its, material
        );

        if (IsFinitePositive(pHat1))
        {
            w1 = pHat1
               * reservoir1.lightWeight
               * float(reservoir1.M);

            if (!IsFinitePositive(w1))
                w1 = 0.0;
        }
    }

    UpdateReservoir(reservoir, reservoir1.lightSelected, reservoir1.samplepoint, w1, reservoir1.M, sampler);

    float w2 = 0.0;

    if (reservoir2.M > 0 &&
        IsFinitePositive(reservoir2.lightWeight))
    {
        float pHat2 = revaluateUnoccludedLightRadiance(reservoir2, its, material);

        if (IsFinitePositive(pHat2))
        {
            w2 = pHat2 * reservoir2.lightWeight * float(reservoir2.M);

            if (!IsFinitePositive(w2))
                w2 = 0.0;
        }
    }

    UpdateReservoir(reservoir,reservoir2.lightSelected, reservoir2.samplepoint, w2, reservoir2.M, sampler);

    //Check whether a valid sample was selected.
    if (reservoir.M == 0 ||!IsFinitePositive(reservoir.W_sum))
    {
        reservoir.lightWeight = 0.0;
        return reservoir;
    }

    //Calculate Z, the effective number of samples.
    float Z = 0.0;

    if (reservoir1.M > 0)
    {
        if (IsSampleSupportedAt(reservoir,sourceIts1,sourceMaterial1, true))
        {
            Z += float(reservoir1.M);
        }
    }

    if (reservoir2.M > 0)
    {
        if (IsSampleSupportedAt(reservoir, sourceIts2, sourceMaterial2, true))
        {
            Z += float(reservoir2.M);
        }
    }

    //Calculate the unbiased reservoir weight.
    float pHat = revaluateUnoccludedLightRadiance(
        reservoir, its, material
    );

    if (!IsFinitePositive(pHat) || Z <= 0.0)
    {
        reservoir.lightWeight = 0.0;
    }
    else
    {
        reservoir.lightWeight = (reservoir.W_sum / Z) / pHat;
    }

    return reservoir;
}