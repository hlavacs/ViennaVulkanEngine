import IR_Reservoir;
import Random;
import IR_VPL_Evaluation;
import Surface;
import Materials;
import IR_Defines;
import IR_Bindings;

bool IsFinitePositive(float x)
{
    return x > 0.0 && !isnan(x) && !isinf(x);
}

// Checks whether the selected sample has a non-zero target
// contribution AND is visible at the source pixel.
bool IsSampleSupportedAt(in VPLReconnectionInfo selected, in IntersectionRecord sourceIts, in MaterialRecord sourceMaterial, bool useVisibility)
{
    float3 contribution = 0.0;

    if (useVisibility) {
        contribution = getOccludedContributionFromVPL(sourceIts, sourceMaterial, selected);
    } else {
        contribution = getUnoccludedContributionFromVPL(sourceIts, sourceMaterial, selected);
    }

    float pHat = length(contribution);
    return IsFinitePositive(pHat);
}

bool UpdateReservoirVPL(inout ReservoirVPL reservoir, uint vplIndex, float w, uint count, inout Sampler sampler)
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
            reservoir.vplIndex = vplIndex;
            selected = true;
        }
    }

    reservoir.W_sum = newSum;

    return selected;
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

bool IsReservoirValidVPL(ReservoirVPL reservoir) {
    return reservoir.M > 0 && reservoir.W_sum > 0;
}

ReservoirVPL CombineReservoirsVPL(in ReservoirVPL reservoir1, in ReservoirVPL reservoir2, in VPLReconnectionInfo vpl1, in VPLReconnectionInfo vpl2, in IntersectionRecord its, in MaterialRecord material, inout Sampler sampler, out VPLReconnectionInfo vpl)
{
    ReservoirVPL reservoir = createEmptyReservoirVPL();

    float w1 = 0.0;
    if (reservoir1.M > 0 && reservoir1.W_sum > 0.0 && reservoir1.lightWeight > 0.0)
    {
        float pHat1 = length(getUnoccludedContributionFromVPL(its, material, vpl1));
        w1 = pHat1 * reservoir1.lightWeight * float(reservoir1.M);
    }
    if (UpdateReservoirVPL(reservoir, reservoir1.vplIndex, w1, reservoir1.M, sampler)) {
        vpl = vpl1;
    }

    float w2 = 0.0;
    if (reservoir2.M > 0 && reservoir2.W_sum > 0.0 && reservoir2.lightWeight > 0.0)
    {
        float pHat2 = length(getUnoccludedContributionFromVPL(its, material, vpl2));

        w2 = pHat2 * reservoir2.lightWeight * float(reservoir2.M);
    }
    if (UpdateReservoirVPL(reservoir, reservoir2.vplIndex, w2, reservoir2.M, sampler)) {
        vpl = vpl2;
    }
    

    if (reservoir.M == 0 || reservoir.W_sum <= 0.0) {
        reservoir.lightWeight = 0.0;
        return reservoir;
    }

    float pHat = length(getUnoccludedContributionFromVPL(its, material, vpl));
    reservoir.lightWeight = pHat > 0.0 ? reservoir.W_sum / (float(reservoir.M) * pHat) : 0.0;

    return reservoir;
}