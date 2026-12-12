#include "EngineSpec.h"

#include <algorithm>

namespace ds {

float RpmCurve::at(float r) const
{
    if (rpm.empty()) return 0.0f;
    if (r <= rpm.front()) return value.front();
    if (r >= rpm.back()) return value.back();
    for (size_t i = 0; i + 1 < rpm.size(); ++i)
        if (r <= rpm[i + 1])
            return value[i] + (value[i + 1] - value[i]) * (r - rpm[i]) / (rpm[i + 1] - rpm[i]);
    return value.back();
}

namespace {

EngineSpec makeTdi()
{
    EngineSpec e;
    e.id = "vw_20tdi_140";
    e.name = "2.0 TDI 140 (inline-4)";
    e.description = "1968 cc inline-4, 16.5:1, firing order 1-3-4-2, VNT turbo. About 320 Nm / 140 PS stock.";
    e.cylinders = 4;
    const int fo[4] = { 0, 2, 3, 1 }; // 1-3-4-2
    std::copy(fo, fo + 4, e.firingOrder);
    e.displacementL = 1.968f;
    e.compressionRatio = 16.5f;
    e.crankInertia = 0.20f;
    e.gasTorqueRipple = 1.4f;
    e.primaryCouple = 0.0f;   // an inline-4 is balanced in first order...
    e.secondaryForce = 0.6f;  // ...but shakes vertically at twice crank speed
    e.injectorFlow = 8.9e-4f;
    e.pumpDelivery = 3.6f;
    e.pumpPlungers = 3;
    e.pumpDriveRatio = 0.67f;
    e.turboScale = 1.0f;
    e.tachoRedline = 4800.0f;
    for (int c = 0; c < 4; ++c) { e.runnerDelayMs[c] = 0.0f; e.runnerGain[c] = 1.0f; }
    e.blockFreqScale = 1.0f;
    e.beltTeeth = 38.0f;
    e.bodyBoomHz = 42.0f;
    e.idleRpm = 820.0f;
    e.revLimit = 4800.0f;
    e.torqueLimiter = { { 0, 800, 1000, 1250, 1500, 1750, 2000, 2500, 3000, 3500, 4000, 4500, 5000 },
                        { 30, 30, 34, 40, 47, 52, 54, 54, 52, 49, 44, 37, 28 } };
    e.boostCurve = { { 0, 800, 1250, 1750, 2000, 3000, 3500, 4000, 4500, 5000 },
                     { 0, 150, 700, 1250, 1350, 1350, 1250, 1100, 950, 800 } };
    e.boostDutyFF = { { 0, 800, 1000, 1250, 1500, 1750, 2000, 2500, 3000, 3500, 4000, 4500, 5000 },
                      { 55, 55, 58, 68, 72, 72, 66, 50, 38, 26, 12, 5, 0 } };
    e.railMax = 1750.0f;
    e.boostTargetMax = 2400.0f;
    e.svbl = 2650.0f;
    return e;
}

// Volvo D5 (D5244T4, 2006-2009, 185 PS). Published: 2401 cc, bore 81 x stroke 93.2 mm, 17.3:1,
// firing order 1-2-4-5-3, 185 PS at 4000 rpm, 400 Nm from 2000 to 2750 rpm, single VNT turbo.
// Manifold runner timing, pump layout and block/body resonances are estimates, not measurements.
EngineSpec makeVolvoD5()
{
    EngineSpec e;
    e.id = "volvo_d5_185";
    e.name = "Volvo D5 2.4 (inline-5, 2008)";
    e.description = "2401 cc inline-5 (D5244T4), 17.3:1, firing order 1-2-4-5-3, VNT turbo. About 400 Nm / 185 PS stock.";
    e.cylinders = 5;
    const int fo[5] = { 0, 1, 3, 4, 2 }; // 1-2-4-5-3
    std::copy(fo, fo + 5, e.firingOrder);
    e.displacementL = 2.401f;
    e.compressionRatio = 17.3f;
    e.crankInertia = 0.25f;   // longer crank, dual-mass flywheel
    e.gasTorqueRipple = 1.1f; // firing every 144 deg: pulses overlap more than on a four
    e.primaryCouple = 0.8f;   // an inline-5 has free first- and second-order rocking couples
    e.secondaryForce = 0.35f;
    e.injectorFlow = 8.9e-4f;
    e.pumpDelivery = 4.6f;    // 5 cylinders: about 25 % more fuel per crank revolution
    e.pumpPlungers = 2;
    e.pumpDriveRatio = 1.0f;
    e.turboScale = 1.22f;
    e.tachoRedline = 4750.0f;
    // Turbo sits behind cylinders 3-4; cylinders 1 and 5 have the longest runners.
    const float delay[5] = { 0.85f, 0.45f, 0.10f, 0.30f, 0.75f };
    const float gain[5] = { 0.86f, 0.96f, 1.10f, 1.04f, 0.90f };
    for (int c = 0; c < 5; ++c) { e.runnerDelayMs[c] = delay[c]; e.runnerGain[c] = gain[c]; }
    e.blockFreqScale = 0.9f;
    e.beltTeeth = 33.0f;
    e.bodyBoomHz = 37.0f;
    e.idleRpm = 780.0f;
    e.revLimit = 4750.0f;
    e.torqueLimiter = { { 0, 800, 1000, 1250, 1500, 1750, 2000, 2500, 2750, 3000, 3500, 4000, 4500, 5000 },
                        { 32, 32, 36, 42, 48, 52.5f, 53.6f, 53.6f, 54.2f, 53.6f, 50.5f, 45.4f, 38, 28 } };
    e.boostCurve = { { 0, 800, 1250, 1750, 2000, 3000, 3500, 4000, 4500, 5000 },
                     { 0, 150, 700, 1250, 1350, 1350, 1250, 1100, 950, 800 } };
    e.boostDutyFF = { { 0, 800, 1000, 1250, 1500, 1750, 2000, 2500, 3000, 3500, 4000, 4500, 5000 },
                      { 55, 55, 58, 68, 72, 72, 66, 50, 38, 26, 12, 5, 0 } };
    e.railMax = 1800.0f;
    e.boostTargetMax = 2400.0f;
    e.svbl = 2650.0f;
    return e;
}

const std::vector<EngineSpec>& all()
{
    static const std::vector<EngineSpec> engines { makeTdi(), makeVolvoD5() };
    return engines;
}

} // namespace

int engineCount() { return (int) all().size(); }

const EngineSpec& engineSpec(int index)
{
    const auto& e = all();
    return e[(size_t) std::clamp(index, 0, (int) e.size() - 1)];
}

int engineIndexById(const std::string& id)
{
    const auto& e = all();
    for (size_t i = 0; i < e.size(); ++i)
        if (e[i].id == id) return (int) i;
    return -1;
}

} // namespace ds
