#pragma once
// Procedural engine sound. Every component is synthesised from the simulated
// crank angle and engine state; nothing is sample playback.

#include "audio/Dsp.h"
#include "core/Simulator.h"

#include <atomic>

namespace ds {

enum Component
{
    CompCombustion = 0, // block-radiated combustion clatter and gas-force thump
    CompBody,           // structure-borne low end: torque reaction and shaking forces through mounts, body boom
    CompExhaust,
    CompIntake,
    CompTurbo,
    CompWastegate,      // wastegate flow/rattle and N75 solenoid
    CompInjectors,
    CompFuelPump,       // high-pressure pump, metering valve, electric lift pump
    CompMechanical,     // valvetrain, timing belt
    CompStarter,
    kNumComponents
};

enum class Listener { EngineBay = 0, Tailpipe = 1, Cabin = 2 };

class EngineSound
{
public:
    explicit EngineSound(Simulator& s);
    static const char* componentName(int c);

    void prepare(double sampleRate);
    // Steps the simulator once per sample and renders stereo audio.
    void render(float* left, float* right, int numSamples);

    // ---- Mixer (GUI thread writes)
    std::atomic<float> gain[kNumComponents];
    std::atomic<bool> mute[kNumComponents], solo[kNumComponents];
    std::atomic<int> listener { 0 };
    std::atomic<float> master { 0.5f };

    // ---- Meters (audio thread writes)
    std::atomic<float> level[kNumComponents];
    // Accumulated energy per component (headless analysis).
    double energy[kNumComponents] {};
    long long energyCount = 0;

private:
    struct Out { float l = 0, r = 0; };
    void renderSample(Out* o);
    void updateFilters();
    void configureEngine(); // per-engine geometry and resonances; audio thread

    Simulator& sim;
    float fs = 48000.0f;
    double prevThetaDeg = 0.0;
    int filterCounter = 0;

    // Engine layout (from the selected EngineSpec)
    int configuredEngine = -1, nCyl = 4;
    float cylOffset[kCylinders] {}, cylPan[kCylinders] {};

    dsp::Noise noise { 0x1234567u }, noise2 { 0xBADC0DEu }, rnd { 0x51ED270Bu };

    // Per-cylinder latched amplitudes
    float exhAmp[kCylinders] {}, intakeAmp[kCylinders] {}, fuelAmp[kCylinders] {}, combEnv[kCylinders] {};
    float injEnv[kCylinders] {};

    // Combustion / block
    dsp::ModalBank<6> blockL, blockR;
    dsp::Biquad thumpLp, thumpHp;
    float prevGas = 0;
    bool gasPrimed = false;

    // Body / mounts (low end)
    dsp::Biquad bodyHpA, bodyHpB, bodyLp, bodyBoom, bodyPanel;

    // Exhaust
    dsp::OnePole turbineLp, dpfLp;
    dsp::Biquad exhNoiseBp, muffA, muffB, muffRes, exhHp, exhLowLp, exhLowHp;
    dsp::DelayLine pipe;
    dsp::OnePole pipeLoopLp;
    float prevExh = 0, exhPipeDelay = 600;

    // Intake
    dsp::Biquad helmholtz, runner, intakeLp, intakeHiss, intakeLowLp, intakeLowHp;
    float prevIntake = 0;

    // Turbo
    double turboPhase = 0;
    dsp::OnePole jitterLp;
    dsp::Biquad compHiss, turbineWhoosh, surgeBp;
    float surgePhase = 0;

    // Wastegate / N75
    dsp::Biquad wgHissBp;
    dsp::ModalBank<5> wgRattle;
    dsp::ModalBank<3> n75Bank;
    float n75Phase = 0;
    bool n75High = false;

    // Injectors
    dsp::ModalBank<4> injBank[kCylinders];

    // Fuel pump
    float pumpPhase = 0, mpropPhase = 0, liftPhase = 0;
    dsp::ModalBank<3> pumpBank;
    dsp::Biquad pumpBodyA, pumpBodyB, liftBrushBp;
    dsp::OnePole liftLp;

    // Mechanical
    dsp::ModalBank<3> valveBank;
    double beltPhase = 0;

    // Starter
    double starterPhase = 0;
    float starterEnv = 0;
    bool starterWas = false;
    dsp::Biquad starterBp;
    dsp::ModalBank<4> clunkBank;

    // Output
    dsp::Biquad cabinL, cabinR;
    dsp::DcBlocker dcL, dcR;
    float meterAcc[kNumComponents] {};
    int meterCount = 0;
};

} // namespace ds
