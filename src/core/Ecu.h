#pragma once
#include "Tune.h"
#include <cstdint>

namespace ds {

// Nominal physical constants the ECU software "knows". Injector flow and pump delivery
// depend on the engine: see EngineSpec.
namespace nominal {
constexpr float railLeak     = 0.35f;     // mm^3/s per bar
constexpr float fuelDensity  = 0.83f;     // mg/mm^3
} // namespace nominal

enum Fault : uint32_t
{
    FaultNone      = 0,
    FaultOverboost = 1u << 0, // P0234
    FaultRailLow   = 1u << 1, // P0087
    FaultOverrev   = 1u << 2, // P0219
};

enum class Limiter { None, Driver, Idle, Smoke, Torque, Duration, RevLimit, Limp, Start };
const char* limiterName(Limiter l);

struct EcuInputs
{
    float rpm = 0, pedal = 0;          // pedal 0..100 %
    float mafMg = 0;                   // fresh air, mg/stroke
    float boostMbar = 1013;            // intake manifold absolute
    float railBar = 1;
    bool ignition = false;
};

struct EcuOutputs
{
    bool fuelEnabled = false, running = false, limp = false;
    uint32_t faults = 0;
    Limiter limiter = Limiter::None;

    float iqDriver = 0, iqIdle = 0, iqSmoke = 0, iqTorque = 0;
    float iqMain = 0;          // after all limiters (mg/stroke)
    float soiDeg = 0;          // main start of injection, deg BTDC
    float mainDurUs = 0, mainDurDeg = 0;
    bool pilotOn = false;
    float pilotIq = 0, pilotDurUs = 0, pilotSepDeg = 0;

    float railTarget = 0, meteringValve = 0;   // 0..1
    float boostTarget = 1013, boostDuty = 0;   // 0..1
    float egrFrac = 0;
};

class Ecu
{
public:
    explicit Ecu(Tune& t) : tune(t) {}
    void reset();
    void clearFaults();
    void update(const EcuInputs& in, float dt);
    const EcuOutputs& out() const { return o; }

private:
    Tune& tune;
    EcuOutputs o;
    float idleI = 4.0f;
    float boostI = 0, prevBoostErr = 0, boostDtermLp = 0;
    float railI = 0;
    float overboostTimer = 0, boostDevTimer = 0, railDevTimer = 0;
    bool hardCutActive = false;
    bool wasIgnition = false;
};

} // namespace ds
