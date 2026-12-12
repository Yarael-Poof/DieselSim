#include "EngineSound.h"

#include <algorithm>
#include <cmath>

namespace ds {

namespace {
// Event angles relative to a cylinder's firing TDC (deg).
constexpr float kEVO = 130.0f, kIVO = 345.0f, kEVC = 375.0f, kIVC = 560.0f;

// Internal level calibration per component (set from headless measurements).
//                                          Comb   Body   Exh    Int    Turbo  WG     Inj    Pump   Mech   Start
constexpr float kScale[kNumComponents] = { 0.7f,  1.4f,  0.6f,  0.5f,  2.5f,  1.5f,  0.35f, 0.8f,  0.7f,  0.8f };

// Listener position mix: engine bay, behind the tailpipe, in the cabin.
// The cabin hears the body boom more than anything else: below ~100 Hz the closed cabin
// acts as a pressure chamber driven by the floor and bulkhead.
constexpr float kListenerMix[3][kNumComponents] = {
    { 1.00f, 0.80f, 0.50f, 0.60f, 0.90f, 0.80f, 1.00f, 0.70f, 0.80f, 1.00f },
    { 0.25f, 0.45f, 1.00f, 0.15f, 0.35f, 0.40f, 0.08f, 0.08f, 0.10f, 0.30f },
    { 0.45f, 1.30f, 0.50f, 0.55f, 0.35f, 0.25f, 0.15f, 0.10f, 0.15f, 0.50f },
};

inline float wrap720(double a)
{
    a = std::fmod(a, 720.0);
    if (a < 0.0) a += 720.0;
    return (float) a;
}

inline bool crossed(float prev, float cur, float ev)
{
    ev = wrap720(ev);
    if (cur >= prev) return prev < ev && ev <= cur;
    return ev > prev || ev <= cur; // wrapped through 720
}

inline float sq(float x) { return x * x; }
inline float panL(float p) { return std::sqrt(0.5f * (1.0f - p)); }
inline float panR(float p) { return std::sqrt(0.5f * (1.0f + p)); }
inline float sinCycle(double ph) { return std::sin(dsp::kTwoPi * (float) (ph - std::floor(ph))); }
} // namespace

const char* EngineSound::componentName(int c)
{
    static const char* names[kNumComponents] = {
        "Combustion / block", "Body / mounts (low end)", "Exhaust", "Intake", "Turbo", "Wastegate / N75",
        "Injectors", "Fuel pump", "Valvetrain / belt", "Starter"
    };
    return (c >= 0 && c < kNumComponents) ? names[c] : "";
}

EngineSound::EngineSound(Simulator& s) : sim(s)
{
    for (int i = 0; i < kNumComponents; ++i)
    {
        gain[i].store(1.0f);
        mute[i].store(false);
        solo[i].store(false);
        level[i].store(0.0f);
    }
}

void EngineSound::prepare(double sampleRate)
{
    fs = (float) sampleRate;

    thumpLp.setLowpass(220, 0.7f, fs);
    thumpHp.setHighpass(25, 0.7f, fs);

    turbineLp.setCutoff(550, fs);
    dpfLp.setCutoff(900, fs);
    exhNoiseBp.setBandpass(700, 0.7f, fs);
    pipe.init(8192);
    pipeLoopLp.setCutoff(2500, fs);
    exhHp.setHighpass(16, 0.7f, fs);
    // Low-frequency path of the exhaust: the volume-velocity pulses themselves, which dominate
    // close to the tailpipe and under the car (ground and body reflections), not just their derivative.
    exhLowLp.setLowpass(160, 0.7f, fs);
    exhLowHp.setHighpass(14, 0.7f, fs);

    helmholtz.setBandpass(140, 3.0f, fs);
    runner.setBandpass(450, 5.0f, fs);
    intakeLp.setLowpass(900, 0.7f, fs);
    intakeHiss.setBandpass(1600, 0.9f, fs);
    intakeLowLp.setLowpass(130, 0.7f, fs);
    intakeLowHp.setHighpass(16, 0.7f, fs);

    // Body / mounts: the mounts pass everything above the rigid-body modes (~10-14 Hz) into the
    // body; the floor, bulkhead and cabin air respond below ~200 Hz. Boom/panel modes are per engine.
    bodyHpA.setHighpass(13, 0.7f, fs);
    bodyHpB.setHighpass(13, 0.7f, fs);
    bodyLp.setLowpass(190, 0.6f, fs);

    jitterLp.setCutoff(3, fs);
    turbineWhoosh.setBandpass(600, 0.8f, fs);
    surgeBp.setBandpass(900, 1.0f, fs);

    wgHissBp.setBandpass(2800, 0.9f, fs);
    {
        const float f[5] = { 1850, 3120, 4470, 6230, 8900 };
        const float t[5] = { 0.08f, 0.06f, 0.05f, 0.035f, 0.025f };
        const float g[5] = { 0.7f, 1.0f, 0.8f, 0.6f, 0.4f };
        wgRattle.set(f, t, g, fs);
    }
    {
        const float f[3] = { 1650, 2950, 4800 };
        const float t[3] = { 0.006f, 0.005f, 0.004f };
        const float g[3] = { 1.0f, 0.8f, 0.5f };
        n75Bank.set(f, t, g, fs);
    }
    {
        const float f[3] = { 2200, 3700, 5900 };
        const float t[3] = { 0.012f, 0.009f, 0.006f };
        const float g[3] = { 1.0f, 0.8f, 0.5f };
        pumpBank.set(f, t, g, fs);
    }
    pumpBodyA.setBandpass(1300, 3.0f, fs);
    pumpBodyB.setBandpass(2600, 4.0f, fs);
    liftBrushBp.setBandpass(2500, 1.2f, fs);
    liftLp.setCutoff(2200, fs);
    {
        const float f[3] = { 2400, 3900, 6100 };
        const float t[3] = { 0.012f, 0.008f, 0.005f };
        const float g[3] = { 1.0f, 0.7f, 0.4f };
        valveBank.set(f, t, g, fs);
    }
    starterBp.setBandpass(1100, 0.9f, fs);
    {
        const float f[4] = { 110, 340, 900, 2100 };
        const float t[4] = { 0.12f, 0.08f, 0.05f, 0.03f };
        const float g[4] = { 1.0f, 0.8f, 0.5f, 0.3f };
        clunkBank.set(f, t, g, fs);
    }
    cabinL.setLowpass(750, 0.7f, fs);
    cabinR.setLowpass(750, 0.7f, fs);
    dcL.setCutoff(7, fs);
    dcR.setCutoff(7, fs);

    configuredEngine = -1;
    configureEngine();
    updateFilters();
}

void EngineSound::configureEngine()
{
    const EngineSpec& sp = sim.tune.spec();
    configuredEngine = sim.tune.engineIndex();
    nCyl = sp.cylinders;

    // Firing TDC of each cylinder in the 720-degree cycle, from the firing order.
    for (int k = 0; k < nCyl; ++k) cylOffset[sp.firingOrder[k]] = 720.0f * (float) k / (float) nCyl;
    // Stereo position follows the cylinder's place along the block.
    for (int c = 0; c < nCyl; ++c) cylPan[c] = -0.6f + 1.2f * (float) c / (float) std::max(1, nCyl - 1);

    const float bf[6] = { 820, 1390, 2270, 3150, 4620, 6380 };
    const float bt[6] = { 0.045f, 0.035f, 0.028f, 0.022f, 0.016f, 0.011f };
    const float bg[6] = { 0.6f, 0.8f, 1.0f, 0.8f, 0.6f, 0.4f };
    blockL.set(bf, bt, bg, fs, sp.blockFreqScale);
    blockR.set(bf, bt, bg, fs, sp.blockFreqScale * 1.06f);

    for (int c = 0; c < kCylinders; ++c)
    {
        const float f[4] = { 3150, 5320, 7740, 11200 };
        const float t[4] = { 0.025f, 0.018f, 0.012f, 0.008f };
        const float g[4] = { 0.7f, 1.0f, 0.8f, 0.5f };
        const float mid = 0.5f * (float) (nCyl - 1);
        injBank[c].set(f, t, g, fs, 1.0f + 0.03f * ((float) c - mid) / std::max(mid, 1.0f));
    }

    bodyBoom.setBandpass(sp.bodyBoomHz, 2.2f, fs);
    bodyPanel.setBandpass(sp.bodyBoomHz * 1.85f, 3.0f, fs);

    for (auto& v : exhAmp) v = 0;
    for (auto& v : intakeAmp) v = 0;
    for (auto& v : fuelAmp) v = 0;
    for (auto& v : combEnv) v = 0;
}

void EngineSound::updateFilters()
{
    const EngineState& s = sim.engineState();
    const Tune& t = sim.tune;

    // Exhaust muffler character
    switch (t.muffler->choice())
    {
        case 0: muffA.setLowpass(400, 0.7f, fs); muffRes.setBandpass(110, 2.0f, fs); break;
        case 1: muffA.setLowpass(1500, 0.8f, fs); muffRes.setBandpass(140, 2.0f, fs); break;
        default: muffA.setLowpass(6000, 0.7f, fs); muffRes.setBandpass(160, 1.5f, fs); break;
    }

    // Exhaust pipe round-trip delay follows gas temperature (speed of sound).
    const float tPipe = 300.0f + 0.5f * std::max(0.0f, s.egtK - 300.0f);
    const float c = std::sqrt(1.33f * 287.0f * tPipe);
    exhPipeDelay = std::clamp(2.0f * 3.0f / c * fs, 2.0f, 8000.0f);

    // Compressor hiss rises in pitch with shaft speed.
    compHiss.setBandpass(1200.0f + 3500.0f * std::min(1.2f, s.turboRpm / 200000.0f), 1.2f, fs);
}

void EngineSound::renderSample(Out* o)
{
    sim.step(1.0 / fs);
    const EngineState& s = sim.engineState();
    const EcuOutputs& e = sim.ecuOut();
    const Tune& t = sim.tune;
    const float* cylFuel = sim.engineModel().cylFuel;
    const EngineSpec& sp = t.spec();

    const float rpm = s.rpm;
    const float msToDeg = rpm * 6.0e-3f; // crank degrees per millisecond
    const double thetaDeg = s.theta * 180.0 / kPi;
    const bool fueling = e.fuelEnabled && s.iqActual > 0.05f;
    const float rail01 = std::clamp(s.railBar / 1800.0f, 0.0f, 1.0f);
    const bool wastegateTurbo = t.turboType->choice() == 1;
    const float combDecay = std::exp(-1.0f / (0.006f * fs));
    const float injDecay = std::exp(-1.0f / (0.0002f * fs));

    float exhSrc = 0, intSrc = 0, gasSrc = 0, bodySrc = 0;
    float blockExcL = 0, blockExcR = 0, valveExc = 0, rattleExc = 0;
    float injExc[kCylinders] {};

    auto trigInj = [&](int c, float amp) { injExc[c] += amp; injEnv[c] += amp; };

    // ---- Crank-angle events and per-cylinder pressure waveforms --------------------------
    for (int c = 0; c < nCyl; ++c)
    {
        const float p = wrap720(prevThetaDeg - cylOffset[c]);
        const float a = wrap720(thetaDeg - cylOffset[c]);

        if (rpm > 1.0f)
        {
            if (fueling)
            {
                const float injAmp = 0.6f + 0.4f * rail01;
                const float soiA = 720.0f - e.soiDeg;
                if (e.pilotOn && s.iqPilot > 0.0f)
                {
                    const float pilotA = soiA - e.pilotSepDeg;
                    if (crossed(p, a, pilotA)) trigInj(c, 0.8f * injAmp);
                    if (crossed(p, a, pilotA + e.pilotDurUs * rpm * 6.0e-6f)) trigInj(c, 0.6f * injAmp);
                }
                if (crossed(p, a, soiA)) trigInj(c, injAmp);
                if (crossed(p, a, soiA + e.mainDurDeg)) trigInj(c, 0.75f * injAmp);

                if (crossed(p, a, soiA + s.idDeg)) // start of combustion
                {
                    const float q = s.iqActual * cylFuel[c] * (1.0f + 0.04f * rnd.next());
                    const float knock = (s.premix * (0.4f + q / 15.0f) + 0.04f * q / 15.0f) * (s.pMax / 120.0f);
                    blockExcL += knock * panL(cylPan[c]);
                    blockExcR += knock * panR(cylPan[c]);
                    combEnv[c] = q / 30.0f;
                    fuelAmp[c] = q / 30.0f * s.burnFrac;
                }
            }
            if (crossed(p, a, 700.0f) && !fueling) fuelAmp[c] = 0.0f;

            if (crossed(p, a, kEVO))
            {
                exhAmp[c] = (0.25f * s.pIm + 0.035f * s.iqActual * cylFuel[c] * s.burnFrac * (1.0f + 0.03f * (s.ca50 - 7.0f)))
                          * (1.0f + 0.05f * rnd.next());
                // A wastegate flap that is barely open gets slapped by each exhaust pulse.
                if (wastegateTurbo && s.wgOpen > 0.003f && s.wgOpen < 0.15f && rnd.uni() < 0.7f)
                    rattleExc += exhAmp[c] * (0.5f + 0.5f * rnd.uni()) * std::min(1.0f, s.pExh - 1.0f);
            }
            if (crossed(p, a, kIVO)) intakeAmp[c] = s.mafMg / 600.0f * (1.0f + 0.03f * rnd.next());
            if (crossed(p, a, kEVC) || crossed(p, a, kIVC)) valveExc += (0.3f + rpm / 3000.0f) * (0.8f + 0.4f * rnd.uni());
        }

        // Exhaust blowdown: sharp rise as the valve cracks open, then decay. The pulse reaches the
        // turbine after this cylinder's runner delay, at this runner's strength.
        const float xe = a - kEVO - sp.runnerDelayMs[c] * msToDeg;
        if (xe >= 0.0f && xe < 220.0f)
            exhSrc += exhAmp[c] * sp.runnerGain[c] * (1.0f - std::exp(-xe / 6.0f)) * std::exp(-xe / 40.0f) / 0.64f;
        // Intake suction through the intake stroke.
        const float xi = a - kIVO;
        if (xi >= 0.0f && xi < 200.0f) intSrc += intakeAmp[c] * sq(std::sin((float) kPi * xi / 200.0f));
        // Cylinder pressure (compression + combustion) as felt by the block.
        const float ad = a > 360.0f ? a - 720.0f : a;
        const float compression = 0.5f * s.pIm * std::exp(-sq(ad / 35.0f));
        gasSrc += compression + fuelAmp[c] * std::exp(-sq((ad - 12.0f) / 22.0f));
        // Torque kick on the block: compression and expansion largely cancel in the net torque, while
        // the combustion pulse is sharp (premixed burn), so it carries firing harmonics up to ~200 Hz.
        bodySrc += 0.2f * compression + fuelAmp[c] * std::exp(-sq((ad - 10.0f) / 13.0f));

        // Diffusion-burn roar: noise shaped by a short decay after start of combustion.
        const float roar = noise.next() * combEnv[c] * 0.12f;
        blockExcL += roar * panL(cylPan[c]);
        blockExcR += roar * panR(cylPan[c]);
        combEnv[c] *= combDecay;
    }
    prevThetaDeg = thetaDeg;

    // ---- Combustion / block -----------------------------------------------------------------
    {
        if (!gasPrimed) { prevGas = gasSrc; gasPrimed = true; }
        const float dg = (gasSrc - prevGas) * fs * 0.003f;
        prevGas = gasSrc;
        // Derivative grows with rpm; partly compensate so idle is not buried under load.
        const float th = thumpHp.process(thumpLp.process(dg)) * 0.5f / std::sqrt(std::max(rpm, 300.0f) / 800.0f);
        o[CompCombustion].l = blockL.process(blockExcL) + th;
        o[CompCombustion].r = blockR.process(blockExcR) + th;
    }

    // ---- Body / mounts: structure-borne low end -------------------------------------------
    {
        // The cylinder-pressure torque pulses react on the block and rock it on its mounts.
        // gasSrc is not differentiated here: below the body's modes the floor moves with the force.
        // A stationary crank holds a static load: nothing to hear. Fade in with crank speed.
        const float torqueReaction = bodySrc * std::min(1.0f, rpm / 80.0f);
        // Inertial shaking: an inline-4 has a 2nd-order vertical force, an inline-5 free 1st- and
        // 2nd-order rocking couples. Both grow with the square of engine speed.
        const float th = (float) s.theta;
        const float w2 = sq(rpm / 4000.0f);
        const float inertial = w2 * (sp.primaryCouple * std::cos(th + 0.6f) + sp.secondaryForce * std::cos(2.0f * th));
        const float f = bodyHpB.process(bodyHpA.process(torqueReaction * 0.6f + inertial * 0.35f));
        const float v = bodyLp.process(f) * 0.35f + bodyBoom.process(f) * 1.1f + bodyPanel.process(f) * 0.5f;
        o[CompBody].l = v * 0.95f;
        o[CompBody].r = v * 1.05f;
    }

    // ---- Exhaust ---------------------------------------------------------------------------
    {
        const float bypass = s.exhKgS > 1.0e-4f ? s.wastegateKgS / s.exhKgS : 0.0f;
        const float x = turbineLp.lp(exhSrc) * (1.0f - bypass) * 0.8f + exhSrc * bypass;
        float y = (x - prevExh) * fs * 0.002f;
        prevExh = x;
        // Undifferentiated pulse stream below ~160 Hz: the "chuff" at the firing frequency.
        y += exhLowHp.process(exhLowLp.process(x)) * 0.9f;
        y += exhNoiseBp.process(noise.next()) * std::pow(s.exhKgS / 0.1f, 1.3f) * (0.3f + 0.7f * std::min(1.0f, exhSrc)) * 0.5f;
        if (t.dpfFitted->on()) y = dpfLp.lp(y) * 0.7f;

        const float fb = pipeLoopLp.lp(pipe.read(exhPipeDelay));
        const float w = y - 0.5f * fb; // open end reflects inverted
        pipe.write(w);
        const float resMix = t.muffler->choice() == 0 ? 0.6f : 0.3f;
        const float m = exhHp.process(muffA.process(w) + resMix * muffRes.process(w));
        o[CompExhaust].l = m * 0.45f;
        o[CompExhaust].r = m * 0.55f;
    }

    // ---- Intake -----------------------------------------------------------------------------
    {
        const float d = (intSrc - prevIntake) * fs * 0.002f;
        prevIntake = intSrc;
        // Induction roar: suction pulses through the airbox (Helmholtz) and runner resonances.
        const float y = intakeLp.process(helmholtz.process(d) + 0.5f * runner.process(d)) * 2.5f
                      + intakeLowHp.process(intakeLowLp.process(intSrc)) * 0.3f; // suction pulsing at the firing rate
        const float hiss = intakeHiss.process(noise2.next()) * std::pow(s.airKgS / 0.1f, 1.3f) * 0.3f;
        const float v = y + hiss;
        o[CompIntake].l = v * panL(-0.3f);
        o[CompIntake].r = v * panR(-0.3f);
    }

    // ---- Turbo ------------------------------------------------------------------------------
    {
        const float spd = s.turboRpm / 200000.0f;
        const float jit = jitterLp.lp(noise2.next());
        const float shaftHz = s.turboRpm / 60.0f * (1.0f + 0.15f * jit);
        turboPhase += shaftHz / fs;
        if (turboPhase > 1000.0) turboPhase -= 1000.0;

        const float load = std::clamp(s.compressorPower / 12000.0f, 0.0f, 1.0f);
        const float a2 = 0.3f * spd * spd + 0.7f * load;
        const float am = 0.75f + 0.25f * std::clamp(exhSrc, 0.0f, 2.0f);
        const float tone = 0.3f * sinCycle(turboPhase) + sinCycle(2.0 * turboPhase) + 0.25f * sinCycle(3.0 * turboPhase);
        const float bladeHz = shaftHz * 12.0f;
        const float blade = bladeHz < 17000.0f ? sinCycle(12.0 * turboPhase) * 0.15f * spd * (1.0f - bladeHz / 17000.0f) : 0.0f;
        float v = (tone * a2 + blade) * am * 0.15f;

        v += compHiss.process(noise.next()) * (s.airKgS / 0.1f) * std::max(0.0f, s.compressorPR - 0.9f) * 0.25f;
        v += turbineWhoosh.process(noise2.next()) * std::pow(s.turbineKgS / 0.1f, 1.5f) * 0.15f;

        if (s.surge > 0.0f) // compressor surge: flow reversals at ~11 Hz
        {
            surgePhase += 11.0f / fs;
            if (surgePhase >= 1.0f) surgePhase -= 1.0f;
            v += surgeBp.process(noise.next()) * std::exp(-surgePhase * 7.0f) * s.surge * 0.8f;
        }
        o[CompTurbo].l = v * panL(0.3f);
        o[CompTurbo].r = v * panR(0.3f);
    }

    // ---- Wastegate & N75 boost solenoid --------------------------------------------------
    {
        float v = 0.0f;
        if (wastegateTurbo)
        {
            v += wgHissBp.process(noise2.next()) * std::pow(std::max(0.0f, s.wastegateKgS) / 0.05f, 1.2f)
               * std::sqrt(std::max(0.0f, s.pExh - s.pPostTurbine)) * (0.5f + 0.5f * std::clamp(exhSrc, 0.0f, 1.5f)) * 0.08f;
        }
        v += wgRattle.process(rattleExc * 0.12f);

        float exc = 0.0f;
        const float duty = s.actuatorDuty;
        if (e.running && duty > 0.02f && duty < 0.98f)
        {
            n75Phase += t.n75Freq->get() / fs;
            if (n75Phase >= 1.0f) { n75Phase -= 1.0f; exc += 0.3f; n75High = true; }
            if (n75High && n75Phase >= duty) { exc += 0.2f; n75High = false; }
        }
        v += n75Bank.process(exc) * 0.3f;
        o[CompWastegate].l = v * panL(0.4f);
        o[CompWastegate].r = v * panR(0.4f);
    }

    // ---- Injectors: solenoid armature click on opening and closing -------------------------
    {
        float l = 0, r = 0;
        for (int c = 0; c < nCyl; ++c)
        {
            const float exc = injExc[c] + injEnv[c] * noise.next() * 0.5f;
            injEnv[c] *= injDecay;
            const float v = injBank[c].process(exc);
            l += v * panL(cylPan[c] * 0.7f);
            r += v * panR(cylPan[c] * 0.7f);
        }
        o[CompInjectors].l = l;
        o[CompInjectors].r = r;
    }

    // ---- Fuel pump --------------------------------------------------------------------------
    {
        // High-pressure pump: plunger strokes per crank revolution come from the engine's pump layout.
        const float prevShape = std::pow(std::sin((float) kPi * pumpPhase), 4.0f);
        pumpPhase += rpm / 60.0f * sp.pumpDriveRatio * (float) sp.pumpPlungers / fs;
        float click = 0.0f;
        if (pumpPhase >= 1.0f)
        {
            pumpPhase -= 1.0f;
            click = (0.15f + 0.85f * s.meteringValve) * (0.3f + 0.7f * rail01);
        }
        const float shape = std::pow(std::sin((float) kPi * pumpPhase), 4.0f);
        const float d = (shape - prevShape) * fs * 0.003f * (0.2f + s.meteringValve) * rail01;
        float v = pumpBank.process(click) * 0.5f + pumpBodyA.process(d) + 0.6f * pumpBodyB.process(d);

        // Metering valve PWM whine.
        if (e.running)
        {
            mpropPhase += 185.0f / fs;
            if (mpropPhase >= 1.0f) mpropPhase -= 1.0f;
            float sqw = 0.0f;
            for (int k = 1; k <= 7; k += 2) sqw += std::sin(dsp::kTwoPi * (float) k * mpropPhase) / (float) k;
            v += sqw * 0.02f;
        }

        // Electric in-tank lift pump: motor hum, commutator whine and brush noise.
        if (s.liftPump > 0.001f)
        {
            liftPhase += 75.0f / fs;
            if (liftPhase >= 1.0f) liftPhase -= 1.0f;
            const float comm = std::sin(dsp::kTwoPi * 8.0f * liftPhase);
            const float tone = 0.5f * comm + 0.4f * std::sin(dsp::kTwoPi * liftPhase);
            const float brush = liftBrushBp.process(noise2.next()) * (0.6f + 0.4f * comm);
            v += liftLp.lp(0.6f * tone + 0.8f * brush) * s.liftPump * 0.2f;
        }
        o[CompFuelPump].l = v * panL(-0.5f);
        o[CompFuelPump].r = v * panR(-0.5f);
    }

    // ---- Valvetrain and timing belt ----------------------------------------------------------
    {
        beltPhase += rpm / 60.0f * sp.beltTeeth / fs;
        if (beltPhase > 1000.0) beltPhase -= 1000.0;
        const float v = valveBank.process(valveExc * 0.3f) + sinCycle(beltPhase) * 0.02f * sq(rpm / 4000.0f);
        o[CompMechanical].l = v;
        o[CompMechanical].r = v;
    }

    // ---- Starter motor ------------------------------------------------------------------------
    {
        const bool engaged = s.cranking;
        float clunk = 0.0f;
        if (engaged != starterWas) { clunk = engaged ? 1.0f : 0.6f; starterWas = engaged; }
        starterEnv += ((engaged ? 1.0f : 0.0f) - starterEnv) * std::min(1.0f, 1.0f / (0.03f * fs));

        float v = clunkBank.process(clunk) * 0.5f;
        if (starterEnv > 0.001f)
        {
            const float meshHz = rpm / 60.0f * 135.0f + (engaged ? 40.0f : 0.0f); // ring gear teeth
            starterPhase += meshHz / fs;
            if (starterPhase > 11000.0) starterPhase -= 11000.0;
            float saw = 0.0f;
            for (int k = 1; k <= 6; ++k) saw += sinCycle((double) k * starterPhase) / (float) k;
            const float hum = sinCycle(starterPhase / 11.0); // motor armature, 11-tooth pinion
            v += (starterBp.process(saw) * 0.5f + hum * 0.3f + noise2.next() * 0.05f) * starterEnv;
        }
        o[CompStarter].l = v * panL(-0.4f);
        o[CompStarter].r = v * panR(-0.4f);
    }

    for (int k = 0; k < kNumComponents; ++k) { o[k].l *= kScale[k]; o[k].r *= kScale[k]; }
}

void EngineSound::render(float* left, float* right, int numSamples)
{
    bool anySolo = false;
    float g[kNumComponents];
    for (int k = 0; k < kNumComponents; ++k) anySolo |= solo[k].load(std::memory_order_relaxed);
    const int lis = std::clamp(listener.load(std::memory_order_relaxed), 0, 2);
    for (int k = 0; k < kNumComponents; ++k)
    {
        const bool audible = !mute[k].load(std::memory_order_relaxed) && (!anySolo || solo[k].load(std::memory_order_relaxed));
        g[k] = audible ? gain[k].load(std::memory_order_relaxed) * kListenerMix[lis][k] : 0.0f;
    }
    const float m = master.load(std::memory_order_relaxed);
    if (sim.tune.engineIndex() != configuredEngine) configureEngine();

    Out o[kNumComponents];
    for (int i = 0; i < numSamples; ++i)
    {
        if (++filterCounter >= 256) { filterCounter = 0; updateFilters(); }
        for (auto& x : o) x = Out {};
        renderSample(o);

        float l = 0, r = 0;
        for (int k = 0; k < kNumComponents; ++k)
        {
            l += o[k].l * g[k];
            r += o[k].r * g[k];
            const float e2 = 0.5f * (o[k].l * o[k].l + o[k].r * o[k].r);
            meterAcc[k] += e2;
            energy[k] += e2;
        }
        ++energyCount;
        if (lis == (int) Listener::Cabin) { l = cabinL.process(l) * 1.6f; r = cabinR.process(r) * 1.6f; }
        left[i] = dsp::softClip(dcL.process(l) * m);
        right[i] = dsp::softClip(dcR.process(r) * m);
    }

    meterCount += numSamples;
    if (meterCount >= (int) (fs / 30.0f))
    {
        for (int k = 0; k < kNumComponents; ++k)
        {
            level[k].store(std::sqrt(meterAcc[k] / (float) meterCount), std::memory_order_relaxed);
            meterAcc[k] = 0;
        }
        meterCount = 0;
    }
}

} // namespace ds
