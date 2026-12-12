#include "Ecu.h"

#include <algorithm>
#include <cmath>

namespace ds {

const char* limiterName(Limiter l)
{
    switch (l)
    {
        case Limiter::None:     return "-";
        case Limiter::Driver:   return "Driver's wish";
        case Limiter::Idle:     return "Idle control";
        case Limiter::Smoke:    return "Smoke limiter";
        case Limiter::Torque:   return "Torque limiter";
        case Limiter::Duration: return "Duration limit";
        case Limiter::RevLimit: return "Rev limiter";
        case Limiter::Limp:     return "LIMP MODE";
        case Limiter::Start:    return "Start quantity";
    }
    return "";
}

void Ecu::reset()
{
    o = EcuOutputs {};
    idleI = 4.0f;
    boostI = prevBoostErr = boostDtermLp = 0;
    railI = 0;
    overboostTimer = boostDevTimer = railDevTimer = 0;
    hardCutActive = false;
}

void Ecu::clearFaults()
{
    o.faults = 0;
    o.limp = false;
    overboostTimer = boostDevTimer = railDevTimer = 0;
}

void Ecu::update(const EcuInputs& in, float dt)
{
    // Ignition cycle clears latched faults, like a real ECU after key-off.
    if (in.ignition && !wasIgnition) { reset(); }
    wasIgnition = in.ignition;

    if (!in.ignition)
    {
        const uint32_t f = o.faults;
        o = EcuOutputs {};
        o.faults = f;
        return;
    }

    const float rpm = in.rpm;
    const Tune& t = tune;

    // ---- Run state -------------------------------------------------------------
    if (!o.running && rpm > 550.0f) o.running = true;
    if (o.running && rpm < 80.0f) o.running = false; // stalled or stopped

    // Injectors need some rail pressure before they open properly.
    o.fuelEnabled = rpm > 60.0f && in.railBar > 150.0f;

    // ---- Fuel quantity ------------------------------------------------------------
    float iq = 0.0f;
    Limiter lim = Limiter::None;

    o.iqDriver = t.driverWish->lookup(rpm, in.pedal);
    o.iqSmoke  = t.smokeLimiter->lookup(rpm, in.mafMg);
    o.iqTorque = t.torqueLimiter->lookup(rpm);

    if (!o.running)
    {
        iq = t.startQty->lookup(rpm);
        lim = Limiter::Start;
        idleI = 4.0f;
    }
    else
    {
        // Idle PI controller: only active with the foot off and near idle.
        const float idleTarget = t.idleRpm->get();
        const bool idleActive = in.pedal < 0.5f && rpm < idleTarget + 350.0f;
        const float err = idleTarget - rpm;
        if (idleActive)
        {
            idleI = std::clamp(idleI + t.idleKi->get() * err * dt, 0.0f, 20.0f);
            o.iqIdle = std::clamp(idleI + t.idleKp->get() * err, 0.0f, 25.0f);
        }
        else
        {
            o.iqIdle = 0.0f;
        }

        iq = o.iqDriver; lim = Limiter::Driver;
        if (o.iqIdle > iq) { iq = o.iqIdle; lim = Limiter::Idle; }
        if (o.iqSmoke < iq) { iq = o.iqSmoke; lim = Limiter::Smoke; }
        if (o.iqTorque < iq) { iq = o.iqTorque; lim = Limiter::Torque; }
        if (o.limp && t.limpIq->get() < iq) { iq = t.limpIq->get(); lim = Limiter::Limp; }

        // Rev limiter
        const float rl = o.limp ? std::min(3200.0f, t.revLimit->get()) : t.revLimit->get();
        if (t.revLimiterType->choice() == 0)
        {
            const float k = std::clamp((rl - rpm) / 150.0f, 0.0f, 1.0f);
            if (k < 1.0f && iq > 0.0f) lim = Limiter::RevLimit;
            iq *= k;
        }
        else
        {
            if (rpm > rl) hardCutActive = true;
            if (rpm < rl - 120.0f) hardCutActive = false;
            if (hardCutActive) { iq = 0.0f; lim = Limiter::RevLimit; }
        }
        if (rpm > rl + 600.0f) o.faults |= FaultOverrev;
    }

    if (!o.fuelEnabled) iq = 0.0f;

    // ---- Injection timing & duration -------------------------------------------------
    const float rail = std::max(in.railBar, 1.0f);
    const float degPerUs = std::max(rpm, 1.0f) * 6.0e-6f;
    const EngineSpec& sp = t.spec();
    const float flow = sp.injectorFlow * t.injectorCal->get() * std::sqrt(rail);

    o.pilotOn = o.running && t.pilotEnable->on() && rpm < t.pilotMaxRpm->get() && iq < t.pilotMaxIq->get() && iq > 0.5f;
    if (!o.running && iq > 0.0f) o.pilotOn = t.pilotEnable->on(); // starting uses pilot too
    o.pilotIq = o.pilotOn ? t.pilotQty->get() : 0.0f;
    o.pilotSepDeg = t.pilotSep->get();
    o.pilotDurUs = o.pilotOn ? o.pilotIq / flow + 120.0f : 0.0f;

    float mainIq = std::max(0.0f, iq - o.pilotIq);
    float durUs = mainIq > 0.0f ? mainIq / flow + 100.0f : 0.0f; // +100 us opening delay
    const float maxUs = t.maxDurationDeg->get() / degPerUs;
    if (durUs > maxUs)
    {
        durUs = maxUs;
        mainIq = std::max(0.0f, (durUs - 100.0f) * flow);
        lim = Limiter::Duration;
    }
    o.iqMain = mainIq + o.pilotIq;
    o.mainDurUs = durUs;
    o.mainDurDeg = durUs * degPerUs;
    o.soiDeg = o.running ? t.soi->lookup(rpm, o.iqMain) : 3.0f;
    o.limiter = o.limp && lim != Limiter::RevLimit ? Limiter::Limp : lim;

    // ---- Rail pressure: metering valve PI with feed-forward ------------------------------
    o.railTarget = o.running ? t.railTarget->lookup(rpm, o.iqMain) : 350.0f;
    {
        const float pumpCap = sp.pumpDelivery * std::max(rpm, 1.0f);
        const float demand = o.iqMain / nominal::fuelDensity * sp.firingsPerSecond(rpm) + nominal::railLeak * rail;
        const float err = o.railTarget - rail;
        railI = std::clamp(railI + t.railKi->get() * err * dt, -0.5f, 0.5f);
        o.meteringValve = std::clamp(demand / pumpCap + t.railKp->get() * err + railI, 0.0f, 1.0f);

        if (o.running && t.railDeviationMon->on() && err > 350.0f) railDevTimer += dt; else railDevTimer = 0.0f;
        if (railDevTimer > 1.5f) o.faults |= FaultRailLow;
    }

    // ---- Boost control ---------------------------------------------------------------------
    o.boostTarget = std::min(t.boostTarget->lookup(rpm, o.iqMain), t.boostTargetMax->get());
    {
        const float errBar = (o.boostTarget - in.boostMbar) / 1000.0f;
        boostI = std::clamp(boostI + t.boostKi->get() / 100.0f * errBar * dt, -0.6f, 0.6f);
        const float d = (errBar - prevBoostErr) / dt;
        prevBoostErr = errBar;
        boostDtermLp += (d - boostDtermLp) * std::min(1.0f, dt / 0.03f);
        float duty = t.boostDutyFF->lookup(rpm) / 100.0f + t.boostKp->get() / 100.0f * errBar + boostI
                   + t.boostKd->get() / 100.0f * boostDtermLp;
        if (!o.running || o.limp) { duty = 0.0f; boostI = 0.0f; }
        o.boostDuty = std::clamp(duty, 0.0f, 1.0f);

        if (in.boostMbar > t.svbl->get()) overboostTimer += dt; else overboostTimer = 0.0f;
        const bool dev = t.boostDeviationMon->on() && in.boostMbar - o.boostTarget > 400.0f;
        if (dev && o.running) boostDevTimer += dt; else boostDevTimer = 0.0f;
        if (overboostTimer > 0.3f || boostDevTimer > 2.0f) o.faults |= FaultOverboost;
    }

    o.egrFrac = (t.egrEnable->on() && o.running && !o.limp) ? t.egr->lookup(rpm, o.iqMain) / 100.0f : 0.0f;

    if (o.faults & (FaultOverboost | FaultRailLow)) o.limp = true;
}

} // namespace ds
