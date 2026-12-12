#include "Engine.h"

#include <algorithm>
#include <cmath>

namespace ds {

namespace {
constexpr float pAmb = 1.013f;     // bar
constexpr float tAmb = 298.0f;     // K
constexpr float rAir = 287.0f;
constexpr float lhv = 42.7e6f;     // J/kg diesel
constexpr float vdCylRef = 0.492e-3f; // m^3, the 2.0 TDI the friction/starter constants were set on
constexpr float twoPi = (float) (2.0 * kPi);

inline float sq(float x) { return x * x; }
inline float lag(float cur, float target, float dt, float tau) { return cur + (target - cur) * std::min(1.0f, dt / tau); }
} // namespace

void Engine::reset()
{
    s = EngineState {};
    primeTimer = 0.0f;
    lastIgnition = false;
}

void Engine::step(const EngineInputs& in, double dtD)
{
    const float dt = (float) dtD;
    const Tune& t = tune;
    const EcuOutputs& e = in.ecu;
    const EngineSpec& sp = t.spec();
    const int nCyl = sp.cylinders;
    const float vdCyl = sp.displacementPerCylM3();
    const float vdTot = vdCyl * (float) nCyl;
    const float sizeRatio = vdTot / (vdCylRef * 4.0f); // friction, starter load: bigger engine, more
    const bool vnt = t.turboType->choice() == 0;
    const float tsize = t.turboSize->get() * sp.turboScale;

    // ---- Ignition / lift pump -----------------------------------------------------
    if (in.ignition && !lastIgnition)
    {
        primeTimer = 2.5f; // lift pump primes the low-pressure side for a couple of seconds
        const float imb = t.cylImbalance->get() / 100.0f;
        float sum = 0.0f;
        for (int c = 0; c < kCylinders; ++c)
        {
            rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
            cylFuel[c] = c < nCyl ? 1.0f + imb * (2.0f * (float) (rng & 0xffff) / 65535.0f - 1.0f) : 1.0f;
            if (c < nCyl) sum += cylFuel[c];
        }
        for (int c = 0; c < nCyl; ++c) cylFuel[c] *= (float) nCyl / sum;
    }
    lastIgnition = in.ignition;
    if (!in.ignition) primeTimer = 0.0f;
    primeTimer = std::max(0.0f, primeTimer - dt);

    const float rpm = (float) (s.omega * 60.0 / (2.0 * kPi));
    s.rpm = rpm;
    const float fps = sp.firingsPerSecond(rpm); // strokes per second, all cylinders
    s.liftPump = lag(s.liftPump, (in.ignition && (primeTimer > 0.0f || rpm > 50.0f)) ? 1.0f : 0.0f, dt, 0.15f);

    // ---- Intake side ------------------------------------------------------------------
    s.compressorPR = 1.0f + 1.9f * std::sqrt(tsize) * sq(s.turboOmega / 20944.0f);
    const float icDrop = 0.03f * sq(s.airKgS / (0.15f * sp.turboScale));
    s.pIm = lag(s.pIm, std::max(0.6f, pAmb * s.compressorPR - icDrop), dt, 0.04f);
    constexpr float etaC = 0.72f;
    const float tCompOut = tAmb * (1.0f + (std::pow(s.compressorPR, 0.2857f) - 1.0f) / etaC);
    s.tIm = tCompOut - t.intercooler->get() * (tCompOut - tAmb);
    const float rho = s.pIm * 1.0e5f / (rAir * s.tIm);

    s.ve = std::clamp(0.87f + 0.05f * std::exp(-sq((rpm - 2600.0f) / 1500.0f)) - 0.06f * std::max(0.0f, s.pExh - s.pIm), 0.6f, 0.98f);
    const float mCyl = s.ve * rho * vdCyl;                    // kg per stroke
    s.egrFrac = lag(s.egrFrac, e.egrFrac, dt, 0.25f);
    const float fresh = mCyl * (1.0f - s.egrFrac);
    s.mafMg = fresh * 1.0e6f;
    s.airKgS = fresh * fps;

    // ---- Injection: what the injectors really deliver ------------------------------------
    const float rail = std::max(s.railBar, 1.0f);
    const float flowAct = sp.injectorFlow * t.injectorSize->get() * std::sqrt(rail)
                        * std::clamp((rail - 100.0f) / 100.0f, 0.0f, 1.0f);
    float mainAct = 0.0f, pilotAct = 0.0f;
    if (in.ignition && e.fuelEnabled)
    {
        mainAct = std::max(0.0f, e.mainDurUs - 100.0f) * flowAct;
        pilotAct = e.pilotOn ? std::max(0.0f, e.pilotDurUs - 120.0f) * flowAct : 0.0f;
    }
    s.iqActual = mainAct + pilotAct;
    s.iqPilot = pilotAct;
    const float mf = s.iqActual * 1.0e-6f;                      // kg per stroke

    // ---- Combustion ----------------------------------------------------------------
    s.lambda = mf > 1.0e-9f ? std::min(9.9f, fresh / (mf * 14.5f)) : 9.9f;
    if (s.lambda >= 1.4f) s.burnFrac = 1.0f;
    else if (s.lambda >= 1.0f) s.burnFrac = 0.86f + 0.14f * (s.lambda - 1.0f) / 0.4f;
    else s.burnFrac = 0.86f * s.lambda;

    const float tComp = s.tIm * std::pow(sp.compressionRatio, 0.35f);
    const float pComp = s.pIm * std::pow(sp.compressionRatio, 1.35f);
    float idMs = 0.36f * std::pow(pComp / 45.0f, -1.02f) * std::exp(2100.0f * (1.0f / tComp - 1.0f / 800.0f));
    if (rpm < 400.0f) idMs *= 1.6f; // cold-ish cranking charge
    s.idDeg = idMs * 1.0e-3f * rpm * 6.0f;
    s.ca50 = -e.soiDeg + s.idDeg + 0.45f * e.mainDurDeg + 4.0f;
    const float etaPhase = std::clamp(1.0f - 0.0012f * sq(s.ca50 - 7.0f), 0.3f, 1.0f);
    s.premix = std::clamp(s.idDeg / std::max(e.mainDurDeg, 0.5f), 0.0f, 1.0f) * (pilotAct > 0.0f ? 0.35f : 1.0f);
    s.efficiency = rpm > 60.0f ? 0.465f * etaPhase * (1.0f - 0.25f * std::exp(-rpm / 350.0f)) * s.burnFrac : 0.0f;
    s.tIndicated = (float) nCyl * s.efficiency * mf * lhv / (4.0f * (float) kPi);

    s.pMax = pComp + 1.3f * s.iqActual * s.burnFrac * std::clamp(1.0f - (s.ca50 - 7.0f) * 0.04f, 0.3f, 1.6f);
    s.noxIndex = sq(std::max(0.0f, s.pMax - 40.0f) / 120.0f) * std::clamp(1.0f - 2.0f * s.egrFrac, 0.2f, 1.0f)
               * std::clamp((s.lambda - 1.0f) * 2.0f, 0.0f, 1.0f);
    const float smokeTarget = mf > 0.0f ? 100.0f / (1.0f + std::exp((s.lambda - 1.1f) / 0.07f)) + 30.0f * s.egrFrac * (s.lambda < 2.0f) : 0.0f;
    s.smoke = lag(s.smoke, std::clamp(smokeTarget, 0.0f, 100.0f), dt, 0.15f);

    // ---- Exhaust temperature (pre-turbine) ---------------------------------------------
    {
        const float heatFrac = std::clamp(0.36f + 0.012f * (s.ca50 - 7.0f), 0.25f, 0.7f);
        const float charge = mCyl + mf;
        const float target = rpm > 30.0f ? s.tIm + mf * lhv * s.burnFrac * heatFrac / (charge * 1150.0f) : tAmb;
        s.egtK = lag(s.egtK, target, dt, rpm > 30.0f ? 0.9f : 25.0f);
    }

    // ---- Turbocharger -------------------------------------------------------------------
    {
        s.exhKgS = s.airKgS + mf * fps;
        const float dpfK = t.dpfFitted->on() ? 9.0f : 1.5f;
        const float muffK = t.muffler->choice() == 0 ? 2.5f : (t.muffler->choice() == 1 ? 1.2f : 0.3f);
        // A bigger engine is fitted with a bigger exhaust: scale the restriction with turbo flow.
        s.pPostTurbine = pAmb + 0.005f + (dpfK + muffK) * sq(s.exhKgS / sp.turboScale);

        s.actuatorDuty = lag(s.actuatorDuty, e.boostDuty, dt, 0.12f);
        float aT, aWg = 0.0f;
        if (vnt)
        {
            s.vaneClose = lag(s.vaneClose, s.actuatorDuty, dt, 0.15f);
            s.wgOpen = 0.0f;
            aT = (0.22f + 0.78f * (1.0f - s.vaneClose)) * tsize;
        }
        else
        {
            // Pressure-actuated wastegate; the N75 bleeds actuator signal (more duty = less opening).
            const float signal = std::max(0.0f, s.pIm - pAmb) * (1.0f - s.actuatorDuty) + 0.15f * std::max(0.0f, s.pExh - s.pIm);
            const float target = std::clamp((signal - t.wgSpring->get()) / 0.35f, 0.0f, 1.0f);
            s.wgOpen = lag(s.wgOpen, target, dt, 0.08f);
            s.vaneClose = 0.0f;
            aT = 0.5f * tsize;
            aWg = 0.8f * s.wgOpen * tsize;
        }

        const float pExhTarget = s.pPostTurbine + 0.22f * s.exhKgS * std::sqrt(s.egtK) / (aT + aWg);
        s.pExh = lag(s.pExh, pExhTarget, dt, 0.02f);
        s.turbineKgS = s.exhKgS * aT / (aT + aWg);
        s.wastegateKgS = std::max(0.0f, s.exhKgS - s.turbineKgS); // rounding can go just below 0 with the gate shut

        const float prT = std::max(1.0f, s.pExh / s.pPostTurbine);
        const float etaT = vnt ? 0.68f - 0.15f * sq(s.vaneClose - 0.4f) : 0.66f;
        s.turbinePower = etaT * s.turbineKgS * 1150.0f * s.egtK * (1.0f - std::pow(prT, -0.248f));
        s.compressorPower = s.airKgS * 1005.0f * tAmb * (std::pow(s.compressorPR, 0.2857f) - 1.0f) / etaC;

        const float jT = 1.6e-5f * sq(tsize);
        const float friction = 6.0e-7f * sq(s.turboOmega);
        s.turboOmega += (s.turbinePower - s.compressorPower - friction) / (jT * std::max(s.turboOmega, 2000.0f)) * dt;
        s.turboOmega = std::clamp(s.turboOmega, 0.0f, twoPi * 260000.0f / 60.0f);
        s.turboRpm = s.turboOmega * 60.0f / twoPi;

        const float prSurge = 1.15f + 22.0f * s.airKgS / std::sqrt(tsize);
        s.surge = std::clamp((s.compressorPR - prSurge) / 0.25f, 0.0f, 1.0f);
    }

    // ---- Common rail ------------------------------------------------------------------------
    {
        s.meteringValve = lag(s.meteringValve, e.meteringValve, dt, 0.02f);
        const float pumpCap = sp.pumpDelivery * t.pumpSize->get() * rpm;
        s.pumpMm3s = pumpCap * s.meteringValve;
        const float qInj = s.iqActual / nominal::fuelDensity * fps;
        const float qLeak = nominal::railLeak * rail;
        const float qPrv = rail > 2050.0f ? (rail - 2050.0f) * 80.0f : 0.0f;
        s.railBar = std::max(1.0f, s.railBar + 0.8f * (s.pumpMm3s - qInj - qLeak - qPrv) * dt);
    }

    // ---- Crankshaft -------------------------------------------------------------------------
    {
        s.cranking = in.starter;
        s.tStarter = in.starter ? std::max(0.0f, 75.0f * sizeRatio * (1.0f - rpm / 350.0f)) : 0.0f;
        s.tPumping = (s.pExh - s.pIm) * 1.0e5f * vdTot / (4.0f * (float) kPi);
        const float accessories = rpm > 300.0f ? 4.0f : 0.0f;
        s.tFriction = (8.0f + 0.002f * rpm + 0.5e-6f * rpm * rpm) * sizeRatio + accessories;
        s.tLoad = in.loadTorque;
        s.tBrake = s.tIndicated - s.tFriction - s.tPumping;

        // Instantaneous gas torque: one compression/firing event every 720/n degrees.
        const float th = (float) s.theta;
        const float interval = 4.0f * (float) kPi / (float) nCyl;
        const int seg = std::clamp((int) (th / interval), 0, nCyl - 1);
        const float imb = cylFuel[sp.firingOrder[seg]];
        const float ph = 0.5f * (float) nCyl * th; // one full cycle per firing interval
        const float compression = 27.0f * s.pIm * (vdCyl / vdCylRef) * (sp.gasTorqueRipple / 1.4f);
        const float tGas = s.tIndicated * imb * (1.0f + sp.gasTorqueRipple * std::sin(ph)) + compression * std::sin(ph);

        const float fric = (s.tFriction + std::max(0.0f, s.tPumping)) * std::tanh((float) s.omega / 2.0f);
        // Positive pumping torque resists like friction; negative (boost > backpressure) helps.
        const float tNet = tGas - fric - s.tLoad + s.tStarter - std::min(0.0f, s.tPumping);
        s.omega += tNet / sp.crankInertia * dt;
        if (s.omega < 0.0) s.omega = 0.0;
        s.theta += s.omega * dt;
        if (s.theta >= 4.0 * kPi) s.theta -= 4.0 * kPi;
    }
}

} // namespace ds
