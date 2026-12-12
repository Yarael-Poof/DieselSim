#pragma once
#include "Engine.h"

#include <array>
#include <atomic>

namespace ds {

enum class LoadMode { Free = 0, DynoHold = 1, DynoSweep = 2 };

struct DynoPoint
{
    float rpm = 0, torque = 0, powerKw = 0, boostBar = 0, railBar = 0, egtC = 0, lambda = 0, smoke = 0, iq = 0;
    bool newRun = false; // first point of a new sweep
};

// Single-producer single-consumer ring buffer (audio thread -> GUI thread).
template <typename T, int N>
class SpscRing
{
public:
    bool push(const T& v)
    {
        const int h = head.load(std::memory_order_relaxed);
        const int next = (h + 1) % N;
        if (next == tail.load(std::memory_order_acquire)) return false;
        buf[(size_t) h] = v;
        head.store(next, std::memory_order_release);
        return true;
    }
    bool pop(T& v)
    {
        const int tl = tail.load(std::memory_order_relaxed);
        if (tl == head.load(std::memory_order_acquire)) return false;
        v = buf[(size_t) tl];
        tail.store((tl + 1) % N, std::memory_order_release);
        return true;
    }

private:
    std::array<T, N> buf {};
    std::atomic<int> head { 0 }, tail { 0 };
};

struct TelemetryFrame
{
    EngineState eng;
    EcuOutputs ecu;
    float pedal = 0, dynoTargetRpm = 0, dynoTorque = 0;
    int loadMode = 0, sweepPhase = 0;
    double time = 0;
};

class Simulator
{
public:
    explicit Simulator(Tune& t);
    void reset();
    void step(double dt); // called once per audio sample

    // ---- Controls (written by the GUI thread)
    std::atomic<float> pedal { 0.0f };            // 0..100
    std::atomic<bool> ignition { false }, starter { false };
    std::atomic<int> loadMode { 0 };
    std::atomic<float> dynoTargetRpm { 2000.0f };
    std::atomic<float> sweepStartRpm { 1250.0f }, sweepEndRpm { 4600.0f }, sweepRate { 300.0f };
    std::atomic<int> cmdStartSweep { 0 }, cmdClearFaults { 0 };

    // ---- Outputs
    const EngineState& engineState() const { return engine.state(); } // audio thread only
    const EcuOutputs& ecuOut() const { return ecu.out(); }            // audio thread only
    const Engine& engineModel() const { return engine; }
    bool readTelemetry(TelemetryFrame& f) const;                     // any thread
    float measuredTorque() const { return torqueLp; }                 // dyno reading, filtered
    SpscRing<DynoPoint, 4096> dynoPoints;
    Tune& tune;

private:
    void publishTelemetry();

    Ecu ecu;
    Engine engine;
    double time = 0, ecuTimer = 0, telemTimer = 0;
    float dynoI = 0, dynoTorque = 0, alphaLp = 0, prevOmega = 0, torqueLp = 0;
    int sweepPhase = 0; // 0 none, 1 settle, 2 ramp
    float sweepTimer = 0, sweepTarget = 0, nextRecordRpm = 0;
    bool firstPointPending = false;
    int lastSweepCmd = 0, lastClearCmd = 0;
    int activeEngine = -1;

    TelemetryFrame frame;
    std::atomic<unsigned> seq { 0 };
};

} // namespace ds
