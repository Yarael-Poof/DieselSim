// Headless driver for the simulation core.
//   dieselsim_headless table            steady-state full-load table on a virtual dyno
//   dieselsim_headless render out.wav   scripted drive scenario rendered to a WAV file
//   dieselsim_headless sweep            dyno sweep, as the GUI would run it

#include "audio/EngineSound.h"
#include "core/Simulator.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

using namespace ds;

namespace {
constexpr double kFs = 48000.0;

// NaN/inf test on the bit pattern: /fp:fast lets the compiler assume std::isfinite is always true.
bool notFinite(float x)
{
    uint32_t u;
    std::memcpy(&u, &x, sizeof u);
    return (u & 0x7f800000u) == 0x7f800000u;
}
int gEngine = 0; // --engine=<index or id>
int gSolo = -1;   // --solo=<component>: render one sound component only

void run(Simulator& sim, double seconds)
{
    const long n = (long) (seconds * kFs);
    for (long i = 0; i < n; ++i) sim.step(1.0 / kFs);
}

bool startEngine(Simulator& sim)
{
    sim.ignition = true;
    run(sim, 1.0);
    sim.starter = true;
    for (int i = 0; i < 300 && !sim.ecuOut().running; ++i) run(sim, 0.01);
    sim.starter = false;
    run(sim, 3.0);
    return sim.ecuOut().running;
}

void printHeader()
{
    std::printf("%6s %7s %6s %6s %6s %6s %6s %6s %6s %6s %6s %6s %6s %6s %6s %6s %s\n",
                "rpm", "torque", "kW", "PS", "IQ", "MAF", "lambda", "boost", "target", "rail", "EGT_C", "turbo_k", "duty",
                "pMax", "smoke", "SOI", "limiter");
}

void printRow(const Simulator& sim, float torque)
{
    const EngineState& s = sim.engineState();
    const EcuOutputs& e = sim.ecuOut();
    const float kw = torque * s.rpm * 6.2831853f / 60.0f / 1000.0f;
    std::printf("%6.0f %7.1f %6.1f %6.1f %6.1f %6.0f %6.2f %6.2f %6.2f %6.0f %6.0f %6.0f %6.2f %6.0f %6.1f %6.1f %s%s\n",
                s.rpm, torque, kw, kw * 1.3596f, s.iqActual, s.mafMg, s.lambda, s.pIm - 1.013f, e.boostTarget / 1000.0f - 1.013f,
                s.railBar, s.egtK - 273.15f, s.turboRpm / 1000.0f, s.actuatorDuty, s.pMax, s.smoke, e.soiDeg,
                limiterName(e.limiter), e.limp ? "  [LIMP]" : "");
}

int table()
{
    Tune tune;
    tune.applyEngine(gEngine);
    Simulator sim(tune);
    if (!startEngine(sim)) { std::printf("Engine failed to start\n"); return 1; }

    std::printf("Idle (free, pedal 0):\n");
    printHeader();
    printRow(sim, sim.engineState().tBrake);

    std::printf("\nFull load, dyno holding speed:\n");
    printHeader();
    sim.loadMode = (int) LoadMode::DynoHold;
    for (float r = 1000.0f; r <= 4750.0f; r += 250.0f)
    {
        sim.dynoTargetRpm = r;
        sim.pedal = 100.0f;
        run(sim, 4.0);
        printRow(sim, sim.measuredTorque());
    }

    std::printf("\nPart load 30%% pedal:\n");
    printHeader();
    for (float r = 1500.0f; r <= 3500.0f; r += 1000.0f)
    {
        sim.dynoTargetRpm = r;
        sim.pedal = 30.0f;
        run(sim, 4.0);
        printRow(sim, sim.measuredTorque());
    }

    std::printf("\nFree rev transient (pedal 100%% for 1.5 s from idle):\n");
    sim.loadMode = (int) LoadMode::Free;
    sim.pedal = 0.0f;
    run(sim, 4.0);
    printHeader();
    sim.pedal = 100.0f;
    for (int i = 0; i < 6; ++i) { run(sim, 0.25); printRow(sim, sim.engineState().tBrake); }
    sim.pedal = 0.0f;
    for (int i = 0; i < 8; ++i) { run(sim, 0.25); printRow(sim, sim.engineState().tBrake); }
    return 0;
}

void writeWav(const std::string& path, const std::vector<float>& l, const std::vector<float>& r)
{
    std::ofstream f(path, std::ios::binary);
    const uint32_t n = (uint32_t) l.size(), dataBytes = n * 4, sr = (uint32_t) kFs, byteRate = sr * 4;
    const uint16_t ch = 2, bits = 16, align = 4, fmt = 1;
    const uint32_t riff = 36 + dataBytes, fmtLen = 16;
    f.write("RIFF", 4); f.write((const char*) &riff, 4); f.write("WAVE", 4);
    f.write("fmt ", 4); f.write((const char*) &fmtLen, 4); f.write((const char*) &fmt, 2); f.write((const char*) &ch, 2);
    f.write((const char*) &sr, 4); f.write((const char*) &byteRate, 4); f.write((const char*) &align, 2); f.write((const char*) &bits, 2);
    f.write("data", 4); f.write((const char*) &dataBytes, 4);
    for (uint32_t i = 0; i < n; ++i)
    {
        const int16_t a = (int16_t) std::lround(std::fmax(-1.0f, std::fmin(1.0f, l[i])) * 32767.0f);
        const int16_t b = (int16_t) std::lround(std::fmax(-1.0f, std::fmin(1.0f, r[i])) * 32767.0f);
        f.write((const char*) &a, 2); f.write((const char*) &b, 2);
    }
}

// Octave-ish band levels of the final mix, for checking spectral balance without a plotting tool.
struct BandMeter
{
    static constexpr int kBands = 5;
    static const char* name(int b)
    {
        static const char* n[kBands] = { "<50", "50-120", "120-400", "400-2k", ">2k" };
        return n[b];
    }
    dsp::Biquad f[kBands][4];
    double e[kBands] {};
    long long n = 0;

    void prepare(float fs)
    {
        const float edges[kBands - 1] = { 50, 120, 400, 2000 };
        for (int b = 0; b < kBands; ++b)
        {
            // 4th-order Linkwitz-Riley-ish band: two HP at the lower edge, two LP at the upper edge.
            for (int k = 0; k < 2; ++k)
            {
                if (b > 0) f[b][k].setHighpass(edges[b - 1], 0.7071f, fs); // identity biquad otherwise
                if (b < kBands - 1) f[b][2 + k].setLowpass(edges[b], 0.7071f, fs);
            }
        }
    }
    void process(float x)
    {
        for (int b = 0; b < kBands; ++b)
        {
            float y = x;
            for (auto& q : f[b]) y = q.process(y);
            e[b] += (double) y * y;
        }
        ++n;
    }
    void reset() { for (auto& v : e) v = 0; n = 0; }
    double db(int b) const { return 10.0 * std::log10(std::max(1e-12, e[b] / std::max(1LL, n))); }
};

int render(const std::string& path, int listener, int turbo)
{
    Tune tune;
    tune.applyEngine(gEngine);
    tune.turboType->set((float) turbo);
    Simulator sim(tune);
    EngineSound snd(sim);
    snd.prepare(kFs);
    snd.listener = listener;
    if (gSolo >= 0 && gSolo < kNumComponents) snd.solo[gSolo] = true;

    std::vector<float> L, R;
    float peak = 0.0f;
    BandMeter bands;
    bands.prepare((float) kFs);
    std::vector<std::string> bandRows;
    auto seg = [&](const char* name, double seconds) {
        float segPeak = 0.0f;
        for (auto& e : snd.energy) e = 0;
        snd.energyCount = 0;
        bands.reset();
        const int block = 480;
        const long blocks = (long) (seconds * kFs / block);
        std::vector<float> bl(block), br(block);
        for (long b = 0; b < blocks; ++b)
        {
            snd.render(bl.data(), br.data(), block);
            for (int i = 0; i < block; ++i)
            {
                L.push_back(bl[(size_t) i]); R.push_back(br[(size_t) i]);
                bands.process(0.5f * (bl[(size_t) i] + br[(size_t) i]));
                peak = std::fmax(peak, std::fmax(std::fabs(bl[(size_t) i]), std::fabs(br[(size_t) i])));
                segPeak = std::fmax(segPeak, std::fmax(std::fabs(bl[(size_t) i]), std::fabs(br[(size_t) i])));
                if (notFinite(bl[(size_t) i]) || notFinite(br[(size_t) i])) { std::printf("NaN in %s\n", name); std::exit(2); }
            }
        }
        for (int k = 0; k < kNumComponents; ++k)
            if (notFinite((float) snd.energy[k])) { std::printf("NaN in component %s during %s\n", EngineSound::componentName(k), name); std::exit(2); }
        const EngineState& s = sim.engineState();
        std::printf("%-22s rpm %5.0f  turbo %4.0fk  boost %5.2f |", name, s.rpm, s.turboRpm / 1000.0f, s.pIm - 1.013f);
        for (int k = 0; k < kNumComponents; ++k)
        {
            const double rms = std::sqrt(snd.energy[k] / std::max(1LL, snd.energyCount));
            std::printf(" %6.3f", rms);
        }
        std::printf("  %s faults=%u\n", limiterName(sim.ecuOut().limiter), sim.ecuOut().faults);

        char buf[256];
        int len = std::snprintf(buf, sizeof buf, "%-22s", name);
        for (int b = 0; b < BandMeter::kBands; ++b) len += std::snprintf(buf + len, sizeof buf - (size_t) len, " %8.1f", bands.db(b));
        std::snprintf(buf + len, sizeof buf - (size_t) len, "   %5.3f", segPeak);
        bandRows.emplace_back(buf);
    };

    std::printf("%-22s %40s |", "segment", "");
    for (int k = 0; k < kNumComponents; ++k) std::printf(" %6.6s", EngineSound::componentName(k));
    std::printf("\n");

    seg("silence", 0.3);
    sim.ignition = true;           seg("ignition/prime", 1.5);
    sim.starter = true;            seg("cranking", 1.2);
    sim.starter = false;           seg("catch + settle", 2.0);
                                   seg("idle", 3.0);
    sim.pedal = 100.0f;            seg("free rev", 0.8);
    sim.pedal = 0.0f;              seg("lift off", 1.5);
    sim.pedal = 60.0f;             seg("blip", 0.3);
    sim.pedal = 0.0f;              seg("back to idle", 2.0);
    sim.loadMode = (int) LoadMode::DynoHold;
    sim.dynoTargetRpm = 1800.0f;
    sim.pedal = 100.0f;            seg("full load 1800", 3.0);
    sim.dynoTargetRpm = 3500.0f;   seg("full load ramp 3500", 4.0);
    sim.pedal = 0.0f;
    sim.loadMode = (int) LoadMode::Free; seg("overrun to idle", 3.0);
    sim.ignition = false;          seg("shutdown", 2.0);

    std::printf("\nMix band levels, dBFS (mono sum):\n%-22s", "segment");
    for (int b = 0; b < BandMeter::kBands; ++b) std::printf(" %8s", BandMeter::name(b));
    std::printf("\n");
    for (const auto& row : bandRows) std::printf("%s\n", row.c_str());

    writeWav(path, L, R);
    std::printf("Wrote %s (%.1f s), peak %.3f\n", path.c_str(), (double) L.size() / kFs, peak);
    return 0;
}

int sweep()
{
    Tune tune;
    tune.applyEngine(gEngine);
    Simulator sim(tune);
    if (!startEngine(sim)) { std::printf("Engine failed to start\n"); return 1; }
    sim.cmdStartSweep.fetch_add(1);
    for (int i = 0; i < 4000 && (i < 10 || sim.loadMode.load() == (int) LoadMode::DynoSweep); ++i) run(sim, 0.01);
    DynoPoint p;
    std::printf("%6s %7s %6s %6s %6s %6s\n", "rpm", "Nm", "kW", "boost", "EGT", "lambda");
    int i = 0;
    while (sim.dynoPoints.pop(p))
        if (i++ % 5 == 0) std::printf("%6.0f %7.1f %6.1f %6.2f %6.0f %6.2f\n", p.rpm, p.torque, p.powerKw, p.boostBar, p.egtC, p.lambda);
    return 0;
}
} // namespace

int main(int argc, char** argv)
{
    // Pull out --engine=... wherever it appears, then parse the positional arguments.
    std::vector<char*> args;
    for (int i = 0; i < argc; ++i)
    {
        const std::string a = argv[i];
        if (a.rfind("--solo=", 0) == 0) { gSolo = std::atoi(a.c_str() + 7); continue; }
        if (a.rfind("--engine=", 0) == 0)
        {
            const std::string v = a.substr(9);
            const int byId = engineIndexById(v);
            gEngine = byId >= 0 ? byId : std::atoi(v.c_str());
            if (byId < 0 && (v.empty() || v.find_first_not_of("0123456789") != std::string::npos || gEngine >= engineCount()))
            {
                std::printf("Unknown engine \"%s\". Engines:\n", v.c_str());
                for (int e = 0; e < engineCount(); ++e) std::printf("  %d  %s  (%s)\n", e, engineSpec(e).id.c_str(), engineSpec(e).name.c_str());
                return 1;
            }
        }
        else args.push_back(argv[i]);
    }
    argc = (int) args.size();
    argv = args.data();
    std::printf("Engine: %s\n", engineSpec(gEngine).name.c_str());

    const std::string mode = argc > 1 ? argv[1] : "table";
    if (mode == "table") return table();
    if (mode == "sweep") return sweep();
    if (mode == "render") return render(argc > 2 ? argv[2] : "render.wav", argc > 3 ? std::atoi(argv[3]) : 0, argc > 4 ? std::atoi(argv[4]) : 0);
    std::printf("usage: dieselsim_headless [table | sweep | render out.wav [listener 0-2] [turbo 0=VNT 1=wastegate]] [--engine=N|id]\n");
    return 1;
}
