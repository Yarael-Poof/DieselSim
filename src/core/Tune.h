#pragma once
// Calibration data: 2D/1D maps and scalar parameters.
// Cells and values are std::atomic<float> so the GUI thread can edit while the
// audio/simulation thread reads, without locks.

#include "EngineSpec.h"

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace ds {

struct Axis
{
    std::string name, unit;
    std::vector<float> points;

    int size() const { return (int) points.size(); }
    // Finds i, t so that v lies between points[i] and points[i+1] (clamped).
    void locate(float v, int& i, float& t) const;
};

class Map2D
{
public:
    Map2D(std::string id, std::string name, std::string unit, std::string description,
          Axis x, Axis y, float minV, float maxV, float step, int decimals);

    const std::string id, name, unit, description;
    const Axis x, y; // y has a single point for 1D curves
    const float minV, maxV, step;
    const int decimals;

    int nx() const { return x.size(); }
    int ny() const { return y.size(); }
    bool is1D() const { return ny() == 1; }

    float at(int ix, int iy) const { return cells[idx(ix, iy)].load(std::memory_order_relaxed); }
    void set(int ix, int iy, float v);
    float stock(int ix, int iy) const { return defaults[(size_t) idx(ix, iy)]; }

    float lookup(float xv, float yv = 0.0f) const;
    // Fractional cell coordinates of a lookup, for drawing the live operating point.
    void position(float xv, float yv, float& fx, float& fy) const;

    // Fill every cell from f(xValue, yValue) and store the result as the stock values.
    void fill(const std::function<float(float, float)>& f);
    void resetToStock();

private:
    int idx(int ix, int iy) const { return iy * nx() + ix; }
    std::unique_ptr<std::atomic<float>[]> cells;
    std::vector<float> defaults;
};

struct Param
{
    Param(std::string id, std::string name, std::string unit, std::string group, std::string description,
          float minV, float maxV, float step, float def, std::vector<std::string> choices = {});

    const std::string id, name, unit, group, description;
    const float minV, maxV, step;
    float def; // stock value; depends on the selected engine (GUI thread only)
    const std::vector<std::string> choices; // non-empty: value is a choice index

    float get() const { return value.load(std::memory_order_relaxed); }
    int choice() const { return (int) (get() + 0.5f); }
    bool on() const { return get() >= 0.5f; }
    void set(float v);

private:
    std::atomic<float> value;
};

// Everything a tuner (or the hardware "garage") can change.
class Tune
{
public:
    Tune();

    std::vector<Map2D*> maps;
    std::vector<Param*> params;

    Map2D* findMap(const std::string& id) const;
    Param* findParam(const std::string& id) const;
    void resetAllToStock();

    // ---- Engine selection. applyEngine() swaps the hardware definition and loads that
    // engine's stock calibration (GUI thread). The simulator notices the change and restarts.
    void applyEngine(int index);
    int engineIndex() const { return engine.load(std::memory_order_acquire); }
    const EngineSpec& spec() const { return engineSpec(engineIndex()); }

    // --- Maps
    Map2D *driverWish, *smokeLimiter, *torqueLimiter, *boostTarget, *boostDutyFF, *soi, *railTarget, *egr, *startQty;

    // --- ECU scalars
    Param *idleRpm, *idleKp, *idleKi;
    Param *revLimit, *revLimiterType;
    Param *maxDurationDeg, *injectorCal;
    Param *pilotEnable, *pilotQty, *pilotSep, *pilotMaxRpm, *pilotMaxIq;
    Param *boostKp, *boostKi, *boostKd, *boostTargetMax, *svbl, *boostDeviationMon;
    Param *railKp, *railKi, *railDeviationMon;
    Param *egrEnable, *limpIq;

    // --- Hardware
    Param *turboType, *turboSize, *wgSpring, *injectorSize, *pumpSize, *intercooler, *dpfFitted,
          *muffler, *cylImbalance, *n75Freq;

private:
    std::atomic<int> engine { 0 };
    Map2D* addMap(std::unique_ptr<Map2D> m);
    Param* addParam(std::unique_ptr<Param> p);
    std::vector<std::unique_ptr<Map2D>> ownedMaps;
    std::vector<std::unique_ptr<Param>> ownedParams;
};

} // namespace ds
