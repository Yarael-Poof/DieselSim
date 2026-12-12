#include "Simulator.h"

#include <algorithm>
#include <cmath>

namespace ds {

Simulator::Simulator(Tune& t) : tune(t), ecu(t), engine(t) { reset(); }

void Simulator::reset()
{
    ecu.reset();
    engine.reset();
    time = ecuTimer = telemTimer = 0;
    dynoI = dynoTorque = alphaLp = prevOmega = 0;
    sweepPhase = 0;
    torqueLp = 0;
    loadMode.store((int) LoadMode::Free);
}

void Simulator::step(double dt)
{
    // ---- Engine swapped in the garage: start again from a stopped engine.
    if (tune.engineIndex() != activeEngine)
    {
        activeEngine = tune.engineIndex();
        reset();
    }

    // ---- Commands from the GUI
    const int sc = cmdStartSweep.load(std::memory_order_relaxed);
    if (sc != lastSweepCmd)
    {
        lastSweepCmd = sc;
        if (ecu.out().running)
        {
            sweepPhase = 1;
            sweepTimer = 0;
            sweepTarget = sweepStartRpm.load();
            nextRecordRpm = sweepTarget;
            firstPointPending = true;
            loadMode.store((int) LoadMode::DynoSweep);
        }
    }
    const int cc = cmdClearFaults.load(std::memory_order_relaxed);
    if (cc != lastClearCmd) { lastClearCmd = cc; ecu.clearFaults(); }

    const EngineState& s = engine.state();
    const bool ign = ignition.load(std::memory_order_relaxed);
    const LoadMode mode = (LoadMode) loadMode.load(std::memory_order_relaxed);
    if (mode != LoadMode::DynoSweep) sweepPhase = 0;

    const float pedalEff = sweepPhase > 0 ? 100.0f : pedal.load(std::memory_order_relaxed);

    // ---- ECU task at 1 kHz
    time += dt;
    ecuTimer += dt;
    while (ecuTimer >= 0.001)
    {
        ecuTimer -= 0.001;
        EcuInputs in;
        in.rpm = s.rpm;
        in.pedal = pedalEff;
        in.mafMg = s.mafMg;
        in.boostMbar = s.pIm * 1000.0f;
        in.railBar = s.railBar;
        in.ignition = ign;
        ecu.update(in, 0.001f);
    }

    // ---- Dyno (eddy-current brake that can only absorb torque)
    float target = dynoTargetRpm.load(std::memory_order_relaxed);
    if (mode == LoadMode::DynoSweep && sweepPhase > 0)
    {
        sweepTimer += (float) dt;
        if (sweepPhase == 1 && sweepTimer > 3.0f) sweepPhase = 2;
        if (sweepPhase == 2) sweepTarget += sweepRate.load() * (float) dt;
        target = sweepTarget;
        if (sweepTarget >= sweepEndRpm.load())
        {
            sweepPhase = 0;
            loadMode.store((int) LoadMode::Free);
        }
    }

    if (mode == LoadMode::Free)
    {
        dynoI = 0;
        dynoTorque = 0;
    }
    else
    {
        const float err = s.rpm - target;
        dynoI = std::clamp(dynoI + 6.0f * err * (float) dt, 0.0f, 900.0f);
        dynoTorque = std::clamp(1.5f * err + dynoI, 0.0f, 900.0f);
    }

    EngineInputs ei;
    ei.ecu = ecu.out();
    ei.ignition = ign;
    ei.starter = ign && starter.load(std::memory_order_relaxed) && !(ecu.out().running && s.rpm > 650.0f);
    ei.loadTorque = dynoTorque;
    engine.step(ei, dt);

    // Torque measured at the dyno, corrected for crank acceleration.
    const float alpha = (float) (s.omega - prevOmega) / (float) dt;
    prevOmega = (float) s.omega;
    alphaLp += (alpha - alphaLp) * std::min(1.0f, (float) dt / 0.2f);
    torqueLp += (dynoTorque + tune.spec().crankInertia * alphaLp - torqueLp) * std::min(1.0f, (float) dt / 0.3f);

    if (sweepPhase == 2 && s.rpm >= nextRecordRpm)
    {
        DynoPoint p;
        p.rpm = s.rpm;
        p.torque = torqueLp;
        p.powerKw = p.torque * s.rpm * (float) (2.0 * kPi / 60.0) / 1000.0f;
        p.boostBar = s.pIm - 1.013f;
        p.railBar = s.railBar;
        p.egtC = s.egtK - 273.15f;
        p.lambda = s.lambda;
        p.smoke = s.smoke;
        p.iq = s.iqActual;
        p.newRun = firstPointPending;
        firstPointPending = false;
        dynoPoints.push(p);
        nextRecordRpm += 50.0f;
    }

    telemTimer += dt;
    if (telemTimer >= 1.0 / 120.0)
    {
        telemTimer = 0;
        publishTelemetry();
    }
}

void Simulator::publishTelemetry()
{
    seq.fetch_add(1, std::memory_order_acq_rel); // odd: writing
    std::atomic_thread_fence(std::memory_order_release);
    frame.eng = engine.state();
    frame.ecu = ecu.out();
    frame.pedal = sweepPhase > 0 ? 100.0f : pedal.load();
    frame.dynoTargetRpm = sweepPhase > 0 ? sweepTarget : dynoTargetRpm.load();
    frame.dynoTorque = torqueLp;
    frame.loadMode = loadMode.load();
    frame.sweepPhase = sweepPhase;
    frame.time = time;
    std::atomic_thread_fence(std::memory_order_release);
    seq.fetch_add(1, std::memory_order_acq_rel); // even: done
}

bool Simulator::readTelemetry(TelemetryFrame& f) const
{
    for (int tries = 0; tries < 8; ++tries)
    {
        const unsigned s1 = seq.load(std::memory_order_acquire);
        if (s1 & 1u) continue;
        f = frame;
        std::atomic_thread_fence(std::memory_order_acquire);
        if (seq.load(std::memory_order_acquire) == s1) return true;
    }
    return false;
}

} // namespace ds
