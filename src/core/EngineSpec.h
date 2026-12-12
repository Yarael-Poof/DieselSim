#pragma once
// Engine definitions: everything that differs between one diesel engine and another.
// The physics, ECU and sound code read these values instead of hard-coding one engine.

#include <string>
#include <vector>

namespace ds {

constexpr int kMaxCylinders = 6;

// A curve over engine speed, interpolated linearly and clamped at the ends.
struct RpmCurve
{
    std::vector<float> rpm, value;
    float at(float r) const;
};

struct EngineSpec
{
    std::string id;            // stored in .dtune files
    std::string name;          // shown in the GUI
    std::string description;

    // ---- Geometry and mechanics
    int cylinders = 4;
    int firingOrder[kMaxCylinders] {}; // 0-based cylinder numbers in firing order
    float displacementL = 2.0f;
    float compressionRatio = 16.5f;
    float crankInertia = 0.20f;        // kg m^2, including the flywheel
    float gasTorqueRipple = 1.4f;      // peak-to-mean ratio of the firing torque pulse
    // Inertial excitation of the engine mounts, relative units at 4000 rpm.
    float primaryCouple = 0.0f;        // 1st-order rocking couple (inline-5: unbalanced)
    float secondaryForce = 0.0f;       // 2nd-order free force (inline-4) or couple (inline-5)

    // ---- Fuel system hardware
    float injectorFlow = 8.9e-4f;      // mg per microsecond per sqrt(bar)
    float pumpDelivery = 3.6f;         // mm^3/s per rpm at full metering valve
    int pumpPlungers = 3;
    float pumpDriveRatio = 0.67f;      // pump shaft speed / crank speed

    // ---- Air path
    float turboScale = 1.0f;           // flow capacity of the stock turbo, compared with the 2.0 TDI's
    float tachoRedline = 4800.0f;

    // ---- Exhaust manifold: per-cylinder runner delay (ms) and pulse strength at the turbine.
    // Unequal runners are what give odd-cylinder-count engines their off-beat warble.
    float runnerDelayMs[kMaxCylinders] {};
    float runnerGain[kMaxCylinders] {};

    // ---- Sound
    float blockFreqScale = 1.0f;       // scales the engine-block resonances (bigger block: lower)
    float beltTeeth = 38.0f;           // timing-belt mesh order
    float bodyBoomHz = 42.0f;          // cabin/body boom resonance this engine tends to excite

    // ---- Stock calibration
    float idleRpm = 820.0f, revLimit = 4800.0f;
    RpmCurve torqueLimiter;            // mg/stroke
    RpmCurve boostCurve;               // mbar above atmospheric at full load
    RpmCurve boostDutyFF;              // %
    float railMax = 1750.0f;           // bar
    float boostTargetMax = 2400.0f, svbl = 2650.0f; // mbar abs

    float displacementPerCylM3() const { return displacementL * 1.0e-3f / (float) cylinders; }
    // Injection events per second, all cylinders together.
    float firingsPerSecond(float rpm) const { return rpm / 120.0f * (float) cylinders; }
};

int engineCount();
const EngineSpec& engineSpec(int index);
int engineIndexById(const std::string& id); // -1 if unknown

} // namespace ds
