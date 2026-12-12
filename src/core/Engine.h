#pragma once
#include "Ecu.h"

namespace ds {

constexpr int kCylinders = kMaxCylinders; // array size; the running engine uses spec().cylinders
constexpr double kPi = 3.14159265358979323846;

// Physical state of a common-rail turbodiesel (geometry from the selected EngineSpec).
struct EngineState
{
    // Crank
    double theta = 0.0;      // crank angle, rad, 0..4pi (720 deg cycle), 0 = cyl 1 firing TDC
    double omega = 0.0;      // rad/s
    float rpm = 0.0f;

    // Air path
    float pIm = 1.013f, tIm = 298.0f;  // intake manifold bar abs, K
    float pExh = 1.05f;                // exhaust manifold bar abs
    float pPostTurbine = 1.02f;
    float ve = 0.9f;
    float mafMg = 0.0f;                // fresh air per stroke, mg
    float airKgS = 0.0f, exhKgS = 0.0f, turbineKgS = 0.0f, wastegateKgS = 0.0f;
    float egrFrac = 0.0f;

    // Turbo
    float turboOmega = 300.0f;         // rad/s
    float turboRpm = 0.0f;
    float compressorPR = 1.0f, compressorPower = 0.0f, turbinePower = 0.0f;
    float surge = 0.0f;                // 0..1
    float vaneClose = 0.0f;            // VNT: 0 open .. 1 closed
    float wgOpen = 0.0f;               // wastegate: 0 shut .. 1 open
    float actuatorDuty = 0.0f;

    // Fuel
    float railBar = 1.0f;
    float meteringValve = 0.0f, pumpMm3s = 0.0f;
    float iqActual = 0.0f;             // fuel actually injected per stroke (mg)
    float iqPilot = 0.0f;

    // Combustion
    float lambda = 9.9f, burnFrac = 1.0f;
    float idDeg = 0.0f, ca50 = 8.0f, premix = 0.0f, efficiency = 0.0f;
    float pMax = 0.0f;                 // peak cylinder pressure, bar
    float egtK = 298.0f;               // pre-turbine
    float smoke = 0.0f;                // opacity %
    float noxIndex = 0.0f;

    // Torques, Nm
    float tIndicated = 0.0f, tFriction = 0.0f, tPumping = 0.0f, tLoad = 0.0f, tStarter = 0.0f;
    float tBrake = 0.0f;               // indicated - losses (what a dyno sees)

    bool cranking = false;
    float liftPump = 0.0f;             // 0..1 electric lift pump running
};

struct EngineInputs
{
    EcuOutputs ecu;
    bool ignition = false, starter = false;
    float loadTorque = 0.0f;
};

class Engine
{
public:
    explicit Engine(Tune& t) : tune(t) {}
    void reset();
    void step(const EngineInputs& in, double dt);
    const EngineState& state() const { return s; }

    // Per-cylinder fuel multipliers (imbalance), refreshed each ignition cycle.
    float cylFuel[kCylinders] = { 1, 1, 1, 1, 1, 1 };

private:
    Tune& tune;
    EngineState s;
    float primeTimer = 0.0f;
    bool lastIgnition = false;
    uint32_t rng = 12345u;
};

} // namespace ds
